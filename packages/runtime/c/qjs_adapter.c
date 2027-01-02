#include "qjs_adapter.h"

#include "cutils.h"
#include "os_shim.h"
#include "quickjs.h"
#include "web_ops.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct JamQjsRuntime {
    JSRuntime *rt;
    size_t mem_limit_bytes;
    size_t mem_used_bytes;
    size_t mem_baseline_bytes;
    int32_t oom_hit;
    int32_t req_oom_hit;
};

#define JAM_QJS_MAX_TIMERS          4096u
#define JAM_QJS_MAX_TIMER_ARGS      64
#define JAM_QJS_MAX_REJECTION_EVENTS 256u
#define JAM_QJS_MAX_REQ_HANDLES     4194304u
#define JAM_QJS_MAX_MOD_CELLS       262144u
#define JAM_QJS_PGO_DEFAULT_SITES   65536u
#define JAM_QJS_FREE_SCAN_WINDOW    64u
#define JAM_QJS_MAX_QUEUED_LOGS     128u
#define JAM_QJS_LOG_MAX_MSG         4096u
#define JAM_QJS_MAX_FETCH_CMDS      128u
#define JAM_QJS_MAX_FETCH_PAYLOAD   (4u * 1024u * 1024u)
#define JAM_QJS_MAX_WS_CMDS         128u
#define JAM_QJS_MAX_WS_PAYLOAD      (4u * 1024u * 1024u)
#define JAM_QJS_MAX_CACHE_CMDS      128u
#define JAM_QJS_MAX_CACHE_PAYLOAD   (4u * 1024u * 1024u)
#define JAM_QJS_RES_STREAM_MAX_BUF  1048576u
#define JAM_QJS_MAX_CODE_LEN        (64u * 1024u * 1024u)

typedef struct JamQjsCmd {
    uint32_t stream_id, item_id, aux, len;
    uint16_t kind;
    uint8_t *data;
} JamQjsCmd;

typedef struct JamQjsCmdQueue {
    JamQjsCmd *items;
    size_t head, len, cap;
    uint32_t next_id;
} JamQjsCmdQueue;

typedef struct JamQjsResStream {
    uint8_t active, closed, errored, pulling;
    uint32_t stream_id, generation, error_code;
    JSValue pull_fn, body_obj, enqueue_fn, close_fn, error_fn;
    uint8_t *buf;
    size_t buf_len, buf_off, buf_cap;
} JamQjsResStream;

typedef struct JamQjsLogEntry {
    uint32_t stream_id;
    uint8_t level;
    uint16_t len;
    uint8_t *msg;
} JamQjsLogEntry;

typedef struct JamPendingFetch {
    uint32_t stream_id, generation;
    uint8_t in_use, settled, rejected, registered;
    JSValue result;
} JamPendingFetch;

/* Callback payload table only; deadlines & ordering live in Blood's `std.sys.TimerHeap`. */
typedef struct JamQjsTimerPayload {
    uint32_t id, stream_id, delay_ms, nesting_level;
    JSValue fn;
    JSValue *args;
    int argc;
    uint8_t active, is_interval, is_code_str, is_task, in_callback, cancelled;
} JamQjsTimerPayload;

typedef struct JamQjsRejectionEvent {
    JSValue promise;
    JSValue reason;
    uint8_t is_handled;
    uint32_t stream_id;
} JamQjsRejectionEvent;

struct JamQjsContext {
    JamQjsRuntime *rt_wrap;
    JSRuntime *rt;
    JSContext *ctx;
    JamRequestCtx *active_req;
    /* Request-scoped handle table: flat bag of owned JSValues (bit 0 marks aot_jsval_dup entries). */
    JSValue *req_handles;
    size_t req_handle_count, req_handle_cap, req_handle_active, req_handle_peak, req_handle_mark_hi;
    /* Displaced refcounted module-cell values pinned for the request (never popped by op 37u). */
    JSValue *mod_old_handles;
    size_t mod_old_count, mod_old_cap;
    /* Materialized JamArena* JSValues pinned for the full request lifetime (rewound on op 37u
     * when a1 == 1ULL AND source JamArena* pointer lies inside the freed [cur, end) tail). */
    struct { JSValue val; uintptr_t src; } *mat_handles;
    size_t mat_handle_count, mat_handle_cap;
    struct { uint64_t mark; size_t mat_count; } mat_marks[64];
    uint32_t mat_mark_depth;
    /* Pinned QJS RC values stored inside unmaterialized JamArena* containers.
     * Rewound by op 37u ONLY when a1 == 1ULL (proven ARENA_REWIND executed). */
    JSValue *pin_handles;
    size_t pin_handle_count, pin_handle_cap;
    /* In-progress proto_val cycle guard stack for JAM_TAG_ARENA_OBJ materialization. */
    const void *mat_proto_active[32];
    uint32_t mat_proto_depth;
    /* Push-based scheduler event outbox (borrowed from JamWorkerRt, or owned_outbox standalone). */
    JamSchedOutbox *owned_outbox, *outbox;
    /* Single active inbound async fetch() Promise & lazy timer callback payloads. */
    JamPendingFetch pending_fetch;
    uint32_t settled_fetch_gen, next_fetch_gen;
    uint8_t settled_fetch_ready;
    JamQjsTimerPayload *timer_payloads;
    size_t timer_payload_len, timer_payload_cap, timer_payload_active;
    uint32_t next_timer_id, next_task_id, timer_nesting_level;
    /* HostPromiseRejectionTracker bounded FIFO buffer & microtask checkpoint hooks. */
    JamQjsRejectionEvent *rej_events;
    size_t rej_head, rej_len, rej_cap;
    JSValue promise_rejection_hook;
    JSValue microtask_checkpoint_hook;
    JSValue error_report_hook;
    uint8_t checkpoint_dirty;
    uint8_t in_checkpoint;
    uint8_t in_error_report;
    /* Bounded pull-drained console log queue (flushed over IPC OP_LOG). */
    JamQjsLogEntry *log_entries;
    size_t log_head, log_len, log_cap;
    uint32_t log_dropped;
    /* Bounded pull-drained outbound fetch, WebSocket, and Cache command queues & waitUntil tracker. */
    JamQjsCmdQueue fetch_q;
    JamQjsCmdQueue ws_q;
    JamQjsCmdQueue cache_q;
    uint32_t default_stream_id;
    JSValue fetch_deliver_fn;
    JSValue ws_deliver_fn;
    JSValue cache_deliver_fn;
    uint32_t wait_until_stream_id, wait_until_pending;
    /* Tamper-proof hidden JS helpers & module entry (never stored on globalThis). */
    JSValue add_fn, entry_obj, dispatch_fn, extract_fn, pending_aot_exc, empty_str, get_str, post_str, inbound_req_proto, inbound_ctx_proto, fast_res_arr, active_inbound_ctx, eval_error_ctor, json_obj;
    JSAtom inbound_atoms[12];
    /* Flat owned ESM module binding cells (O(1) direct reads in rt_op 18). */
    JSValue *mod_cell_vals;
    uint32_t mod_cell_len, mod_cell_cap;
    /* Post-init snapshot for O(1) per-request reset (module slots, init AOT cells, startup RegExps). */
    JSValue *mod_cell_snap;
    uint32_t mod_cell_snap_len;
    uint8_t post_init_snapped;
    uint8_t init_track_err;
    struct { JSValue cell; JSValue snap_val; } *init_cells;
    size_t init_cell_len, init_cell_cap;
    JSValue *init_regexps;
    size_t init_regexp_len, init_regexp_cap;
    /* Active streaming response source (`__jamStreamPull`). */
    uint32_t next_res_stream_gen;
    JamQjsResStream res_stream;
    /* Optional lazy post-fork PGO capture table (NULL/0 on normal builds). */
    JamPgoSite *pgo_sites; uint32_t pgo_site_count;
};

static inline void clear_exc(JSContext *js_ctx) {
    if (js_ctx && JS_HasException(js_ctx)) JS_FreeValue(js_ctx, JS_GetException(js_ctx));
}

static char *dup_cstr_buf(const uint8_t *p, size_t n) {
    char *buf = (char *)malloc(n + 1u);
    if (!buf) return NULL;
    if (n > 0u && p) memcpy(buf, p, n);
    buf[n] = '\0';
    return buf;
}

static void free_js_args(JSContext *js_ctx, JSValue *args, int argc) {
    if (!args) return;
    for (int i = 0; i < argc; i++) JS_FreeValue(js_ctx, args[i]);
    js_free(js_ctx, args);
}

static inline int req_is_timed_out(const JamRequestCtx *req) {
    return req && (req->is_timeout || (req->interrupt_flag && *req->interrupt_flag != 0));
}

static int extract_js_bytes(
    JSContext *js_ctx, JSValueConst val,
    const uint8_t **out_ptr, size_t *out_len, JSValue *out_keep
) {
    *out_ptr = NULL;
    *out_len = 0u;
    *out_keep = JS_UNDEFINED;
    if (JS_GetTypedArrayType(val) >= 0) {
        size_t boff = 0u, blen = 0u, bpe = 0u, tlen = 0u;
        JSValue backing = JS_GetTypedArrayBuffer(js_ctx, val, &boff, &blen, &bpe);
        if (JS_IsException(backing)) return -1;
        uint8_t *tptr = JS_GetArrayBuffer(js_ctx, &tlen, backing);
        if (!tptr || boff > tlen || blen > tlen - boff) {
            JS_FreeValue(js_ctx, backing);
            clear_exc(js_ctx);
            return -1;
        }
        *out_ptr = blen > 0u ? (tptr + boff) : NULL;
        *out_len = blen;
        *out_keep = backing;
        return 0;
    }
    if (JS_IsArrayBuffer(val)) {
        size_t raw_len = 0u;
        uint8_t *raw_ptr = JS_GetArrayBuffer(js_ctx, &raw_len, val);
        if (!raw_ptr) {
            clear_exc(js_ctx);
            return -1;
        }
        *out_ptr = raw_len > 0u ? raw_ptr : NULL;
        *out_len = raw_len;
        return 0;
    }
    return 1;
}

static uint8_t *arena_dup_bytes(JamArena *arena, const uint8_t *src, size_t len) {
    if (!arena || !src || len == 0u) return NULL;
    uint8_t *copy = (uint8_t *)jam_arena_alloc(arena, len, 1u);
    if (copy) memcpy(copy, src, len);
    return copy;
}

static void aot_capture_exc(JamRequestCtx *req);

static void set_req_oom_err(JamQjsContext *qctx, const char *msg, size_t len) {
    if (qctx->active_req) { qctx->active_req->has_exception = 1; qctx->active_req->res_status = 507; qctx->active_req->exc_msg_ptr = (const uint8_t *)msg; qctx->active_req->exc_msg_len = len; }
    JS_FreeValue(qctx->ctx, qctx->pending_aot_exc); qctx->pending_aot_exc = JS_UNDEFINED; (void)JS_ThrowOutOfMemory(qctx->ctx);
    if (qctx->active_req) qctx->pending_aot_exc = JS_GetException(qctx->ctx);
}

#if !defined(JS_NAN_BOXING_64) || !JS_NAN_BOXING_64
#error "Jam requires 64-bit NaN-boxing (JS_NAN_BOXING_64)"
#endif
_Static_assert(sizeof(JSValue) == 8u, "JSValue must be 8 bytes under JS_NAN_BOXING_64");

static int jam_qjs_over_limit(JamQjsRuntime *w, size_t add);

static int ensure_req_handle_cap(JamQjsContext *qctx) {
    if (qctx->req_handle_count < qctx->req_handle_cap) return 0;
    static const char kCapMsg[] = "JS handle table limit exceeded";
    static const char kOomMsg[] = "out of memory growing JS handle table";
    if (qctx->req_handle_cap >= JAM_QJS_MAX_REQ_HANDLES) {
        set_req_oom_err(qctx, kCapMsg, sizeof(kCapMsg) - 1u);
        return -1;
    }
    size_t next_cap = qctx->req_handle_cap == 0 ? 64u : qctx->req_handle_cap * 2u;
    if (next_cap > JAM_QJS_MAX_REQ_HANDLES) next_cap = JAM_QJS_MAX_REQ_HANDLES;
    if (next_cap > SIZE_MAX / sizeof(JSValue)) {
        set_req_oom_err(qctx, kOomMsg, sizeof(kOomMsg) - 1u);
        return -1;
    }
    size_t old_bytes = qctx->req_handle_cap * sizeof(JSValue);
    size_t next_bytes = next_cap * sizeof(JSValue);
    size_t delta = next_bytes - old_bytes;
    if (jam_qjs_over_limit(qctx->rt_wrap, delta)) {
        set_req_oom_err(qctx, kOomMsg, sizeof(kOomMsg) - 1u);
        return -1;
    }
    JSValue *grown = (JSValue *)realloc(qctx->req_handles, next_bytes);
    if (!grown) {
        set_req_oom_err(qctx, kOomMsg, sizeof(kOomMsg) - 1u);
        return -1;
    }
    if (qctx->rt_wrap) qctx->rt_wrap->mem_used_bytes += delta;
    qctx->req_handles = grown;
    qctx->req_handle_cap = next_cap;
    return 0;
}

static uint64_t track_jsval(JamQjsContext *qctx, JSValue v) {
    if (!JS_VALUE_HAS_REF_COUNT(v)) return (uint64_t)v;
    if (!qctx) return (uint64_t)JS_UNDEFINED;
    if (ensure_req_handle_cap(qctx) != 0) {
        JS_FreeValue(qctx->ctx, v);
        return (uint64_t)JS_UNDEFINED;
    }
    size_t idx = qctx->req_handle_count++;
    qctx->req_handles[idx] = v;
    qctx->req_handle_active++;
    if (qctx->req_handle_active > qctx->req_handle_peak) qctx->req_handle_peak = qctx->req_handle_active;
    return (uint64_t)v;
}

static inline int is_jam_arena_val(uint64_t v) {
    return ((uint32_t)(v >> 48) - JAM_TAG_ARENA_FIRST) <= 6u;
}

static inline void *jam_arena_val_ptr(uint64_t v) {
    uintptr_t p = (uintptr_t)(v & 0x0000FFFFFFFFFFFFULL);
    if ((p & 7u) != 0u) return NULL;
    return (void *)p;
}

static JSValue aot_closure_trampoline(JSContext *c, JSValueConst tv, int ac, JSValueConst *av, int m, void *op);

extern int32_t jam_web_aot_arena_obj_assign(uint64_t ctx, uint64_t dst_val, uint64_t src_val);
extern uint64_t jam_web_aot_arena_arr_slice_from(uint64_t ctx, uint64_t arr_val, int64_t start);
extern uint32_t jam_web_aot_arena_arr_spread(uint64_t ctx, uint64_t dst_val, uint64_t src_val);
extern uint64_t jam_web_aot_json_parse_arena(uint64_t ctx, const uint8_t *src, size_t src_len);

static int ensure_handle_vec_cap(JamQjsContext *q, JSValue **vec, size_t *cap, size_t count) {
    if (count < *cap) return 0;
    if (*cap >= JAM_QJS_MAX_REQ_HANDLES) return -1;
    size_t next_cap = *cap == 0u ? 64u : *cap * 2u;
    if (next_cap > JAM_QJS_MAX_REQ_HANDLES) next_cap = JAM_QJS_MAX_REQ_HANDLES;
    if (next_cap > SIZE_MAX / sizeof(JSValue)) return -1;
    size_t old_bytes = *cap * sizeof(JSValue);
    size_t next_bytes = next_cap * sizeof(JSValue);
    size_t delta = next_bytes - old_bytes;
    if (jam_qjs_over_limit(q->rt_wrap, delta)) return -1;
    JSValue *grown = (JSValue *)realloc(*vec, next_bytes);
    if (!grown) return -1;
    if (q->rt_wrap) q->rt_wrap->mem_used_bytes += delta;
    *vec = grown;
    *cap = next_cap;
    return 0;
}

static void free_handle_vec(JamQjsContext *ctx, JSValue **vec, size_t *count, size_t *cap) {
    if (!ctx) return;
    size_t old_bytes = *cap * sizeof(JSValue);
    if (ctx->rt_wrap) ctx->rt_wrap->mem_used_bytes = ctx->rt_wrap->mem_used_bytes >= old_bytes ? (ctx->rt_wrap->mem_used_bytes - old_bytes) : 0u;
    free(*vec);
    *vec = NULL;
    *count = 0u;
    *cap = 0u;
}

static int ensure_mat_handle_cap(JamQjsContext *q) {
    if (q->mat_handle_count < q->mat_handle_cap) return 0;
    if (q->mat_handle_cap >= JAM_QJS_MAX_REQ_HANDLES) return -1;
    size_t next_cap = q->mat_handle_cap == 0u ? 64u : q->mat_handle_cap * 2u;
    if (next_cap > JAM_QJS_MAX_REQ_HANDLES) next_cap = JAM_QJS_MAX_REQ_HANDLES;
    size_t elem_sz = sizeof(*q->mat_handles);
    if (next_cap > SIZE_MAX / elem_sz) return -1;
    size_t old_bytes = q->mat_handle_cap * elem_sz;
    size_t next_bytes = next_cap * elem_sz;
    size_t delta = next_bytes - old_bytes;
    if (jam_qjs_over_limit(q->rt_wrap, delta)) return -1;
    void *grown = realloc(q->mat_handles, next_bytes);
    if (!grown) return -1;
    q->mat_handles = grown;
    if (q->rt_wrap) q->rt_wrap->mem_used_bytes += delta;
    q->mat_handle_cap = next_cap;
    return 0;
}

static int ensure_pin_handle_cap(JamQjsContext *q) {
    return ensure_handle_vec_cap(q, &q->pin_handles, &q->pin_handle_cap, q->pin_handle_count);
}

static void free_mat_handles(JamQjsContext *ctx) {
    if (!ctx) return;
    size_t old_bytes = ctx->mat_handle_cap * sizeof(*ctx->mat_handles);
    if (ctx->rt_wrap) ctx->rt_wrap->mem_used_bytes = ctx->rt_wrap->mem_used_bytes >= old_bytes ? (ctx->rt_wrap->mem_used_bytes - old_bytes) : 0u;
    free(ctx->mat_handles);
    ctx->mat_handles = NULL;
    ctx->mat_handle_count = 0u;
    ctx->mat_handle_cap = 0u;
    ctx->mat_mark_depth = 0u;
}

static void free_pin_handles(JamQjsContext *ctx) {
    free_handle_vec(ctx, &ctx->pin_handles, &ctx->pin_handle_count, &ctx->pin_handle_cap);
}

static void track_materialized_jsval(JamQjsContext *q, JSValue v, const void *src_ptr) {
    if (!JS_VALUE_HAS_REF_COUNT(v)) return;
    size_t idx = q->mat_handle_count++;
    q->mat_handles[idx].val = v;
    q->mat_handles[idx].src = (uintptr_t)src_ptr;
}

static void track_pin_jsval(JamQjsContext *q, JSValue v) {
    if (!JS_VALUE_HAS_REF_COUNT(v)) return;
    q->pin_handles[q->pin_handle_count++] = v;
}

uint64_t jam_qjs_pin_arena_val(JamRequestCtx *req, uint64_t val) {
    if (!req || !req->qjs_ctx || !req->qjs_ctx->ctx || val == JAM_DEOPT_SENTINEL) return val;
    JSValue v = (JSValue)val;
    if (!JS_VALUE_HAS_REF_COUNT(v) || (((uint64_t)v & 1ULL) != 0ULL)) return val;
    JamQjsContext *q = req->qjs_ctx;
    size_t n = q->pin_handle_count;
    size_t lo = n > 8u ? (n - 8u) : 0u;
    for (size_t i = n; i > lo; ) {
        if (q->pin_handles[--i] == v) return val;
    }
    if (ensure_pin_handle_cap(q) != 0) {
        req->has_exception = 1;
        return JAM_DEOPT_SENTINEL;
    }
    JSValue dv = JS_DupValue(q->ctx, v);
    track_pin_jsval(q, dv);
    return (uint64_t)dv;
}

static int pin_arena_vals_in_slice(JamRequestCtx *req, const uint64_t *vals, uint32_t n) {
    for (uint32_t i = 0u; i < n; i++) {
        uint64_t v = vals[i];
        if (!is_jam_arena_val(v) && JS_VALUE_HAS_REF_COUNT((JSValue)v)) {
            if (jam_qjs_pin_arena_val(req, v) == JAM_DEOPT_SENTINEL && v != JAM_DEOPT_SENTINEL) return -1;
        }
    }
    return 0;
}

static int jsval_to_nonneg_u32_idx(uint64_t v, uint32_t *out) {
    if (JS_VALUE_GET_TAG((JSValue)v) == JS_TAG_INT) {
        int32_t iv = JS_VALUE_GET_INT((JSValue)v);
        if (iv < 0) return 0;
        *out = (uint32_t)iv;
        return 1;
    }
    if (!is_jam_arena_val(v) && (uint32_t)(v >> 48) < 0xFFF1u) {
        double d = 0.0;
        memcpy(&d, &v, sizeof(d));
        if (d >= 0.0 && d <= (double)UINT32_MAX) {
            uint32_t u = (uint32_t)d;
            if ((double)u == d) { *out = u; return 1; }
        }
    }
    return 0;
}

/* Matches quickjs.c:130-131 enum JS_CLASS_OBJECT / JS_CLASS_ARRAY. */
#define JAM_QJS_CLASS_OBJECT 1u
#define JAM_QJS_CLASS_ARRAY  2u

static uint32_t jam_fnv1a_32(const uint8_t *p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 0u; i < n; i++) {
        h ^= (uint32_t)p[i];
        h *= 16777619u;
    }
    return h;
}

static uint64_t arena_obj_get_direct(JamRequestCtx *req, uint64_t obj, const uint8_t *kp, uint32_t kl, int *hit) {
    *hit = 0;
    const JamArenaObj *o = (const JamArenaObj *)jam_arena_val_ptr(obj);
    if (!o || o->qjs_mat != 0u) return 0u;
    const JamHostApi *api = jam_host_api_default();
    uint32_t h = jam_fnv1a_32(kp, (size_t)kl);
    uint64_t v = api->arena_obj_get_str(req, obj, kp, kl, h);
    if (v != JAM_DEOPT_SENTINEL) {
        if (v != (uint64_t)JS_UNDEFINED || api->arena_obj_has_str(req, obj, kp, kl, h) != 0) {
            *hit = 1;
            return v;
        }
        /* Missing own property on plain object (proto_val == 0): check Object.prototype
         * without materializing `obj` so destructuring optional fields stays in JamArena. */
        if (o->proto_val == 0u && req->proto_epoch_ptr && *req->proto_epoch_ptr == 1u && req->qjs_ctx && req->qjs_ctx->ctx) {
            JSContext *c = req->qjs_ctx->ctx;
            JSAtom atom = JS_NewAtomLen(c, kp ? (const char *)kp : "", (size_t)kl);
            if (atom != JS_ATOM_NULL) {
                JSValue proto = JS_GetClassProto(c, JAM_QJS_CLASS_OBJECT);
                int has = JS_IsObject(proto) ? JS_HasProperty(c, proto, atom) : 0;
                JS_FreeValue(c, proto);
                JS_FreeAtom(c, atom);
                if (has == 0) {
                    *hit = 1;
                    return (uint64_t)JS_UNDEFINED;
                }
                if (has < 0) clear_exc(c);
            } else {
                clear_exc(c);
            }
        }
    }
    return 0u;
}

static int32_t arena_obj_set_direct(JamRequestCtx *req, uint64_t obj, const uint8_t *kp, uint32_t kl, uint64_t val, int *handled) {
    *handled = 0;
    const JamArenaObj *o = (const JamArenaObj *)jam_arena_val_ptr(obj);
    if (!o || o->qjs_mat != 0u) return 0;
    if (kl == 9u && kp && memcmp(kp, "__proto__", 9u) == 0) return 0;
    const JamHostApi *api = jam_host_api_default();
    uint32_t h = jam_fnv1a_32(kp, (size_t)kl);
    if (o->proto_val != 0u && api->arena_obj_has_str(req, obj, kp, kl, h) == 0) return 0;
    int32_t rc = api->arena_obj_set_str(req, obj, kp, kl, h, val);
    if (rc == 0) {
        *handled = 1;
        return 1;
    }
    if (req->has_exception) {
        *handled = 1;
        return -1;
    }
    return 0;
}

static int arena_extract_str_key(
    JSContext *c, uint64_t key,
    const uint8_t **out_ptr, uint32_t *out_len, const char **out_cstr
) {
    *out_ptr = NULL;
    *out_len = 0u;
    *out_cstr = NULL;
    if ((uint32_t)(key >> 48) == JAM_TAG_ARENA_STR) {
        const JamArenaStr *s = (const JamArenaStr *)jam_arena_val_ptr(key);
        if (!s) return 0;
        *out_ptr = (const uint8_t *)(s + 1);
        *out_len = s->byte_len;
        return 1;
    }
    if (key != JAM_DEOPT_SENTINEL && JS_IsString((JSValue)key)) {
        size_t slen = 0u;
        const char *cs = JS_ToCStringLen(c, &slen, (JSValue)key);
        if (!cs) { clear_exc(c); return 0; }
        if (slen > (size_t)UINT32_MAX) { JS_FreeCString(c, cs); return 0; }
        *out_ptr = (const uint8_t *)cs;
        *out_len = (uint32_t)slen;
        *out_cstr = cs;
        return 1;
    }
    return 0;
}

static JSValue materialize_arena_val_rec(JamQjsContext *q, uint64_t handle, uint32_t depth) {
    if (!q || !q->ctx || depth > 128u) return JS_UNDEFINED;
    if (handle == JAM_DEOPT_SENTINEL) return JS_UNDEFINED;
    if (!is_jam_arena_val(handle)) return (JSValue)handle;
    JSContext *c = q->ctx;
    uint32_t tag = (uint32_t)(handle >> 48);
    void *ptr = jam_arena_val_ptr(handle);
    if (!ptr) return JS_UNDEFINED;

    switch (tag) {
    case JAM_TAG_ARENA_CELL: {
        const JamArenaCell *cell = (const JamArenaCell *)ptr;
        return materialize_arena_val_rec(q, cell->val, depth + 1u);
    }
    case JAM_TAG_ARENA_STR: {
        JamArenaStr *s = (JamArenaStr *)ptr;
        if (s->qjs_mat != 0u) return (JSValue)s->qjs_mat;
        if (ensure_mat_handle_cap(q) != 0) return JS_UNDEFINED;
        const char *bytes = (const char *)(s + 1);
        JSValue v = JS_NewStringLen(c, bytes, (size_t)s->byte_len);
        if (JS_IsException(v)) { clear_exc(c); return JS_UNDEFINED; }
        s->qjs_mat = (uint64_t)v;
        track_materialized_jsval(q, v, s);
        return v;
    }
    case JAM_TAG_ARENA_ARR: {
        JamArenaArr *a = (JamArenaArr *)ptr;
        if (a->qjs_mat != 0u) return (JSValue)a->qjs_mat;
        if (a->len > a->cap) return JS_UNDEFINED;
        if (ensure_mat_handle_cap(q) != 0) return JS_UNDEFINED;
        JSValue arr = JS_NewArray(c);
        if (JS_IsException(arr)) { clear_exc(c); return JS_UNDEFINED; }
        /* Cache qjs_mat and pin in mat_handles BEFORE recursing for cycle safety. */
        a->qjs_mat = (uint64_t)arr;
        track_materialized_jsval(q, arr, a);
        if (a->data && a->len > 0u) {
            for (uint32_t i = 0u; i < a->len; i++) {
                JSValue elem = materialize_arena_val_rec(q, a->data[i], depth + 1u);
                if (JS_SetPropertyUint32(c, arr, i, JS_DupValue(c, elem)) < 0) clear_exc(c);
            }
        }
        return arr;
    }
    case JAM_TAG_ARENA_OBJ: {
        JamArenaObj *o = (JamArenaObj *)ptr;
        if (o->qjs_mat != 0u) return (JSValue)o->qjs_mat;
        if (o->prop_len > o->prop_cap) return JS_UNDEFINED;
        for (uint32_t i = 0u; i < q->mat_proto_depth; i++) {
            if (q->mat_proto_active[i] == o) return JS_UNDEFINED;
        }
        JSValue proto = JS_UNDEFINED;
        int has_valid_proto = 0;
        if (o->proto_val != 0u) {
            if (q->mat_proto_depth >= 32u) return JS_UNDEFINED;
            q->mat_proto_active[q->mat_proto_depth++] = o;
            proto = materialize_arena_val_rec(q, o->proto_val, depth + 1u);
            q->mat_proto_depth--;
            has_valid_proto = JS_IsObject(proto) || JS_IsNull(proto);
        }
        if (ensure_mat_handle_cap(q) != 0) return JS_UNDEFINED;
        JSValue obj = has_valid_proto ? JS_NewObjectProto(c, proto) : JS_NewObject(c);
        if (JS_IsException(obj)) { clear_exc(c); return JS_UNDEFINED; }
        /* Cache qjs_mat and pin in mat_handles BEFORE recursing for cycle safety. */
        o->qjs_mat = (uint64_t)obj;
        track_materialized_jsval(q, obj, o);
        if (o->keys_ptr && o->vals_ptr && o->prop_len > 0u) {
            for (uint32_t i = 0u; i < o->prop_len; i++) {
                const JamArenaPropKey *k = &o->keys_ptr[i];
                if (!k->name_ptr && k->name_len > 0u) continue;
                JSAtom atom = JS_NewAtomLen(c, k->name_ptr ? (const char *)k->name_ptr : "", (size_t)k->name_len);
                if (atom == JS_ATOM_NULL) { clear_exc(c); continue; }
                JSValue pv = materialize_arena_val_rec(q, o->vals_ptr[i], depth + 1u);
                if (JS_DefinePropertyValue(c, obj, atom, JS_DupValue(c, pv), JS_PROP_C_W_E) < 0) clear_exc(c);
                JS_FreeAtom(c, atom);
            }
        }
        return obj;
    }
    case JAM_TAG_ARENA_CLO: {
        JamArenaClo *cl = (JamArenaClo *)ptr;
        if (cl->qjs_mat != 0u) return (JSValue)cl->qjs_mat;
        if (!cl->fn_ptr || cl->cap_count > 4096u) return JS_UNDEFINED;
        if (ensure_mat_handle_cap(q) != 0) return JS_UNDEFINED;
        /* Allocate closure shell with NULL (JS_UNDEFINED) caps, cache qjs_mat,
         * and pin in mat_handles BEFORE recursing on captures for cycle safety. */
        JSValue fn = JS_AotClosureNewWithCaps(c, aot_closure_trampoline, cl->fn_ptr, cl->cap_count, NULL, (int)(cl->cflags & 0x3FFFFu));
        if (JS_IsException(fn)) { clear_exc(c); return JS_UNDEFINED; }
        cl->qjs_mat = (uint64_t)fn;
        track_materialized_jsval(q, fn, cl);
        const uint64_t *raw_caps = (const uint64_t *)(cl + 1);
        for (uint32_t i = 0u; i < cl->cap_count; i++) {
            /* Preserve internal JamArenaCell capture boxes verbatim so live mutable
             * closures invoked from QuickJS still read/write the shared cell. */
            if ((uint32_t)(raw_caps[i] >> 48) == JAM_TAG_ARENA_CELL) {
                if (q->active_req) jam_arena_dyn_mark_escape_if_young(q->active_req->arena, raw_caps[i]);
                JS_AotClosureSetCap(c, fn, i, (JSValue)raw_caps[i]);
            } else {
                JSValue cv = materialize_arena_val_rec(q, raw_caps[i], depth + 1u);
                JS_AotClosureSetCap(c, fn, i, cv);
            }
        }
        return fn;
    }
    case JAM_TAG_ARENA_MAP:
    case JAM_TAG_ARENA_PROMISE:
    default:
        return JS_UNDEFINED;
    }
}

static JSValue jam_qjs_materialize_arena_val(JamQjsContext *q, uint64_t handle) {
    return materialize_arena_val_rec(q, handle, 0u);
}

static JSValue lookup_jsval(JamQjsContext *qctx, uint64_t handle) {
    if (unlikely(((uint32_t)(handle >> 48) - JAM_TAG_ARENA_FIRST) <= 6u)) {
        return jam_qjs_materialize_arena_val(qctx, handle);
    }
    return handle == JAM_DEOPT_SENTINEL ? JS_UNDEFINED : (JSValue)handle;
}

static inline void sync_req_v8(JamQjsContext *q, JamRequestCtx *req) {
    if (!req || !q) return;
    uint32_t n = 0u;
    req->cached_shapes = q->ctx ? JS_AotCachedShapes(q->ctx, &n) : NULL;
    req->cached_shape_count = n;
    req->pgo_sites = q->pgo_sites; req->pgo_site_count = q->pgo_site_count;
    req->abi_v7_flags = q->pgo_sites ? (req->abi_v7_flags | JAM_ABI_V7_FLAG_PGO_CAPTURE) : (req->abi_v7_flags & ~JAM_ABI_V7_FLAG_PGO_CAPTURE);
    req->mod_cell_vals = (uint64_t *)q->mod_cell_vals;
    req->mod_cell_len = q->mod_cell_len;
    req->class_proto_ptr = q->ctx ? JS_AotClassProtoPtr(q->ctx) : NULL;
}
static JSValue aot_closure_trampoline(JSContext *c, JSValueConst tv, int ac, JSValueConst *av, int m, void *op);
void jam_qjs_set_active_req(JamQjsContext *ctx, JamRequestCtx *req) {
    if (!ctx) return;
    ctx->active_req = req;
    if (req && ctx->ctx) { JSCClosure *tr = aot_closure_trampoline; memcpy(&req->aot_trampoline_ptr, &tr, sizeof(tr)); req->proto_epoch_ptr = JS_AotProtoEpochPtr(ctx->ctx); if (ctx->rt) JS_UpdateStackTop(ctx->rt); req->stack_limit = JS_AotStackLimit(ctx->ctx); }
    if (req) sync_req_v8(ctx, req);
}

enum {
    QJS_ATOM_FETCH = 0, QJS_ATOM_URL, QJS_ATOM_METHOD, QJS_ATOM_BODY,
    QJS_ATOM_STATUS, QJS_ATOM_CT, QJS_ATOM_HDRS_WIRE, QJS_ATOM_IS_STREAM,
    QJS_ATOM_STREAM_OBJ, QJS_ATOM_PULL_FN, QJS_ATOM_K_HDR_BUF, QJS_ATOM_SYM_ITER
};
static const char *const kInboundAtomNames[10] = {
    "fetch", "url", "method", "body", "status", "ct", "headersWire", "isStream", "streamObj", "pullFn"
};
static void init_inbound_atoms(JamQjsContext *qctx) {
    for (int i = 0; i < 10; i++)
        if (qctx->inbound_atoms[i] == JS_ATOM_NULL) {
            qctx->inbound_atoms[i] = JS_NewAtom(qctx->ctx, kInboundAtomNames[i]);
            if (qctx->inbound_atoms[i] == JS_ATOM_NULL) clear_exc(qctx->ctx);
        }
}
static void clear_fast_res(JamQjsContext *qctx) {
    if (!qctx || !qctx->ctx || !JS_IsObject(qctx->fast_res_arr)) return;
    static const uint32_t kSlots[4] = { 0u, 2u, 3u, 4u };
    for (int i = 0; i < 4; i++)
        if (JS_SetPropertyUint32(qctx->ctx, qctx->fast_res_arr, kSlots[i], JS_UNDEFINED) < 0) clear_exc(qctx->ctx);
}
static JSValue norm_exc_undef(JSContext *ctx, JSValue v) {
    if (JS_IsException(v)) { clear_exc(ctx); return JS_UNDEFINED; }
    return v;
}
int32_t jam_qjs_is_active_ctx(JSContext *js_ctx, JSValueConst v) {
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    return (qctx && JS_IsObject(qctx->active_inbound_ctx) && JS_IsObject(v) && JS_VALUE_GET_PTR(qctx->active_inbound_ctx) == JS_VALUE_GET_PTR(v)) ? 1 : 0;
}

