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
_Static_assert(sizeof(JamHostApi) == 208u, "JamHostApi size drift");
_Static_assert(offsetof(JamRequestCtx, arena) == 0u, "JamRequestCtx.arena offset drift");
_Static_assert(offsetof(JamRequestCtx, api) == 8u, "JamRequestCtx.api offset drift");
_Static_assert(offsetof(JamRequestCtx, url_ptr) == 32u, "JamRequestCtx.url_ptr offset drift");
_Static_assert(offsetof(JamRequestCtx, pending_frame) == 104u, "JamRequestCtx.pending_frame offset drift");
_Static_assert(offsetof(JamRequestCtx, pending_lo) == 120u, "JamRequestCtx.pending_lo offset drift");
_Static_assert(offsetof(JamRequestCtx, pending_tag) == 136u, "JamRequestCtx.pending_tag offset drift");
_Static_assert(offsetof(JamRequestCtx, interrupt_flag) == 448u, "JamRequestCtx.interrupt_flag offset drift");
_Static_assert(offsetof(JamRequestCtx, sched_outbox) == 472u, "JamRequestCtx.sched_outbox offset drift");
_Static_assert(sizeof(JamRequestCtx) == 480u, "JamRequestCtx size drift");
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
