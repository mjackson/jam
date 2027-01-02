#ifndef JAM_AOT_ABI_H
#define JAM_AOT_ABI_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define JAM_AOT_ABI_VERSION 8u
#define JAM_ABI_V7_FLAG_ARENA_STRUCT (1u << 0)
#define JAM_ABI_V7_FLAG_PGO_CAPTURE  (1u << 1)
#define JAM_DEOPT_SENTINEL UINT64_MAX
#define JAM_SHADOW_STACK_MAX 64u
#define JAM_WORKER_FLAG_PURE_AOT     (1u << 0)
#define JAM_WORKER_FLAG_HAS_BYTECODE (1u << 1)
#define JAM_WORKER_FLAG_ESM_BUNDLE   (1u << 2)
#define JAM_WORKER_FLAG_AOT_TOTAL    (1u << 4)

/* Canonical 64-bit NaN-boxing JamArena tags (hi = val >> 48 in 0x7FF9..0x7FFF).
 * Low 48 bits hold an 8-byte aligned JamArena pointer. Canonical IEEE-754 JS_NAN is
 * 0x7FF8000000000000ULL; QuickJS refcounted tags are 0xFFF1..0xFFFF (65521..65535),
 * so RcDup/RcFree (hi - 65521 <= 6) is automatically a no-op for all JamArena tags. */
#define JAM_TAG_ARENA_FIRST   0x7FF9u
#define JAM_TAG_ARENA_OBJ     0x7FF9u
#define JAM_TAG_ARENA_ARR     0x7FFAu
#define JAM_TAG_ARENA_STR     0x7FFBu
#define JAM_TAG_ARENA_CLO     0x7FFCu
#define JAM_TAG_ARENA_MAP     0x7FFDu
#define JAM_TAG_ARENA_PROMISE 0x7FFEu
#define JAM_TAG_ARENA_CELL    0x7FFFu

typedef struct JamArenaCell {
    uint64_t val;             /* +0: NaN-boxed JSValue/JamVal */
} JamArenaCell;

typedef struct JamArenaClo {
    void    *fn_ptr;          /* +0: aot_entry_<fn> */
    uint32_t cflags;          /* +8: (is_ctor ? 65536u : 0u) | (arity & 0xFFFFu) */
    uint32_t cap_count;       /* +12: inline uint64_t caps[cap_count] at +24 */
    uint64_t qjs_mat;         /* +16: 0 until lazily materialized into QuickJS JSFunction */
} JamArenaClo;

typedef struct JamArenaStr {
    uint32_t byte_len;        /* +0: UTF-8 byte length */
    uint32_t utf16_flags;     /* +4: bit 31 = is_ascii; bits 0..30 = UTF-16 code-unit len */
    uint64_t qjs_mat;         /* +8: 0 until lazily materialized into QuickJS JSString */
    /* +16: uint8_t bytes[byte_len + 1] inline (NUL-terminated) */
} JamArenaStr;

typedef struct JamArenaArr {
    uint64_t *data;           /* +0: arena-allocated uint64_t[cap] */
    uint32_t  len;            /* +8: current length */
    uint32_t  cap;            /* +12: allocated capacity */
    uint64_t  qjs_mat;        /* +16: 0 until lazily materialized into QuickJS JSArray */
} JamArenaArr;

typedef struct JamArenaPropKey {
    const uint8_t *name_ptr;  /* +0: UTF-8 key bytes (rodata or arena) */
    uint32_t       name_len;  /* +8: byte length */
    uint32_t       name_hash; /* +12: FNV-1a 32-bit hash */
} JamArenaPropKey;

typedef struct JamArenaObj {
    uint32_t         shape_id;   /* +0: static AOT shape_id, or 0xFFFFFFFFu for dynamic dict */
    uint32_t         prop_len;   /* +4: live own properties */
    uint32_t         prop_cap;   /* +8: capacity of keys_ptr[] / vals_ptr[] */
    uint32_t         class_tag;  /* +12: 0 = plain Object; >0 = user class id */
    uint64_t         proto_val;  /* +16: 0 = Object.prototype; else tagged prototype value */
    uint64_t         qjs_mat;    /* +24: 0 until lazily materialized into QuickJS JSObject */
    JamArenaPropKey *keys_ptr;   /* +32: own property key table */
    uint64_t        *vals_ptr;   /* +40: own property value slots (may point inline at +48) */
} JamArenaObj;

