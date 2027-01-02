#include "aot_abi.h"
#include "os_shim.h"
#include "qjs_adapter.h"
#include "web_ops.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct JamArenaChunk {
    struct JamArenaChunk *next;
    size_t capacity;
    size_t used;
    size_t pad;
    unsigned char data[];
} JamArenaChunk;

struct JamArena {
    uint8_t *cur;           /* offset 0: live bump pointer in current chunk */
    uint8_t *end;           /* offset 8: current->data + current->capacity */
    JamArenaChunk *head;    /* offset 16 */
    JamArenaChunk *current; /* offset 24 */
    size_t initial_bytes;   /* offset 32 */
    size_t max_bytes;       /* offset 40 */
    size_t total_capacity;  /* offset 48 */
    int32_t oom_hit;        /* offset 56 */
    int32_t dyn_mark_escaped; /* offset 60: 1 if young->old escape or unwind occurred */
    uint8_t *dyn_mark_ptr;    /* offset 64: bump ptr snapshot when dynamic mark active */
    JamArenaChunk *dyn_mark_chunk; /* offset 72: chunk snapshot when dynamic mark active */
    uint32_t dyn_mark_depth;  /* offset 80: active mark nesting (1 = active rewind owner) */
    uint32_t dyn_mark_pad;    /* offset 84: tail alignment padding */
};

static size_t align_up(size_t value, size_t align) {
    if (align <= 1) {
        return value;
    }
    /* Ensure power-of-2 alignment and prevent unsigned wraparound. */
    if ((align & (align - 1)) != 0) {
        align = 8;
    }
    size_t mask = align - 1;
    if (value > SIZE_MAX - mask) {
        return SIZE_MAX;
    }
    return (value + mask) & ~mask;
}

static size_t chunk_aligned_offset(const JamArenaChunk *chunk, size_t align) {
    if (align <= 1) {
        return chunk->used;
    }
    if ((align & (align - 1)) != 0) {
        align = 8;
    }
    uintptr_t cur = (uintptr_t)(chunk->data + chunk->used);
    uintptr_t mask = (uintptr_t)(align - 1u);
    uintptr_t rem = cur & mask;
    size_t pad = rem == 0 ? 0u : (size_t)(align - rem);
    if (chunk->used > SIZE_MAX - pad) {
        return SIZE_MAX;
    }
    return chunk->used + pad;
}

static JamArenaChunk *alloc_chunk(size_t capacity) {
    if (capacity > SIZE_MAX - sizeof(JamArenaChunk)) {
        return NULL;
    }
    JamArenaChunk *chunk = (JamArenaChunk *)malloc(sizeof(JamArenaChunk) + capacity);
    if (!chunk) {
        return NULL;
    }
    chunk->next = NULL;
    chunk->capacity = capacity;
    chunk->used = 0;
    chunk->pad = 0;
    return chunk;
}

JamArena *jam_arena_create(size_t initial_bytes, size_t max_bytes) {
    if (initial_bytes < 4096) {
        initial_bytes = 4096;
    }
    if (max_bytes < initial_bytes) {
        max_bytes = initial_bytes;
    }
    JamArena *arena = (JamArena *)calloc(1, sizeof(JamArena));
    if (!arena) {
        return NULL;
    }
    JamArenaChunk *first = alloc_chunk(initial_bytes);
    if (!first) {
        free(arena);
        return NULL;
    }
    arena->cur = first->data;
    arena->end = first->data + first->capacity;
    arena->head = first;
    arena->current = first;
    arena->initial_bytes = initial_bytes;
    arena->max_bytes = max_bytes;
    arena->total_capacity = initial_bytes;
    return arena;
}

static JamArenaChunk *arena_append_chunk(JamArena *arena, JamArenaChunk *tail, size_t size, size_t align) {
    if (size > arena->max_bytes || align > arena->max_bytes - size) {
        arena->oom_hit = 1;
        return NULL;
    }
    size_t min_needed = size + align;
    size_t next_cap = tail->capacity <= (SIZE_MAX / 2) ? (tail->capacity * 2) : arena->max_bytes;
    if (next_cap < min_needed) {
        next_cap = align_up(min_needed, 4096);
    }
    if (arena->total_capacity >= arena->max_bytes) {
        arena->oom_hit = 1;
        return NULL;
    }
    size_t remaining = arena->max_bytes - arena->total_capacity;
    if (next_cap > remaining) {
        next_cap = remaining;
        if (next_cap < min_needed) {
            arena->oom_hit = 1;
            return NULL;
        }
    }
    JamArenaChunk *fresh = alloc_chunk(next_cap);
    if (!fresh) {
        arena->oom_hit = 1;
        return NULL;
    }
    tail->next = fresh;
    arena->total_capacity += next_cap;
    return fresh;
}

static int jam_arena_ensure_room(JamArena *arena, size_t need) {
    if (!arena || !arena->current || need == 0u) {
        return 0;
    }
    JamArenaChunk *chunk = arena->current;
    chunk->used = (size_t)(arena->cur - chunk->data);
    while (chunk->next != NULL) {
        chunk = chunk->next;
        size_t off = chunk_aligned_offset(chunk, 8u);
        if (off <= chunk->capacity && need <= chunk->capacity - off) {
            arena->current = chunk;
            arena->cur = chunk->data + off;
            arena->end = chunk->data + chunk->capacity;
            return 1;
        }
    }
    JamArenaChunk *fresh = arena_append_chunk(arena, chunk, need, 8u);
    if (!fresh) {
        return 0;
    }
    arena->current = fresh;
    arena->cur = fresh->data;
    arena->end = fresh->data + fresh->capacity;
    return 1;
}

void *jam_arena_alloc(JamArena *arena, size_t size, size_t align) {
    if (!arena || size == 0 || !arena->current) {
        return NULL;
    }
    if (align == 0) {
        align = 8;
    }

    size_t eff_align = (align <= 1u) ? 1u : (((align & (align - 1u)) == 0u) ? align : 8u);
    uintptr_t cur_p = (uintptr_t)arena->cur;
    uintptr_t end_p = (uintptr_t)arena->end;
    uintptr_t mask = (uintptr_t)(eff_align - 1u);
    if (cur_p <= UINTPTR_MAX - mask) {
        uintptr_t aligned = (cur_p + mask) & ~mask;
        if (aligned <= end_p && size <= (size_t)(end_p - aligned)) {
            arena->cur = (uint8_t *)(aligned + size);
            return (void *)aligned;
        }
    }

    JamArenaChunk *chunk = arena->current;
    chunk->used = (size_t)(arena->cur - chunk->data);
    while (chunk->next != NULL) {
        chunk = chunk->next;
        size_t offset = chunk_aligned_offset(chunk, align);
        if (offset <= chunk->capacity && size <= chunk->capacity - offset) {
            chunk->used = offset + size;
            arena->current = chunk;
            arena->cur = chunk->data + offset + size;
            arena->end = chunk->data + chunk->capacity;
            return chunk->data + offset;
        }
    }

    JamArenaChunk *fresh = arena_append_chunk(arena, chunk, size, align);
    if (!fresh) {
        return NULL;
    }
    size_t offset = chunk_aligned_offset(fresh, align);
    if (offset > fresh->capacity || size > fresh->capacity - offset) {
        arena->oom_hit = 1;
        return NULL;
    }
    fresh->used = offset + size;
    arena->current = fresh;
    arena->cur = fresh->data + offset + size;
    arena->end = fresh->data + fresh->capacity;
    return fresh->data + offset;
}

void jam_arena_reset(JamArena *arena) {
    if (!arena) {
        return;
    }
    JamArenaChunk *overflow = arena->head->next;
    while (overflow != NULL) {
        JamArenaChunk *next = overflow->next;
        arena->total_capacity -= overflow->capacity;
        free(overflow);
        overflow = next;
    }
    arena->head->next = NULL;
    arena->head->used = 0;
    arena->current = arena->head;
    arena->cur = arena->head->data;
    arena->end = arena->head->data + arena->head->capacity;
    arena->oom_hit = 0;
    arena->dyn_mark_escaped = 0;
    arena->dyn_mark_ptr = NULL;
    arena->dyn_mark_chunk = NULL;
    arena->dyn_mark_depth = 0u;
    arena->dyn_mark_pad = 0u;
}

int32_t jam_arena_is_live_ptr(const JamArena *arena, const void *ptr) {
    if (!arena || !ptr || !arena->head) {
        return 0;
    }
    uintptr_t p = (uintptr_t)ptr;
    for (const JamArenaChunk *w = arena->head; w != NULL; w = w->next) {
        uintptr_t ws = (uintptr_t)w->data;
        uintptr_t we = (w == arena->current) ? (uintptr_t)arena->cur : (ws + w->used);
        if (p >= ws && p < we) {
            return 1;
        }
        if (w == arena->current) {
            break;
        }
    }
    return 0;
}

int32_t jam_arena_is_young_ptr(const JamArena *arena, const void *ptr) {
    if (!arena || !ptr || arena->dyn_mark_depth != 1u || !arena->dyn_mark_chunk || !arena->dyn_mark_ptr) {
        return 0;
    }
    uintptr_t p = (uintptr_t)ptr;
    uintptr_t mp = (uintptr_t)arena->dyn_mark_ptr;
    if (arena->current == arena->dyn_mark_chunk) {
        uintptr_t cur = (uintptr_t)arena->cur;
        return (p >= mp && p < cur) ? 1 : 0;
    }
    const JamArenaChunk *mc = arena->dyn_mark_chunk;
    uintptr_t mc_end = (uintptr_t)(mc->data + mc->capacity);
    if (p >= mp && p < mc_end) {
        return 1;
    }
    for (const JamArenaChunk *w = mc->next; w != NULL; w = w->next) {
        uintptr_t ws = (uintptr_t)w->data;
        uintptr_t we = ws + (w == arena->current ? (size_t)(arena->cur - w->data) : w->used);
        if (p >= ws && p < we) {
            return 1;
        }
        if (w == arena->current) {
            break;
        }
    }
    return 0;
}

void jam_arena_dyn_mark_escape(JamArena *arena) {
    if (arena && arena->dyn_mark_depth == 1u) {
        arena->dyn_mark_escaped = 1;
    }
}

void jam_arena_dyn_mark_escape_if_young(JamArena *arena, uint64_t val) {
    if (!arena || arena->dyn_mark_depth != 1u) {
        return;
    }
    uint32_t tag = (uint32_t)(val >> 48);
    if ((tag - JAM_TAG_ARENA_FIRST) > 6u) {
        return;
    }
    const void *ptr = (const void *)(uintptr_t)(val & 0x0000FFFFFFFFFFFFULL);
    if (jam_arena_is_young_ptr(arena, ptr)) {
        arena->dyn_mark_escaped = 1;
    }
}

size_t jam_arena_used(const JamArena *arena) {
    if (!arena || !arena->current) {
        return 0;
    }
    size_t used = 0;
    for (const JamArenaChunk *c = arena->head; c != NULL && c != arena->current; c = c->next) {
        used += c->used;
    }
    return used + (size_t)(arena->cur - arena->current->data);
}

int32_t jam_arena_oom(const JamArena *arena) {
    return arena ? arena->oom_hit : 0;
}

void jam_arena_set_max_bytes(JamArena *arena, size_t max_bytes) {
    if (!arena) {
        return;
    }
    if (max_bytes < arena->initial_bytes) {
        max_bytes = arena->initial_bytes;
    }
    arena->max_bytes = max_bytes;
}

void jam_arena_destroy(JamArena *arena) {
    if (!arena) {
        return;
    }
    JamArenaChunk *chunk = arena->head;
    while (chunk != NULL) {
        JamArenaChunk *next = chunk->next;
        free(chunk);
        chunk = next;
    }
    free(arena);
}

/* ---- Host API vtable implementations ---- */

