#include "aot_abi.h"
#include "os_shim.h"
#include "qjs_adapter.h"
#include "web_bridge.h"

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
        n = snprintf(tmp, sizeof(tmp), "%lld", (long long)(int64_t)val);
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
    int n = snprintf(tmp, sizeof(tmp), "%lld", (long long)val);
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

static int32_t host_web_call(
    JamRequestCtx *ctx,
    uint32_t op,
    const uint8_t *in_ptr,
    uint64_t in_len,
    const uint8_t **out_ptr,
    uint64_t *out_len
) {
    if (!ctx || !ctx->arena) {
        if (out_ptr) *out_ptr = (const uint8_t *)"";
        if (out_len) *out_len = 0;
        return JAM_WEB_ERR_OPERATION;
    }
    return jam_web_call_arena(ctx->stream_id, ctx->arena, op, in_ptr, (size_t)in_len, out_ptr, out_len);
}

static uint64_t host_clock_now_ns(JamRequestCtx *ctx) {
    (void)ctx;
    return jam_now_ns();
}

static int64_t host_clock_epoch_ms(JamRequestCtx *ctx) {
    (void)ctx;
    return jam_os_epoch_ms();
}

static int32_t host_fill_random(JamRequestCtx *ctx, uint8_t *buf, uint64_t len) {
    (void)ctx;
    if (len > (uint64_t)SIZE_MAX) {
        return -1;
    }
    return jam_os_fill_random(buf, (size_t)len);
}

static double host_fmod_f64(double a, double b) {
    return fmod(a, b);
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
    .web_call = host_web_call,
    .clock_now_ns = host_clock_now_ns,
    .clock_epoch_ms = host_clock_epoch_ms,
    .fill_random = host_fill_random,
    .fmod_f64 = host_fmod_f64,
};

const JamHostApi *jam_host_api_default(void) {
    return &g_default_host_api;
}

/* Compile-time ABI layout lock matching `%JamHostApi`, `%JamRequestCtx`,
 * `%JamFrameEntry`, `%JamQjsThunkEntry`, and `%JamWorkerDescriptor` in `packages/compiler/src/llvm/emit.blood`. */
_Static_assert(offsetof(JamHostApi, arena_alloc) == 8u, "JamHostApi.arena_alloc offset drift");
_Static_assert(offsetof(JamHostApi, schedule_resume) == 56u, "JamHostApi.schedule_resume offset drift");
_Static_assert(offsetof(JamHostApi, throw_timeout) == 144u, "JamHostApi.throw_timeout offset drift");
_Static_assert(offsetof(JamHostApi, web_call) == 152u, "JamHostApi.web_call offset drift");
_Static_assert(offsetof(JamHostApi, clock_now_ns) == 160u, "JamHostApi.clock_now_ns offset drift");
_Static_assert(offsetof(JamHostApi, clock_epoch_ms) == 168u, "JamHostApi.clock_epoch_ms offset drift");
_Static_assert(offsetof(JamHostApi, fill_random) == 176u, "JamHostApi.fill_random offset drift");
_Static_assert(offsetof(JamHostApi, fmod_f64) == 184u, "JamHostApi.fmod_f64 offset drift");
_Static_assert(sizeof(JamHostApi) == 192u, "JamHostApi size drift");
_Static_assert(offsetof(JamRequestCtx, arena) == 0u, "JamRequestCtx.arena offset drift");
_Static_assert(offsetof(JamRequestCtx, api) == 8u, "JamRequestCtx.api offset drift");
_Static_assert(offsetof(JamRequestCtx, url_ptr) == 32u, "JamRequestCtx.url_ptr offset drift");
_Static_assert(offsetof(JamRequestCtx, pending_frame) == 104u, "JamRequestCtx.pending_frame offset drift");
_Static_assert(offsetof(JamRequestCtx, pending_lo) == 120u, "JamRequestCtx.pending_lo offset drift");
_Static_assert(offsetof(JamRequestCtx, pending_tag) == 136u, "JamRequestCtx.pending_tag offset drift");
_Static_assert(offsetof(JamRequestCtx, interrupt_flag) == 448u, "JamRequestCtx.interrupt_flag offset drift");
_Static_assert(offsetof(JamRequestCtx, web_handles) == 472u, "JamRequestCtx.web_handles offset drift");
_Static_assert(sizeof(JamRequestCtx) == 480u, "JamRequestCtx size drift");
_Static_assert(sizeof(JamFrameEntry) == 32u, "JamFrameEntry size drift");
_Static_assert(sizeof(JamQjsThunkEntry) == 24u, "JamQjsThunkEntry size drift");
_Static_assert(offsetof(JamWorkerDescriptor, artifact_hash) == 80u, "JamWorkerDescriptor.artifact_hash offset drift");
_Static_assert(sizeof(JamWorkerDescriptor) == 112u, "JamWorkerDescriptor size drift");