static void aot_materialize_exc(JamRequestCtx *req);

static int ensure_mod_old_cap(JamQjsContext *qctx) {
    if (qctx->mod_old_count < qctx->mod_old_cap) return 0;
    static const char kCapMsg[] = "JS handle table limit exceeded";
    static const char kOomMsg[] = "out of memory growing module-cell handle table";
    if (qctx->mod_old_cap >= JAM_QJS_MAX_REQ_HANDLES) {
        set_req_oom_err(qctx, kCapMsg, sizeof(kCapMsg) - 1u);
        return -1;
    }
    size_t next_cap = qctx->mod_old_cap == 0 ? 16u : qctx->mod_old_cap * 2u;
    if (next_cap > JAM_QJS_MAX_REQ_HANDLES) next_cap = JAM_QJS_MAX_REQ_HANDLES;
    if (next_cap > SIZE_MAX / sizeof(JSValue)) {
        set_req_oom_err(qctx, kOomMsg, sizeof(kOomMsg) - 1u);
        return -1;
    }
    size_t old_bytes = qctx->mod_old_cap * sizeof(JSValue);
    size_t next_bytes = next_cap * sizeof(JSValue);
    size_t delta = next_bytes - old_bytes;
    if (jam_qjs_over_limit(qctx->rt_wrap, delta)) {
        set_req_oom_err(qctx, kOomMsg, sizeof(kOomMsg) - 1u);
        return -1;
    }
    JSValue *grown = (JSValue *)realloc(qctx->mod_old_handles, next_bytes);
    if (!grown) {
        set_req_oom_err(qctx, kOomMsg, sizeof(kOomMsg) - 1u);
        return -1;
    }
    if (qctx->rt_wrap) qctx->rt_wrap->mem_used_bytes += delta;
    qctx->mod_old_handles = grown;
    qctx->mod_old_cap = next_cap;
    return 0;
}

static void free_mod_old_handles(JamQjsContext *ctx) {
    if (!ctx) return;
    size_t old_bytes = ctx->mod_old_cap * sizeof(JSValue);
    if (ctx->rt_wrap) ctx->rt_wrap->mem_used_bytes = ctx->rt_wrap->mem_used_bytes >= old_bytes ? (ctx->rt_wrap->mem_used_bytes - old_bytes) : 0u;
    free(ctx->mod_old_handles);
    ctx->mod_old_handles = NULL;
    ctx->mod_old_cap = 0;
}

static void free_req_handles(JamQjsContext *ctx) {
    if (!ctx) return;
    size_t old_bytes = ctx->req_handle_cap * sizeof(JSValue);
    if (ctx->rt_wrap) ctx->rt_wrap->mem_used_bytes = ctx->rt_wrap->mem_used_bytes >= old_bytes ? (ctx->rt_wrap->mem_used_bytes - old_bytes) : 0u;
    free(ctx->req_handles);
    ctx->req_handles = NULL;
    ctx->req_handle_cap = 0;
}

void jam_qjs_restore_post_init(JamQjsContext *q);

void jam_qjs_release_request_handles(JamQjsContext *ctx) {
    if (!ctx || !ctx->ctx) return; JS_AotAwaitDetachAll(ctx->ctx);
    if (ctx->post_init_snapped && (!ctx->active_req || !ctx->active_req->in_module_init)) {
        jam_qjs_restore_post_init(ctx);
    }
    if (ctx->active_req && ctx->active_req->has_exception) aot_materialize_exc(ctx->active_req);
    for (size_t i = 0; i < ctx->req_handle_count; i++) { JS_FreeValue(ctx->ctx, ctx->req_handles[i] & ~1ULL); ctx->req_handles[i] = JS_UNDEFINED; }
    for (size_t i = 0; i < ctx->mod_old_count; i++) { JS_FreeValue(ctx->ctx, ctx->mod_old_handles[i]); ctx->mod_old_handles[i] = JS_UNDEFINED; }
    for (size_t i = 0; i < ctx->mat_handle_count; i++) { JS_FreeValue(ctx->ctx, ctx->mat_handles[i].val); ctx->mat_handles[i].val = JS_UNDEFINED; ctx->mat_handles[i].src = 0u; }
    for (size_t i = 0; i < ctx->pin_handle_count; i++) { JS_FreeValue(ctx->ctx, ctx->pin_handles[i]); ctx->pin_handles[i] = JS_UNDEFINED; }
    ctx->req_handle_count = 0; ctx->mod_old_count = 0; ctx->mat_handle_count = 0; ctx->mat_mark_depth = 0u; ctx->pin_handle_count = 0; ctx->mat_proto_depth = 0u; ctx->req_handle_active = 0; ctx->req_handle_peak = 0; ctx->req_handle_mark_hi = 0; JS_FreeValue(ctx->ctx, ctx->pending_aot_exc); ctx->pending_aot_exc = JS_UNDEFINED;
    JS_FreeValue(ctx->ctx, ctx->active_inbound_ctx); ctx->active_inbound_ctx = JS_UNDEFINED;
    clear_fast_res(ctx);
    if (ctx->req_handle_cap > 4096u) free_req_handles(ctx);
    if (ctx->mod_old_cap > 4096u) free_mod_old_handles(ctx);
    if (ctx->mat_handle_cap > 4096u) free_mat_handles(ctx);
    if (ctx->pin_handle_cap > 4096u) free_pin_handles(ctx);
}

uint64_t jam_qjs_active_handle_count(const JamQjsContext *ctx) {
    return ctx ? (uint64_t)ctx->req_handle_active : 0;
}

size_t jam_qjs_req_handle_peak(const JamQjsContext *qctx) {
    return qctx ? qctx->req_handle_peak : 0u;
}

int32_t jam_qjs_oom_hit(const JamQjsContext *ctx) {
    return (ctx && ctx->rt_wrap && (ctx->rt_wrap->oom_hit || ctx->rt_wrap->req_oom_hit)) ? 1 : 0;
}

void jam_qjs_clear_oom_hit(JamQjsContext *ctx) {
    if (ctx && ctx->rt_wrap) {
        ctx->rt_wrap->oom_hit = 0;
        ctx->rt_wrap->req_oom_hit = 0;
    }
}

void jam_qjs_set_inbound_dispatch(JSContext *js_ctx, JSValueConst dispatch_fn, JSValueConst extract_fn, JSValueConst fast_cfg) {
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (!qctx || !JS_IsUndefined(qctx->dispatch_fn)) return;
    qctx->dispatch_fn = JS_DupValue(js_ctx, dispatch_fn);
    qctx->extract_fn = JS_DupValue(js_ctx, extract_fn);
    if (JS_IsObject(fast_cfg)) {
        qctx->inbound_req_proto = norm_exc_undef(js_ctx, JS_GetPropertyStr(js_ctx, fast_cfg, "reqProto"));
        qctx->inbound_ctx_proto = norm_exc_undef(js_ctx, JS_GetPropertyStr(js_ctx, fast_cfg, "ctxProto"));
        qctx->fast_res_arr = norm_exc_undef(js_ctx, JS_GetPropertyStr(js_ctx, fast_cfg, "fastRes"));
        JSValue kh = norm_exc_undef(js_ctx, JS_GetPropertyStr(js_ctx, fast_cfg, "kHdrBuf"));
        qctx->inbound_atoms[QJS_ATOM_K_HDR_BUF] = JS_IsSymbol(kh) ? JS_ValueToAtom(js_ctx, kh) : JS_ATOM_NULL;
        JS_FreeValue(js_ctx, kh); clear_exc(js_ctx);
    }
}

static int jam_qjs_over_limit(JamQjsRuntime *w, size_t add) {
    if (!w || w->mem_limit_bytes == 0) return 0;
    if (w->mem_used_bytes < w->mem_baseline_bytes) w->mem_baseline_bytes = w->mem_used_bytes;
    size_t eff = w->mem_used_bytes - w->mem_baseline_bytes;
    if (add > w->mem_limit_bytes || eff > w->mem_limit_bytes - add) {
        w->oom_hit = 1;
        return 1;
    }
    return 0;
}

static void *jam_qjs_mf_malloc(void *opaque, size_t size) {
    JamQjsRuntime *w = (JamQjsRuntime *)opaque;
    if (size == 0 || jam_qjs_over_limit(w, size)) return NULL;
    void *p = malloc(size);
    if (!p) { if (w) w->oom_hit = 1; return NULL; }
    if (w) w->mem_used_bytes += js__malloc_usable_size(p);
    return p;
}

static void *jam_qjs_mf_calloc(void *opaque, size_t count, size_t size) {
    JamQjsRuntime *w = (JamQjsRuntime *)opaque;
    if (count == 0 || size == 0) return NULL;
    if (count > SIZE_MAX / size) { if (w) w->oom_hit = 1; return NULL; }
    if (jam_qjs_over_limit(w, count * size)) return NULL;
    void *p = calloc(count, size);
    if (!p) { if (w) w->oom_hit = 1; return NULL; }
    if (w) w->mem_used_bytes += js__malloc_usable_size(p);
    return p;
}

static void jam_qjs_mf_free(void *opaque, void *ptr) {
    if (!ptr) return;
    JamQjsRuntime *w = (JamQjsRuntime *)opaque;
    if (w) {
        size_t sz = js__malloc_usable_size(ptr);
        w->mem_used_bytes = w->mem_used_bytes >= sz ? (w->mem_used_bytes - sz) : 0;
    }
    free(ptr);
}

static void *jam_qjs_mf_realloc(void *opaque, void *ptr, size_t size) {
    if (!ptr) return jam_qjs_mf_malloc(opaque, size);
    if (size == 0) { jam_qjs_mf_free(opaque, ptr); return NULL; }
    JamQjsRuntime *w = (JamQjsRuntime *)opaque;
    size_t old_sz = js__malloc_usable_size(ptr);
    if (size > old_sz && jam_qjs_over_limit(w, size - old_sz)) return NULL;
    void *np = realloc(ptr, size);
    if (!np) { if (w) w->oom_hit = 1; return NULL; }
    if (w) {
        size_t new_sz = js__malloc_usable_size(np);
        w->mem_used_bytes = (w->mem_used_bytes >= old_sz ? (w->mem_used_bytes - old_sz) : 0) + new_sz;
    }
    return np;
}

static const JSMallocFunctions g_jam_qjs_mf = {
    .js_calloc = jam_qjs_mf_calloc,
    .js_malloc = jam_qjs_mf_malloc,
    .js_free = jam_qjs_mf_free,
    .js_realloc = jam_qjs_mf_realloc,
    .js_malloc_usable_size = js__malloc_usable_size,
};

JamQjsRuntime *jam_qjs_runtime_new(uint64_t memory_limit_bytes) {
    JamQjsRuntime *wrap = (JamQjsRuntime *)calloc(1, sizeof(JamQjsRuntime));
    if (!wrap) return NULL;
    wrap->mem_limit_bytes = (size_t)memory_limit_bytes;
    JSRuntime *rt = JS_NewRuntime2(&g_jam_qjs_mf, wrap);
    if (!rt) { free(wrap); return NULL; }
    JS_SetMemoryLimit(rt, 0);
    JS_SetGCThreshold(rt, 256u * 1024u);
    JS_SetMaxStackSize(rt, 4u * 1024u * 1024u);
    wrap->rt = rt;
    return wrap;
}

void jam_qjs_set_memory_limit(JamQjsRuntime *rt, uint64_t memory_limit_bytes) {
    if (rt && rt->rt && memory_limit_bytes > 0) {
        rt->mem_limit_bytes = (size_t)memory_limit_bytes;
        rt->oom_hit = 0;
    }
}

void jam_qjs_snapshot_baseline(JamQjsRuntime *rt) {
    if (!rt) return;
    rt->mem_baseline_bytes = rt->mem_used_bytes;
    if (rt->rt) {
        JSMemoryUsage mu;
        JS_ComputeMemoryUsage(rt->rt, &mu);
        size_t live = (mu.malloc_size > 0) ? (size_t)mu.malloc_size : 0u;
        size_t pad = 256u * 1024u;
        JS_SetGCThreshold(rt->rt, (live <= SIZE_MAX - pad) ? (live + pad) : SIZE_MAX);
    }
}

void jam_qjs_runtime_free(JamQjsRuntime *rt) {
    if (!rt) return;
    if (rt->rt) { JS_FreeRuntime(rt->rt); rt->rt = NULL; }
    free(rt);
}

static int qjs_interrupt_handler(JSContext *ctx, void *opaque) {
    (void)ctx;
    JamQjsContext *qctx = (JamQjsContext *)opaque;
    return (qctx && req_is_timed_out(qctx->active_req) && qctx->active_req->interrupt_flag
        && *qctx->active_req->interrupt_flag != 0) ? 1 : 0;
}

static void maybe_shrink_timer_payloads(JamQjsContext *qctx) {
    if (!qctx || qctx->timer_payload_active != 0) return;
    qctx->timer_payload_len = 0;
    if (qctx->timer_payload_cap > 256u) {
        free(qctx->timer_payloads);
        qctx->timer_payloads = NULL;
        qctx->timer_payload_cap = 0;
    }
}

static void free_timer_slot(JamQjsContext *qctx, JamQjsTimerPayload *t) {
    if (!qctx || !qctx->ctx || !t || !t->active) return;
    JS_FreeValue(qctx->ctx, t->fn);
    free_js_args(qctx->ctx, t->args, t->argc);
    memset(t, 0, sizeof(*t));
    if (qctx->timer_payload_active > 0) qctx->timer_payload_active--;
}

static int push_arm_timer_ev(JamSchedOutbox *outbox, uint32_t stream_id, uint32_t tid, uint32_t eff_delay) {
    uint64_t now_ns = jam_sched_outbox_next_timer_clock_ns(outbox);
    uint64_t delta_ns = (uint64_t)eff_delay * 1000000ull;
    JamSchedEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = JAM_SCHED_EV_ARM_QJS_TIMER;
    ev.stream_id = stream_id;
    ev.op_id = tid;
    ev.wake_at_ns = (delta_ns > UINT64_MAX - 1ull - now_ns) ? (UINT64_MAX - 1ull) : (now_ns + delta_ns);
    return jam_sched_outbox_push(outbox, &ev);
}

static JamQjsTimerPayload *alloc_timer_payload_slot(JamQjsContext *qctx) {
    if (!qctx) return NULL;
    if (qctx->timer_payload_active < qctx->timer_payload_len) {
        for (size_t i = 0; i < qctx->timer_payload_len; i++) {
            if (!qctx->timer_payloads[i].active) return &qctx->timer_payloads[i];
        }
    }
    if (qctx->timer_payload_len == qctx->timer_payload_cap) {
        if (qctx->timer_payload_cap >= JAM_QJS_MAX_TIMERS) return NULL;
        size_t next_cap = qctx->timer_payload_cap == 0 ? 16u : qctx->timer_payload_cap * 2u;
        if (next_cap > JAM_QJS_MAX_TIMERS) next_cap = JAM_QJS_MAX_TIMERS;
        JamQjsTimerPayload *grown = (JamQjsTimerPayload *)realloc(
            qctx->timer_payloads, next_cap * sizeof(JamQjsTimerPayload));
        if (!grown) return NULL;
        memset(grown + qctx->timer_payload_cap, 0, (next_cap - qctx->timer_payload_cap) * sizeof(JamQjsTimerPayload));
        qctx->timer_payloads = grown;
        qctx->timer_payload_cap = next_cap;
    }
    return &qctx->timer_payloads[qctx->timer_payload_len++];
}

int32_t jam_qjs_arm_timer(
    JSContext *js_ctx, JSValueConst fn_or_code, int is_code_str, int is_interval,
    uint32_t delay_ms, int targc, JSValueConst *targv, uint32_t *out_id
) {
    if (out_id) *out_id = 0u;
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (!qctx || !qctx->outbox) { JS_ThrowInternalError(js_ctx, "scheduler outbox unavailable"); return -1; }
    if (targc < 0 || targc > JAM_QJS_MAX_TIMER_ARGS) { JS_ThrowRangeError(js_ctx, "too many timer arguments"); return -1; }
    if (delay_ms > 86400000u) delay_ms = 86400000u;
    uint32_t nesting = qctx->timer_nesting_level < 100u ? qctx->timer_nesting_level + 1u : qctx->timer_nesting_level;
    uint32_t eff_delay = (nesting > 5u && delay_ms < 4u) ? 4u : delay_ms;
    JamQjsTimerPayload *slot = alloc_timer_payload_slot(qctx);
    if (!slot) { JS_ThrowInternalError(js_ctx, "too many active timers"); return -1; }
    uint32_t tid = (++qctx->next_timer_id) & 0x7FFFFFFFu;
    if (tid == 0u) tid = (++qctx->next_timer_id) & 0x7FFFFFFFu;
    uint32_t stream_id = qctx->active_req ? qctx->active_req->stream_id : 0u;
    JSValue *args = NULL;
    if (targc > 0 && targv) {
        args = (JSValue *)js_malloc(js_ctx, (size_t)targc * sizeof(JSValue));
        if (!args) { JS_ThrowOutOfMemory(js_ctx); return -1; }
        for (int i = 0; i < targc; i++) args[i] = JS_DupValue(js_ctx, targv[i]);
    }
    if (push_arm_timer_ev(qctx->outbox, stream_id, tid, eff_delay) != 0) {
        free_js_args(js_ctx, args, targc);
        JS_ThrowInternalError(js_ctx, "scheduler event queue full");
        return -1;
    }
    *slot = (JamQjsTimerPayload){
        .id = tid, .stream_id = stream_id, .delay_ms = delay_ms, .nesting_level = nesting,
        .fn = JS_DupValue(js_ctx, fn_or_code), .args = args, .argc = targc,
        .active = 1u, .is_interval = is_interval ? 1u : 0u, .is_code_str = is_code_str ? 1u : 0u,
    };
    qctx->timer_payload_active++;
    if (out_id) *out_id = tid;
    return 0;
}

int32_t jam_qjs_queue_task(JSContext *js_ctx, JSValueConst fn) {
    if (!js_ctx || !JS_IsFunction(js_ctx, fn)) {
        if (js_ctx) JS_ThrowTypeError(js_ctx, "queueTask requires a function");
        return -1;
    }
    JamQjsContext *qctx = (JamQjsContext *)JS_GetContextOpaque(js_ctx);
    if (!qctx || !qctx->outbox) { JS_ThrowInternalError(js_ctx, "scheduler outbox unavailable"); return -1; }
    JamQjsTimerPayload *slot = alloc_timer_payload_slot(qctx);
    if (!slot) { JS_ThrowInternalError(js_ctx, "too many active timers"); return -1; }
    uint32_t seq = (++qctx->next_task_id) & 0x7FFFFFFFu;
    if (seq == 0u) seq = (++qctx->next_task_id) & 0x7FFFFFFFu;
    uint32_t tid = 0x80000000u | seq;
    uint32_t stream_id = qctx->active_req ? qctx->active_req->stream_id : 0u;
    if (push_arm_timer_ev(qctx->outbox, stream_id, tid, 0u) != 0) {
        JS_ThrowInternalError(js_ctx, "scheduler event queue full");
        return -1;
    }
    *slot = (JamQjsTimerPayload){
        .id = tid, .stream_id = stream_id, .delay_ms = 0u, .nesting_level = 0u,
        .fn = JS_DupValue(js_ctx, fn), .args = NULL, .argc = 0,
        .active = 1u, .is_interval = 0u, .is_code_str = 0u, .is_task = 1u,
    };
    qctx->timer_payload_active++;
    return 0;
}

void jam_qjs_clear_timer(JSContext *js_ctx, uint32_t tid) {
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (!qctx || tid == 0u || (tid & 0x80000000u) != 0u) return;
    uint32_t active_sid = qctx->active_req ? qctx->active_req->stream_id : 0u;
    for (size_t i = 0; i < qctx->timer_payload_len; i++) {
        JamQjsTimerPayload *slot = &qctx->timer_payloads[i];
        if (!slot->active || slot->id != tid) continue;
        if (slot->is_task) break;
        if (slot->stream_id == active_sid) {
            if (slot->in_callback) {
                slot->cancelled = 1u;
            } else {
                free_timer_slot(qctx, slot);
                maybe_shrink_timer_payloads(qctx);
                if (qctx->outbox && !jam_sched_outbox_cancel_undrained_arm(
                        qctx->outbox, JAM_SCHED_EV_ARM_QJS_TIMER, active_sid, tid)) {
                    JamSchedEvent ev;
                    memset(&ev, 0, sizeof(ev));
                    ev.kind = JAM_SCHED_EV_CANCEL_QJS_TIMER;
                    ev.stream_id = active_sid;
                    ev.op_id = tid;
                    (void)jam_sched_outbox_push(qctx->outbox, &ev);
                }
            }
        }
        break;
    }
}

void jam_qjs_push_log(JSContext *js_ctx, uint8_t level, const uint8_t *msg, size_t msg_len) {
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (!qctx) return;
    if (qctx->log_len == qctx->log_cap && qctx->log_head > 0) {
        size_t live = qctx->log_len - qctx->log_head;
        if (live > 0) memmove(qctx->log_entries, qctx->log_entries + qctx->log_head, live * sizeof(JamQjsLogEntry));
        qctx->log_head = 0;
        qctx->log_len = live;
    }
    if (qctx->log_len - qctx->log_head >= JAM_QJS_MAX_QUEUED_LOGS) {
        if (qctx->log_dropped < UINT32_MAX) qctx->log_dropped++;
        return;
    }
    size_t use_len = msg_len;
    bool truncated = false;
    if (use_len > JAM_QJS_LOG_MAX_MSG) {
        use_len = JAM_QJS_LOG_MAX_MSG - 3u;
        while (use_len > 0 && msg && (msg[use_len] & 0xC0u) == 0x80u) use_len--;
        truncated = true;
    }
    size_t alloc_len = truncated ? (use_len + 3u) : use_len;
    uint8_t *copy = NULL;
    if (alloc_len > 0) {
        copy = (uint8_t *)malloc(alloc_len);
        if (!copy) { if (qctx->log_dropped < UINT32_MAX) qctx->log_dropped++; return; }
        if (use_len > 0 && msg) memcpy(copy, msg, use_len);
        if (truncated) memcpy(copy + use_len, "...", 3u);
    }
    if (qctx->log_len == qctx->log_cap) {
        size_t ncap = qctx->log_cap == 0 ? 16u : qctx->log_cap * 2u;
        if (ncap > JAM_QJS_MAX_QUEUED_LOGS) ncap = JAM_QJS_MAX_QUEUED_LOGS;
        JamQjsLogEntry *grown = (JamQjsLogEntry *)realloc(qctx->log_entries, ncap * sizeof(JamQjsLogEntry));
        if (!grown) { free(copy); if (qctx->log_dropped < UINT32_MAX) qctx->log_dropped++; return; }
        qctx->log_entries = grown;
        qctx->log_cap = ncap;
    }
    qctx->log_entries[qctx->log_len++] = (JamQjsLogEntry){
        .stream_id = qctx->active_req ? qctx->active_req->stream_id : 0u,
        .level = level <= 4u ? level : 0u,
        .len = (uint16_t)alloc_len,
        .msg = copy,
    };
}

int32_t jam_qjs_has_pending_logs(const JamQjsContext *ctx) {
    return (ctx && (ctx->log_len > 0u || ctx->log_dropped > 0u)) ? 1 : 0;
}

uint64_t jam_qjs_drain_logs(
    JamQjsContext *ctx, uint8_t *out_buf, size_t out_cap, uint32_t *out_dropped, size_t out_dropped_cap
) {
    if (out_dropped && out_dropped_cap > 0) out_dropped[0] = 0u;
    if (!ctx) return 0;
    if (out_dropped && out_dropped_cap > 0) { out_dropped[0] = ctx->log_dropped; ctx->log_dropped = 0u; }
    if (!out_buf || out_cap < 8u || ctx->log_head >= ctx->log_len) return 0;
    size_t pos = 0;
    while (ctx->log_head < ctx->log_len) {
        JamQjsLogEntry *e = &ctx->log_entries[ctx->log_head];
        size_t rec_len = 8u + (size_t)e->len;
        if (rec_len > out_cap - pos) break;
        uint32_t sid = e->stream_id;
        out_buf[pos + 0] = (uint8_t)(sid & 0xFFu);
        out_buf[pos + 1] = (uint8_t)((sid >> 8) & 0xFFu);
        out_buf[pos + 2] = (uint8_t)((sid >> 16) & 0xFFu);
        out_buf[pos + 3] = (uint8_t)((sid >> 24) & 0xFFu);
        out_buf[pos + 4] = e->level;
        out_buf[pos + 5] = 0u;
        out_buf[pos + 6] = (uint8_t)(e->len & 0xFFu);
        out_buf[pos + 7] = (uint8_t)((e->len >> 8) & 0xFFu);
        if (e->len > 0 && e->msg) memcpy(out_buf + pos + 8u, e->msg, e->len);
        free(e->msg);
        e->msg = NULL;
        pos += rec_len;
        ctx->log_head++;
    }
    if (ctx->log_head == ctx->log_len) {
        ctx->log_head = 0;
        ctx->log_len = 0;
        if (ctx->log_cap > 64u) { free(ctx->log_entries); ctx->log_entries = NULL; ctx->log_cap = 0; }
    }
    return (uint64_t)pos;
}

static void write_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void free_cmd_entry(JamQjsCmd *e) {
    free(e->data);
    e->data = NULL;
    e->len = 0u;
}

static void cmd_queue_free(JamQjsCmdQueue *q) {
    for (size_t i = q->head; i < q->len; i++) free_cmd_entry(&q->items[i]);
    free(q->items);
    q->items = NULL;
    q->head = q->len = q->cap = 0u;
}

static void cmd_queue_cancel_stream(JamQjsCmdQueue *q, uint32_t stream_id) {
    if (q->head >= q->len) return;
    size_t w = 0u;
    for (size_t r = q->head; r < q->len; r++) {
        if (q->items[r].stream_id == stream_id) {
            free_cmd_entry(&q->items[r]);
        } else {
            q->items[w++] = q->items[r];
        }
    }
    q->head = 0u;
    q->len = w;
    if (w == 0u && q->cap > 64u) {
        free(q->items);
        q->items = NULL;
        q->cap = 0u;
    }
}

static uint32_t cmd_queue_push(
    JamQjsContext *qctx, JamQjsCmdQueue *q,
    size_t max_cmds, size_t max_payload, int alloc_id,
    uint16_t kind, uint32_t item_id, uint32_t aux,
    const uint8_t *data, size_t data_len
) {
    if (!qctx || !qctx->outbox) return 0u;
    if (data_len > max_payload || (!data && data_len > 0u)) return 0u;
    uint32_t stream_id = (qctx->active_req && qctx->active_req->stream_id != 0u)
        ? qctx->active_req->stream_id
        : qctx->default_stream_id;
    if (stream_id == 0u) return 0u;
    if (q->len == q->cap && q->head > 0u) {
        size_t live = q->len - q->head;
        if (live > 0u) memmove(q->items, q->items + q->head, live * sizeof(JamQjsCmd));
        q->head = 0u;
        q->len = live;
    }
    if (q->len - q->head >= max_cmds) return 0u;
    uint32_t assigned_id = item_id;
    if (alloc_id && assigned_id == 0u) {
        assigned_id = ++q->next_id;
        if (assigned_id == 0u) assigned_id = ++q->next_id;
    } else if (assigned_id == 0u) {
        return 0u;
    }
    if (q->len == q->cap) {
        size_t ncap = q->cap == 0u ? 16u : q->cap * 2u;
        if (ncap > max_cmds) ncap = max_cmds;
        JamQjsCmd *grown = (JamQjsCmd *)realloc(q->items, ncap * sizeof(JamQjsCmd));
        if (!grown) return 0u;
        q->items = grown;
        q->cap = ncap;
    }
    uint8_t *copy = NULL;
    if (data_len > 0u) {
        copy = (uint8_t *)malloc(data_len);
        if (!copy) return 0u;
        memcpy(copy, data, data_len);
    }
    JamSchedEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = (uint32_t)kind;
    ev.stream_id = stream_id;
    ev.op_id = assigned_id;
    ev.aux = aux;
    if (jam_sched_outbox_push(qctx->outbox, &ev) != 0) {
        free(copy);
        return 0u;
    }
    q->items[q->len++] = (JamQjsCmd){
        .stream_id = stream_id,
        .item_id = assigned_id,
        .aux = aux,
        .len = (uint32_t)data_len,
        .kind = kind,
        .data = copy,
    };
    return assigned_id;
}

static uint64_t cmd_queue_drain(JamQjsCmdQueue *q, uint8_t *out_buf, size_t out_cap) {
    if (!q || !out_buf || out_cap < 18u || q->head >= q->len) return 0u;
    size_t pos = 0u;
    while (q->head < q->len) {
        JamQjsCmd *e = &q->items[q->head];
        size_t rem = out_cap - pos;
        if (rem < 18u || (size_t)e->len > rem - 18u) break;
        write_u32_le(out_buf + pos + 0u, e->stream_id);
        write_u32_le(out_buf + pos + 4u, e->item_id);
        out_buf[pos + 8u] = (uint8_t)(e->kind & 0xFFu);
        out_buf[pos + 9u] = (uint8_t)((e->kind >> 8) & 0xFFu);
        write_u32_le(out_buf + pos + 10u, e->aux);
        write_u32_le(out_buf + pos + 14u, e->len);
        if (e->len > 0u && e->data) memcpy(out_buf + pos + 18u, e->data, (size_t)e->len);
        pos += 18u + (size_t)e->len;
        free_cmd_entry(e);
        q->head++;
    }
    if (q->head == q->len) {
        q->head = 0u;
        q->len = 0u;
        if (q->cap > 64u) {
            free(q->items);
            q->items = NULL;
            q->cap = 0u;
        }
    }
    return (uint64_t)pos;
}

static int is_valid_fetch_cmd_kind(uint16_t kind) {
    return kind == (uint16_t)JAM_SCHED_EV_FETCH_START
        || kind == (uint16_t)JAM_SCHED_EV_FETCH_REQ_BODY
        || kind == (uint16_t)JAM_SCHED_EV_FETCH_WINDOW
        || kind == (uint16_t)JAM_SCHED_EV_FETCH_ABORT;
}

static int is_valid_ws_cmd_kind(uint16_t kind) {
    return kind == (uint16_t)JAM_SCHED_EV_WS_OPEN
        || kind == (uint16_t)JAM_SCHED_EV_WS_SEND
        || kind == (uint16_t)JAM_SCHED_EV_WS_CLOSE
        || kind == (uint16_t)JAM_SCHED_EV_WS_WINDOW;
}

uint32_t jam_qjs_push_fetch_cmd(
    JSContext *js_ctx, uint16_t kind, uint32_t subfetch_id, uint32_t aux,
    const uint8_t *data, size_t data_len
) {
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (!qctx || !is_valid_fetch_cmd_kind(kind)) return 0u;
    return cmd_queue_push(
        qctx, &qctx->fetch_q, JAM_QJS_MAX_FETCH_CMDS, JAM_QJS_MAX_FETCH_PAYLOAD,
        kind == (uint16_t)JAM_SCHED_EV_FETCH_START, kind, subfetch_id, aux, data, data_len
    );
}

uint32_t jam_qjs_push_ws_cmd(
    JSContext *js_ctx, uint16_t kind, uint32_t ws_id, uint32_t aux,
    const uint8_t *data, size_t data_len
) {
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (!qctx || !is_valid_ws_cmd_kind(kind)) return 0u;
    return cmd_queue_push(
        qctx, &qctx->ws_q, JAM_QJS_MAX_WS_CMDS, JAM_QJS_MAX_WS_PAYLOAD,
        kind == (uint16_t)JAM_SCHED_EV_WS_OPEN, kind, ws_id, aux, data, data_len
    );
}

uint32_t jam_qjs_push_cache_cmd(
    JSContext *js_ctx, uint32_t op, const uint8_t *data, size_t data_len
) {
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (!qctx || op < 1u || op > 9u) return 0u;
    return cmd_queue_push(
        qctx, &qctx->cache_q, JAM_QJS_MAX_CACHE_CMDS, JAM_QJS_MAX_CACHE_PAYLOAD,
        1, (uint16_t)JAM_SCHED_EV_CACHE_REQ, 0u, op, data, data_len
    );
}

void jam_qjs_set_default_stream_id(JamQjsContext *ctx, uint32_t stream_id) {
    if (ctx) ctx->default_stream_id = stream_id;
}

int32_t jam_qjs_has_pending_fetch_cmds(const JamQjsContext *ctx) {
    return (ctx && ctx->fetch_q.head < ctx->fetch_q.len) ? 1 : 0;
}

uint64_t jam_qjs_drain_fetch_cmds(JamQjsContext *ctx, uint8_t *out_buf, size_t out_cap) {
    return ctx ? cmd_queue_drain(&ctx->fetch_q, out_buf, out_cap) : 0u;
}

int32_t jam_qjs_has_pending_ws_cmds(const JamQjsContext *ctx) {
    return (ctx && ctx->ws_q.head < ctx->ws_q.len) ? 1 : 0;
}

uint64_t jam_qjs_drain_ws_cmds(JamQjsContext *ctx, uint8_t *out_buf, size_t out_cap) {
    return ctx ? cmd_queue_drain(&ctx->ws_q, out_buf, out_cap) : 0u;
}

int32_t jam_qjs_has_pending_cache_cmds(const JamQjsContext *ctx) {
    return (ctx && ctx->cache_q.head < ctx->cache_q.len) ? 1 : 0;
}

uint64_t jam_qjs_drain_cache_cmds(JamQjsContext *ctx, uint8_t *out_buf, size_t out_cap) {
    return ctx ? cmd_queue_drain(&ctx->cache_q, out_buf, out_cap) : 0u;
}

int32_t jam_qjs_set_fetch_deliver(JSContext *js_ctx, JSValueConst fn) {
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (!qctx || !JS_IsUndefined(qctx->fetch_deliver_fn) || !JS_IsFunction(js_ctx, fn)) return -1;
    qctx->fetch_deliver_fn = JS_DupValue(js_ctx, fn);
    return 0;
}

int32_t jam_qjs_set_ws_deliver(JSContext *js_ctx, JSValueConst fn) {
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (!qctx || !JS_IsUndefined(qctx->ws_deliver_fn) || !JS_IsFunction(js_ctx, fn)) return -1;
    qctx->ws_deliver_fn = JS_DupValue(js_ctx, fn);
    return 0;
}

int32_t jam_qjs_set_cache_deliver(JSContext *js_ctx, JSValueConst fn) {
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (!qctx || !JS_IsUndefined(qctx->cache_deliver_fn) || !JS_IsFunction(js_ctx, fn)) return -1;
    qctx->cache_deliver_fn = JS_DupValue(js_ctx, fn);
    return 0;
}

int32_t jam_qjs_set_promise_rejection_hook(JSContext *js_ctx, JSValueConst fn) {
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (!qctx || !JS_IsUndefined(qctx->promise_rejection_hook) || !JS_IsFunction(js_ctx, fn)) return -1;
    qctx->promise_rejection_hook = JS_DupValue(js_ctx, fn);
    return 0;
}