static void *host_arena_alloc(JamArena *arena, uint64_t size, uint64_t align) {
    return jam_arena_alloc(arena, (size_t)size, (size_t)align);
}

extern int32_t jam_web_aot_str_concat(const uint8_t *a_ptr, size_t a_len, const uint8_t *b_ptr, size_t b_len, uint32_t in_place, uint8_t *out_ptr, size_t out_cap, uint64_t *out_len_ptr, size_t out_len_cap);
extern int32_t jam_web_aot_i64_to_str(int64_t val, uint8_t *out_ptr, size_t out_cap, uint64_t *out_len_ptr, size_t out_len_cap);
static int32_t run_blood_web_op(JamArena *arena, JamRequestCtx *err_ctx, uint32_t op, double arg_num, const uint8_t *a_ptr, uint64_t a_len, const uint8_t *b_ptr, uint64_t b_len, const uint8_t *c_ptr, uint64_t c_len, const uint8_t **out_ptr, uint64_t *out_len);

static void host_str_concat(JamArena *arena, const uint8_t *a_ptr, uint64_t a_len, const uint8_t *b_ptr, uint64_t b_len, const uint8_t **out_ptr, uint64_t *out_len) {
    static const uint8_t kE[1] = {0};
    uint64_t al = a_ptr ? a_len : 0u, bl = b_ptr ? b_len : 0u, on = 0u;
    *out_ptr = (const uint8_t *)""; *out_len = 0u;
    if (!arena || !arena->current || al > (uint64_t)SIZE_MAX || bl > (uint64_t)SIZE_MAX - al || al + bl == 0u) return;
    JamArenaChunk *c = arena->current;
    uintptr_t ap_i = (uintptr_t)a_ptr;
    uintptr_t cd_i = (uintptr_t)c->data;
    uintptr_t cur_i = (uintptr_t)arena->cur;
    uintptr_t end_i = (uintptr_t)arena->end;
    if (al > 0u && ap_i >= cd_i && ap_i <= cur_i &&
        (size_t)(cur_i - ap_i) == (size_t)al &&
        cur_i <= end_i && (size_t)bl <= (size_t)(end_i - cur_i)) {
        if (bl > 0u && jam_web_aot_str_concat(kE, 0u, b_ptr, (size_t)bl, 1u, arena->cur, (size_t)bl, &on, 1u) != 0) return;
        arena->cur += (size_t)bl;
        *out_ptr = a_ptr; *out_len = al + bl; return;
    }
    uint8_t *buf = (uint8_t *)jam_arena_alloc(arena, (size_t)(al + bl), 1u);
    if (!buf || jam_web_aot_str_concat(al ? a_ptr : kE, (size_t)al, bl ? b_ptr : kE, (size_t)bl, 0u, buf, (size_t)(al + bl), &on, 1u) != 0) return;
    *out_ptr = buf; *out_len = on;
}

static void host_f64_to_str(JamArena *arena, double val, const uint8_t **out_ptr, uint64_t *out_len) {
    (void)run_blood_web_op(arena, NULL, 48u, val, NULL, 0u, NULL, 0u, NULL, 0u, out_ptr, out_len);
}

static void host_i64_to_str(JamArena *arena, int64_t val, const uint8_t **out_ptr, uint64_t *out_len) {
    uint8_t tmp[32]; uint64_t n = 0u;
    if (jam_web_aot_i64_to_str(val, tmp, sizeof(tmp), &n, 1u) != 0 || n == 0u || n > sizeof(tmp)) { *out_ptr = (const uint8_t *)"0"; *out_len = 1u; return; }
    uint8_t *buf = (uint8_t *)jam_arena_alloc(arena, (size_t)n, 1u);
    if (!buf) { *out_ptr = (const uint8_t *)""; *out_len = 0u; return; }
    memcpy(buf, tmp, (size_t)n); *out_ptr = buf; *out_len = n;
}

static void host_response_set(
    JamRequestCtx *ctx,
    int32_t status,
    const uint8_t *body_ptr, uint64_t body_len,
    const uint8_t *ct_ptr, uint64_t ct_len
) {
    if (!ctx || ctx->has_exception || ctx->is_timeout) {
        return;
    }
    ctx->res_status = status > 0 ? status : 200;
    ctx->res_body_ptr = body_ptr ? body_ptr : (const uint8_t *)"";
    ctx->res_body_len = body_ptr ? body_len : 0u;
    if (ct_ptr && ct_len > 0) {
        ctx->res_ct_ptr = ct_ptr;
        ctx->res_ct_len = ct_len;
    } else {
        ctx->res_ct_ptr = (const uint8_t *)"text/plain; charset=utf-8";
        ctx->res_ct_len = 25;
    }
    ctx->res_ready = 1;
}

static int32_t host_str_eq(
    const uint8_t *a_ptr, uint64_t a_len,
    const uint8_t *b_ptr, uint64_t b_len
) {
    if (a_len != b_len) return 0;
    if (a_len == 0) return 1;
    if (!a_ptr || !b_ptr) return 0;
    return memcmp(a_ptr, b_ptr, (size_t)a_len) == 0 ? 1 : 0;
}

static void host_schedule_resume(
    JamRequestCtx *ctx,
    void *frame,
    JamAsyncResumeFn resume_fn,
    uint32_t tag,
    uint64_t lo,
    uint64_t hi
) {
    if (!ctx || ctx->has_exception || ctx->is_timeout) return;
    ctx->pending_frame = frame;
    ctx->pending_fn = resume_fn;
    ctx->pending_tag = tag;
    ctx->pending_lo = lo;
    ctx->pending_hi = hi;
    ctx->has_pending = 1;
}

static void host_shadow_push(JamRequestCtx *ctx, uint32_t frame_id) {
    if (!ctx || ctx->shadow_depth >= JAM_SHADOW_STACK_MAX) return;
    ctx->shadow_stack[ctx->shadow_depth++] = frame_id;
}

static void host_shadow_pop(JamRequestCtx *ctx) {
    if (!ctx || ctx->shadow_depth == 0) return;
    ctx->shadow_depth--;
}

static void host_throw_error(JamRequestCtx *ctx, const uint8_t *msg_ptr, uint64_t msg_len) {
    if (!ctx || ctx->has_exception || ctx->is_timeout) return;
    jam_arena_dyn_mark_escape(ctx->arena);
    char tmp[512];
    uint64_t eff_len = msg_ptr ? msg_len : 0u;
    size_t n = eff_len < sizeof(tmp) - 1 ? (size_t)eff_len : sizeof(tmp) - 1;
    if (n > 0) memcpy(tmp, msg_ptr, n);
    tmp[n] = '\0';
    jam_qjs_format_merged_stack(ctx, tmp, NULL);
}

static void host_throw_timeout(JamRequestCtx *ctx) {
    if (!ctx) {
        return;
    }
    jam_arena_dyn_mark_escape(ctx->arena);
    ctx->is_timeout = 1;
    ctx->has_exception = 1;
    ctx->has_pending = 0;
    ctx->pending_frame = NULL;
    ctx->pending_fn = NULL;

    static const char kTimeoutMsg[] = "JamTimeoutError: request execution deadline exceeded";
    /* Force status 408 unconditionally so user code cannot catch or overwrite it. */
    ctx->res_ready = 0;
    jam_qjs_format_merged_stack(ctx, kTimeoutMsg, NULL);
    if (!ctx->res_ready) {
        /* Arena exhausted fallback: point directly to static string literal. */
        ctx->exc_msg_ptr = (const uint8_t *)kTimeoutMsg;
        ctx->exc_msg_len = sizeof(kTimeoutMsg) - 1;
        ctx->res_body_ptr = (const uint8_t *)kTimeoutMsg;
        ctx->res_body_len = sizeof(kTimeoutMsg) - 1;
        ctx->res_ct_ptr = (const uint8_t *)"text/plain; charset=utf-8";
        ctx->res_ct_len = 25;
        ctx->res_ready = 1;
    }
    ctx->res_status = 408;
}

static double host_fmod_f64(double a, double b) {
    return fmod(a, b);
}

static int32_t host_fill_random(uint8_t *buf, uint64_t len) {
    if (!buf && len > 0) {
        return -1;
    }
    if (len == 0) {
        return 0;
    }
    if (len > (uint64_t)SIZE_MAX) {
        return -1;
    }
    return jam_os_fill_random(buf, (size_t)len);
}

static void host_crypto_random_uuid(
    JamArena *arena,
    const uint8_t **out_ptr, uint64_t *out_len
) {
    if (!out_ptr || !out_len) {
        return;
    }
    uint8_t rand16[16];
    if (jam_os_fill_random(rand16, sizeof(rand16)) != 0) {
        *out_ptr = (const uint8_t *)"";
        *out_len = 0;
        return;
    }
    uint8_t *buf = (uint8_t *)jam_arena_alloc(arena, 36u, 1u);
    if (!buf) {
        *out_ptr = (const uint8_t *)"";
        *out_len = 0;
        return;
    }
    uint64_t n = 0;
    if (jam_web_crypto_random_uuid(rand16, sizeof(rand16), buf, 36u, &n, 1u) != 0 || n != 36u) {
        *out_ptr = (const uint8_t *)"";
        *out_len = 0;
        return;
    }
    *out_ptr = buf;
    *out_len = n;
}

#define JAM_SCHED_OUTBOX_MAX_CAP      16384u
#define JAM_SCHED_OUTBOX_ARM_LIMIT    (JAM_SCHED_OUTBOX_MAX_CAP - 256u)
#define JAM_SPECTRE_COARSEN_NS        100000ull
#define JAM_MAX_TIMER_DELAY_MS        86400000ull

struct JamSchedOutbox {
    JamSchedEvent *items;
    size_t head;
    size_t len;
    size_t cap;
    uint32_t next_op_id;
    uint64_t last_timer_clock_ns;
};

JamSchedOutbox *jam_sched_outbox_new(void) {
    return (JamSchedOutbox *)calloc(1, sizeof(JamSchedOutbox));
}

void jam_sched_outbox_free(JamSchedOutbox *box) {
    if (!box) {
        return;
    }
    free(box->items);
    free(box);
}

int32_t jam_sched_outbox_push(JamSchedOutbox *box, const JamSchedEvent *ev) {
    if (!box || !ev) {
        return -1;
    }
    int is_cancel = (ev->kind == JAM_SCHED_EV_CANCEL_QJS_TIMER || ev->kind == JAM_SCHED_EV_CANCEL_AOT_OP);
    if (box->len == box->cap && box->head > 0) {
        size_t live = box->len - box->head;
        if (live > 0) {
            memmove(box->items, box->items + box->head, live * sizeof(JamSchedEvent));
        }
        box->head = 0;
        box->len = live;
    }
    size_t live_count = box->len - box->head;
    if (!is_cancel && live_count >= JAM_SCHED_OUTBOX_ARM_LIMIT) {
        return -2;
    }
    if (box->len == box->cap) {
        if (box->cap >= JAM_SCHED_OUTBOX_MAX_CAP) {
            return -2;
        }
        size_t next_cap = box->cap == 0 ? 32u : box->cap * 2u;
        if (next_cap > JAM_SCHED_OUTBOX_MAX_CAP) {
            next_cap = JAM_SCHED_OUTBOX_MAX_CAP;
        }
        JamSchedEvent *grown = (JamSchedEvent *)realloc(box->items, next_cap * sizeof(JamSchedEvent));
        if (!grown) {
            return -3;
        }
        box->items = grown;
        box->cap = next_cap;
    }
    box->items[box->len++] = *ev;
    return 0;
}