typedef struct JamArena JamArena;
typedef struct JamRequestCtx JamRequestCtx;
typedef struct JamHostApi JamHostApi;
typedef struct JamQjsContext JamQjsContext;
typedef struct JamSchedOutbox JamSchedOutbox;

/* Scheduler event kinds pushed from C callbacks into the Blood WorkerScheduler outbox. */
#define JAM_SCHED_EV_ARM_QJS_TIMER    1u
#define JAM_SCHED_EV_CANCEL_QJS_TIMER 2u
#define JAM_SCHED_EV_REG_QJS_FETCH    3u
#define JAM_SCHED_EV_SETTLE_QJS_FETCH 4u
#define JAM_SCHED_EV_ARM_AOT_TIMER        5u
#define JAM_SCHED_EV_CANCEL_AOT_OP        6u
#define JAM_SCHED_EV_REG_ABORT_SIGNAL     7u
#define JAM_SCHED_EV_RELEASE_ABORT_SIGNAL 8u
#define JAM_SCHED_EV_FETCH_START          9u
#define JAM_SCHED_EV_FETCH_REQ_BODY      10u
#define JAM_SCHED_EV_FETCH_WINDOW        11u
#define JAM_SCHED_EV_FETCH_ABORT         12u
#define JAM_SCHED_EV_WAIT_UNTIL_REG      13u
#define JAM_SCHED_EV_WAIT_UNTIL_SETTLE   14u
#define JAM_SCHED_EV_AOT_FETCH           15u
#define JAM_SCHED_EV_WS_OPEN             16u
#define JAM_SCHED_EV_WS_SEND             17u
#define JAM_SCHED_EV_WS_CLOSE            18u
#define JAM_SCHED_EV_WS_WINDOW           19u
#define JAM_SCHED_EV_CACHE_REQ           20u

typedef struct JamSchedEvent {
    uint32_t kind;
    uint32_t stream_id;
    uint32_t op_id;
    uint32_t aux;
    uint64_t wake_at_ns;
    uint64_t p1;
    uint64_t p2;
    uint64_t lo;
    uint64_t hi;
} JamSchedEvent;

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

typedef struct JamIcSlot {
    void *shape; uint32_t prop_idx; uint16_t kind; uint16_t proto_epoch;
    void *shape1; uint32_t prop_idx1; uint16_t kind1; uint16_t proto_epoch1; void *shape2; uint32_t prop_idx2; uint16_t kind2; uint16_t proto_epoch2; void *shape3; uint32_t prop_idx3; uint16_t kind3; uint16_t proto_epoch3; uint32_t atom; uint32_t next_evict;
} JamIcSlot;
typedef struct JamAotShapeDesc { uint32_t shape_id, field_count, byte_size, flags; const char *const *field_names; const uint8_t *field_kinds; const uint32_t *field_offsets; } JamAotShapeDesc;
typedef struct JamPgoSite { uint64_t hit_count, target_id; uint32_t kind, flags, alt_target, alt_hits; } JamPgoSite;
typedef int32_t (*JamModuleInitFn)(JamRequestCtx *ctx);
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

typedef struct JamAotStr {
    const uint8_t *ptr;
    uint64_t len;
} JamAotStr;

typedef struct JamAotArray {
    void *data;
    int64_t len;
    int64_t cap;
} JamAotArray;
typedef struct JamAotFetchReq {
    const uint8_t *url_ptr, *method_ptr, *headers_ptr, *body_ptr;
    uint64_t url_len, method_len, headers_len, body_len;
} JamAotFetchReq;