int32_t jam_qjs_set_microtask_checkpoint_hook(JSContext *js_ctx, JSValueConst fn) {
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (!qctx || !JS_IsUndefined(qctx->microtask_checkpoint_hook) || !JS_IsFunction(js_ctx, fn)) return -1;
    qctx->microtask_checkpoint_hook = JS_DupValue(js_ctx, fn);
    return 0;
}

int32_t jam_qjs_set_error_report_hook(JSContext *js_ctx, JSValueConst fn) {
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (!qctx || !JS_IsUndefined(qctx->error_report_hook) || !JS_IsFunction(js_ctx, fn)) return -1;
    qctx->error_report_hook = JS_DupValue(js_ctx, fn);
    return 0;
}

static void qjs_promise_rejection_tracker(
    JSContext *ctx, JSValueConst promise, JSValueConst reason, bool is_handled, void *opaque
) {
    JamQjsContext *qctx = ctx ? (JamQjsContext *)JS_GetContextOpaque(ctx) : (JamQjsContext *)opaque;
    if (!qctx || qctx->ctx != ctx) return;
    if (!JS_IsFunction(ctx, qctx->promise_rejection_hook)) return;
    if (qctx->rej_len == qctx->rej_cap && qctx->rej_head > 0u) {
        size_t live = qctx->rej_len - qctx->rej_head;
        if (live > 0u) {
            memmove(qctx->rej_events, qctx->rej_events + qctx->rej_head, live * sizeof(JamQjsRejectionEvent));
        }
        qctx->rej_head = 0u;
        qctx->rej_len = live;
    }
    if (qctx->rej_len - qctx->rej_head >= JAM_QJS_MAX_REJECTION_EVENTS) {
        qctx->checkpoint_dirty = 1u;
        return;
    }
    if (qctx->rej_len == qctx->rej_cap) {
        size_t ncap = qctx->rej_cap == 0u ? 16u : qctx->rej_cap * 2u;
        if (ncap > JAM_QJS_MAX_REJECTION_EVENTS) ncap = JAM_QJS_MAX_REJECTION_EVENTS;
        JamQjsRejectionEvent *grown = (JamQjsRejectionEvent *)realloc(
            qctx->rej_events, ncap * sizeof(JamQjsRejectionEvent));
        if (!grown) {
            qctx->checkpoint_dirty = 1u;
            return;
        }
        qctx->rej_events = grown;
        qctx->rej_cap = ncap;
    }
    qctx->rej_events[qctx->rej_len++] = (JamQjsRejectionEvent){
        .promise = JS_DupValue(ctx, promise),
        .reason = JS_DupValue(ctx, reason),
        .is_handled = is_handled ? 1u : 0u,
        .stream_id = qctx->active_req ? qctx->active_req->stream_id : 0u,
    };
    qctx->checkpoint_dirty = 1u;
}

int32_t jam_qjs_push_wait_until(JSContext *js_ctx, int is_reg, uint32_t token) {
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (!qctx || !qctx->outbox) return -1;
    uint32_t stream_id = qctx->active_req ? qctx->active_req->stream_id : 0u;
    if (stream_id == 0u) return -1;
    if (is_reg) {
        if (qctx->wait_until_pending == UINT32_MAX) return -1;
        if (qctx->wait_until_stream_id != 0u && qctx->wait_until_stream_id != stream_id) return -1;
    } else {
        if (qctx->wait_until_pending == 0u || qctx->wait_until_stream_id != stream_id) return -1;
    }
    JamSchedEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = is_reg ? JAM_SCHED_EV_WAIT_UNTIL_REG : JAM_SCHED_EV_WAIT_UNTIL_SETTLE;
    ev.stream_id = stream_id;
    ev.op_id = token;
    if (is_reg) {
        uint64_t now_ns = jam_sched_outbox_next_timer_clock_ns(qctx->outbox);
        const uint64_t default_ttl_ns = 30000000000ull;
        ev.wake_at_ns = (default_ttl_ns > UINT64_MAX - 1ull - now_ns) ? (UINT64_MAX - 1ull) : (now_ns + default_ttl_ns);
    }
    if (jam_sched_outbox_push(qctx->outbox, &ev) != 0) return -1;
    if (is_reg) {
        qctx->wait_until_stream_id = stream_id;
        qctx->wait_until_pending++;
    } else {
        qctx->wait_until_pending--;
        if (qctx->wait_until_pending == 0u) qctx->wait_until_stream_id = 0u;
    }
    return 0;
}

int32_t jam_qjs_has_wait_until(const JamQjsContext *ctx, uint32_t stream_id) {
    return (ctx && stream_id != 0u && ctx->wait_until_stream_id == stream_id && ctx->wait_until_pending > 0u) ? 1 : 0;
}

static JSValue qjs_fetch_settle_cb(
    JSContext *js_ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *func_data
) {
    (void)this_val;
    JamQjsContext *qctx = (JamQjsContext *)JS_GetContextOpaque(js_ctx);
    uint32_t cb_gen = 0;
    if (!qctx || (magic != 0 && magic != 1) || !func_data || JS_ToUint32(js_ctx, &cb_gen, func_data[0]) != 0) {
        return JS_UNDEFINED;
    }
    JamPendingFetch *pf = &qctx->pending_fetch;
    if (pf->in_use && !pf->settled && pf->generation == cb_gen) {
        pf->result = (argc > 0) ? JS_DupValue(js_ctx, argv[0]) : JS_UNDEFINED;
        pf->rejected = (uint8_t)magic;
        pf->settled = 1u;
        if (pf->registered) { qctx->settled_fetch_ready = 1u; qctx->settled_fetch_gen = cb_gen; }
    }
    return JS_UNDEFINED;
}

static int freeze_builtin_target(JSContext *ctx, JSValueConst freeze_fn, JSValueConst obj_ctor, JSValueConst target) {
    if (!JS_IsObject(target)) return 0;
    JSValueConst args[1] = { target };
    JSValue r = JS_Call(ctx, freeze_fn, obj_ctor, 1, args);
    if (JS_IsException(r)) { clear_exc(ctx); return -1; }
    JS_FreeValue(ctx, r);
    JS_MarkFrozenBuiltin(target);
    return 0;
}

static int freeze_ctor_proto(JSContext *ctx, JSValueConst global, JSValueConst freeze_fn, JSValueConst obj_ctor, const char *name) {
    JSValue ctor = JS_GetPropertyStr(ctx, global, name);
    if (JS_IsException(ctor)) { clear_exc(ctx); return 0; }
    if (!JS_IsObject(ctor)) { JS_FreeValue(ctx, ctor); return 0; }
    JSValue proto = JS_GetPropertyStr(ctx, ctor, "prototype");
    JS_FreeValue(ctx, ctor);
    if (JS_IsException(proto)) { clear_exc(ctx); return 0; }
    int rc = freeze_builtin_target(ctx, freeze_fn, obj_ctor, proto);
    JS_FreeValue(ctx, proto);
    return rc;
}

static JSValue jam_disabled_codegen(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    (void)argc;
    (void)argv;
    static const char kMsg[] = "Code generation from strings disallowed in Jam workers";
    JamQjsContext *qctx = (JamQjsContext *)JS_GetContextOpaque(ctx);
    JSValueConst ee_ctor = (qctx && JS_IsConstructor(ctx, qctx->eval_error_ctor))
        ? (JSValueConst)qctx->eval_error_ctor
        : JS_UNDEFINED;
    if (JS_IsConstructor(ctx, ee_ctor)) {
        JSValue msg = JS_NewStringLen(ctx, kMsg, sizeof(kMsg) - 1u);
        JSValue err = JS_CallConstructor(ctx, ee_ctor, 1, &msg);
        JS_FreeValue(ctx, msg);
        if (!JS_IsException(err)) return JS_Throw(ctx, err);
        clear_exc(ctx);
    }
    return JS_ThrowTypeError(ctx, "%s", kMsg);
}

static int disable_fn_ctor_on_proto(JSContext *ctx, JSValueConst proto, const char *name) {
    if (!JS_IsObject(proto)) return 0;
    JSValue blocked = JS_NewCFunction2(ctx, jam_disabled_codegen, name, 1, JS_CFUNC_constructor_or_func, 0);
    if (JS_IsException(blocked)) { clear_exc(ctx); return -1; }
    if (JS_DefinePropertyValueStr(ctx, blocked, "prototype", JS_DupValue(ctx, proto), 0) < 0) {
        clear_exc(ctx); JS_FreeValue(ctx, blocked); return -1;
    }
    if (JS_DefinePropertyValueStr(ctx, proto, "constructor", blocked, 0) < 0) {
        clear_exc(ctx); return -1;
    }
    return 0;
}

static int jam_qjs_disable_dynamic_codegen(JSContext *ctx, JSValueConst global) {
    int rc = 0;
    /* Capture intrinsic EvalError constructor before user code runs so tampering cannot hijack throws. */
    JamQjsContext *qctx = (JamQjsContext *)JS_GetContextOpaque(ctx);
    if (qctx) {
        JSValue ee = JS_GetPropertyStr(ctx, global, "EvalError");
        if (JS_IsConstructor(ctx, ee)) {
            JS_FreeValue(ctx, qctx->eval_error_ctor);
            qctx->eval_error_ctor = ee;
        } else {
            JS_FreeValue(ctx, ee);
            clear_exc(ctx);
            rc = -1;
        }
    }
    /* Replace globalThis.eval with a throwing function (keeps `eval` identifier readable). */
    JSValue blocked_eval = JS_NewCFunction2(ctx, jam_disabled_codegen, "eval", 1, JS_CFUNC_generic, 0);
    if (!JS_IsException(blocked_eval)) {
        if (JS_DefinePropertyValueStr(ctx, global, "eval", blocked_eval, 0) < 0) { clear_exc(ctx); rc = -1; }
    } else {
        clear_exc(ctx); rc = -1;
    }
    /* Capture AsyncFunction/GeneratorFunction/AsyncGeneratorFunction prototypes before replacing Function. */
    static const char kGetProtos[] =
        "(function(){ return ["
        "Object.getPrototypeOf(async function(){}),"
        "Object.getPrototypeOf(function*(){}),"
        "Object.getPrototypeOf(async function*(){})"
        "]; })()";
    JSValue extra_protos = JS_Eval(ctx, kGetProtos, sizeof(kGetProtos) - 1u, "<jam:freeze>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(extra_protos)) {
        clear_exc(ctx);
        extra_protos = JS_UNDEFINED;
        rc = -1;
    }
    /* Replace globalThis.Function & Function.prototype.constructor while preserving Function.prototype
     * so `fn instanceof Function` and `Function.prototype.call/apply/bind` keep working. */
    JSValue orig_fn_ctor = JS_GetPropertyStr(ctx, global, "Function");
    if (JS_IsObject(orig_fn_ctor)) {
        JSValue fn_proto = JS_GetPropertyStr(ctx, orig_fn_ctor, "prototype");
        if (JS_IsObject(fn_proto)) {
            JSValue blocked_fn = JS_NewCFunction2(ctx, jam_disabled_codegen, "Function", 1, JS_CFUNC_constructor_or_func, 0);
            if (!JS_IsException(blocked_fn)) {
                if (JS_DefinePropertyValueStr(ctx, blocked_fn, "prototype", JS_DupValue(ctx, fn_proto), 0) < 0) { clear_exc(ctx); rc = -1; }
                if (JS_DefinePropertyValueStr(ctx, fn_proto, "constructor", JS_DupValue(ctx, blocked_fn), 0) < 0) { clear_exc(ctx); rc = -1; }
                if (JS_DefinePropertyValueStr(ctx, global, "Function", blocked_fn, 0) < 0) { clear_exc(ctx); rc = -1; }
            } else {
                clear_exc(ctx); rc = -1;
            }
        } else {
            rc = -1;
        }
        JS_FreeValue(ctx, fn_proto);
    } else {
        rc = -1;
    }
    JS_FreeValue(ctx, orig_fn_ctor);
    clear_exc(ctx);

    if (JS_IsObject(extra_protos)) {
        static const char *const kExtraNames[3] = {
            "AsyncFunction", "GeneratorFunction", "AsyncGeneratorFunction"
        };
        JSValue obj_ctor = JS_GetPropertyStr(ctx, global, "Object");
        JSValue freeze_fn = JS_IsObject(obj_ctor) ? JS_GetPropertyStr(ctx, obj_ctor, "freeze") : JS_UNDEFINED;
        if (!JS_IsFunction(ctx, freeze_fn)) rc = -1;
        for (uint32_t i = 0u; i < 3u; i++) {
            JSValue ep = JS_GetPropertyUint32(ctx, extra_protos, i);
            if (JS_IsObject(ep)) {
                if (disable_fn_ctor_on_proto(ctx, ep, kExtraNames[i]) != 0) rc = -1;
                if (JS_IsFunction(ctx, freeze_fn) && freeze_builtin_target(ctx, freeze_fn, obj_ctor, ep) != 0) rc = -1;
            } else {
                rc = -1;
            }
            JS_FreeValue(ctx, ep);
        }
        JS_FreeValue(ctx, freeze_fn);
        JS_FreeValue(ctx, obj_ctor);
    }
    JS_FreeValue(ctx, extra_protos);
    clear_exc(ctx);
    return rc;
}

/* Freeze standard built-in prototypes and intrinsic namespaces after web_builtins_gen
 * bootstrap completes and before user code or jam_module_init runs. */
static int jam_qjs_freeze_builtins(JSContext *ctx) {
    if (!ctx) return -1;
    JSValue global = JS_GetGlobalObject(ctx);
    int rc = jam_qjs_disable_dynamic_codegen(ctx, global);
    JSValue obj_ctor = JS_GetPropertyStr(ctx, global, "Object");
    if (!JS_IsObject(obj_ctor)) {
        clear_exc(ctx);
        JS_FreeValue(ctx, obj_ctor);
        JS_FreeValue(ctx, global);
        return -1;
    }
    JSValue freeze_fn = JS_GetPropertyStr(ctx, obj_ctor, "freeze");
    if (!JS_IsFunction(ctx, freeze_fn)) {
        clear_exc(ctx);
        JS_FreeValue(ctx, freeze_fn);
        JS_FreeValue(ctx, obj_ctor);
        JS_FreeValue(ctx, global);
        return -1;
    }
    /* Freeze TypedArray.prototype (Object.getPrototypeOf(Uint8Array.prototype)) */
    JSValue u8_ctor = JS_GetPropertyStr(ctx, global, "Uint8Array");
    if (JS_IsObject(u8_ctor)) {
        JSValue u8_proto = JS_GetPropertyStr(ctx, u8_ctor, "prototype");
        if (JS_IsObject(u8_proto)) {
            JSValue ta_proto = JS_GetPrototype(ctx, u8_proto);
            if (JS_IsObject(ta_proto)) {
                if (freeze_builtin_target(ctx, freeze_fn, obj_ctor, ta_proto) != 0) rc = -1;
            }
            JS_FreeValue(ctx, ta_proto);
        }
        JS_FreeValue(ctx, u8_proto);
    }
    JS_FreeValue(ctx, u8_ctor);
    clear_exc(ctx);

    static const char *const kCtors[] = {
        "Array", "String", "Number", "Boolean", "Function",
        "Uint8Array", "Uint8ClampedArray", "Int8Array", "Int16Array", "Uint16Array",
        "Int32Array", "Uint32Array", "Float32Array", "Float64Array",
        "BigInt64Array", "BigUint64Array",
        "DataView", "Map", "Set", "Promise", "RegExp", "Error",
    };
    for (size_t i = 0; i < sizeof(kCtors) / sizeof(kCtors[0]); i++) {
        if (freeze_ctor_proto(ctx, global, freeze_fn, obj_ctor, kCtors[i]) != 0) rc = -1;
    }
    static const char *const kNamespaces[] = { "Math", "JSON" };
    for (size_t i = 0; i < sizeof(kNamespaces) / sizeof(kNamespaces[0]); i++) {
        JSValue ns = JS_GetPropertyStr(ctx, global, kNamespaces[i]);
        if (JS_IsObject(ns)) {
            if (freeze_builtin_target(ctx, freeze_fn, obj_ctor, ns) != 0) rc = -1;
        }
        JS_FreeValue(ctx, ns);
        clear_exc(ctx);
    }
    /* Freeze Object.prototype last. */
    if (freeze_ctor_proto(ctx, global, freeze_fn, obj_ctor, "Object") != 0) rc = -1;

    JS_FreeValue(ctx, freeze_fn);
    JS_FreeValue(ctx, obj_ctor);
    JS_FreeValue(ctx, global);
    return rc;
}

static JamQjsContext *qjs_context_new_impl(JamQjsRuntime *rt, int install_web_globals, int freeze_builtins) {
    if (!rt || !rt->rt) return NULL;
    JS_UpdateStackTop(rt->rt);
    JSContext *ctx = JS_NewContext(rt->rt);
    if (!ctx) return NULL;
    JamQjsContext *wrap = (JamQjsContext *)calloc(1, sizeof(JamQjsContext));
    if (!wrap) { JS_FreeContext(ctx); return NULL; }
    wrap->owned_outbox = jam_sched_outbox_new();
    if (!wrap->owned_outbox) { free(wrap); JS_FreeContext(ctx); return NULL; }
    wrap->outbox = wrap->owned_outbox;
    wrap->rt_wrap = rt;
    wrap->rt = rt->rt;
    wrap->ctx = ctx;
    wrap->add_fn = wrap->entry_obj = wrap->dispatch_fn = wrap->extract_fn = wrap->pending_aot_exc = wrap->empty_str = wrap->get_str = wrap->post_str = wrap->inbound_req_proto = wrap->inbound_ctx_proto = wrap->fast_res_arr = wrap->active_inbound_ctx = wrap->eval_error_ctor = wrap->json_obj = JS_UNDEFINED;
    wrap->fetch_deliver_fn = JS_UNDEFINED;
    wrap->ws_deliver_fn = JS_UNDEFINED;
    wrap->cache_deliver_fn = JS_UNDEFINED;
    wrap->promise_rejection_hook = JS_UNDEFINED;
    wrap->microtask_checkpoint_hook = JS_UNDEFINED;
    wrap->error_report_hook = JS_UNDEFINED;
    wrap->res_stream.pull_fn = JS_UNDEFINED;
    wrap->res_stream.body_obj = JS_UNDEFINED;
    wrap->res_stream.enqueue_fn = JS_UNDEFINED;
    wrap->res_stream.close_fn = JS_UNDEFINED;
    wrap->res_stream.error_fn = JS_UNDEFINED;
    JS_SetContextOpaque(ctx, wrap);
    JS_SetInterruptHandler(rt->rt, qjs_interrupt_handler, wrap);
    JS_SetHostPromiseRejectionTracker(rt->rt, qjs_promise_rejection_tracker, wrap);
    if (install_web_globals && jam_qjs_install_web_globals(ctx) != 0) {
        jam_qjs_context_free(wrap);
        return NULL;
    }
    if (install_web_globals && freeze_builtins && jam_qjs_freeze_builtins(ctx) != 0) {
        jam_qjs_context_free(wrap);
        return NULL;
    }
    if (install_web_globals && freeze_builtins) {
        JSValue g = JS_GetGlobalObject(ctx);
        wrap->json_obj = JS_GetPropertyStr(ctx, g, "JSON");
        JS_FreeValue(ctx, g);
        if (JS_IsException(wrap->json_obj)) { clear_exc(ctx); wrap->json_obj = JS_UNDEFINED; }
    }
    JS_AotProtoEpochSeal(ctx);
    const char *pgo_out = getenv("JAM_PGO_OUT");
    if (pgo_out && pgo_out[0] != '\0') (void)jam_qjs_init_pgo_sites(wrap, JAM_QJS_PGO_DEFAULT_SITES);
    return wrap;
}

JamQjsContext *jam_qjs_context_new(JamQjsRuntime *rt) { return qjs_context_new_impl(rt, 1, 1); }
JamQjsContext *jam_qjs_context_new_bare(JamQjsRuntime *rt) { return qjs_context_new_impl(rt, 0, 0); }
JamQjsContext *jam_qjs_context_new_unfrozen_for_wpt(JamQjsRuntime *rt) { return qjs_context_new_impl(rt, 1, 0); }
void jam_qjs_immortalize_prefork(JamQjsRuntime *rt) { if (rt && rt->rt) JS_ImmortalizePrefork(rt->rt); }

static void res_stream_reset(JamQjsContext *qctx);

void jam_qjs_context_free(JamQjsContext *ctx) {
    if (!ctx) return;
    if (ctx->ctx) {
        JS_FreeValue(ctx->ctx, ctx->add_fn);
        JS_FreeValue(ctx->ctx, ctx->entry_obj);
        JS_FreeValue(ctx->ctx, ctx->dispatch_fn);
        JS_FreeValue(ctx->ctx, ctx->extract_fn);
        JS_FreeValue(ctx->ctx, ctx->fetch_deliver_fn);
        JS_FreeValue(ctx->ctx, ctx->ws_deliver_fn);
        JS_FreeValue(ctx->ctx, ctx->cache_deliver_fn);
        JS_FreeValue(ctx->ctx, ctx->promise_rejection_hook);
        JS_FreeValue(ctx->ctx, ctx->microtask_checkpoint_hook);
        JS_FreeValue(ctx->ctx, ctx->error_report_hook);
        for (uint32_t i = 0; i < ctx->mod_cell_len; i++) JS_FreeValue(ctx->ctx, ctx->mod_cell_vals[i]);
        for (uint32_t i = 0; i < ctx->mod_cell_snap_len; i++) JS_FreeValue(ctx->ctx, ctx->mod_cell_snap[i]);
        for (size_t i = 0; i < ctx->init_cell_len; i++) {
            JS_FreeValue(ctx->ctx, ctx->init_cells[i].cell);
            JS_FreeValue(ctx->ctx, ctx->init_cells[i].snap_val);
        }
        for (size_t i = 0; i < ctx->init_regexp_len; i++) JS_FreeValue(ctx->ctx, ctx->init_regexps[i]);
        ctx->post_init_snapped = 0u;
        JS_FreeValue(ctx->ctx, ctx->pending_aot_exc); JS_FreeValue(ctx->ctx, ctx->empty_str); JS_FreeValue(ctx->ctx, ctx->get_str); JS_FreeValue(ctx->ctx, ctx->post_str);
        JS_FreeValue(ctx->ctx, ctx->inbound_req_proto); JS_FreeValue(ctx->ctx, ctx->inbound_ctx_proto); JS_FreeValue(ctx->ctx, ctx->fast_res_arr); JS_FreeValue(ctx->ctx, ctx->active_inbound_ctx); JS_FreeValue(ctx->ctx, ctx->eval_error_ctor); JS_FreeValue(ctx->ctx, ctx->json_obj);
        for (int i = 0; i < 12; i++) if (ctx->inbound_atoms[i] != JS_ATOM_NULL) { JS_FreeAtom(ctx->ctx, ctx->inbound_atoms[i]); ctx->inbound_atoms[i] = JS_ATOM_NULL; }
        ctx->add_fn = ctx->entry_obj = ctx->dispatch_fn = ctx->extract_fn = ctx->fetch_deliver_fn = ctx->ws_deliver_fn = ctx->cache_deliver_fn = ctx->promise_rejection_hook = ctx->microtask_checkpoint_hook = ctx->error_report_hook = ctx->pending_aot_exc = ctx->empty_str = ctx->get_str = ctx->post_str = ctx->inbound_req_proto = ctx->inbound_ctx_proto = ctx->fast_res_arr = ctx->active_inbound_ctx = ctx->eval_error_ctor = ctx->json_obj = JS_UNDEFINED;
        for (size_t i = 0; i < ctx->timer_payload_len; i++) free_timer_slot(ctx, &ctx->timer_payloads[i]);
        for (size_t i = ctx->rej_head; i < ctx->rej_len; i++) {
            JS_FreeValue(ctx->ctx, ctx->rej_events[i].promise);
            JS_FreeValue(ctx->ctx, ctx->rej_events[i].reason);
        }
        if (ctx->pending_fetch.in_use) {
            if (ctx->pending_fetch.settled) JS_FreeValue(ctx->ctx, ctx->pending_fetch.result);
            memset(&ctx->pending_fetch, 0, sizeof(ctx->pending_fetch));
        }
    }
    res_stream_reset(ctx);
    free(ctx->timer_payloads);
    ctx->timer_payloads = NULL;
    ctx->timer_payload_len = ctx->timer_payload_cap = ctx->timer_payload_active = 0;
    free(ctx->rej_events);
    ctx->rej_events = NULL;
    ctx->rej_head = ctx->rej_len = ctx->rej_cap = 0u;
    ctx->checkpoint_dirty = ctx->in_checkpoint = ctx->in_error_report = 0u;
    for (size_t i = ctx->log_head; i < ctx->log_len; i++) free(ctx->log_entries[i].msg);
    free(ctx->log_entries);
    ctx->log_entries = NULL;
    ctx->log_head = ctx->log_len = ctx->log_cap = 0;
    ctx->log_dropped = 0;
    cmd_queue_free(&ctx->fetch_q);
    cmd_queue_free(&ctx->ws_q);
    cmd_queue_free(&ctx->cache_q);
    ctx->wait_until_stream_id = ctx->wait_until_pending = 0u;
    jam_sched_outbox_free(ctx->owned_outbox);
    ctx->owned_outbox = ctx->outbox = NULL;
    jam_qjs_release_request_handles(ctx);
    free_req_handles(ctx);
    free_mod_old_handles(ctx);
    free_mat_handles(ctx);
    free_pin_handles(ctx);
    size_t mc_bytes = (size_t)ctx->mod_cell_cap * sizeof(JSValue);
    if (ctx->rt_wrap) ctx->rt_wrap->mem_used_bytes = ctx->rt_wrap->mem_used_bytes >= mc_bytes ? (ctx->rt_wrap->mem_used_bytes - mc_bytes) : 0u;
    free(ctx->mod_cell_vals); ctx->mod_cell_vals = NULL; ctx->mod_cell_len = ctx->mod_cell_cap = 0u;
    free(ctx->mod_cell_snap); ctx->mod_cell_snap = NULL; ctx->mod_cell_snap_len = 0u; ctx->post_init_snapped = 0u;
    free(ctx->init_cells); ctx->init_cells = NULL; ctx->init_cell_len = ctx->init_cell_cap = 0u;
    free(ctx->init_regexps); ctx->init_regexps = NULL; ctx->init_regexp_len = ctx->init_regexp_cap = 0u;
    if (ctx->active_req) { ctx->active_req->mod_cell_vals = NULL; ctx->active_req->mod_cell_len = 0u; }
    free(ctx->pgo_sites); ctx->pgo_sites = NULL; ctx->pgo_site_count = 0u;
    if (ctx->rt) {
        JS_SetInterruptHandler(ctx->rt, NULL, NULL);
        JS_SetHostPromiseRejectionTracker(ctx->rt, NULL, NULL);
    }
    if (ctx->ctx) {
        JS_SetContextOpaque(ctx->ctx, NULL);
        JS_FreeContext(ctx->ctx);
        ctx->ctx = NULL;
    }
    free(ctx);
}

static void log_qjs_exc(JSContext *js_ctx, const char *prefix) {
    JSValue exc = JS_GetException(js_ctx);
    const char *msg = JS_ToCString(js_ctx, exc);
    if (msg) {
        fprintf(stderr, "%s: %s\n", prefix, msg);
        JS_FreeCString(js_ctx, msg);
    } else {
        clear_exc(js_ctx);
    }
    JS_FreeValue(js_ctx, exc);
}

static int32_t compile_bc_impl(
    JamQjsContext *qctx, const char *fname, const uint8_t *code, size_t code_len,
    int eval_type, int write_flags, int raw_ctx, size_t max_stack, const char *label,
    uint8_t *out_buf, size_t out_cap, size_t *out_len
) {
    if ((!code && code_len > 0u) || !out_len || code_len > JAM_QJS_MAX_CODE_LEN) return -1;
    JSRuntime *tmp_rt = NULL;
    JSContext *ctx = qctx ? qctx->ctx : NULL;
    if (!qctx) {
        if (!code) return -1;
        tmp_rt = JS_NewRuntime();
        if (!tmp_rt) return -2;
        JS_SetMaxStackSize(tmp_rt, max_stack);
        if (raw_ctx) {
            ctx = JS_NewContextRaw(tmp_rt);
            if (!ctx || JS_AddIntrinsicBaseObjects(ctx) < 0 || JS_AddIntrinsicEval(ctx) < 0 || JS_AddIntrinsicBigInt(ctx) < 0) {
                if (ctx) JS_FreeContext(ctx);
                JS_FreeRuntime(tmp_rt);
                return -3;
            }
            JS_AddIntrinsicRegExpCompiler(ctx);
        } else {
            ctx = JS_NewContext(tmp_rt);
            if (!ctx) { JS_FreeRuntime(tmp_rt); return -3; }
        }
    } else {
        if (!ctx) return -1;
        JS_UpdateStackTop(qctx->rt);
    }
    char *src = dup_cstr_buf(code, code_len);
    if (!src) {
        if (tmp_rt) { JS_FreeContext(ctx); JS_FreeRuntime(tmp_rt); }
        return qctx ? -2 : -4;
    }
    JSValue obj = JS_Eval(ctx, src, code_len, fname, eval_type | JS_EVAL_FLAG_COMPILE_ONLY);
    free(src);
    if (JS_IsException(obj)) {
        log_qjs_exc(ctx, label);
        if (tmp_rt) { JS_FreeContext(ctx); JS_FreeRuntime(tmp_rt); }
        return qctx ? -3 : -5;
    }
    size_t bc_len = 0;
    uint8_t *bc = JS_WriteObject(ctx, &bc_len, obj, write_flags);
    JS_FreeValue(ctx, obj);
    if (!bc) {
        if (qctx) clear_exc(ctx);
        if (tmp_rt) { JS_FreeContext(ctx); JS_FreeRuntime(tmp_rt); }
        return qctx ? -4 : -6;
    }
    *out_len = bc_len;
    int32_t rc = (out_buf && bc_len <= out_cap) ? (memcpy(out_buf, bc, bc_len), 0) : -7;
    js_free(ctx, bc);
    if (tmp_rt) { JS_FreeContext(ctx); JS_FreeRuntime(tmp_rt); }
    return rc;
}

static int32_t compile_named_bc(
    JamQjsContext *qctx, const uint8_t *filename, size_t filename_len,
    const uint8_t *code, size_t code_len, int eval_type, const char *label,
    uint8_t *out_buf, size_t out_cap, size_t *out_len
) {
    if (!qctx || !filename || filename_len == 0u || filename_len >= 256u) return -1;
    char fname[256];
    memcpy(fname, filename, filename_len);
    fname[filename_len] = '\0';
    return compile_bc_impl(
        qctx, fname, code, code_len, eval_type,
        JS_WRITE_OBJ_BYTECODE | JS_WRITE_OBJ_STRIP_SOURCE | JS_WRITE_OBJ_STRIP_DEBUG,
        0, 0, label, out_buf, out_cap, out_len
    );
}

int32_t jam_qjs_compile_bytecode(const uint8_t *code, size_t code_len, uint8_t *out_buf, size_t out_cap, size_t *out_len) {
    return compile_bc_impl(NULL, "<jam:bundle>", code, code_len, JS_EVAL_TYPE_GLOBAL,
        JS_WRITE_OBJ_BYTECODE | JS_WRITE_OBJ_STRIP_SOURCE, 1, 1024u * 1024u,
        "jam_qjs_compile_bytecode error", out_buf, out_cap, out_len);
}

int32_t jam_qjs_compile_module_bytecode(const uint8_t *code, size_t code_len, uint8_t *out_buf, size_t out_cap, size_t *out_len) {
    return compile_bc_impl(NULL, "<jam:bundle>", code, code_len, JS_EVAL_TYPE_MODULE,
        JS_WRITE_OBJ_BYTECODE | JS_WRITE_OBJ_STRIP_SOURCE, 0, 2u * 1024u * 1024u,
        "jam_qjs_compile_module_bytecode error", out_buf, out_cap, out_len);
}

int32_t jam_qjs_compile_named_module_bytecode(
    JamQjsContext *qctx, const uint8_t *filename, size_t filename_len,
    const uint8_t *code, size_t code_len, uint8_t *out_buf, size_t out_cap, size_t *out_len
) {
    return compile_named_bc(qctx, filename, filename_len, code, code_len,
        JS_EVAL_TYPE_MODULE, "jam_qjs_compile_named_module_bytecode error", out_buf, out_cap, out_len);
}

int32_t jam_qjs_compile_script_bytecode(
    JamQjsContext *qctx, const uint8_t *filename, size_t filename_len,
    const uint8_t *code, size_t code_len, uint8_t *out_buf, size_t out_cap, size_t *out_len
) {
    return compile_named_bc(qctx, filename, filename_len, code, code_len,
        JS_EVAL_TYPE_GLOBAL, "jam_qjs_compile_script_bytecode error", out_buf, out_cap, out_len);
}

int32_t jam_qjs_load_script(JamQjsContext *ctx, const char *code, size_t code_len, const char *filename) {
    if (!ctx || !ctx->ctx || !code || code_len > JAM_QJS_MAX_CODE_LEN) return -1;
    JS_UpdateStackTop(ctx->rt);
    char *buf = dup_cstr_buf((const uint8_t *)code, code_len);
    if (!buf) return -2;
    JSValue val = JS_Eval(ctx->ctx, buf, code_len, filename ? filename : "<bundle>", JS_EVAL_TYPE_GLOBAL);
    free(buf);
    ctx->checkpoint_dirty = 1u;
    if (JS_IsException(val)) { log_qjs_exc(ctx->ctx, "jam_qjs_load_script error"); return -3; }
    JS_FreeValue(ctx->ctx, val);
    return 0;
}

int32_t jam_qjs_load_bytecode(JamQjsContext *ctx, const uint8_t *bc, size_t bc_len) {
    if (!ctx || !ctx->ctx || !bc || bc_len == 0) return -1;
    JS_UpdateStackTop(ctx->rt);
    JSValue obj = JS_ReadObject(ctx->ctx, bc, bc_len, JS_READ_OBJ_BYTECODE);
    if (JS_IsException(obj)) { log_qjs_exc(ctx->ctx, "jam_qjs_load_bytecode read error"); return -2; }
    JSValue val = JS_EvalFunction(ctx->ctx, obj);
    ctx->checkpoint_dirty = 1u;
    if (JS_IsException(val)) { log_qjs_exc(ctx->ctx, "jam_qjs_load_bytecode eval error"); return -3; }
    JS_FreeValue(ctx->ctx, val);
    return 0;
}