int32_t jam_sched_outbox_cancel_undrained_arm(
    JamSchedOutbox *box,
    uint32_t arm_kind,
    uint32_t stream_id,
    uint32_t op_id
) {
    if (!box || op_id == 0 || box->head >= box->len) {
        return 0;
    }
    for (size_t i = box->len; i > box->head; i--) {
        size_t idx = i - 1u;
        JamSchedEvent *e = &box->items[idx];
        if (e->kind == arm_kind && e->stream_id == stream_id && e->op_id == op_id) {
            if (idx + 1u == box->len) {
                box->len--;
                if (box->head == box->len) {
                    box->head = 0;
                    box->len = 0;
                }
            } else {
                e->kind = 0u;
            }
            return 1;
        }
    }
    return 0;
}

uint32_t jam_sched_outbox_next_op_id(JamSchedOutbox *box) {
    if (!box) {
        return 0;
    }
    uint32_t id = ++box->next_op_id;
    if (id == 0) {
        id = ++box->next_op_id;
    }
    return id;
}

uint64_t jam_sched_outbox_next_timer_clock_ns(JamSchedOutbox *box) {
    uint64_t t = jam_now_ns();
    if (!box) {
        return t;
    }
    if (t <= box->last_timer_clock_ns) {
        if (box->last_timer_clock_ns < UINT64_MAX - 1ull) {
            t = box->last_timer_clock_ns + 1ull;
        } else {
            t = UINT64_MAX - 1ull;
        }
    }
    box->last_timer_clock_ns = t;
    return t;
}

uint64_t jam_sched_outbox_drain(JamSchedOutbox *box, JamSchedEvent *out, size_t out_cap) {
    if (!box || !out || out_cap == 0 || box->head >= box->len) {
        return 0;
    }
    size_t avail = box->len - box->head;
    size_t take = avail < out_cap ? avail : out_cap;
    memcpy(out, box->items + box->head, take * sizeof(JamSchedEvent));
    box->head += take;
    if (box->head == box->len) {
        box->head = 0;
        box->len = 0;
        if (box->cap > 1024u) {
            free(box->items);
            box->items = NULL;
            box->cap = 0;
        }
    }
    return (uint64_t)take;
}

size_t jam_sched_outbox_len(const JamSchedOutbox *box) {
    return box ? box->len : 0u;
}

void jam_sched_outbox_clear(JamSchedOutbox *box) {
    if (!box) {
        return;
    }
    box->head = 0;
    box->len = 0;
    if (box->cap > 1024u) {
        free(box->items);
        box->items = NULL;
        box->cap = 0;
    }
}

static uint64_t host_clock_monotonic_ns(void) {
    return (jam_now_ns() / JAM_SPECTRE_COARSEN_NS) * JAM_SPECTRE_COARSEN_NS;
}

static int64_t host_clock_wall_ms(void) {
    return jam_os_wall_time_ms();
}

static uint32_t host_suspend_timer(
    JamRequestCtx *ctx,
    uint64_t delay_ms,
    void *frame,
    JamAsyncResumeFn resume_fn,
    uint32_t tag,
    uint64_t lo,
    uint64_t hi
) {
    if (!ctx || ctx->has_exception || ctx->is_timeout || !ctx->sched_outbox || !resume_fn) {
        return 0;
    }
    if (delay_ms > JAM_MAX_TIMER_DELAY_MS) {
        delay_ms = JAM_MAX_TIMER_DELAY_MS;
    }
    uint64_t now_ns = jam_sched_outbox_next_timer_clock_ns(ctx->sched_outbox);
    uint64_t delta_ns = delay_ms * 1000000ull;
    uint64_t wake_at_ns = (delta_ns > UINT64_MAX - 1ull - now_ns)
        ? (UINT64_MAX - 1ull)
        : (now_ns + delta_ns);
    uint32_t op_id = jam_sched_outbox_next_op_id(ctx->sched_outbox);
    JamSchedEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = JAM_SCHED_EV_ARM_AOT_TIMER;
    ev.stream_id = ctx->stream_id;
    ev.op_id = op_id;
    ev.aux = tag;
    ev.wake_at_ns = wake_at_ns;
    ev.p1 = (uint64_t)(uintptr_t)frame;
    ev.p2 = (uint64_t)(uintptr_t)resume_fn;
    ev.lo = lo;
    ev.hi = hi;
    if (jam_sched_outbox_push(ctx->sched_outbox, &ev) != 0) {
        return 0;
    }
    ctx->async_pending = 1;
    return op_id;
}

static uint8_t *arena_dup_slice(JamArena *arena, const uint8_t *ptr, uint64_t len) {
    if (!ptr || len == 0u) return NULL;
    uint8_t *dst = (uint8_t *)jam_arena_alloc(arena, (size_t)len, 1u);
    if (dst) memcpy(dst, ptr, (size_t)len);
    return dst;
}

static uint32_t host_suspend_fetch(
    JamRequestCtx *ctx,
    const uint8_t *url_ptr, uint64_t url_len,
    const uint8_t *method_ptr, uint64_t method_len,
    const uint8_t *headers_ptr, uint64_t headers_len,
    const uint8_t *body_ptr, uint64_t body_len,
    uint32_t timeout_ms,
    void *frame,
    JamAsyncResumeFn resume_fn
) {
    if (!ctx || ctx->has_exception || ctx->is_timeout || !ctx->arena || !ctx->sched_outbox
        || !resume_fn || !url_ptr || url_len == 0u) {
        return 0u;
    }
    if (!method_ptr) method_len = 0u;
    if (!headers_ptr) headers_len = 0u;
    if (!body_ptr) body_len = 0u;
    if (url_len > 16384u || method_len > 64u || headers_len > 65536u || body_len > 65536u) {
        return 0u;
    }
    JamAotFetchReq *req = (JamAotFetchReq *)jam_arena_alloc(
        ctx->arena, sizeof(JamAotFetchReq), _Alignof(JamAotFetchReq));
    if (!req) return 0u;
    memset(req, 0, sizeof(*req));
    req->url_ptr = arena_dup_slice(ctx->arena, url_ptr, url_len);
    if (!req->url_ptr) return 0u;
    req->url_len = url_len;
    if (method_len > 0u) {
        req->method_ptr = arena_dup_slice(ctx->arena, method_ptr, method_len);
        if (!req->method_ptr) return 0u;
        req->method_len = method_len;
    }
    if (headers_len > 0u) {
        req->headers_ptr = arena_dup_slice(ctx->arena, headers_ptr, headers_len);
        if (!req->headers_ptr) return 0u;
        req->headers_len = headers_len;
    }
    if (body_len > 0u) {
        req->body_ptr = arena_dup_slice(ctx->arena, body_ptr, body_len);
        if (!req->body_ptr) return 0u;
        req->body_len = body_len;
    }
    uint32_t op_id = jam_sched_outbox_next_op_id(ctx->sched_outbox);
    JamSchedEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = JAM_SCHED_EV_AOT_FETCH;
    ev.stream_id = ctx->stream_id;
    ev.op_id = op_id;
    ev.aux = timeout_ms;
    ev.p1 = (uint64_t)(uintptr_t)req;
    ev.p2 = (uint64_t)(uintptr_t)resume_fn;
    ev.lo = (uint64_t)(uintptr_t)frame;
    if (jam_sched_outbox_push(ctx->sched_outbox, &ev) != 0) {
        return 0u;
    }
    ctx->async_pending = 1;
    return op_id;
}

int32_t jam_worker_aot_fetch_req_lens(uint64_t req_ptr, uint64_t *out_lens, size_t out_cap) {
    if (req_ptr == 0u || !out_lens || out_cap < 4u) return -1;
    const JamAotFetchReq *req = (const JamAotFetchReq *)(uintptr_t)req_ptr;
    out_lens[0] = req->url_len;
    out_lens[1] = req->method_len;
    out_lens[2] = req->headers_len;
    out_lens[3] = req->body_len;
    return 0;
}

uint64_t jam_worker_aot_fetch_req_copy(uint64_t req_ptr, uint32_t field_idx, uint8_t *out_buf, size_t out_cap) {
    if (req_ptr == 0u || !out_buf || out_cap == 0u) return 0u;
    const JamAotFetchReq *req = (const JamAotFetchReq *)(uintptr_t)req_ptr;
    const uint8_t *src = NULL;
    uint64_t len = 0u;
    switch (field_idx) {
    case 0u: src = req->url_ptr; len = req->url_len; break;
    case 1u: src = req->method_ptr; len = req->method_len; break;
    case 2u: src = req->headers_ptr; len = req->headers_len; break;
    case 3u: src = req->body_ptr; len = req->body_len; break;
    default: return 0u;
    }
    if (!src || len == 0u) return 0u;
    size_t n = len < (uint64_t)out_cap ? (size_t)len : out_cap;
    memcpy(out_buf, src, n);
    return (uint64_t)n;
}

static int32_t host_cancel_op(JamRequestCtx *ctx, uint32_t op_id) {
    if (!ctx || !ctx->sched_outbox || op_id == 0) {
        return -1;
    }
    if (jam_sched_outbox_cancel_undrained_arm(
            ctx->sched_outbox, JAM_SCHED_EV_ARM_AOT_TIMER, ctx->stream_id, op_id)
        || jam_sched_outbox_cancel_undrained_arm(
            ctx->sched_outbox, JAM_SCHED_EV_AOT_FETCH, ctx->stream_id, op_id)) {
        return 0;
    }
    JamSchedEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = JAM_SCHED_EV_CANCEL_AOT_OP;
    ev.stream_id = ctx->stream_id;
    ev.op_id = op_id;
    return jam_sched_outbox_push(ctx->sched_outbox, &ev) == 0 ? 0 : -1;
}

extern int32_t jam_web_aot_op(
    uint32_t op, double arg_num,
    const uint8_t *a_ptr, size_t a_len,
    const uint8_t *b_ptr, size_t b_len,
    const uint8_t *c_ptr, size_t c_len,
    uint8_t *out_ptr, size_t out_cap,
    uint64_t *out_len_ptr, size_t out_len_cap
);

static int32_t run_blood_web_op(
    JamArena *arena, JamRequestCtx *err_ctx, uint32_t op, double arg_num,
    const uint8_t *a_ptr, uint64_t a_len, const uint8_t *b_ptr, uint64_t b_len,
    const uint8_t *c_ptr, uint64_t c_len, const uint8_t **out_ptr, uint64_t *out_len
) {
    static const uint8_t kEmpty[1] = {0}, kErr[] = "RangeError: web_aot_op failed";
    const uint64_t kMax = 16u * 1024u * 1024u;
    if (out_ptr) *out_ptr = (const uint8_t *)"";
    if (out_len) *out_len = 0u;
    if (!arena || !arena->current || (err_ctx && (err_ctx->has_exception || err_ctx->is_timeout))) return -1;
    uint64_t al = a_ptr ? a_len : 0u, bl = b_ptr ? b_len : 0u, cl = c_ptr ? c_len : 0u;
    if (al > kMax || bl > kMax || cl > kMax) {
        if (err_ctx) host_throw_error(err_ctx, kErr, sizeof(kErr) - 1u);
        return -1;
    }
    const uint8_t *ap = a_ptr ? a_ptr : kEmpty, *bp = b_ptr ? b_ptr : kEmpty, *cp = c_ptr ? c_ptr : kEmpty;
    uint8_t sbuf[512];
    size_t cap = arena->cur < arena->end ? (size_t)(arena->end - arena->cur) : 0u;
    uint8_t *buf = cap > 0u ? arena->cur : sbuf;
    int state = 0; /* 0 = arena tail peek, 1 = arena alloc, 2 = stack sbuf */
    uint64_t out_n = 0u;
    int32_t rc = jam_web_aot_op(op, arg_num, ap, (size_t)al, bp, (size_t)bl, cp, (size_t)cl, buf, cap, &out_n, 1u);
    if (rc == -2 && out_n > cap && out_n <= kMax) {
        if (out_n <= sizeof(sbuf)) { buf = sbuf; state = 2; }
        else {
            buf = (uint8_t *)jam_arena_alloc(arena, (size_t)out_n, 1u);
            if (!buf) { if (err_ctx) host_throw_error(err_ctx, kErr, sizeof(kErr) - 1u); return -1; }
            state = 1;
        }
        cap = (size_t)out_n; out_n = 0u;
        rc = jam_web_aot_op(op, arg_num, ap, (size_t)al, bp, (size_t)bl, cp, (size_t)cl, buf, cap, &out_n, 1u);
    }
    if (rc >= 0 && out_n > cap) {
        if (err_ctx) host_throw_error(err_ctx, kErr, sizeof(kErr) - 1u);
        return -1;
    }
    if (rc >= 0 && out_n > 0u && out_ptr && out_len) {
        if (state == 2) {
            uint8_t *dst = (uint8_t *)jam_arena_alloc(arena, (size_t)out_n, 1u);
            if (!dst) { if (err_ctx) host_throw_error(err_ctx, kErr, sizeof(kErr) - 1u); return -1; }
            memcpy(dst, buf, (size_t)out_n);
            buf = dst;
        } else if (state == 0) {
            arena->cur += (size_t)out_n;
        }
        *out_ptr = buf; *out_len = out_n;
    } else if (rc < 0 && err_ctx) {
        if (rc != -2 && out_n > 0u && out_n <= cap) host_throw_error(err_ctx, buf, out_n);
        else host_throw_error(err_ctx, kErr, sizeof(kErr) - 1u);
    }
    return rc;
}