/* Flat function-pointer vtable passed to AOT worker flat images via init_fn. */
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
    /* .jam_frames shadow stack & error propagation */
    void (*shadow_push)(JamRequestCtx *ctx, uint32_t frame_id); /* field 9 */
    void (*shadow_pop)(JamRequestCtx *ctx);                     /* field 10 */
    void (*throw_error)(                                        /* field 11 */
        JamRequestCtx *ctx,
        const uint8_t *msg_ptr, uint64_t msg_len
    );
    /* Guarded QuickJS-NG bridge with request-scoped handle tracking */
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
    /* Catch-proof preemption timeout abort */
    void (*throw_timeout)(JamRequestCtx *ctx);                  /* field 19 */
    /* Flat .jam image math intrinsic (eliminates external libc fmod imports) */
    double (*fmod_f64)(double a, double b);                     /* field 20 */
    /* Pure-AOT CSPRNG & RFC 4122 v4 UUID */
    int32_t (*fill_random)(uint8_t *buf, uint64_t len);         /* field 21 */
    void (*crypto_random_uuid)(                                 /* field 22 */
        JamArena *arena,
        const uint8_t **out_ptr, uint64_t *out_len
    );
    /* Coarsened monotonic clock (100 us Spectre mitigation) & wall clock (ms) */
    uint64_t (*clock_monotonic_ns)(void);                       /* field 23 */
    int64_t (*clock_wall_ms)(void);                             /* field 24 */
    /* Async coroutine timer suspension & op cancellation (Blood WorkerScheduler outbox) */
    uint32_t (*suspend_timer)(                                  /* field 25 */
        JamRequestCtx *ctx,
        uint64_t delay_ms,
        void *frame,
        JamAsyncResumeFn resume_fn,
        uint32_t tag,
        uint64_t lo,
        uint64_t hi
    );
    int32_t (*cancel_op)(JamRequestCtx *ctx, uint32_t op_id);   /* field 26 */
    /* URL, Base64, Number, JSON, Math, String, Arena Array & Multi-type QJS bridge (fields 27-44) */
    int32_t (*url_parse_path_and_query)(                        /* field 27 */
        JamRequestCtx *ctx,
        const uint8_t *input_ptr, uint64_t input_len,
        const uint8_t *base_ptr, uint64_t base_len,
        const uint8_t **out_path_ptr, uint64_t *out_path_len,
        const uint8_t **out_search_ptr, uint64_t *out_search_len
    );
    int32_t (*urlsp_get)(                                       /* field 28 */
        JamRequestCtx *ctx,
        const uint8_t *search_ptr, uint64_t search_len,
        const uint8_t *key_ptr, uint64_t key_len,
        const uint8_t **out_ptr, uint64_t *out_len
    );
    void (*btoa_str)(                                           /* field 29 */
        JamRequestCtx *ctx,
        const uint8_t *in_ptr, uint64_t in_len,
        const uint8_t **out_ptr, uint64_t *out_len
    );
    void (*atob_str)(                                           /* field 30 */
        JamRequestCtx *ctx,
        const uint8_t *in_ptr, uint64_t in_len,
        const uint8_t **out_ptr, uint64_t *out_len
    );
    double (*str_to_f64)(const uint8_t *ptr, uint64_t len);     /* field 31 */
    void (*json_escape_str)(                                    /* field 32 */
        JamArena *arena,
        const uint8_t *in_ptr, uint64_t in_len,
        const uint8_t **out_ptr, uint64_t *out_len
    );
    double (*math_op_f64)(uint32_t op, double x);               /* field 33: 0=round,1=floor,2=ceil,3=trunc,4=abs */
    int64_t (*str_index_of)(                                    /* field 34 */
        const uint8_t *hay_ptr, uint64_t hay_len,
        const uint8_t *needle_ptr, uint64_t needle_len
    );
    int32_t (*str_match)(                                       /* field 35: 0=startsWith,1=endsWith,2=includes */
        uint32_t op,
        const uint8_t *hay_ptr, uint64_t hay_len,
        const uint8_t *needle_ptr, uint64_t needle_len
    );
    void (*str_slice)(                                          /* field 36 */
        const uint8_t *in_ptr, uint64_t in_len,
        int64_t start, int64_t end, int32_t has_end,
        const uint8_t **out_ptr, uint64_t *out_len
    );
    void (*str_transform)(                                      /* field 37: 0=trim,1=toLowerCase,2=toUpperCase */
        JamArena *arena, uint32_t op,
        const uint8_t *in_ptr, uint64_t in_len,
        const uint8_t **out_ptr, uint64_t *out_len
    );
    void (*str_split_arena)(                                    /* field 38 */
        JamArena *arena,
        const uint8_t *in_ptr, uint64_t in_len,
        const uint8_t *sep_ptr, uint64_t sep_len,
        JamAotArray *out
    );
    int64_t (*arena_array_push)(                                /* field 39 */
        JamArena *arena,
        JamAotArray *arr,
        const void *elem,
        uint64_t elem_size,
        uint64_t elem_align
    );
    int32_t (*qjs_guard_str)(                                   /* field 40 */
        JamRequestCtx *ctx,
        uint64_t jam_val,
        const uint8_t **out_ptr, uint64_t *out_len
    );
    int32_t (*qjs_guard_bool)(                                  /* field 41 */
        JamRequestCtx *ctx,
        uint64_t jam_val,
        int32_t *out_bool
    );
    uint64_t (*qjs_box_bool)(JamRequestCtx *ctx, int32_t val);  /* field 42 */
    int32_t (*web_aot_op)(                                      /* field 43 */
        JamRequestCtx *ctx,
        uint32_t op,
        double arg_num,
        const uint8_t *a_ptr, uint64_t a_len,
        const uint8_t *b_ptr, uint64_t b_len,
        const uint8_t *c_ptr, uint64_t c_len,
        const uint8_t **out_ptr, uint64_t *out_len
    );
    uint64_t (*qjs_call_export)(JamRequestCtx *ctx, const uint8_t *name_ptr, uint64_t name_len, uint32_t argc, const uint64_t *argv); /* field 44 */
    uint32_t (*suspend_fetch)(JamRequestCtx *ctx, const uint8_t *url_ptr, uint64_t url_len, const uint8_t *method_ptr, uint64_t method_len, const uint8_t *headers_ptr, uint64_t headers_len, const uint8_t *body_ptr, uint64_t body_len, uint32_t timeout_ms, void *frame, JamAsyncResumeFn resume_fn); /* 45 */
    uint64_t (*aot_ic_get)(JamRequestCtx *ctx, uint32_t site_id, uint64_t obj, const uint8_t *name, uint64_t name_len); /* 46 */
    int32_t (*aot_ic_set)(JamRequestCtx *ctx, uint32_t site_id, uint64_t obj, const uint8_t *name, uint64_t name_len, uint64_t val); /* 47 */
    uint64_t (*aot_ic_call_method)(JamRequestCtx *ctx, uint32_t site_id, uint64_t recv, const uint8_t *name, uint64_t name_len, uint32_t argc, const uint64_t *argv); /* 48 */
    uint64_t (*aot_obj_new)(JamRequestCtx *ctx, uint32_t shape_id); /* 49 */
    uint64_t (*aot_closure_new)(JamRequestCtx *ctx, void *fn, void *env, int32_t arity); /* 50 */
    uint64_t (*aot_jsval_dup)(JamRequestCtx *ctx, uint64_t val); /* 51 */
    void (*aot_jsval_free)(JamRequestCtx *ctx, uint64_t val); /* 52 */
    uint64_t (*aot_js_binop)(JamRequestCtx *ctx, uint32_t op, uint64_t lhs, uint64_t rhs); /* 53 */
    uint64_t (*aot_js_unop)(JamRequestCtx *ctx, uint32_t op, uint64_t src); /* 54 */
    uint64_t (*aot_js_call)(JamRequestCtx *ctx, uint64_t callee, uint64_t this_val, uint32_t argc, const uint64_t *argv); /* 55 */
    uint64_t (*aot_rt_op)(JamRequestCtx *ctx, uint32_t op, uint64_t a0, uint64_t a1, uint32_t argc, const uint64_t *argv); /* 56 */
    /* Pure-Blood JamArena dynamic JS runtime helpers (fields 57-71) */
    uint64_t (*arena_obj_new)(JamRequestCtx *ctx, uint32_t shape_id, uint32_t init_cap, uint32_t class_tag, uint64_t proto_val); /* 57 */
    uint64_t (*arena_obj_get_str)(JamRequestCtx *ctx, uint64_t obj_val, const uint8_t *key_ptr, uint32_t key_len, uint32_t key_hash); /* 58 */
    int32_t (*arena_obj_set_str)(JamRequestCtx *ctx, uint64_t obj_val, const uint8_t *key_ptr, uint32_t key_len, uint32_t key_hash, uint64_t val); /* 59 */
    int32_t (*arena_obj_has_str)(JamRequestCtx *ctx, uint64_t obj_val, const uint8_t *key_ptr, uint32_t key_len, uint32_t key_hash); /* 60 */
    int32_t (*arena_obj_delete_str)(JamRequestCtx *ctx, uint64_t obj_val, const uint8_t *key_ptr, uint32_t key_len, uint32_t key_hash); /* 61 */
    uint64_t (*arena_arr_new)(JamRequestCtx *ctx, uint32_t init_cap); /* 62 */
    uint32_t (*arena_arr_push)(JamRequestCtx *ctx, uint64_t arr_val, uint64_t val); /* 63 */
    uint64_t (*arena_arr_pop)(JamRequestCtx *ctx, uint64_t arr_val); /* 64 */
    uint64_t (*arena_arr_get)(JamRequestCtx *ctx, uint64_t arr_val, uint32_t idx); /* 65 */
    int32_t (*arena_arr_set)(JamRequestCtx *ctx, uint64_t arr_val, uint32_t idx, uint64_t val); /* 66 */
    uint64_t (*arena_arr_slice)(JamRequestCtx *ctx, uint64_t arr_val, int64_t start, int64_t end); /* 67 */
    uint64_t (*arena_str_new)(JamRequestCtx *ctx, const uint8_t *src_ptr, uint32_t byte_len); /* 68 */
    uint64_t (*arena_str_concat)(JamRequestCtx *ctx, const uint8_t *a_ptr, uint32_t a_len, const uint8_t *b_ptr, uint32_t b_len); /* 69 */
    int32_t (*arena_str_eq)(uint64_t a_val, uint64_t b_val); /* 70 */
    uint64_t (*arena_str_slice)(JamRequestCtx *ctx, uint64_t str_val, int64_t start_u16, int64_t end_u16); /* 71 */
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
    /* Shadow stack, QuickJS context & exception state */
    JamQjsContext *qjs_ctx;                /* field 20 (offset 144) */
    const JamFrameEntry *frames;           /* field 21 (offset 152) */
    uint32_t frame_count;                  /* field 22 (offset 160) */
    uint32_t shadow_depth;                 /* field 23 (offset 164) */
    uint32_t shadow_stack[JAM_SHADOW_STACK_MAX]; /* field 24 (offset 168) */
    int32_t has_exception;                 /* field 25 (offset 424) */
    int32_t pad1;                          /* field 26 (offset 428) */
    const uint8_t *exc_msg_ptr;            /* field 27 (offset 432) */
    uint64_t exc_msg_len;                  /* field 28 (offset 440) */
    /* Belt-and-suspenders preemption flag & catch-proof timeout */
    volatile uint8_t *interrupt_flag;      /* field 29 (offset 448) */
    int32_t is_timeout;                    /* field 30 (offset 456) */
    int32_t pad2;                          /* field 31 (offset 460) */
    /* Concurrent stream multiplexing metadata */
    uint32_t stream_id;                    /* field 32 (offset 464) */
    int32_t async_pending;                 /* field 33 (offset 468) */
    /* Per-worker scheduler event outbox drained by Blood WorkerScheduler */
    JamSchedOutbox *sched_outbox;          /* field 34 (offset 472) */
    /* Opaque wire headers: [u16 count]([u16 name_len][u16 val_len][name][val])* */
    const uint8_t *req_headers_ptr;        /* field 35 (offset 480) */
    uint64_t req_headers_len;              /* field 36 (offset 488) */
    const uint8_t *res_headers_ptr; uint64_t res_headers_len; /* fields 37..38 (496, 504) */
    JamIcSlot *ic_table; const JamAotShapeDesc *shape_table; /* fields 39..40 (512, 520) */
    uint32_t ic_site_count; uint32_t shape_count; /* fields 41..42 (528, 532) */
    const void *aot_trampoline_ptr; const uint16_t *proto_epoch_ptr; uintptr_t stack_limit; /* fields 43..45 (536, 544, 552) */
    void *const *cached_shapes; JamPgoSite *pgo_sites; /* fields 46..47 (560, 568) */
    uint32_t cached_shape_count, pgo_site_count, abi_v7_flags, pad3; /* fields 48..51 (576, 580, 584, 588) */
    uint64_t *mod_cell_vals; /* field 52 (offset 592) */
    uint32_t mod_cell_len;   /* field 53 (offset 600) */
    uint8_t in_module_init;  /* field 54 (offset 604) */
    uint8_t pad4_b1;         /* field 55 (offset 605) */
    uint8_t pad4_b2;         /* field 56 (offset 606) */
    uint8_t pad4_b3;         /* field 57 (offset 607) */
    const void *class_proto_ptr; /* field 58 (offset 608): JSContext->class_proto (JSValue[class_id], stride 8) */
};
typedef struct JamWorkerDescriptor {
    uint32_t abi_version, flags; const char *entry_name; const JamFrameEntry *frames; uint32_t frame_count;
    JamWorkerInitFn init_fn; JamFetchStartFn fetch_fn; const char *fallback_js; uint64_t fallback_js_len;
    const JamQjsThunkEntry *qjs_thunks; uint32_t qjs_thunk_count, ic_site_count;
    const JamAotShapeDesc *shape_table; uint32_t shape_count, reserved_v5; JamModuleInitFn module_init_fn;
} JamWorkerDescriptor;

