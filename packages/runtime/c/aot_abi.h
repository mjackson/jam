#ifndef JAM_AOT_ABI_H
#define JAM_AOT_ABI_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define JAM_AOT_ABI_VERSION 2u
#define JAM_SHADOW_STACK_MAX 64u

/* JamWorkerDescriptor.flags bits */
#define JAM_WORKER_FLAG_PURE_AOT     (1u << 0) /* Worker uses zero QuickJS-NG ops/fallback */
#define JAM_WORKER_FLAG_HAS_BYTECODE (1u << 1) /* fallback_js points to precompiled QJS bytecode */

typedef struct JamArena JamArena;
typedef struct JamRequestCtx JamRequestCtx;
typedef struct JamHostApi JamHostApi;
typedef struct JamQjsContext JamQjsContext;

/* Tagged async continuation value kinds for JamAsyncResumeFn. */
#define JAM_ASYNC_TAG_VOID     0u
#define JAM_ASYNC_TAG_F64      1u
#define JAM_ASYNC_TAG_I1       2u
#define JAM_ASYNC_TAG_I32      3u
#define JAM_ASYNC_TAG_STR      4u /* lo = (uint64_t)(uintptr_t)ptr, hi = len */
#define JAM_ASYNC_TAG_JAMVAL   5u /* lo = JamVal handle */
#define JAM_ASYNC_TAG_REJECTED 0x80000000u

/* Calls into mmap'd JAM1 flat worker images cross into uninstrumented AOT code
 * starting at page offset 0; Clang's -fsanitize=function reads *(fn - 8) before
 * every indirect call, which faults on the unmapped page before image_base. */
#if defined(__clang__)
#if defined(__has_attribute)
#if __has_attribute(no_sanitize)
#define JAM_NO_SANITIZE_FUNCTION __attribute__((no_sanitize("function"), noinline))
#endif
#endif
#endif
#ifndef JAM_NO_SANITIZE_FUNCTION
#define JAM_NO_SANITIZE_FUNCTION
#endif

typedef void (*JamAsyncResumeFn)(void *frame, uint32_t tag, uint64_t lo, uint64_t hi);
typedef void (*JamWorkerInitFn)(const JamHostApi *api);
typedef int32_t (*JamFetchStartFn)(JamRequestCtx *ctx);
typedef uint64_t (*JamQjsThunkFn)(JamRequestCtx *ctx, uint32_t argc, const uint64_t *argv);

typedef struct JamFrameEntry {
    uint32_t file_id;
    uint32_t line;
    uint32_t column;
    const char *function_name;
    const char *file_name;
} JamFrameEntry;

typedef struct JamQjsThunkEntry {
    const char *name;
    uint32_t arity;
    uint32_t reserved;
    JamQjsThunkFn thunk_fn;
} JamQjsThunkEntry;

/* Flat function-pointer vtable passed to AOT worker flat images via init_fn.
 * Indices 0..8 are Milestone 1 ABI; indices 9..24 are Milestone 2+ extensions. */