static int32_t host_url_parse_path_and_query(
    JamRequestCtx *ctx,
    const uint8_t *input_ptr, uint64_t input_len,
    const uint8_t *base_ptr, uint64_t base_len,
    const uint8_t **out_path_ptr, uint64_t *out_path_len,
    const uint8_t **out_search_ptr, uint64_t *out_search_len
) {
    if (!out_path_ptr || !out_path_len || !out_search_ptr || !out_search_len) return -1;
    *out_path_ptr = (const uint8_t *)"";
    *out_path_len = 0u;
    *out_search_ptr = (const uint8_t *)"";
    *out_search_len = 0u;
    if (!ctx || !ctx->arena || ctx->has_exception || ctx->is_timeout) return -1;
    double has_base = (base_ptr != NULL && base_len > 0u) ? 1.0 : 0.0;
    const uint8_t *packed = NULL;
    uint64_t total = 0u;
    int32_t plen = run_blood_web_op(ctx->arena, ctx, 30u, has_base, input_ptr, input_len, base_ptr, base_len, NULL, 0u, &packed, &total);
    if (plen < 0 || (uint64_t)plen > total) return -1;
    uint64_t slen = total - (uint64_t)plen;
    *out_path_ptr = (plen > 0 && packed) ? packed : (const uint8_t *)"";
    *out_path_len = (uint64_t)plen;
    *out_search_ptr = (slen > 0u && packed) ? (packed + (size_t)plen) : (const uint8_t *)"";
    *out_search_len = slen;
    return 0;
}

static int32_t host_urlsp_get(
    JamRequestCtx *ctx,
    const uint8_t *search_ptr, uint64_t search_len,
    const uint8_t *key_ptr, uint64_t key_len,
    const uint8_t **out_ptr, uint64_t *out_len
) {
    if (!ctx || !ctx->arena || ctx->has_exception || ctx->is_timeout || !search_ptr || search_len == 0u) {
        if (out_ptr) *out_ptr = (const uint8_t *)"";
        if (out_len) *out_len = 0u;
        return 0;
    }
    int32_t rc = run_blood_web_op(ctx->arena, NULL, 31u, 0.0, search_ptr, search_len, key_ptr, key_len, NULL, 0u, out_ptr, out_len);
    return rc == 1 ? 1 : 0;
}

static void host_btoa_str(JamRequestCtx *ctx, const uint8_t *in_ptr, uint64_t in_len, const uint8_t **out_ptr, uint64_t *out_len) {
    if (!in_ptr || in_len == 0u) { if (out_ptr) *out_ptr = (const uint8_t *)""; if (out_len) *out_len = 0u; return; }
    (void)run_blood_web_op(ctx ? ctx->arena : NULL, ctx, 32u, 0.0, in_ptr, in_len, NULL, 0u, NULL, 0u, out_ptr, out_len);
}

static void host_atob_str(JamRequestCtx *ctx, const uint8_t *in_ptr, uint64_t in_len, const uint8_t **out_ptr, uint64_t *out_len) {
    if (!in_ptr || in_len == 0u) { if (out_ptr) *out_ptr = (const uint8_t *)""; if (out_len) *out_len = 0u; return; }
    (void)run_blood_web_op(ctx ? ctx->arena : NULL, ctx, 33u, 0.0, in_ptr, in_len, NULL, 0u, NULL, 0u, out_ptr, out_len);
}

static double host_str_to_f64(const uint8_t *ptr, uint64_t len) {
    return (!ptr || len == 0u || len > (uint64_t)SIZE_MAX) ? 0.0 : jam_web_aot_str_to_f64(ptr, (size_t)len);
}

static void host_json_escape_str(JamArena *arena, const uint8_t *in_ptr, uint64_t in_len, const uint8_t **out_ptr, uint64_t *out_len) {
    int32_t rc = (in_ptr && in_len > 0u) ? run_blood_web_op(arena, NULL, 34u, 0.0, in_ptr, in_len, NULL, 0u, NULL, 0u, out_ptr, out_len) : -1;
    if (rc != 0) { if (out_ptr) *out_ptr = (const uint8_t *)"\"\""; if (out_len) *out_len = 2u; }
}

static int is_ascii_ws(uint8_t b) {
    return b == 32u || b == 9u || b == 10u || b == 13u || b == 11u || b == 12u;
}

static double host_math_op_f64(uint32_t op, double x) {
    switch (op) {
    case 0u:
        if (isnan(x) || isinf(x) || x == 0.0) return x;
        if (x >= -0.5 && x < 0.0) return -0.0;
        if (fabs(x) >= 4503599627370496.0) return x;
        return floor(x + 0.5);
    case 1u: return floor(x);
    case 2u: return ceil(x);
    case 3u: return trunc(x);
    case 4u: return fabs(x);
    default: return NAN;
    }
}

static int64_t host_str_index_of(
    const uint8_t *hay_ptr, uint64_t hay_len,
    const uint8_t *needle_ptr, uint64_t needle_len
) {
    if (needle_len == 0u) return 0;
    if (!hay_ptr || !needle_ptr || hay_len > (uint64_t)SIZE_MAX || needle_len > (uint64_t)SIZE_MAX) return -1;
    return jam_web_aot_str_index_of(hay_ptr, (size_t)hay_len, needle_ptr, (size_t)needle_len);
}

static int32_t host_str_match(
    uint32_t op,
    const uint8_t *hay_ptr, uint64_t hay_len,
    const uint8_t *needle_ptr, uint64_t needle_len
) {
    if (needle_len == 0u) return 1;
    if (!hay_ptr || !needle_ptr || hay_len > (uint64_t)SIZE_MAX || needle_len > (uint64_t)SIZE_MAX) return 0;
    return jam_web_aot_str_match(op, hay_ptr, (size_t)hay_len, needle_ptr, (size_t)needle_len);
}

static void host_str_slice(
    const uint8_t *in_ptr, uint64_t in_len,
    int64_t start, int64_t end, int32_t has_end,
    const uint8_t **out_ptr, uint64_t *out_len
) {
    if (!out_ptr || !out_len) return;
    *out_ptr = (const uint8_t *)"";
    *out_len = 0;
    if (!in_ptr || in_len == 0u || in_len > (uint64_t)INT64_MAX) return;
    uint64_t bounds[2] = { 0u, 0u };
    if (jam_web_aot_str_slice_bounds(in_len, start, end, has_end, bounds, 2u) != 0) return;
    if (bounds[1] <= bounds[0] || bounds[1] > in_len) return;
    *out_ptr = in_ptr + (size_t)bounds[0];
    *out_len = bounds[1] - bounds[0];
}

static void host_str_transform(
    JamArena *arena, uint32_t op,
    const uint8_t *in_ptr, uint64_t in_len,
    const uint8_t **out_ptr, uint64_t *out_len
) {
    if (!out_ptr || !out_len) return;
    *out_ptr = (const uint8_t *)"";
    *out_len = 0u;
    if (!in_ptr || in_len == 0u) return;
    if (op == 0u) {
        uint64_t s = 0u;
        uint64_t e = in_len;
        while (s < e && in_ptr[s] < 0x80u && is_ascii_ws(in_ptr[s])) s++;
        while (e > s && in_ptr[e - 1u] < 0x80u && is_ascii_ws(in_ptr[e - 1u])) e--;
        if (s == e || (in_ptr[s] < 0x80u && in_ptr[e - 1u] < 0x80u)) {
            *out_ptr = (e > s) ? (in_ptr + (size_t)s) : (const uint8_t *)"";
            *out_len = e - s;
            return;
        }
    }
    (void)run_blood_web_op(arena, NULL, 35u, (double)op, in_ptr, in_len, NULL, 0u, NULL, 0u, out_ptr, out_len);
}

static int64_t host_arena_array_push(
    JamArena *arena,
    JamAotArray *arr,
    const void *elem,
    uint64_t elem_size,
    uint64_t elem_align
) {
    if (!arena || !arr || elem_size == 0u || elem_size > (uint64_t)SIZE_MAX) return -1;
    if (arr->len < 0 || arr->cap < 0) return -1;
    size_t esz = (size_t)elem_size;
    size_t ealign = elem_align == 0u ? 8u : (size_t)elem_align;
    if (arr->len >= arr->cap) {
        if (arr->cap > INT64_MAX / 2) return -1;
        int64_t next_cap = arr->cap == 0 ? 8 : arr->cap * 2;
        if ((uint64_t)next_cap > (uint64_t)(SIZE_MAX / esz)) return -1;
        void *fresh = jam_arena_alloc(arena, (size_t)next_cap * esz, ealign);
        if (!fresh) return -1;
        if (arr->data && arr->len > 0) memcpy(fresh, arr->data, (size_t)arr->len * esz);
        arr->data = fresh;
        arr->cap = next_cap;
    }
    if (elem) memcpy((uint8_t *)arr->data + (size_t)arr->len * esz, elem, esz);
    arr->len += 1;
    return arr->len;
}

static void host_str_split_arena(
    JamArena *arena,
    const uint8_t *in_ptr, uint64_t in_len,
    const uint8_t *sep_ptr, uint64_t sep_len,
    JamAotArray *out
) {
    if (!out) return;
    out->data = NULL;
    out->len = 0;
    out->cap = 0;
    if (!arena) return;
    const uint8_t *src = in_ptr ? in_ptr : (const uint8_t *)"";
    uint64_t slen = in_ptr ? in_len : 0u;
    const uint8_t *sep = sep_ptr ? sep_ptr : (const uint8_t *)"";
    uint64_t splen = sep_ptr ? sep_len : 0u;
    if (splen == 0u) {
        for (uint64_t i = 0; i < slen; i++) {
            JamAotStr part = { src + (size_t)i, 1u };
            if (host_arena_array_push(arena, out, &part, sizeof(part), _Alignof(JamAotStr)) < 0) return;
        }
        return;
    }
    if (slen == 0u) {
        JamAotStr part = { (const uint8_t *)"", 0u };
        (void)host_arena_array_push(arena, out, &part, sizeof(part), _Alignof(JamAotStr));
        return;
    }
    uint64_t pos = 0;
    while (pos <= slen) {
        int64_t rel = host_str_index_of(src + (size_t)pos, slen - pos, sep, splen);
        if (rel < 0) {
            uint64_t rem = slen - pos;
            JamAotStr part = { rem > 0 ? (src + (size_t)pos) : (const uint8_t *)"", rem };
            (void)host_arena_array_push(arena, out, &part, sizeof(part), _Alignof(JamAotStr));
            break;
        }
        uint64_t seg_len = (uint64_t)rel;
        JamAotStr part = { seg_len > 0 ? (src + (size_t)pos) : (const uint8_t *)"", seg_len };
        if (host_arena_array_push(arena, out, &part, sizeof(part), _Alignof(JamAotStr)) < 0) return;
        pos += seg_len + splen;
    }
}