static int32_t eval_and_bind_module(JamQjsContext *ctx, JSValue mod_obj, const char *label) {
    if (JS_VALUE_GET_TAG(mod_obj) != JS_TAG_MODULE) { JS_FreeValue(ctx->ctx, mod_obj); return -2; }
    JSModuleDef *mod = (JSModuleDef *)JS_VALUE_GET_PTR(mod_obj);
    if (JS_ResolveModule(ctx->ctx, mod_obj) < 0) {
        log_qjs_exc(ctx->ctx, label);
        JS_FreeValue(ctx->ctx, mod_obj);
        return -3;
    }
    JSValue eval_res = JS_EvalFunction(ctx->ctx, mod_obj);
    ctx->checkpoint_dirty = 1u;
    if (JS_IsException(eval_res)) { log_qjs_exc(ctx->ctx, label); return -4; }
    if (JS_PromiseState(ctx->ctx, eval_res) == JS_PROMISE_PENDING) {
        for (int jobs = 0; JS_IsJobPending(ctx->rt) && jobs < 100000; jobs++) {
            JSContext *jctx = NULL;
            int jrc = JS_ExecutePendingJob(ctx->rt, &jctx);
            if (jrc < 0) { if (jctx) log_qjs_exc(jctx, label); JS_FreeValue(ctx->ctx, eval_res); return -5; }
            if (jrc == 0) break;
        }
    }
    JSPromiseStateEnum pst = JS_PromiseState(ctx->ctx, eval_res);
    if (pst == JS_PROMISE_REJECTED) {
        JSValue reason = JS_PromiseResult(ctx->ctx, eval_res);
        const char *msg = JS_ToCString(ctx->ctx, reason);
        if (msg) { fprintf(stderr, "%s (rejected): %s\n", label, msg); JS_FreeCString(ctx->ctx, msg); }
        else clear_exc(ctx->ctx);
        JS_FreeValue(ctx->ctx, reason);
        JS_FreeValue(ctx->ctx, eval_res);
        return -6;
    }
    if (pst == JS_PROMISE_PENDING) {
        fprintf(stderr, "%s: unresolved top-level await during module init\n", label);
        JS_FreeValue(ctx->ctx, eval_res);
        return -7;
    }
    JS_FreeValue(ctx->ctx, eval_res);
    JSValue ns = JS_GetModuleNamespace(ctx->ctx, mod);
    if (JS_IsException(ns)) { log_qjs_exc(ctx->ctx, label); return -8; }
    JSValue def = JS_GetPropertyStr(ctx->ctx, ns, "default");
    JS_FreeValue(ctx->ctx, ctx->entry_obj);
    if (JS_IsException(def)) { clear_exc(ctx->ctx); ctx->entry_obj = ns; }
    else if (!JS_IsUndefined(def) && !JS_IsNull(def)) { ctx->entry_obj = def; JS_FreeValue(ctx->ctx, ns); }
    else { JS_FreeValue(ctx->ctx, def); ctx->entry_obj = ns; }
    return 0;
}

int32_t jam_qjs_load_module_bytecode(JamQjsContext *ctx, const uint8_t *bc, size_t bc_len) {
    if (!ctx || !ctx->ctx || !bc || bc_len == 0u) return -1;
    JS_UpdateStackTop(ctx->rt);
    JSValue obj = JS_ReadObject(ctx->ctx, bc, bc_len, JS_READ_OBJ_BYTECODE);
    if (JS_IsException(obj)) { log_qjs_exc(ctx->ctx, "jam_qjs_load_module_bytecode read error"); return -2; }
    return eval_and_bind_module(ctx, obj, "jam_qjs_load_module_bytecode");
}