struct JamHostApi {
    uint32_t abi_version;         /* field 0  */
    uint32_t reserved;            /* field 1  */
    void *(*arena_alloc)(JamArena *arena, uint64_t size, uint64_t align); /* field 2 */
    void (*str_concat)(           /* field 3 */
        JamArena *arena,
        const uint8_t *a_ptr, uint64_t a_len,
        const uint8_t *b_ptr, uint64_t b_len,
        const uint8_t **out_ptr, uint64_t *out_len
    );
    void (*f64_to_str)(           /* field 4 */
        JamArena *arena,
        double val,
        const uint8_t **out_ptr, uint64_t *out_len
    );
    void (*i64_to_str)(           /* field 5 */
        JamArena *arena,
        int64_t val,
        const uint8_t **out_ptr, uint64_t *out_len
    );
    void (*response_set)(         /* field 6 */
        JamRequestCtx *ctx,
        int32_t status,
        const uint8_t *body_ptr, uint64_t body_len,
        const uint8_t *ct_ptr, uint64_t ct_len
    );
    int32_t (*str_eq)(            /* field 7 */
        const uint8_t *a_ptr, uint64_t a_len,
        const uint8_t *b_ptr, uint64_t b_len
    );
    void (*schedule_resume)(      /* field 8 */
        JamRequestCtx *ctx,
        void *frame,
        JamAsyncResumeFn resume_fn,
        uint32_t tag,
        uint64_t lo,
        uint64_t hi
    );
    /* Milestone 2: .jam_frames shadow stack & error propagation */
    void (*shadow_push)(JamRequestCtx *ctx, uint32_t frame_id); /* field 9 */
    void (*shadow_pop)(JamRequestCtx *ctx);                     /* field 10 */
    void (*throw_error)(                                        /* field 11 */
        JamRequestCtx *ctx,
        const uint8_t *msg_ptr, uint64_t msg_len
    );
    /* Milestone 2: Guarded QuickJS-NG bridge with request-scoped handle tracking */
    int32_t (*qjs_guard_f64)(     /* field 12: returns 1 if number (writes *out), 0 on deopt */
        JamRequestCtx *ctx,
        uint64_t jam_val,
        double *out_f64
    );
    uint64_t (*qjs_eval_val)(     /* field 13: eval JS expr -> tracked JamVal handle */
        JamRequestCtx *ctx,
        const uint8_t *code_ptr, uint64_t code_len
    );
    uint64_t (*qjs_add_vals)(     /* field 14: spec-compliant JS `+` slow path */
        JamRequestCtx *ctx,
        uint64_t lhs,
        uint64_t rhs
    );
    void (*qjs_val_to_str)(       /* field 15: JamVal -> Tier-2 arena UTF-8 string */
        JamRequestCtx *ctx,
        uint64_t jam_val,
        const uint8_t **out_ptr, uint64_t *out_len
    );
    uint64_t (*qjs_box_f64)(JamRequestCtx *ctx, double val); /* field 16 */
    uint64_t (*qjs_box_str)(      /* field 17 */
        JamRequestCtx *ctx,
        const uint8_t *ptr, uint64_t len
    );
    int32_t (*qjs_dispatch_fallback_fetch)(JamRequestCtx *ctx); /* field 18 */
    /* Milestone 3: Catch-proof preemption timeout abort */
    void (*throw_timeout)(JamRequestCtx *ctx);                  /* field 19 */
    /* Milestone 4B+: Native Blood Web Standards (zero-QuickJS pure-AOT binding) */
    int32_t (*web_call)(                                        /* field 20 */
        JamRequestCtx *ctx,
        uint32_t op,
        const uint8_t *in_ptr, uint64_t in_len,
        const uint8_t **out_ptr, uint64_t *out_len
    );
    /* Milestone 4C+/7: Injectable Clock & Entropy seam (never direct OS calls) */
    uint64_t (*clock_now_ns)(JamRequestCtx *ctx);               /* field 21 */
    int64_t (*clock_epoch_ms)(JamRequestCtx *ctx);              /* field 22 */
    int32_t (*fill_random)(                                     /* field 23 */
        JamRequestCtx *ctx,
        uint8_t *buf, uint64_t len
    );
    /* Flat .jam image math intrinsic (eliminates external libc fmod imports) */
    double (*fmod_f64)(double a, double b);                     /* field 24 */
};