static int32_t host_web_aot_op(JamRequestCtx *ctx, uint32_t op, double arg_num, const uint8_t *a_ptr, uint64_t a_len, const uint8_t *b_ptr, uint64_t b_len, const uint8_t *c_ptr, uint64_t c_len, const uint8_t **out_ptr, uint64_t *out_len) {
    return run_blood_web_op(ctx ? ctx->arena : NULL, ctx, op, arg_num, a_ptr, a_len, b_ptr, b_len, c_ptr, c_len, out_ptr, out_len);
}

/* Pure-Blood JamArena dynamic JS runtime primitives (single source of truth in web_aot_arena.blood). */
extern uint64_t jam_web_aot_arena_obj_new(uint64_t ctx, uint32_t shape_id, uint32_t init_cap, uint32_t class_tag, uint64_t proto_val);
extern uint64_t jam_web_aot_arena_obj_get_str(uint64_t ctx, uint64_t obj_val, uint64_t key_ptr, uint32_t key_len, uint32_t key_hash);
extern int32_t jam_web_aot_arena_obj_set_str(uint64_t ctx, uint64_t obj_val, uint64_t key_ptr, uint32_t key_len, uint32_t key_hash, uint64_t val);
extern int32_t jam_web_aot_arena_obj_has_str(uint64_t ctx, uint64_t obj_val, uint64_t key_ptr, uint32_t key_len, uint32_t key_hash);
extern int32_t jam_web_aot_arena_obj_delete_str(uint64_t ctx, uint64_t obj_val, uint64_t key_ptr, uint32_t key_len, uint32_t key_hash);
extern uint64_t jam_web_aot_arena_arr_new(uint64_t ctx, uint32_t init_cap);
extern uint32_t jam_web_aot_arena_arr_push(uint64_t ctx, uint64_t arr_val, uint64_t val);
extern uint64_t jam_web_aot_arena_arr_pop(uint64_t ctx, uint64_t arr_val);
extern uint64_t jam_web_aot_arena_arr_get(uint64_t ctx, uint64_t arr_val, uint32_t idx);
extern int32_t jam_web_aot_arena_arr_set(uint64_t ctx, uint64_t arr_val, uint32_t idx, uint64_t val);
extern uint64_t jam_web_aot_arena_arr_slice(uint64_t ctx, uint64_t arr_val, int64_t start, int64_t end);
extern uint64_t jam_web_aot_arena_str_new(uint64_t ctx, uint64_t src_ptr, uint32_t byte_len);
extern uint64_t jam_web_aot_arena_str_concat(uint64_t ctx, uint64_t a_ptr, uint32_t a_len, uint64_t b_ptr, uint32_t b_len);
extern int32_t jam_web_aot_arena_str_eq(uint64_t a_val, uint64_t b_val);
extern uint64_t jam_web_aot_arena_str_slice(uint64_t ctx, uint64_t str_val, int64_t start_u16, int64_t end_u16);

static inline const void *arena_untag_checked(uint64_t val, uint32_t expected_tag) {
    if ((uint32_t)(val >> 48) != expected_tag) return NULL;
    uintptr_t p = (uintptr_t)(val & 0x0000FFFFFFFFFFFFULL);
    if (p == 0u || (p & 7u) != 0u) return NULL;
    return (const void *)p;
}

static uint64_t host_arena_obj_new(JamRequestCtx *ctx, uint32_t shape_id, uint32_t init_cap, uint32_t class_tag, uint64_t proto_val) {
    if (!ctx || !ctx->arena || init_cap > 1048576u) return 0u;
    uint64_t pinned_proto = proto_val;
    if (proto_val != 0u) {
        pinned_proto = jam_qjs_pin_arena_val(ctx, proto_val);
        if (pinned_proto == JAM_DEOPT_SENTINEL && proto_val != JAM_DEOPT_SENTINEL) return 0u;
    }
    uint64_t c = (uint64_t)(uintptr_t)ctx;
    uint64_t r = jam_web_aot_arena_obj_new(c, shape_id, init_cap, class_tag, pinned_proto);
    if (r != 0u) return r;
    size_t need = sizeof(JamArenaObj) + (size_t)init_cap * (sizeof(JamArenaPropKey) + sizeof(uint64_t)) + 24u;
    return jam_arena_ensure_room(ctx->arena, need) ? jam_web_aot_arena_obj_new(c, shape_id, init_cap, class_tag, pinned_proto) : 0u;
}

static uint64_t host_arena_obj_get_str(JamRequestCtx *ctx, uint64_t obj_val, const uint8_t *key_ptr, uint32_t key_len, uint32_t key_hash) {
    return jam_web_aot_arena_obj_get_str((uint64_t)(uintptr_t)ctx, obj_val, (uint64_t)(uintptr_t)key_ptr, key_len, key_hash);
}

static int32_t host_arena_obj_set_str(JamRequestCtx *ctx, uint64_t obj_val, const uint8_t *key_ptr, uint32_t key_len, uint32_t key_hash, uint64_t val) {
    const JamArenaObj *o = (const JamArenaObj *)arena_untag_checked(obj_val, JAM_TAG_ARENA_OBJ);
    if (!ctx || !ctx->arena || !o || (key_len > 0u && !key_ptr) || key_len > 16777216u) return -1;
    uint64_t pinned = jam_qjs_pin_arena_val(ctx, val);
    if (pinned == JAM_DEOPT_SENTINEL && val != JAM_DEOPT_SENTINEL) return -1;
    uint64_t c = (uint64_t)(uintptr_t)ctx;
    uint64_t kp = (uint64_t)(uintptr_t)key_ptr;
    int32_t r = jam_web_aot_arena_obj_set_str(c, obj_val, kp, key_len, key_hash, pinned);
    if (r == 0 || o->prop_len >= 1048576u) return r;
    uint32_t grown = o->prop_cap == 0u ? 4u : (o->prop_cap >= 524288u ? 1048576u : o->prop_cap * 2u);
    size_t grow_bytes = (o->prop_len == o->prop_cap) ? ((size_t)grown * (sizeof(JamArenaPropKey) + sizeof(uint64_t))) : 0u;
    size_t need = grow_bytes + (size_t)key_len + 32u;
    return jam_arena_ensure_room(ctx->arena, need) ? jam_web_aot_arena_obj_set_str(c, obj_val, kp, key_len, key_hash, pinned) : -1;
}

static int32_t host_arena_obj_has_str(JamRequestCtx *ctx, uint64_t obj_val, const uint8_t *key_ptr, uint32_t key_len, uint32_t key_hash) {
    return jam_web_aot_arena_obj_has_str((uint64_t)(uintptr_t)ctx, obj_val, (uint64_t)(uintptr_t)key_ptr, key_len, key_hash);
}

static int32_t host_arena_obj_delete_str(JamRequestCtx *ctx, uint64_t obj_val, const uint8_t *key_ptr, uint32_t key_len, uint32_t key_hash) {
    return jam_web_aot_arena_obj_delete_str((uint64_t)(uintptr_t)ctx, obj_val, (uint64_t)(uintptr_t)key_ptr, key_len, key_hash);
}

static uint64_t host_arena_arr_new(JamRequestCtx *ctx, uint32_t init_cap) {
    if (!ctx || !ctx->arena || init_cap > 1048576u) return 0u;
    uint64_t c = (uint64_t)(uintptr_t)ctx;
    uint64_t r = jam_web_aot_arena_arr_new(c, init_cap);
    if (r != 0u) return r;
    size_t need = sizeof(JamArenaArr) + (size_t)init_cap * sizeof(uint64_t) + 16u;
    return jam_arena_ensure_room(ctx->arena, need) ? jam_web_aot_arena_arr_new(c, init_cap) : 0u;
}

static uint32_t host_arena_arr_push(JamRequestCtx *ctx, uint64_t arr_val, uint64_t val) {
    const JamArenaArr *a = (const JamArenaArr *)arena_untag_checked(arr_val, JAM_TAG_ARENA_ARR);
    if (!ctx || !ctx->arena || !a || a->len >= 1048576u) return UINT32_MAX;
    uint64_t pinned = jam_qjs_pin_arena_val(ctx, val);
    if (pinned == JAM_DEOPT_SENTINEL && val != JAM_DEOPT_SENTINEL) return UINT32_MAX;
    uint64_t c = (uint64_t)(uintptr_t)ctx;
    uint32_t r = jam_web_aot_arena_arr_push(c, arr_val, pinned);
    if (r != UINT32_MAX) return r;
    uint32_t grown = a->cap == 0u ? 8u : (a->cap >= 524288u ? 1048576u : a->cap * 2u);
    size_t need = (size_t)grown * sizeof(uint64_t) + 16u;
    return jam_arena_ensure_room(ctx->arena, need) ? jam_web_aot_arena_arr_push(c, arr_val, pinned) : UINT32_MAX;
}

static uint64_t host_arena_arr_pop(JamRequestCtx *ctx, uint64_t arr_val) {
    return jam_web_aot_arena_arr_pop((uint64_t)(uintptr_t)ctx, arr_val);
}

static uint64_t host_arena_arr_get(JamRequestCtx *ctx, uint64_t arr_val, uint32_t idx) {
    return jam_web_aot_arena_arr_get((uint64_t)(uintptr_t)ctx, arr_val, idx);
}

static int32_t host_arena_arr_set(JamRequestCtx *ctx, uint64_t arr_val, uint32_t idx, uint64_t val) {
    const JamArenaArr *a = (const JamArenaArr *)arena_untag_checked(arr_val, JAM_TAG_ARENA_ARR);
    if (!ctx || !ctx->arena || !a || idx >= 1048576u) return -1;
    uint64_t pinned = jam_qjs_pin_arena_val(ctx, val);
    if (pinned == JAM_DEOPT_SENTINEL && val != JAM_DEOPT_SENTINEL) return -1;
    uint64_t c = (uint64_t)(uintptr_t)ctx;
    int32_t r = jam_web_aot_arena_arr_set(c, arr_val, idx, pinned);
    if (r == 0) return 0;
    uint64_t need64 = (uint64_t)idx + 1u;
    uint64_t grown64 = a->cap == 0u ? 8u : (uint64_t)a->cap;
    while (grown64 < need64) {
        if (grown64 >= 524288u) { grown64 = 1048576u; break; }
        grown64 *= 2u;
    }
    size_t need = (size_t)grown64 * sizeof(uint64_t) + 16u;
    return jam_arena_ensure_room(ctx->arena, need) ? jam_web_aot_arena_arr_set(c, arr_val, idx, pinned) : -1;
}

static uint64_t host_arena_arr_slice(JamRequestCtx *ctx, uint64_t arr_val, int64_t start, int64_t end) {
    const JamArenaArr *a = (const JamArenaArr *)arena_untag_checked(arr_val, JAM_TAG_ARENA_ARR);
    if (!ctx || !ctx->arena || !a) return 0u;
    uint64_t c = (uint64_t)(uintptr_t)ctx;
    uint64_t r = jam_web_aot_arena_arr_slice(c, arr_val, start, end);
    if (r != 0u) return r;
    size_t cap_ub = a->len <= 1048576u ? (size_t)a->len : 1048576u;
    size_t need = sizeof(JamArenaArr) + cap_ub * sizeof(uint64_t) + 16u;
    return jam_arena_ensure_room(ctx->arena, need) ? jam_web_aot_arena_arr_slice(c, arr_val, start, end) : 0u;
}

