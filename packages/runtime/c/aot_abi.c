#include "aot_abi.h"
#include "os_shim.h"
#include "qjs_adapter.h"
#include "web_qjs.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct JamArenaChunk {
    struct JamArenaChunk *next;
    size_t capacity;
    size_t used;
    size_t pad;
    unsigned char data[];
} JamArenaChunk;

struct JamArena {
    JamArenaChunk *head;
    JamArenaChunk *current;
    size_t initial_bytes;
    size_t max_bytes;
    size_t total_capacity;
    size_t total_used;
    int32_t oom_hit;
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
    arena->head = first;
    arena->current = first;
    arena->initial_bytes = initial_bytes;
    arena->max_bytes = max_bytes;
    arena->total_capacity = initial_bytes;
    arena->total_used = 0;
    return arena;
}

void *jam_arena_alloc(JamArena *arena, size_t size, size_t align) {
    if (!arena || size == 0) {
        return NULL;
    }
    if (align == 0) {
        align = 8;
    }

    JamArenaChunk *chunk = arena->current;
    size_t offset = chunk_aligned_offset(chunk, align);
    if (offset <= chunk->capacity && size <= chunk->capacity - offset) {
        chunk->used = offset + size;
        arena->total_used += size;
        return chunk->data + offset;
    }

    while (chunk->next != NULL) {
        chunk = chunk->next;
        offset = chunk_aligned_offset(chunk, align);
        if (offset <= chunk->capacity && size <= chunk->capacity - offset) {
            arena->current = chunk;
            chunk->used = offset + size;
            arena->total_used += size;
            return chunk->data + offset;
        }
    }

    if (size > arena->max_bytes || align > arena->max_bytes - size) {
        arena->oom_hit = 1;
        return NULL;
    }
    size_t min_needed = size + align;
    size_t next_cap = chunk->capacity <= (SIZE_MAX / 2) ? (chunk->capacity * 2) : arena->max_bytes;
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
    chunk->next = fresh;
    arena->current = fresh;
    arena->total_capacity += next_cap;
    offset = chunk_aligned_offset(fresh, align);
    if (offset > fresh->capacity || size > fresh->capacity - offset) {
        arena->oom_hit = 1;
        return NULL;
    }
    fresh->used = offset + size;
    arena->total_used += size;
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
    arena->total_used = 0;
    arena->oom_hit = 0;
}

size_t jam_arena_used(const JamArena *arena) {
    return arena ? arena->total_used : 0;
}

int32_t jam_arena_oom(const JamArena *arena) {
    return arena ? arena->oom_hit : 0;
}