/* Fixed-offset layout shared between C runtime and emitted LLVM IR. */
struct JamRequestCtx {
    JamArena *arena;                       /* field 0  (offset 0)   */
    const JamHostApi *api;                 /* field 1  (offset 8)   */
    const uint8_t *method_ptr;             /* field 2  (offset 16)  */
    uint64_t method_len;                   /* field 3  (offset 24)  */
    const uint8_t *url_ptr;                /* field 4  (offset 32)  */
    uint64_t url_len;                      /* field 5  (offset 40)  */
    const uint8_t *body_ptr;               /* field 6  (offset 48)  */
    uint64_t body_len;                     /* field 7  (offset 56)  */
    int32_t res_status;                    /* field 8  (offset 64)  */
    int32_t res_ready;                     /* field 9  (offset 68)  */
    const uint8_t *res_body_ptr;           /* field 10 (offset 72)  */
    uint64_t res_body_len;                 /* field 11 (offset 80)  */
    const uint8_t *res_ct_ptr;             /* field 12 (offset 88)  */
    uint64_t res_ct_len;                   /* field 13 (offset 96)  */
    void *pending_frame;                   /* field 14 (offset 104) */
    JamAsyncResumeFn pending_fn;           /* field 15 (offset 112) */
    uint64_t pending_lo;                   /* field 16 (offset 120) */
    uint64_t pending_hi;                   /* field 17 (offset 128) */
    uint32_t pending_tag;                  /* field 18 (offset 136) */
    int32_t has_pending;                   /* field 19 (offset 140) */
    /* Milestone 2 extensions */
    JamQjsContext *qjs_ctx;                /* field 20 (offset 144) */
    const JamFrameEntry *frames;           /* field 21 (offset 152) */
    uint32_t frame_count;                  /* field 22 (offset 160) */
    uint32_t shadow_depth;                 /* field 23 (offset 164) */
    uint32_t shadow_stack[JAM_SHADOW_STACK_MAX]; /* field 24 (offset 168) */
    int32_t has_exception;                 /* field 25 (offset 424) */
    int32_t pad1;                          /* field 26 (offset 428) */
    const uint8_t *exc_msg_ptr;            /* field 27 (offset 432) */
    uint64_t exc_msg_len;                  /* field 28 (offset 440) */
    /* Milestone 3: Belt-and-suspenders preemption flag & catch-proof timeout */
    volatile uint8_t *interrupt_flag;      /* field 29 (offset 448) */
    int32_t is_timeout;                    /* field 30 (offset 456) */
    int32_t pad2;                          /* field 31 (offset 460) */
    /* Milestone 4A: Concurrent stream multiplexing metadata */
    uint32_t stream_id;                    /* field 32 (offset 464) */
    int32_t async_pending;                 /* field 33 (offset 468) */
    /* Milestone 4C+/7: Opaque per-request handle table slot */
    void *web_handles;                     /* field 34 (offset 472) */
};

typedef struct JamWorkerDescriptor {
    uint32_t abi_version;
    uint32_t flags;
    const char *entry_name;
    const JamFrameEntry *frames;
    uint32_t frame_count;
    JamWorkerInitFn init_fn;
    JamFetchStartFn fetch_fn;
    /* Milestone 2 extensions (safe zero-initialized when unused) */
    const char *fallback_js;
    uint64_t fallback_js_len;
    const JamQjsThunkEntry *qjs_thunks;
    uint32_t qjs_thunk_count;
    uint32_t reserved2;
    /* Milestone 7 forward-compat: pinned SHA-256 artifact hash */
    uint8_t artifact_hash[32];
} JamWorkerDescriptor;

/* Tier-2 per-request bump arena (O(1) reset between requests). */
JamArena *jam_arena_create(size_t initial_bytes, size_t max_bytes);
void *jam_arena_alloc(JamArena *arena, size_t size, size_t align);
void jam_arena_reset(JamArena *arena);
size_t jam_arena_used(const JamArena *arena);
int32_t jam_arena_oom(const JamArena *arena);
void jam_arena_set_max_bytes(JamArena *arena, size_t max_bytes);
void jam_arena_destroy(JamArena *arena);

/* Host API vtable passed to AOT flat worker images on load. */
const JamHostApi *jam_host_api_default(void);

#ifdef __cplusplus
}
#endif

#endif /* JAM_AOT_ABI_H */