static uint64_t host_arena_str_new(JamRequestCtx *ctx, const uint8_t *src_ptr, uint32_t byte_len) {
    if (!ctx || !ctx->arena || byte_len > 16777216u || (byte_len > 0u && !src_ptr)) return 0u;
    uint64_t c = (uint64_t)(uintptr_t)ctx;
    uint64_t sp = (uint64_t)(uintptr_t)src_ptr;
    uint64_t r = jam_web_aot_arena_str_new(c, sp, byte_len);
    if (r != 0u) return r;
    size_t need = sizeof(JamArenaStr) + (size_t)byte_len + 1u + 8u;
    return jam_arena_ensure_room(ctx->arena, need) ? jam_web_aot_arena_str_new(c, sp, byte_len) : 0u;
}

static uint64_t host_arena_str_concat(JamRequestCtx *ctx, const uint8_t *a_ptr, uint32_t a_len, const uint8_t *b_ptr, uint32_t b_len) {
    if (!ctx || !ctx->arena || a_len > 16777216u || b_len > 16777216u - a_len || (a_len > 0u && !a_ptr) || (b_len > 0u && !b_ptr)) return 0u;
    uint64_t c = (uint64_t)(uintptr_t)ctx;
    uint64_t ap = (uint64_t)(uintptr_t)a_ptr;
    uint64_t bp = (uint64_t)(uintptr_t)b_ptr;
    uint64_t r = jam_web_aot_arena_str_concat(c, ap, a_len, bp, b_len);
    if (r != 0u) return r;
    size_t need = sizeof(JamArenaStr) + (size_t)a_len + (size_t)b_len + 1u + 8u;
    return jam_arena_ensure_room(ctx->arena, need) ? jam_web_aot_arena_str_concat(c, ap, a_len, bp, b_len) : 0u;
}

static int32_t host_arena_str_eq(uint64_t a_val, uint64_t b_val) {
    return jam_web_aot_arena_str_eq(a_val, b_val);
}

static uint64_t host_arena_str_slice(JamRequestCtx *ctx, uint64_t str_val, int64_t start_u16, int64_t end_u16) {
    const JamArenaStr *s = (const JamArenaStr *)arena_untag_checked(str_val, JAM_TAG_ARENA_STR);
    if (!ctx || !ctx->arena || !s || s->byte_len > 16777216u) return 0u;
    uint64_t c = (uint64_t)(uintptr_t)ctx;
    uint64_t r = jam_web_aot_arena_str_slice(c, str_val, start_u16, end_u16);
    if (r != 0u) return r;
    size_t need = sizeof(JamArenaStr) + (size_t)s->byte_len + 1u + 16u;
    return jam_arena_ensure_room(ctx->arena, need) ? jam_web_aot_arena_str_slice(c, str_val, start_u16, end_u16) : 0u;
}

typedef struct JamAotProfileCounters {
    uint64_t aot_ic_get, aot_ic_set, aot_ic_call_method, aot_obj_new, aot_closure_new;
    uint64_t aot_jsval_dup, aot_jsval_free, aot_js_binop, aot_js_unop, aot_js_call;
    uint64_t aot_rt_op_total, rt_op_counts[40], qjs_box_str, qjs_val_to_str, str_concat;
    uint64_t web_aot_op_total, web_op_counts[80], arena_alloc;
    uint64_t arena_obj_get, arena_obj_set, arena_arr_push, arena_str_new, arena_str_concat;
} JamAotProfileCounters;
static int g_aot_profile_enabled = 0;
static JamAotProfileCounters g_aot_prof;

static void *prof_arena_alloc(JamArena *a, uint64_t sz, uint64_t al) { g_aot_prof.arena_alloc++; return host_arena_alloc(a, sz, al); }
static void prof_str_concat(JamArena *a, const uint8_t *ap, uint64_t al, const uint8_t *bp, uint64_t bl, const uint8_t **op, uint64_t *ol) { g_aot_prof.str_concat++; host_str_concat(a, ap, al, bp, bl, op, ol); }
static void prof_qjs_val_to_str(JamRequestCtx *c, uint64_t v, const uint8_t **op, uint64_t *ol) { g_aot_prof.qjs_val_to_str++; jam_qjs_bridge_val_to_str(c, v, op, ol); }
static uint64_t prof_qjs_box_str(JamRequestCtx *c, const uint8_t *p, uint64_t l) { g_aot_prof.qjs_box_str++; return jam_qjs_bridge_box_str(c, p, l); }
static int32_t prof_web_aot_op(JamRequestCtx *c, uint32_t op, double an, const uint8_t *ap, uint64_t al, const uint8_t *bp, uint64_t bl, const uint8_t *cp, uint64_t cl, const uint8_t **op2, uint64_t *ol) { g_aot_prof.web_aot_op_total++; if (op < 80u) g_aot_prof.web_op_counts[op]++; return host_web_aot_op(c, op, an, ap, al, bp, bl, cp, cl, op2, ol); }
static uint64_t prof_aot_ic_get(JamRequestCtx *c, uint32_t s, uint64_t o, const uint8_t *n, uint64_t nl) { g_aot_prof.aot_ic_get++; return jam_qjs_bridge_aot_ic_get(c, s, o, n, nl); }
static int32_t prof_aot_ic_set(JamRequestCtx *c, uint32_t s, uint64_t o, const uint8_t *n, uint64_t nl, uint64_t v) { g_aot_prof.aot_ic_set++; return jam_qjs_bridge_aot_ic_set(c, s, o, n, nl, v); }
static uint64_t prof_aot_ic_call_method(JamRequestCtx *c, uint32_t s, uint64_t r, const uint8_t *n, uint64_t nl, uint32_t ac, const uint64_t *av) { g_aot_prof.aot_ic_call_method++; return jam_qjs_bridge_aot_ic_call_method(c, s, r, n, nl, ac, av); }
static uint64_t prof_aot_obj_new(JamRequestCtx *c, uint32_t sh) { g_aot_prof.aot_obj_new++; return jam_qjs_bridge_aot_obj_new(c, sh); }
static uint64_t prof_aot_closure_new(JamRequestCtx *c, void *fn, void *env, int32_t ar) { g_aot_prof.aot_closure_new++; return jam_qjs_bridge_aot_closure_new(c, fn, env, ar); }
static uint64_t prof_aot_jsval_dup(JamRequestCtx *c, uint64_t v) { g_aot_prof.aot_jsval_dup++; return jam_qjs_bridge_aot_jsval_dup(c, v); }
static void prof_aot_jsval_free(JamRequestCtx *c, uint64_t v) { g_aot_prof.aot_jsval_free++; jam_qjs_bridge_aot_jsval_free(c, v); }
static uint64_t prof_aot_js_binop(JamRequestCtx *c, uint32_t op, uint64_t l, uint64_t r) { g_aot_prof.aot_js_binop++; return jam_qjs_bridge_aot_js_binop(c, op, l, r); }
static uint64_t prof_aot_js_unop(JamRequestCtx *c, uint32_t op, uint64_t s) { g_aot_prof.aot_js_unop++; return jam_qjs_bridge_aot_js_unop(c, op, s); }
static uint64_t prof_aot_js_call(JamRequestCtx *c, uint64_t fn, uint64_t tv, uint32_t ac, const uint64_t *av) { g_aot_prof.aot_js_call++; return jam_qjs_bridge_aot_js_call(c, fn, tv, ac, av); }
static uint64_t prof_aot_rt_op(JamRequestCtx *c, uint32_t op, uint64_t a0, uint64_t a1, uint32_t ac, const uint64_t *av) { g_aot_prof.aot_rt_op_total++; if (op < 40u) g_aot_prof.rt_op_counts[op]++; return jam_qjs_bridge_aot_rt_op(c, op, a0, a1, ac, av); }
static uint64_t prof_arena_obj_get_str(JamRequestCtx *c, uint64_t o, const uint8_t *kp, uint32_t kl, uint32_t kh) { g_aot_prof.arena_obj_get++; return host_arena_obj_get_str(c, o, kp, kl, kh); }
static int32_t prof_arena_obj_set_str(JamRequestCtx *c, uint64_t o, const uint8_t *kp, uint32_t kl, uint32_t kh, uint64_t v) { g_aot_prof.arena_obj_set++; return host_arena_obj_set_str(c, o, kp, kl, kh, v); }
static uint32_t prof_arena_arr_push(JamRequestCtx *c, uint64_t a, uint64_t v) { g_aot_prof.arena_arr_push++; return host_arena_arr_push(c, a, v); }
static uint64_t prof_arena_str_new(JamRequestCtx *c, const uint8_t *sp, uint32_t bl) { g_aot_prof.arena_str_new++; return host_arena_str_new(c, sp, bl); }
static uint64_t prof_arena_str_concat(JamRequestCtx *c, const uint8_t *ap, uint32_t al, const uint8_t *bp, uint32_t bl) { g_aot_prof.arena_str_concat++; return host_arena_str_concat(c, ap, al, bp, bl); }

#define JAM_HOST_API_COMMON_SLOTS \
    .abi_version = JAM_AOT_ABI_VERSION, .reserved = 0, \
    .f64_to_str = host_f64_to_str, .i64_to_str = host_i64_to_str, \
    .response_set = host_response_set, .str_eq = host_str_eq, \
    .schedule_resume = host_schedule_resume, .shadow_push = host_shadow_push, \
    .shadow_pop = host_shadow_pop, .throw_error = host_throw_error, \
    .qjs_guard_f64 = jam_qjs_bridge_guard_f64, .qjs_eval_val = jam_qjs_bridge_eval_val, \
    .qjs_add_vals = jam_qjs_bridge_add_vals, .qjs_box_f64 = jam_qjs_bridge_box_f64, \
    .qjs_dispatch_fallback_fetch = jam_qjs_bridge_dispatch_fetch, \
    .throw_timeout = host_throw_timeout, .fmod_f64 = host_fmod_f64, \
    .fill_random = host_fill_random, .crypto_random_uuid = host_crypto_random_uuid, \
    .clock_monotonic_ns = host_clock_monotonic_ns, .clock_wall_ms = host_clock_wall_ms, \
    .suspend_timer = host_suspend_timer, .cancel_op = host_cancel_op, \
    .url_parse_path_and_query = host_url_parse_path_and_query, .urlsp_get = host_urlsp_get, \
    .btoa_str = host_btoa_str, .atob_str = host_atob_str, \
    .str_to_f64 = host_str_to_f64, .json_escape_str = host_json_escape_str, \
    .math_op_f64 = host_math_op_f64, .str_index_of = host_str_index_of, \
    .str_match = host_str_match, .str_slice = host_str_slice, \
    .str_transform = host_str_transform, .str_split_arena = host_str_split_arena, \
    .arena_array_push = host_arena_array_push, .qjs_guard_str = jam_qjs_bridge_guard_str, \
    .qjs_guard_bool = jam_qjs_bridge_guard_bool, .qjs_box_bool = jam_qjs_bridge_box_bool, \
    .qjs_call_export = jam_qjs_bridge_call_export, .suspend_fetch = host_suspend_fetch, \
    .arena_obj_new = host_arena_obj_new, \
    .arena_obj_has_str = host_arena_obj_has_str, \
    .arena_obj_delete_str = host_arena_obj_delete_str, \
    .arena_arr_new = host_arena_arr_new, \
    .arena_arr_pop = host_arena_arr_pop, .arena_arr_get = host_arena_arr_get, \
    .arena_arr_set = host_arena_arr_set, .arena_arr_slice = host_arena_arr_slice, \
    .arena_str_eq = host_arena_str_eq, .arena_str_slice = host_arena_str_slice