int32_t jam_qjs_load_module_script(JamQjsContext *ctx, const char *code, size_t code_len, const char *filename) {
    if (!ctx || !ctx->ctx || !code || code_len > JAM_QJS_MAX_CODE_LEN) return -1;
    JS_UpdateStackTop(ctx->rt);
    char *buf = dup_cstr_buf((const uint8_t *)code, code_len);
    if (!buf) return -2;
    JSValue obj = JS_Eval(ctx->ctx, buf, code_len, filename ? filename : "<jam:bundle>", JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    free(buf);
    if (JS_IsException(obj)) { log_qjs_exc(ctx->ctx, "jam_qjs_load_module_script compile error"); return -3; }
    return eval_and_bind_module(ctx, obj, "jam_qjs_load_module_script");
}

void jam_qjs_run_gc(JamQjsContext *ctx) { if (ctx && ctx->rt) JS_RunGC(ctx->rt); }

void jam_qjs_format_merged_stack(JamRequestCtx *req, const char *js_exc_msg, const char *js_stack) {
    if (!req || !req->arena) return;
    char buf[4096];
    const size_t cap = sizeof(buf);
    int n = snprintf(buf, cap, "%s", (js_exc_msg && js_exc_msg[0]) ? js_exc_msg : "Error");
    size_t pos = (n > 0) ? ((size_t)n < cap ? (size_t)n : cap - 1u) : 0u;
    if (req->frames && req->shadow_depth > 0) {
        uint32_t depth = req->shadow_depth > JAM_SHADOW_STACK_MAX ? JAM_SHADOW_STACK_MAX : req->shadow_depth;
        for (uint32_t idx = depth; idx > 0 && pos + 1u < cap; idx--) {
            uint32_t fid = req->shadow_stack[idx - 1u];
            if (fid >= req->frame_count) continue;
            const JamFrameEntry *fe = &req->frames[fid];
            int w = snprintf(buf + pos, cap - pos, "\n    at %s (%s:%u:%u)",
                fe->function_name ? fe->function_name : "<anonymous>",
                fe->file_name ? fe->file_name : "<worker.ts>", fe->line, fe->column);
            if (w > 0) pos = ((size_t)w < cap - pos) ? (pos + (size_t)w) : (cap - 1u);
        }
    }
    if (js_stack && js_stack[0] && pos + 1u < cap) {
        int w = snprintf(buf + pos, cap - pos, "\n%s", js_stack);
        if (w > 0) pos = ((size_t)w < cap - pos) ? (pos + (size_t)w) : (cap - 1u);
    }
    static const char kFallbackExc[] = "Error: exception formatting failed (arena OOM)";
    uint8_t *arena_copy = (uint8_t *)jam_arena_alloc(req->arena, pos + 1u, 1u);
    const uint8_t *msg_ptr = (const uint8_t *)kFallbackExc;
    size_t msg_len = sizeof(kFallbackExc) - 1u;
    if (arena_copy) {
        if (pos > 0) memcpy(arena_copy, buf, pos);
        arena_copy[pos] = '\0';
        msg_ptr = arena_copy;
        msg_len = pos;
    }
    req->has_exception = 1;
    req->exc_msg_ptr = msg_ptr;
    req->exc_msg_len = msg_len;
    if (!req->res_ready) {
        req->res_status = 500;
        req->res_body_ptr = msg_ptr;
        req->res_body_len = msg_len;
        req->res_ct_ptr = (const uint8_t *)"text/plain; charset=utf-8";
        req->res_ct_len = 25;
        req->res_ready = 1;
    }
}

static void report_qjs_error_value(JamRequestCtx *req, JSContext *js_ctx, JSValue exc, const char *fallback_msg, int check_timeout) {
    JamQjsContext *qctx = (JamQjsContext *)JS_GetContextOpaque(js_ctx);
    JamQjsRuntime *rt_wrap = qctx ? qctx->rt_wrap : NULL;
    int is_oom = JS_IsUninitialized(exc) || (rt_wrap && rt_wrap->oom_hit && (JS_IsNull(exc) || JS_IsUncatchableError(exc)));
    const char *msg = is_oom ? NULL : JS_ToCString(js_ctx, exc);
    if (!msg && !is_oom && JS_HasException(js_ctx)) {
        JSValue sec = JS_GetException(js_ctx);
        if (JS_IsUninitialized(sec) || (rt_wrap && rt_wrap->oom_hit)) {
            is_oom = 1;
        } else {
            const char *smsg = JS_ToCString(js_ctx, sec);
            if (!smsg && JS_HasException(js_ctx)) { clear_exc(js_ctx); is_oom = 1; }
            else if (smsg && strstr(smsg, "out of memory") != NULL) is_oom = 1;
            if (smsg) JS_FreeCString(js_ctx, smsg);
        }
        JS_FreeValue(js_ctx, sec);
    }
    if (rt_wrap) { if (is_oom) rt_wrap->req_oom_hit = 1; rt_wrap->oom_hit = 0; }
    JSValue stack_val = is_oom ? JS_UNDEFINED : JS_GetPropertyStr(js_ctx, exc, "stack");
    if (JS_IsException(stack_val)) { clear_exc(js_ctx); stack_val = JS_UNDEFINED; }
    const char *stack_str = JS_IsString(stack_val) ? JS_ToCString(js_ctx, stack_val) : NULL;
    if (!stack_str) clear_exc(js_ctx);
    int is_timeout = check_timeout && req_is_timed_out(req);
    if (!is_oom && msg && strstr(msg, "out of memory") != NULL) is_oom = 1;
    if (is_timeout && req->api && req->api->throw_timeout) {
        req->api->throw_timeout(req);
    } else if (is_oom && req) {
        static const char kOomMsg[] = "JamMemoryLimitError: QuickJS heap limit exceeded";
        jam_qjs_format_merged_stack(req, kOomMsg, stack_str);
        if (!req->res_ready) {
            req->res_body_ptr = (const uint8_t *)kOomMsg;
            req->res_body_len = sizeof(kOomMsg) - 1u;
            req->res_ct_ptr = (const uint8_t *)"text/plain; charset=utf-8";
            req->res_ct_len = 25;
            req->res_ready = 1;
        }
        req->res_status = 507;
    } else {
        jam_qjs_format_merged_stack(req, msg ? msg : fallback_msg, stack_str);
    }
    if (stack_str) JS_FreeCString(js_ctx, stack_str);
    JS_FreeValue(js_ctx, stack_val);
    if (msg) JS_FreeCString(js_ctx, msg);
    JS_FreeValue(js_ctx, exc);
}

static void capture_qjs_exception(JamRequestCtx *req, JSContext *js_ctx) {
    report_qjs_error_value(req, js_ctx, JS_GetException(js_ctx), "JS Exception", 1);
}

int32_t jam_qjs_bridge_guard_f64(JamRequestCtx *req, uint64_t jam_val, double *out_f64) {
    if (!req || !req->qjs_ctx || !out_f64) return 0;
    JSValue v = lookup_jsval(req->qjs_ctx, jam_val);
    double d = 0.0;
    if (JS_IsNumber(v) && JS_ToFloat64(req->qjs_ctx->ctx, &d, v) == 0) { *out_f64 = d; return 1; }
    return 0;
}

int32_t jam_qjs_bridge_guard_str(JamRequestCtx *req, uint64_t jam_val, const uint8_t **out_ptr, uint64_t *out_len) {
    if (!req || !req->qjs_ctx || !req->arena || !out_ptr || !out_len) return 0;
    JSValue v = lookup_jsval(req->qjs_ctx, jam_val);
    if (!JS_IsString(v)) return 0;
    JSContext *js_ctx = req->qjs_ctx->ctx;
    size_t len = 0;
    const char *s = JS_ToCStringLen(js_ctx, &len, v);
    if (!s) return 0;
    if (len == 0) { *out_ptr = (const uint8_t *)""; *out_len = 0; JS_FreeCString(js_ctx, s); return 1; }
    uint8_t *copy = arena_dup_bytes(req->arena, (const uint8_t *)s, len);
    JS_FreeCString(js_ctx, s);
    if (!copy) return 0;
    *out_ptr = copy;
    *out_len = (uint64_t)len;
    return 1;
}

int32_t jam_qjs_bridge_guard_bool(JamRequestCtx *req, uint64_t jam_val, int32_t *out_bool) {
    if (!req || !req->qjs_ctx || !out_bool) return 0;
    JSValue v = lookup_jsval(req->qjs_ctx, jam_val);
    if (!JS_IsBool(v)) return 0;
    *out_bool = JS_ToBool(req->qjs_ctx->ctx, v) ? 1 : 0;
    return 1;
}

uint64_t jam_qjs_bridge_eval_val(JamRequestCtx *req, const uint8_t *code, uint64_t code_len) {
    if (!req || !req->qjs_ctx || !code || code_len > JAM_QJS_MAX_CODE_LEN) return (uint64_t)JS_UNDEFINED;
    JSContext *js_ctx = req->qjs_ctx->ctx;
    char *buf = dup_cstr_buf(code, (size_t)code_len);
    if (!buf) return (uint64_t)JS_UNDEFINED;
    JSValue val = JS_Eval(js_ctx, buf, (size_t)code_len, "<jam:eval>", JS_EVAL_TYPE_GLOBAL);
    free(buf);
    if (JS_IsException(val)) { capture_qjs_exception(req, js_ctx); return (uint64_t)JS_UNDEFINED; }
    return track_jsval(req->qjs_ctx, val);
}

uint64_t jam_qjs_bridge_add_vals(JamRequestCtx *req, uint64_t lhs, uint64_t rhs) {
    if (!req || !req->qjs_ctx) return (uint64_t)JS_UNDEFINED;
    JSContext *js_ctx = req->qjs_ctx->ctx;
    if (!JS_IsFunction(js_ctx, req->qjs_ctx->add_fn)) {
        static const char kAddSrc[] = "(function(a, b) { return a + b; })";
        JSValue compiled = JS_Eval(js_ctx, kAddSrc, sizeof(kAddSrc) - 1u, "<jam:add>", JS_EVAL_TYPE_GLOBAL);
        if (JS_IsException(compiled)) { capture_qjs_exception(req, js_ctx); return (uint64_t)JS_UNDEFINED; }
        JS_FreeValue(js_ctx, req->qjs_ctx->add_fn);
        req->qjs_ctx->add_fn = compiled;
    }
    JSValue args[2] = { lookup_jsval(req->qjs_ctx, lhs), lookup_jsval(req->qjs_ctx, rhs) };
    JSValue res = JS_Call(js_ctx, req->qjs_ctx->add_fn, JS_UNDEFINED, 2, args);
    if (JS_IsException(res)) { capture_qjs_exception(req, js_ctx); return (uint64_t)JS_UNDEFINED; }
    return track_jsval(req->qjs_ctx, res);
}

void jam_qjs_bridge_val_to_str(JamRequestCtx *req, uint64_t jam_val, const uint8_t **out_ptr, uint64_t *out_len) {
    *out_ptr = (const uint8_t *)"";
    *out_len = 0;
    if ((uint32_t)(jam_val >> 48) == JAM_TAG_ARENA_STR) {
        const JamArenaStr *s = (const JamArenaStr *)jam_arena_val_ptr(jam_val);
        if (s) {
            *out_ptr = (const uint8_t *)(s + 1);
            *out_len = (uint64_t)s->byte_len;
            return;
        }
    }
    if (!req || !req->qjs_ctx || !req->arena) return;
    JSContext *js_ctx = req->qjs_ctx->ctx;
    size_t len = 0;
    const char *s = JS_ToCStringLen(js_ctx, &len, lookup_jsval(req->qjs_ctx, jam_val));
    if (!s) { capture_qjs_exception(req, js_ctx); return; }
    if (len > 0) {
        uint8_t *copy = arena_dup_bytes(req->arena, (const uint8_t *)s, len);
        if (copy) { *out_ptr = copy; *out_len = (uint64_t)len; }
    }
    JS_FreeCString(js_ctx, s);
}

uint64_t jam_qjs_bridge_box_f64(JamRequestCtx *req, double val) {
    return (!req || !req->qjs_ctx) ? (uint64_t)JS_UNDEFINED : track_jsval(req->qjs_ctx, JS_NewFloat64(req->qjs_ctx->ctx, val));
}

uint64_t jam_qjs_bridge_box_str(JamRequestCtx *req, const uint8_t *ptr, uint64_t len) {
    if (!req || !req->qjs_ctx) return (uint64_t)JS_UNDEFINED;
    JSValue v = JS_NewStringLen(req->qjs_ctx->ctx, ptr ? (const char *)ptr : "", ptr ? (size_t)len : 0u);
    if (JS_IsException(v)) { capture_qjs_exception(req, req->qjs_ctx->ctx); return (uint64_t)JS_UNDEFINED; }
    return track_jsval(req->qjs_ctx, v);
}

uint64_t jam_qjs_bridge_box_bool(JamRequestCtx *req, int32_t val) {
    return (!req || !req->qjs_ctx) ? (uint64_t)JS_UNDEFINED : track_jsval(req->qjs_ctx, JS_NewBool(req->qjs_ctx->ctx, val ? 1 : 0));
}

static int drain_qjs_jobs(JamQjsContext *qctx, JamRequestCtx *req);
uint64_t jam_qjs_bridge_call_export(JamRequestCtx *req, const uint8_t *name_ptr, uint64_t name_len, uint32_t argc, const uint64_t *argv) {
    if (!req || !req->qjs_ctx || !req->qjs_ctx->ctx) return (uint64_t)JS_UNDEFINED;
    if (!name_ptr || name_len == 0u || name_len >= 256u || argc > 16u || (argc > 0u && !argv) || memchr(name_ptr, 0, (size_t)name_len) != NULL) {
        jam_qjs_format_merged_stack(req, "invalid QJS export call argument", NULL);
        return (uint64_t)JS_UNDEFINED;
    }
    JamQjsContext *qctx = req->qjs_ctx;
    JSContext *js_ctx = qctx->ctx;
    char cname[256];
    memcpy(cname, name_ptr, (size_t)name_len);
    cname[name_len] = '\0';
    JSValue global = JS_GetGlobalObject(js_ctx), this_obj = global, fn = JS_UNDEFINED;
    if (JS_IsObject(qctx->entry_obj)) {
        fn = JS_GetPropertyStr(js_ctx, qctx->entry_obj, cname);
        if (JS_IsException(fn)) { capture_qjs_exception(req, js_ctx); JS_FreeValue(js_ctx, global); return (uint64_t)JS_UNDEFINED; }
        if (!JS_IsUndefined(fn)) this_obj = qctx->entry_obj;
    }
    if (JS_IsUndefined(fn)) {
        fn = JS_GetPropertyStr(js_ctx, global, cname);
        if (JS_IsException(fn)) { capture_qjs_exception(req, js_ctx); JS_FreeValue(js_ctx, global); return (uint64_t)JS_UNDEFINED; }
    }
    if (!JS_IsFunction(js_ctx, fn)) {
        JS_FreeValue(js_ctx, fn);
        JS_FreeValue(js_ctx, global);
        (void)JS_ThrowTypeError(js_ctx, "QJS export '%s' is not a function", cname);
        capture_qjs_exception(req, js_ctx);
        return (uint64_t)JS_UNDEFINED;
    }
    JSValue jargs[16];
    for (uint32_t i = 0; i < argc; i++) jargs[i] = lookup_jsval(qctx, argv[i]);
    JSValue res = JS_Call(js_ctx, fn, this_obj, (int)argc, jargs);
    qctx->checkpoint_dirty = 1u;
    JS_FreeValue(js_ctx, fn);
    JS_FreeValue(js_ctx, global);
    if (JS_IsException(res)) { capture_qjs_exception(req, js_ctx); return (uint64_t)JS_UNDEFINED; }
    JSPromiseStateEnum pst = JS_PromiseState(js_ctx, res);
    if (pst == JS_PROMISE_PENDING) {
        int drc = drain_qjs_jobs(qctx, req);
        if (drc < 0) {
            JS_FreeValue(js_ctx, res);
            if (drc == -1) {
                if (req->api && req->api->throw_timeout) req->api->throw_timeout(req);
                else { req->is_timeout = 1; jam_qjs_format_merged_stack(req, "Error: script execution timed out", NULL); }
            }
            return (uint64_t)JS_UNDEFINED;
        }
        pst = JS_PromiseState(js_ctx, res);
    }
    if (pst == JS_PROMISE_FULFILLED) {
        JSValue inner = JS_PromiseResult(js_ctx, res);
        JS_FreeValue(js_ctx, res);
        res = inner;
    } else if (pst == JS_PROMISE_REJECTED) {
        JSValue reason = JS_PromiseResult(js_ctx, res);
        JS_FreeValue(js_ctx, res);
        report_qjs_error_value(req, js_ctx, reason, "JS Exception", 1);
        return (uint64_t)JS_UNDEFINED;
    } else if (pst == JS_PROMISE_PENDING) {
        JS_FreeValue(js_ctx, res);
        jam_qjs_format_merged_stack(req, "unresolved Promise in QJS export call", NULL);
        return (uint64_t)JS_UNDEFINED;
    }
    return track_jsval(qctx, res);
}

static inline void set_rs_err(JamQjsResStream *rs, uint32_t code) {
    if (!rs->closed && !rs->errored) {
        rs->errored = 1u;
        rs->pulling = 0u;
        rs->error_code = code ? code : 12u;
    }
}

static void res_stream_reset(JamQjsContext *qctx) {
    if (!qctx) return;
    JamQjsResStream *rs = &qctx->res_stream;
    if (qctx->ctx) {
        if (rs->active && JS_IsObject(rs->body_obj)) {
            JSValue cancel_fn = JS_GetPropertyStr(qctx->ctx, rs->body_obj, "__jamStreamCancel");
            if (JS_IsException(cancel_fn)) {
                clear_exc(qctx->ctx);
            } else if (JS_IsFunction(qctx->ctx, cancel_fn)) {
                JSValue rv = JS_Call(qctx->ctx, cancel_fn, rs->body_obj, 0, NULL);
                if (JS_IsException(rv)) clear_exc(qctx->ctx);
                else JS_FreeValue(qctx->ctx, rv);
            }
            JS_FreeValue(qctx->ctx, cancel_fn);
        }
        JS_FreeValue(qctx->ctx, rs->pull_fn);
        JS_FreeValue(qctx->ctx, rs->body_obj);
        JS_FreeValue(qctx->ctx, rs->enqueue_fn);
        JS_FreeValue(qctx->ctx, rs->close_fn);
        JS_FreeValue(qctx->ctx, rs->error_fn);
    }
    free(rs->buf);
    memset(rs, 0, sizeof(*rs));
    rs->pull_fn = rs->body_obj = rs->enqueue_fn = rs->close_fn = rs->error_fn = JS_UNDEFINED;
}

static int res_stream_cb_matches(JSContext *js_ctx, const JamQjsContext *qctx, JSValueConst *func_data) {
    uint32_t cb_gen = 0u;
    if (!js_ctx || !qctx || !func_data || !qctx->res_stream.active || qctx->res_stream.generation == 0u) return 0;
    if (JS_ToUint32(js_ctx, &cb_gen, func_data[0]) != 0) { clear_exc(js_ctx); return 0; }
    return cb_gen == qctx->res_stream.generation;
}

static int res_stream_append_bytes(JamQjsResStream *rs, const uint8_t *data, size_t len) {
    if (len == 0u) return 0;
    if (!data || len > JAM_QJS_RES_STREAM_MAX_BUF) return -2;
    size_t pending = rs->buf_len - rs->buf_off;
    if (len > JAM_QJS_RES_STREAM_MAX_BUF - pending) return -2;
    if (rs->buf_off > 0u && rs->buf_len + len > rs->buf_cap) {
        if (pending > 0u) memmove(rs->buf, rs->buf + rs->buf_off, pending);
        rs->buf_len = pending;
        rs->buf_off = 0u;
    }
    size_t need = rs->buf_len + len;
    if (need > rs->buf_cap) {
        size_t next_cap = rs->buf_cap == 0u ? 4096u : rs->buf_cap;
        while (next_cap < need) {
            next_cap = (next_cap > JAM_QJS_RES_STREAM_MAX_BUF / 2u) ? JAM_QJS_RES_STREAM_MAX_BUF : next_cap * 2u;
        }
        uint8_t *grown = (uint8_t *)realloc(rs->buf, next_cap);
        if (!grown) return -1;
        rs->buf = grown;
        rs->buf_cap = next_cap;
    }
    memcpy(rs->buf + rs->buf_len, data, len);
    rs->buf_len += len;
    return 0;
}

static JSValue res_stream_enqueue_cb(
    JSContext *js_ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (!res_stream_cb_matches(js_ctx, qctx, func_data) || qctx->res_stream.closed || qctx->res_stream.errored) return JS_FALSE;
    if (argc < 1) return JS_ThrowTypeError(js_ctx, "stream enqueue expects a Uint8Array, ArrayBuffer, or string");
    JamQjsResStream *rs = &qctx->res_stream;
    int rc = 0;
    if (JS_IsString(argv[0])) {
        size_t slen = 0u;
        const char *sptr = JS_ToCStringLen(js_ctx, &slen, argv[0]);
        if (!sptr) return JS_EXCEPTION;
        rc = res_stream_append_bytes(rs, (const uint8_t *)sptr, slen);
        JS_FreeCString(js_ctx, sptr);
    } else if (JS_IsDataView(argv[0])) {
        return JS_ThrowTypeError(js_ctx, "stream enqueue DataView not supported yet; pass Uint8Array");
    } else {
        const uint8_t *ptr = NULL;
        size_t blen = 0u;
        JSValue keep = JS_UNDEFINED;
        int ex = extract_js_bytes(js_ctx, argv[0], &ptr, &blen, &keep);
        if (ex == 1) return JS_ThrowTypeError(js_ctx, "stream enqueue expects a Uint8Array, ArrayBuffer, or string");
        if (ex < 0) return JS_HasException(js_ctx) ? JS_EXCEPTION : JS_ThrowTypeError(js_ctx, "stream enqueue received detached buffer");
        if (blen > 0u) rc = res_stream_append_bytes(rs, ptr, blen);
        JS_FreeValue(js_ctx, keep);
    }
    if (rc == -2) return JS_ThrowRangeError(js_ctx, "stream buffer limit exceeded");
    if (rc != 0) return JS_ThrowOutOfMemory(js_ctx);
    rs->pulling = 0u;
    return JS_TRUE;
}

static JSValue res_stream_ctrl_cb(
    JSContext *js_ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *func_data
) {
    (void)this_val;
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (!res_stream_cb_matches(js_ctx, qctx, func_data)) return JS_UNDEFINED;
    JamQjsResStream *rs = &qctx->res_stream;
    if (magic == 0) {
        if (!rs->errored) { rs->closed = 1u; rs->pulling = 0u; }
    } else if (magic == 1) {
        uint32_t code = 12u, parsed = 0u;
        if (argc >= 1 && JS_IsNumber(argv[0]) && JS_ToUint32(js_ctx, &parsed, argv[0]) == 0 && parsed != 0u) code = parsed;
        set_rs_err(rs, code);
    } else {
        set_rs_err(rs, rs->error_code ? rs->error_code : 12u);
    }
    return JS_UNDEFINED;
}

int32_t jam_qjs_has_active_res_stream(const JamQjsContext *ctx, uint32_t stream_id) {
    return (ctx && stream_id != 0u && ctx->res_stream.active && ctx->res_stream.stream_id == stream_id) ? 1 : 0;
}

int32_t jam_qjs_res_stream_needs_pull(const JamQjsContext *ctx) {
    if (!ctx) return 0;
    const JamQjsResStream *rs = &ctx->res_stream;
    return (rs->active && !rs->pulling && !rs->closed && !rs->errored && rs->buf_off == rs->buf_len) ? 1 : 0;
}

int32_t jam_qjs_step_res_stream(
    JamQjsContext *ctx, JamRequestCtx *req, int32_t invoke_pull,
    uint8_t *out_buf, size_t out_cap, uint64_t *out_len, uint32_t *out_flags
) {
    if (!ctx || !ctx->ctx || !out_len || !out_flags) return -1;
    *out_len = 0u;
    *out_flags = 0u;
    JamQjsResStream *rs = &ctx->res_stream;
    if (!rs->active) { *out_flags = JAM_STREAM_FLAG_CLOSED; return 0; }
    int oom = 0;
    if (invoke_pull != 0 && jam_qjs_res_stream_needs_pull(ctx)) {
        JS_UpdateStackTop(ctx->rt);
        JSContext *js_ctx = ctx->ctx;
        ctx->active_req = req;
        rs->pulling = 1u;
        JSValue fns[3] = { rs->enqueue_fn, rs->close_fn, rs->error_fn };
        JSValue rv = JS_Call(js_ctx, rs->pull_fn, rs->body_obj, 3, fns);
        ctx->checkpoint_dirty = 1u;
        if (JS_IsException(rv)) {
            clear_exc(js_ctx);
            rs->pulling = 0u;
            if (req_is_timed_out(req)) { ctx->active_req = NULL; return 1; }
            set_rs_err(rs, 12u);
        } else {
            int step_err = 0;
            if (JS_IsObject(rv)) {
                JSValue then_fn = JS_GetPropertyStr(js_ctx, rv, "then");
                if (JS_IsException(then_fn)) {
                    clear_exc(js_ctx);
                    step_err = 1;
                } else if (JS_IsFunction(js_ctx, then_fn)) {
                    JSValue gen_val = JS_NewUint32(js_ctx, rs->generation);
                    JSValue rej_fn = JS_NewCFunctionData2(js_ctx, res_stream_ctrl_cb, "onReject", 1, 2, 1, &gen_val);
                    JS_FreeValue(js_ctx, gen_val);
                    if (JS_IsException(rej_fn)) {
                        clear_exc(js_ctx);
                        step_err = 1;
                    } else {
                        JSValue args[2] = { JS_UNDEFINED, rej_fn };
                        JSValue chained = JS_Call(js_ctx, then_fn, rv, 2, args);
                        if (JS_IsException(chained)) { clear_exc(js_ctx); step_err = 1; }
                        else JS_FreeValue(js_ctx, chained);
                        JS_FreeValue(js_ctx, rej_fn);
                    }
                }
                JS_FreeValue(js_ctx, then_fn);
            }
            JS_FreeValue(js_ctx, rv);
            int jrc = step_err ? -2 : drain_qjs_jobs(ctx, req);
            if (jrc == -1 || (jrc == -2 && req_is_timed_out(req))) { ctx->active_req = NULL; return 1; }
            if (jrc == -2) set_rs_err(rs, 12u);
        }
        ctx->active_req = NULL;
    }
    if (jam_qjs_oom_hit(ctx)) { oom = 1; set_rs_err(rs, 12u); }
    if (rs->errored) {
        rs->buf_off = rs->buf_len = 0u;
        uint32_t ec = (rs->error_code & 0xFFFFu) ? (rs->error_code & 0xFFFFu) : 12u;
        *out_flags = JAM_STREAM_FLAG_ERRORED | (ec << 16) | ((oom || jam_qjs_has_pending_jobs(ctx)) ? JAM_STREAM_FLAG_POISONED : 0u);
        return 0;
    }
    size_t pending = rs->buf_len - rs->buf_off;
    size_t take = (out_buf && out_cap > 0u) ? (pending < out_cap ? pending : out_cap) : 0u;
    if (take > 0u) {
        memcpy(out_buf, rs->buf + rs->buf_off, take);
        rs->buf_off += take;
        if (rs->buf_off >= rs->buf_len) rs->buf_off = rs->buf_len = 0u;
    }
    *out_len = (uint64_t)take;
    uint32_t flags = (rs->buf_off < rs->buf_len) ? JAM_STREAM_FLAG_MORE_BUFFERED : 0u;
    if (rs->closed) {
        flags |= JAM_STREAM_FLAG_CLOSED;
        if (rs->buf_off == rs->buf_len && jam_qjs_has_pending_jobs(ctx)) flags |= JAM_STREAM_FLAG_POISONED;
    }
    if (rs->pulling) flags |= JAM_STREAM_FLAG_PULL_PENDING;
    *out_flags = flags;
    return 0;
}

static int32_t install_res_stream(JamRequestCtx *req, JSContext *js_ctx, JSValue body_obj, JSValue pull_fn, int32_t status, const uint8_t *ct_ptr, size_t ct_len) {
    if (req->qjs_ctx) {
        res_stream_reset(req->qjs_ctx);
        uint32_t gen = ++req->qjs_ctx->next_res_stream_gen;
        if (gen == 0u) gen = ++req->qjs_ctx->next_res_stream_gen;
        JSValue gen_val = JS_NewUint32(js_ctx, gen);
        JSValue enq_fn = JS_NewCFunctionData2(js_ctx, res_stream_enqueue_cb, "enqueue", 1, 0, 1, &gen_val);
        JSValue cls_fn = JS_NewCFunctionData2(js_ctx, res_stream_ctrl_cb, "close", 0, 0, 1, &gen_val);
        JSValue err_fn = JS_NewCFunctionData2(js_ctx, res_stream_ctrl_cb, "error", 1, 1, 1, &gen_val);
        JS_FreeValue(js_ctx, gen_val);
        if (JS_IsException(enq_fn) || JS_IsException(cls_fn) || JS_IsException(err_fn)) {
            JS_FreeValue(js_ctx, enq_fn); JS_FreeValue(js_ctx, cls_fn); JS_FreeValue(js_ctx, err_fn);
            JS_FreeValue(js_ctx, pull_fn); JS_FreeValue(js_ctx, body_obj);
            capture_qjs_exception(req, js_ctx);
            return -6;
        }
        req->qjs_ctx->res_stream = (JamQjsResStream){
            .active = 1u, .stream_id = req->stream_id, .generation = gen,
            .pull_fn = pull_fn, .body_obj = body_obj,
            .enqueue_fn = enq_fn, .close_fn = cls_fn, .error_fn = err_fn,
        };
    } else {
        JS_FreeValue(js_ctx, pull_fn);
        JS_FreeValue(js_ctx, body_obj);
    }
    req->res_status = status > 0 ? status : 200;
    req->res_body_ptr = (const uint8_t *)"";
    req->res_body_len = 0u;
    req->res_ct_ptr = ct_ptr;
    req->res_ct_len = ct_len;
    req->res_ready = 1;
    req->async_pending = 0;
    return 0;
}

static void copy_js_ct(JSContext *js_ctx, JamArena *arena, JSValueConst ct_v, const uint8_t **ct_ptr, size_t *ct_len) {
    if (!JS_IsException(ct_v) && JS_IsString(ct_v)) {
        size_t clen = 0; const char *cs = JS_ToCStringLen(js_ctx, &clen, ct_v);
        if (cs && clen == 0) { *ct_ptr = (const uint8_t *)""; *ct_len = 0u; JS_FreeCString(js_ctx, cs); }
        else if (cs) { uint8_t *cc = arena_dup_bytes(arena, (const uint8_t *)cs, clen); if (cc) { *ct_ptr = cc; *ct_len = clen; } JS_FreeCString(js_ctx, cs); }
        else clear_exc(js_ctx);
    } else clear_exc(js_ctx);
}

static void encode_fast_res_headers(JamRequestCtx *req, JSContext *js_ctx, JSValueConst hdr_arr) {
    if (!req || !req->arena || !JS_IsObject(hdr_arr)) return;
    JSValue lv = JS_GetPropertyStr(js_ctx, hdr_arr, "length");
    int32_t len = 0;
    if (JS_IsException(lv) || !JS_IsNumber(lv) || JS_ToInt32(js_ctx, &len, lv) < 0) {
        clear_exc(js_ctx); JS_FreeValue(js_ctx, lv); return;
    }
    JS_FreeValue(js_ctx, lv);
    if (len < 2 || (len & 1) != 0 || len > 16) return;
    uint32_t count = (uint32_t)(len >> 1);
    const char *ks[8]; const char *vs[8]; size_t kl[8]; size_t vl[8];
    uint32_t extracted = 0u;
    size_t total = 2u;
    int ok = 1;
    for (uint32_t i = 0u; i < count; i++) {
        JSValue kv = JS_GetPropertyUint32(js_ctx, hdr_arr, i * 2u);
        JSValue vv = JS_GetPropertyUint32(js_ctx, hdr_arr, i * 2u + 1u);
        if (JS_IsException(kv) || JS_IsException(vv) || !JS_IsString(kv) || !JS_IsString(vv)) {
            clear_exc(js_ctx); JS_FreeValue(js_ctx, kv); JS_FreeValue(js_ctx, vv); ok = 0; break;
        }
        ks[i] = JS_ToCStringLen(js_ctx, &kl[i], kv);
        vs[i] = JS_ToCStringLen(js_ctx, &vl[i], vv);
        JS_FreeValue(js_ctx, kv); JS_FreeValue(js_ctx, vv);
        if (!ks[i] || !vs[i] || kl[i] > 0xFFFFu || vl[i] > 0xFFFFu || total + 4u + kl[i] + vl[i] > 16384u) {
            if (ks[i]) JS_FreeCString(js_ctx, ks[i]);
            if (vs[i]) JS_FreeCString(js_ctx, vs[i]);
            clear_exc(js_ctx); ok = 0; break;
        }
        total += 4u + kl[i] + vl[i];
        extracted++;
    }
    if (ok && extracted == count) {
        uint8_t *hcopy = (uint8_t *)jam_arena_alloc(req->arena, total, 1u);
        if (hcopy) {
            hcopy[0] = (uint8_t)(count & 0xFFu);
            hcopy[1] = (uint8_t)((count >> 8) & 0xFFu);
            size_t off = 2u;
            for (uint32_t i = 0u; i < count; i++) {
                hcopy[off++] = (uint8_t)(kl[i] & 0xFFu);
                hcopy[off++] = (uint8_t)((kl[i] >> 8) & 0xFFu);
                hcopy[off++] = (uint8_t)(vl[i] & 0xFFu);
                hcopy[off++] = (uint8_t)((vl[i] >> 8) & 0xFFu);
                if (kl[i] > 0u) { memcpy(hcopy + off, ks[i], kl[i]); off += kl[i]; }
                if (vl[i] > 0u) { memcpy(hcopy + off, vs[i], vl[i]); off += vl[i]; }
            }
            req->res_headers_ptr = hcopy;
            req->res_headers_len = total;
        }
    }
    for (uint32_t i = 0u; i < extracted; i++) {
        JS_FreeCString(js_ctx, ks[i]);
        JS_FreeCString(js_ctx, vs[i]);
    }
}

static int32_t finalize_qjs_response(JamRequestCtx *req, JSContext *js_ctx, JSValue res, int rejected) {
    if (rejected) { clear_fast_res(req->qjs_ctx); report_qjs_error_value(req, js_ctx, res, "Unhandled Promise rejection", 0); return -6; }
    JamQjsContext *qctx = req->qjs_ctx;
    int32_t status = 200; const uint8_t *ct_ptr = (const uint8_t *)"text/plain;charset=UTF-8"; size_t ct_len = 24u;
    JSValue desc = JS_UNDEFINED, body_src = JS_UNDEFINED; int has_desc = 0;
    if (qctx && JS_IsObject(qctx->fast_res_arr) && JS_IsObject(res)) {
        JSValue s0 = JS_GetPropertyUint32(js_ctx, qctx->fast_res_arr, 0u);
        int hit = !JS_IsException(s0) && JS_IsObject(s0) && JS_VALUE_GET_PTR(s0) == JS_VALUE_GET_PTR(res);
        if (JS_IsException(s0)) clear_exc(js_ctx); JS_FreeValue(js_ctx, s0);
        if (hit) {
            JSValue st_v = JS_GetPropertyUint32(js_ctx, qctx->fast_res_arr, 1u), ct_v = JS_GetPropertyUint32(js_ctx, qctx->fast_res_arr, 2u);
            JSValue hdr_v = JS_GetPropertyUint32(js_ctx, qctx->fast_res_arr, 4u);
            body_src = JS_GetPropertyUint32(js_ctx, qctx->fast_res_arr, 3u); clear_fast_res(qctx); JS_FreeValue(js_ctx, res);
            if (!JS_IsException(st_v) && JS_IsNumber(st_v)) (void)JS_ToInt32(js_ctx, &status, st_v); else clear_exc(js_ctx);
            copy_js_ct(js_ctx, req->arena, ct_v, &ct_ptr, &ct_len); JS_FreeValue(js_ctx, st_v); JS_FreeValue(js_ctx, ct_v);
            if (!JS_IsException(hdr_v) && JS_IsObject(hdr_v)) encode_fast_res_headers(req, js_ctx, hdr_v);
            else clear_exc(js_ctx);
            JS_FreeValue(js_ctx, hdr_v);
            if (JS_IsException(body_src)) { capture_qjs_exception(req, js_ctx); return -6; }
            goto extract_body_bytes;
        }
        clear_fast_res(qctx);
    } else clear_fast_res(qctx);
    if (qctx && JS_IsFunction(js_ctx, qctx->extract_fn)) {
        init_inbound_atoms(qctx);
        desc = JS_Call(js_ctx, qctx->extract_fn, JS_UNDEFINED, 1, &res); JS_FreeValue(js_ctx, res);
        if (JS_IsException(desc)) { capture_qjs_exception(req, js_ctx); return -6; }
        has_desc = 1;
        JSValue st_v = JS_GetProperty(js_ctx, desc, qctx->inbound_atoms[QJS_ATOM_STATUS]);
        if (JS_IsException(st_v)) { JS_FreeValue(js_ctx, desc); capture_qjs_exception(req, js_ctx); return -6; }
        if (JS_IsNumber(st_v)) (void)JS_ToInt32(js_ctx, &status, st_v); JS_FreeValue(js_ctx, st_v);
        JSValue ct_v = JS_GetProperty(js_ctx, desc, qctx->inbound_atoms[QJS_ATOM_CT]);
        if (JS_IsException(ct_v)) { JS_FreeValue(js_ctx, desc); capture_qjs_exception(req, js_ctx); return -6; }
        copy_js_ct(js_ctx, req->arena, ct_v, &ct_ptr, &ct_len); JS_FreeValue(js_ctx, ct_v);
        JSValue hw_v = JS_GetProperty(js_ctx, desc, qctx->inbound_atoms[QJS_ATOM_HDRS_WIRE]);
        if (!JS_IsException(hw_v) && !JS_IsUndefined(hw_v) && !JS_IsNull(hw_v)) {
            const uint8_t *hptr = NULL; size_t hlen = 0; JSValue hkeep = JS_UNDEFINED;
            if (extract_js_bytes(js_ctx, hw_v, &hptr, &hlen, &hkeep) == 0) {
                if (hlen > 0u && hlen <= 16384u) { uint8_t *hcopy = arena_dup_bytes(req->arena, hptr, hlen); if (hcopy) { req->res_headers_ptr = hcopy; req->res_headers_len = hlen; } }
                JS_FreeValue(js_ctx, hkeep);
            } else clear_exc(js_ctx);
        } else clear_exc(js_ctx);
        JS_FreeValue(js_ctx, hw_v);
        JSValue is_s = JS_GetProperty(js_ctx, desc, qctx->inbound_atoms[QJS_ATOM_IS_STREAM]);
        if (JS_IsException(is_s)) { JS_FreeValue(js_ctx, desc); capture_qjs_exception(req, js_ctx); return -6; }
        int is_stream = JS_ToBool(js_ctx, is_s) > 0; JS_FreeValue(js_ctx, is_s);
        if (is_stream) {
            JSValue sobj = JS_GetProperty(js_ctx, desc, qctx->inbound_atoms[QJS_ATOM_STREAM_OBJ]), pfn = JS_GetProperty(js_ctx, desc, qctx->inbound_atoms[QJS_ATOM_PULL_FN]);
            JS_FreeValue(js_ctx, desc);
            if (JS_IsException(sobj) || JS_IsException(pfn) || !JS_IsFunction(js_ctx, pfn) || !JS_IsObject(sobj)) {
                clear_exc(js_ctx); JS_FreeValue(js_ctx, sobj); JS_FreeValue(js_ctx, pfn); req->has_exception = 1; req->res_status = 500; return -6;
            }
            return install_res_stream(req, js_ctx, sobj, pfn, status, ct_ptr, ct_len);
        }
        body_src = JS_GetProperty(js_ctx, desc, qctx->inbound_atoms[QJS_ATOM_BODY]);
        if (JS_IsException(body_src)) { JS_FreeValue(js_ctx, desc); capture_qjs_exception(req, js_ctx); return -6; }
    } else {
        /* Minimal fallback for bare contexts without precompiled Web globals. */
        if (JS_IsObject(res)) {
            JSValue st_v = JS_GetPropertyStr(js_ctx, res, "status");
            if (JS_IsException(st_v)) { JS_FreeValue(js_ctx, res); capture_qjs_exception(req, js_ctx); return -6; }
            if (JS_IsNumber(st_v)) (void)JS_ToInt32(js_ctx, &status, st_v); JS_FreeValue(js_ctx, st_v);
            JSValue b = JS_GetPropertyStr(js_ctx, res, "body");
            if (!JS_IsException(b) && !JS_IsUndefined(b)) { body_src = JS_IsNull(b) ? (JS_FreeValue(js_ctx, b), JS_NewString(js_ctx, "")) : b; JS_FreeValue(js_ctx, res); }
            else { clear_exc(js_ctx); body_src = res; }
        } else body_src = res;
    }
extract_body_bytes: ;
    uint8_t *copy = NULL;
    size_t blen = 0;
    const uint8_t *bptr = NULL;
    JSValue keep = JS_UNDEFINED;
    int ex = extract_js_bytes(js_ctx, body_src, &bptr, &blen, &keep);
    if (ex == 0) {
        if (blen > 0u) copy = arena_dup_bytes(req->arena, bptr, blen);
        JS_FreeValue(js_ctx, keep);
    } else if (ex < 0) {
        clear_exc(js_ctx);
        JS_FreeValue(js_ctx, body_src);
        if (has_desc) JS_FreeValue(js_ctx, desc);
        req->has_exception = 1; req->res_status = 500;
        return -6;
    } else {
        const char *bstr = JS_ToCStringLen(js_ctx, &blen, body_src);
        if (!bstr && JS_HasException(js_ctx)) {
            JS_FreeValue(js_ctx, body_src);
            if (has_desc) JS_FreeValue(js_ctx, desc);
            capture_qjs_exception(req, js_ctx);
            return -6;
        }
        if (bstr && blen > 0u) copy = arena_dup_bytes(req->arena, (const uint8_t *)bstr, blen);
        if (bstr) JS_FreeCString(js_ctx, bstr);
    }
    JS_FreeValue(js_ctx, body_src);
    if (has_desc) JS_FreeValue(js_ctx, desc);
    req->res_status = status > 0 ? status : 200;
    req->res_body_ptr = copy ? copy : (const uint8_t *)"";
    req->res_body_len = copy ? blen : 0u;
    req->res_ct_ptr = ct_ptr;
    req->res_ct_len = ct_len;
    req->res_ready = 1;
    req->async_pending = 0;
    return 0;
}

static int flush_promise_rejections(JamQjsContext *qctx, JamRequestCtx *req, int has_hook) {
    size_t processed = 0u;
    int had_events = (qctx->rej_head < qctx->rej_len);
    while (qctx->rej_head < qctx->rej_len && processed < JAM_QJS_MAX_REJECTION_EVENTS * 2u) {
        if (req_is_timed_out(req)) return -1;
        JamQjsRejectionEvent ev = qctx->rej_events[qctx->rej_head++];
        if (qctx->rej_head == qctx->rej_len) {
            qctx->rej_head = 0u;
            qctx->rej_len = 0u;
            if (qctx->rej_cap > 64u) {
                free(qctx->rej_events);
                qctx->rej_events = NULL;
                qctx->rej_cap = 0u;
            }
        }
        processed++;
        if (has_hook) {
            JSValue args[3] = { ev.promise, ev.reason, JS_NewInt32(qctx->ctx, (int32_t)ev.is_handled) };
            JSValue rv = JS_Call(qctx->ctx, qctx->promise_rejection_hook, JS_UNDEFINED, 3, args);
            JS_FreeValue(qctx->ctx, ev.promise);
            JS_FreeValue(qctx->ctx, ev.reason);
            if (JS_IsException(rv)) {
                if (req) capture_qjs_exception(req, qctx->ctx);
                else clear_exc(qctx->ctx);
                return -2;
            }
            JS_FreeValue(qctx->ctx, rv);
        } else {
            JS_FreeValue(qctx->ctx, ev.promise);
            JS_FreeValue(qctx->ctx, ev.reason);
        }
    }
    if (has_hook && had_events) {
        if (req_is_timed_out(req)) return -1;
        JSValue end_args[3] = { JS_NULL, JS_NULL, JS_NewInt32(qctx->ctx, -1) };
        JSValue rv = JS_Call(qctx->ctx, qctx->promise_rejection_hook, JS_UNDEFINED, 3, end_args);
        if (JS_IsException(rv)) {
            if (req) capture_qjs_exception(req, qctx->ctx);
            else clear_exc(qctx->ctx);
            return -2;
        }
        JS_FreeValue(qctx->ctx, rv);
    }
    return 0;
}

static int drain_qjs_jobs(JamQjsContext *qctx, JamRequestCtx *req) {
    JSContext *job_ctx = NULL;
    int total_jobs = 0;
    int checkpoint_rounds = 0;
    for (;;) {
        while (total_jobs < 10000) {
            if (req_is_timed_out(req)) return -1;
            int rc = JS_ExecutePendingJob(qctx->rt, &job_ctx);
            if (rc <= 0) {
                if (rc < 0 && job_ctx) {
                    if (req) capture_qjs_exception(req, job_ctx);
                    else JS_FreeValue(job_ctx, JS_GetException(job_ctx));
                    return -2;
                }
                break;
            }
            total_jobs++;
            qctx->checkpoint_dirty = 1u;
        }
        if (total_jobs >= 10000 || qctx->in_checkpoint) break;
        int has_rej_events = (qctx->rej_head < qctx->rej_len);
        int has_rej_hook = JS_IsFunction(qctx->ctx, qctx->promise_rejection_hook);
        int has_cp_hook = JS_IsFunction(qctx->ctx, qctx->microtask_checkpoint_hook);
        if (!has_rej_events && (!qctx->checkpoint_dirty || !has_cp_hook)) {
            qctx->checkpoint_dirty = 0u;
            break;
        }
        if (checkpoint_rounds >= 64) {
            qctx->checkpoint_dirty = 0u;
            break;
        }
        checkpoint_rounds++;
        qctx->in_checkpoint = 1u;
        qctx->checkpoint_dirty = 0u;
        int cprc = 0;
        if (has_rej_events) {
            cprc = flush_promise_rejections(qctx, req, has_rej_hook);
            if (cprc == 0 && JS_IsJobPending(qctx->rt)) {
                qctx->checkpoint_dirty = 1u;
                qctx->in_checkpoint = 0u;
                continue;
            }
        }
        if (cprc == 0 && has_cp_hook) {
            if (req_is_timed_out(req)) {
                cprc = -1;
            } else {
                JSValue rv = JS_Call(qctx->ctx, qctx->microtask_checkpoint_hook, JS_UNDEFINED, 0, NULL);
                if (JS_IsException(rv)) {
                    if (req) capture_qjs_exception(req, qctx->ctx);
                    else clear_exc(qctx->ctx);
                    cprc = -2;
                } else {
                    JS_FreeValue(qctx->ctx, rv);
                }
            }
        }
        qctx->in_checkpoint = 0u;
        if (cprc != 0) return cprc;
        if (!JS_IsJobPending(qctx->rt) && qctx->rej_head >= qctx->rej_len && !qctx->checkpoint_dirty) {
            break;
        }
    }
    return 0;
}

int32_t jam_qjs_bridge_dispatch_fetch(JamRequestCtx *req) {
    if (!req || !req->qjs_ctx) return -1;
    JamQjsContext *qctx = req->qjs_ctx;
    if (qctx->rt_wrap) qctx->rt_wrap->oom_hit = 0;
    JS_UpdateStackTop(qctx->rt);
    JSContext *js_ctx = qctx->ctx;
    JSValue entry = JS_UNDEFINED;
    if (!JS_IsUndefined(qctx->entry_obj) && !JS_IsNull(qctx->entry_obj)) {
        entry = JS_DupValue(js_ctx, qctx->entry_obj);
    } else {
        JSValue global = JS_GetGlobalObject(js_ctx);
        entry = JS_GetPropertyStr(js_ctx, global, "__jam_entry");
        JS_FreeValue(js_ctx, global);
        if (JS_IsException(entry)) { capture_qjs_exception(req, js_ctx); return -4; }
    }
    if (JS_IsUndefined(entry) || JS_IsNull(entry)) { JS_FreeValue(js_ctx, entry); return -2; }
    init_inbound_atoms(qctx);
    JSValue fetch_fn = JS_GetProperty(js_ctx, entry, qctx->inbound_atoms[QJS_ATOM_FETCH]);
    if (JS_IsException(fetch_fn)) { JS_FreeValue(js_ctx, entry); capture_qjs_exception(req, js_ctx); return -4; }
    if (!JS_IsFunction(js_ctx, fetch_fn)) { JS_FreeValue(js_ctx, fetch_fn); JS_FreeValue(js_ctx, entry); return -3; }
    if (JS_IsUndefined(qctx->empty_str)) { qctx->empty_str = norm_exc_undef(js_ctx, JS_NewStringLen(js_ctx, "", 0u)); qctx->get_str = norm_exc_undef(js_ctx, JS_NewStringLen(js_ctx, "GET", 3u)); qctx->post_str = norm_exc_undef(js_ctx, JS_NewStringLen(js_ctx, "POST", 4u)); }
    if (JS_IsUndefined(qctx->empty_str) || JS_IsUndefined(qctx->get_str) || JS_IsUndefined(qctx->post_str)) { JS_FreeValue(js_ctx, fetch_fn); JS_FreeValue(js_ctx, entry); capture_qjs_exception(req, js_ctx); return -4; }
    JSValue v_meth = (req->method_ptr && req->method_len == 3u && memcmp(req->method_ptr, "GET", 3u) == 0) ? JS_DupValue(js_ctx, qctx->get_str)
        : (req->method_ptr && req->method_len == 4u && memcmp(req->method_ptr, "POST", 4u) == 0) ? JS_DupValue(js_ctx, qctx->post_str)
        : JS_NewStringLen(js_ctx, req->method_ptr ? (const char *)req->method_ptr : "", req->method_ptr ? (size_t)req->method_len : 0u);
    JSValue v_url = JS_NewStringLen(js_ctx, req->url_ptr ? (const char *)req->url_ptr : "", req->url_ptr ? (size_t)req->url_len : 0u);
    JSValue v_body = (!req->body_ptr || req->body_len == 0u) ? JS_DupValue(js_ctx, qctx->empty_str) : JS_NewStringLen(js_ctx, (const char *)req->body_ptr, (size_t)req->body_len);
    if (JS_IsException(v_meth) || JS_IsException(v_url) || JS_IsException(v_body)) {
        JS_FreeValue(js_ctx, v_meth); JS_FreeValue(js_ctx, v_url); JS_FreeValue(js_ctx, v_body);
        JS_FreeValue(js_ctx, fetch_fn); JS_FreeValue(js_ctx, entry);
        capture_qjs_exception(req, js_ctx);
        return -4;
    }
    JSValue res = JS_UNDEFINED;
    if (JS_IsObject(qctx->inbound_req_proto) && JS_IsObject(qctx->inbound_ctx_proto)) {
        JSValue hdr = (req->req_headers_ptr && req->req_headers_len > 0u && qctx->inbound_atoms[QJS_ATOM_K_HDR_BUF] != JS_ATOM_NULL) ? JS_NewArrayBufferCopy(js_ctx, req->req_headers_ptr, (size_t)req->req_headers_len) : JS_UNDEFINED;
        JSValue r = JS_AotNewInboundReq(js_ctx, qctx->inbound_req_proto, qctx->inbound_atoms[QJS_ATOM_URL], v_url, qctx->inbound_atoms[QJS_ATOM_METHOD], v_meth, qctx->inbound_atoms[QJS_ATOM_BODY], v_body, qctx->inbound_atoms[QJS_ATOM_K_HDR_BUF], hdr);
        JSValue env = JS_NewObjectProto(js_ctx, JS_NULL), ctx = JS_NewObjectProto(js_ctx, qctx->inbound_ctx_proto);
        int ok = !JS_IsException(r) && !JS_IsException(env) && !JS_IsException(ctx);
        if (ok) { JS_FreeValue(js_ctx, qctx->active_inbound_ctx); qctx->active_inbound_ctx = JS_DupValue(js_ctx, ctx); JSValue dargs[3] = { r, env, ctx }; res = JS_Call(js_ctx, fetch_fn, entry, 3, dargs); }
        JS_FreeValue(js_ctx, r); JS_FreeValue(js_ctx, env); JS_FreeValue(js_ctx, ctx);
        if (!ok) { JS_FreeValue(js_ctx, fetch_fn); JS_FreeValue(js_ctx, entry); clear_fast_res(qctx); capture_qjs_exception(req, js_ctx); return -4; }
    } else if (JS_IsFunction(js_ctx, qctx->dispatch_fn)) {
        JSValue v_hdrs = (req->req_headers_ptr && req->req_headers_len > 0u)
            ? JS_NewArrayBufferCopy(js_ctx, req->req_headers_ptr, (size_t)req->req_headers_len)
            : JS_UNDEFINED;
        if (JS_IsException(v_hdrs)) {
            JS_FreeValue(js_ctx, v_meth); JS_FreeValue(js_ctx, v_url); JS_FreeValue(js_ctx, v_body);
            JS_FreeValue(js_ctx, fetch_fn); JS_FreeValue(js_ctx, entry);
            capture_qjs_exception(req, js_ctx);
            return -4;
        }
        JSValue dargs[6] = { entry, fetch_fn, v_meth, v_url, v_body, v_hdrs };
        res = JS_Call(js_ctx, qctx->dispatch_fn, JS_UNDEFINED, 6, dargs);
        JS_FreeValue(js_ctx, v_hdrs);
        JS_FreeValue(js_ctx, v_meth); JS_FreeValue(js_ctx, v_url); JS_FreeValue(js_ctx, v_body);
    } else {
        /* Minimal fallback for bare contexts without precompiled Web globals. */
        JSValue req_obj = JS_NewObject(js_ctx);
        int ok = !JS_IsException(req_obj);
        if (ok) ok = JS_SetPropertyStr(js_ctx, req_obj, "method", v_meth) >= 0;
        else JS_FreeValue(js_ctx, v_meth);
        if (ok) ok = JS_SetPropertyStr(js_ctx, req_obj, "url", v_url) >= 0;
        else JS_FreeValue(js_ctx, v_url);
        if (ok) ok = JS_SetPropertyStr(js_ctx, req_obj, "body", v_body) >= 0;
        else JS_FreeValue(js_ctx, v_body);
        if (!ok) {
            JS_FreeValue(js_ctx, req_obj);
            JS_FreeValue(js_ctx, fetch_fn); JS_FreeValue(js_ctx, entry);
            capture_qjs_exception(req, js_ctx);
            return -4;
        }
        res = JS_Call(js_ctx, fetch_fn, entry, 1, &req_obj);
        JS_FreeValue(js_ctx, req_obj);
    }
    JS_FreeValue(js_ctx, fetch_fn);
    JS_FreeValue(js_ctx, entry);
    qctx->checkpoint_dirty = 1u;
    if (JS_IsException(res)) { clear_fast_res(qctx); capture_qjs_exception(req, js_ctx); return -4; }
    if (req_is_timed_out(req)) {
        clear_fast_res(qctx);
        JS_FreeValue(js_ctx, res);
        if (req->api && req->api->throw_timeout) req->api->throw_timeout(req);
        return -4;
    }
    if (drain_qjs_jobs(qctx, req) != 0) {
        JS_FreeValue(js_ctx, res);
        if (req_is_timed_out(req) && req->api && req->api->throw_timeout) req->api->throw_timeout(req);
        return -5;
    }
    JSPromiseStateEnum pstate = JS_PromiseState(js_ctx, res);
    if (pstate == JS_PROMISE_FULFILLED || pstate == JS_PROMISE_REJECTED) {
        JSValue inner = JS_PromiseResult(js_ctx, res);
        JS_FreeValue(js_ctx, res);
        return finalize_qjs_response(req, js_ctx, inner, pstate == JS_PROMISE_REJECTED);
    }
    if (pstate != JS_PROMISE_PENDING) return finalize_qjs_response(req, js_ctx, res, 0);

    JamPendingFetch *pf = &qctx->pending_fetch;
    if (pf->in_use) {
        JS_FreeValue(js_ctx, res);
        jam_qjs_format_merged_stack(req, "Active pending fetch Promise already exists", NULL);
        return -7;
    }
    memset(pf, 0, sizeof(*pf));
    uint32_t gen = ++qctx->next_fetch_gen;
    if (gen == 0) gen = ++qctx->next_fetch_gen;
    pf->stream_id = req->stream_id;
    pf->generation = gen;
    pf->in_use = 1u;
    JSValue gen_val = JS_NewUint32(js_ctx, gen);
    JSValue then_fn = JS_GetPropertyStr(js_ctx, res, "then");
    JSValue on_ok = JS_IsException(then_fn) ? JS_UNDEFINED : JS_NewCFunctionData(js_ctx, qjs_fetch_settle_cb, 1, 0, 1, &gen_val);
    JSValue on_err = JS_IsException(then_fn) ? JS_UNDEFINED : JS_NewCFunctionData(js_ctx, qjs_fetch_settle_cb, 1, 1, 1, &gen_val);
    JS_FreeValue(js_ctx, gen_val);
    if (JS_IsException(then_fn) || JS_IsException(on_ok) || JS_IsException(on_err)) {
        JS_FreeValue(js_ctx, on_ok); JS_FreeValue(js_ctx, on_err);
        JS_FreeValue(js_ctx, then_fn); JS_FreeValue(js_ctx, res);
        memset(pf, 0, sizeof(*pf));
        capture_qjs_exception(req, js_ctx);
        return -8;
    }
    JSValue args[2] = { on_ok, on_err };
    JSValue chained = JS_Call(js_ctx, then_fn, res, 2, args);
    JS_FreeValue(js_ctx, on_ok); JS_FreeValue(js_ctx, on_err);
    JS_FreeValue(js_ctx, then_fn); JS_FreeValue(js_ctx, res);
    if (JS_IsException(chained)) {
        if (pf->settled) JS_FreeValue(js_ctx, pf->result);
        memset(pf, 0, sizeof(*pf));
        capture_qjs_exception(req, js_ctx);
        return -8;
    }
    JS_FreeValue(js_ctx, chained);
    if (pf->settled) {
        JSValue val = pf->result;
        int rejected = pf->rejected;
        memset(pf, 0, sizeof(*pf));
        return finalize_qjs_response(req, js_ctx, val, rejected);
    }
    JamSchedEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = JAM_SCHED_EV_REG_QJS_FETCH;
    ev.stream_id = req->stream_id;
    ev.op_id = 0u;
    ev.aux = gen;
    if (!qctx->outbox || jam_sched_outbox_push(qctx->outbox, &ev) != 0) {
        const char *err = qctx->outbox ? "Scheduler event queue full" : "Scheduler outbox unavailable";
        memset(pf, 0, sizeof(*pf));
        jam_qjs_format_merged_stack(req, err, NULL);
        return -8;
    }
    pf->registered = 1u;
    req->async_pending = 1;
    return JAM_FETCH_PENDING;
}

void jam_qjs_set_sched_outbox(JamQjsContext *ctx, JamSchedOutbox *outbox) {
    if (ctx) ctx->outbox = outbox ? outbox : ctx->owned_outbox;
}

uint64_t jam_qjs_drain_sched_events(JamQjsContext *ctx, JamSchedEvent *out, size_t out_cap) {
    return (!ctx || !ctx->outbox) ? 0 : jam_sched_outbox_drain(ctx->outbox, out, out_cap);
}

uint64_t jam_qjs_take_settled_fetches(JamQjsContext *ctx, uint32_t *out_gens, size_t out_gens_cap) {
    if (!ctx || !ctx->settled_fetch_ready) return 0;
    if (out_gens && out_gens_cap > 0) out_gens[0] = ctx->settled_fetch_gen;
    ctx->settled_fetch_ready = 0u;
    ctx->settled_fetch_gen = 0u;
    return 1ull;
}

int32_t jam_qjs_has_pending_jobs(const JamQjsContext *ctx) {
    if (!ctx || !ctx->rt) return 0;
    if (JS_IsJobPending(ctx->rt)) return 1;
    if (ctx->rej_head < ctx->rej_len) return 1;
    if (ctx->checkpoint_dirty && !ctx->in_checkpoint && ctx->ctx
        && JS_IsFunction(ctx->ctx, ctx->microtask_checkpoint_hook)) {
        return 1;
    }
    return 0;
}

int32_t jam_qjs_pump_pending_jobs(JamQjsContext *ctx, JamRequestCtx *req) {
    if (!ctx || !ctx->rt) return 0;
    JS_UpdateStackTop(ctx->rt);
    ctx->active_req = req;
    int rc = drain_qjs_jobs(ctx, req);
    ctx->active_req = NULL;
    return rc;
}

static void run_timer_cb(
    JamQjsContext *ctx, JSValueConst fn, uint8_t is_code_str, uint8_t is_task, int argc, JSValue *args,
    uint32_t nesting, const char *label, JamRequestCtx *owner_req
) {
    uint32_t prev_nesting = ctx->timer_nesting_level;
    ctx->timer_nesting_level = is_task ? 0u : nesting;
    JSValue rv = JS_UNDEFINED;
    if (is_code_str) {
        size_t clen = 0;
        const char *cs = JS_ToCStringLen(ctx->ctx, &clen, fn);
        if (cs) { rv = JS_Eval(ctx->ctx, cs, clen, label, JS_EVAL_TYPE_GLOBAL); JS_FreeCString(ctx->ctx, cs); }
        else rv = JS_EXCEPTION;
    } else if (is_task) {
        rv = JS_Call(ctx->ctx, fn, JS_UNDEFINED, 0, NULL);
    } else {
        JSValue global = JS_GetGlobalObject(ctx->ctx);
        rv = JS_Call(ctx->ctx, fn, global, argc, args);
        JS_FreeValue(ctx->ctx, global);
    }
    ctx->checkpoint_dirty = 1u;
    if (JS_IsException(rv)) {
        JSValue exc = JS_GetException(ctx->ctx);
        int is_timeout = req_is_timed_out(owner_req);
        int is_oom = JS_IsUninitialized(exc)
            || JS_IsUncatchableError(exc)
            || (ctx->rt_wrap && ctx->rt_wrap->oom_hit && JS_IsNull(exc));
        int handled = 0;
        if (!is_timeout && !is_oom && !ctx->in_error_report
            && JS_IsFunction(ctx->ctx, ctx->error_report_hook)) {
            ctx->in_error_report = 1u;
            JSValue hr = JS_Call(ctx->ctx, ctx->error_report_hook, JS_UNDEFINED, 1, &exc);
            ctx->in_error_report = 0u;
            if (JS_IsException(hr)) {
                JSValue hexc = JS_GetException(ctx->ctx);
                if (JS_IsUninitialized(hexc) || JS_IsUncatchableError(hexc)
                    || (ctx->rt_wrap && ctx->rt_wrap->oom_hit)) {
                    is_oom = 1;
                    JS_FreeValue(ctx->ctx, exc);
                    exc = hexc;
                } else {
                    JS_FreeValue(ctx->ctx, hexc);
                }
            } else {
                handled = (JS_ToBool(ctx->ctx, hr) > 0) ? 1 : 0;
                JS_FreeValue(ctx->ctx, hr);
                if (ctx->rt_wrap && ctx->rt_wrap->oom_hit) {
                    is_oom = 1;
                    handled = 0;
                }
            }
        }
        if (is_oom && ctx->rt_wrap) ctx->rt_wrap->req_oom_hit = 1;
        if (owner_req && (!handled || req_is_timed_out(owner_req) || is_oom)) {
            report_qjs_error_value(owner_req, ctx->ctx, exc, "Error", 1);
        } else {
            JS_FreeValue(ctx->ctx, exc);
        }
    } else {
        JS_FreeValue(ctx->ctx, rv);
    }
    ctx->timer_nesting_level = prev_nesting;
}

int32_t jam_qjs_invoke_timer(JamQjsContext *ctx, uint32_t timer_id, JamRequestCtx *owner_req) {
    if (!ctx || !ctx->ctx || timer_id == 0) return 0;
    size_t found = ctx->timer_payload_len;
    for (size_t i = 0; i < ctx->timer_payload_len; i++) {
        if (ctx->timer_payloads[i].active && ctx->timer_payloads[i].id == timer_id
            && (!owner_req || ctx->timer_payloads[i].stream_id == owner_req->stream_id)) {
            found = i;
            break;
        }
    }
    if (found == ctx->timer_payload_len) return 0;
    JS_UpdateStackTop(ctx->rt);
    ctx->active_req = owner_req;
    if (!ctx->timer_payloads[found].is_interval) {
        JamQjsTimerPayload t = ctx->timer_payloads[found];
        memset(&ctx->timer_payloads[found], 0, sizeof(t));
        if (ctx->timer_payload_active > 0) ctx->timer_payload_active--;
        maybe_shrink_timer_payloads(ctx);
        run_timer_cb(ctx, t.fn, t.is_code_str, t.is_task, t.argc, t.args, t.nesting_level,
            t.is_task ? "<task>" : "<timer>", owner_req);
        JS_FreeValue(ctx->ctx, t.fn);
        free_js_args(ctx->ctx, t.args, t.argc);
    } else {
        JamQjsTimerPayload *slot = &ctx->timer_payloads[found];
        slot->in_callback = 1u;
        slot->cancelled = 0u;
        uint32_t nesting = slot->nesting_level;
        uint8_t is_code_str = slot->is_code_str;
        JSValue fn = JS_DupValue(ctx->ctx, slot->fn);
        int argc = slot->argc;
        JSValue *args = (argc > 0 && slot->args) ? (JSValue *)js_malloc(ctx->ctx, (size_t)argc * sizeof(JSValue)) : NULL;
        if (args) { for (int i = 0; i < argc; i++) args[i] = JS_DupValue(ctx->ctx, slot->args[i]); }
        else argc = 0;
        run_timer_cb(ctx, fn, is_code_str, 0u, argc, args, nesting, "<interval>", owner_req);
        JS_FreeValue(ctx->ctx, fn);
        free_js_args(ctx->ctx, args, argc);
        for (size_t i = 0; i < ctx->timer_payload_len; i++) {
            JamQjsTimerPayload *s2 = &ctx->timer_payloads[i];
            if (!s2->active || s2->id != timer_id) continue;
            s2->in_callback = 0u;
            int stop = s2->cancelled || !ctx->outbox || (owner_req && (owner_req->has_exception || req_is_timed_out(owner_req)));
            if (!stop) {
                if (s2->nesting_level < 100u) s2->nesting_level += 1u;
                uint32_t eff_delay = (s2->nesting_level > 5u && s2->delay_ms < 4u) ? 4u : s2->delay_ms;
                stop = (push_arm_timer_ev(ctx->outbox, s2->stream_id, s2->id, eff_delay) != 0);
            }
            if (stop) { free_timer_slot(ctx, s2); maybe_shrink_timer_payloads(ctx); }
            break;
        }
    }
    if (!owner_req || (!owner_req->has_exception && !req_is_timed_out(owner_req)
        && !(ctx->rt_wrap && (ctx->rt_wrap->oom_hit || ctx->rt_wrap->req_oom_hit)))) {
        (void)drain_qjs_jobs(ctx, owner_req);
    }
    ctx->active_req = NULL;
    return 1;
}

int32_t jam_qjs_finalize_fetch(JamQjsContext *ctx, uint32_t fetch_slot, uint32_t gen, JamRequestCtx *req) {
    if (!ctx || !ctx->ctx || !req || fetch_slot != 0u) return 0;
    JamPendingFetch *pf = &ctx->pending_fetch;
    if (!pf->in_use || !pf->settled || pf->generation != gen || pf->stream_id != req->stream_id) return 0;
    JSValue val = pf->result;
    int rejected = pf->rejected;
    memset(pf, 0, sizeof(*pf));
    ctx->active_req = req;
    (void)finalize_qjs_response(req, ctx->ctx, val, rejected);
    ctx->active_req = NULL;
    return 1;
}

int32_t jam_qjs_deliver_fetch_event(
    JamQjsContext *ctx, JamRequestCtx *req,
    uint32_t kind, uint32_t subfetch_id, uint32_t flags, uint32_t code,
    const uint8_t *data, size_t len
) {
    if (!ctx || !ctx->ctx || !JS_IsFunction(ctx->ctx, ctx->fetch_deliver_fn)) return 0;
    if (len > JAM_QJS_MAX_FETCH_PAYLOAD || (!data && len > 0u)) return -1;
    JS_UpdateStackTop(ctx->rt);
    JSContext *js_ctx = ctx->ctx;
    ctx->active_req = req;
    JSValue args[5];
    args[0] = JS_NewUint32(js_ctx, kind);
    args[1] = JS_NewUint32(js_ctx, subfetch_id);
    args[2] = JS_NewUint32(js_ctx, flags);
    args[3] = JS_NewUint32(js_ctx, code);
    args[4] = (len > 0u) ? JS_NewUint8ArrayCopy(js_ctx, data, len) : JS_NULL;
    if (JS_IsException(args[4])) {
        for (int i = 0; i < 4; i++) JS_FreeValue(js_ctx, args[i]);
        if (req) capture_qjs_exception(req, js_ctx);
        else clear_exc(js_ctx);
        ctx->active_req = NULL;
        return -2;
    }
    JSValue rv = JS_Call(js_ctx, ctx->fetch_deliver_fn, JS_UNDEFINED, 5, args);
    for (int i = 0; i < 5; i++) JS_FreeValue(js_ctx, args[i]);
    ctx->checkpoint_dirty = 1u;
    if (JS_IsException(rv)) {
        if (req) report_qjs_error_value(req, js_ctx, JS_GetException(js_ctx), "Error", 1);
        else clear_exc(js_ctx);
        ctx->active_req = NULL;
        return -3;
    }
    JS_FreeValue(js_ctx, rv);
    int jrc = drain_qjs_jobs(ctx, req);
    ctx->active_req = NULL;
    return (jrc != 0) ? -4 : 1;
}

static int32_t deliver_cb_finish(JamQjsContext *ctx, JamRequestCtx *req, JSContext *js_ctx, JSValue rv, JamRequestCtx *prev_req) {
    ctx->checkpoint_dirty = 1u;
    if (JS_IsException(rv)) {
        if (req) report_qjs_error_value(req, js_ctx, JS_GetException(js_ctx), "Error", 1);
        else clear_exc(js_ctx);
        ctx->active_req = prev_req;
        return -3;
    }
    JS_FreeValue(js_ctx, rv);
    int jrc = drain_qjs_jobs(ctx, req);
    ctx->active_req = prev_req;
    return (jrc != 0) ? -4 : 1;
}

int32_t jam_qjs_deliver_ws_event(
    JamQjsContext *ctx, JamRequestCtx *req,
    uint32_t kind, uint32_t ws_id, uint32_t flags, uint32_t code, uint32_t error_code,
    const uint8_t *proto, size_t proto_len,
    const uint8_t *data, size_t len
) {
    if (!ctx || !ctx->ctx || !JS_IsFunction(ctx->ctx, ctx->ws_deliver_fn)) return 0;
    if (proto_len > 1024u || (!proto && proto_len > 0u)) return -1;
    if (len > 16777216u || (!data && len > 0u)) return -1;
    JS_UpdateStackTop(ctx->rt);
    JSContext *js_ctx = ctx->ctx;
    JamRequestCtx *prev_req = ctx->active_req;
    ctx->active_req = req;
    JSValue args[7];
    args[0] = JS_NewUint32(js_ctx, kind);
    args[1] = JS_NewUint32(js_ctx, ws_id);
    args[2] = JS_NewUint32(js_ctx, flags);
    args[3] = JS_NewUint32(js_ctx, code);
    args[4] = JS_NewUint32(js_ctx, error_code);
    args[5] = (proto_len > 0u) ? JS_NewUint8ArrayCopy(js_ctx, proto, proto_len) : JS_NULL;
    args[6] = (len > 0u) ? JS_NewUint8ArrayCopy(js_ctx, data, len) : JS_NULL;
    if (JS_IsException(args[5]) || JS_IsException(args[6])) {
        for (int i = 0; i < 7; i++) JS_FreeValue(js_ctx, args[i]);
        if (req) capture_qjs_exception(req, js_ctx);
        else clear_exc(js_ctx);
        ctx->active_req = prev_req;
        return -2;
    }
    JSValue rv = JS_Call(js_ctx, ctx->ws_deliver_fn, JS_UNDEFINED, 7, args);
    for (int i = 0; i < 7; i++) JS_FreeValue(js_ctx, args[i]);
    return deliver_cb_finish(ctx, req, js_ctx, rv, prev_req);
}

int32_t jam_qjs_deliver_cache_res(
    JamQjsContext *ctx, JamRequestCtx *req,
    uint32_t req_id, uint32_t op, int32_t status, uint32_t flags, int32_t bucket_index,
    const uint8_t *data, size_t len
) {
    if (!ctx || !ctx->ctx || !JS_IsFunction(ctx->ctx, ctx->cache_deliver_fn)) return 0;
    if (len > 16777216u || (!data && len > 0u)) return -1;
    JS_UpdateStackTop(ctx->rt);
    JSContext *js_ctx = ctx->ctx;
    JamRequestCtx *prev_req = ctx->active_req;
    ctx->active_req = req;
    JSValue args[6];
    args[0] = JS_NewUint32(js_ctx, req_id);
    args[1] = JS_NewUint32(js_ctx, op);
    args[2] = JS_NewInt32(js_ctx, status);
    args[3] = JS_NewUint32(js_ctx, flags);
    args[4] = JS_NewInt32(js_ctx, bucket_index);
    args[5] = (len > 0u) ? JS_NewUint8ArrayCopy(js_ctx, data, len) : JS_NULL;
    if (JS_IsException(args[5])) {
        for (int i = 0; i < 6; i++) JS_FreeValue(js_ctx, args[i]);
        if (req) capture_qjs_exception(req, js_ctx);
        else clear_exc(js_ctx);
        ctx->active_req = prev_req;
        return -2;
    }
    JSValue rv = JS_Call(js_ctx, ctx->cache_deliver_fn, JS_UNDEFINED, 6, args);
    for (int i = 0; i < 6; i++) JS_FreeValue(js_ctx, args[i]);
    return deliver_cb_finish(ctx, req, js_ctx, rv, prev_req);
}

void jam_qjs_cancel_stream(JamQjsContext *ctx, uint32_t stream_id) {
    if (!ctx || !ctx->ctx) return;
    for (size_t i = 0; i < ctx->timer_payload_len; i++) {
        JamQjsTimerPayload *t = &ctx->timer_payloads[i];
        if (!t->active || t->stream_id != stream_id) continue;
        if (t->in_callback) t->cancelled = 1u;
        else free_timer_slot(ctx, t);
    }
    maybe_shrink_timer_payloads(ctx);
    if (ctx->rej_head < ctx->rej_len) {
        size_t w = 0u;
        for (size_t r = ctx->rej_head; r < ctx->rej_len; r++) {
            if (ctx->rej_events[r].stream_id == stream_id) {
                JS_FreeValue(ctx->ctx, ctx->rej_events[r].promise);
                JS_FreeValue(ctx->ctx, ctx->rej_events[r].reason);
            } else {
                ctx->rej_events[w++] = ctx->rej_events[r];
            }
        }
        ctx->rej_head = 0u;
        ctx->rej_len = w;
        if (w == 0u && ctx->rej_cap > 64u) {
            free(ctx->rej_events);
            ctx->rej_events = NULL;
            ctx->rej_cap = 0u;
        }
    }
    if (stream_id != 0u && ctx->rej_head == ctx->rej_len && (!ctx->rt || !JS_IsJobPending(ctx->rt))) {
        ctx->checkpoint_dirty = 0u;
    }
    cmd_queue_cancel_stream(&ctx->fetch_q, stream_id);
    cmd_queue_cancel_stream(&ctx->ws_q, stream_id);
    cmd_queue_cancel_stream(&ctx->cache_q, stream_id);
    if (ctx->wait_until_stream_id == stream_id) {
        ctx->wait_until_stream_id = 0u;
        ctx->wait_until_pending = 0u;
    }
    if (ctx->pending_fetch.in_use && ctx->pending_fetch.stream_id == stream_id) {
        ctx->settled_fetch_ready = 0u;
        ctx->settled_fetch_gen = 0u;
        if (ctx->pending_fetch.settled) JS_FreeValue(ctx->ctx, ctx->pending_fetch.result);
        memset(&ctx->pending_fetch, 0, sizeof(ctx->pending_fetch));
    }
    if (ctx->res_stream.active && ctx->res_stream.stream_id == stream_id) res_stream_reset(ctx);
    if (stream_id != 0u) jam_qjs_release_request_handles(ctx);
}

static int qjs_eval_global(JamQjsContext *ctx, const uint8_t *code, size_t code_len, JSValue *out_val) {
    char *buf = dup_cstr_buf(code, code_len);
    if (!buf) return -2;
    JS_UpdateStackTop(ctx->rt);
    *out_val = JS_Eval(ctx->ctx, buf, code_len, "<jam>", JS_EVAL_TYPE_GLOBAL);
    free(buf);
    ctx->checkpoint_dirty = 1u;
    return 0;
}

int32_t jam_qjs_eval_f64(JamQjsContext *ctx, const uint8_t *code, size_t code_len, double *out_value) {
    if (!ctx || !ctx->ctx || !code || !out_value || code_len > JAM_QJS_MAX_CODE_LEN) return -1;
    JSValue val = JS_UNDEFINED;
    if (qjs_eval_global(ctx, code, code_len, &val) != 0) return -2;
    if (JS_IsException(val)) { clear_exc(ctx->ctx); return -3; }
    double num = 0.0;
    int rc = JS_ToFloat64(ctx->ctx, &num, val);
    JS_FreeValue(ctx->ctx, val);
    if (rc != 0) { clear_exc(ctx->ctx); return -4; }
    *out_value = num;
    return 0;
}

int32_t jam_qjs_eval_utf8(
    JamQjsContext *ctx, const uint8_t *code, size_t code_len,
    uint8_t *out_buf, size_t out_cap, size_t *out_len
) {
    if (!ctx || !ctx->ctx || !code || !out_buf || !out_len || code_len > JAM_QJS_MAX_CODE_LEN) return -1;
    JSValue val = JS_UNDEFINED;
    if (qjs_eval_global(ctx, code, code_len, &val) != 0) return -2;
    if (JS_IsException(val)) {
        JSValue exc = JS_GetException(ctx->ctx);
        size_t elen = 0;
        const char *estr = JS_ToCStringLen(ctx->ctx, &elen, exc);
        if (estr) {
            size_t take = elen < out_cap ? elen : out_cap;
            if (take > 0) memcpy(out_buf, estr, take);
            *out_len = take;
            JS_FreeCString(ctx->ctx, estr);
        } else {
            clear_exc(ctx->ctx);
            *out_len = 0;
        }
        JS_FreeValue(ctx->ctx, exc);
        return -3;
    }
    size_t len = 0;
    const char *str = JS_ToCStringLen(ctx->ctx, &len, val);
    JS_FreeValue(ctx->ctx, val);
    if (!str) { clear_exc(ctx->ctx); return -4; }
    *out_len = len;
    int32_t rc = (len <= out_cap) ? (memcpy(out_buf, str, len), 0) : -5;
    JS_FreeCString(ctx->ctx, str);
    return rc;
}

uint64_t jam_qjs_memory_used(JamQjsRuntime *rt) {
    if (!rt || !rt->rt) return 0;
    JSMemoryUsage stats;
    memset(&stats, 0, sizeof(stats));
    JS_ComputeMemoryUsage(rt->rt, &stats);
    return (uint64_t)stats.memory_used_size;
}

/* Minimal stateless test-request wrappers so handle stress tests live in Blood. */
JamRequestCtx *jam_qjs_test_req_new(JamArena *arena, JamQjsContext *ctx) {
    static const JamFrameEntry kTestFrames[2] = {
        { 0, 12, 5, "parsePayload", "/worker.ts" },
        { 0, 24, 3, "fetch", "/worker.ts" },
    };
    if (!arena || !ctx) return NULL;
    JamRequestCtx *req = (JamRequestCtx *)calloc(1, sizeof(JamRequestCtx));
    if (!req) return NULL;
    req->arena = arena;
    req->api = jam_host_api_default();
    req->qjs_ctx = ctx;
    req->frames = kTestFrames;
    req->frame_count = 2;
    jam_qjs_set_active_req(ctx, req);
    req->api->shadow_push(req, 1);
    req->api->shadow_push(req, 0);
    return req;
}

void jam_qjs_test_req_free(JamRequestCtx *req) {
    if (!req) return;
    if (req->api) { req->api->shadow_pop(req); req->api->shadow_pop(req); }
    if (req->qjs_ctx) jam_qjs_set_active_req(req->qjs_ctx, NULL);
    free(req);
}

void jam_qjs_test_req_set_timeout(JamRequestCtx *req, int32_t v) { if (req) req->is_timeout = v; }

void jam_qjs_test_req_set_stream_id(JamRequestCtx *req, uint32_t stream_id) { if (req) req->stream_id = stream_id; }

int32_t jam_qjs_test_eval_with_ops(JamQjsContext *ctx, const uint8_t *code, size_t code_len) {
    if (!ctx || !ctx->ctx || !code || code_len > JAM_QJS_MAX_CODE_LEN) return -1;
    char *buf = dup_cstr_buf(code, code_len);
    if (!buf) return -2;
    JS_UpdateStackTop(ctx->rt);
    JSValue fn = JS_Eval(ctx->ctx, buf, code_len, "<jam:test_ops>", JS_EVAL_TYPE_GLOBAL);
    free(buf);
    if (JS_IsException(fn)) { clear_exc(ctx->ctx); return -3; }
    if (!JS_IsFunction(ctx->ctx, fn)) { JS_FreeValue(ctx->ctx, fn); return -4; }
    JSValue ops = jam_web_ops_new_object(ctx->ctx);
    if (JS_IsException(ops)) { clear_exc(ctx->ctx); JS_FreeValue(ctx->ctx, fn); return -5; }
    JSValueConst arg = ops;
    JSValue rv = JS_Call(ctx->ctx, fn, JS_UNDEFINED, 1, &arg);
    JS_FreeValue(ctx->ctx, ops);
    JS_FreeValue(ctx->ctx, fn);
    if (JS_IsException(rv)) { clear_exc(ctx->ctx); return -6; }
    JS_FreeValue(ctx->ctx, rv);
    return 0;
}

int32_t jam_qjs_test_req_val_to_str(JamRequestCtx *req, uint64_t val, uint8_t *out_buf, size_t out_cap, size_t *out_len) {
    if (!req || !out_len) return -1;
    const uint8_t *sp = NULL;
    uint64_t slen = 0;
    jam_qjs_bridge_val_to_str(req, val, &sp, &slen);
    *out_len = (size_t)slen;
    if (slen > out_cap) return -2;
    if (slen > 0 && sp && out_buf) memcpy(out_buf, sp, (size_t)slen);
    return 0;
}

int32_t jam_qjs_test_req_exc_utf8(JamRequestCtx *req, uint8_t *out_buf, size_t out_cap, size_t *out_len) {
    if (!req || !out_len) return -1;
    if (req->has_exception && !req->exc_msg_ptr) aot_materialize_exc(req);
    if (!req->has_exception || !req->exc_msg_ptr) { *out_len = 0; return 1; }
    size_t len = (size_t)req->exc_msg_len;
    *out_len = len;
    if (len > out_cap) return -2;
    if (len > 0 && out_buf) memcpy(out_buf, req->exc_msg_ptr, len);
    return 0;
}

int32_t jam_qjs_set_global_bytes(JamQjsContext *ctx, const uint8_t *name, size_t name_len, const uint8_t *data, size_t data_len) {
    if (!ctx || !ctx->ctx || !name || name_len == 0 || name_len >= 64u || (!data && data_len > 0)) return -1;
    char cname[64];
    memcpy(cname, name, name_len);
    cname[name_len] = '\0';
    JS_UpdateStackTop(ctx->rt);
    JSValue arr = JS_NewUint8ArrayCopy(ctx->ctx, data ? data : (const uint8_t *)"", data_len);
    if (JS_IsException(arr)) { clear_exc(ctx->ctx); return -2; }
    JSValue global = JS_GetGlobalObject(ctx->ctx);
    int set_rc = JS_SetPropertyStr(ctx->ctx, global, cname, arr);
    JS_FreeValue(ctx->ctx, global);
    if (set_rc < 0) { clear_exc(ctx->ctx); return -3; }
    return 0;
}
/* ABI v6 forwarders (QuickJS-NG JS_Aot* + tracked handles). */
typedef uint64_t (*JamAotEntryFn)(JamRequestCtx *req, uint64_t this_h, uint32_t argc, const uint64_t *argv_h, uint32_t capc, const uint64_t *caps_h);
static JAM_NO_SANITIZE_FUNCTION uint64_t call_aot_entry(JamAotEntryFn fn, JamRequestCtx *r, uint64_t th, uint32_t ac, const uint64_t *av, uint32_t cc, const uint64_t *cv) { return fn(r, th, ac, av, cc, cv); }
static JAM_NO_SANITIZE_FUNCTION void call_aot_resume(JamAsyncResumeFn fn, void *fr, uint32_t tag, uint64_t lo) { fn(fr, tag, lo, 0u); }
void jam_qjs_detach_awaits(JamQjsContext *ctx) { if (ctx && ctx->ctx) JS_AotAwaitDetachAll(ctx->ctx); }
static void aot_await_trampoline(JSContext *c, void *frame, void *rfn, int is_rej, JSValueConst val) {
    JamQjsContext *q = (JamQjsContext *)JS_GetContextOpaque(c);
    if (!q || !q->active_req || q->active_req->is_timeout || q->active_req->has_exception || req_is_timed_out(q->active_req) || !rfn || !frame) return;
    JamAsyncResumeFn fn = NULL; memcpy(&fn, &rfn, sizeof(fn));
    call_aot_resume(fn, frame, is_rej ? (JAM_ASYNC_TAG_JAMVAL | JAM_ASYNC_TAG_REJECTED) : JAM_ASYNC_TAG_JAMVAL, track_jsval(q, JS_DupValue(c, val)));
}
static void aot_materialize_exc(JamRequestCtx *req) {
    if (!req || !req->has_exception || req->exc_msg_ptr || !req->arena || !req->qjs_ctx || !req->qjs_ctx->ctx) return;
    JSContext *c = req->qjs_ctx->ctx; JSValue e = req->qjs_ctx->pending_aot_exc;
    if (JS_IsNull(e) || JS_IsUndefined(e)) return;
    size_t ml = 0; const char *ms = JS_ToCStringLen(c, &ml, e);
    if (ms) { uint8_t *cp = arena_dup_bytes(req->arena, (const uint8_t *)ms, ml); req->exc_msg_ptr = cp; req->exc_msg_len = cp ? ml : 0u; JS_FreeCString(c, ms); } else { clear_exc(c); }
}
static void aot_capture_exc(JamRequestCtx *req) {
    if (!req || !req->qjs_ctx || !req->qjs_ctx->ctx) return;
    JamQjsContext *q = req->qjs_ctx; JSValue e = JS_GetException(q->ctx);
    if ((!JS_IsNull(e) && !JS_IsUndefined(e)) || JS_IsUndefined(q->pending_aot_exc)) { JS_FreeValue(q->ctx, q->pending_aot_exc); q->pending_aot_exc = e; req->exc_msg_ptr = NULL; req->exc_msg_len = 0u; } else { JS_FreeValue(q->ctx, e); }
    req->has_exception = 1;
    jam_arena_dyn_mark_escape(req->arena);
}
static uint64_t aot_ret(JamRequestCtx *req, JSValue v) { if (JS_IsException(v)) { aot_capture_exc(req); return (uint64_t)JS_UNDEFINED; } return track_jsval(req->qjs_ctx, v); }
static inline JSAotIcSlot *aot_slot(JamRequestCtx *req, uint32_t id) { return (req->ic_table && id < req->ic_site_count) ? (JSAotIcSlot *)&req->ic_table[id] : NULL; }
static JSValueConst *aot_san_argv(JamQjsContext *q, uint32_t argc, const uint64_t *argv, JSValue *stk, JSValue **hp, int keep_cells) {
    *hp = NULL;
    if (!argc) return NULL;
    int bad = 0;
    for (uint32_t i = 0; i < argc; i++) {
        if (argv[i] == JAM_DEOPT_SENTINEL ||
            (is_jam_arena_val(argv[i]) && !(keep_cells && (uint32_t)(argv[i] >> 48) == JAM_TAG_ARENA_CELL))) {
            bad = 1;
            break;
        }
    }
    if (!bad) return (JSValueConst *)(uintptr_t)argv;
    JSValue *o = argc <= 8u ? stk : (*hp = (JSValue *)malloc((size_t)argc * sizeof(JSValue)));
    if (!o) return NULL;
    for (uint32_t i = 0; i < argc; i++) {
        o[i] = (argv[i] == JAM_DEOPT_SENTINEL) ? JS_UNDEFINED
            : (is_jam_arena_val(argv[i]) && !(keep_cells && (uint32_t)(argv[i] >> 48) == JAM_TAG_ARENA_CELL))
                ? lookup_jsval(q, argv[i])
            : (JSValue)argv[i];
    }
    return o;
}
void jam_qjs_clear_ic_table(JamQjsContext *ctx, JamIcSlot *table, uint32_t count) { if (ctx && ctx->ctx && table) JS_AotIcTableClear(ctx->ctx, (JSAotIcSlot *)table, count); }
int32_t jam_qjs_init_pgo_sites(JamQjsContext *ctx, uint32_t count) {
    if (!ctx || count > 65536u) return -1;
    free(ctx->pgo_sites);
    ctx->pgo_sites = count ? (JamPgoSite *)calloc((size_t)count, sizeof(JamPgoSite)) : NULL;
    ctx->pgo_site_count = ctx->pgo_sites ? count : 0u;
    if (ctx->active_req) sync_req_v8(ctx, ctx->active_req);
    return (!count || ctx->pgo_sites) ? 0 : -2;
}
uint32_t jam_qjs_pgo_site_count(const JamQjsContext *ctx) {
    return ctx ? ctx->pgo_site_count : 0u;
}
int32_t jam_qjs_pgo_get_site(const JamQjsContext *ctx, uint32_t idx, JamPgoSite *out) {
    if (!ctx || !ctx->pgo_sites || !out || idx >= ctx->pgo_site_count) return -1;
    *out = ctx->pgo_sites[idx];
    return 0;
}
uint64_t jam_qjs_bridge_aot_ic_get(JamRequestCtx *req, uint32_t site_id, uint64_t obj, const uint8_t *name, uint64_t name_len) {
    if (!req || !req->qjs_ctx || !req->qjs_ctx->ctx) return JAM_DEOPT_SENTINEL;
    uint32_t tag = (uint32_t)(obj >> 48);
    if (tag == JAM_TAG_ARENA_OBJ && name_len <= (uint64_t)UINT32_MAX && (name || name_len == 0u)) {
        int hit = 0;
        uint64_t v = arena_obj_get_direct(req, obj, name, (uint32_t)name_len, &hit);
        if (hit) return v;
    } else if (tag == JAM_TAG_ARENA_ARR && name && name_len == 6u && memcmp(name, "length", 6u) == 0) {
        const JamArenaArr *a = (const JamArenaArr *)jam_arena_val_ptr(obj);
        if (a && a->qjs_mat == 0u && a->len <= (uint32_t)INT32_MAX) return (uint64_t)JS_MKVAL(JS_TAG_INT, (int32_t)a->len);
    } else if (tag == JAM_TAG_ARENA_STR && name && name_len == 6u && memcmp(name, "length", 6u) == 0) {
        const JamArenaStr *s = (const JamArenaStr *)jam_arena_val_ptr(obj);
        if (s) return (uint64_t)JS_MKVAL(JS_TAG_INT, (int32_t)(s->utf16_flags & 0x7FFFFFFFu));
    }
    return aot_ret(req, JS_AotIcGetLen(req->qjs_ctx->ctx, aot_slot(req, site_id), lookup_jsval(req->qjs_ctx, obj), (const char *)name, (size_t)name_len));
}
int32_t jam_qjs_bridge_aot_ic_set(JamRequestCtx *req, uint32_t site_id, uint64_t obj, const uint8_t *name, uint64_t name_len, uint64_t val) {
    if (!req || !req->qjs_ctx || !req->qjs_ctx->ctx) return -1;
    if ((uint32_t)(obj >> 48) == JAM_TAG_ARENA_OBJ && name_len <= (uint64_t)UINT32_MAX && (name || name_len == 0u)) {
        int handled = 0;
        int32_t rc = arena_obj_set_direct(req, obj, name, (uint32_t)name_len, val, &handled);
        if (handled) return rc;
    }
    int r = JS_AotIcSetLen(req->qjs_ctx->ctx, aot_slot(req, site_id), lookup_jsval(req->qjs_ctx, obj), (const char *)name, (size_t)name_len, lookup_jsval(req->qjs_ctx, val));
    if (r < 0) aot_capture_exc(req);
    return r;
}
static uint64_t aot_call_extracted(JamRequestCtx *req, JSContext *c, JSValueConst callee, uint64_t this_val, uint32_t argc, const uint64_t *argv, int *handled) {
    _Static_assert(sizeof(JSValue) == sizeof(uint64_t), "LP64 JS_NAN_BOXING_64 required");
    void *fp = NULL; uint32_t cc = 0; const JSValue *cv = NULL;
    int ex = JS_AotClosureExtract(c, callee, aot_closure_trampoline, &fp, &cc, &cv);
    *handled = (ex != 0);
    if (ex < 0) { aot_capture_exc(req); return (uint64_t)JS_UNDEFINED; }
    if (ex > 0) { if (argc > 1024u) { JS_ThrowRangeError(c, "AOT argc > 1024"); aot_capture_exc(req); return (uint64_t)JS_UNDEFINED; } JamAotEntryFn afn = NULL; memcpy(&afn, &fp, sizeof(afn)); if (req_is_timed_out(req)) { if (req->api && req->api->throw_timeout) req->api->throw_timeout(req); return (uint64_t)JS_UNDEFINED; } uint64_t rv = call_aot_entry(afn, req, this_val, argc, argv, cc, (const uint64_t *)cv); if (req_is_timed_out(req) && req->api && req->api->throw_timeout) { req->api->throw_timeout(req); return (uint64_t)JS_UNDEFINED; } return rv; }
    return (uint64_t)JS_UNDEFINED;
}
uint64_t jam_qjs_bridge_aot_ic_call_method(JamRequestCtx *req, uint32_t site_id, uint64_t recv, const uint8_t *name, uint64_t name_len, uint32_t argc, const uint64_t *argv) {
    if (!req || !req->qjs_ctx || !req->qjs_ctx->ctx) return JAM_DEOPT_SENTINEL;
    if (argc && (!argv || argc > 65535u)) return JAM_DEOPT_SENTINEL;
    JSContext *c = req->qjs_ctx->ctx;
    if (req->proto_epoch_ptr && *req->proto_epoch_ptr == 1u && name) {
        if (!req->in_module_init && !req->has_exception && name_len == 5u && memcmp(name, "parse", 5u) == 0 && argc == 1u &&
            JS_IsObject(req->qjs_ctx->json_obj) && recv == (uint64_t)req->qjs_ctx->json_obj) {
            const uint8_t *src = NULL;
            size_t src_len = 0u;
            const char *cstr = NULL;
            if ((uint32_t)(argv[0] >> 48) == JAM_TAG_ARENA_STR) {
                const JamArenaStr *s = (const JamArenaStr *)jam_arena_val_ptr(argv[0]);
                if (s) { src = (const uint8_t *)(s + 1); src_len = (size_t)s->byte_len; }
            } else if (argv[0] != JAM_DEOPT_SENTINEL && JS_IsString((JSValue)argv[0])) {
                cstr = JS_ToCStringLen(c, &src_len, (JSValue)argv[0]);
                if (cstr) src = (const uint8_t *)cstr;
                else clear_exc(c);
            }
            if (src) {
                uint64_t pv = jam_web_aot_json_parse_arena((uint64_t)(uintptr_t)req, src, src_len);
                if (cstr) JS_FreeCString(c, cstr);
                if (pv != JAM_DEOPT_SENTINEL && !req->has_exception) return pv;
            }
        }
        if ((uint32_t)(recv >> 48) == JAM_TAG_ARENA_ARR) {
            const JamArenaArr *a = (const JamArenaArr *)jam_arena_val_ptr(recv);
            if (a && a->qjs_mat == 0u) {
                if (name_len == 5u && memcmp(name, "slice", 5u) == 0 && argc <= 2u) {
                    int args_ok = 1;
                    int64_t start = 0, end = INT64_MAX;
                    uint32_t iu = 0u;
                    if (argc >= 1u && argv[0] != (uint64_t)JS_UNDEFINED) {
                        if (jsval_to_nonneg_u32_idx(argv[0], &iu)) start = (int64_t)iu;
                        else if (JS_VALUE_GET_TAG((JSValue)argv[0]) == JS_TAG_INT) start = (int64_t)JS_VALUE_GET_INT((JSValue)argv[0]);
                        else args_ok = 0;
                    }
                    if (argc >= 2u && argv[1] != (uint64_t)JS_UNDEFINED) {
                        if (jsval_to_nonneg_u32_idx(argv[1], &iu)) end = (int64_t)iu;
                        else if (JS_VALUE_GET_TAG((JSValue)argv[1]) == JS_TAG_INT) end = (int64_t)JS_VALUE_GET_INT((JSValue)argv[1]);
                        else args_ok = 0;
                    }
                    if (args_ok) {
                        if (a->data && a->len > 0u && pin_arena_vals_in_slice(req, a->data, a->len) != 0) {
                            return JAM_DEOPT_SENTINEL;
                        }
                        uint64_t sv = jam_host_api_default()->arena_arr_slice(req, recv, start, end);
                        if (sv != 0u) return sv;
                    }
                } else if (name_len == 4u && memcmp(name, "push", 4u) == 0 && argc == 1u) {
                    uint32_t nlen = jam_host_api_default()->arena_arr_push(req, recv, argv[0]);
                    if (nlen != UINT32_MAX) return (uint64_t)JS_MKVAL(JS_TAG_INT, (int32_t)nlen);
                    if (req->has_exception) return JAM_DEOPT_SENTINEL;
                }
            }
        }
    }
    int has_arena_arg = 0;
    for (uint32_t i = 0u; i < argc; i++) {
        if (is_jam_arena_val(argv[i])) { has_arena_arg = 1; break; }
    }
    JSValueConst jrecv = lookup_jsval(req->qjs_ctx, recv);
    if (has_arena_arg && !JS_IsString(jrecv)) {
        JSValue fn0 = JS_AotIcGetLen(c, aot_slot(req, site_id), jrecv, (const char *)name, (size_t)name_len);
        if (JS_IsException(fn0)) { aot_capture_exc(req); return (uint64_t)JS_UNDEFINED; }
        int h = 0; uint64_t r = aot_call_extracted(req, c, fn0, recv, argc, argv, &h);
        if (h) { JS_FreeValue(c, fn0); return r; }
        JSValue sa[8], *hp = NULL;
        JSValueConst *ja = aot_san_argv(req->qjs_ctx, argc, argv, sa, &hp, 0);
        if (argc && !ja) { JS_FreeValue(c, fn0); return JAM_DEOPT_SENTINEL; }
        JSValue v = JS_AotCall(c, fn0, jrecv, (int)argc, ja);
        JS_FreeValue(c, fn0); free(hp); return aot_ret(req, v);
    }
    JSValue sa[8], *hp = NULL;
    JSValueConst *ja = aot_san_argv(req->qjs_ctx, argc, argv, sa, &hp, 0);
    if (argc && !ja) return JAM_DEOPT_SENTINEL;
    JSValue fast_res = JS_UNDEFINED, fn = JS_UNDEFINED;
    if (JS_AotIcCallMethodFastLen(c, aot_slot(req, site_id), jrecv, (const char *)name, (size_t)name_len, (int)argc, ja, &fast_res, &fn)) {
        free(hp);
        return aot_ret(req, fast_res);
    }
    if (JS_IsException(fn)) { free(hp); aot_capture_exc(req); return (uint64_t)JS_UNDEFINED; }
    int h = 0; uint64_t r = aot_call_extracted(req, c, fn, recv, argc, argv, &h);
    if (h) { JS_FreeValue(c, fn); free(hp); return r; }
    JSValue v = JS_AotCall(c, fn, jrecv, (int)argc, ja);
    JS_FreeValue(c, fn); free(hp); return aot_ret(req, v);
}
uint64_t jam_qjs_bridge_aot_obj_new(JamRequestCtx *req, uint32_t shape_id) {
    if (!req || !req->qjs_ctx || !req->qjs_ctx->ctx || !req->shape_table || shape_id >= req->shape_count) return JAM_DEOPT_SENTINEL;
    JSValue v = JS_AotObjectNew(req->qjs_ctx->ctx, (const JSAotShapeDesc *)&req->shape_table[shape_id]);
    req->cached_shapes = JS_AotCachedShapes(req->qjs_ctx->ctx, &req->cached_shape_count);
    return aot_ret(req, v);
}
uint64_t jam_qjs_bridge_aot_closure_new(JamRequestCtx *req, void *fn, void *env, int32_t arity) { if (!req || !req->qjs_ctx || !req->qjs_ctx->ctx) return JAM_DEOPT_SENTINEL; JSCClosure *cf = NULL; memcpy(&cf, &fn, sizeof(cf)); return aot_ret(req, JS_AotClosureNew(req->qjs_ctx->ctx, cf, env, arity, 0)); }
uint64_t jam_qjs_bridge_aot_jsval_dup(JamRequestCtx *req, uint64_t val) {
    if (!req || !req->qjs_ctx || !req->qjs_ctx->ctx || val == JAM_DEOPT_SENTINEL || !JS_VALUE_HAS_REF_COUNT((JSValue)val) || (((JSValue)val & 1ULL) != 0ULL)) return val;
    JamQjsContext *q = req->qjs_ctx; size_t prev = q->req_handle_count;
    uint64_t h = track_jsval(q, JS_DupValue(q->ctx, (JSValue)val));
    if (q->req_handle_count > prev) q->req_handles[q->req_handle_count - 1u] |= 1ULL;
    return h;
}
void jam_qjs_bridge_aot_jsval_free(JamRequestCtx *req, uint64_t val) {
    if (!req || !req->qjs_ctx || !req->qjs_ctx->ctx || val == JAM_DEOPT_SENTINEL || !JS_VALUE_HAS_REF_COUNT((JSValue)val) || (((JSValue)val & 1ULL) != 0ULL)) return;
    JamQjsContext *q = req->qjs_ctx;
    size_t n = q->req_handle_count;
    size_t lo = n > JAM_QJS_FREE_SCAN_WINDOW ? (n - JAM_QJS_FREE_SCAN_WINDOW) : 0u;
    JSValue target = (JSValue)val | 1ULL;
    for (size_t i = n; i > lo; ) {
        if (q->req_handles[--i] == target) {
            /* Never swap a handle from >= active mark down below the mark boundary. */
            if (q->req_handle_mark_hi > 0u && i < q->req_handle_mark_hi && n > q->req_handle_mark_hi) return;
            JSValue owned = q->req_handles[i] & ~1ULL;
            size_t last = --q->req_handle_count;
            q->req_handles[i] = q->req_handles[last];
            q->req_handles[last] = JS_UNDEFINED;
            if (q->req_handle_active > 0u) q->req_handle_active--;
            JS_FreeValue(q->ctx, owned);
            return;
        }
    }
}
uint64_t jam_qjs_bridge_aot_js_binop(JamRequestCtx *req, uint32_t op, uint64_t lhs, uint64_t rhs) {
    if (!req || !req->qjs_ctx || !req->qjs_ctx->ctx) return JAM_DEOPT_SENTINEL;
    if ((uint32_t)(lhs >> 48) == JAM_TAG_ARENA_STR && (uint32_t)(rhs >> 48) == JAM_TAG_ARENA_STR) {
        const JamHostApi *api = jam_host_api_default();
        if (op == 18u) return api->arena_str_eq(lhs, rhs) ? (uint64_t)JS_TRUE : (uint64_t)JS_FALSE;
        if (op == 19u) return api->arena_str_eq(lhs, rhs) ? (uint64_t)JS_FALSE : (uint64_t)JS_TRUE;
        if (op == 0u) {
            const JamArenaStr *la = (const JamArenaStr *)jam_arena_val_ptr(lhs);
            const JamArenaStr *lb = (const JamArenaStr *)jam_arena_val_ptr(rhs);
            if (la && lb) {
                uint64_t res = api->arena_str_concat(req, (const uint8_t *)(la + 1), la->byte_len, (const uint8_t *)(lb + 1), lb->byte_len);
                if (res != 0u) return res;
            }
        }
    }
    return aot_ret(req, JS_AotBinOp(req->qjs_ctx->ctx, op, lookup_jsval(req->qjs_ctx, lhs), lookup_jsval(req->qjs_ctx, rhs)));
}
uint64_t jam_qjs_bridge_aot_js_unop(JamRequestCtx *req, uint32_t op, uint64_t src) { return (!req || !req->qjs_ctx || !req->qjs_ctx->ctx) ? JAM_DEOPT_SENTINEL : aot_ret(req, JS_AotUnOp(req->qjs_ctx->ctx, op, lookup_jsval(req->qjs_ctx, src))); }
uint64_t jam_qjs_bridge_aot_js_call(JamRequestCtx *req, uint64_t callee, uint64_t this_val, uint32_t argc, const uint64_t *argv) {
    if (!req || !req->qjs_ctx || !req->qjs_ctx->ctx) return JAM_DEOPT_SENTINEL;
    JSContext *c = req->qjs_ctx->ctx; JSValue fn = JS_DupValue(c, lookup_jsval(req->qjs_ctx, callee)); int h = 0; uint64_t r = aot_call_extracted(req, c, fn, this_val, argc, argv, &h); if (h) { JS_FreeValue(c, fn); return r; }
    if (argc && (!argv || argc > 65535u)) { JS_FreeValue(c, fn); return JAM_DEOPT_SENTINEL; }
    JSValue sa[8], *hp = NULL; JSValueConst *ja = aot_san_argv(req->qjs_ctx, argc, argv, sa, &hp, 0); if (argc && !ja) { JS_FreeValue(c, fn); return JAM_DEOPT_SENTINEL; }
    JSValue v = JS_AotCall(c, fn, lookup_jsval(req->qjs_ctx, this_val), (int)argc, ja); JS_FreeValue(c, fn); free(hp); return aot_ret(req, v);
}
static JSValue test_aot_cc(JSContext *c, JSValueConst tv, int ac, JSValueConst *av, int m, void *e) { (void)tv; (void)m; int32_t x = 0, b = e ? *(const int32_t *)e : 0; if (ac > 0 && JS_ToInt32(c, &x, av[0]) < 0) return JS_EXCEPTION; return JS_NewInt32(c, b + x); }
uint64_t jam_qjs_test_aot_closure_new(JamRequestCtx *req, int32_t arity, int32_t *env) { void *fp = NULL; JSCClosure *cf = test_aot_cc; memcpy(&fp, &cf, sizeof(fp)); return jam_qjs_bridge_aot_closure_new(req, fp, env, arity); }
static JSValue aot_closure_trampoline(JSContext *c, JSValueConst tv, int ac, JSValueConst *av, int m, void *op) {
    (void)m; JamQjsContext *q = (JamQjsContext *)JS_GetContextOpaque(c); void *fp = JS_AotClosureFnPtr(op);
    if (!q || !q->active_req || !fp || ac < 0 || ac > 1024) return JS_UNDEFINED;
    uint32_t cc = JS_AotClosureCapCount(op); const JSValue *cv = JS_AotClosureCaps(op);
    JamAotEntryFn fn = NULL; memcpy(&fn, &fp, sizeof(fn));
    uint64_t rh = call_aot_entry(fn, q->active_req, (uint64_t)tv, (uint32_t)ac, (const uint64_t *)av, cc, (const uint64_t *)cv);
    if (req_is_timed_out(q->active_req)) { JS_FreeValue(c, q->pending_aot_exc); q->pending_aot_exc = JS_UNDEFINED; q->active_req->has_exception = 0; q->active_req->exc_msg_ptr = NULL; q->active_req->exc_msg_len = 0u; JSValue te = JS_NewInternalError(c, "JamTimeoutError: CPU timeout exceeded"); JS_SetUncatchableError(c, te); return JS_Throw(c, te); }
    if (q->active_req->has_exception) { JSValue e = JS_DupValue(c, q->pending_aot_exc); JS_FreeValue(c, q->pending_aot_exc); q->pending_aot_exc = JS_UNDEFINED; q->active_req->has_exception = 0; q->active_req->exc_msg_ptr = NULL; q->active_req->exc_msg_len = 0u; return JS_Throw(c, JS_IsUndefined(e) ? JS_NewError(c) : e); }
    return JS_DupValue(c, lookup_jsval(q, rh));
}
static int mod_cell_ensure(JamQjsContext *q, uint32_t idx) {
    if (idx < q->mod_cell_cap) return 0;
    static const char kCapMsg[] = "module cell table limit exceeded";
    static const char kOomMsg[] = "out of memory growing module cell table";
    if (idx >= JAM_QJS_MAX_MOD_CELLS) { set_req_oom_err(q, kCapMsg, sizeof(kCapMsg) - 1u); return -1; }
    size_t next_cap = q->mod_cell_cap ? (size_t)q->mod_cell_cap : 32u;
    while (next_cap <= (size_t)idx) next_cap *= 2u;
    if (next_cap > JAM_QJS_MAX_MOD_CELLS) next_cap = JAM_QJS_MAX_MOD_CELLS;
    if (next_cap > SIZE_MAX / sizeof(JSValue)) { set_req_oom_err(q, kOomMsg, sizeof(kOomMsg) - 1u); return -1; }
    size_t old_bytes = (size_t)q->mod_cell_cap * sizeof(JSValue);
    size_t next_bytes = next_cap * sizeof(JSValue);
    size_t delta = next_bytes - old_bytes;
    if (jam_qjs_over_limit(q->rt_wrap, delta)) { set_req_oom_err(q, kOomMsg, sizeof(kOomMsg) - 1u); return -1; }
    JSValue *grown = (JSValue *)realloc(q->mod_cell_vals, next_bytes);
    if (!grown) { set_req_oom_err(q, kOomMsg, sizeof(kOomMsg) - 1u); return -1; }
    if (q->rt_wrap) q->rt_wrap->mem_used_bytes += delta;
    for (size_t i = (size_t)q->mod_cell_cap; i < next_cap; i++) grown[i] = JS_UNDEFINED;
    q->mod_cell_vals = grown;
    q->mod_cell_cap = (uint32_t)next_cap;
    return 0;
}
static int track_init_cell(JamQjsContext *q, JSValueConst cell, JSValueConst init_val) {
    if (!q || !q->ctx || !JS_IsObject(cell)) return 0;
    if (q->init_cell_len >= JAM_QJS_MAX_MOD_CELLS) { q->init_track_err = 1u; return -1; }
    if (q->init_cell_len == q->init_cell_cap) {
        size_t ncap = q->init_cell_cap ? q->init_cell_cap * 2u : 16u;
        if (ncap > JAM_QJS_MAX_MOD_CELLS) ncap = JAM_QJS_MAX_MOD_CELLS;
        void *grown = realloc(q->init_cells, ncap * sizeof(*q->init_cells));
        if (!grown) { q->init_track_err = 1u; return -1; }
        q->init_cells = grown;
        q->init_cell_cap = ncap;
    }
    q->init_cells[q->init_cell_len].cell = JS_DupValue(q->ctx, cell);
    q->init_cells[q->init_cell_len].snap_val = JS_DupValue(q->ctx, init_val);
    q->init_cell_len++;
    return 0;
}

static int track_init_regexp(JamQjsContext *q, JSValueConst re) {
    if (!q || !q->ctx || !JS_IsRegExp(re)) return 0;
    if (q->init_regexp_len >= JAM_QJS_MAX_MOD_CELLS) { q->init_track_err = 1u; return -1; }
    if (q->init_regexp_len == q->init_regexp_cap) {
        size_t ncap = q->init_regexp_cap ? q->init_regexp_cap * 2u : 16u;
        if (ncap > JAM_QJS_MAX_MOD_CELLS) ncap = JAM_QJS_MAX_MOD_CELLS;
        JSValue *grown = (JSValue *)realloc(q->init_regexps, ncap * sizeof(JSValue));
        if (!grown) { q->init_track_err = 1u; return -1; }
        q->init_regexps = grown;
        q->init_regexp_cap = ncap;
    }
    q->init_regexps[q->init_regexp_len++] = JS_DupValue(q->ctx, re);
    return 0;
}

int32_t jam_qjs_snapshot_post_init(JamQjsContext *q) {
    if (!q || !q->ctx) return -1;
    if (q->init_track_err) return -1;
    JSContext *c = q->ctx;
    for (uint32_t i = 0u; i < q->mod_cell_snap_len; i++) JS_FreeValue(c, q->mod_cell_snap[i]);
    free(q->mod_cell_snap);
    q->mod_cell_snap = NULL;
    q->mod_cell_snap_len = 0u;
    q->post_init_snapped = 0u;
    if (q->mod_cell_len > 0u) {
        JSValue *snap = (JSValue *)malloc((size_t)q->mod_cell_len * sizeof(JSValue));
        if (!snap) return -1;
        for (uint32_t i = 0u; i < q->mod_cell_len; i++) snap[i] = JS_DupValue(c, q->mod_cell_vals[i]);
        q->mod_cell_snap = snap;
        q->mod_cell_snap_len = q->mod_cell_len;
    }
    for (size_t i = 0u; i < q->init_cell_len; i++) {
        JSValue cur = JS_AotRtOp(c, 27u, q->init_cells[i].cell, JS_UNDEFINED, 0, NULL);
        if (!JS_IsException(cur)) {
            JS_FreeValue(c, q->init_cells[i].snap_val);
            q->init_cells[i].snap_val = cur;
        } else {
            clear_exc(c);
        }
    }
    q->post_init_snapped = 1u;
    return 0;
}

void jam_qjs_restore_post_init(JamQjsContext *q) {
    if (!q || !q->ctx || !q->post_init_snapped) return;
    JSContext *c = q->ctx;
    int had_exc = JS_HasException(c);
    JSValue saved_exc = had_exc ? JS_GetException(c) : JS_UNDEFINED;
    for (uint32_t i = 0u; i < q->mod_cell_snap_len && i < q->mod_cell_len; i++) {
        if (q->mod_cell_vals[i] != q->mod_cell_snap[i]) {
            JSValue old = q->mod_cell_vals[i];
            q->mod_cell_vals[i] = JS_DupValue(c, q->mod_cell_snap[i]);
            JS_FreeValue(c, old);
        }
    }
    if (q->mod_cell_len > q->mod_cell_snap_len) {
        for (uint32_t i = q->mod_cell_snap_len; i < q->mod_cell_len; i++) {
            JSValue old = q->mod_cell_vals[i];
            q->mod_cell_vals[i] = JS_UNDEFINED;
            JS_FreeValue(c, old);
        }
        q->mod_cell_len = q->mod_cell_snap_len;
        if (q->active_req) q->active_req->mod_cell_len = q->mod_cell_len;
    }
    for (size_t i = 0u; i < q->init_cell_len; i++) {
        JSValue r = JS_AotRtOp(c, 28u, q->init_cells[i].cell, q->init_cells[i].snap_val, 0, NULL);
        if (JS_IsException(r)) clear_exc(c);
        JS_FreeValue(c, r);
    }
    for (size_t i = 0u; i < q->init_regexp_len; i++) {
        if (JS_SetPropertyStr(c, q->init_regexps[i], "lastIndex", JS_NewInt32(c, 0)) < 0) clear_exc(c);
    }
    if (had_exc) (void)JS_Throw(c, saved_exc);
}

uint64_t jam_qjs_bridge_aot_rt_op(JamRequestCtx *req, uint32_t op, uint64_t a0, uint64_t a1, uint32_t argc, const uint64_t *argv) {
    if (!req || !req->qjs_ctx || !req->qjs_ctx->ctx) return JAM_DEOPT_SENTINEL;
    JamQjsContext *q = req->qjs_ctx; JSContext *c = q->ctx;
    if (op == 16u) { jam_arena_dyn_mark_escape(req->arena); JS_FreeValue(c, q->pending_aot_exc); q->pending_aot_exc = JS_DupValue(c, lookup_jsval(q, a0)); req->exc_msg_ptr = NULL; req->exc_msg_len = 0u; req->has_exception = 1; return (uint64_t)JS_UNDEFINED; }
    if (op == 17u) { jam_arena_dyn_mark_escape(req->arena); JSValue e = q->pending_aot_exc; q->pending_aot_exc = JS_UNDEFINED; req->has_exception = 0; req->exc_msg_ptr = NULL; req->exc_msg_len = 0u; return track_jsval(q, e); }
    if (op == 18u) { uint32_t idx = (uint32_t)a0; return idx < q->mod_cell_len ? (uint64_t)q->mod_cell_vals[idx] : (uint64_t)JS_UNDEFINED; }
    if (op == 19u) {
        uint32_t idx = (uint32_t)a0;
        jam_arena_dyn_mark_escape_if_young(req->arena, a1);
        if (mod_cell_ensure(q, idx) != 0) return JAM_DEOPT_SENTINEL;
        if (req) req->mod_cell_vals = (uint64_t *)q->mod_cell_vals;
        JSValue nv = lookup_jsval(q, a1), old = q->mod_cell_vals[idx];
        if (old == nv) return a1;
        int keep_old = q->active_req && JS_VALUE_HAS_REF_COUNT(old);
        if (keep_old && ensure_mod_old_cap(q) != 0) return JAM_DEOPT_SENTINEL;
        q->mod_cell_vals[idx] = JS_DupValue(c, nv);
        if (idx >= q->mod_cell_len) q->mod_cell_len = idx + 1u;
        if (req) req->mod_cell_len = q->mod_cell_len;
        if (keep_old) {
            q->mod_old_handles[q->mod_old_count++] = old;
            q->req_handle_active++;
            if (q->req_handle_active > q->req_handle_peak) q->req_handle_peak = q->req_handle_active;
        } else {
            JS_FreeValue(c, old);
        }
        return a1;
    }
    if (op == 20u) { jam_arena_dyn_mark_escape_if_young(req->arena, a0); JS_FreeValue(c, q->entry_obj); q->entry_obj = JS_DupValue(c, lookup_jsval(q, a0)); return a0; }
    if (op == 36u) {
        if (q->req_handle_count > (size_t)UINT32_MAX || q->pin_handle_count > (size_t)UINT32_MAX) return 0xFFFFFFFFFFFFFFFFULL;
        if (q->req_handle_count > q->req_handle_mark_hi) q->req_handle_mark_hi = q->req_handle_count;
        uint64_t mk = ((uint64_t)q->pin_handle_count << 32) | (uint64_t)q->req_handle_count;
        if (a0 == 1ULL) {
            for (uint32_t k = q->mat_mark_depth; k > 0u; k--) {
                if (q->mat_marks[k - 1u].mark == a1) {
                    q->mat_marks[k - 1u].mark = mk;
                    q->mat_marks[k - 1u].mat_count = q->mat_handle_count;
                    q->mat_mark_depth = k;
                    return mk;
                }
            }
        }
        while (q->mat_mark_depth > 0u &&
               ((q->mat_marks[q->mat_mark_depth - 1u].mark & 0xFFFFFFFFULL) > q->req_handle_count ||
                (q->mat_marks[q->mat_mark_depth - 1u].mark >> 32) > q->pin_handle_count)) {
            q->mat_mark_depth--;
        }
        if (q->mat_mark_depth > 0u && q->mat_marks[q->mat_mark_depth - 1u].mark == mk) {
            if (q->mat_handle_count < q->mat_marks[q->mat_mark_depth - 1u].mat_count) {
                q->mat_marks[q->mat_mark_depth - 1u].mat_count = q->mat_handle_count;
            }
        } else if (q->mat_mark_depth < 64u) {
            q->mat_marks[q->mat_mark_depth].mark = mk;
            q->mat_marks[q->mat_mark_depth].mat_count = q->mat_handle_count;
            q->mat_mark_depth++;
        }
        return mk;
    }
    if (op == 37u) {
        if (!req->has_exception && a0 != 0xFFFFFFFFFFFFFFFFULL && a0 != 0xFFFFFFFFULL) {
            if (argc > 8u || (argc > 0u && !argv)) return (uint64_t)JS_UNDEFINED;
            size_t req_mark = (size_t)(a0 & 0xFFFFFFFFULL);
            size_t pin_mark = (size_t)(a0 >> 32);
            int do_pin_rw = (a1 == 1ULL && pin_mark < q->pin_handle_count);
            int do_req_rw = (req_mark < q->req_handle_count);
            JSValue keep[8];
            uint32_t nkeep = 0u;
            if (do_req_rw || do_pin_rw) {
                for (uint32_t k = 0u; k < argc; k++) {
                    if (is_jam_arena_val(argv[k])) continue;
                    JSValue kv = lookup_jsval(q, argv[k]);
                    if (JS_VALUE_HAS_REF_COUNT(kv)) {
                        keep[nkeep++] = JS_DupValue(c, kv);
                    }
                }
            }
            if (do_req_rw) {
                while (q->req_handle_count > req_mark) {
                    JSValue owned = q->req_handles[--q->req_handle_count] & ~1ULL;
                    q->req_handles[q->req_handle_count] = JS_UNDEFINED;
                    if (q->req_handle_active > 0u) q->req_handle_active--;
                    JS_FreeValue(c, owned);
                }
                if (req_mark < q->req_handle_mark_hi) q->req_handle_mark_hi = req_mark;
            } else if (req_mark < q->req_handle_mark_hi) {
                q->req_handle_mark_hi = req_mark;
            }
            if (do_pin_rw) {
                while (q->pin_handle_count > pin_mark) {
                    JSValue pinned = q->pin_handles[--q->pin_handle_count];
                    q->pin_handles[q->pin_handle_count] = JS_UNDEFINED;
                    JS_FreeValue(c, pinned);
                }
            }
            while (q->mat_mark_depth > 0u &&
                   ((q->mat_marks[q->mat_mark_depth - 1u].mark & 0xFFFFFFFFULL) > q->req_handle_count ||
                    (q->mat_marks[q->mat_mark_depth - 1u].mark >> 32) > q->pin_handle_count)) {
                q->mat_mark_depth--;
            }
            for (uint32_t k = q->mat_mark_depth; k > 0u; k--) {
                if (q->mat_marks[k - 1u].mark == a0) {
                    size_t mm = q->mat_marks[k - 1u].mat_count;
                    q->mat_mark_depth = k;
                    if (a1 == 1ULL && req->arena && mm < q->mat_handle_count) {
                        const void *const *ar_hdr = (const void *const *)req->arena;
                        uintptr_t acur = (uintptr_t)ar_hdr[0];
                        uintptr_t aend = (uintptr_t)ar_hdr[1];
                        if (acur <= aend) {
                            size_t w = mm;
                            for (size_t i = mm; i < q->mat_handle_count; i++) {
                                uintptr_t src = q->mat_handles[i].src;
                                if ((src >= acur && src < aend) ||
                                    (src != 0u && !jam_arena_is_live_ptr(req->arena, (const void *)src))) {
                                    JS_FreeValue(c, q->mat_handles[i].val);
                                    q->mat_handles[i].val = JS_UNDEFINED;
                                    q->mat_handles[i].src = 0u;
                                } else {
                                    q->mat_handles[w] = q->mat_handles[i];
                                    w++;
                                }
                            }
                            q->mat_handle_count = w;
                        }
                    }
                    break;
                }
            }
            for (uint32_t j = 0u; j < nkeep; j++) {
                if (ensure_req_handle_cap(q) != 0) {
                    for (uint32_t r = j; r < nkeep; r++) JS_FreeValue(c, keep[r]);
                    req->has_exception = 1;
                    return JAM_DEOPT_SENTINEL;
                }
                size_t idx = q->req_handle_count++;
                q->req_handles[idx] = keep[j];
                q->req_handle_active++;
                if (q->req_handle_active > q->req_handle_peak) q->req_handle_peak = q->req_handle_active;
            }
        }
        return (uint64_t)JS_UNDEFINED;
    }
    if (op == 38u) {
        JSValue v = (JSValue)a0;
        if (JS_VALUE_HAS_REF_COUNT(v) && (((uint64_t)v & 1ULL) == 0ULL)) {
            if (ensure_pin_handle_cap(q) != 0) {
                req->has_exception = 1;
                return JAM_DEOPT_SENTINEL;
            }
            JSValue dv = JS_DupValue(c, v);
            track_pin_jsval(q, dv);
            return (uint64_t)dv;
        }
        return a0;
    }
    if (op == 22u && is_jam_arena_val(a0)) {
        uint32_t tag = (uint32_t)(a0 >> 48);
        if (tag == JAM_TAG_ARENA_CELL) {
            const JamArenaCell *cell = (const JamArenaCell *)jam_arena_val_ptr(a0);
            if (!cell) return JAM_DEOPT_SENTINEL;
            if (!is_jam_arena_val(cell->val)) {
                a0 = cell->val;
            } else {
                tag = (uint32_t)(cell->val >> 48);
            }
        }
        if (is_jam_arena_val(a0)) {
            int32_t kind = (int32_t)a1;
            int ok = 0;
            switch (kind) {
            case 3: ok = (tag == JAM_TAG_ARENA_STR); break;
            case 6: ok = (tag == JAM_TAG_ARENA_CLO); break;
            case 7: ok = (tag == JAM_TAG_ARENA_ARR); break;
            case 8: ok = (tag != JAM_TAG_ARENA_STR); break;
            case 0: case 1: case 2: case 4: case 5: ok = 0; break;
            default: goto fallback_rtop;
            }
            return (uint64_t)JS_NewBool(c, ok);
        }
    }
fallback_rtop:
    if (op == 30u && (uint32_t)(a0 >> 48) == JAM_TAG_ARENA_OBJ) {
        const JamArenaObj *dst = (const JamArenaObj *)jam_arena_val_ptr(a0);
        if (dst && dst->qjs_mat == 0u) {
            if (a1 == (uint64_t)JS_NULL || a1 == (uint64_t)JS_UNDEFINED) return a0;
            if ((uint32_t)(a1 >> 48) == JAM_TAG_ARENA_OBJ) {
                const JamArenaObj *src = (const JamArenaObj *)jam_arena_val_ptr(a1);
                if (src && src->qjs_mat == 0u && src->prop_len <= src->prop_cap) {
                    if (src->prop_len == 0u) return a0;
                    if (src->keys_ptr && src->vals_ptr) {
                        if (pin_arena_vals_in_slice(req, src->vals_ptr, src->prop_len) != 0) return JAM_DEOPT_SENTINEL;
                        if (jam_web_aot_arena_obj_assign((uint64_t)(uintptr_t)req, a0, a1) == 0) return a0;
                        const JamHostApi *api = jam_host_api_default();
                        int ok = 1;
                        for (uint32_t i = 0u; i < src->prop_len; i++) {
                            const JamArenaPropKey *k = &src->keys_ptr[i];
                            if (api->arena_obj_set_str(req, a0, k->name_ptr, k->name_len, k->name_hash, src->vals_ptr[i]) != 0) { ok = 0; break; }
                        }
                        if (ok) return a0;
                        if (req->has_exception) return JAM_DEOPT_SENTINEL;
                        req->has_exception = 1;
                        return JAM_DEOPT_SENTINEL;
                    }
                }
            } else if (!is_jam_arena_val(a1) && JS_IsObject((JSValue)a1)) {
                JSPropertyEnum *tab = NULL;
                uint32_t plen = 0u;
                if (JS_GetOwnPropertyNames(c, &tab, &plen, (JSValue)a1, JS_GPN_STRING_MASK | JS_GPN_SYMBOL_MASK | JS_GPN_ENUM_ONLY) == 0) {
                    int has_sym = 0;
                    for (uint32_t i = 0u; i < plen; i++) {
                        JSValue kv = JS_AtomToValue(c, tab[i].atom);
                        if (JS_IsException(kv) || JS_IsSymbol(kv)) has_sym = 1;
                        if (JS_IsException(kv)) clear_exc(c);
                        else JS_FreeValue(c, kv);
                        if (has_sym) break;
                    }
                    if (!has_sym && plen == 0u) {
                        JS_FreePropertyEnum(c, tab, plen);
                        return a0;
                    }
                    if (!has_sym && plen <= 1048576u) {
                        /* Stage all property reads BEFORE mutating dst so getter exceptions
                         * never re-execute getters or partially mutate dst. */
                        JSValue spvals[16];
                        const char *skstrs[16];
                        size_t sklens[16];
                        JSValue *pvals = plen <= 16u ? spvals : (JSValue *)malloc((size_t)plen * sizeof(JSValue));
                        const char **kstrs = plen <= 16u ? skstrs : (const char **)malloc((size_t)plen * sizeof(const char *));
                        size_t *klens = plen <= 16u ? sklens : (size_t *)malloc((size_t)plen * sizeof(size_t));
                        if (pvals && kstrs && klens) {
                            uint32_t got = 0u;
                            int exc = 0;
                            int bad_key = 0;
                            for (uint32_t i = 0u; i < plen; i++) {
                                JSValue pv = JS_GetProperty(c, (JSValue)a1, tab[i].atom);
                                if (JS_IsException(pv)) { exc = 1; break; }
                                size_t clen = 0u;
                                const char *cs = JS_AtomToCStringLen(c, &clen, tab[i].atom);
                                if (!cs) { JS_FreeValue(c, pv); exc = 1; break; }
                                if (clen > (size_t)UINT32_MAX) {
                                    JS_FreeCString(c, cs);
                                    JS_FreeValue(c, pv);
                                    bad_key = 1;
                                    break;
                                }
                                pvals[got] = pv;
                                kstrs[got] = cs;
                                klens[got] = clen;
                                got++;
                            }
                            if (exc) {
                                for (uint32_t j = 0u; j < got; j++) {
                                    JS_FreeCString(c, kstrs[j]);
                                    JS_FreeValue(c, pvals[j]);
                                }
                                if (pvals != spvals) free(pvals);
                                if (kstrs != skstrs) free(kstrs);
                                if (klens != sklens) free(klens);
                                JS_FreePropertyEnum(c, tab, plen);
                                aot_capture_exc(req);
                                return (uint64_t)JS_UNDEFINED;
                            }
                            if (!bad_key) {
                                const JamHostApi *api = jam_host_api_default();
                                int ok = 1;
                                for (uint32_t i = 0u; i < got; i++) {
                                    int32_t rc = api->arena_obj_set_str(
                                        req, a0, (const uint8_t *)kstrs[i], (uint32_t)klens[i],
                                        jam_fnv1a_32((const uint8_t *)kstrs[i], klens[i]), (uint64_t)pvals[i]
                                    );
                                    if (rc != 0) { ok = 0; break; }
                                }
                                for (uint32_t j = 0u; j < got; j++) {
                                    JS_FreeCString(c, kstrs[j]);
                                    JS_FreeValue(c, pvals[j]);
                                }
                                if (pvals != spvals) free(pvals);
                                if (kstrs != skstrs) free(kstrs);
                                if (klens != sklens) free(klens);
                                JS_FreePropertyEnum(c, tab, plen);
                                if (ok) return a0;
                                req->has_exception = 1;
                                return JAM_DEOPT_SENTINEL;
                            }
                            for (uint32_t j = 0u; j < got; j++) {
                                JS_FreeCString(c, kstrs[j]);
                                JS_FreeValue(c, pvals[j]);
                            }
                        }
                        if (pvals != spvals) free(pvals);
                        if (kstrs != skstrs) free(kstrs);
                        if (klens != sklens) free(klens);
                    }
                    JS_FreePropertyEnum(c, tab, plen);
                } else {
                    aot_capture_exc(req);
                    return (uint64_t)JS_UNDEFINED;
                }
            }
        }
    }
    if (op == 3u && !req->in_module_init) {
        uint64_t arr = jam_host_api_default()->arena_arr_new(req, 4u);
        if (arr != 0u) return arr;
    }
    if (op == 31u && argc == 1u && argv && (uint32_t)(argv[0] >> 48) == JAM_TAG_ARENA_ARR) {
        const JamArenaArr *src = (const JamArenaArr *)jam_arena_val_ptr(argv[0]);
        if (src && src->qjs_mat == 0u && src->len <= src->cap && (src->data || src->len == 0u)) {
            int h = 0;
            uint64_t r = aot_call_extracted(req, c, lookup_jsval(q, a0), a1, src->len, src->data, &h);
            if (h) return r;
        }
    }
    if (op == 4u && (uint32_t)(a0 >> 48) == JAM_TAG_ARENA_ARR) {
        const JamArenaArr *a = (const JamArenaArr *)jam_arena_val_ptr(a0);
        if (a && a->qjs_mat == 0u) {
            uint32_t nlen = jam_host_api_default()->arena_arr_push(req, a0, a1);
            if (nlen != UINT32_MAX) return (uint64_t)JS_MKVAL(JS_TAG_INT, (int32_t)nlen);
            if (req->has_exception) return JAM_DEOPT_SENTINEL;
        }
    }
    if (op == 5u && (uint32_t)(a0 >> 48) == JAM_TAG_ARENA_ARR) {
        const JamArenaArr *dst = (const JamArenaArr *)jam_arena_val_ptr(a0);
        if (dst && dst->qjs_mat == 0u && (uint32_t)(a1 >> 48) == JAM_TAG_ARENA_ARR) {
            const JamArenaArr *src = (const JamArenaArr *)jam_arena_val_ptr(a1);
            if (src && dst != src && src->qjs_mat == 0u && src->len <= src->cap) {
                if (src->len == 0u) return (uint64_t)JS_MKVAL(JS_TAG_INT, (int32_t)dst->len);
                if (src->data) {
                    if (pin_arena_vals_in_slice(req, src->data, src->len) != 0) return JAM_DEOPT_SENTINEL;
                    uint32_t nlen = jam_web_aot_arena_arr_spread((uint64_t)(uintptr_t)req, a0, a1);
                    if (nlen != UINT32_MAX) return (uint64_t)JS_MKVAL(JS_TAG_INT, (int32_t)nlen);
                    const JamHostApi *api = jam_host_api_default();
                    uint32_t last = dst->len;
                    int ok = 1;
                    for (uint32_t i = 0u; i < src->len; i++) {
                        last = api->arena_arr_push(req, a0, src->data[i]);
                        if (last == UINT32_MAX) { ok = 0; break; }
                    }
                    if (ok) return (uint64_t)JS_MKVAL(JS_TAG_INT, (int32_t)last);
                    if (req->has_exception) return JAM_DEOPT_SENTINEL;
                    req->has_exception = 1;
                    return JAM_DEOPT_SENTINEL;
                }
            }
        } else if (dst && dst->qjs_mat == 0u && !is_jam_arena_val(a1) && req->proto_epoch_ptr && *req->proto_epoch_ptr == 1u
                   && !JS_IsProxy((JSValue)a1) && JS_GetClassID((JSValue)a1) == JAM_QJS_CLASS_ARRAY) {
            JSValue arr_proto = JS_GetClassProto(c, JAM_QJS_CLASS_ARRAY);
            JSValue src_proto = JS_GetPrototype(c, (JSValue)a1);
            int proto_ok = (JS_IsObject(arr_proto) && src_proto == arr_proto);
            JS_FreeValue(c, arr_proto);
            JS_FreeValue(c, src_proto);
            int own_iter = 1;
            if (proto_ok) {
                if (q->inbound_atoms[QJS_ATOM_SYM_ITER] == JS_ATOM_NULL) {
                    JSValue g = JS_GetGlobalObject(c);
                    JSValue sym_ctor = JS_GetPropertyStr(c, g, "Symbol");
                    JS_FreeValue(c, g);
                    JSValue it_sym = JS_IsObject(sym_ctor) ? JS_GetPropertyStr(c, sym_ctor, "iterator") : JS_UNDEFINED;
                    JS_FreeValue(c, sym_ctor);
                    if (JS_IsSymbol(it_sym)) {
                        q->inbound_atoms[QJS_ATOM_SYM_ITER] = JS_ValueToAtom(c, it_sym);
                        if (q->inbound_atoms[QJS_ATOM_SYM_ITER] == JS_ATOM_NULL) clear_exc(c);
                    } else {
                        clear_exc(c);
                    }
                    JS_FreeValue(c, it_sym);
                }
                if (q->inbound_atoms[QJS_ATOM_SYM_ITER] != JS_ATOM_NULL) {
                    own_iter = JS_GetOwnProperty(c, NULL, (JSValue)a1, q->inbound_atoms[QJS_ATOM_SYM_ITER]);
                }
            }
            if (proto_ok && own_iter == 0) {
                JSValue lv = JS_GetPropertyStr(c, (JSValue)a1, "length");
                uint32_t slen = 0u;
                int got_len = (JS_ToUint32(c, &slen, lv) == 0);
                JS_FreeValue(c, lv);
                if (!got_len) {
                    aot_capture_exc(req);
                    return (uint64_t)JS_UNDEFINED;
                }
                if (slen == 0u) return (uint64_t)JS_MKVAL(JS_TAG_INT, (int32_t)dst->len);
                if (slen <= 1048576u) {
                    /* Stage reads BEFORE mutating dst so getter exceptions never duplicate. */
                    JSValue sbuf[16];
                    JSValue *vals = slen <= 16u ? sbuf : (JSValue *)malloc((size_t)slen * sizeof(JSValue));
                    if (vals) {
                        uint32_t got = 0u;
                        int exc = 0;
                        for (uint32_t i = 0u; i < slen; i++) {
                            JSValue ev = JS_GetPropertyUint32(c, (JSValue)a1, i);
                            if (JS_IsException(ev)) { exc = 1; break; }
                            vals[got++] = ev;
                        }
                        if (exc) {
                            for (uint32_t j = 0u; j < got; j++) JS_FreeValue(c, vals[j]);
                            if (vals != sbuf) free(vals);
                            aot_capture_exc(req);
                            return (uint64_t)JS_UNDEFINED;
                        }
                        const JamHostApi *api = jam_host_api_default();
                        uint32_t last = dst->len;
                        int ok = 1;
                        for (uint32_t i = 0u; i < got; i++) {
                            last = api->arena_arr_push(req, a0, (uint64_t)vals[i]);
                            if (last == UINT32_MAX) { ok = 0; break; }
                        }
                        for (uint32_t j = 0u; j < got; j++) JS_FreeValue(c, vals[j]);
                        if (vals != sbuf) free(vals);
                        if (ok) return (uint64_t)JS_MKVAL(JS_TAG_INT, (int32_t)last);
                        req->has_exception = 1;
                        return JAM_DEOPT_SENTINEL;
                    }
                }
            } else if (own_iter < 0) {
                aot_capture_exc(req);
                return (uint64_t)JS_UNDEFINED;
            }
        }
    }
    if (op == 6u) {
        uint32_t tag = (uint32_t)(a0 >> 48);
        uint32_t idx = 0u;
        if (tag == JAM_TAG_ARENA_ARR && jsval_to_nonneg_u32_idx(a1, &idx)) {
            const JamArenaArr *a = (const JamArenaArr *)jam_arena_val_ptr(a0);
            if (a && a->qjs_mat == 0u) {
                return idx < a->len ? jam_host_api_default()->arena_arr_get(req, a0, idx) : (uint64_t)JS_UNDEFINED;
            }
        } else if (tag == JAM_TAG_ARENA_OBJ) {
            const uint8_t *kp = NULL; uint32_t kl = 0u; const char *cs = NULL;
            if (arena_extract_str_key(c, a1, &kp, &kl, &cs)) {
                int hit = 0;
                uint64_t v = arena_obj_get_direct(req, a0, kp, kl, &hit);
                if (cs) JS_FreeCString(c, cs);
                if (hit) return v;
            }
        }
    } else if (op == 7u) {
        uint64_t val = (argc > 0u && argv) ? argv[0] : (uint64_t)JS_UNDEFINED;
        uint32_t tag = (uint32_t)(a0 >> 48);
        uint32_t idx = 0u;
        if (tag == JAM_TAG_ARENA_ARR && jsval_to_nonneg_u32_idx(a1, &idx)) {
            const JamArenaArr *a = (const JamArenaArr *)jam_arena_val_ptr(a0);
            if (a && a->qjs_mat == 0u) {
                int32_t rc = jam_host_api_default()->arena_arr_set(req, a0, idx, val);
                if (rc == 0) return val;
                if (req->has_exception) return JAM_DEOPT_SENTINEL;
            }
        } else if (tag == JAM_TAG_ARENA_OBJ) {
            const uint8_t *kp = NULL; uint32_t kl = 0u; const char *cs = NULL;
            if (arena_extract_str_key(c, a1, &kp, &kl, &cs)) {
                int handled = 0;
                int32_t rc = arena_obj_set_direct(req, a0, kp, kl, val, &handled);
                if (cs) JS_FreeCString(c, cs);
                if (handled) return rc >= 0 ? val : JAM_DEOPT_SENTINEL;
            }
        }
    }
    if (argc && (!argv || argc > 65535u)) return JAM_DEOPT_SENTINEL;
    if (op == 28u) {
        jam_arena_dyn_mark_escape_if_young(req->arena, a1);
    } else if (op == 29u || op == 34u || op == 7u) {
        for (uint32_t i = 0u; i < argc; i++) {
            if ((uint32_t)(argv[i] >> 48) == JAM_TAG_ARENA_CELL) {
                jam_arena_dyn_mark_escape_if_young(req->arena, argv[i]);
            }
        }
    }
    JSValue sa[8], *hp = NULL; JSValueConst *ja = aot_san_argv(q, argc, argv, sa, &hp, (op == 29u || op == 34u || op == 7u)); if (argc && !ja) return JAM_DEOPT_SENTINEL;
    uint64_t out = 0u;
    if (op == 29u) {
        out = aot_ret(req, JS_AotClosureNewWithCaps(c, aot_closure_trampoline, (void *)(uintptr_t)a0, argc, ja, (int)(a1 & 0x3FFFFu)));
    } else if (op == 35u) {
        out = aot_ret(req, JS_AotAwaitAttach(c, lookup_jsval(q, a0), aot_await_trampoline, (void *)(uintptr_t)a1, (argc > 0 && argv) ? (void *)(uintptr_t)argv[0] : NULL));
    } else {
        JSValue rv = JS_AotRtOp(c, op, lookup_jsval(q, a0), (op == 22u) ? JS_NewInt32(c, (int32_t)a1) : lookup_jsval(q, a1), (int)argc, ja);
        if (req->in_module_init && !JS_IsException(rv) && JS_IsObject(rv)) {
            if (op == 26u) {
                if (track_init_cell(q, rv, lookup_jsval(q, a0)) != 0) q->init_track_err = 1u;
            } else if (op == 21u && JS_IsRegExp(rv)) {
                if (track_init_regexp(q, rv) != 0) q->init_track_err = 1u;
            }
        }
        out = aot_ret(req, rv);
    }
    free(hp);
    return out;
}
void jam_qjs_test_aot_cfg(JamRequestCtx *req, int32_t on, uint64_t *out4) { static const char *const kF[2] = {"a", "b"}; static const JamAotShapeDesc kS = {1, 2, 0, 0, kF, NULL, NULL}; if (!req) return; if (on == 1) { if (req->ic_table) jam_qjs_clear_ic_table(req->qjs_ctx, req->ic_table, req->ic_site_count); free(req->ic_table); req->ic_table = (JamIcSlot *)calloc(2, sizeof(JamIcSlot)); req->ic_site_count = req->ic_table ? 2u : 0u; req->shape_table = &kS; req->shape_count = 1u; } else if (on == 0) { if (req->ic_table) jam_qjs_clear_ic_table(req->qjs_ctx, req->ic_table, req->ic_site_count); free(req->ic_table); req->ic_table = NULL; req->ic_site_count = 0u; req->shape_table = NULL; req->shape_count = 0u; } if (out4 && req->ic_table) { out4[0] = (uint64_t)(uintptr_t)req->ic_table[0].shape; out4[1] = req->ic_table[0].prop_idx; out4[2] = req->ic_table[0].kind; out4[3] = req->ic_table[0].proto_epoch; } }
int32_t jam_qjs_test_copy_utf8(JamRequestCtx *req, uint64_t val, uint8_t *dst, size_t cap, size_t *out_len) { if (!req || !req->qjs_ctx || !out_len) return -1; size_t n = JS_CopyStringToUtf8Buf(lookup_jsval(req->qjs_ctx, val), dst, cap); if (n == (size_t)-1) return -1; *out_len = n; return 0; }
uint64_t jam_qjs_test_cached_shape(JamRequestCtx *req, uint32_t shape_id) { return (!req || !req->qjs_ctx || !req->qjs_ctx->ctx) ? 0u : (uint64_t)(uintptr_t)JS_AotGetCachedShape(req->qjs_ctx->ctx, shape_id); }
uint64_t jam_qjs_test_inbound_req(JamRequestCtx *req, int32_t with_hdr) { if (!req || !req->qjs_ctx || !req->qjs_ctx->ctx) return (uint64_t)JS_UNDEFINED; JamQjsContext *q = req->qjs_ctx; JSContext *c = q->ctx; init_inbound_atoms(q); JSValue h = with_hdr ? JS_NewArrayBufferCopy(c, (const uint8_t *)"h", 1u) : JS_UNDEFINED; return aot_ret(req, JS_AotNewInboundReq(c, JS_NULL, q->inbound_atoms[QJS_ATOM_URL], JS_NewString(c, "http://x/"), q->inbound_atoms[QJS_ATOM_METHOD], JS_NewString(c, "GET"), q->inbound_atoms[QJS_ATOM_BODY], JS_NewString(c, "ok"), with_hdr ? q->inbound_atoms[QJS_ATOM_CT] : JS_ATOM_NULL, h)); }
void jam_qjs_test_set_in_module_init(JamRequestCtx *req, int32_t flag) { if (req) req->in_module_init = flag ? 1u : 0u; }
uint64_t jam_qjs_test_lookup_jsval(JamRequestCtx *req, uint64_t handle) { return (!req || !req->qjs_ctx) ? (uint64_t)JS_UNDEFINED : (uint64_t)lookup_jsval(req->qjs_ctx, handle); }
void jam_qjs_test_track_init_regexp(JamRequestCtx *req, uint64_t handle) { if (req && req->qjs_ctx) (void)track_init_regexp(req->qjs_ctx, lookup_jsval(req->qjs_ctx, handle)); }
static uint64_t tag_arena_ptr(uint32_t tag, const void *p) { return ((uint64_t)tag << 48) | ((uint64_t)(uintptr_t)p & 0x0000FFFFFFFFFFFFULL); }
int32_t jam_qjs_test_arena_mat_roundtrip(JamRequestCtx *req) {
    if (!req || !req->qjs_ctx || !req->qjs_ctx->ctx || !req->arena) return 1;
    JamQjsContext *q = req->qjs_ctx;
    JSContext *c = q->ctx;
    JamArenaStr *s = (JamArenaStr *)jam_arena_alloc(req->arena, sizeof(JamArenaStr) + 6u, 8u);
    if (!s) return 2;
    s->byte_len = 5u; s->utf16_flags = 5u | (1u << 31); s->qjs_mat = 0u;
    memcpy((uint8_t *)(s + 1), "hello", 6u);
    uint64_t s_tag = tag_arena_ptr(JAM_TAG_ARENA_STR, s);
    JSValue js_s1 = lookup_jsval(q, s_tag);
    JSValue js_s2 = lookup_jsval(q, s_tag);
    if (js_s1 != js_s2 || !JS_IsString(js_s1)) return 3;
    const char *cs = JS_ToCString(c, js_s1);
    int ok_s = cs && strcmp(cs, "hello") == 0;
    if (cs) JS_FreeCString(c, cs);
    if (!ok_s) return 4;

    JamArenaCell *cell = (JamArenaCell *)jam_arena_alloc(req->arena, sizeof(JamArenaCell), 8u);
    if (!cell) return 5;
    cell->val = s_tag;
    if (lookup_jsval(q, tag_arena_ptr(JAM_TAG_ARENA_CELL, cell)) != js_s1) return 6;

    JamArenaObj *o = (JamArenaObj *)jam_arena_alloc(req->arena, sizeof(JamArenaObj), 8u);
    JamArenaArr *a = (JamArenaArr *)jam_arena_alloc(req->arena, sizeof(JamArenaArr), 8u);
    JamArenaPropKey *keys = (JamArenaPropKey *)jam_arena_alloc(req->arena, sizeof(JamArenaPropKey) * 3u, 8u);
    uint64_t *vals = (uint64_t *)jam_arena_alloc(req->arena, sizeof(uint64_t) * 3u, 8u);
    uint64_t *ad = (uint64_t *)jam_arena_alloc(req->arena, sizeof(uint64_t), 8u);
    if (!o || !a || !keys || !vals || !ad) return 7;
    uint64_t o_tag = tag_arena_ptr(JAM_TAG_ARENA_OBJ, o);
    uint64_t a_tag = tag_arena_ptr(JAM_TAG_ARENA_ARR, a);
    ad[0] = o_tag;
    a->data = ad; a->len = 1u; a->cap = 1u; a->qjs_mat = 0u;
    keys[0] = (JamArenaPropKey){ (const uint8_t *)"self", 4u, 0u };
    keys[1] = (JamArenaPropKey){ (const uint8_t *)"arr", 3u, 0u };
    keys[2] = (JamArenaPropKey){ (const uint8_t *)"msg", 3u, 0u };
    vals[0] = o_tag; vals[1] = a_tag; vals[2] = s_tag;
    *o = (JamArenaObj){ 0xFFFFFFFFu, 3u, 3u, 0u, 0u, 0u, keys, vals };

    JSValue js_o1 = lookup_jsval(q, o_tag);
    JSValue js_o2 = lookup_jsval(q, o_tag);
    if (js_o1 != js_o2 || !JS_IsObject(js_o1)) return 8;
    JSValue p_self = JS_GetPropertyStr(c, js_o1, "self");
    JSValue p_arr = JS_GetPropertyStr(c, js_o1, "arr");
    JSValue p_msg = JS_GetPropertyStr(c, js_o1, "msg");
    JSValue p_a0 = JS_GetPropertyUint32(c, p_arr, 0u);
    int ok = (p_self == js_o1) && (p_arr == lookup_jsval(q, a_tag)) && (p_a0 == js_o1) && (p_msg == js_s1);
    JS_FreeValue(c, p_self); JS_FreeValue(c, p_arr); JS_FreeValue(c, p_msg); JS_FreeValue(c, p_a0);
    if (!ok) return 9;

    JamArenaClo *cl = (JamArenaClo *)jam_arena_alloc(req->arena, sizeof(JamArenaClo) + sizeof(uint64_t), 8u);
    if (!cl) return 10;
    cl->fn_ptr = (void *)&jam_qjs_test_arena_mat_roundtrip;
    cl->cflags = 65536u | 1u; cl->cap_count = 1u; cl->qjs_mat = 0u;
    *((uint64_t *)(cl + 1)) = tag_arena_ptr(JAM_TAG_ARENA_CELL, cell);
    uint64_t cl_tag = tag_arena_ptr(JAM_TAG_ARENA_CLO, cl);
    JSValue js_c1 = lookup_jsval(q, cl_tag);
    JSValue js_c2 = lookup_jsval(q, cl_tag);
    if (js_c1 != js_c2 || !JS_IsFunction(c, js_c1) || !JS_IsConstructor(c, js_c1)) return 11;
    JSValue cl_len = JS_GetPropertyStr(c, js_c1, "length");
    int32_t cl_len_i = -1;
    int ok_cl_len = (JS_ToInt32(c, &cl_len_i, cl_len) == 0 && cl_len_i == 1);
    JS_FreeValue(c, cl_len);
    if (!ok_cl_len) return 11;
    void *ex_fn = NULL; uint32_t ex_cc = 0u; const JSValue *cl_caps = NULL;
    if (JS_AotClosureExtract(c, js_c1, aot_closure_trampoline, &ex_fn, &ex_cc, &cl_caps) != 1 ||
        ex_cc != 1u || !cl_caps || ((uint64_t)cl_caps[0] != tag_arena_ptr(JAM_TAG_ARENA_CELL, cell))) return 11;

    /* Verify mat_handles survives handle-scope pop (op 36u/37u). */
    uint64_t mark = jam_qjs_bridge_aot_rt_op(req, 36u, 0u, 0u, 0u, NULL);
    JSValue tmp = JS_NewObject(c);
    (void)track_jsval(q, tmp);
    (void)jam_qjs_bridge_aot_rt_op(req, 37u, mark, 0u, 0u, NULL);
    JSValue js_o3 = lookup_jsval(q, o_tag);
    if (js_o3 != js_o1) return 12;
    JSValue p_msg3 = JS_GetPropertyStr(c, js_o3, "msg");
    int ok_m3 = (p_msg3 == js_s1);
    JS_FreeValue(c, p_msg3);
    if (!ok_m3) return 12;

    /* Verify cyclic CLO -> obj -> CLO preserves === identity without hitting depth limit. */
    JamArenaObj *co = (JamArenaObj *)jam_arena_alloc(req->arena, sizeof(JamArenaObj), 8u);
    JamArenaPropKey *ck = (JamArenaPropKey *)jam_arena_alloc(req->arena, sizeof(JamArenaPropKey), 8u);
    uint64_t *cv = (uint64_t *)jam_arena_alloc(req->arena, sizeof(uint64_t), 8u);
    JamArenaClo *cc = (JamArenaClo *)jam_arena_alloc(req->arena, sizeof(JamArenaClo) + sizeof(uint64_t), 8u);
    if (!co || !ck || !cv || !cc) return 13;
    uint64_t co_tag = tag_arena_ptr(JAM_TAG_ARENA_OBJ, co);
    uint64_t cc_tag = tag_arena_ptr(JAM_TAG_ARENA_CLO, cc);
    *ck = (JamArenaPropKey){ (const uint8_t *)"fn", 2u, 0u };
    cv[0] = cc_tag;
    *co = (JamArenaObj){ 0xFFFFFFFFu, 1u, 1u, 0u, 0u, 0u, ck, cv };
    cc->fn_ptr = (void *)&jam_qjs_test_arena_mat_roundtrip;
    cc->cflags = 2u; cc->cap_count = 1u; cc->qjs_mat = 0u;
    *((uint64_t *)(cc + 1)) = co_tag;
    JSValue js_cc = lookup_jsval(q, cc_tag);
    JSValue js_co = lookup_jsval(q, co_tag);
    JSValue got_fn = JS_GetPropertyStr(c, js_co, "fn");
    int ok_cyc = (got_fn == js_cc) && JS_IsFunction(c, js_cc) && !JS_IsConstructor(c, js_cc);
    JS_FreeValue(c, got_fn);
    if (!ok_cyc) return 14;
    JSValue cc_len = JS_GetPropertyStr(c, js_cc, "length");
    int32_t cc_len_i = -1;
    int ok_cc_len = (JS_ToInt32(c, &cc_len_i, cc_len) == 0 && cc_len_i == 2);
    JS_FreeValue(c, cc_len);
    if (!ok_cc_len) return 14;
    void *env_op = JS_GetOpaque(js_cc, 16);
    if (!env_op) return 15;
    /* Verify aot_san_argv materializes JamArenaStr arg cleanly. */
    JSValue sa[8], *hp = NULL;
    uint64_t raw_argv[1] = { s_tag };
    JSValueConst *san = aot_san_argv(q, 1u, raw_argv, sa, &hp, 0);
    int ok_san = san && (san[0] == js_s1);
    free(hp);
    if (!ok_san) return 16;

    /* Verify len > cap / prop_len > prop_cap guards return JS_UNDEFINED. */
    JamArenaArr *bad_a = (JamArenaArr *)jam_arena_alloc(req->arena, sizeof(JamArenaArr), 8u);
    JamArenaObj *bad_o = (JamArenaObj *)jam_arena_alloc(req->arena, sizeof(JamArenaObj), 8u);
    if (!bad_a || !bad_o) return 17;
    *bad_a = (JamArenaArr){ ad, 2u, 1u, 0u };
    *bad_o = (JamArenaObj){ 0xFFFFFFFFu, 2u, 1u, 0u, 0u, 0u, keys, vals };
    if (!JS_IsUndefined(lookup_jsval(q, tag_arena_ptr(JAM_TAG_ARENA_ARR, bad_a)))) return 18;
    if (!JS_IsUndefined(lookup_jsval(q, tag_arena_ptr(JAM_TAG_ARENA_OBJ, bad_o)))) return 19;
    return 0;
}

int32_t jam_qjs_test_arena_host_api_and_bridges(JamRequestCtx *req) {
    if (!req || !req->qjs_ctx || !req->qjs_ctx->ctx || !req->arena) return 1;
    JamQjsContext *q = req->qjs_ctx;
    JSContext *c = q->ctx;
    const JamHostApi *api = jam_host_api_default();
    if (!api) return 2;

    /* 1. Verify class_proto_ptr matches Uint8Array.prototype (24) & Float64Array.prototype (33). */
    if (!req->class_proto_ptr) return 3;
    const JSValue *cproto = (const JSValue *)req->class_proto_ptr;
    JSValue u8p = JS_Eval(c, "Uint8Array.prototype", 20u, "<t:u8p>", JS_EVAL_TYPE_GLOBAL);
    JSValue f64p = JS_Eval(c, "Float64Array.prototype", 22u, "<t:f64p>", JS_EVAL_TYPE_GLOBAL);
    int ok_proto = !JS_IsException(u8p) && !JS_IsException(f64p) && (cproto[24] == u8p) && (cproto[33] == f64p);
    JS_FreeValue(c, u8p);
    JS_FreeValue(c, f64p);
    if (!ok_proto) { clear_exc(c); return 4; }

    /* 2. Chunk-growth retry through HostApi wrappers on a tiny initial arena (4096B). */
    JamArena *tiny = jam_arena_create(4096u, 1024u * 1024u);
    if (!tiny) return 5;
    JamRequestCtx *treq = jam_qjs_test_req_new(tiny, q);
    if (!treq) { jam_arena_destroy(tiny); return 6; }
    uint8_t big_buf[5000];
    memset(big_buf, 'A', sizeof(big_buf));
    uint64_t big_s = api->arena_str_new(treq, big_buf, (uint32_t)sizeof(big_buf));
    if ((uint32_t)(big_s >> 48) != JAM_TAG_ARENA_STR || jam_arena_oom(tiny)) { jam_qjs_test_req_free(treq); jam_arena_destroy(tiny); return 7; }
    uint64_t cat_s = api->arena_str_concat(treq, big_buf, 3000u, big_buf, 3000u);
    if ((uint32_t)(cat_s >> 48) != JAM_TAG_ARENA_STR || ((const JamArenaStr *)jam_arena_val_ptr(cat_s))->byte_len != 6000u || jam_arena_oom(tiny)) { jam_qjs_test_req_free(treq); jam_arena_destroy(tiny); return 8; }
    uint64_t sl_s = api->arena_str_slice(treq, cat_s, 0, 5000);
    if ((uint32_t)(sl_s >> 48) != JAM_TAG_ARENA_STR || ((const JamArenaStr *)jam_arena_val_ptr(sl_s))->byte_len != 5000u) { jam_qjs_test_req_free(treq); jam_arena_destroy(tiny); return 9; }
    uint64_t sl_emp = api->arena_str_slice(treq, cat_s, 10, 5);
    if ((uint32_t)(sl_emp >> 48) != JAM_TAG_ARENA_STR || ((const JamArenaStr *)jam_arena_val_ptr(sl_emp))->byte_len != 0u) { jam_qjs_test_req_free(treq); jam_arena_destroy(tiny); return 10; }
    uint64_t t_obj = api->arena_obj_new(treq, 0xFFFFFFFFu, 200u, 0u, 0u);
    if ((uint32_t)(t_obj >> 48) != JAM_TAG_ARENA_OBJ) { jam_qjs_test_req_free(treq); jam_arena_destroy(tiny); return 11; }
    for (uint32_t i = 0u; i < 210u; i++) {
        uint8_t kbuf[16];
        int kn = snprintf((char *)kbuf, sizeof(kbuf), "k%u", i);
        if (kn <= 0) { jam_qjs_test_req_free(treq); jam_arena_destroy(tiny); return 12; }
        uint32_t kh = jam_fnv1a_32(kbuf, (size_t)kn);
        if (api->arena_obj_set_str(treq, t_obj, kbuf, (uint32_t)kn, kh, (uint64_t)JS_MKVAL(JS_TAG_INT, (int32_t)i)) != 0) {
            jam_qjs_test_req_free(treq); jam_arena_destroy(tiny); return 13;
        }
    }
    uint64_t t_arr = api->arena_arr_new(treq, 600u);
    if ((uint32_t)(t_arr >> 48) != JAM_TAG_ARENA_ARR) { jam_qjs_test_req_free(treq); jam_arena_destroy(tiny); return 14; }
    for (uint32_t i = 0u; i < 610u; i++) {
        if (api->arena_arr_push(treq, t_arr, (uint64_t)JS_MKVAL(JS_TAG_INT, (int32_t)i)) != i + 1u) {
            jam_qjs_test_req_free(treq); jam_arena_destroy(tiny); return 15;
        }
    }
    if (api->arena_arr_set(treq, t_arr, 1500u, (uint64_t)JS_MKVAL(JS_TAG_INT, 999)) != 0) {
        jam_qjs_test_req_free(treq); jam_arena_destroy(tiny); return 16;
    }
    uint64_t t_slice = api->arena_arr_slice(treq, t_arr, 1499, 1501);
    if ((uint32_t)(t_slice >> 48) != JAM_TAG_ARENA_ARR || api->arena_arr_get(treq, t_slice, 1u) != (uint64_t)JS_MKVAL(JS_TAG_INT, 999)) {
        jam_qjs_test_req_free(treq); jam_arena_destroy(tiny); return 17;
    }
    if (api->arena_arr_pop(treq, t_slice) != (uint64_t)JS_MKVAL(JS_TAG_INT, 999)) {
        jam_qjs_test_req_free(treq); jam_arena_destroy(tiny); return 18;
    }
    if (jam_arena_oom(tiny)) { jam_qjs_test_req_free(treq); jam_arena_destroy(tiny); return 19; }
    jam_qjs_test_req_free(treq);
    jam_arena_destroy(tiny);
    /* Restore active_req back to `req` after temporary test req. */
    jam_qjs_set_active_req(q, req);

    /* 3. Direct non-materializing IC & rt_op 6u/7u ops when qjs_mat == 0. */
    uint64_t o = api->arena_obj_new(req, 0xFFFFFFFFu, 0u, 0u, 0u);
    uint64_t a = api->arena_arr_new(req, 0u);
    const uint8_t s_ab[] = "a\xF0\x9F\x98\x80" "b"; /* "a😀b" = 6 UTF-8 bytes, 4 UTF-16 units */
    uint64_t s_u16 = api->arena_str_new(req, s_ab, 6u);
    uint64_t s_hi = api->arena_str_new(req, (const uint8_t *)"hello", 5u);
    uint64_t s_hi2 = api->arena_str_new(req, (const uint8_t *)"hello", 5u);
    uint64_t s_wo = api->arena_str_new(req, (const uint8_t *)"world", 5u);
    JamArenaObj *op = (JamArenaObj *)jam_arena_val_ptr(o);
    JamArenaArr *ap = (JamArenaArr *)jam_arena_val_ptr(a);
    JamArenaStr *sp = (JamArenaStr *)jam_arena_val_ptr(s_u16);
    if (!op || !ap || !sp) return 20;

    if (jam_qjs_bridge_aot_ic_set(req, 0u, o, (const uint8_t *)"foo", 3u, (uint64_t)JS_MKVAL(JS_TAG_INT, 77)) < 0) return 21;
    if (jam_qjs_bridge_aot_ic_set(req, 0u, o, (const uint8_t *)"u", 1u, (uint64_t)JS_UNDEFINED) < 0) return 22;
    if (jam_qjs_bridge_aot_ic_get(req, 0u, o, (const uint8_t *)"foo", 3u) != (uint64_t)JS_MKVAL(JS_TAG_INT, 77)) return 23;
    if (jam_qjs_bridge_aot_ic_get(req, 0u, o, (const uint8_t *)"u", 1u) != (uint64_t)JS_UNDEFINED) return 24;
    if (op->qjs_mat != 0u) return 25;

    if (jam_qjs_bridge_aot_ic_get(req, 0u, s_u16, (const uint8_t *)"length", 6u) != (uint64_t)JS_MKVAL(JS_TAG_INT, 4)) return 26;
    if (sp->qjs_mat != 0u) return 27;

    uint64_t idx0 = (uint64_t)JS_MKVAL(JS_TAG_INT, 0);
    uint64_t v42 = (uint64_t)JS_MKVAL(JS_TAG_INT, 42);
    if (jam_qjs_bridge_aot_rt_op(req, 7u, a, idx0, 1u, &v42) != v42) return 28;
    if (jam_qjs_bridge_aot_rt_op(req, 6u, a, idx0, 0u, NULL) != v42) return 29;
    if (jam_qjs_bridge_aot_ic_get(req, 0u, a, (const uint8_t *)"length", 6u) != (uint64_t)JS_MKVAL(JS_TAG_INT, 1)) return 30;
    if (ap->qjs_mat != 0u) return 31;

    uint64_t k_bar = api->arena_str_new(req, (const uint8_t *)"bar", 3u);
    uint64_t v99 = (uint64_t)JS_MKVAL(JS_TAG_INT, 99);
    if (jam_qjs_bridge_aot_rt_op(req, 7u, o, k_bar, 1u, &v99) != v99) return 32;
    if (jam_qjs_bridge_aot_rt_op(req, 6u, o, k_bar, 0u, NULL) != v99) return 33;
    if (op->qjs_mat != 0u) return 34;

    /* Verify val_to_str, ===, !==, + on JamArenaStr without materializing. */
    const uint8_t *vp = NULL; uint64_t vl = 0u;
    jam_qjs_bridge_val_to_str(req, s_hi, &vp, &vl);
    if (vp != (const uint8_t *)((const JamArenaStr *)jam_arena_val_ptr(s_hi) + 1) || vl != 5u) return 35;
    if (jam_qjs_bridge_aot_js_binop(req, 18u, s_hi, s_hi2) != (uint64_t)JS_TRUE) return 36;
    if (jam_qjs_bridge_aot_js_binop(req, 18u, s_hi, s_wo) != (uint64_t)JS_FALSE) return 37;
    if (jam_qjs_bridge_aot_js_binop(req, 19u, s_hi, s_wo) != (uint64_t)JS_TRUE) return 38;
    uint64_t joined = jam_qjs_bridge_aot_js_binop(req, 0u, s_hi, s_wo);
    if ((uint32_t)(joined >> 48) != JAM_TAG_ARENA_STR) return 39;
    jam_qjs_bridge_val_to_str(req, joined, &vp, &vl);
    if (vl != 10u || memcmp(vp, "helloworld", 10u) != 0) return 40;
    if (((const JamArenaStr *)jam_arena_val_ptr(s_hi))->qjs_mat != 0u || ((const JamArenaStr *)jam_arena_val_ptr(joined))->qjs_mat != 0u) return 41;

    /* 4. Pinning QuickJS RC values stored into JamArenaObj/Arr survives op 37u pop. */
    uint64_t mark = jam_qjs_bridge_aot_rt_op(req, 36u, 0u, 0u, 0u, NULL);
    JSValue rc_obj = JS_NewObject(c);
    (void)JS_SetPropertyStr(c, rc_obj, "secret", JS_NewInt32(c, 42));
    uint64_t rc_obj_h = track_jsval(q, rc_obj);
    JSValue rc_str = JS_NewString(c, "pinned_rc_str_value_long_enough");
    uint64_t rc_str_h = track_jsval(q, rc_str);
    if (jam_qjs_bridge_aot_ic_set(req, 0u, o, (const uint8_t *)"rc", 2u, rc_obj_h) < 0) return 42;
    if (jam_qjs_bridge_aot_ic_set(req, 0u, o, (const uint8_t *)"rc2", 3u, rc_obj_h) < 0) return 43;
    if (jam_qjs_bridge_aot_rt_op(req, 7u, a, idx0, 1u, &rc_str_h) != rc_str_h) return 44;
    if (api->arena_arr_push(req, a, rc_obj_h) != 2u) return 45;
    (void)jam_qjs_bridge_aot_rt_op(req, 37u, mark, 0u, 0u, NULL);
    if (op->qjs_mat != 0u || ap->qjs_mat != 0u) return 46;
    uint64_t got_rc_obj = jam_qjs_bridge_aot_ic_get(req, 0u, o, (const uint8_t *)"rc", 2u);
    uint64_t got_rc_str = jam_qjs_bridge_aot_rt_op(req, 6u, a, idx0, 0u, NULL);
    uint64_t got_rc_obj2 = jam_qjs_bridge_aot_rt_op(req, 6u, a, (uint64_t)JS_MKVAL(JS_TAG_INT, 1), 0u, NULL);
    JSValue sec_v = JS_GetPropertyStr(c, (JSValue)got_rc_obj, "secret");
    int32_t sec_i = -1;
    int ok_rc = (JS_ToInt32(c, &sec_i, sec_v) == 0 && sec_i == 42) && (got_rc_obj2 == got_rc_obj);
    JS_FreeValue(c, sec_v);
    const char *cs = JS_ToCString(c, (JSValue)got_rc_str);
    ok_rc = ok_rc && cs && strcmp(cs, "pinned_rc_str_value_long_enough") == 0;
    if (cs) JS_FreeCString(c, cs);
    if (!ok_rc) return 47;

    /* Prototype fallback (toString) triggers materialization cleanly and preserves coherence. */
    uint64_t ts_fn = jam_qjs_bridge_aot_ic_get(req, 0u, o, (const uint8_t *)"toString", 8u);
    if (!JS_IsFunction(c, (JSValue)ts_fn) || op->qjs_mat == 0u) return 48;

    /* 5. Coherence once materialized (qjs_mat != 0). */
    JSValue js_o = (JSValue)op->qjs_mat;
    if (jam_qjs_bridge_aot_ic_set(req, 0u, o, (const uint8_t *)"foo", 3u, (uint64_t)JS_MKVAL(JS_TAG_INT, 123)) < 0) return 49;
    JSValue jfoo = JS_GetPropertyStr(c, js_o, "foo");
    int32_t jfoo_i = -1;
    int ok_c1 = (JS_ToInt32(c, &jfoo_i, jfoo) == 0 && jfoo_i == 123);
    JS_FreeValue(c, jfoo);
    if (!ok_c1) return 50;
    (void)JS_SetPropertyStr(c, js_o, "foo", JS_NewInt32(c, 456));
    if (jam_qjs_bridge_aot_ic_get(req, 0u, o, (const uint8_t *)"foo", 3u) != (uint64_t)JS_MKVAL(JS_TAG_INT, 456)) return 51;

    JSValue js_a = lookup_jsval(q, a);
    if (ap->qjs_mat == 0u) return 52;
    uint64_t v789 = (uint64_t)JS_MKVAL(JS_TAG_INT, 789);
    if (jam_qjs_bridge_aot_rt_op(req, 7u, a, idx0, 1u, &v789) != v789) return 53;
    JSValue ja0 = JS_GetPropertyUint32(c, js_a, 0u);
    int32_t ja0_i = -1;
    int ok_c2 = (JS_ToInt32(c, &ja0_i, ja0) == 0 && ja0_i == 789);
    JS_FreeValue(c, ja0);
    if (!ok_c2) return 54;
    (void)JS_SetPropertyUint32(c, js_a, 5u, JS_NewInt32(c, 555));
    if (jam_qjs_bridge_aot_ic_get(req, 0u, a, (const uint8_t *)"length", 6u) != (uint64_t)JS_MKVAL(JS_TAG_INT, 6)) return 55;
    if (jam_qjs_bridge_aot_rt_op(req, 6u, a, (uint64_t)JS_MKVAL(JS_TAG_INT, 5), 0u, NULL) != (uint64_t)JS_MKVAL(JS_TAG_INT, 555)) return 56;

    /* __proto__ write on unmaterialized JamArenaObj falls through cleanly. */
    uint64_t o2 = api->arena_obj_new(req, 0xFFFFFFFFu, 0u, 0u, 0u);
    uint64_t proto_o = api->arena_obj_new(req, 0xFFFFFFFFu, 0u, 0u, 0u);
    (void)jam_qjs_bridge_aot_ic_set(req, 0u, proto_o, (const uint8_t *)"inh", 3u, (uint64_t)JS_MKVAL(JS_TAG_INT, 88));
    if (jam_qjs_bridge_aot_ic_set(req, 0u, o2, (const uint8_t *)"__proto__", 9u, proto_o) < 0) return 57;
    if (jam_qjs_bridge_aot_ic_get(req, 0u, o2, (const uint8_t *)"inh", 3u) != (uint64_t)JS_MKVAL(JS_TAG_INT, 88)) return 58;

    /* 6. proto_val pinning survives op 37u pop, and "" key survives materialization. */
    uint64_t pmark = jam_qjs_bridge_aot_rt_op(req, 36u, 0u, 0u, 0u, NULL);
    JSValue rc_proto = JS_NewObject(c);
    (void)JS_SetPropertyStr(c, rc_proto, "pv", JS_NewInt32(c, 321));
    uint64_t rc_proto_h = track_jsval(q, rc_proto);
    uint64_t o_proto = api->arena_obj_new(req, 0xFFFFFFFFu, 0u, 0u, rc_proto_h);
    (void)jam_qjs_bridge_aot_rt_op(req, 37u, pmark, 0u, 0u, NULL);
    if (jam_qjs_bridge_aot_ic_get(req, 0u, o_proto, (const uint8_t *)"pv", 2u) != (uint64_t)JS_MKVAL(JS_TAG_INT, 321)) return 59;

    uint64_t o_empty = api->arena_obj_new(req, 0xFFFFFFFFu, 0u, 0u, 0u);
    if (jam_qjs_bridge_aot_ic_set(req, 0u, o_empty, (const uint8_t *)"", 0u, (uint64_t)JS_MKVAL(JS_TAG_INT, 654)) < 0) return 60;
    JSValue js_empty = lookup_jsval(q, o_empty);
    JSValue j_ev = JS_GetPropertyStr(c, js_empty, "");
    int32_t j_evi = -1;
    int ok_ev = (JS_ToInt32(c, &j_evi, j_ev) == 0 && j_evi == 654);
    JS_FreeValue(c, j_ev);
    if (!ok_ev) return 61;

    return 0;
}