int32_t jam_arena_contains(const JamArena *arena, const void *ptr, size_t len) {
    if (!arena || !ptr || len == 0) {
        return 0;
    }
    uintptr_t start = (uintptr_t)ptr;
    if (start > UINTPTR_MAX - (uintptr_t)len) {
        return 0;
    }
    uintptr_t end = start + (uintptr_t)len;
    for (const JamArenaChunk *c = arena->head; c != NULL; c = c->next) {
        uintptr_t cstart = (uintptr_t)c->data;
        uintptr_t cend = cstart + (uintptr_t)c->used;
        if (start >= cstart && end <= cend) {
            return 1;
        }
    }
    return 0;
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

static void host_str_concat(
    JamArena *arena,
    const uint8_t *a_ptr, uint64_t a_len,
    const uint8_t *b_ptr, uint64_t b_len,
    const uint8_t **out_ptr, uint64_t *out_len
) {
    if (!a_ptr) a_len = 0;
    if (!b_ptr) b_len = 0;
    if (a_len > (uint64_t)SIZE_MAX || b_len > (uint64_t)SIZE_MAX - a_len) {
        *out_ptr = (const uint8_t *)"";
        *out_len = 0;
        return;
    }
    uint64_t total = a_len + b_len;
    if (total == 0) {
        *out_ptr = (const uint8_t *)"";
        *out_len = 0;
        return;
    }
    uint8_t *buf = (uint8_t *)jam_arena_alloc(arena, (size_t)total, 1);
    if (!buf) {
        *out_ptr = (const uint8_t *)"";
        *out_len = 0;
        return;
    }
    if (a_len > 0) {
        memcpy(buf, a_ptr, (size_t)a_len);
    }
    if (b_len > 0) {
        memcpy(buf + a_len, b_ptr, (size_t)b_len);
    }
    *out_ptr = buf;
    *out_len = total;
}

static int format_i64_ascii(char *dst, int64_t val) {
    char rev[24];
    int rlen = 0;
    uint64_t u;
    int neg = 0;
    if (val < 0) {
        neg = 1;
        /* Avoid signed overflow for INT64_MIN. */
        u = (uint64_t)(-(val + 1)) + 1u;
    } else {
        u = (uint64_t)val;
    }
    if (u == 0u) {
        dst[0] = '0';
        return 1;
    }
    while (u > 0u) {
        rev[rlen++] = (char)('0' + (char)(u % 10u));
        u /= 10u;
    }
    int pos = 0;
    if (neg) {
        dst[pos++] = '-';
    }
    while (rlen > 0) {
        dst[pos++] = rev[--rlen];
    }
    return pos;
}

static void host_f64_to_str(
    JamArena *arena,
    double val,
    const uint8_t **out_ptr, uint64_t *out_len
) {
    char tmp[64];
    int n = 0;
    if (isnan(val)) {
        memcpy(tmp, "NaN", 3);
        n = 3;
    } else if (isinf(val)) {
        if (val < 0) {
            memcpy(tmp, "-Infinity", 9);
            n = 9;
        } else {
            memcpy(tmp, "Infinity", 8);
            n = 8;
        }
    } else if (fabs(val) < 1e15 && val == (double)(int64_t)val) {
        n = format_i64_ascii(tmp, (int64_t)val);
    } else {
        n = snprintf(tmp, sizeof(tmp), "%.15g", val);
    }
    if (n <= 0) {
        *out_ptr = (const uint8_t *)"0";
        *out_len = 1;
        return;
    }
    uint8_t *buf = (uint8_t *)jam_arena_alloc(arena, (size_t)n, 1);
    if (!buf) {
        *out_ptr = (const uint8_t *)"";
        *out_len = 0;
        return;
    }
    memcpy(buf, tmp, (size_t)n);
    *out_ptr = buf;
    *out_len = (uint64_t)n;
}

static void host_i64_to_str(
    JamArena *arena,
    int64_t val,
    const uint8_t **out_ptr, uint64_t *out_len
) {
    char tmp[32];
    int n = format_i64_ascii(tmp, val);
    if (n <= 0) {
        *out_ptr = (const uint8_t *)"0";
        *out_len = 1;
        return;
    }
    uint8_t *buf = (uint8_t *)jam_arena_alloc(arena, (size_t)n, 1);
    if (!buf) {
        *out_ptr = (const uint8_t *)"";
        *out_len = 0;
        return;
    }
    memcpy(buf, tmp, (size_t)n);
    *out_ptr = buf;
    *out_len = (uint64_t)n;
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
    if (a_len != b_len) {
        return 0;
    }
    if (a_len == 0) {
        return 1;
    }
    if (!a_ptr || !b_ptr) {
        return 0;
    }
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
    if (!ctx || ctx->has_exception || ctx->is_timeout) {
        return;
    }
    ctx->pending_frame = frame;
    ctx->pending_fn = resume_fn;
    ctx->pending_tag = tag;
    ctx->pending_lo = lo;
    ctx->pending_hi = hi;
    ctx->has_pending = 1;
}

static void host_shadow_push(JamRequestCtx *ctx, uint32_t frame_id) {
    if (!ctx || ctx->shadow_depth >= JAM_SHADOW_STACK_MAX) {
        return;
    }
    ctx->shadow_stack[ctx->shadow_depth++] = frame_id;
}

static void host_shadow_pop(JamRequestCtx *ctx) {
    if (!ctx || ctx->shadow_depth == 0) {
        return;
    }
    ctx->shadow_depth--;
}

static void host_throw_error(JamRequestCtx *ctx, const uint8_t *msg_ptr, uint64_t msg_len) {
    if (!ctx || ctx->has_exception || ctx->is_timeout) {
        return;
    }
    char tmp[512];
    uint64_t eff_len = msg_ptr ? msg_len : 0u;
    size_t n = eff_len < sizeof(tmp) - 1 ? (size_t)eff_len : sizeof(tmp) - 1;
    if (n > 0) {
        memcpy(tmp, msg_ptr, n);
    }
    tmp[n] = '\0';
    jam_qjs_format_merged_stack(ctx, tmp, NULL);
}

static void host_throw_timeout(JamRequestCtx *ctx) {
    if (!ctx) {
        return;
    }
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

static int32_t host_cancel_op(JamRequestCtx *ctx, uint32_t op_id) {
    if (!ctx || !ctx->sched_outbox || op_id == 0) {
        return -1;
    }
    if (jam_sched_outbox_cancel_undrained_arm(
            ctx->sched_outbox, JAM_SCHED_EV_ARM_AOT_TIMER, ctx->stream_id, op_id)) {
        return 0;
    }
    JamSchedEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = JAM_SCHED_EV_CANCEL_AOT_OP;
    ev.stream_id = ctx->stream_id;
    ev.op_id = op_id;
    return jam_sched_outbox_push(ctx->sched_outbox, &ev) == 0 ? 0 : -1;
}

static uint32_t abi_rd_u32_le(const uint8_t *p) {
    return (uint32_t)p[0]
        | ((uint32_t)p[1] << 8)
        | ((uint32_t)p[2] << 16)
        | ((uint32_t)p[3] << 24);
}

static int32_t host_url_parse_path_and_query(
    JamRequestCtx *ctx,
    const uint8_t *input_ptr, uint64_t input_len,
    const uint8_t *base_ptr, uint64_t base_len,
    const uint8_t **out_path_ptr, uint64_t *out_path_len,
    const uint8_t **out_search_ptr, uint64_t *out_search_len
) {
    if (!out_path_ptr || !out_path_len || !out_search_ptr || !out_search_len) {
        return -1;
    }
    *out_path_ptr = (const uint8_t *)"";
    *out_path_len = 0;
    *out_search_ptr = (const uint8_t *)"";
    *out_search_len = 0;
    if (!ctx || !ctx->arena || ctx->has_exception || ctx->is_timeout) {
        return -1;
    }
    if (!input_ptr) input_len = 0;
    if (!base_ptr) base_len = 0;
    if (input_len > (uint64_t)SIZE_MAX || base_len > (uint64_t)SIZE_MAX) {
        static const char kErr[] = "TypeError: Invalid URL";
        host_throw_error(ctx, (const uint8_t *)kErr, sizeof(kErr) - 1u);
        return -1;
    }

    uint32_t has_base = (base_ptr != NULL && base_len > 0) ? 1u : 0u;
    uint8_t stack_buf[1024];
    uint8_t *buf = stack_buf;
    size_t cap = sizeof(stack_buf);
    uint64_t needed = 0;
    int32_t rc = jam_web_url_parse(
        input_ptr ? input_ptr : (const uint8_t *)"", (size_t)input_len,
        has_base, base_ptr ? base_ptr : (const uint8_t *)"", (size_t)base_len,
        buf, cap, &needed, 1u
    );
    if (rc == -2 && needed > cap && needed <= 16u * 1024u * 1024u) {
        buf = (uint8_t *)malloc((size_t)needed);
        if (!buf) {
            return -1;
        }
        cap = (size_t)needed;
        rc = jam_web_url_parse(
            input_ptr ? input_ptr : (const uint8_t *)"", (size_t)input_len,
            has_base, base_ptr ? base_ptr : (const uint8_t *)"", (size_t)base_len,
            buf, cap, &needed, 1u
        );
    }
    if (rc != 0 || needed > cap) {
        if (buf != stack_buf) free(buf);
        static const char kErr[] = "TypeError: Invalid URL";
        host_throw_error(ctx, (const uint8_t *)kErr, sizeof(kErr) - 1u);
        return -1;
    }

    size_t total = (size_t)needed;
    size_t off = 0;
    const uint8_t *path_src = NULL;
    size_t path_len = 0;
    const uint8_t *search_src = NULL;
    size_t search_len = 0;
    for (int field = 0; field < 11; field++) {
        if (off + 4u > total) {
            if (buf != stack_buf) free(buf);
            static const char kErr[] = "TypeError: Invalid URL";
            host_throw_error(ctx, (const uint8_t *)kErr, sizeof(kErr) - 1u);
            return -1;
        }
        uint32_t flen = abi_rd_u32_le(buf + off);
        off += 4u;
        if ((size_t)flen > total - off) {
            if (buf != stack_buf) free(buf);
            static const char kErr[] = "TypeError: Invalid URL";
            host_throw_error(ctx, (const uint8_t *)kErr, sizeof(kErr) - 1u);
            return -1;
        }
        if (field == 8) {
            path_src = buf + off;
            path_len = (size_t)flen;
        } else if (field == 9) {
            search_src = buf + off;
            search_len = (size_t)flen;
        }
        off += (size_t)flen;
    }

    if (path_len > 0 && path_src) {
        uint8_t *pcopy = (uint8_t *)jam_arena_alloc(ctx->arena, path_len, 1u);
        if (!pcopy) {
            if (buf != stack_buf) free(buf);
            return -1;
        }
        memcpy(pcopy, path_src, path_len);
        *out_path_ptr = pcopy;
        *out_path_len = (uint64_t)path_len;
    }
    if (search_len > 0 && search_src) {
        uint8_t *scopy = (uint8_t *)jam_arena_alloc(ctx->arena, search_len, 1u);
        if (!scopy) {
            if (buf != stack_buf) free(buf);
            return -1;
        }
        memcpy(scopy, search_src, search_len);
        *out_search_ptr = scopy;
        *out_search_len = (uint64_t)search_len;
    }
    if (buf != stack_buf) free(buf);
    return 0;
}

static int32_t host_urlsp_get(
    JamRequestCtx *ctx,
    const uint8_t *search_ptr, uint64_t search_len,
    const uint8_t *key_ptr, uint64_t key_len,
    const uint8_t **out_ptr, uint64_t *out_len
) {
    if (!out_ptr || !out_len) {
        return 0;
    }
    *out_ptr = (const uint8_t *)"";
    *out_len = 0;
    if (!ctx || !ctx->arena || ctx->has_exception || ctx->is_timeout) {
        return 0;
    }
    if (!search_ptr || search_len == 0) {
        return 0;
    }
    if (!key_ptr) key_len = 0;
    if (search_len > (uint64_t)SIZE_MAX || key_len > (uint64_t)SIZE_MAX) {
        return 0;
    }

    uint8_t stack_buf[1024];
    uint8_t *buf = stack_buf;
    size_t cap = sizeof(stack_buf);
    uint64_t needed = 0;
    int32_t rc = jam_web_urlsp_parse(search_ptr, (size_t)search_len, buf, cap, &needed, 1u);
    if (rc == -2 && needed > cap && needed <= 16u * 1024u * 1024u) {
        buf = (uint8_t *)malloc((size_t)needed);
        if (!buf) {
            return 0;
        }
        cap = (size_t)needed;
        rc = jam_web_urlsp_parse(search_ptr, (size_t)search_len, buf, cap, &needed, 1u);
    }
    if (rc != 0 || needed > cap || needed < 4u) {
        if (buf != stack_buf) free(buf);
        return 0;
    }

    size_t total = (size_t)needed;
    uint32_t count = abi_rd_u32_le(buf);
    size_t off = 4u;
    for (uint32_t i = 0; i < count; i++) {
        if (off + 4u > total) break;
        uint32_t klen = abi_rd_u32_le(buf + off);
        off += 4u;
        if ((size_t)klen > total - off) break;
        const uint8_t *ksrc = buf + off;
        off += (size_t)klen;
        if (off + 4u > total) break;
        uint32_t vlen = abi_rd_u32_le(buf + off);
        off += 4u;
        if ((size_t)vlen > total - off) break;
        const uint8_t *vsrc = buf + off;
        off += (size_t)vlen;

        if ((uint64_t)klen == key_len && (key_len == 0 || memcmp(ksrc, key_ptr, (size_t)klen) == 0)) {
            if (vlen > 0) {
                uint8_t *vcopy = (uint8_t *)jam_arena_alloc(ctx->arena, (size_t)vlen, 1u);
                if (vcopy) {
                    memcpy(vcopy, vsrc, (size_t)vlen);
                    *out_ptr = vcopy;
                    *out_len = (uint64_t)vlen;
                }
            }
            if (buf != stack_buf) free(buf);
            return 1;
        }
    }
    if (buf != stack_buf) free(buf);
    return 0;
}

static int utf8_latin1_to_utf16le(
    const uint8_t *in_ptr, size_t slen,
    uint8_t *u16, size_t *out_len
) {
    size_t u16_len = 0;
    size_t i = 0;
    while (i < slen) {
        uint8_t b0 = in_ptr[i++];
        uint32_t cp = 0;
        if (b0 < 0x80u) {
            cp = b0;
        } else if ((b0 & 0xE0u) == 0xC0u) {
            if (i >= slen) return -1;
            uint8_t b1 = in_ptr[i++];
            if ((b1 & 0xC0u) != 0x80u) return -1;
            cp = ((uint32_t)(b0 & 0x1Fu) << 6) | (uint32_t)(b1 & 0x3Fu);
            if (cp < 0x80u || cp > 0xFFu) return -1;
        } else {
            return -1;
        }
        u16[u16_len++] = (uint8_t)(cp & 0xFFu);
        u16[u16_len++] = 0u;
    }
    *out_len = u16_len;
    return 0;
}

static void host_btoa_str(
    JamRequestCtx *ctx,
    const uint8_t *in_ptr, uint64_t in_len,
    const uint8_t **out_ptr, uint64_t *out_len
) {
    if (!out_ptr || !out_len) {
        return;
    }
    *out_ptr = (const uint8_t *)"";
    *out_len = 0;
    if (!ctx || !ctx->arena || ctx->has_exception || ctx->is_timeout || !in_ptr || in_len == 0) {
        return;
    }
    if (in_len > 8u * 1024u * 1024u) {
        static const char kErr[] = "InvalidCharacterError: btoa input too large";
        host_throw_error(ctx, (const uint8_t *)kErr, sizeof(kErr) - 1u);
        return;
    }

    size_t slen = (size_t)in_len;
    size_t u16_cap = slen * 2u;
    uint8_t stack_u16[512];
    uint8_t *u16 = (u16_cap <= sizeof(stack_u16)) ? stack_u16 : (uint8_t *)malloc(u16_cap);
    if (!u16) {
        return;
    }
    size_t u16_len = 0;
    if (utf8_latin1_to_utf16le(in_ptr, slen, u16, &u16_len) != 0) {
        if (u16 != stack_u16) free(u16);
        static const char kErr[] = "InvalidCharacterError: The string to be encoded contains characters outside of the Latin1 range.";
        host_throw_error(ctx, (const uint8_t *)kErr, sizeof(kErr) - 1u);
        return;
    }

    size_t b64_cap = ((u16_len / 2u + 2u) / 3u) * 4u + 16u;
    uint8_t stack_b64[512];
    uint8_t *b64 = (b64_cap <= sizeof(stack_b64)) ? stack_b64 : (uint8_t *)malloc(b64_cap);
    if (!b64) {
        if (u16 != stack_u16) free(u16);
        return;
    }
    uint64_t out_n = 0;
    int32_t rc = jam_web_btoa_utf16(u16, u16_len, b64, b64_cap, &out_n, 1u);
    if (rc == -2 && out_n > b64_cap && out_n <= 16u * 1024u * 1024u) {
        if (b64 != stack_b64) free(b64);
        b64_cap = (size_t)out_n;
        b64 = (uint8_t *)malloc(b64_cap);
        if (!b64) {
            if (u16 != stack_u16) free(u16);
            return;
        }
        rc = jam_web_btoa_utf16(u16, u16_len, b64, b64_cap, &out_n, 1u);
    }
    if (u16 != stack_u16) free(u16);
    if (rc != 0 || out_n > b64_cap) {
        if (b64 != stack_b64) free(b64);
        static const char kErr[] = "InvalidCharacterError: The string to be encoded contains characters outside of the Latin1 range.";
        host_throw_error(ctx, (const uint8_t *)kErr, sizeof(kErr) - 1u);
        return;
    }
    if (out_n > 0) {
        uint8_t *copy = (uint8_t *)jam_arena_alloc(ctx->arena, (size_t)out_n, 1u);
        if (copy) {
            memcpy(copy, b64, (size_t)out_n);
            *out_ptr = copy;
            *out_len = out_n;
        }
    }
    if (b64 != stack_b64) free(b64);
}

static void host_atob_str(
    JamRequestCtx *ctx,
    const uint8_t *in_ptr, uint64_t in_len,
    const uint8_t **out_ptr, uint64_t *out_len
) {
    if (!out_ptr || !out_len) {
        return;
    }
    *out_ptr = (const uint8_t *)"";
    *out_len = 0;
    if (!ctx || !ctx->arena || ctx->has_exception || ctx->is_timeout || !in_ptr || in_len == 0) {
        return;
    }
    if (in_len > 8u * 1024u * 1024u) {
        static const char kErr[] = "InvalidCharacterError: atob input too large";
        host_throw_error(ctx, (const uint8_t *)kErr, sizeof(kErr) - 1u);
        return;
    }

    size_t slen = (size_t)in_len;
    size_t u16_cap = slen * 2u;
    uint8_t stack_u16[512];
    uint8_t *u16 = (u16_cap <= sizeof(stack_u16)) ? stack_u16 : (uint8_t *)malloc(u16_cap);
    if (!u16) {
        return;
    }
    size_t u16_len = 0;
    if (utf8_latin1_to_utf16le(in_ptr, slen, u16, &u16_len) != 0) {
        if (u16 != stack_u16) free(u16);
        static const char kErr[] = "InvalidCharacterError: The string to be decoded is not correctly encoded.";
        host_throw_error(ctx, (const uint8_t *)kErr, sizeof(kErr) - 1u);
        return;
    }

    size_t raw_cap = u16_len + 16u;
    uint8_t stack_raw[512];
    uint8_t *raw = (raw_cap <= sizeof(stack_raw)) ? stack_raw : (uint8_t *)malloc(raw_cap);
    if (!raw) {
        if (u16 != stack_u16) free(u16);
        return;
    }
    uint64_t out_n = 0;
    int32_t rc = jam_web_atob_utf16(u16, u16_len, raw, raw_cap, &out_n, 1u);
    if (rc == -2 && out_n > raw_cap && out_n <= 16u * 1024u * 1024u) {
        if (raw != stack_raw) free(raw);
        raw_cap = (size_t)out_n;
        raw = (uint8_t *)malloc(raw_cap);
        if (!raw) {
            if (u16 != stack_u16) free(u16);
            return;
        }
        rc = jam_web_atob_utf16(u16, u16_len, raw, raw_cap, &out_n, 1u);
    }
    if (u16 != stack_u16) free(u16);
    if (rc != 0 || out_n > raw_cap) {
        if (raw != stack_raw) free(raw);
        static const char kErr[] = "InvalidCharacterError: The string to be decoded is not correctly encoded.";
        host_throw_error(ctx, (const uint8_t *)kErr, sizeof(kErr) - 1u);
        return;
    }
    /* jam_web_atob_utf16 already encodes decoded Latin-1 bytes as UTF-8. */
    if (out_n > 0) {
        uint8_t *copy = (uint8_t *)jam_arena_alloc(ctx->arena, (size_t)out_n, 1u);
        if (copy) {
            memcpy(copy, raw, (size_t)out_n);
            *out_ptr = copy;
            *out_len = out_n;
        }
    }
    if (raw != stack_raw) free(raw);
}

static int is_js_ascii_ws(uint8_t b) {
    return b == ' ' || b == '\t' || b == '\n' || b == '\r' || b == '\v' || b == '\f';
}

static double host_str_to_f64(const uint8_t *ptr, uint64_t len) {
    if (!ptr || len == 0) {
        return 0.0;
    }
    uint64_t s = 0;
    uint64_t e = len;
    while (s < e && is_js_ascii_ws(ptr[s])) s++;
    while (e > s && is_js_ascii_ws(ptr[e - 1u])) e--;
    if (s == e) {
        return 0.0;
    }
    uint64_t tlen = e - s;
    if (tlen == 8u && memcmp(ptr + s, "Infinity", 8u) == 0) {
        return INFINITY;
    }
    if (tlen == 9u && memcmp(ptr + s, "+Infinity", 9u) == 0) {
        return INFINITY;
    }
    if (tlen == 9u && memcmp(ptr + s, "-Infinity", 9u) == 0) {
        return -INFINITY;
    }
    if (tlen >= 128u) {
        return NAN;
    }
    uint8_t first = ptr[s];
    if (!((first >= '0' && first <= '9') || first == '.' || first == '+' || first == '-')) {
        return NAN;
    }
    if (tlen >= 2u && ptr[s] == '0') {
        uint8_t pfx = ptr[s + 1u];
        uint32_t base = 0u;
        if (pfx == 'x' || pfx == 'X') base = 16u;
        else if (pfx == 'b' || pfx == 'B') base = 2u;
        else if (pfx == 'o' || pfx == 'O') base = 8u;
        if (base != 0u) {
            if (tlen == 2u) {
                return NAN;
            }
            double acc = 0.0;
            for (uint64_t k = 2u; k < tlen; k++) {
                uint8_t c = ptr[s + k];
                uint32_t d = 99u;
                if (c >= '0' && c <= '9') d = (uint32_t)(c - '0');
                else if (c >= 'a' && c <= 'f') d = (uint32_t)(c - 'a' + 10);
                else if (c >= 'A' && c <= 'F') d = (uint32_t)(c - 'A' + 10);
                if (d >= base) {
                    return NAN;
                }
                acc = acc * (double)base + (double)d;
            }
            return acc;
        }
    }
    char tmp[128];
    memcpy(tmp, ptr + s, (size_t)tlen);
    tmp[tlen] = '\0';
    for (uint64_t k = 0; k < tlen; k++) {
        uint8_t c = (uint8_t)tmp[k];
        if (!((c >= '0' && c <= '9') || c == '.' || c == '+' || c == '-' || c == 'e' || c == 'E')) {
            return NAN;
        }
    }
    char *endp = NULL;
    double v = strtod(tmp, &endp);
    if (!endp || endp != tmp + tlen) {
        return NAN;
    }
    return v;
}

static void host_json_escape_str(
    JamArena *arena,
    const uint8_t *in_ptr, uint64_t in_len,
    const uint8_t **out_ptr, uint64_t *out_len
) {
    if (!out_ptr || !out_len) {
        return;
    }
    *out_ptr = (const uint8_t *)"\"\"";
    *out_len = 2u;
    if (!arena || !in_ptr || in_len == 0) {
        return;
    }
    if (in_len > (uint64_t)(SIZE_MAX / 6u) - 4u) {
        return;
    }
    size_t slen = (size_t)in_len;
    size_t extra = 0;
    for (size_t i = 0; i < slen; i++) {
        uint8_t b = in_ptr[i];
        if (b == '"' || b == '\\' || b == '\b' || b == '\f' || b == '\n' || b == '\r' || b == '\t') {
            extra += 1u;
        } else if (b < 0x20u) {
            extra += 5u;
        }
    }
    size_t total = slen + extra + 2u;
    uint8_t *buf = (uint8_t *)jam_arena_alloc(arena, total, 1u);
    if (!buf) {
        return;
    }
    static const char kHex[] = "0123456789abcdef";
    size_t pos = 0;
    buf[pos++] = '"';
    for (size_t i = 0; i < slen; i++) {
        uint8_t b = in_ptr[i];
        switch (b) {
        case '"':  buf[pos++] = '\\'; buf[pos++] = '"';  break;
        case '\\': buf[pos++] = '\\'; buf[pos++] = '\\'; break;
        case '\b': buf[pos++] = '\\'; buf[pos++] = 'b';  break;
        case '\f': buf[pos++] = '\\'; buf[pos++] = 'f';  break;
        case '\n': buf[pos++] = '\\'; buf[pos++] = 'n';  break;
        case '\r': buf[pos++] = '\\'; buf[pos++] = 'r';  break;
        case '\t': buf[pos++] = '\\'; buf[pos++] = 't';  break;
        default:
            if (b < 0x20u) {
                buf[pos++] = '\\';
                buf[pos++] = 'u';
                buf[pos++] = '0';
                buf[pos++] = '0';
                buf[pos++] = (uint8_t)kHex[(b >> 4) & 0x0Fu];
                buf[pos++] = (uint8_t)kHex[b & 0x0Fu];
            } else {
                buf[pos++] = b;
            }
            break;
        }
    }
    buf[pos++] = '"';
    *out_ptr = buf;
    *out_len = (uint64_t)pos;
}

static double host_math_op_f64(uint32_t op, double x) {
    switch (op) {
    case 0u: /* Math.round */
        if (isnan(x) || isinf(x) || x == 0.0) {
            return x;
        }
        if (x >= -0.5 && x < 0.0) {
            return -0.0;
        }
        if (fabs(x) >= 4503599627370496.0) {
            return x;
        }
        return floor(x + 0.5);
    case 1u: /* Math.floor */
        return floor(x);
    case 2u: /* Math.ceil */
        return ceil(x);
    case 3u: /* Math.trunc */
        return trunc(x);
    case 4u: /* Math.abs */
        return fabs(x);
    default:
        return NAN;
    }
}

static int64_t host_str_index_of(
    const uint8_t *hay_ptr, uint64_t hay_len,
    const uint8_t *needle_ptr, uint64_t needle_len
) {
    if (needle_len == 0u) {
        return 0;
    }
    if (!hay_ptr || !needle_ptr || needle_len > hay_len) {
        return -1;
    }
    if (hay_len > (uint64_t)INT64_MAX) {
        return -1;
    }
    size_t hlen = (size_t)hay_len;
    size_t nlen = (size_t)needle_len;
    size_t limit = hlen - nlen;
    uint8_t first = needle_ptr[0];
    for (size_t i = 0; i <= limit; i++) {
        if (hay_ptr[i] == first && (nlen == 1u || memcmp(hay_ptr + i, needle_ptr, nlen) == 0)) {
            return (int64_t)i;
        }
    }
    return -1;
}

static int32_t host_str_match(
    uint32_t op,
    const uint8_t *hay_ptr, uint64_t hay_len,
    const uint8_t *needle_ptr, uint64_t needle_len
) {
    if (needle_len == 0u) {
        return 1;
    }
    if (!hay_ptr || !needle_ptr || needle_len > hay_len) {
        return 0;
    }
    size_t hlen = (size_t)hay_len;
    size_t nlen = (size_t)needle_len;
    switch (op) {
    case 0u: /* startsWith */
        return memcmp(hay_ptr, needle_ptr, nlen) == 0 ? 1 : 0;
    case 1u: /* endsWith */
        return memcmp(hay_ptr + (hlen - nlen), needle_ptr, nlen) == 0 ? 1 : 0;
    case 2u: /* includes */
        return host_str_index_of(hay_ptr, hay_len, needle_ptr, needle_len) >= 0 ? 1 : 0;
    default:
        return 0;
    }
}

static int64_t clamp_slice_idx(int64_t idx, int64_t len) {
    if (idx < 0) {
        if (idx < -len) {
            return 0;
        }
        return len + idx;
    }
    return idx > len ? len : idx;
}

static void host_str_slice(
    const uint8_t *in_ptr, uint64_t in_len,
    int64_t start, int64_t end, int32_t has_end,
    const uint8_t **out_ptr, uint64_t *out_len
) {
    if (!out_ptr || !out_len) {
        return;
    }
    *out_ptr = (const uint8_t *)"";
    *out_len = 0;
    if (!in_ptr || in_len == 0u || in_len > (uint64_t)INT64_MAX) {
        return;
    }
    int64_t len = (int64_t)in_len;
    int64_t s = clamp_slice_idx(start, len);
    int64_t e = has_end ? clamp_slice_idx(end, len) : len;
    if (e <= s) {
        return;
    }
    *out_ptr = in_ptr + (size_t)s;
    *out_len = (uint64_t)(e - s);
}

static void host_str_transform(
    JamArena *arena, uint32_t op,
    const uint8_t *in_ptr, uint64_t in_len,
    const uint8_t **out_ptr, uint64_t *out_len
) {
    if (!out_ptr || !out_len) {
        return;
    }
    *out_ptr = (const uint8_t *)"";
    *out_len = 0;
    if (!in_ptr || in_len == 0u) {
        return;
    }
    if (op == 0u) { /* trim (zero-copy) */
        uint64_t s = 0;
        uint64_t e = in_len;
        while (s < e && is_js_ascii_ws(in_ptr[s])) s++;
        while (e > s && is_js_ascii_ws(in_ptr[e - 1u])) e--;
        if (e > s) {
            *out_ptr = in_ptr + (size_t)s;
            *out_len = e - s;
        }
        return;
    }
    if (!arena || in_len > (uint64_t)SIZE_MAX) {
        return;
    }
    size_t slen = (size_t)in_len;
    uint8_t *buf = (uint8_t *)jam_arena_alloc(arena, slen, 1u);
    if (!buf) {
        return;
    }
    if (op == 1u) { /* toLowerCase (ASCII) */
        for (size_t i = 0; i < slen; i++) {
            uint8_t b = in_ptr[i];
            buf[i] = (b >= 'A' && b <= 'Z') ? (uint8_t)(b + 32u) : b;
        }
    } else if (op == 2u) { /* toUpperCase (ASCII) */
        for (size_t i = 0; i < slen; i++) {
            uint8_t b = in_ptr[i];
            buf[i] = (b >= 'a' && b <= 'z') ? (uint8_t)(b - 32u) : b;
        }
    } else {
        memcpy(buf, in_ptr, slen);
    }
    *out_ptr = buf;
    *out_len = in_len;
}

static int64_t host_arena_array_push(
    JamArena *arena,
    JamAotArray *arr,
    const void *elem,
    uint64_t elem_size,
    uint64_t elem_align
) {
    if (!arena || !arr || elem_size == 0u || elem_size > (uint64_t)SIZE_MAX) {
        return -1;
    }
    if (arr->len < 0 || arr->cap < 0) {
        return -1;
    }
    size_t esz = (size_t)elem_size;
    size_t ealign = elem_align == 0u ? 8u : (size_t)elem_align;
    if (arr->len >= arr->cap) {
        if (arr->cap > INT64_MAX / 2) {
            return -1;
        }
        int64_t next_cap = arr->cap == 0 ? 8 : arr->cap * 2;
        if ((uint64_t)next_cap > (uint64_t)(SIZE_MAX / esz)) {
            return -1;
        }
        size_t alloc_bytes = (size_t)next_cap * esz;
        void *fresh = jam_arena_alloc(arena, alloc_bytes, ealign);
        if (!fresh) {
            return -1;
        }
        if (arr->data && arr->len > 0) {
            memcpy(fresh, arr->data, (size_t)arr->len * esz);
        }
        arr->data = fresh;
        arr->cap = next_cap;
    }
    if (elem) {
        uint8_t *dst = (uint8_t *)arr->data + (size_t)arr->len * esz;
        memcpy(dst, elem, esz);
    }
    arr->len += 1;
    return arr->len;
}

static void host_str_split_arena(
    JamArena *arena,
    const uint8_t *in_ptr, uint64_t in_len,
    const uint8_t *sep_ptr, uint64_t sep_len,
    JamAotArray *out
) {
    if (!out) {
        return;
    }
    out->data = NULL;
    out->len = 0;
    out->cap = 0;
    if (!arena) {
        return;
    }
    const uint8_t *src = in_ptr ? in_ptr : (const uint8_t *)"";
    uint64_t slen = in_ptr ? in_len : 0u;
    const uint8_t *sep = sep_ptr ? sep_ptr : (const uint8_t *)"";
    uint64_t splen = sep_ptr ? sep_len : 0u;

    if (splen == 0u) {
        for (uint64_t i = 0; i < slen; i++) {
            JamAotStr part = { src + (size_t)i, 1u };
            if (host_arena_array_push(arena, out, &part, sizeof(part), _Alignof(JamAotStr)) < 0) {
                return;
            }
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
            JamAotStr part = { rem > 0 ? (src + (size_t)pos) : (const uint8_t *)"" , rem };
            (void)host_arena_array_push(arena, out, &part, sizeof(part), _Alignof(JamAotStr));
            break;
        }
        uint64_t seg_len = (uint64_t)rel;
        JamAotStr part = { seg_len > 0 ? (src + (size_t)pos) : (const uint8_t *)"", seg_len };
        if (host_arena_array_push(arena, out, &part, sizeof(part), _Alignof(JamAotStr)) < 0) {
            return;
        }
        pos += seg_len + splen;
    }
}

static int32_t host_req_body_read(
    JamRequestCtx *ctx,
    uint8_t *dst_ptr,
    uint64_t dst_cap,
    uint64_t *out_len,
    void *frame,
    JamAsyncResumeFn resume_fn
) {
    if (!ctx || !out_len || ctx->has_exception || ctx->is_timeout) {
        return -1;
    }
    *out_len = 0u;
    if (!ctx->has_req_body) {
        if (!ctx->body_ptr || ctx->req_body_off >= ctx->body_len) {
            return 1;
        }
        if (dst_cap == 0u || !dst_ptr) {
            return 0;
        }
        uint64_t rem = ctx->body_len - ctx->req_body_off;
        uint64_t take = rem < dst_cap ? rem : dst_cap;
        memcpy(dst_ptr, ctx->body_ptr + ctx->req_body_off, (size_t)take);
        ctx->req_body_off += take;
        *out_len = take;
        return 0;
    }
    if (!ctx->sched_outbox || !resume_fn || dst_cap == 0u || dst_cap > (uint64_t)SIZE_MAX) {
        return -1;
    }
    if (!jam_arena_contains(ctx->arena, dst_ptr, (size_t)dst_cap)) {
        return -1;
    }
    JamSchedEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = JAM_SCHED_EV_AOT_REQ_READ;
    ev.stream_id = ctx->stream_id;
    ev.p1 = (uint64_t)(uintptr_t)frame;
    ev.p2 = (uint64_t)(uintptr_t)resume_fn;
    ev.lo = (uint64_t)(uintptr_t)dst_ptr;
    ev.hi = dst_cap;
    if (jam_sched_outbox_push(ctx->sched_outbox, &ev) != 0) {
        return -1;
    }
    ctx->async_pending = 1;
    return JAM_AOT_STREAM_PENDING;
}

static int32_t host_res_stream_open(
    JamRequestCtx *ctx,
    int32_t status,
    const uint8_t *ct_ptr,
    uint64_t ct_len
) {
    if (!ctx || !ctx->sched_outbox || !ctx->arena || ctx->res_ready
        || ctx->res_is_streaming || ctx->has_exception || ctx->is_timeout) {
        return -1;
    }
    static const uint8_t kDefaultCt[] = "application/octet-stream";
    const uint8_t *src_ct = (ct_ptr && ct_len > 0u) ? ct_ptr : kDefaultCt;
    uint64_t eff_len = (ct_ptr && ct_len > 0u) ? ct_len : (sizeof(kDefaultCt) - 1u);
    if (eff_len > 500u) {
        eff_len = 500u;
    }
    uint8_t *copy_ct = (uint8_t *)jam_arena_alloc(ctx->arena, (size_t)eff_len, 1);
    if (!copy_ct) {
        return -1;
    }
    memcpy(copy_ct, src_ct, (size_t)eff_len);
    int32_t eff_status = (status >= 100 && status <= 599) ? status : 200;
    JamSchedEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = JAM_SCHED_EV_AOT_RES_OPEN;
    ev.stream_id = ctx->stream_id;
    ev.aux = (uint32_t)eff_status;
    ev.lo = (uint64_t)(uintptr_t)copy_ct;
    ev.hi = eff_len;
    if (jam_sched_outbox_push(ctx->sched_outbox, &ev) != 0) {
        return -1;
    }
    ctx->res_status = eff_status;
    ctx->res_ct_ptr = copy_ct;
    ctx->res_ct_len = eff_len;
    ctx->res_body_ptr = (const uint8_t *)"";
    ctx->res_body_len = 0u;
    ctx->res_is_streaming = 1;
    ctx->res_ready = 1;
    return 0;
}

static int32_t host_res_stream_write(
    JamRequestCtx *ctx,
    const uint8_t *data_ptr,
    uint64_t data_len,
    void *frame,
    JamAsyncResumeFn resume_fn
) {
    if (!ctx || ctx->res_is_streaming != 1 || ctx->has_exception || ctx->is_timeout
        || !ctx->sched_outbox || !ctx->arena) {
        return -1;
    }
    if (data_len > (uint64_t)SIZE_MAX || (data_len > 0u && !data_ptr)) {
        return -1;
    }
    const uint8_t *eff_ptr = data_ptr;
    if (data_len > 0u && (resume_fn == NULL || !jam_arena_contains(ctx->arena, data_ptr, (size_t)data_len))) {
        uint8_t *copy = (uint8_t *)jam_arena_alloc(ctx->arena, (size_t)data_len, 1);
        if (!copy) {
            return -1;
        }
        memcpy(copy, data_ptr, (size_t)data_len);
        eff_ptr = copy;
    }
    JamSchedEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = JAM_SCHED_EV_AOT_RES_WRITE;
    ev.stream_id = ctx->stream_id;
    ev.p1 = (uint64_t)(uintptr_t)frame;
    ev.p2 = (uint64_t)(uintptr_t)resume_fn;
    ev.lo = data_len > 0u ? (uint64_t)(uintptr_t)eff_ptr : 0u;
    ev.hi = data_len;
    if (jam_sched_outbox_push(ctx->sched_outbox, &ev) != 0) {
        return -1;
    }
    if (resume_fn != NULL) {
        ctx->async_pending = 1;
        return JAM_AOT_STREAM_PENDING;
    }
    return 0;
}

static int32_t host_res_stream_close(JamRequestCtx *ctx) {
    if (!ctx || ctx->res_is_streaming != 1 || ctx->has_exception || ctx->is_timeout || !ctx->sched_outbox) {
        return -1;
    }
    JamSchedEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = JAM_SCHED_EV_AOT_RES_CLOSE;
    ev.stream_id = ctx->stream_id;
    if (jam_sched_outbox_push(ctx->sched_outbox, &ev) != 0) {
        return -1;
    }
    ctx->res_is_streaming = 2;
    return 0;
}

static int32_t host_res_stream_error(JamRequestCtx *ctx, uint32_t err_code) {
    if (!ctx || ctx->res_is_streaming != 1 || !ctx->sched_outbox) {
        return -1;
    }
    JamSchedEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = JAM_SCHED_EV_AOT_RES_ERROR;
    ev.stream_id = ctx->stream_id;
    ev.aux = err_code;
    if (jam_sched_outbox_push(ctx->sched_outbox, &ev) != 0) {
        return -1;
    }
    ctx->res_is_streaming = 2;
    return 0;
}

static const JamHostApi g_default_host_api = {
    .abi_version = JAM_AOT_ABI_VERSION,
    .reserved = 0,
    .arena_alloc = host_arena_alloc,
    .str_concat = host_str_concat,
    .f64_to_str = host_f64_to_str,
    .i64_to_str = host_i64_to_str,
    .response_set = host_response_set,
    .str_eq = host_str_eq,
    .schedule_resume = host_schedule_resume,
    .shadow_push = host_shadow_push,
    .shadow_pop = host_shadow_pop,
    .throw_error = host_throw_error,
    .qjs_guard_f64 = jam_qjs_bridge_guard_f64,
    .qjs_eval_val = jam_qjs_bridge_eval_val,
    .qjs_add_vals = jam_qjs_bridge_add_vals,
    .qjs_val_to_str = jam_qjs_bridge_val_to_str,
    .qjs_box_f64 = jam_qjs_bridge_box_f64,
    .qjs_box_str = jam_qjs_bridge_box_str,
    .qjs_dispatch_fallback_fetch = jam_qjs_bridge_dispatch_fetch,
    .throw_timeout = host_throw_timeout,
    .fmod_f64 = host_fmod_f64,
    .fill_random = host_fill_random,
    .crypto_random_uuid = host_crypto_random_uuid,
    .clock_monotonic_ns = host_clock_monotonic_ns,
    .clock_wall_ms = host_clock_wall_ms,
    .suspend_timer = host_suspend_timer,
    .cancel_op = host_cancel_op,
    .url_parse_path_and_query = host_url_parse_path_and_query,
    .urlsp_get = host_urlsp_get,
    .btoa_str = host_btoa_str,
    .atob_str = host_atob_str,
    .str_to_f64 = host_str_to_f64,
    .json_escape_str = host_json_escape_str,
    .math_op_f64 = host_math_op_f64,
    .str_index_of = host_str_index_of,
    .str_match = host_str_match,
    .str_slice = host_str_slice,
    .str_transform = host_str_transform,
    .str_split_arena = host_str_split_arena,
    .arena_array_push = host_arena_array_push,
    .qjs_guard_str = jam_qjs_bridge_guard_str,
    .qjs_guard_bool = jam_qjs_bridge_guard_bool,
    .qjs_box_bool = jam_qjs_bridge_box_bool,
    .req_body_read = host_req_body_read,
    .res_stream_open = host_res_stream_open,
    .res_stream_write = host_res_stream_write,
    .res_stream_close = host_res_stream_close,
    .res_stream_error = host_res_stream_error,
};

const JamHostApi *jam_host_api_default(void) {
    return &g_default_host_api;
}

/* Compile-time ABI layout lock matching `%JamHostApi`, `%JamRequestCtx`,
 * `%JamFrameEntry`, `%JamQjsThunkEntry`, and `%JamWorkerDescriptor` in `packages/compiler/src/llvm/emit.blood`. */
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
_Static_assert(offsetof(JamHostApi, req_body_read) == 336u, "JamHostApi.req_body_read offset drift");
_Static_assert(offsetof(JamHostApi, res_stream_open) == 344u, "JamHostApi.res_stream_open offset drift");
_Static_assert(offsetof(JamHostApi, res_stream_write) == 352u, "JamHostApi.res_stream_write offset drift");
_Static_assert(offsetof(JamHostApi, res_stream_close) == 360u, "JamHostApi.res_stream_close offset drift");
_Static_assert(offsetof(JamHostApi, res_stream_error) == 368u, "JamHostApi.res_stream_error offset drift");
_Static_assert(sizeof(JamHostApi) == 376u, "JamHostApi size drift");
_Static_assert(offsetof(JamRequestCtx, arena) == 0u, "JamRequestCtx.arena offset drift");
_Static_assert(offsetof(JamRequestCtx, api) == 8u, "JamRequestCtx.api offset drift");
_Static_assert(offsetof(JamRequestCtx, url_ptr) == 32u, "JamRequestCtx.url_ptr offset drift");
_Static_assert(offsetof(JamRequestCtx, pending_frame) == 104u, "JamRequestCtx.pending_frame offset drift");
_Static_assert(offsetof(JamRequestCtx, pending_lo) == 120u, "JamRequestCtx.pending_lo offset drift");
_Static_assert(offsetof(JamRequestCtx, pending_tag) == 136u, "JamRequestCtx.pending_tag offset drift");
_Static_assert(offsetof(JamRequestCtx, interrupt_flag) == 448u, "JamRequestCtx.interrupt_flag offset drift");
_Static_assert(offsetof(JamRequestCtx, sched_outbox) == 472u, "JamRequestCtx.sched_outbox offset drift");
_Static_assert(offsetof(JamRequestCtx, req_body_off) == 480u, "JamRequestCtx.req_body_off offset drift");
_Static_assert(offsetof(JamRequestCtx, has_req_body) == 488u, "JamRequestCtx.has_req_body offset drift");
_Static_assert(offsetof(JamRequestCtx, res_is_streaming) == 492u, "JamRequestCtx.res_is_streaming offset drift");
_Static_assert(sizeof(JamRequestCtx) == 496u, "JamRequestCtx size drift");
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
_Static_assert(sizeof(JamWorkerDescriptor) == 80u, "JamWorkerDescriptor size drift");