static const JamHostApi g_default_host_api = {
    JAM_HOST_API_COMMON_SLOTS,
    .arena_alloc = host_arena_alloc, .str_concat = host_str_concat,
    .qjs_val_to_str = jam_qjs_bridge_val_to_str, .qjs_box_str = jam_qjs_bridge_box_str,
    .web_aot_op = host_web_aot_op,
    .aot_ic_get = jam_qjs_bridge_aot_ic_get, .aot_ic_set = jam_qjs_bridge_aot_ic_set,
    .aot_ic_call_method = jam_qjs_bridge_aot_ic_call_method, .aot_obj_new = jam_qjs_bridge_aot_obj_new,
    .aot_closure_new = jam_qjs_bridge_aot_closure_new, .aot_jsval_dup = jam_qjs_bridge_aot_jsval_dup,
    .aot_jsval_free = jam_qjs_bridge_aot_jsval_free, .aot_js_binop = jam_qjs_bridge_aot_js_binop,
    .aot_js_unop = jam_qjs_bridge_aot_js_unop, .aot_js_call = jam_qjs_bridge_aot_js_call,
    .aot_rt_op = jam_qjs_bridge_aot_rt_op,
    .arena_obj_get_str = host_arena_obj_get_str, .arena_obj_set_str = host_arena_obj_set_str,
    .arena_arr_push = host_arena_arr_push, .arena_str_new = host_arena_str_new,
    .arena_str_concat = host_arena_str_concat,
};

static const JamHostApi g_prof_host_api = {
    JAM_HOST_API_COMMON_SLOTS,
    .arena_alloc = prof_arena_alloc, .str_concat = prof_str_concat,
    .qjs_val_to_str = prof_qjs_val_to_str, .qjs_box_str = prof_qjs_box_str,
    .web_aot_op = prof_web_aot_op,
    .aot_ic_get = prof_aot_ic_get, .aot_ic_set = prof_aot_ic_set,
    .aot_ic_call_method = prof_aot_ic_call_method, .aot_obj_new = prof_aot_obj_new,
    .aot_closure_new = prof_aot_closure_new, .aot_jsval_dup = prof_aot_jsval_dup,
    .aot_jsval_free = prof_aot_jsval_free, .aot_js_binop = prof_aot_js_binop,
    .aot_js_unop = prof_aot_js_unop, .aot_js_call = prof_aot_js_call,
    .aot_rt_op = prof_aot_rt_op,
    .arena_obj_get_str = prof_arena_obj_get_str, .arena_obj_set_str = prof_arena_obj_set_str,
    .arena_arr_push = prof_arena_arr_push, .arena_str_new = prof_arena_str_new,
    .arena_str_concat = prof_arena_str_concat,
};

const JamHostApi *jam_host_api_default(void) {
    return g_aot_profile_enabled ? &g_prof_host_api : &g_default_host_api;
}
void jam_aot_profile_set(int32_t enabled) { g_aot_profile_enabled = enabled ? 1 : 0; if (!g_aot_profile_enabled) memset(&g_aot_prof, 0, sizeof(g_aot_prof)); }
int32_t jam_aot_profile_is_enabled(void) { return g_aot_profile_enabled; }
void jam_aot_profile_reset(void) { memset(&g_aot_prof, 0, sizeof(g_aot_prof)); }

static void prof_append_u64(char *buf, size_t cap, size_t *pos, const char *k, uint64_t v) {
    if (v == 0u || *pos >= cap - 1u) return;
    int n = snprintf(buf + *pos, cap - *pos, ",\"%s\":%llu", k, (unsigned long long)v);
    if (n > 0) { size_t sn = (size_t)n; *pos = (sn < cap - *pos) ? (*pos + sn) : (cap - 1u); }
}

static void prof_append_top_ops(char *buf, size_t cap, size_t *pos, const char *k, const uint64_t *arr, size_t len) {
    if (*pos >= cap - 1u) return;
    uint8_t used[80];
    memset(used, 0, sizeof(used));
    int n = snprintf(buf + *pos, cap - *pos, ",\"%s\":{", k);
    if (n > 0) { size_t sn = (size_t)n; *pos = (sn < cap - *pos) ? (*pos + sn) : (cap - 1u); }
    int first = 1;
    for (int pick = 0; pick < 8; pick++) {
        size_t best_i = len; uint64_t best_v = 0u;
        for (size_t i = 0; i < len && i < 80u; i++) {
            if (!used[i] && arr[i] > best_v) { best_v = arr[i]; best_i = i; }
        }
        if (best_i >= len || best_v == 0u) break;
        used[best_i] = 1u;
        n = snprintf(buf + *pos, cap - *pos, "%s\"%zu\":%llu", first ? "" : ",", best_i, (unsigned long long)best_v);
        if (n > 0) { size_t sn = (size_t)n; *pos = (sn < cap - *pos) ? (*pos + sn) : (cap - 1u); }
        first = 0;
    }
    if (*pos < cap - 1u) buf[(*pos)++] = '}';
}

void jam_aot_profile_dump_stderr(size_t arena_used, size_t req_handles_peak) {
    char buf[2048];
    int n = snprintf(buf, sizeof(buf), "__JAM_AOT_PROF__{\"arena_used\":%zu,\"req_handles_peak\":%zu", arena_used, req_handles_peak);
    size_t pos = (n > 0 && (size_t)n < sizeof(buf)) ? (size_t)n : 0u;
    prof_append_u64(buf, sizeof(buf), &pos, "aot_ic_get", g_aot_prof.aot_ic_get);
    prof_append_u64(buf, sizeof(buf), &pos, "aot_ic_set", g_aot_prof.aot_ic_set);
    prof_append_u64(buf, sizeof(buf), &pos, "aot_ic_call_method", g_aot_prof.aot_ic_call_method);
    prof_append_u64(buf, sizeof(buf), &pos, "aot_obj_new", g_aot_prof.aot_obj_new);
    prof_append_u64(buf, sizeof(buf), &pos, "aot_closure_new", g_aot_prof.aot_closure_new);
    prof_append_u64(buf, sizeof(buf), &pos, "aot_jsval_dup", g_aot_prof.aot_jsval_dup);
    prof_append_u64(buf, sizeof(buf), &pos, "aot_jsval_free", g_aot_prof.aot_jsval_free);
    prof_append_u64(buf, sizeof(buf), &pos, "aot_js_binop", g_aot_prof.aot_js_binop);
    prof_append_u64(buf, sizeof(buf), &pos, "aot_js_unop", g_aot_prof.aot_js_unop);
    prof_append_u64(buf, sizeof(buf), &pos, "aot_js_call", g_aot_prof.aot_js_call);
    prof_append_u64(buf, sizeof(buf), &pos, "aot_rt_op_total", g_aot_prof.aot_rt_op_total);
    if (g_aot_prof.aot_rt_op_total > 0u) prof_append_top_ops(buf, sizeof(buf), &pos, "rt_ops", g_aot_prof.rt_op_counts, 40u);
    prof_append_u64(buf, sizeof(buf), &pos, "qjs_box_str", g_aot_prof.qjs_box_str);
    prof_append_u64(buf, sizeof(buf), &pos, "qjs_val_to_str", g_aot_prof.qjs_val_to_str);
    prof_append_u64(buf, sizeof(buf), &pos, "str_concat", g_aot_prof.str_concat);
    prof_append_u64(buf, sizeof(buf), &pos, "web_aot_op_total", g_aot_prof.web_aot_op_total);
    if (g_aot_prof.web_aot_op_total > 0u) prof_append_top_ops(buf, sizeof(buf), &pos, "web_ops", g_aot_prof.web_op_counts, 80u);
    prof_append_u64(buf, sizeof(buf), &pos, "arena_alloc", g_aot_prof.arena_alloc);
    prof_append_u64(buf, sizeof(buf), &pos, "arena_obj_get", g_aot_prof.arena_obj_get);
    prof_append_u64(buf, sizeof(buf), &pos, "arena_obj_set", g_aot_prof.arena_obj_set);
    prof_append_u64(buf, sizeof(buf), &pos, "arena_arr_push", g_aot_prof.arena_arr_push);
    prof_append_u64(buf, sizeof(buf), &pos, "arena_str_new", g_aot_prof.arena_str_new);
    prof_append_u64(buf, sizeof(buf), &pos, "arena_str_concat", g_aot_prof.arena_str_concat);
    if (pos < sizeof(buf) - 2u) { buf[pos++] = '}'; buf[pos++] = '\n'; }
    ssize_t wn = write(STDERR_FILENO, buf, pos);
    (void)wn;
    jam_aot_profile_reset();
}

/* Compile-time ABI layout lock matching `%JamHostApi`, `%JamRequestCtx`,
 * `%JamFrameEntry`, `%JamQjsThunkEntry`, and `%JamWorkerDescriptor` in `packages/compiler/src/llvm/abi_schema.blood`. */