/* Tier-2 per-request bump arena (O(1) reset between requests). */
JamArena *jam_arena_create(size_t initial_bytes, size_t max_bytes);
void *jam_arena_alloc(JamArena *arena, size_t size, size_t align);
void jam_arena_reset(JamArena *arena);
size_t jam_arena_used(const JamArena *arena);
int32_t jam_arena_oom(const JamArena *arena);
void jam_arena_set_max_bytes(JamArena *arena, size_t max_bytes);
void jam_arena_destroy(JamArena *arena);
int32_t jam_arena_is_young_ptr(const JamArena *arena, const void *ptr);
int32_t jam_arena_is_live_ptr(const JamArena *arena, const void *ptr);
void jam_arena_dyn_mark_escape(JamArena *arena);
void jam_arena_dyn_mark_escape_if_young(JamArena *arena, uint64_t val);

/* Scheduler event outbox (C -> Blood pull-based queue, zero C->Blood re-entrancy). */
JamSchedOutbox *jam_sched_outbox_new(void);
void jam_sched_outbox_free(JamSchedOutbox *box);
int32_t jam_sched_outbox_push(JamSchedOutbox *box, const JamSchedEvent *ev);
int32_t jam_sched_outbox_cancel_undrained_arm(
    JamSchedOutbox *box,
    uint32_t arm_kind,
    uint32_t stream_id,
    uint32_t op_id
);
uint32_t jam_sched_outbox_next_op_id(JamSchedOutbox *box);
uint64_t jam_sched_outbox_next_timer_clock_ns(JamSchedOutbox *box);
uint64_t jam_sched_outbox_drain(JamSchedOutbox *box, JamSchedEvent *out, size_t out_cap);
size_t jam_sched_outbox_len(const JamSchedOutbox *box);
void jam_sched_outbox_clear(JamSchedOutbox *box);

/* Host API vtable passed to AOT flat worker images on load. */
const JamHostApi *jam_host_api_default(void);
void jam_aot_profile_set(int32_t enabled);
int32_t jam_aot_profile_is_enabled(void);
void jam_aot_profile_reset(void);
void jam_aot_profile_dump_stderr(size_t arena_used, size_t req_handles_peak);

#ifdef __cplusplus
}
#endif

#endif /* JAM_AOT_ABI_H */