_Static_assert(offsetof(JamHostApi, arena_alloc) == 8u, "JamHostApi.arena_alloc offset drift");
_Static_assert(offsetof(JamHostApi, schedule_resume) == 56u, "JamHostApi.schedule_resume offset drift");
_Static_assert(offsetof(JamHostApi, throw_timeout) == 144u, "JamHostApi.throw_timeout offset drift");
_Static_assert(offsetof(JamHostApi, fmod_f64) == 152u, "JamHostApi.fmod_f64 offset drift");
_Static_assert(offsetof(JamHostApi, fill_random) == 160u, "JamHostApi.fill_random offset drift");
_Static_assert(offsetof(JamHostApi, crypto_random_uuid) == 168u, "JamHostApi.crypto_random_uuid offset drift");
_Static_assert(offsetof(JamHostApi, clock_monotonic_ns) == 176u, "JamHostApi.clock_monotonic_ns offset drift");
_Static_assert(offsetof(JamHostApi, clock_wall_ms) == 184u, "JamHostApi.clock_wall_ms offset drift");
_Static_assert(offsetof(JamHostApi, suspend_timer) == 192u, "JamHostApi.suspend_timer offset drift");
_Static_assert(offsetof(JamHostApi, cancel_op) == 200u, "JamHostApi.cancel_op offset drift");
_Static_assert(offsetof(JamHostApi, url_parse_path_and_query) == 208u, "JamHostApi.url_parse_path_and_query offset drift");
_Static_assert(offsetof(JamHostApi, urlsp_get) == 216u, "JamHostApi.urlsp_get offset drift");
_Static_assert(offsetof(JamHostApi, btoa_str) == 224u, "JamHostApi.btoa_str offset drift");
_Static_assert(offsetof(JamHostApi, atob_str) == 232u, "JamHostApi.atob_str offset drift");
_Static_assert(offsetof(JamHostApi, str_to_f64) == 240u, "JamHostApi.str_to_f64 offset drift");
_Static_assert(offsetof(JamHostApi, json_escape_str) == 248u, "JamHostApi.json_escape_str offset drift");
_Static_assert(offsetof(JamHostApi, math_op_f64) == 256u, "JamHostApi.math_op_f64 offset drift");
_Static_assert(offsetof(JamHostApi, str_index_of) == 264u, "JamHostApi.str_index_of offset drift");
_Static_assert(offsetof(JamHostApi, str_match) == 272u, "JamHostApi.str_match offset drift");
_Static_assert(offsetof(JamHostApi, str_slice) == 280u, "JamHostApi.str_slice offset drift");
_Static_assert(offsetof(JamHostApi, str_transform) == 288u, "JamHostApi.str_transform offset drift");
_Static_assert(offsetof(JamHostApi, str_split_arena) == 296u, "JamHostApi.str_split_arena offset drift");
_Static_assert(offsetof(JamHostApi, arena_array_push) == 304u, "JamHostApi.arena_array_push offset drift");
_Static_assert(offsetof(JamHostApi, qjs_guard_str) == 312u, "JamHostApi.qjs_guard_str offset drift");
_Static_assert(offsetof(JamHostApi, qjs_guard_bool) == 320u, "JamHostApi.qjs_guard_bool offset drift");
_Static_assert(offsetof(JamHostApi, qjs_box_bool) == 328u, "JamHostApi.qjs_box_bool offset drift");
_Static_assert(offsetof(JamHostApi, web_aot_op) == 336u, "JamHostApi.web_aot_op offset drift");
_Static_assert(offsetof(JamHostApi, qjs_call_export) == 344u, "JamHostApi.qjs_call_export offset drift");
_Static_assert(offsetof(JamHostApi, suspend_fetch) == 352u, "JamHostApi.suspend_fetch offset drift");
_Static_assert(sizeof(JamHostApi) == 568u, "JamHostApi size drift");
_Static_assert(offsetof(JamHostApi, aot_ic_get) == 360u, "JamHostApi.aot_ic_get offset drift");
_Static_assert(offsetof(JamHostApi, aot_js_call) == 432u, "JamHostApi.aot_js_call offset drift");
_Static_assert(offsetof(JamHostApi, aot_rt_op) == 440u, "JamHostApi.aot_rt_op offset drift");
_Static_assert(offsetof(JamHostApi, arena_obj_new) == 448u, "JamHostApi.arena_obj_new offset drift");
_Static_assert(offsetof(JamHostApi, arena_obj_get_str) == 456u, "JamHostApi.arena_obj_get_str offset drift");
_Static_assert(offsetof(JamHostApi, arena_obj_set_str) == 464u, "JamHostApi.arena_obj_set_str offset drift");
_Static_assert(offsetof(JamHostApi, arena_obj_has_str) == 472u, "JamHostApi.arena_obj_has_str offset drift");
_Static_assert(offsetof(JamHostApi, arena_obj_delete_str) == 480u, "JamHostApi.arena_obj_delete_str offset drift");
_Static_assert(offsetof(JamHostApi, arena_arr_new) == 488u, "JamHostApi.arena_arr_new offset drift");
_Static_assert(offsetof(JamHostApi, arena_arr_push) == 496u, "JamHostApi.arena_arr_push offset drift");
_Static_assert(offsetof(JamHostApi, arena_arr_pop) == 504u, "JamHostApi.arena_arr_pop offset drift");
_Static_assert(offsetof(JamHostApi, arena_arr_get) == 512u, "JamHostApi.arena_arr_get offset drift");
_Static_assert(offsetof(JamHostApi, arena_arr_set) == 520u, "JamHostApi.arena_arr_set offset drift");
_Static_assert(offsetof(JamHostApi, arena_arr_slice) == 528u, "JamHostApi.arena_arr_slice offset drift");
_Static_assert(offsetof(JamHostApi, arena_str_new) == 536u, "JamHostApi.arena_str_new offset drift");
_Static_assert(offsetof(JamHostApi, arena_str_concat) == 544u, "JamHostApi.arena_str_concat offset drift");
_Static_assert(offsetof(JamHostApi, arena_str_eq) == 552u, "JamHostApi.arena_str_eq offset drift");
_Static_assert(offsetof(JamHostApi, arena_str_slice) == 560u, "JamHostApi.arena_str_slice offset drift");
_Static_assert(offsetof(JamRequestCtx, arena) == 0u, "JamRequestCtx.arena offset drift");
_Static_assert(offsetof(JamRequestCtx, api) == 8u, "JamRequestCtx.api offset drift");
_Static_assert(offsetof(JamRequestCtx, url_ptr) == 32u, "JamRequestCtx.url_ptr offset drift");
_Static_assert(offsetof(JamRequestCtx, pending_frame) == 104u, "JamRequestCtx.pending_frame offset drift");
_Static_assert(offsetof(JamRequestCtx, pending_lo) == 120u, "JamRequestCtx.pending_lo offset drift");
_Static_assert(offsetof(JamRequestCtx, pending_tag) == 136u, "JamRequestCtx.pending_tag offset drift");
_Static_assert(offsetof(JamRequestCtx, shadow_depth) == 164u, "JamRequestCtx.shadow_depth offset drift");
_Static_assert(offsetof(JamRequestCtx, shadow_stack) == 168u, "JamRequestCtx.shadow_stack offset drift");
_Static_assert(offsetof(JamRequestCtx, interrupt_flag) == 448u, "JamRequestCtx.interrupt_flag offset drift");
_Static_assert(offsetof(JamRequestCtx, sched_outbox) == 472u, "JamRequestCtx.sched_outbox offset drift");
_Static_assert(offsetof(JamRequestCtx, req_headers_ptr) == 480u, "JamRequestCtx.req_headers_ptr offset drift");
_Static_assert(offsetof(JamRequestCtx, req_headers_len) == 488u, "JamRequestCtx.req_headers_len offset drift");
_Static_assert(offsetof(JamRequestCtx, res_headers_ptr) == 496u, "JamRequestCtx.res_headers_ptr offset drift");
_Static_assert(offsetof(JamRequestCtx, res_headers_len) == 504u, "JamRequestCtx.res_headers_len offset drift");
_Static_assert(sizeof(JamRequestCtx) == 616u && offsetof(JamRequestCtx, aot_trampoline_ptr) == 536u && offsetof(JamRequestCtx, proto_epoch_ptr) == 544u && offsetof(JamRequestCtx, stack_limit) == 552u, "JamRequestCtx v8 size drift");
_Static_assert(offsetof(JamRequestCtx, cached_shapes) == 560u && offsetof(JamRequestCtx, pgo_sites) == 568u && offsetof(JamRequestCtx, cached_shape_count) == 576u && offsetof(JamRequestCtx, pgo_site_count) == 580u && offsetof(JamRequestCtx, abi_v7_flags) == 584u && offsetof(JamRequestCtx, pad3) == 588u, "JamRequestCtx v7 field offset drift");
_Static_assert(offsetof(JamRequestCtx, mod_cell_vals) == 592u && offsetof(JamRequestCtx, mod_cell_len) == 600u && offsetof(JamRequestCtx, in_module_init) == 604u && offsetof(JamRequestCtx, class_proto_ptr) == 608u, "JamRequestCtx v8 field offset drift");
_Static_assert(sizeof(JamArenaCell) == 8u && offsetof(JamArenaCell, val) == 0u, "JamArenaCell layout drift");
_Static_assert(sizeof(JamArenaClo) == 24u && offsetof(JamArenaClo, fn_ptr) == 0u && offsetof(JamArenaClo, cflags) == 8u && offsetof(JamArenaClo, cap_count) == 12u && offsetof(JamArenaClo, qjs_mat) == 16u, "JamArenaClo layout drift");
_Static_assert(sizeof(JamArenaStr) == 16u && offsetof(JamArenaStr, byte_len) == 0u && offsetof(JamArenaStr, utf16_flags) == 4u && offsetof(JamArenaStr, qjs_mat) == 8u, "JamArenaStr layout drift");
_Static_assert(sizeof(JamArenaArr) == 24u && offsetof(JamArenaArr, data) == 0u && offsetof(JamArenaArr, len) == 8u && offsetof(JamArenaArr, cap) == 12u && offsetof(JamArenaArr, qjs_mat) == 16u, "JamArenaArr layout drift");
_Static_assert(sizeof(JamArenaPropKey) == 16u && offsetof(JamArenaPropKey, name_ptr) == 0u && offsetof(JamArenaPropKey, name_len) == 8u && offsetof(JamArenaPropKey, name_hash) == 12u, "JamArenaPropKey layout drift");
_Static_assert(sizeof(JamArenaObj) == 48u && offsetof(JamArenaObj, shape_id) == 0u && offsetof(JamArenaObj, prop_len) == 4u && offsetof(JamArenaObj, prop_cap) == 8u && offsetof(JamArenaObj, class_tag) == 12u && offsetof(JamArenaObj, proto_val) == 16u && offsetof(JamArenaObj, qjs_mat) == 24u && offsetof(JamArenaObj, keys_ptr) == 32u && offsetof(JamArenaObj, vals_ptr) == 40u, "JamArenaObj layout drift");
_Static_assert(sizeof(JamPgoSite) == 32u && offsetof(JamPgoSite, hit_count) == 0u && offsetof(JamPgoSite, target_id) == 8u && offsetof(JamPgoSite, kind) == 16u && offsetof(JamPgoSite, flags) == 20u && offsetof(JamPgoSite, alt_target) == 24u && offsetof(JamPgoSite, alt_hits) == 28u, "JamPgoSite layout drift");
_Static_assert(offsetof(JamRequestCtx, ic_table) == 512u && offsetof(JamRequestCtx, shape_table) == 520u && offsetof(JamRequestCtx, ic_site_count) == 528u && offsetof(JamRequestCtx, shape_count) == 532u, "JamRequestCtx v6 offset drift");
_Static_assert(sizeof(JamIcSlot) == 72u && offsetof(JamIcSlot, shape) == 0u && offsetof(JamIcSlot, prop_idx) == 8u && offsetof(JamIcSlot, kind) == 12u && offsetof(JamIcSlot, proto_epoch) == 14u && offsetof(JamIcSlot, atom) == 64u && offsetof(JamIcSlot, next_evict) == 68u && sizeof(JamAotShapeDesc) == 40u, "Jam AOT v6 aux size drift");
_Static_assert(offsetof(JamAotFetchReq, url_len) == 32u, "JamAotFetchReq.url_len offset drift");
_Static_assert(sizeof(JamAotFetchReq) == 64u, "JamAotFetchReq size drift");
_Static_assert(offsetof(JamSchedEvent, kind) == 0u, "JamSchedEvent.kind offset drift");
_Static_assert(offsetof(JamSchedEvent, stream_id) == 4u, "JamSchedEvent.stream_id offset drift");
_Static_assert(offsetof(JamSchedEvent, op_id) == 8u, "JamSchedEvent.op_id offset drift");
_Static_assert(offsetof(JamSchedEvent, aux) == 12u, "JamSchedEvent.aux offset drift");
_Static_assert(offsetof(JamSchedEvent, wake_at_ns) == 16u, "JamSchedEvent.wake_at_ns offset drift");
_Static_assert(offsetof(JamSchedEvent, p1) == 24u, "JamSchedEvent.p1 offset drift");
_Static_assert(offsetof(JamSchedEvent, p2) == 32u, "JamSchedEvent.p2 offset drift");
_Static_assert(offsetof(JamSchedEvent, lo) == 40u, "JamSchedEvent.lo offset drift");
_Static_assert(offsetof(JamSchedEvent, hi) == 48u, "JamSchedEvent.hi offset drift");
_Static_assert(sizeof(JamSchedEvent) == 56u, "JamSchedEvent size drift");
_Static_assert(sizeof(JamFrameEntry) == 32u, "JamFrameEntry size drift");
_Static_assert(sizeof(JamQjsThunkEntry) == 24u, "JamQjsThunkEntry size drift");
_Static_assert(sizeof(JamWorkerDescriptor) == 104u && offsetof(JamWorkerDescriptor, ic_site_count) == 76u && offsetof(JamWorkerDescriptor, shape_table) == 80u && offsetof(JamWorkerDescriptor, shape_count) == 88u && offsetof(JamWorkerDescriptor, module_init_fn) == 96u, "JamWorkerDescriptor v5 drift");
_Static_assert(sizeof(JamArena) == 88u && offsetof(JamArena, cur) == 0u && offsetof(JamArena, end) == 8u && offsetof(JamArena, head) == 16u && offsetof(JamArena, current) == 24u && offsetof(JamArena, oom_hit) == 56u && offsetof(JamArena, dyn_mark_escaped) == 60u && offsetof(JamArena, dyn_mark_ptr) == 64u && offsetof(JamArena, dyn_mark_chunk) == 72u && offsetof(JamArena, dyn_mark_depth) == 80u && offsetof(JamArena, dyn_mark_pad) == 84u, "JamArena layout drift");
_Static_assert(offsetof(JamArenaChunk, next) == 0u && offsetof(JamArenaChunk, capacity) == 8u && offsetof(JamArenaChunk, used) == 16u && offsetof(JamArenaChunk, data) == 32u, "JamArenaChunk layout drift");
