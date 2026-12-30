#include "web_qjs_internal.h"

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/*
 * WHATWG Streams Standard (ReadableStream, WritableStream, TransformStream,
 * ByteLengthQueuingStrategy, CountQueuingStrategy, BYOB readers/controllers,
 * tee, pipeTo, pipeThrough, async iteration, ReadableStream.from).
 *
 * Strict C11, zero embedded JS source strings, complete gc_mark/finalizer
 * coverage across every stream/reader/controller/request/iterator class.
 */

/* ---- Constants & State Enums ---- */

#define RS_STATE_READABLE 0
#define RS_STATE_CLOSED   1
#define RS_STATE_ERRORED  2

#define WS_STATE_WRITABLE 0
#define WS_STATE_ERRORING 1
#define WS_STATE_CLOSED   2
#define WS_STATE_ERRORED  3

#define REQ_KIND_WRITE 0
#define REQ_KIND_CLOSE 1

/* Must stay in lockstep with `packages/web/src/web_streams.blood`. */
#define RS_OP_NEW            0u
#define RS_OP_LOCK_DEFAULT   1u
#define RS_OP_LOCK_BYOB      2u
#define RS_OP_RELEASE_LOCK   3u
#define RS_OP_START_COMPLETE 4u
#define RS_OP_SHOULD_PULL    5u
#define RS_OP_START_PULL     6u
#define RS_OP_FINISH_PULL    7u
#define RS_OP_ENQUEUE        8u
#define RS_OP_READ           9u
#define RS_OP_BYOB_READ      10u
#define RS_OP_CLOSE          11u
#define RS_OP_DRAIN_EMPTY    12u
#define RS_OP_ERROR          13u
#define RS_OP_CANCEL         14u
#define RS_OP_FULFILL_READ   15u
#define RS_OP_FULFILL_BYOB   16u

#define RS_ACT_CHANGED       1
#define RS_ACT_CLOSED_NOW    2
#define RS_ACT_NEED_PULL     4
#define RS_ACT_PULL_AGAIN    8

#define WS_OP_NEW              0u
#define WS_OP_LOCK             1u
#define WS_OP_RELEASE_LOCK     2u
#define WS_OP_START_COMPLETE   3u
#define WS_OP_WRITE            4u
#define WS_OP_START_WRITE      5u
#define WS_OP_FINISH_WRITE_OK  6u
#define WS_OP_FINISH_WRITE_ERR 7u
#define WS_OP_CLOSE            8u
#define WS_OP_START_CLOSE      9u
#define WS_OP_FINISH_CLOSE_OK  10u
#define WS_OP_FINISH_CLOSE_ERR 11u
#define WS_OP_CONTROLLER_ERROR 12u
#define WS_OP_ABORT            13u
#define WS_OP_ABORT_SETTLED    14u
#define WS_OP_UPDATE_BP        15u

#define WS_ACT_ENTERED_ERRORING      1
#define WS_ACT_FINISHED_ERRORING     2
#define WS_ACT_BP_CHANGED_ON         4
#define WS_ACT_BP_CHANGED_OFF        8
#define WS_ACT_RUN_ABORT_ALGO        32
#define WS_ACT_RESOLVE_PENDING_ABORT 64
#define WS_ACT_CLOSED_NOW            128

#define PIPE_OP_NEW             0u
#define PIPE_OP_SHUTDOWN_ACTION 1u
#define PIPE_OP_FINALIZE        2u

#define PIPE_ACT_NONE             0
#define PIPE_ACT_ABORT_DEST       1
#define PIPE_ACT_CLOSE_DEST       2
#define PIPE_ACT_CANCEL_SOURCE    3
#define PIPE_ACT_ABORT_AND_CANCEL 4
#define PIPE_ACT_RELEASE_LOCKS    5

static inline int32_t rs_sm_call(uint64_t *bits, uint32_t op, uint32_t flags) {
    return jam_web_rs_sm_step(bits, 1u, op, flags);
}
static inline int32_t ws_sm_call(uint64_t *bits, uint32_t op, uint32_t flags) {
    return jam_web_ws_sm_step(bits, 1u, op, flags);
}
static inline int32_t pipe_sm_call(uint64_t *bits, uint32_t op, uint32_t flags) {
    return jam_web_pipe_sm_step(bits, 1u, op, flags);
}

/* ---- Forward-declared C structs ---- */

typedef struct QValItem {
    JSValue val;
    double size;
} QValItem;

typedef struct QValQueue {
    QValItem *items;
    size_t head;
    size_t len;
    size_t cap;
    double total_size;
} QValQueue;

typedef struct ByteItem {
    uint8_t *buf;
    size_t len;
} ByteItem;

typedef struct ByteQueue {
    ByteItem *items;
    size_t head;
    size_t len;
    size_t cap;
    size_t total_bytes;
} ByteQueue;

typedef struct PromCap {
    JSValue promise;
    JSValue resolve;
    JSValue reject;
} PromCap;

typedef struct PromCapQueue {
    PromCap *items;
    size_t head;
    size_t len;
    size_t cap;
} PromCapQueue;

typedef struct PullIntoDesc {
    uint8_t *buf;
    size_t buf_len;
    size_t byte_offset;
    size_t byte_length;
    size_t bytes_filled;
    size_t element_size;
    size_t min_fill;
    int view_kind; /* -1 = DataView, else JSTypedArrayEnum */
    int reader_type; /* 0 = none, 1 = default, 2 = byob */
} PullIntoDesc;

typedef struct WsWriteReq {
    int kind; /* REQ_KIND_WRITE or REQ_KIND_CLOSE */
    JSValue chunk;
    double size;
    PromCap cap;
} WsWriteReq;

typedef struct JsReadableStream {
    uint64_t sm_bits;
    JSValue stored_error;
    JSValue controller;
    JSValue reader;
} JsReadableStream;

static inline int rs_phase(const JsReadableStream *rs) { return (int)(rs->sm_bits & 3u); }
static inline bool rs_is_byte(const JsReadableStream *rs) { return ((rs->sm_bits >> 5) & 1u) != 0u; }
static inline bool rs_close_req(const JsReadableStream *rs) { return ((rs->sm_bits >> 9) & 1u) != 0u; }

typedef struct JsRsDefaultReader {
    JSValue stream;
    PromCap closed;
    PromCapQueue reqs;
} JsRsDefaultReader;

typedef struct JsRsByobReader {
    JSValue stream;
    PromCap closed;
    PromCapQueue reqs;
} JsRsByobReader;

typedef struct JsRsDefaultCtrl {
    JSValue stream;
    QValQueue queue;
    double hwm;
    JSValue size_algo;
    JSValue pull_algo;
    JSValue cancel_algo;
    JSValue underlying_src;
    uint8_t algorithms_cleared;
} JsRsDefaultCtrl;

typedef struct JsRsByteCtrl {
    JSValue stream;
    ByteQueue queue;
    PullIntoDesc *pending_pull_intos;
    size_t ppi_head;
    size_t ppi_len;
    size_t ppi_cap;
    double hwm;
    size_t auto_alloc_size;
    JSValue pull_algo;
    JSValue cancel_algo;
    JSValue underlying_src;
    JSValue byob_request;
    uint8_t has_auto_alloc;
} JsRsByteCtrl;

typedef struct JsRsByobRequest {
    JSValue controller;
    JSValue view;
} JsRsByobRequest;

typedef struct JsRsAsyncIter {
    JSValue reader;
    uint8_t prevent_cancel;
    uint8_t finished;
} JsRsAsyncIter;

typedef struct JsWritableStream {
    uint64_t sm_bits;
    JSValue stored_error;
    JSValue controller;
    JSValue writer;
    JSValue in_flight_write_chunk;
    double in_flight_write_size;
    PromCap in_flight_write;
    PromCap in_flight_close;
    PromCap close_req;
    PromCap pending_abort_cap;
    JSValue pending_abort_reason;
    WsWriteReq *write_reqs;
    size_t wr_head;
    size_t wr_len;
    size_t wr_cap;
} JsWritableStream;

static inline int ws_phase(const JsWritableStream *ws) { return (int)(ws->sm_bits & 3u); }
static inline bool ws_has_bp(const JsWritableStream *ws) { return ((ws->sm_bits >> 4) & 1u) != 0u; }
static inline bool ws_has_ifw(const JsWritableStream *ws) { return ((ws->sm_bits >> 5) & 1u) != 0u; }
static inline bool ws_has_ifc(const JsWritableStream *ws) { return ((ws->sm_bits >> 6) & 1u) != 0u; }
static inline bool ws_has_close_req(const JsWritableStream *ws) { return ((ws->sm_bits >> 7) & 1u) != 0u; }
static inline bool ws_has_abort(const JsWritableStream *ws) { return ((ws->sm_bits >> 8) & 1u) != 0u; }
static inline bool ws_started(const JsWritableStream *ws) { return ((ws->sm_bits >> 3) & 1u) != 0u; }

typedef struct JsWsDefaultWriter {
    JSValue stream;
    PromCap ready;
    PromCap closed;
} JsWsDefaultWriter;

typedef struct JsWsDefaultCtrl {
    JSValue stream;
    JSValue signal;
    JSValue write_algo;
    JSValue close_algo;
    JSValue abort_algo;
    JSValue size_algo;
    JSValue underlying_sink;
    double hwm;
    double queue_total_size;
} JsWsDefaultCtrl;

typedef struct JsTransformStream {
    JSValue readable;
    JSValue writable;
    JSValue controller;
    PromCap start_cap;
    uint8_t backpressure;
    JSValue backpressure_change_prom;
    JSValue backpressure_change_res;
    JSValue backpressure_change_rej;
} JsTransformStream;

typedef struct JsTsDefaultCtrl {
    JSValue stream;
    JSValue transform_algo;
    JSValue flush_algo;
    JSValue cancel_algo;
    JSValue transformer;
} JsTsDefaultCtrl;

typedef struct JsQueuingStrategy {
    double hwm;
} JsQueuingStrategy;

/* ---- PromiseCap & Value Helpers ---- */

static void prom_cap_init_undef(PromCap *c) {
    c->promise = JS_UNDEFINED;
    c->resolve = JS_UNDEFINED;
    c->reject = JS_UNDEFINED;
}

static void prom_cap_mark(JSRuntime *rt, const PromCap *c, JS_MarkFunc *mf) {
    JS_MarkValue(rt, c->promise, mf);
    JS_MarkValue(rt, c->resolve, mf);
    JS_MarkValue(rt, c->reject, mf);
}

static void prom_cap_free_rt(JSRuntime *rt, PromCap *c) {
    JS_FreeValueRT(rt, c->promise);
    JS_FreeValueRT(rt, c->resolve);
    JS_FreeValueRT(rt, c->reject);
    prom_cap_init_undef(c);
}

static void prom_cap_free(JSContext *ctx, PromCap *c) {
    JS_FreeValue(ctx, c->promise);
    JS_FreeValue(ctx, c->resolve);
    JS_FreeValue(ctx, c->reject);
    prom_cap_init_undef(c);
}

static bool prom_cap_new(JSContext *ctx, PromCap *out) {
    JSValue fns[2] = { JS_UNDEFINED, JS_UNDEFINED };
    JSValue p = JS_NewPromiseCapability(ctx, fns);
    if (JS_IsException(p)) {
        prom_cap_init_undef(out);
        return false;
    }
    out->promise = p;
    out->resolve = fns[0];
    out->reject = fns[1];
    return true;
}

static void prom_call_settle(JSContext *ctx, JSValueConst fn, JSValueConst arg) {
    if (!JS_IsFunction(ctx, fn)) return;
    JSValue argv[1] = { arg };
    JSValue rv = JS_Call(ctx, fn, JS_UNDEFINED, 1, argv);
    if (JS_IsException(rv)) JS_FreeValue(ctx, JS_GetException(ctx));
    else JS_FreeValue(ctx, rv);
}

static JSValue noop_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)ctx; (void)this_val; (void)argc; (void)argv;
    return JS_UNDEFINED;
}

static void stream_promise_mark_handled(JSContext *ctx, JSValueConst prom) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !JS_IsPromise(prom) || !JS_IsFunction(ctx, wc->promise_then)) return;
    JSValue nf = JS_NewCFunction(ctx, noop_fn, "", 0);
    if (JS_IsException(nf)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return;
    }
    JSValue args[2] = { JS_UNDEFINED, nf };
    JSValue rv = JS_Call(ctx, wc->promise_then, prom, 2, args);
    JS_FreeValue(ctx, nf);
    if (JS_IsException(rv)) JS_FreeValue(ctx, JS_GetException(ctx));
    else JS_FreeValue(ctx, rv);
}

static JSValue stream_promise_resolved(JSContext *ctx, JSValueConst val) {
    PromCap c;
    if (!prom_cap_new(ctx, &c)) return JS_EXCEPTION;
    prom_call_settle(ctx, c.resolve, val);
    JSValue p = c.promise;
    JS_FreeValue(ctx, c.resolve);
    JS_FreeValue(ctx, c.reject);
    return p;
}

static JSValue stream_promise_rejected(JSContext *ctx, JSValueConst err) {
    PromCap c;
    if (!prom_cap_new(ctx, &c)) return JS_EXCEPTION;
    prom_call_settle(ctx, c.reject, err);
    JSValue p = c.promise;
    JS_FreeValue(ctx, c.resolve);
    JS_FreeValue(ctx, c.reject);
    return p;
}

static JSValue stream_promise_then(JSContext *ctx, JSValueConst prom, JSValueConst on_ok, JSValueConst on_err) {
    if (JS_IsException(prom)) return JS_EXCEPTION;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !JS_IsFunction(ctx, wc->promise_then)) return JS_ThrowInternalError(ctx, "Promise.prototype.then missing");
    JSValue args[2] = { on_ok, on_err };
    JSValue rv = JS_Call(ctx, wc->promise_then, prom, 2, args);
    return rv;
}

static JSValue chain_promise_then(
    JSContext *ctx, JSValueConst prom,
    JSCFunctionData *ok_cb, int ok_len,
    JSCFunctionData *err_cb, int err_len,
    int data_len, JSValue *data
) {
    if (JS_IsException(prom)) return JS_EXCEPTION;
    JSValue ok_fn = ok_cb ? JS_NewCFunctionData2(ctx, ok_cb, "", ok_len, 0, data_len, data) : JS_UNDEFINED;
    JSValue err_fn = err_cb ? JS_NewCFunctionData2(ctx, err_cb, "", err_len, 0, data_len, data) : JS_UNDEFINED;
    if (JS_IsException(ok_fn) || JS_IsException(err_fn)) {
        JS_FreeValue(ctx, ok_fn);
        JS_FreeValue(ctx, err_fn);
        return JS_EXCEPTION;
    }
    JSValue ch = stream_promise_then(ctx, prom, ok_fn, err_fn);
    JS_FreeValue(ctx, ok_fn);
    JS_FreeValue(ctx, err_fn);
    return ch;
}

static void chain_promise_then_discard(
    JSContext *ctx, JSValueConst prom,
    JSCFunctionData *ok_cb, int ok_len,
    JSCFunctionData *err_cb, int err_len,
    int data_len, JSValue *data
) {
    JSValue ch = chain_promise_then(ctx, prom, ok_cb, ok_len, err_cb, err_len, data_len, data);
    if (JS_IsException(ch)) JS_FreeValue(ctx, JS_GetException(ctx));
    else JS_FreeValue(ctx, ch);
}

static bool promq_push(JSContext *ctx, PromCapQueue *q, const PromCap *cap) {
    if (q->len == q->cap) {
        size_t ncap = q->cap == 0u ? 4u : q->cap * 2u;
        PromCap *nr = (PromCap *)js_malloc(ctx, ncap * sizeof(PromCap));
        if (!nr) { JS_ThrowOutOfMemory(ctx); return false; }
        for (size_t i = 0; i < q->len; i++) {
            nr[i] = q->items[(q->head + i) % q->cap];
        }
        js_free(ctx, q->items);
        q->items = nr;
        q->head = 0u;
        q->cap = ncap;
    }
    size_t idx = (q->head + q->len) % q->cap;
    q->items[idx] = *cap;
    q->len++;
    return true;
}

static PromCap promq_pop(PromCapQueue *q) {
    PromCap c = q->items[q->head];
    q->head = (q->head + 1u) % q->cap;
    q->len--;
    return c;
}

static void promq_reject_all(JSContext *ctx, PromCapQueue *q, JSValueConst err) {
    while (q->len > 0u) {
        PromCap req = promq_pop(q);
        prom_call_settle(ctx, req.reject, err);
        prom_cap_free(ctx, &req);
    }
}

static void promq_mark(JSRuntime *rt, const PromCapQueue *q, JS_MarkFunc *mf) {
    for (size_t i = 0; i < q->len; i++) {
        prom_cap_mark(rt, &q->items[(q->head + i) % q->cap], mf);
    }
}

static void promq_free_rt(JSRuntime *rt, PromCapQueue *q) {
    for (size_t i = 0; i < q->len; i++) {
        prom_cap_free_rt(rt, &q->items[(q->head + i) % q->cap]);
    }
    js_free_rt(rt, q->items);
    q->items = NULL;
    q->head = 0u;
    q->len = 0u;
    q->cap = 0u;
}

static bool get_prop_bool(JSContext *ctx, JSValueConst obj, const char *prop, bool *out) {
    *out = false;
    JSValue v = JS_GetPropertyStr(ctx, obj, prop);
    if (JS_IsException(v)) return false;
    int b = JS_ToBool(ctx, v);
    JS_FreeValue(ctx, v);
    if (b < 0) return false;
    *out = (b != 0);
    return true;
}

static JSValue make_err_kind(JSContext *ctx, int idx, const char *msg) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    JSValue ctor = (wc && idx >= 0 && idx < 8) ? wc->err_ctors[idx] : JS_UNDEFINED;
    if (JS_IsConstructor(ctx, ctor)) {
        JSValue ms = JS_NewString(ctx, msg ? msg : "");
        JSValue err = JS_CallConstructor(ctx, ctor, 1, &ms);
        JS_FreeValue(ctx, ms);
        if (!JS_IsException(err)) return err;
        JS_FreeValue(ctx, JS_GetException(ctx));
    }
    return JS_NewError(ctx);
}

static JSValue make_type_error(JSContext *ctx, const char *msg) {
    return make_err_kind(ctx, 5, msg);
}

static JSValue reject_type_err(JSContext *ctx, const char *msg) {
    JSValue te = make_type_error(ctx, msg);
    JSValue p = stream_promise_rejected(ctx, te);
    JS_FreeValue(ctx, te);
    return p;
}

static JSValue make_range_error(JSContext *ctx, const char *msg) {
    return make_err_kind(ctx, 2, msg);
}

static JSValue stream_promise_call(JSContext *ctx, JSValueConst fn, JSValueConst this_val, int argc, JSValueConst *argv) {
    JSValue rv = JS_Call(ctx, fn, this_val, argc, argv);
    if (JS_IsException(rv)) {
        JSValue exc = JS_GetException(ctx);
        JSValue rej = stream_promise_rejected(ctx, exc);
        JS_FreeValue(ctx, exc);
        return rej;
    }
    JSValue p = stream_promise_resolved(ctx, rv);
    JS_FreeValue(ctx, rv);
    return p;
}

static JSValue make_read_result(JSContext *ctx, JSValueConst value, bool done) {
    JSValue o = JS_NewObject(ctx);
    if (JS_IsException(o)) return JS_EXCEPTION;
    if (JS_DefinePropertyValueStr(ctx, o, "value", JS_DupValue(ctx, value), JS_PROP_C_W_E) < 0 ||
        JS_DefinePropertyValueStr(ctx, o, "done", JS_NewBool(ctx, done ? 1 : 0), JS_PROP_C_W_E) < 0) {
        JS_FreeValue(ctx, o);
        return JS_EXCEPTION;
    }
    return o;
}

static bool extract_dict_prop(JSContext *ctx, JSValueConst obj, const char *name, JSValue *out) {
    *out = JS_UNDEFINED;
    if (JS_IsUndefined(obj) || JS_IsNull(obj)) return true;
    JSValue v = JS_GetPropertyStr(ctx, obj, name);
    if (JS_IsException(v)) return false;
    *out = v;
    return true;
}

static bool extract_method_opt(JSContext *ctx, JSValueConst obj, const char *name, JSValue *out) {
    *out = JS_UNDEFINED;
    JSValue v = JS_UNDEFINED;
    if (!extract_dict_prop(ctx, obj, name, &v)) return false;
    if (JS_IsUndefined(v)) return true;
    if (!JS_IsFunction(ctx, v)) {
        JS_FreeValue(ctx, v);
        JS_ThrowTypeError(ctx, "%s is not a function", name);
        return false;
    }
    *out = v;
    return true;
}

static bool extract_hwm(JSContext *ctx, JSValueConst strategy, double default_hwm, double *out_hwm) {
    *out_hwm = default_hwm;
    if (JS_IsUndefined(strategy) || JS_IsNull(strategy)) return true;
    JSValue hv = JS_GetPropertyStr(ctx, strategy, "highWaterMark");
    if (JS_IsException(hv)) return false;
    if (JS_IsUndefined(hv)) return true;
    double d = 0.0;
    int rc = JS_ToFloat64(ctx, &d, hv);
    JS_FreeValue(ctx, hv);
    if (rc != 0) return false;
    if (jam_web_stream_validate_hwm(d) != WEB_RC_OK) {
        JS_ThrowRangeError(ctx, "Invalid highWaterMark");
        return false;
    }
    *out_hwm = d;
    return true;
}

static bool extract_size_algo(JSContext *ctx, JSValueConst strategy, JSValue *out_fn) {
    return extract_method_opt(ctx, strategy, "size", out_fn);
}

static bool invoke_size_algo(JSContext *ctx, JSValueConst size_fn, JSValueConst chunk, double *out_size) {
    if (JS_IsUndefined(size_fn)) {
        *out_size = 1.0;
        return true;
    }
    JSValue argv[1] = { chunk };
    JSValue rv = JS_Call(ctx, size_fn, JS_UNDEFINED, 1, argv);
    if (JS_IsException(rv)) return false;
    double d = 0.0;
    int rc = JS_ToFloat64(ctx, &d, rv);
    JS_FreeValue(ctx, rv);
    if (rc != 0) return false;
    if (jam_web_stream_validate_chunk_size(d) != WEB_RC_OK) {
        JS_ThrowRangeError(ctx, "Invalid chunk size");
        return false;
    }
    *out_size = d;
    return true;
}

static bool qval_push(JSContext *ctx, QValQueue *q, JSValueConst val, double size) {
    if (q->len == q->cap) {
        size_t ncap = q->cap == 0u ? 8u : q->cap * 2u;
        QValItem *ni = (QValItem *)js_malloc(ctx, ncap * sizeof(QValItem));
        if (!ni) {
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        for (size_t i = 0; i < q->len; i++) {
            ni[i] = q->items[(q->head + i) % q->cap];
        }
        js_free(ctx, q->items);
        q->items = ni;
        q->head = 0u;
        q->cap = ncap;
    }
    size_t idx = (q->head + q->len) % q->cap;
    q->items[idx].val = JS_DupValue(ctx, val);
    q->items[idx].size = size;
    q->len++;
    q->total_size += size;
    return true;
}

static JSValue qval_pop(QValQueue *q) {
    JSValue v = q->items[q->head].val;
    double sz = q->items[q->head].size;
    q->head = (q->head + 1u) % q->cap;
    q->len--;
    q->total_size -= sz;
    if (q->total_size < 0.0) q->total_size = 0.0;
    return v;
}

static void qval_reset(JSContext *ctx, QValQueue *q) {
    for (size_t i = 0; i < q->len; i++) {
        JS_FreeValue(ctx, q->items[(q->head + i) % q->cap].val);
    }
    js_free(ctx, q->items);
    q->items = NULL;
    q->head = 0u;
    q->len = 0u;
    q->cap = 0u;
    q->total_size = 0.0;
}

static void qval_mark(JSRuntime *rt, const QValQueue *q, JS_MarkFunc *mf) {
    for (size_t i = 0; i < q->len; i++) {
        JS_MarkValue(rt, q->items[(q->head + i) % q->cap].val, mf);
    }
}

static void qval_free_rt(JSRuntime *rt, QValQueue *q) {
    for (size_t i = 0; i < q->len; i++) {
        JS_FreeValueRT(rt, q->items[(q->head + i) % q->cap].val);
    }
    js_free_rt(rt, q->items);
    q->items = NULL;
    q->head = 0u;
    q->len = 0u;
    q->cap = 0u;
    q->total_size = 0.0;
}

static bool byteq_push_copy(JSContext *ctx, ByteQueue *q, const uint8_t *src, size_t len) {
    if (len == 0u) return true;
    uint8_t *cp = (uint8_t *)js_malloc(ctx, len);
    if (!cp) { JS_ThrowOutOfMemory(ctx); return false; }
    memcpy(cp, src, len);
    if (q->len == q->cap) {
        size_t ncap = q->cap == 0u ? 8u : q->cap * 2u;
        ByteItem *ni = (ByteItem *)js_malloc(ctx, ncap * sizeof(ByteItem));
        if (!ni) { js_free(ctx, cp); JS_ThrowOutOfMemory(ctx); return false; }
        for (size_t i = 0; i < q->len; i++) {
            ni[i] = q->items[(q->head + i) % q->cap];
        }
        js_free(ctx, q->items);
        q->items = ni;
        q->head = 0u;
        q->cap = ncap;
    }
    size_t idx = (q->head + q->len) % q->cap;
    q->items[idx].buf = cp;
    q->items[idx].len = len;
    q->len++;
    q->total_bytes += len;
    return true;
}

static ByteItem byteq_pop(ByteQueue *q) {
    ByteItem it = q->items[q->head];
    q->head = (q->head + 1u) % q->cap;
    q->len--;
    q->total_bytes -= it.len;
    return it;
}

static size_t byteq_drain_into(JSContext *ctx, ByteQueue *q, uint8_t *dst, size_t want) {
    size_t filled = 0u;
    while (filled < want && q->len > 0u) {
        ByteItem *front = &q->items[q->head];
        size_t rem = want - filled;
        if (front->len <= rem) {
            memcpy(dst + filled, front->buf, front->len);
            filled += front->len;
            ByteItem popped = byteq_pop(q);
            js_free(ctx, popped.buf);
        } else {
            memcpy(dst + filled, front->buf, rem);
            memmove(front->buf, front->buf + rem, front->len - rem);
            front->len -= rem;
            q->total_bytes -= rem;
            filled += rem;
        }
    }
    return filled;
}

static void byteq_reset_rt(JSRuntime *rt, ByteQueue *q) {
    for (size_t i = 0; i < q->len; i++) {
        js_free_rt(rt, q->items[(q->head + i) % q->cap].buf);
    }
    js_free_rt(rt, q->items);
    q->items = NULL;
    q->head = 0u;
    q->len = 0u;
    q->cap = 0u;
    q->total_bytes = 0u;
}

static void byteq_reset(JSContext *ctx, ByteQueue *q) {
    for (size_t i = 0; i < q->len; i++) {
        js_free(ctx, q->items[(q->head + i) % q->cap].buf);
    }
    js_free(ctx, q->items);
    q->items = NULL;
    q->head = 0u;
    q->len = 0u;
    q->cap = 0u;
    q->total_bytes = 0u;
}

/* ---- TypedArray / DataView Helpers ---- */

static size_t ta_element_size(int kind) {
    switch (kind) {
    case JS_TYPED_ARRAY_INT8:
    case JS_TYPED_ARRAY_UINT8:
    case JS_TYPED_ARRAY_UINT8C:
        return 1u;
    case JS_TYPED_ARRAY_INT16:
    case JS_TYPED_ARRAY_UINT16:
    case JS_TYPED_ARRAY_FLOAT16:
        return 2u;
    case JS_TYPED_ARRAY_INT32:
    case JS_TYPED_ARRAY_UINT32:
    case JS_TYPED_ARRAY_FLOAT32:
        return 4u;
    case JS_TYPED_ARRAY_FLOAT64:
    case JS_TYPED_ARRAY_BIG_INT64:
    case JS_TYPED_ARRAY_BIG_UINT64:
        return 8u;
    default:
        return 1u;
    }
}

static bool inspect_ab_view(
    JSContext *ctx, JSValueConst v,
    int *out_kind, size_t *out_elem_sz,
    JSValue *out_ab, size_t *out_off, size_t *out_len, uint8_t **out_ptr, size_t *out_ab_len
) {
    int tk = JS_GetTypedArrayType(v);
    if (tk >= 0) {
        size_t boff = 0u, blen = 0u, bpe = 0u;
        JSValue ab = JS_GetTypedArrayBuffer(ctx, v, &boff, &blen, &bpe);
        if (JS_IsException(ab)) return false;
        size_t ab_len = 0u;
        uint8_t *ptr = JS_GetArrayBuffer(ctx, &ab_len, ab);
        if (!ptr) {
            JS_FreeValue(ctx, ab);
            if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
            JS_ThrowTypeError(ctx, "ArrayBuffer is detached");
            return false;
        }
        *out_kind = tk;
        *out_elem_sz = bpe > 0u ? bpe : ta_element_size(tk);
        *out_ab = ab;
        *out_off = boff;
        *out_len = blen;
        *out_ptr = ptr;
        *out_ab_len = ab_len;
        return true;
    }
    if (JS_IsDataView(v)) {
        JamWebCtx *wc = jam_web_get_ctx(ctx);
        if (!wc) { JS_ThrowInternalError(ctx, "web context missing"); return false; }
        JSValue ab = JS_Call(ctx, wc->dv_buf_get, v, 0, NULL);
        if (JS_IsException(ab)) return false;
        JSValue offv = JS_Call(ctx, wc->dv_off_get, v, 0, NULL);
        if (JS_IsException(offv)) { JS_FreeValue(ctx, ab); return false; }
        JSValue lenv = JS_Call(ctx, wc->dv_len_get, v, 0, NULL);
        if (JS_IsException(lenv)) { JS_FreeValue(ctx, ab); JS_FreeValue(ctx, offv); return false; }
        double doff = 0.0, dlen = 0.0;
        int rc_off = JS_ToFloat64(ctx, &doff, offv);
        int rc_len = JS_ToFloat64(ctx, &dlen, lenv);
        JS_FreeValue(ctx, offv);
        JS_FreeValue(ctx, lenv);
        if (rc_off != 0 || rc_len != 0) {
            JS_FreeValue(ctx, ab);
            return false;
        }
        size_t ab_len = 0u;
        uint8_t *ptr = JS_GetArrayBuffer(ctx, &ab_len, ab);
        if (!ptr) {
            JS_FreeValue(ctx, ab);
            if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
            JS_ThrowTypeError(ctx, "ArrayBuffer is detached");
            return false;
        }
        if (isnan(doff) || isinf(doff) || doff < 0.0 || doff > (double)ab_len ||
            isnan(dlen) || isinf(dlen) || dlen < 0.0 || dlen > (double)ab_len) {
            JS_FreeValue(ctx, ab);
            JS_ThrowRangeError(ctx, "Invalid DataView bounds");
            return false;
        }
        size_t boff = (size_t)doff;
        size_t blen = (size_t)dlen;
        if (boff > ab_len || blen > ab_len - boff) {
            JS_FreeValue(ctx, ab);
            JS_ThrowRangeError(ctx, "Invalid DataView bounds");
            return false;
        }
        *out_kind = -1;
        *out_elem_sz = 1u;
        *out_ab = ab;
        *out_off = boff;
        *out_len = blen;
        *out_ptr = ptr;
        *out_ab_len = ab_len;
        return true;
    }
    JS_ThrowTypeError(ctx, "Expected an ArrayBufferView");
    return false;
}

static JSValue make_view_from_ab(JSContext *ctx, JSValueConst ab, int view_kind, size_t off, size_t byte_len, size_t elem_sz) {
    if (view_kind == -1) {
        JamWebCtx *wc = jam_web_get_ctx(ctx);
        if (!wc) return JS_ThrowInternalError(ctx, "web context missing");
        JSValue args[3] = { ab, JS_NewUint32(ctx, (uint32_t)off), JS_NewUint32(ctx, (uint32_t)byte_len) };
        JSValue dv = JS_CallConstructor(ctx, wc->dv_ctor, 3, args);
        JS_FreeValue(ctx, args[1]);
        JS_FreeValue(ctx, args[2]);
        return dv;
    }
    size_t count = elem_sz > 0u ? (byte_len / elem_sz) : byte_len;
    JSValue args[3] = { ab, JS_NewUint32(ctx, (uint32_t)off), JS_NewUint32(ctx, (uint32_t)count) };
    JSValue tv = JS_NewTypedArray(ctx, 3, args, (JSTypedArrayEnum)view_kind);
    JS_FreeValue(ctx, args[1]);
    JS_FreeValue(ctx, args[2]);
    return tv;
}

static JSValue transfer_buf_to_view(JSContext *ctx, uint8_t *buf, size_t buf_len, int view_kind, size_t off, size_t len, size_t elem_sz) {
    JSValue ab = JS_NewArrayBufferCopy(ctx, buf_len > 0u && buf ? buf : (const uint8_t *)"", buf_len);
    js_free(ctx, buf);
    if (JS_IsException(ab)) {
        return JS_EXCEPTION;
    }
    JSValue v = make_view_from_ab(ctx, ab, view_kind, off, len, elem_sz);
    JS_FreeValue(ctx, ab);
    return v;
}

/* ---- Forward declarations for cross-class operations ---- */

static JsReadableStream *unwrap_rs(JSContext *ctx, JSValueConst v);
static JsRsDefaultCtrl *get_rs_def_ctrl(JSContext *ctx, JSValueConst v);
static JsRsByteCtrl *get_rs_byte_ctrl(JSContext *ctx, JSValueConst v);
static JsRsDefaultReader *get_rs_def_reader(JSContext *ctx, JSValueConst v);
static JsRsByobReader *get_rs_byob_reader(JSContext *ctx, JSValueConst v);
static JsWritableStream *unwrap_ws(JSContext *ctx, JSValueConst v);
static JsWsDefaultWriter *get_ws_writer(JSContext *ctx, JSValueConst v);
static JsWsDefaultCtrl *get_ws_ctrl(JSContext *ctx, JSValueConst v);
static JsTransformStream *unwrap_ts(JSContext *ctx, JSValueConst v);
static JsTsDefaultCtrl *get_ts_ctrl(JSContext *ctx, JSValueConst v);

static void rs_def_ctrl_call_pull_if_needed(JSContext *ctx, JSValueConst ctrl_obj);
static void rs_byte_ctrl_call_pull_if_needed(JSContext *ctx, JSValueConst ctrl_obj);
static void rs_error_internal(JSContext *ctx, JSValueConst rs_obj, JSValueConst e);
static JSValue rs_cancel_internal(JSContext *ctx, JSValueConst rs_obj, JSValueConst reason);
static JSValue rs_def_reader_read(JSContext *ctx, JSValueConst reader_obj);
static JSValue rs_byob_reader_read(JSContext *ctx, JSValueConst reader_obj, JSValueConst view, size_t min_val);
static void rs_def_reader_release_internal(JSContext *ctx, JSValueConst reader_obj);
static void rs_byob_reader_release_internal(JSContext *ctx, JSValueConst reader_obj);
static void rs_byte_ctrl_invalidate_byob_req(JSContext *ctx, JsRsByteCtrl *bc);
static void rs_byte_ctrl_process_pull_intos(JSContext *ctx, JSValueConst ctrl_obj);
static JSValue rs_def_reader_new(JSContext *ctx, JSValueConst rs_obj);
static JSValue rs_byob_reader_new(JSContext *ctx, JSValueConst rs_obj);

static void ws_advance_queue_if_needed(JSContext *ctx, JSValueConst ws_obj);
static void ws_handle_erroring_side_effects(JSContext *ctx, JSValueConst ws_obj, JSValueConst reason, bool was_bp);
static void ws_handle_finished_erroring_side_effects(JSContext *ctx, JSValueConst ws_obj, int32_t act, bool ready_already_rejected);
static void ws_start_erroring(JSContext *ctx, JSValueConst ws_obj, JSValueConst reason);
static void ws_update_backpressure(JSContext *ctx, JSValueConst ws_obj, bool next_bp);
static JSValue ws_abort_internal(JSContext *ctx, JSValueConst ws_obj, JSValueConst reason);
static JSValue ws_writer_new(JSContext *ctx, JSValueConst ws_obj);
static JSValue ws_writer_write(JSContext *ctx, JSValueConst writer_obj, JSValueConst chunk);
static JSValue ws_writer_close(JSContext *ctx, JSValueConst writer_obj);
static void ws_writer_release_internal(JSContext *ctx, JSValueConst writer_obj);

static void ts_set_backpressure(JSContext *ctx, JSValueConst ts_obj, bool backpressure);
static void ts_error_both(JSContext *ctx, JSValueConst ts_obj, JSValueConst e);
static void ts_error_writable_and_unblock(JSContext *ctx, JSValueConst ts_obj, JSValueConst e);

/* ---- GC mark & finalizers ---- */

static void rs_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JsReadableStream *s = (JsReadableStream *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!s) return;
    JS_MarkValue(rt, s->stored_error, mf);
    JS_MarkValue(rt, s->controller, mf);
    JS_MarkValue(rt, s->reader, mf);
}
static void rs_fin(JSRuntime *rt, JSValue val) {
    JsReadableStream *s = (JsReadableStream *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!s) return;
    JS_FreeValueRT(rt, s->stored_error);
    JS_FreeValueRT(rt, s->controller);
    JS_FreeValueRT(rt, s->reader);
    js_free_rt(rt, s);
}

static void rs_dr_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JsRsDefaultReader *r = (JsRsDefaultReader *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!r) return;
    JS_MarkValue(rt, r->stream, mf);
    prom_cap_mark(rt, &r->closed, mf);
    promq_mark(rt, &r->reqs, mf);
}
static void rs_dr_fin(JSRuntime *rt, JSValue val) {
    JsRsDefaultReader *r = (JsRsDefaultReader *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!r) return;
    JS_FreeValueRT(rt, r->stream);
    prom_cap_free_rt(rt, &r->closed);
    promq_free_rt(rt, &r->reqs);
    js_free_rt(rt, r);
}

static void rs_br_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JsRsByobReader *r = (JsRsByobReader *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!r) return;
    JS_MarkValue(rt, r->stream, mf);
    prom_cap_mark(rt, &r->closed, mf);
    promq_mark(rt, &r->reqs, mf);
}
static void rs_br_fin(JSRuntime *rt, JSValue val) {
    JsRsByobReader *r = (JsRsByobReader *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!r) return;
    JS_FreeValueRT(rt, r->stream);
    prom_cap_free_rt(rt, &r->closed);
    promq_free_rt(rt, &r->reqs);
    js_free_rt(rt, r);
}

static void rs_dc_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JsRsDefaultCtrl *c = (JsRsDefaultCtrl *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!c) return;
    JS_MarkValue(rt, c->stream, mf);
    qval_mark(rt, &c->queue, mf);
    JS_MarkValue(rt, c->size_algo, mf);
    JS_MarkValue(rt, c->pull_algo, mf);
    JS_MarkValue(rt, c->cancel_algo, mf);
    JS_MarkValue(rt, c->underlying_src, mf);
}
static void rs_dc_fin(JSRuntime *rt, JSValue val) {
    JsRsDefaultCtrl *c = (JsRsDefaultCtrl *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!c) return;
    JS_FreeValueRT(rt, c->stream);
    qval_free_rt(rt, &c->queue);
    JS_FreeValueRT(rt, c->size_algo);
    JS_FreeValueRT(rt, c->pull_algo);
    JS_FreeValueRT(rt, c->cancel_algo);
    JS_FreeValueRT(rt, c->underlying_src);
    js_free_rt(rt, c);
}

static void rs_bc_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JsRsByteCtrl *c = (JsRsByteCtrl *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!c) return;
    JS_MarkValue(rt, c->stream, mf);
    JS_MarkValue(rt, c->pull_algo, mf);
    JS_MarkValue(rt, c->cancel_algo, mf);
    JS_MarkValue(rt, c->underlying_src, mf);
    JS_MarkValue(rt, c->byob_request, mf);
}
static void rs_bc_fin(JSRuntime *rt, JSValue val) {
    JsRsByteCtrl *c = (JsRsByteCtrl *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!c) return;
    JS_FreeValueRT(rt, c->stream);
    byteq_reset_rt(rt, &c->queue);
    for (size_t i = 0; i < c->ppi_len; i++) {
        js_free_rt(rt, c->pending_pull_intos[(c->ppi_head + i) % c->ppi_cap].buf);
    }
    js_free_rt(rt, c->pending_pull_intos);
    JS_FreeValueRT(rt, c->pull_algo);
    JS_FreeValueRT(rt, c->cancel_algo);
    JS_FreeValueRT(rt, c->underlying_src);
    JS_FreeValueRT(rt, c->byob_request);
    js_free_rt(rt, c);
}

static void rs_req_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JsRsByobRequest *r = (JsRsByobRequest *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!r) return;
    JS_MarkValue(rt, r->controller, mf);
    JS_MarkValue(rt, r->view, mf);
}
static void rs_req_fin(JSRuntime *rt, JSValue val) {
    JsRsByobRequest *r = (JsRsByobRequest *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!r) return;
    JS_FreeValueRT(rt, r->controller);
    JS_FreeValueRT(rt, r->view);
    js_free_rt(rt, r);
}

static void rs_ai_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JsRsAsyncIter *it = (JsRsAsyncIter *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!it) return;
    JS_MarkValue(rt, it->reader, mf);
}
static void rs_ai_fin(JSRuntime *rt, JSValue val) {
    JsRsAsyncIter *it = (JsRsAsyncIter *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!it) return;
    JS_FreeValueRT(rt, it->reader);
    js_free_rt(rt, it);
}

static void ws_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JsWritableStream *s = (JsWritableStream *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!s) return;
    JS_MarkValue(rt, s->stored_error, mf);
    JS_MarkValue(rt, s->controller, mf);
    JS_MarkValue(rt, s->writer, mf);
    JS_MarkValue(rt, s->in_flight_write_chunk, mf);
    prom_cap_mark(rt, &s->in_flight_write, mf);
    prom_cap_mark(rt, &s->in_flight_close, mf);
    prom_cap_mark(rt, &s->close_req, mf);
    prom_cap_mark(rt, &s->pending_abort_cap, mf);
    JS_MarkValue(rt, s->pending_abort_reason, mf);
    for (size_t i = 0; i < s->wr_len; i++) {
        WsWriteReq *wr = &s->write_reqs[(s->wr_head + i) % s->wr_cap];
        JS_MarkValue(rt, wr->chunk, mf);
        prom_cap_mark(rt, &wr->cap, mf);
    }
}
static void ws_fin(JSRuntime *rt, JSValue val) {
    JsWritableStream *s = (JsWritableStream *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!s) return;
    JS_FreeValueRT(rt, s->stored_error);
    JS_FreeValueRT(rt, s->controller);
    JS_FreeValueRT(rt, s->writer);
    JS_FreeValueRT(rt, s->in_flight_write_chunk);
    prom_cap_free_rt(rt, &s->in_flight_write);
    prom_cap_free_rt(rt, &s->in_flight_close);
    prom_cap_free_rt(rt, &s->close_req);
    prom_cap_free_rt(rt, &s->pending_abort_cap);
    JS_FreeValueRT(rt, s->pending_abort_reason);
    for (size_t i = 0; i < s->wr_len; i++) {
        WsWriteReq *wr = &s->write_reqs[(s->wr_head + i) % s->wr_cap];
        JS_FreeValueRT(rt, wr->chunk);
        prom_cap_free_rt(rt, &wr->cap);
    }
    js_free_rt(rt, s->write_reqs);
    js_free_rt(rt, s);
}

static void ws_wr_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JsWsDefaultWriter *w = (JsWsDefaultWriter *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!w) return;
    JS_MarkValue(rt, w->stream, mf);
    prom_cap_mark(rt, &w->ready, mf);
    prom_cap_mark(rt, &w->closed, mf);
}
static void ws_wr_fin(JSRuntime *rt, JSValue val) {
    JsWsDefaultWriter *w = (JsWsDefaultWriter *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!w) return;
    JS_FreeValueRT(rt, w->stream);
    prom_cap_free_rt(rt, &w->ready);
    prom_cap_free_rt(rt, &w->closed);
    js_free_rt(rt, w);
}

static void ws_ctrl_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JsWsDefaultCtrl *c = (JsWsDefaultCtrl *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!c) return;
    JS_MarkValue(rt, c->stream, mf);
    JS_MarkValue(rt, c->signal, mf);
    JS_MarkValue(rt, c->write_algo, mf);
    JS_MarkValue(rt, c->close_algo, mf);
    JS_MarkValue(rt, c->abort_algo, mf);
    JS_MarkValue(rt, c->size_algo, mf);
    JS_MarkValue(rt, c->underlying_sink, mf);
}
static void ws_ctrl_fin(JSRuntime *rt, JSValue val) {
    JsWsDefaultCtrl *c = (JsWsDefaultCtrl *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!c) return;
    JS_FreeValueRT(rt, c->stream);
    JS_FreeValueRT(rt, c->signal);
    JS_FreeValueRT(rt, c->write_algo);
    JS_FreeValueRT(rt, c->close_algo);
    JS_FreeValueRT(rt, c->abort_algo);
    JS_FreeValueRT(rt, c->size_algo);
    JS_FreeValueRT(rt, c->underlying_sink);
    js_free_rt(rt, c);
}

static void ts_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JsTransformStream *t = (JsTransformStream *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!t) return;
    JS_MarkValue(rt, t->readable, mf);
    JS_MarkValue(rt, t->writable, mf);
    JS_MarkValue(rt, t->controller, mf);
    prom_cap_mark(rt, &t->start_cap, mf);
    JS_MarkValue(rt, t->backpressure_change_prom, mf);
    JS_MarkValue(rt, t->backpressure_change_res, mf);
    JS_MarkValue(rt, t->backpressure_change_rej, mf);
}
static void ts_fin(JSRuntime *rt, JSValue val) {
    JsTransformStream *t = (JsTransformStream *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!t) return;
    JS_FreeValueRT(rt, t->readable);
    JS_FreeValueRT(rt, t->writable);
    JS_FreeValueRT(rt, t->controller);
    prom_cap_free_rt(rt, &t->start_cap);
    JS_FreeValueRT(rt, t->backpressure_change_prom);
    JS_FreeValueRT(rt, t->backpressure_change_res);
    JS_FreeValueRT(rt, t->backpressure_change_rej);
    js_free_rt(rt, t);
}

static void ts_ctrl_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JsTsDefaultCtrl *c = (JsTsDefaultCtrl *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!c) return;
    JS_MarkValue(rt, c->stream, mf);
    JS_MarkValue(rt, c->transform_algo, mf);
    JS_MarkValue(rt, c->flush_algo, mf);
    JS_MarkValue(rt, c->cancel_algo, mf);
    JS_MarkValue(rt, c->transformer, mf);
}
static void ts_ctrl_fin(JSRuntime *rt, JSValue val) {
    JsTsDefaultCtrl *c = (JsTsDefaultCtrl *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!c) return;
    JS_FreeValueRT(rt, c->stream);
    JS_FreeValueRT(rt, c->transform_algo);
    JS_FreeValueRT(rt, c->flush_algo);
    JS_FreeValueRT(rt, c->cancel_algo);
    JS_FreeValueRT(rt, c->transformer);
    js_free_rt(rt, c);
}

static void qs_fin(JSRuntime *rt, JSValue val) {
    JsQueuingStrategy *q = (JsQueuingStrategy *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!q) return;
    js_free_rt(rt, q);
}

static void tee_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf);
static void tee_fin(JSRuntime *rt, JSValue val);
static void pipe_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf);
static void pipe_fin(JSRuntime *rt, JSValue val);

int jam_web_streams_init_runtime(JSRuntime *rt, JamWebClasses *cls) {
    static const JSClassDef kRs    = { .class_name = "ReadableStream", .finalizer = rs_fin, .gc_mark = rs_mark };
    static const JSClassDef kRsDr  = { .class_name = "ReadableStreamDefaultReader", .finalizer = rs_dr_fin, .gc_mark = rs_dr_mark };
    static const JSClassDef kRsBr  = { .class_name = "ReadableStreamBYOBReader", .finalizer = rs_br_fin, .gc_mark = rs_br_mark };
    static const JSClassDef kRsDc  = { .class_name = "ReadableStreamDefaultController", .finalizer = rs_dc_fin, .gc_mark = rs_dc_mark };
    static const JSClassDef kRsBc  = { .class_name = "ReadableByteStreamController", .finalizer = rs_bc_fin, .gc_mark = rs_bc_mark };
    static const JSClassDef kRsReq = { .class_name = "ReadableStreamBYOBRequest", .finalizer = rs_req_fin, .gc_mark = rs_req_mark };
    static const JSClassDef kRsAi  = { .class_name = "ReadableStreamAsyncIterator", .finalizer = rs_ai_fin, .gc_mark = rs_ai_mark };
    static const JSClassDef kTee   = { .class_name = "JamTeeState", .finalizer = tee_fin, .gc_mark = tee_mark };
    static const JSClassDef kPipe  = { .class_name = "JamPipeState", .finalizer = pipe_fin, .gc_mark = pipe_mark };
    static const JSClassDef kWs    = { .class_name = "WritableStream", .finalizer = ws_fin, .gc_mark = ws_mark };
    static const JSClassDef kWsWr  = { .class_name = "WritableStreamDefaultWriter", .finalizer = ws_wr_fin, .gc_mark = ws_wr_mark };
    static const JSClassDef kWsC   = { .class_name = "WritableStreamDefaultController", .finalizer = ws_ctrl_fin, .gc_mark = ws_ctrl_mark };
    static const JSClassDef kTs    = { .class_name = "TransformStream", .finalizer = ts_fin, .gc_mark = ts_mark };
    static const JSClassDef kTsC   = { .class_name = "TransformStreamDefaultController", .finalizer = ts_ctrl_fin, .gc_mark = ts_ctrl_mark };
    static const JSClassDef kBlqs  = { .class_name = "ByteLengthQueuingStrategy", .finalizer = qs_fin };
    static const JSClassDef kCqs   = { .class_name = "CountQueuingStrategy", .finalizer = qs_fin };

    JS_NewClassID(rt, &cls->readable_stream);
    JS_NewClassID(rt, &cls->rs_default_reader);
    JS_NewClassID(rt, &cls->rs_byob_reader);
    JS_NewClassID(rt, &cls->rs_default_controller);
    JS_NewClassID(rt, &cls->rs_byte_controller);
    JS_NewClassID(rt, &cls->rs_byob_request);
    JS_NewClassID(rt, &cls->rs_async_iter);
    JS_NewClassID(rt, &cls->rs_tee_state);
    JS_NewClassID(rt, &cls->rs_pipe_state);
    JS_NewClassID(rt, &cls->writable_stream);
    JS_NewClassID(rt, &cls->ws_default_writer);
    JS_NewClassID(rt, &cls->ws_default_controller);
    JS_NewClassID(rt, &cls->transform_stream);
    JS_NewClassID(rt, &cls->ts_default_controller);
    JS_NewClassID(rt, &cls->byte_length_qs);
    JS_NewClassID(rt, &cls->count_qs);

    if (JS_NewClass(rt, cls->readable_stream, &kRs) < 0 ||
        JS_NewClass(rt, cls->rs_default_reader, &kRsDr) < 0 ||
        JS_NewClass(rt, cls->rs_byob_reader, &kRsBr) < 0 ||
        JS_NewClass(rt, cls->rs_default_controller, &kRsDc) < 0 ||
        JS_NewClass(rt, cls->rs_byte_controller, &kRsBc) < 0 ||
        JS_NewClass(rt, cls->rs_byob_request, &kRsReq) < 0 ||
        JS_NewClass(rt, cls->rs_async_iter, &kRsAi) < 0 ||
        JS_NewClass(rt, cls->rs_tee_state, &kTee) < 0 ||
        JS_NewClass(rt, cls->rs_pipe_state, &kPipe) < 0 ||
        JS_NewClass(rt, cls->writable_stream, &kWs) < 0 ||
        JS_NewClass(rt, cls->ws_default_writer, &kWsWr) < 0 ||
        JS_NewClass(rt, cls->ws_default_controller, &kWsC) < 0 ||
        JS_NewClass(rt, cls->transform_stream, &kTs) < 0 ||
        JS_NewClass(rt, cls->ts_default_controller, &kTsC) < 0 ||
        JS_NewClass(rt, cls->byte_length_qs, &kBlqs) < 0 ||
        JS_NewClass(rt, cls->count_qs, &kCqs) < 0) {
        return -1;
    }
    return 0;
}

/* ---- Brand unwrap helpers ---- */

static JsReadableStream *unwrap_rs(JSContext *ctx, JSValueConst v) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return (cls && JS_IsObject(v)) ? (JsReadableStream *)JS_GetOpaque(v, cls->readable_stream) : NULL;
}
static JsRsDefaultCtrl *get_rs_def_ctrl(JSContext *ctx, JSValueConst v) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return (cls && JS_IsObject(v)) ? (JsRsDefaultCtrl *)JS_GetOpaque(v, cls->rs_default_controller) : NULL;
}
static JsRsByteCtrl *get_rs_byte_ctrl(JSContext *ctx, JSValueConst v) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return (cls && JS_IsObject(v)) ? (JsRsByteCtrl *)JS_GetOpaque(v, cls->rs_byte_controller) : NULL;
}
static JsRsDefaultReader *get_rs_def_reader(JSContext *ctx, JSValueConst v) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return (cls && JS_IsObject(v)) ? (JsRsDefaultReader *)JS_GetOpaque(v, cls->rs_default_reader) : NULL;
}
static JsRsByobReader *get_rs_byob_reader(JSContext *ctx, JSValueConst v) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return (cls && JS_IsObject(v)) ? (JsRsByobReader *)JS_GetOpaque(v, cls->rs_byob_reader) : NULL;
}
static JsWritableStream *unwrap_ws(JSContext *ctx, JSValueConst v) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return (cls && JS_IsObject(v)) ? (JsWritableStream *)JS_GetOpaque(v, cls->writable_stream) : NULL;
}
static JsWsDefaultWriter *get_ws_writer(JSContext *ctx, JSValueConst v) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return (cls && JS_IsObject(v)) ? (JsWsDefaultWriter *)JS_GetOpaque(v, cls->ws_default_writer) : NULL;
}
static JsWsDefaultCtrl *get_ws_ctrl(JSContext *ctx, JSValueConst v) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return (cls && JS_IsObject(v)) ? (JsWsDefaultCtrl *)JS_GetOpaque(v, cls->ws_default_controller) : NULL;
}
static JsTransformStream *unwrap_ts(JSContext *ctx, JSValueConst v) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return (cls && JS_IsObject(v)) ? (JsTransformStream *)JS_GetOpaque(v, cls->transform_stream) : NULL;
}
static JsTsDefaultCtrl *get_ts_ctrl(JSContext *ctx, JSValueConst v) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return (cls && JS_IsObject(v)) ? (JsTsDefaultCtrl *)JS_GetOpaque(v, cls->ts_default_controller) : NULL;
}

static JSValue illegal_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    (void)new_target; (void)argc; (void)argv;
    return JS_ThrowTypeError(ctx, "Illegal constructor");
}

/* ============================================================================
 * 1. ByteLengthQueuingStrategy & CountQueuingStrategy
 * ============================================================================ */

static JSValue blqs_size_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_ThrowTypeError(ctx, "size requires 1 argument");
    return JS_GetPropertyStr(ctx, argv[0], "byteLength");
}

static JSValue cqs_size_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)ctx; (void)this_val; (void)argc; (void)argv;
    return JS_NewInt32(ctx, 1);
}

static JSValue qs_ctor_common(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv, int is_byte) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls) return JS_ThrowInternalError(ctx, "web context missing");
    if (argc < 1 || !is_obj_or_fn(ctx, argv[0])) {
        return JS_ThrowTypeError(ctx, "QueuingStrategy init must be an object");
    }
    JSValue hv = JS_GetPropertyStr(ctx, argv[0], "highWaterMark");
    if (JS_IsException(hv)) return JS_EXCEPTION;
    if (JS_IsUndefined(hv)) {
        return JS_ThrowTypeError(ctx, "highWaterMark is required");
    }
    double d = 0.0;
    int rc = JS_ToFloat64(ctx, &d, hv);
    JS_FreeValue(ctx, hv);
    if (rc != 0) return JS_EXCEPTION;

    int gid = is_byte ? GID_BYTE_LENGTH_QS : GID_COUNT_QS;
    JSClassID cid = is_byte ? cls->byte_length_qs : cls->count_qs;
    JSValue proto = jam_web_resolve_subclass_proto(ctx, new_target, gid);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    JSValue obj = JS_NewObjectProtoClass(ctx, proto, cid);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) return JS_EXCEPTION;
    JsQueuingStrategy *q = (JsQueuingStrategy *)js_mallocz(ctx, sizeof(*q));
    if (!q) { JS_FreeValue(ctx, obj); return JS_ThrowOutOfMemory(ctx); }
    q->hwm = d;
    JS_SetOpaque(obj, q);
    return obj;
}

static JSValue blqs_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    return qs_ctor_common(ctx, new_target, argc, argv, 1);
}
static JSValue cqs_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    return qs_ctor_common(ctx, new_target, argc, argv, 0);
}

static JSValue blqs_get_hwm(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsQueuingStrategy *q = cls ? (JsQueuingStrategy *)JS_GetOpaque2(ctx, this_val, cls->byte_length_qs) : NULL;
    return q ? JS_NewFloat64(ctx, q->hwm) : JS_EXCEPTION;
}
static JSValue blqs_get_size(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!cls || !wc || !JS_GetOpaque2(ctx, this_val, cls->byte_length_qs)) return JS_EXCEPTION;
    if (JS_IsUndefined(wc->blqs_size_fn)) {
        wc->blqs_size_fn = JS_NewCFunction(ctx, blqs_size_fn, "size", 1);
    }
    return JS_DupValue(ctx, wc->blqs_size_fn);
}
static JSValue cqs_get_hwm(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsQueuingStrategy *q = cls ? (JsQueuingStrategy *)JS_GetOpaque2(ctx, this_val, cls->count_qs) : NULL;
    return q ? JS_NewFloat64(ctx, q->hwm) : JS_EXCEPTION;
}
static JSValue cqs_get_size(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!cls || !wc || !JS_GetOpaque2(ctx, this_val, cls->count_qs)) return JS_EXCEPTION;
    if (JS_IsUndefined(wc->cqs_size_fn)) {
        wc->cqs_size_fn = JS_NewCFunction(ctx, cqs_size_fn, "size", 0);
    }
    return JS_DupValue(ctx, wc->cqs_size_fn);
}

JSValue jam_web_build_byte_length_qs(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    static const JSCFunctionListEntry kProto[] = {
        JS_CGETSET_DEF2("highWaterMark", blqs_get_hwm, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CGETSET_DEF2("size", blqs_get_size, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "ByteLengthQueuingStrategy", JS_PROP_CONFIGURABLE),
    };
    return jam_web_build_class_ctor(ctx, "ByteLengthQueuingStrategy", 1, blqs_ctor,
        JS_UNDEFINED, JS_UNDEFINED, kProto, sizeof(kProto) / sizeof(kProto[0]), NULL, 0);
}

JSValue jam_web_build_count_qs(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    static const JSCFunctionListEntry kProto[] = {
        JS_CGETSET_DEF2("highWaterMark", cqs_get_hwm, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CGETSET_DEF2("size", cqs_get_size, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "CountQueuingStrategy", JS_PROP_CONFIGURABLE),
    };
    return jam_web_build_class_ctor(ctx, "CountQueuingStrategy", 1, cqs_ctor,
        JS_UNDEFINED, JS_UNDEFINED, kProto, sizeof(kProto) / sizeof(kProto[0]), NULL, 0);
}

/* ============================================================================
 * 2. ReadableStream (Default & Byte)
 * ============================================================================ */

static size_t rs_def_reader_num_reqs(JSContext *ctx, JsReadableStream *rs) {
    JsRsDefaultReader *dr = get_rs_def_reader(ctx, rs->reader);
    return dr ? dr->reqs.len : 0u;
}

static void rs_fulfill_read_req(JSContext *ctx, JSValueConst rs_obj, JSValueConst chunk, bool done) {
    JsReadableStream *rs = unwrap_rs(ctx, rs_obj);
    if (!rs) return;
    JsRsDefaultReader *dr = get_rs_def_reader(ctx, rs->reader);
    if (!dr || dr->reqs.len == 0u) return;
    (void)rs_sm_call(&rs->sm_bits, RS_OP_FULFILL_READ, 0u);
    PromCap req = promq_pop(&dr->reqs);
    JSValue res = make_read_result(ctx, chunk, done);
    if (JS_IsException(res)) {
        JSValue exc = JS_GetException(ctx);
        prom_call_settle(ctx, req.reject, exc);
        JS_FreeValue(ctx, exc);
    } else {
        prom_call_settle(ctx, req.resolve, res);
        JS_FreeValue(ctx, res);
    }
    prom_cap_free(ctx, &req);
}

static void rs_fulfill_read_into_req(JSContext *ctx, JSValueConst rs_obj, JSValueConst view, bool done) {
    JsReadableStream *rs = unwrap_rs(ctx, rs_obj);
    if (!rs) return;
    JsRsByobReader *br = get_rs_byob_reader(ctx, rs->reader);
    if (!br || br->reqs.len == 0u) return;
    (void)rs_sm_call(&rs->sm_bits, RS_OP_FULFILL_BYOB, 0u);
    PromCap req = promq_pop(&br->reqs);
    JSValue res = make_read_result(ctx, view, done);
    if (JS_IsException(res)) {
        JSValue exc = JS_GetException(ctx);
        prom_call_settle(ctx, req.reject, exc);
        JS_FreeValue(ctx, exc);
    } else {
        prom_call_settle(ctx, req.resolve, res);
        JS_FreeValue(ctx, res);
    }
    prom_cap_free(ctx, &req);
}

static void rs_close_settle_readers(JSContext *ctx, JSValueConst rs_obj) {
    JsReadableStream *rs = unwrap_rs(ctx, rs_obj);
    if (!rs) return;
    JsRsDefaultReader *dr = get_rs_def_reader(ctx, rs->reader);
    if (dr) {
        prom_call_settle(ctx, dr->closed.resolve, JS_UNDEFINED);
        while (dr->reqs.len > 0u) {
            rs_fulfill_read_req(ctx, rs_obj, JS_UNDEFINED, true);
        }
    }
    JsRsByobReader *br = get_rs_byob_reader(ctx, rs->reader);
    if (br) {
        prom_call_settle(ctx, br->closed.resolve, JS_UNDEFINED);
        while (br->reqs.len > 0u) {
            rs_fulfill_read_into_req(ctx, rs_obj, JS_UNDEFINED, true);
        }
    }
}

static void rs_error_internal(JSContext *ctx, JSValueConst rs_obj, JSValueConst e) {
    JsReadableStream *rs = unwrap_rs(ctx, rs_obj);
    if (!rs) return;
    int32_t act = rs_sm_call(&rs->sm_bits, RS_OP_ERROR, 0u);
    if ((act & RS_ACT_CHANGED) == 0) return;
    JS_FreeValue(ctx, rs->stored_error);
    rs->stored_error = JS_DupValue(ctx, e);
    JsRsDefaultReader *dr = get_rs_def_reader(ctx, rs->reader);
    if (dr) {
        prom_call_settle(ctx, dr->closed.reject, e);
        stream_promise_mark_handled(ctx, dr->closed.promise);
        promq_reject_all(ctx, &dr->reqs, e);
    }
    JsRsByobReader *br = get_rs_byob_reader(ctx, rs->reader);
    if (br) {
        prom_call_settle(ctx, br->closed.reject, e);
        stream_promise_mark_handled(ctx, br->closed.promise);
        promq_reject_all(ctx, &br->reqs, e);
    }
}

static void rs_def_ctrl_clear_algos(JSContext *ctx, JsRsDefaultCtrl *c) {
    if (c->algorithms_cleared) return;
    c->algorithms_cleared = 1u;
    JS_FreeValue(ctx, c->pull_algo);
    c->pull_algo = JS_UNDEFINED;
    JS_FreeValue(ctx, c->cancel_algo);
    c->cancel_algo = JS_UNDEFINED;
    JS_FreeValue(ctx, c->size_algo);
    c->size_algo = JS_UNDEFINED;
    JS_FreeValue(ctx, c->underlying_src);
    c->underlying_src = JS_UNDEFINED;
}

static double rs_def_ctrl_desired_size(JSContext *ctx, JsRsDefaultCtrl *c) {
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (!rs) return 0.0;
    int ph = rs_phase(rs);
    if (ph == RS_STATE_ERRORED) return NAN;
    if (ph == RS_STATE_CLOSED) return 0.0;
    return c->hwm - c->queue.total_size;
}

static bool rs_def_ctrl_should_pull(JSContext *ctx, JsRsDefaultCtrl *c) {
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (!rs) return false;
    bool dpos = (c->hwm - c->queue.total_size) > 0.0;
    return (rs_sm_call(&rs->sm_bits, RS_OP_SHOULD_PULL, dpos ? 1u : 0u) & RS_ACT_NEED_PULL) != 0;
}

static JSValue rs_def_pull_ok(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JsRsDefaultCtrl *c = get_rs_def_ctrl(ctx, func_data[0]);
    if (!c) return JS_UNDEFINED;
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (!rs) return JS_UNDEFINED;
    int32_t act = rs_sm_call(&rs->sm_bits, RS_OP_FINISH_PULL, 0u);
    if ((act & RS_ACT_PULL_AGAIN) != 0) {
        rs_def_ctrl_call_pull_if_needed(ctx, func_data[0]);
    }
    return JS_UNDEFINED;
}

static JSValue rs_def_pull_err(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    JsRsDefaultCtrl *c = get_rs_def_ctrl(ctx, func_data[0]);
    if (!c) return JS_UNDEFINED;
    JSValueConst err = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (rs && rs_phase(rs) == RS_STATE_READABLE) {
        rs_def_ctrl_clear_algos(ctx, c);
        qval_reset(ctx, &c->queue);
        rs_error_internal(ctx, c->stream, err);
    }
    return JS_UNDEFINED;
}

static void rs_def_ctrl_call_pull_if_needed(JSContext *ctx, JSValueConst ctrl_obj) {
    JsRsDefaultCtrl *c = get_rs_def_ctrl(ctx, ctrl_obj);
    if (!c || !rs_def_ctrl_should_pull(ctx, c) || JS_IsUndefined(c->pull_algo)) return;
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (!rs) return;
    int32_t act = rs_sm_call(&rs->sm_bits, RS_OP_START_PULL, 0u);
    if ((act & RS_ACT_NEED_PULL) == 0) return;
    JSValue args[1] = { ctrl_obj };
    JSValue pull_fn = JS_DupValue(ctx, c->pull_algo);
    JSValue src_this = JS_DupValue(ctx, c->underlying_src);
    JSValue p = stream_promise_call(ctx, pull_fn, src_this, 1, args);
    JS_FreeValue(ctx, src_this);
    JS_FreeValue(ctx, pull_fn);
    if (JS_IsException(p)) {
        (void)rs_sm_call(&rs->sm_bits, RS_OP_FINISH_PULL, 0u);
        JS_FreeValue(ctx, JS_GetException(ctx));
        return;
    }
    JSValue d = ctrl_obj;
    chain_promise_then_discard(ctx, p, rs_def_pull_ok, 0, rs_def_pull_err, 1, 1, &d);
    JS_FreeValue(ctx, p);
}

static void rs_def_ctrl_error_internal(JSContext *ctx, JSValueConst ctrl_obj, JSValueConst e) {
    JsRsDefaultCtrl *c = get_rs_def_ctrl(ctx, ctrl_obj);
    if (!c) return;
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (!rs || rs_phase(rs) != RS_STATE_READABLE) return;
    qval_reset(ctx, &c->queue);
    rs_def_ctrl_clear_algos(ctx, c);
    rs_error_internal(ctx, c->stream, e);
}

static void rs_def_ctrl_close_internal(JSContext *ctx, JSValueConst ctrl_obj) {
    JsRsDefaultCtrl *c = get_rs_def_ctrl(ctx, ctrl_obj);
    if (!c) return;
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (!rs) return;
    int32_t act = rs_sm_call(&rs->sm_bits, RS_OP_CLOSE, (c->queue.len == 0u) ? 1u : 0u);
    if (act < 0) return;
    if ((act & RS_ACT_CLOSED_NOW) != 0) {
        rs_def_ctrl_clear_algos(ctx, c);
        rs_close_settle_readers(ctx, c->stream);
    }
}

static bool rs_def_ctrl_enqueue_internal(JSContext *ctx, JSValueConst ctrl_obj, JSValueConst chunk) {
    JsRsDefaultCtrl *c = get_rs_def_ctrl(ctx, ctrl_obj);
    if (!c) return false;
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (!rs || rs_sm_call(&rs->sm_bits, RS_OP_ENQUEUE, 0u) < 0) {
        JS_ThrowTypeError(ctx, "Cannot enqueue to a closed or errored stream");
        return false;
    }
    if (rs_def_reader_num_reqs(ctx, rs) > 0u) {
        rs_fulfill_read_req(ctx, c->stream, chunk, false);
    } else {
        double sz = 1.0;
        JSValue sz_fn = JS_DupValue(ctx, c->size_algo);
        bool ok = invoke_size_algo(ctx, sz_fn, chunk, &sz);
        JS_FreeValue(ctx, sz_fn);
        if (!ok) {
            JSValue exc = JS_GetException(ctx);
            rs_def_ctrl_error_internal(ctx, ctrl_obj, exc);
            JS_Throw(ctx, exc);
            return false;
        }
        rs = unwrap_rs(ctx, c->stream);
        if (!rs || rs_phase(rs) != RS_STATE_READABLE) {
            return true;
        }
        if (!qval_push(ctx, &c->queue, chunk, sz)) return false;
    }
    rs_def_ctrl_call_pull_if_needed(ctx, ctrl_obj);
    return true;
}

static JSValue rs_dc_get_desired(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsRsDefaultCtrl *c = cls ? (JsRsDefaultCtrl *)JS_GetOpaque2(ctx, this_val, cls->rs_default_controller) : NULL;
    if (!c) return JS_EXCEPTION;
    double d = rs_def_ctrl_desired_size(ctx, c);
    return isnan(d) ? JS_NULL : JS_NewFloat64(ctx, d);
}
static JSValue rs_dc_close(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsRsDefaultCtrl *c = cls ? (JsRsDefaultCtrl *)JS_GetOpaque2(ctx, this_val, cls->rs_default_controller) : NULL;
    if (!c) return JS_EXCEPTION;
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (!rs || rs_phase(rs) != RS_STATE_READABLE || rs_close_req(rs)) {
        return JS_ThrowTypeError(ctx, "Cannot close stream in current state");
    }
    rs_def_ctrl_close_internal(ctx, this_val);
    return JS_UNDEFINED;
}
static JSValue rs_dc_enqueue(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsRsDefaultCtrl *c = cls ? (JsRsDefaultCtrl *)JS_GetOpaque2(ctx, this_val, cls->rs_default_controller) : NULL;
    if (!c) return JS_EXCEPTION;
    JSValueConst chunk = argc >= 1 ? argv[0] : JS_UNDEFINED;
    return rs_def_ctrl_enqueue_internal(ctx, this_val, chunk) ? JS_UNDEFINED : JS_EXCEPTION;
}
static JSValue rs_dc_error(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsRsDefaultCtrl *c = cls ? (JsRsDefaultCtrl *)JS_GetOpaque2(ctx, this_val, cls->rs_default_controller) : NULL;
    if (!c) return JS_EXCEPTION;
    rs_def_ctrl_error_internal(ctx, this_val, argc >= 1 ? argv[0] : JS_UNDEFINED);
    return JS_UNDEFINED;
}

/* ---- ReadableByteStreamController & BYOBRequest ---- */

static void rs_byte_ctrl_clear_algos(JSContext *ctx, JsRsByteCtrl *c) {
    JS_FreeValue(ctx, c->pull_algo);
    c->pull_algo = JS_UNDEFINED;
    JS_FreeValue(ctx, c->cancel_algo);
    c->cancel_algo = JS_UNDEFINED;
    JS_FreeValue(ctx, c->underlying_src);
    c->underlying_src = JS_UNDEFINED;
}

static void rs_byte_ctrl_invalidate_byob_req(JSContext *ctx, JsRsByteCtrl *bc) {
    if (JS_IsUndefined(bc->byob_request)) return;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsRsByobRequest *r = cls ? (JsRsByobRequest *)JS_GetOpaque(bc->byob_request, cls->rs_byob_request) : NULL;
    if (r) {
        JS_FreeValue(ctx, r->controller);
        r->controller = JS_UNDEFINED;
        JS_FreeValue(ctx, r->view);
        r->view = JS_UNDEFINED;
    }
    JS_FreeValue(ctx, bc->byob_request);
    bc->byob_request = JS_UNDEFINED;
}

static double rs_byte_ctrl_desired_size(JSContext *ctx, JsRsByteCtrl *c) {
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (!rs) return 0.0;
    int ph = rs_phase(rs);
    if (ph == RS_STATE_ERRORED) return NAN;
    if (ph == RS_STATE_CLOSED) return 0.0;
    return c->hwm - (double)c->queue.total_bytes;
}

static bool rs_byte_ctrl_should_pull(JSContext *ctx, JsRsByteCtrl *c) {
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (!rs) return false;
    bool dpos = (c->hwm - (double)c->queue.total_bytes) > 0.0;
    return (rs_sm_call(&rs->sm_bits, RS_OP_SHOULD_PULL, dpos ? 1u : 0u) & RS_ACT_NEED_PULL) != 0;
}

static JSValue rs_byte_pull_ok(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JsRsByteCtrl *c = get_rs_byte_ctrl(ctx, func_data[0]);
    if (!c) return JS_UNDEFINED;
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (!rs) return JS_UNDEFINED;
    int32_t act = rs_sm_call(&rs->sm_bits, RS_OP_FINISH_PULL, 0u);
    if ((act & RS_ACT_PULL_AGAIN) != 0) {
        rs_byte_ctrl_call_pull_if_needed(ctx, func_data[0]);
    }
    return JS_UNDEFINED;
}

static void rs_byte_ctrl_error_internal(JSContext *ctx, JSValueConst ctrl_obj, JSValueConst e);
static bool rs_byte_ctrl_push_ppi(JSContext *ctx, JsRsByteCtrl *c, const PullIntoDesc *d);

static JSValue rs_byte_pull_err(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    JSValueConst err = argc >= 1 ? argv[0] : JS_UNDEFINED;
    rs_byte_ctrl_error_internal(ctx, func_data[0], err);
    return JS_UNDEFINED;
}

static void rs_byte_ctrl_call_pull_if_needed(JSContext *ctx, JSValueConst ctrl_obj) {
    JsRsByteCtrl *c = get_rs_byte_ctrl(ctx, ctrl_obj);
    if (!c || !rs_byte_ctrl_should_pull(ctx, c) || JS_IsUndefined(c->pull_algo)) return;
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (!rs) return;
    int32_t act = rs_sm_call(&rs->sm_bits, RS_OP_START_PULL, 0u);
    if ((act & RS_ACT_NEED_PULL) == 0) return;
    if (c->has_auto_alloc && c->ppi_len == 0u) {
        size_t sz = c->auto_alloc_size;
        uint8_t *abuf = (uint8_t *)js_mallocz(ctx, sz);
        if (!abuf) {
            (void)rs_sm_call(&rs->sm_bits, RS_OP_FINISH_PULL, 0u);
            if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
            JSValue err = make_err_kind(ctx, 4, "Failed to allocate autoAllocateChunkSize buffer");
            rs_byte_ctrl_error_internal(ctx, ctrl_obj, err);
            JS_FreeValue(ctx, err);
            return;
        }
        PullIntoDesc d;
        memset(&d, 0, sizeof(d));
        d.buf = abuf;
        d.buf_len = sz;
        d.byte_offset = 0u;
        d.byte_length = sz;
        d.bytes_filled = 0u;
        d.element_size = 1u;
        d.min_fill = 1u;
        d.view_kind = JS_TYPED_ARRAY_UINT8;
        d.reader_type = (rs_def_reader_num_reqs(ctx, rs) > 0u) ? 1 : 0;
        if (!rs_byte_ctrl_push_ppi(ctx, c, &d)) {
            (void)rs_sm_call(&rs->sm_bits, RS_OP_FINISH_PULL, 0u);
            if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
            return;
        }
    }
    JSValue args[1] = { ctrl_obj };
    JSValue pull_fn = JS_DupValue(ctx, c->pull_algo);
    JSValue src_this = JS_DupValue(ctx, c->underlying_src);
    JSValue p = stream_promise_call(ctx, pull_fn, src_this, 1, args);
    JS_FreeValue(ctx, src_this);
    JS_FreeValue(ctx, pull_fn);
    if (JS_IsException(p)) {
        (void)rs_sm_call(&rs->sm_bits, RS_OP_FINISH_PULL, 0u);
        JS_FreeValue(ctx, JS_GetException(ctx));
        return;
    }
    JSValue d = ctrl_obj;
    chain_promise_then_discard(ctx, p, rs_byte_pull_ok, 0, rs_byte_pull_err, 1, 1, &d);
    JS_FreeValue(ctx, p);
}

static bool rs_byte_ctrl_push_ppi(JSContext *ctx, JsRsByteCtrl *c, const PullIntoDesc *d) {
    if (c->ppi_len == c->ppi_cap) {
        size_t ncap = c->ppi_cap == 0u ? 4u : c->ppi_cap * 2u;
        PullIntoDesc *np = (PullIntoDesc *)js_malloc(ctx, ncap * sizeof(PullIntoDesc));
        if (!np) { js_free(ctx, d->buf); JS_ThrowOutOfMemory(ctx); return false; }
        for (size_t i = 0; i < c->ppi_len; i++) {
            np[i] = c->pending_pull_intos[(c->ppi_head + i) % c->ppi_cap];
        }
        js_free(ctx, c->pending_pull_intos);
        c->pending_pull_intos = np;
        c->ppi_head = 0u;
        c->ppi_cap = ncap;
    }
    size_t idx = (c->ppi_head + c->ppi_len) % c->ppi_cap;
    c->pending_pull_intos[idx] = *d;
    c->ppi_len++;
    return true;
}

static PullIntoDesc rs_byte_ctrl_pop_ppi(JsRsByteCtrl *c) {
    PullIntoDesc d = c->pending_pull_intos[c->ppi_head];
    c->ppi_head = (c->ppi_head + 1u) % c->ppi_cap;
    c->ppi_len--;
    return d;
}

static void rs_byte_ctrl_commit_ppi(JSContext *ctx, JSValueConst ctrl_obj, PullIntoDesc *d) {
    JsRsByteCtrl *c = get_rs_byte_ctrl(ctx, ctrl_obj);
    if (!c) { js_free(ctx, d->buf); return; }
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (!rs) { js_free(ctx, d->buf); return; }
    bool done = (rs_phase(rs) == RS_STATE_CLOSED);
    size_t filled_aligned = d->bytes_filled - (d->bytes_filled % d->element_size);
    if (d->reader_type == 1 && rs_def_reader_num_reqs(ctx, rs) > 0u) {
        if (done && filled_aligned == 0u) {
            js_free(ctx, d->buf);
            return;
        }
        JSValue view = transfer_buf_to_view(ctx, d->buf, d->buf_len, d->view_kind, d->byte_offset, filled_aligned, d->element_size);
        if (JS_IsException(view)) { JS_FreeValue(ctx, JS_GetException(ctx)); return; }
        rs_fulfill_read_req(ctx, c->stream, view, done);
        JS_FreeValue(ctx, view);
    } else if (d->reader_type == 2) {
        JSValue view = transfer_buf_to_view(ctx, d->buf, d->buf_len, d->view_kind, d->byte_offset, filled_aligned, d->element_size);
        if (JS_IsException(view)) { JS_FreeValue(ctx, JS_GetException(ctx)); return; }
        rs_fulfill_read_into_req(ctx, c->stream, view, done);
        JS_FreeValue(ctx, view);
    } else {
        if (!done && filled_aligned > 0u) {
            if (!byteq_push_copy(ctx, &c->queue, d->buf + d->byte_offset, filled_aligned)) {
                if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
            }
            js_free(ctx, d->buf);
            rs_byte_ctrl_process_pull_intos(ctx, ctrl_obj);
            return;
        }
        js_free(ctx, d->buf);
    }
}

static bool rs_byte_ctrl_has_misaligned_ppi(const JsRsByteCtrl *c) {
    for (size_t i = 0; i < c->ppi_len; i++) {
        const PullIntoDesc *pd = &c->pending_pull_intos[(c->ppi_head + i) % c->ppi_cap];
        if (pd->bytes_filled > 0u && (pd->bytes_filled % pd->element_size) != 0u) {
            return true;
        }
    }
    return false;
}

static void rs_byte_ctrl_process_pull_intos(JSContext *ctx, JSValueConst ctrl_obj) {
    JsRsByteCtrl *c = get_rs_byte_ctrl(ctx, ctrl_obj);
    if (!c) return;
    while (c->ppi_len > 0u && c->queue.total_bytes > 0u) {
        PullIntoDesc *d = &c->pending_pull_intos[c->ppi_head];
        size_t need = d->byte_length - d->bytes_filled;
        size_t filled = byteq_drain_into(ctx, &c->queue, d->buf + d->byte_offset + d->bytes_filled, need);
        d->bytes_filled += filled;
        if (d->bytes_filled >= d->min_fill) {
            PullIntoDesc done_d = rs_byte_ctrl_pop_ppi(c);
            rs_byte_ctrl_commit_ppi(ctx, ctrl_obj, &done_d);
            rs_byte_ctrl_invalidate_byob_req(ctx, c);
        } else {
            break;
        }
    }
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (rs && rs_phase(rs) == RS_STATE_READABLE && rs_close_req(rs) && c->queue.total_bytes == 0u) {
        if (rs_byte_ctrl_has_misaligned_ppi(c)) {
            JSValue te = make_type_error(ctx, "Insufficient bytes to fill view element");
            rs_byte_ctrl_error_internal(ctx, ctrl_obj, te);
            JS_FreeValue(ctx, te);
            return;
        }
        (void)rs_sm_call(&rs->sm_bits, RS_OP_DRAIN_EMPTY, 0u);
        rs_byte_ctrl_invalidate_byob_req(ctx, c);
        rs_byte_ctrl_clear_algos(ctx, c);
        while (c->ppi_len > 0u) {
            PullIntoDesc d = rs_byte_ctrl_pop_ppi(c);
            rs_byte_ctrl_commit_ppi(ctx, ctrl_obj, &d);
        }
        rs_close_settle_readers(ctx, c->stream);
    }
}

static void rs_byte_ctrl_error_internal(JSContext *ctx, JSValueConst ctrl_obj, JSValueConst e) {
    JsRsByteCtrl *c = get_rs_byte_ctrl(ctx, ctrl_obj);
    if (!c) return;
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (!rs || rs_phase(rs) != RS_STATE_READABLE) return;
    rs_byte_ctrl_invalidate_byob_req(ctx, c);
    byteq_reset(ctx, &c->queue);
    while (c->ppi_len > 0u) {
        PullIntoDesc d = rs_byte_ctrl_pop_ppi(c);
        js_free(ctx, d.buf);
    }
    rs_byte_ctrl_clear_algos(ctx, c);
    rs_error_internal(ctx, c->stream, e);
}

static void rs_byte_ctrl_close_internal(JSContext *ctx, JSValueConst ctrl_obj) {
    JsRsByteCtrl *c = get_rs_byte_ctrl(ctx, ctrl_obj);
    if (!c) return;
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (!rs || rs_phase(rs) != RS_STATE_READABLE || rs_close_req(rs)) return;
    if (c->queue.total_bytes == 0u && rs_byte_ctrl_has_misaligned_ppi(c)) {
        JSValue te = make_type_error(ctx, "Insufficient bytes to fill view element");
        rs_byte_ctrl_error_internal(ctx, ctrl_obj, te);
        JS_FreeValue(ctx, te);
        return;
    }
    int32_t act = rs_sm_call(&rs->sm_bits, RS_OP_CLOSE, (c->queue.total_bytes == 0u) ? 1u : 0u);
    if (act < 0) return;
    if ((act & RS_ACT_CLOSED_NOW) != 0) {
        rs_byte_ctrl_invalidate_byob_req(ctx, c);
        rs_byte_ctrl_clear_algos(ctx, c);
        while (c->ppi_len > 0u) {
            PullIntoDesc d = rs_byte_ctrl_pop_ppi(c);
            rs_byte_ctrl_commit_ppi(ctx, ctrl_obj, &d);
        }
        rs_close_settle_readers(ctx, c->stream);
    }
}

static JSValue rs_bc_get_byob_req(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsRsByteCtrl *c = cls ? (JsRsByteCtrl *)JS_GetOpaque2(ctx, this_val, cls->rs_byte_controller) : NULL;
    if (!c) return JS_EXCEPTION;
    if (JS_IsUndefined(c->byob_request) && c->ppi_len > 0u) {
        PullIntoDesc *d = &c->pending_pull_intos[c->ppi_head];
        JSValue proto = jam_web_get_cached_proto(ctx, GID_RS_BYOB_REQUEST);
        if (JS_IsException(proto)) return JS_EXCEPTION;
        JSValue req_obj = JS_NewObjectProtoClass(ctx, proto, cls->rs_byob_request);
        JS_FreeValue(ctx, proto);
        if (JS_IsException(req_obj)) return JS_EXCEPTION;
        JsRsByobRequest *r = (JsRsByobRequest *)js_mallocz(ctx, sizeof(*r));
        if (!r) { JS_FreeValue(ctx, req_obj); return JS_ThrowOutOfMemory(ctx); }
        JSValue u8 = JS_NewUint8ArrayCopy(ctx, d->buf + d->byte_offset + d->bytes_filled, d->byte_length - d->bytes_filled);
        if (JS_IsException(u8)) { js_free(ctx, r); JS_FreeValue(ctx, req_obj); return JS_EXCEPTION; }
        r->controller = JS_DupValue(ctx, this_val);
        r->view = u8;
        JS_SetOpaque(req_obj, r);
        c->byob_request = req_obj;
    }
    return JS_IsUndefined(c->byob_request) ? JS_NULL : JS_DupValue(ctx, c->byob_request);
}

static JSValue rs_bc_get_desired(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsRsByteCtrl *c = cls ? (JsRsByteCtrl *)JS_GetOpaque2(ctx, this_val, cls->rs_byte_controller) : NULL;
    if (!c) return JS_EXCEPTION;
    double d = rs_byte_ctrl_desired_size(ctx, c);
    return isnan(d) ? JS_NULL : JS_NewFloat64(ctx, d);
}

static JSValue rs_bc_close(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsRsByteCtrl *c = cls ? (JsRsByteCtrl *)JS_GetOpaque2(ctx, this_val, cls->rs_byte_controller) : NULL;
    if (!c) return JS_EXCEPTION;
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (!rs || rs_phase(rs) != RS_STATE_READABLE || rs_close_req(rs)) {
        return JS_ThrowTypeError(ctx, "Cannot close byte stream in current state");
    }
    rs_byte_ctrl_close_internal(ctx, this_val);
    return JS_UNDEFINED;
}

static JSValue rs_bc_enqueue(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsRsByteCtrl *c = cls ? (JsRsByteCtrl *)JS_GetOpaque2(ctx, this_val, cls->rs_byte_controller) : NULL;
    if (!c) return JS_EXCEPTION;
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (!rs || rs_sm_call(&rs->sm_bits, RS_OP_ENQUEUE, 0u) < 0) {
        return JS_ThrowTypeError(ctx, "Cannot enqueue to closed or errored byte stream");
    }
    if (argc < 1) return JS_ThrowTypeError(ctx, "enqueue requires an ArrayBufferView");
    int vk = 0; size_t esz = 1u, boff = 0u, blen = 0u, ab_len = 0u;
    uint8_t *ab_ptr = NULL;
    JSValue ab = JS_UNDEFINED;
    if (!inspect_ab_view(ctx, argv[0], &vk, &esz, &ab, &boff, &blen, &ab_ptr, &ab_len)) return JS_EXCEPTION;
    if (blen == 0u) {
        JS_FreeValue(ctx, ab);
        return JS_ThrowTypeError(ctx, "Cannot enqueue zero-byte view");
    }
    uint8_t *copy = (uint8_t *)js_malloc(ctx, blen);
    if (!copy) { JS_FreeValue(ctx, ab); return JS_ThrowOutOfMemory(ctx); }
    memcpy(copy, ab_ptr + boff, blen);
    JS_DetachArrayBuffer(ctx, ab);
    JS_FreeValue(ctx, ab);

    if (c->ppi_len > 0u && c->pending_pull_intos[c->ppi_head].reader_type != 2) {
        PullIntoDesc unused = rs_byte_ctrl_pop_ppi(c);
        js_free(ctx, unused.buf);
        rs_byte_ctrl_invalidate_byob_req(ctx, c);
    }
    if (rs_def_reader_num_reqs(ctx, rs) > 0u) {
        JSValue view = transfer_buf_to_view(ctx, copy, blen, JS_TYPED_ARRAY_UINT8, 0u, blen, 1u);
        if (JS_IsException(view)) return JS_EXCEPTION;
        rs_fulfill_read_req(ctx, c->stream, view, false);
        JS_FreeValue(ctx, view);
    } else if (!byteq_push_copy(ctx, &c->queue, copy, blen)) {
        js_free(ctx, copy);
        return JS_EXCEPTION;
    } else {
        js_free(ctx, copy);
        rs_byte_ctrl_process_pull_intos(ctx, this_val);
    }
    rs_byte_ctrl_call_pull_if_needed(ctx, this_val);
    return JS_UNDEFINED;
}

static JSValue rs_bc_error(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsRsByteCtrl *c = cls ? (JsRsByteCtrl *)JS_GetOpaque2(ctx, this_val, cls->rs_byte_controller) : NULL;
    if (!c) return JS_EXCEPTION;
    rs_byte_ctrl_error_internal(ctx, this_val, argc >= 1 ? argv[0] : JS_UNDEFINED);
    return JS_UNDEFINED;
}

static JSValue rs_req_get_view(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsRsByobRequest *r = cls ? (JsRsByobRequest *)JS_GetOpaque2(ctx, this_val, cls->rs_byob_request) : NULL;
    if (!r) return JS_EXCEPTION;
    return JS_IsUndefined(r->view) ? JS_NULL : JS_DupValue(ctx, r->view);
}

static JSValue rs_req_respond(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsRsByobRequest *r = cls ? (JsRsByobRequest *)JS_GetOpaque2(ctx, this_val, cls->rs_byob_request) : NULL;
    if (!r) return JS_EXCEPTION;
    if (JS_IsUndefined(r->controller)) return JS_ThrowTypeError(ctx, "BYOB request is already invalidated");
    JSValue ctrl_obj = JS_DupValue(ctx, r->controller);
    JsRsByteCtrl *bc = get_rs_byte_ctrl(ctx, ctrl_obj);
    if (!bc || bc->ppi_len == 0u) { JS_FreeValue(ctx, ctrl_obj); return JS_ThrowTypeError(ctx, "BYOB request has no pending read"); }
    if (argc < 1) { JS_FreeValue(ctx, ctrl_obj); return JS_ThrowTypeError(ctx, "respond requires 1 argument"); }
    double dn = 0.0;
    if (JS_ToFloat64(ctx, &dn, argv[0]) != 0) { JS_FreeValue(ctx, ctrl_obj); return JS_EXCEPTION; }
    if (isnan(dn) || isinf(dn) || dn < 0.0 || floor(dn) != dn) {
        JS_FreeValue(ctx, ctrl_obj);
        return JS_ThrowTypeError(ctx, "bytesWritten must be non-negative integer");
    }
    PullIntoDesc *d = &bc->pending_pull_intos[bc->ppi_head];
    JsReadableStream *rs = unwrap_rs(ctx, bc->stream);
    if (!rs || rs_phase(rs) == RS_STATE_ERRORED) { JS_FreeValue(ctx, ctrl_obj); return JS_ThrowTypeError(ctx, "stream is errored"); }
    if (rs_phase(rs) == RS_STATE_CLOSED && dn > 0.0) { JS_FreeValue(ctx, ctrl_obj); return JS_ThrowTypeError(ctx, "bytesWritten must be 0 on closed stream"); }
    size_t remaining = d->byte_length - d->bytes_filled;
    if (dn > (double)remaining) { JS_FreeValue(ctx, ctrl_obj); return JS_ThrowRangeError(ctx, "bytesWritten exceeds view length"); }
    size_t bw = (size_t)dn;
    /* Copy any user writes from r->view back into the descriptor backing buffer. */
    if (bw > 0u && !JS_IsUndefined(r->view)) {
        size_t boff = 0u, blen = 0u, bpe = 0u, ab_len = 0u;
        JSValue ab = JS_GetTypedArrayBuffer(ctx, r->view, &boff, &blen, &bpe);
        if (JS_IsException(ab)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
            JS_FreeValue(ctx, ctrl_obj);
            return JS_ThrowTypeError(ctx, "BYOB request view buffer is detached");
        }
        uint8_t *ptr = JS_GetArrayBuffer(ctx, &ab_len, ab);
        if (!ptr || boff > ab_len || blen > ab_len - boff || bw > blen) {
            JS_FreeValue(ctx, ab);
            if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
            JS_FreeValue(ctx, ctrl_obj);
            return JS_ThrowTypeError(ctx, "BYOB request view buffer is detached");
        }
        memcpy(d->buf + d->byte_offset + d->bytes_filled, ptr + boff, bw);
        JS_FreeValue(ctx, ab);
    }
    d->bytes_filled += bw;
    rs_byte_ctrl_invalidate_byob_req(ctx, bc);
    if (d->bytes_filled >= d->min_fill || rs_phase(rs) == RS_STATE_CLOSED) {
        PullIntoDesc done_d = rs_byte_ctrl_pop_ppi(bc);
        rs_byte_ctrl_commit_ppi(ctx, ctrl_obj, &done_d);
    }
    rs_byte_ctrl_call_pull_if_needed(ctx, ctrl_obj);
    JS_FreeValue(ctx, ctrl_obj);
    return JS_UNDEFINED;
}

static JSValue rs_req_respond_new_view(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsRsByobRequest *r = cls ? (JsRsByobRequest *)JS_GetOpaque2(ctx, this_val, cls->rs_byob_request) : NULL;
    if (!r) return JS_EXCEPTION;
    if (JS_IsUndefined(r->controller)) return JS_ThrowTypeError(ctx, "BYOB request is already invalidated");
    if (argc < 1) return JS_ThrowTypeError(ctx, "respondWithNewView requires a view");
    int vk = 0; size_t esz = 1u, boff = 0u, blen = 0u, ab_len = 0u;
    uint8_t *ab_ptr = NULL;
    JSValue ab = JS_UNDEFINED;
    if (!inspect_ab_view(ctx, argv[0], &vk, &esz, &ab, &boff, &blen, &ab_ptr, &ab_len)) return JS_EXCEPTION;

    JSValue ctrl_obj = JS_DupValue(ctx, r->controller);
    JsRsByteCtrl *bc = get_rs_byte_ctrl(ctx, ctrl_obj);
    if (!bc || bc->ppi_len == 0u) {
        JS_FreeValue(ctx, ab);
        JS_FreeValue(ctx, ctrl_obj);
        return JS_ThrowTypeError(ctx, "BYOB request has no pending read");
    }
    PullIntoDesc *d = &bc->pending_pull_intos[bc->ppi_head];
    JsReadableStream *rs = unwrap_rs(ctx, bc->stream);
    if (!rs || rs_phase(rs) == RS_STATE_ERRORED) {
        JS_FreeValue(ctx, ab);
        JS_FreeValue(ctx, ctrl_obj);
        return JS_ThrowTypeError(ctx, "stream is errored");
    }
    if (rs_phase(rs) == RS_STATE_CLOSED && blen > 0u) {
        JS_FreeValue(ctx, ab);
        JS_FreeValue(ctx, ctrl_obj);
        return JS_ThrowTypeError(ctx, "new view must be empty on closed stream");
    }
    if ((blen % d->element_size) != 0u) {
        JS_FreeValue(ctx, ab);
        JS_FreeValue(ctx, ctrl_obj);
        return JS_ThrowRangeError(ctx, "new view byteLength must be aligned to element size");
    }
    if (blen > d->byte_length - d->bytes_filled) {
        JS_FreeValue(ctx, ab);
        JS_FreeValue(ctx, ctrl_obj);
        return JS_ThrowRangeError(ctx, "new view exceeds remaining capacity");
    }
    if (blen > 0u) {
        memcpy(d->buf + d->byte_offset + d->bytes_filled, ab_ptr + boff, blen);
    }
    JS_DetachArrayBuffer(ctx, ab);
    JS_FreeValue(ctx, ab);
    d->bytes_filled += blen;
    rs_byte_ctrl_invalidate_byob_req(ctx, bc);
    if (d->bytes_filled >= d->min_fill || rs_phase(rs) == RS_STATE_CLOSED) {
        PullIntoDesc done_d = rs_byte_ctrl_pop_ppi(bc);
        rs_byte_ctrl_commit_ppi(ctx, ctrl_obj, &done_d);
    }
    rs_byte_ctrl_call_pull_if_needed(ctx, ctrl_obj);
    JS_FreeValue(ctx, ctrl_obj);
    return JS_UNDEFINED;
}

/* ---- ReadableStream Cancel ---- */

static JSValue rs_cancel_internal(JSContext *ctx, JSValueConst rs_obj, JSValueConst reason) {
    JsReadableStream *rs = unwrap_rs(ctx, rs_obj);
    if (!rs) return JS_ThrowTypeError(ctx, "Illegal invocation");
    int prev_ph = rs_phase(rs);
    (void)rs_sm_call(&rs->sm_bits, RS_OP_CANCEL, 0u);
    if (prev_ph == RS_STATE_CLOSED) return stream_promise_resolved(ctx, JS_UNDEFINED);
    if (prev_ph == RS_STATE_ERRORED) return stream_promise_rejected(ctx, rs->stored_error);
    JSValue cancel_algo = JS_UNDEFINED;
    JSValue cancel_this = JS_UNDEFINED;
    if (rs_is_byte(rs)) {
        JsRsByteCtrl *bc = get_rs_byte_ctrl(ctx, rs->controller);
        if (bc) {
            cancel_algo = JS_DupValue(ctx, bc->cancel_algo);
            cancel_this = JS_DupValue(ctx, bc->underlying_src);
            rs_byte_ctrl_invalidate_byob_req(ctx, bc);
            byteq_reset(ctx, &bc->queue);
            while (bc->ppi_len > 0u) {
                PullIntoDesc d = rs_byte_ctrl_pop_ppi(bc);
                js_free(ctx, d.buf);
            }
            rs_byte_ctrl_clear_algos(ctx, bc);
        }
    } else {
        JsRsDefaultCtrl *dc = get_rs_def_ctrl(ctx, rs->controller);
        if (dc) {
            cancel_algo = JS_DupValue(ctx, dc->cancel_algo);
            cancel_this = JS_DupValue(ctx, dc->underlying_src);
            qval_reset(ctx, &dc->queue);
            rs_def_ctrl_clear_algos(ctx, dc);
        }
    }
    rs_close_settle_readers(ctx, rs_obj);
    if (JS_IsUndefined(cancel_algo)) {
        JS_FreeValue(ctx, cancel_this);
        return stream_promise_resolved(ctx, JS_UNDEFINED);
    }
    JSValue args[1] = { reason };
    JSValue p = stream_promise_call(ctx, cancel_algo, cancel_this, 1, args);
    JS_FreeValue(ctx, cancel_this);
    JS_FreeValue(ctx, cancel_algo);
    if (JS_IsException(p)) return JS_EXCEPTION;
    JSValue nf = JS_NewCFunction(ctx, noop_fn, "", 0);
    JSValue out = stream_promise_then(ctx, p, nf, JS_UNDEFINED);
    JS_FreeValue(ctx, nf);
    JS_FreeValue(ctx, p);
    return out;
}

/* ---- Readers ---- */

static JSValue rs_def_reader_read(JSContext *ctx, JSValueConst reader_obj) {
    JsRsDefaultReader *dr = get_rs_def_reader(ctx, reader_obj);
    if (!dr) return JS_ThrowTypeError(ctx, "Illegal invocation");
    if (JS_IsUndefined(dr->stream)) {
        JSValue te = make_type_error(ctx, "Reader has been released");
        JSValue p = stream_promise_rejected(ctx, te);
        JS_FreeValue(ctx, te);
        return p;
    }
    JSValue rs_obj = dr->stream;
    JsReadableStream *rs = unwrap_rs(ctx, rs_obj);
    if (!rs) return JS_ThrowTypeError(ctx, "reader lost stream");
    if (rs_phase(rs) == RS_STATE_ERRORED) {
        (void)rs_sm_call(&rs->sm_bits, RS_OP_READ, 1u);
        return stream_promise_rejected(ctx, rs->stored_error);
    }
    if (rs_is_byte(rs)) {
        JsRsByteCtrl *bc = get_rs_byte_ctrl(ctx, rs->controller);
        if (bc && bc->queue.total_bytes > 0u) {
            (void)rs_sm_call(&rs->sm_bits, RS_OP_READ, 1u);
            size_t take = bc->queue.items[bc->queue.head].len;
            ByteItem it = byteq_pop(&bc->queue);
            JSValue view = transfer_buf_to_view(ctx, it.buf, it.len, JS_TYPED_ARRAY_UINT8, 0u, take, 1u);
            if (JS_IsException(view)) return JS_EXCEPTION;
            if (bc->queue.total_bytes == 0u && rs_close_req(rs) && rs_phase(rs) == RS_STATE_READABLE) {
                (void)rs_sm_call(&rs->sm_bits, RS_OP_DRAIN_EMPTY, 0u);
                rs_byte_ctrl_clear_algos(ctx, bc);
                rs_close_settle_readers(ctx, rs_obj);
            } else {
                rs_byte_ctrl_call_pull_if_needed(ctx, rs->controller);
            }
            JSValue res = make_read_result(ctx, view, false);
            JS_FreeValue(ctx, view);
            JSValue p = stream_promise_resolved(ctx, res);
            JS_FreeValue(ctx, res);
            return p;
        }
        if (rs_phase(rs) == RS_STATE_CLOSED) {
            (void)rs_sm_call(&rs->sm_bits, RS_OP_READ, 1u);
            JSValue res = make_read_result(ctx, JS_UNDEFINED, true);
            JSValue p = stream_promise_resolved(ctx, res);
            JS_FreeValue(ctx, res);
            return p;
        }
        if (rs_sm_call(&rs->sm_bits, RS_OP_READ, 0u) < 0) return reject_type_err(ctx, "Cannot read from stream");
        PromCap cap;
        if (!prom_cap_new(ctx, &cap)) {
            (void)rs_sm_call(&rs->sm_bits, RS_OP_FULFILL_READ, 0u);
            return JS_EXCEPTION;
        }
        if (!promq_push(ctx, &dr->reqs, &cap)) {
            (void)rs_sm_call(&rs->sm_bits, RS_OP_FULFILL_READ, 0u);
            prom_cap_free(ctx, &cap);
            return JS_EXCEPTION;
        }
        if (bc && bc->ppi_len > 0u && bc->pending_pull_intos[bc->ppi_head].reader_type == 0) {
            bc->pending_pull_intos[bc->ppi_head].reader_type = 1;
        }
        JSValue ret = JS_DupValue(ctx, cap.promise);
        rs_byte_ctrl_call_pull_if_needed(ctx, rs->controller);
        return ret;
    }
    JsRsDefaultCtrl *dc = get_rs_def_ctrl(ctx, rs->controller);
    if (dc && dc->queue.len > 0u) {
        (void)rs_sm_call(&rs->sm_bits, RS_OP_READ, 1u);
        JSValue chunk = qval_pop(&dc->queue);
        if (dc->queue.len == 0u && rs_close_req(rs) && rs_phase(rs) == RS_STATE_READABLE) {
            (void)rs_sm_call(&rs->sm_bits, RS_OP_DRAIN_EMPTY, 0u);
            rs_def_ctrl_clear_algos(ctx, dc);
            rs_close_settle_readers(ctx, rs_obj);
        } else {
            rs_def_ctrl_call_pull_if_needed(ctx, rs->controller);
        }
        JSValue res = make_read_result(ctx, chunk, false);
        JS_FreeValue(ctx, chunk);
        JSValue p = stream_promise_resolved(ctx, res);
        JS_FreeValue(ctx, res);
        return p;
    }
    if (rs_phase(rs) == RS_STATE_CLOSED) {
        (void)rs_sm_call(&rs->sm_bits, RS_OP_READ, 1u);
        JSValue res = make_read_result(ctx, JS_UNDEFINED, true);
        JSValue p = stream_promise_resolved(ctx, res);
        JS_FreeValue(ctx, res);
        return p;
    }
    if (rs_sm_call(&rs->sm_bits, RS_OP_READ, 0u) < 0) return reject_type_err(ctx, "Cannot read from stream");
    PromCap cap;
    if (!prom_cap_new(ctx, &cap)) {
        (void)rs_sm_call(&rs->sm_bits, RS_OP_FULFILL_READ, 0u);
        return JS_EXCEPTION;
    }
    if (!promq_push(ctx, &dr->reqs, &cap)) {
        (void)rs_sm_call(&rs->sm_bits, RS_OP_FULFILL_READ, 0u);
        prom_cap_free(ctx, &cap);
        return JS_EXCEPTION;
    }
    JSValue ret = JS_DupValue(ctx, cap.promise);
    rs_def_ctrl_call_pull_if_needed(ctx, rs->controller);
    return ret;
}

static JSValue rs_byob_reader_read(JSContext *ctx, JSValueConst reader_obj, JSValueConst view, size_t min_val) {
    JsRsByobReader *br = get_rs_byob_reader(ctx, reader_obj);
    if (!br) return JS_ThrowTypeError(ctx, "Illegal invocation");
    if (JS_IsUndefined(br->stream)) {
        JSValue te = make_type_error(ctx, "Reader has been released");
        JSValue p = stream_promise_rejected(ctx, te);
        JS_FreeValue(ctx, te);
        return p;
    }
    int vk = 0; size_t esz = 1u, boff = 0u, blen = 0u, ab_len = 0u;
    uint8_t *ab_ptr = NULL;
    JSValue ab = JS_UNDEFINED;
    if (!inspect_ab_view(ctx, view, &vk, &esz, &ab, &boff, &blen, &ab_ptr, &ab_len)) {
        JSValue exc = JS_GetException(ctx);
        JSValue p = stream_promise_rejected(ctx, exc);
        JS_FreeValue(ctx, exc);
        return p;
    }
    if (blen == 0u) {
        JS_FreeValue(ctx, ab);
        JSValue te = make_type_error(ctx, "View byteLength must be greater than 0");
        JSValue p = stream_promise_rejected(ctx, te);
        JS_FreeValue(ctx, te);
        return p;
    }
    if (min_val == 0u) min_val = 1u;
    if (esz == 0u || min_val > blen / esz) {
        JS_FreeValue(ctx, ab);
        JSValue re = make_range_error(ctx, "min option exceeds view length");
        JSValue p = stream_promise_rejected(ctx, re);
        JS_FreeValue(ctx, re);
        return p;
    }
    size_t min_bytes = min_val * esz;
    JSValue rs_obj = br->stream;
    JsReadableStream *rs = unwrap_rs(ctx, rs_obj);
    if (!rs) { JS_FreeValue(ctx, ab); return JS_ThrowTypeError(ctx, "reader lost stream"); }
    if (rs_phase(rs) == RS_STATE_ERRORED) {
        (void)rs_sm_call(&rs->sm_bits, RS_OP_BYOB_READ, 1u);
        JS_FreeValue(ctx, ab);
        return stream_promise_rejected(ctx, rs->stored_error);
    }
    uint8_t *copy = (uint8_t *)js_malloc(ctx, ab_len > 0u ? ab_len : 1u);
    if (!copy) { JS_FreeValue(ctx, ab); return JS_ThrowOutOfMemory(ctx); }
    memcpy(copy, ab_ptr, ab_len);
    JS_DetachArrayBuffer(ctx, ab);
    JS_FreeValue(ctx, ab);

    if (rs_phase(rs) == RS_STATE_CLOSED) {
        (void)rs_sm_call(&rs->sm_bits, RS_OP_BYOB_READ, 1u);
        JSValue out_v = transfer_buf_to_view(ctx, copy, ab_len, vk, boff, 0u, esz);
        if (JS_IsException(out_v)) return JS_EXCEPTION;
        JSValue res = make_read_result(ctx, out_v, true);
        JS_FreeValue(ctx, out_v);
        JSValue p = stream_promise_resolved(ctx, res);
        JS_FreeValue(ctx, res);
        return p;
    }

    JsRsByteCtrl *bc = get_rs_byte_ctrl(ctx, rs->controller);
    if (!bc) { js_free(ctx, copy); return JS_ThrowInternalError(ctx, "byte controller missing"); }
    PullIntoDesc d;
    memset(&d, 0, sizeof(d));
    d.buf = copy;
    d.buf_len = ab_len;
    d.byte_offset = boff;
    d.byte_length = blen;
    d.bytes_filled = 0u;
    d.element_size = esz;
    d.min_fill = min_bytes;
    d.view_kind = vk;
    d.reader_type = 2;

    if (bc->queue.total_bytes > 0u) {
        size_t filled = byteq_drain_into(ctx, &bc->queue, d.buf + d.byte_offset, d.byte_length);
        d.bytes_filled = filled;
        if (d.bytes_filled >= d.min_fill) {
            (void)rs_sm_call(&rs->sm_bits, RS_OP_BYOB_READ, 1u);
            if (rs_close_req(rs) && bc->queue.total_bytes == 0u && (d.bytes_filled % d.element_size) != 0u) {
                js_free(ctx, d.buf);
                JSValue te = make_type_error(ctx, "Insufficient bytes to fill view element");
                rs_byte_ctrl_error_internal(ctx, rs->controller, te);
                JSValue p = stream_promise_rejected(ctx, te);
                JS_FreeValue(ctx, te);
                return p;
            }
            size_t aligned = d.bytes_filled - (d.bytes_filled % d.element_size);
            JSValue out_v = transfer_buf_to_view(ctx, d.buf, d.buf_len, d.view_kind, d.byte_offset, aligned, d.element_size);
            if (JS_IsException(out_v)) return JS_EXCEPTION;
            if (bc->queue.total_bytes == 0u && rs_close_req(rs) && rs_phase(rs) == RS_STATE_READABLE) {
                (void)rs_sm_call(&rs->sm_bits, RS_OP_DRAIN_EMPTY, 0u);
                rs_byte_ctrl_clear_algos(ctx, bc);
                rs_close_settle_readers(ctx, rs_obj);
            } else {
                rs_byte_ctrl_call_pull_if_needed(ctx, rs->controller);
            }
            JSValue res = make_read_result(ctx, out_v, false);
            JS_FreeValue(ctx, out_v);
            JSValue p = stream_promise_resolved(ctx, res);
            JS_FreeValue(ctx, res);
            return p;
        }
        if (rs_close_req(rs) && bc->queue.total_bytes == 0u) {
            (void)rs_sm_call(&rs->sm_bits, RS_OP_BYOB_READ, 1u);
            if (d.bytes_filled > 0u && (d.bytes_filled % d.element_size) != 0u) {
                js_free(ctx, d.buf);
                JSValue te = make_type_error(ctx, "Insufficient bytes to fill view element");
                rs_byte_ctrl_error_internal(ctx, rs->controller, te);
                JSValue p = stream_promise_rejected(ctx, te);
                JS_FreeValue(ctx, te);
                return p;
            }
            (void)rs_sm_call(&rs->sm_bits, RS_OP_DRAIN_EMPTY, 0u);
            rs_byte_ctrl_clear_algos(ctx, bc);
            rs_close_settle_readers(ctx, rs_obj);
            JSValue out_v = transfer_buf_to_view(ctx, d.buf, d.buf_len, d.view_kind, d.byte_offset, d.bytes_filled, d.element_size);
            if (JS_IsException(out_v)) return JS_EXCEPTION;
            JSValue res = make_read_result(ctx, out_v, true);
            JS_FreeValue(ctx, out_v);
            JSValue p = stream_promise_resolved(ctx, res);
            JS_FreeValue(ctx, res);
            return p;
        }
    }
    if (rs_sm_call(&rs->sm_bits, RS_OP_BYOB_READ, 0u) < 0) {
        js_free(ctx, d.buf);
        return reject_type_err(ctx, "Cannot read from byte stream");
    }
    PromCap cap;
    if (!prom_cap_new(ctx, &cap)) {
        (void)rs_sm_call(&rs->sm_bits, RS_OP_FULFILL_BYOB, 0u);
        js_free(ctx, d.buf);
        return JS_EXCEPTION;
    }
    if (!promq_push(ctx, &br->reqs, &cap)) {
        (void)rs_sm_call(&rs->sm_bits, RS_OP_FULFILL_BYOB, 0u);
        prom_cap_free(ctx, &cap);
        js_free(ctx, d.buf);
        return JS_EXCEPTION;
    }
    if (!rs_byte_ctrl_push_ppi(ctx, bc, &d)) {
        (void)rs_sm_call(&rs->sm_bits, RS_OP_FULFILL_BYOB, 0u);
        (void)promq_pop(&br->reqs);
        prom_cap_free(ctx, &cap);
        return JS_EXCEPTION;
    }
    JSValue ret = JS_DupValue(ctx, cap.promise);
    rs_byte_ctrl_call_pull_if_needed(ctx, rs->controller);
    return ret;
}

static void rs_reader_release_common(
    JSContext *ctx, JSValue *stream, PromCap *closed, PromCapQueue *reqs
) {
    if (JS_IsUndefined(*stream)) return;
    JsReadableStream *rs = unwrap_rs(ctx, *stream);
    JSValue rel_err = make_type_error(ctx, "Reader lock was released");
    if (rs && rs_phase(rs) == RS_STATE_READABLE) {
        prom_call_settle(ctx, closed->reject, rel_err);
    } else {
        PromCap nc;
        if (prom_cap_new(ctx, &nc)) {
            prom_call_settle(ctx, nc.reject, rel_err);
            prom_cap_free(ctx, closed);
            *closed = nc;
        }
    }
    stream_promise_mark_handled(ctx, closed->promise);
    promq_reject_all(ctx, reqs, rel_err);
    JS_FreeValue(ctx, rel_err);
    if (rs) {
        (void)rs_sm_call(&rs->sm_bits, RS_OP_RELEASE_LOCK, 0u);
        JS_FreeValue(ctx, rs->reader);
        rs->reader = JS_UNDEFINED;
    }
    JS_FreeValue(ctx, *stream);
    *stream = JS_UNDEFINED;
}

static void rs_def_reader_release_internal(JSContext *ctx, JSValueConst reader_obj) {
    JsRsDefaultReader *dr = get_rs_def_reader(ctx, reader_obj);
    if (!dr) return;
    rs_reader_release_common(ctx, &dr->stream, &dr->closed, &dr->reqs);
}

static void rs_byob_reader_release_internal(JSContext *ctx, JSValueConst reader_obj) {
    JsRsByobReader *br = get_rs_byob_reader(ctx, reader_obj);
    if (!br) return;
    rs_reader_release_common(ctx, &br->stream, &br->closed, &br->reqs);
}

static JSValue rs_def_reader_new(JSContext *ctx, JSValueConst rs_obj) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsReadableStream *rs = unwrap_rs(ctx, rs_obj);
    if (!cls || !rs) return JS_ThrowTypeError(ctx, "Expected a ReadableStream");
    if (rs_sm_call(&rs->sm_bits, RS_OP_LOCK_DEFAULT, 0u) < 0) return JS_ThrowTypeError(ctx, "ReadableStream is locked to a reader");
    JSValue proto = jam_web_get_cached_proto(ctx, GID_RS_DEFAULT_READER);
    if (JS_IsException(proto)) { (void)rs_sm_call(&rs->sm_bits, RS_OP_RELEASE_LOCK, 0u); return JS_EXCEPTION; }
    JSValue obj = JS_NewObjectProtoClass(ctx, proto, cls->rs_default_reader);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) { (void)rs_sm_call(&rs->sm_bits, RS_OP_RELEASE_LOCK, 0u); return JS_EXCEPTION; }
    JsRsDefaultReader *dr = (JsRsDefaultReader *)js_mallocz(ctx, sizeof(*dr));
    if (!dr) { (void)rs_sm_call(&rs->sm_bits, RS_OP_RELEASE_LOCK, 0u); JS_FreeValue(ctx, obj); return JS_ThrowOutOfMemory(ctx); }
    prom_cap_init_undef(&dr->closed);
    if (!prom_cap_new(ctx, &dr->closed)) { (void)rs_sm_call(&rs->sm_bits, RS_OP_RELEASE_LOCK, 0u); js_free(ctx, dr); JS_FreeValue(ctx, obj); return JS_EXCEPTION; }
    dr->stream = JS_DupValue(ctx, rs_obj);
    JS_SetOpaque(obj, dr);
    rs->reader = JS_DupValue(ctx, obj);
    int ph = rs_phase(rs);
    if (ph == RS_STATE_CLOSED) {
        prom_call_settle(ctx, dr->closed.resolve, JS_UNDEFINED);
    } else if (ph == RS_STATE_ERRORED) {
        prom_call_settle(ctx, dr->closed.reject, rs->stored_error);
        stream_promise_mark_handled(ctx, dr->closed.promise);
    }
    return obj;
}

static JSValue rs_byob_reader_new(JSContext *ctx, JSValueConst rs_obj) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsReadableStream *rs = unwrap_rs(ctx, rs_obj);
    if (!cls || !rs) return JS_ThrowTypeError(ctx, "Expected a ReadableStream");
    if (!rs_is_byte(rs)) return JS_ThrowTypeError(ctx, "ReadableStream is not a byte stream");
    if (rs_sm_call(&rs->sm_bits, RS_OP_LOCK_BYOB, 0u) < 0) return JS_ThrowTypeError(ctx, "ReadableStream is locked to a reader");
    JSValue proto = jam_web_get_cached_proto(ctx, GID_RS_BYOB_READER);
    if (JS_IsException(proto)) { (void)rs_sm_call(&rs->sm_bits, RS_OP_RELEASE_LOCK, 0u); return JS_EXCEPTION; }
    JSValue obj = JS_NewObjectProtoClass(ctx, proto, cls->rs_byob_reader);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) { (void)rs_sm_call(&rs->sm_bits, RS_OP_RELEASE_LOCK, 0u); return JS_EXCEPTION; }
    JsRsByobReader *br = (JsRsByobReader *)js_mallocz(ctx, sizeof(*br));
    if (!br) { (void)rs_sm_call(&rs->sm_bits, RS_OP_RELEASE_LOCK, 0u); JS_FreeValue(ctx, obj); return JS_ThrowOutOfMemory(ctx); }
    prom_cap_init_undef(&br->closed);
    if (!prom_cap_new(ctx, &br->closed)) { (void)rs_sm_call(&rs->sm_bits, RS_OP_RELEASE_LOCK, 0u); js_free(ctx, br); JS_FreeValue(ctx, obj); return JS_EXCEPTION; }
    br->stream = JS_DupValue(ctx, rs_obj);
    JS_SetOpaque(obj, br);
    rs->reader = JS_DupValue(ctx, obj);
    int ph = rs_phase(rs);
    if (ph == RS_STATE_CLOSED) {
        prom_call_settle(ctx, br->closed.resolve, JS_UNDEFINED);
    } else if (ph == RS_STATE_ERRORED) {
        prom_call_settle(ctx, br->closed.reject, rs->stored_error);
        stream_promise_mark_handled(ctx, br->closed.promise);
    }
    return obj;
}

static JSValue rs_dr_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    (void)new_target;
    if (argc < 1) return JS_ThrowTypeError(ctx, "ReadableStreamDefaultReader requires 1 argument");
    return rs_def_reader_new(ctx, argv[0]);
}
static JSValue rs_br_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    (void)new_target;
    if (argc < 1) return JS_ThrowTypeError(ctx, "ReadableStreamBYOBReader requires 1 argument");
    return rs_byob_reader_new(ctx, argv[0]);
}

static JSValue rs_dr_get_closed(JSContext *ctx, JSValueConst this_val) {
    JsRsDefaultReader *dr = get_rs_def_reader(ctx, this_val);
    if (!dr) return reject_type_err(ctx, "Illegal invocation");
    return JS_DupValue(ctx, dr->closed.promise);
}
static JSValue rs_dr_cancel(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    JsRsDefaultReader *dr = get_rs_def_reader(ctx, this_val);
    if (!dr) return reject_type_err(ctx, "Illegal invocation");
    if (JS_IsUndefined(dr->stream)) return reject_type_err(ctx, "Reader has been released");
    return rs_cancel_internal(ctx, dr->stream, argc >= 1 ? argv[0] : JS_UNDEFINED);
}
static JSValue rs_dr_read_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    if (!get_rs_def_reader(ctx, this_val)) return reject_type_err(ctx, "Illegal invocation");
    return rs_def_reader_read(ctx, this_val);
}
static JSValue rs_dr_release_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsRsDefaultReader *dr = cls ? (JsRsDefaultReader *)JS_GetOpaque2(ctx, this_val, cls->rs_default_reader) : NULL;
    if (!dr) return JS_EXCEPTION;
    rs_def_reader_release_internal(ctx, this_val);
    return JS_UNDEFINED;
}

static JSValue rs_br_get_closed(JSContext *ctx, JSValueConst this_val) {
    JsRsByobReader *br = get_rs_byob_reader(ctx, this_val);
    if (!br) return reject_type_err(ctx, "Illegal invocation");
    return JS_DupValue(ctx, br->closed.promise);
}
static JSValue rs_br_cancel(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    JsRsByobReader *br = get_rs_byob_reader(ctx, this_val);
    if (!br) return reject_type_err(ctx, "Illegal invocation");
    if (JS_IsUndefined(br->stream)) return reject_type_err(ctx, "Reader has been released");
    return rs_cancel_internal(ctx, br->stream, argc >= 1 ? argv[0] : JS_UNDEFINED);
}
static JSValue rs_br_read_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (!get_rs_byob_reader(ctx, this_val)) return reject_type_err(ctx, "Illegal invocation");
    if (argc < 1) return reject_type_err(ctx, "ReadableStreamBYOBReader.read requires a view");
    size_t min_val = 1u;
    if (argc >= 2 && is_obj_or_fn(ctx, argv[1])) {
        JSValue mv = JS_GetPropertyStr(ctx, argv[1], "min");
        if (JS_IsException(mv)) return JS_EXCEPTION;
        if (!JS_IsUndefined(mv)) {
            double md = 0.0;
            if (JS_ToFloat64(ctx, &md, mv) != 0) { JS_FreeValue(ctx, mv); return JS_EXCEPTION; }
            JS_FreeValue(ctx, mv);
            if (isnan(md) || isinf(md) || !(md >= 1.0) || !(md < (double)SIZE_MAX)) {
                JSValue te = make_type_error(ctx, "min option must be a positive integer");
                JSValue p = stream_promise_rejected(ctx, te);
                JS_FreeValue(ctx, te);
                return p;
            }
            min_val = (size_t)md;
        } else {
            JS_FreeValue(ctx, mv);
        }
    }
    return rs_byob_reader_read(ctx, this_val, argv[0], min_val);
}
static JSValue rs_br_release_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsRsByobReader *br = cls ? (JsRsByobReader *)JS_GetOpaque2(ctx, this_val, cls->rs_byob_reader) : NULL;
    if (!br) return JS_EXCEPTION;
    rs_byob_reader_release_internal(ctx, this_val);
    return JS_UNDEFINED;
}

/* ---- ReadableStream Constructor & Core Factories ---- */

static JSValue rs_def_start_ok(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JsRsDefaultCtrl *c = get_rs_def_ctrl(ctx, func_data[0]);
    if (!c) return JS_UNDEFINED;
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (!rs) return JS_UNDEFINED;
    (void)rs_sm_call(&rs->sm_bits, RS_OP_START_COMPLETE, (c->hwm - c->queue.total_size) > 0.0 ? 1u : 0u);
    rs_def_ctrl_call_pull_if_needed(ctx, func_data[0]);
    return JS_UNDEFINED;
}
static JSValue rs_def_start_err(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    rs_def_ctrl_error_internal(ctx, func_data[0], argc >= 1 ? argv[0] : JS_UNDEFINED);
    return JS_UNDEFINED;
}
static JSValue rs_byte_start_ok(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JsRsByteCtrl *c = get_rs_byte_ctrl(ctx, func_data[0]);
    if (!c) return JS_UNDEFINED;
    JsReadableStream *rs = unwrap_rs(ctx, c->stream);
    if (!rs) return JS_UNDEFINED;
    (void)rs_sm_call(&rs->sm_bits, RS_OP_START_COMPLETE, (c->hwm - (double)c->queue.total_bytes) > 0.0 ? 1u : 0u);
    rs_byte_ctrl_call_pull_if_needed(ctx, func_data[0]);
    return JS_UNDEFINED;
}
static JSValue rs_byte_start_err(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    rs_byte_ctrl_error_internal(ctx, func_data[0], argc >= 1 ? argv[0] : JS_UNDEFINED);
    return JS_UNDEFINED;
}

static JSValue rs_create_internal(
    JSContext *ctx, JSValueConst proto,
    JSValueConst underlying_src,
    JSValueConst start_fn, JSValueConst pull_fn, JSValueConst cancel_fn,
    double hwm, JSValueConst size_fn, bool is_byte, bool has_aa, size_t aa_size
) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls) return JS_ThrowInternalError(ctx, "web context missing");
    JSValue rs_obj = JS_NewObjectProtoClass(ctx, proto, cls->readable_stream);
    if (JS_IsException(rs_obj)) return JS_EXCEPTION;
    JsReadableStream *rs = (JsReadableStream *)js_mallocz(ctx, sizeof(*rs));
    if (!rs) { JS_FreeValue(ctx, rs_obj); return JS_ThrowOutOfMemory(ctx); }
    (void)rs_sm_call(&rs->sm_bits, RS_OP_NEW, is_byte ? 1u : 0u);
    rs->stored_error = JS_UNDEFINED;
    rs->controller = JS_UNDEFINED;
    rs->reader = JS_UNDEFINED;
    JS_SetOpaque(rs_obj, rs);

    if (is_byte) {
        JSValue cproto = jam_web_get_cached_proto(ctx, GID_RS_BYTE_CONTROLLER);
        if (JS_IsException(cproto)) { JS_FreeValue(ctx, rs_obj); return JS_EXCEPTION; }
        JSValue ctrl_obj = JS_NewObjectProtoClass(ctx, cproto, cls->rs_byte_controller);
        JS_FreeValue(ctx, cproto);
        if (JS_IsException(ctrl_obj)) { JS_FreeValue(ctx, rs_obj); return JS_EXCEPTION; }
        JsRsByteCtrl *bc = (JsRsByteCtrl *)js_mallocz(ctx, sizeof(*bc));
        if (!bc) { JS_FreeValue(ctx, ctrl_obj); JS_FreeValue(ctx, rs_obj); return JS_ThrowOutOfMemory(ctx); }
        bc->stream = JS_DupValue(ctx, rs_obj);
        bc->hwm = hwm;
        bc->has_auto_alloc = has_aa ? 1u : 0u;
        bc->auto_alloc_size = aa_size;
        bc->pull_algo = JS_DupValue(ctx, pull_fn);
        bc->cancel_algo = JS_DupValue(ctx, cancel_fn);
        bc->underlying_src = JS_DupValue(ctx, underlying_src);
        bc->byob_request = JS_UNDEFINED;
        JS_SetOpaque(ctrl_obj, bc);
        rs->controller = ctrl_obj;

        JSValue start_rv = JS_UNDEFINED;
        if (JS_IsFunction(ctx, start_fn)) {
            JSValue args[1] = { ctrl_obj };
            start_rv = JS_Call(ctx, start_fn, underlying_src, 1, args);
            if (JS_IsException(start_rv)) { JS_FreeValue(ctx, rs_obj); return JS_EXCEPTION; }
        }
        JSValue sp = stream_promise_resolved(ctx, start_rv);
        JS_FreeValue(ctx, start_rv);
        JSValue d = ctrl_obj;
        chain_promise_then_discard(ctx, sp, rs_byte_start_ok, 0, rs_byte_start_err, 1, 1, &d);
        JS_FreeValue(ctx, sp);
    } else {
        JSValue cproto = jam_web_get_cached_proto(ctx, GID_RS_DEFAULT_CONTROLLER);
        if (JS_IsException(cproto)) { JS_FreeValue(ctx, rs_obj); return JS_EXCEPTION; }
        JSValue ctrl_obj = JS_NewObjectProtoClass(ctx, cproto, cls->rs_default_controller);
        JS_FreeValue(ctx, cproto);
        if (JS_IsException(ctrl_obj)) { JS_FreeValue(ctx, rs_obj); return JS_EXCEPTION; }
        JsRsDefaultCtrl *dc = (JsRsDefaultCtrl *)js_mallocz(ctx, sizeof(*dc));
        if (!dc) { JS_FreeValue(ctx, ctrl_obj); JS_FreeValue(ctx, rs_obj); return JS_ThrowOutOfMemory(ctx); }
        dc->stream = JS_DupValue(ctx, rs_obj);
        dc->hwm = hwm;
        dc->size_algo = JS_DupValue(ctx, size_fn);
        dc->pull_algo = JS_DupValue(ctx, pull_fn);
        dc->cancel_algo = JS_DupValue(ctx, cancel_fn);
        dc->underlying_src = JS_DupValue(ctx, underlying_src);
        JS_SetOpaque(ctrl_obj, dc);
        rs->controller = ctrl_obj;

        JSValue start_rv = JS_UNDEFINED;
        if (JS_IsFunction(ctx, start_fn)) {
            JSValue args[1] = { ctrl_obj };
            start_rv = JS_Call(ctx, start_fn, underlying_src, 1, args);
            if (JS_IsException(start_rv)) { JS_FreeValue(ctx, rs_obj); return JS_EXCEPTION; }
        }
        JSValue sp = stream_promise_resolved(ctx, start_rv);
        JS_FreeValue(ctx, start_rv);
        JSValue d = ctrl_obj;
        chain_promise_then_discard(ctx, sp, rs_def_start_ok, 0, rs_def_start_err, 1, 1, &d);
        JS_FreeValue(ctx, sp);
    }
    return rs_obj;
}

static JSValue rs_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    JSValueConst src = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JSValueConst strat = argc >= 2 ? argv[1] : JS_UNDEFINED;
    if (!JS_IsUndefined(src) && !is_obj_or_fn(ctx, src)) {
        return JS_ThrowTypeError(ctx, "underlyingSource must be an object");
    }
    if (!JS_IsUndefined(strat) && !JS_IsNull(strat) && !is_obj_or_fn(ctx, strat)) {
        return JS_ThrowTypeError(ctx, "strategy must be an object");
    }

    JSValue size_fn = JS_UNDEFINED;
    JSValue strat_hwm_v = JS_UNDEFINED;
    if (!extract_size_algo(ctx, strat, &size_fn)) return JS_EXCEPTION;
    if (!extract_dict_prop(ctx, strat, "highWaterMark", &strat_hwm_v)) {
        JS_FreeValue(ctx, size_fn);
        return JS_EXCEPTION;
    }

    JSValue type_v = JS_UNDEFINED;
    if (!extract_dict_prop(ctx, src, "type", &type_v)) {
        JS_FreeValue(ctx, size_fn); JS_FreeValue(ctx, strat_hwm_v);
        return JS_EXCEPTION;
    }
    bool is_byte = false;
    if (!JS_IsUndefined(type_v)) {
        const char *ts = JS_ToCString(ctx, type_v);
        JS_FreeValue(ctx, type_v);
        if (!ts) { JS_FreeValue(ctx, size_fn); JS_FreeValue(ctx, strat_hwm_v); return JS_EXCEPTION; }
        if (strcmp(ts, "bytes") == 0) is_byte = true;
        else { JS_FreeCString(ctx, ts); JS_FreeValue(ctx, size_fn); JS_FreeValue(ctx, strat_hwm_v); return JS_ThrowTypeError(ctx, "Invalid ReadableStream type"); }
        JS_FreeCString(ctx, ts);
    }

    JSValue start_fn = JS_UNDEFINED, pull_fn = JS_UNDEFINED, cancel_fn = JS_UNDEFINED;
    if (!extract_method_opt(ctx, src, "start", &start_fn) ||
        !extract_method_opt(ctx, src, "pull", &pull_fn) ||
        !extract_method_opt(ctx, src, "cancel", &cancel_fn)) {
        JS_FreeValue(ctx, start_fn); JS_FreeValue(ctx, pull_fn); JS_FreeValue(ctx, cancel_fn);
        JS_FreeValue(ctx, size_fn); JS_FreeValue(ctx, strat_hwm_v);
        return JS_EXCEPTION;
    }

    bool has_aa = false;
    size_t aa_size = 0u;
    double hwm = is_byte ? 0.0 : 1.0;
    if (is_byte) {
        JSValue aav = JS_UNDEFINED;
        if (!extract_dict_prop(ctx, src, "autoAllocateChunkSize", &aav)) {
            JS_FreeValue(ctx, start_fn); JS_FreeValue(ctx, pull_fn); JS_FreeValue(ctx, cancel_fn);
            JS_FreeValue(ctx, size_fn); JS_FreeValue(ctx, strat_hwm_v);
            return JS_EXCEPTION;
        }
        if (!JS_IsUndefined(aav)) {
            double aad = 0.0;
            if (JS_ToFloat64(ctx, &aad, aav) != 0) {
                JS_FreeValue(ctx, aav); JS_FreeValue(ctx, start_fn); JS_FreeValue(ctx, pull_fn); JS_FreeValue(ctx, cancel_fn);
                JS_FreeValue(ctx, size_fn); JS_FreeValue(ctx, strat_hwm_v);
                return JS_EXCEPTION;
            }
            JS_FreeValue(ctx, aav);
            if (isnan(aad) || isinf(aad) || !(aad >= 1.0) || aad > (double)SIZE_MAX || floor(aad) != aad) {
                JS_FreeValue(ctx, start_fn); JS_FreeValue(ctx, pull_fn); JS_FreeValue(ctx, cancel_fn);
                JS_FreeValue(ctx, size_fn); JS_FreeValue(ctx, strat_hwm_v);
                return JS_ThrowRangeError(ctx, "autoAllocateChunkSize must be positive integer");
            }
            has_aa = true;
            aa_size = (size_t)aad;
        }
        if (!JS_IsUndefined(size_fn)) {
            JS_FreeValue(ctx, start_fn); JS_FreeValue(ctx, pull_fn); JS_FreeValue(ctx, cancel_fn);
            JS_FreeValue(ctx, size_fn); JS_FreeValue(ctx, strat_hwm_v);
            return JS_ThrowRangeError(ctx, "Byte streams cannot have a strategy size function");
        }
    }
    if (!JS_IsUndefined(strat_hwm_v)) {
        double hd = 0.0;
        int rc = JS_ToFloat64(ctx, &hd, strat_hwm_v);
        JS_FreeValue(ctx, strat_hwm_v);
        if (rc != 0) {
            JS_FreeValue(ctx, start_fn); JS_FreeValue(ctx, pull_fn); JS_FreeValue(ctx, cancel_fn);
            JS_FreeValue(ctx, size_fn);
            return JS_EXCEPTION;
        }
        if (jam_web_stream_validate_hwm(hd) != WEB_RC_OK) {
            JS_FreeValue(ctx, start_fn); JS_FreeValue(ctx, pull_fn); JS_FreeValue(ctx, cancel_fn);
            JS_FreeValue(ctx, size_fn);
            return JS_ThrowRangeError(ctx, "Invalid highWaterMark");
        }
        hwm = hd;
    }

    JSValue proto = jam_web_resolve_subclass_proto(ctx, new_target, GID_READABLE_STREAM);
    if (JS_IsException(proto)) {
        JS_FreeValue(ctx, start_fn); JS_FreeValue(ctx, pull_fn); JS_FreeValue(ctx, cancel_fn); JS_FreeValue(ctx, size_fn);
        return JS_EXCEPTION;
    }
    JSValue rs = rs_create_internal(ctx, proto, src, start_fn, pull_fn, cancel_fn, hwm, size_fn, is_byte, has_aa, aa_size);
    JS_FreeValue(ctx, proto);
    JS_FreeValue(ctx, start_fn);
    JS_FreeValue(ctx, pull_fn);
    JS_FreeValue(ctx, cancel_fn);
    JS_FreeValue(ctx, size_fn);
    return rs;
}

/* ---- ReadableStream.prototype methods: locked, cancel, getReader, tee, pipeTo, pipeThrough, values, from ---- */

static JSValue rs_get_locked(JSContext *ctx, JSValueConst this_val) {
    JsReadableStream *rs = unwrap_rs(ctx, this_val);
    if (!rs) return JS_ThrowTypeError(ctx, "Illegal invocation");
    return JS_NewBool(ctx, !JS_IsUndefined(rs->reader));
}

static JSValue rs_cancel_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    JsReadableStream *rs = unwrap_rs(ctx, this_val);
    if (!rs) return reject_type_err(ctx, "Illegal invocation");
    if (!JS_IsUndefined(rs->reader)) return reject_type_err(ctx, "Cannot cancel a locked ReadableStream");
    return rs_cancel_internal(ctx, this_val, argc >= 1 ? argv[0] : JS_UNDEFINED);
}

static JSValue rs_get_reader_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    JsReadableStream *rs = unwrap_rs(ctx, this_val);
    if (!rs) return JS_ThrowTypeError(ctx, "Illegal invocation");
    bool byob = false;
    if (argc >= 1 && !JS_IsUndefined(argv[0])) {
        int has_opts = jam_web_check_dict(ctx, argv[0], "options");
        if (has_opts < 0) return JS_EXCEPTION;
        if (has_opts > 0) {
            JSValue mv = JS_GetPropertyStr(ctx, argv[0], "mode");
            if (JS_IsException(mv)) return JS_EXCEPTION;
            if (!JS_IsUndefined(mv)) {
                const char *ms = JS_ToCString(ctx, mv);
                JS_FreeValue(ctx, mv);
                if (!ms) return JS_EXCEPTION;
                if (strcmp(ms, "byob") == 0) byob = true;
                else { JS_FreeCString(ctx, ms); return JS_ThrowTypeError(ctx, "Invalid reader mode"); }
                JS_FreeCString(ctx, ms);
            }
        }
    }
    return byob ? rs_byob_reader_new(ctx, this_val) : rs_def_reader_new(ctx, this_val);
}

/* ---- tee() ---- */

typedef struct TeeState {
    JSValue reader;
    JSValue b1;
    JSValue b2;
    uint8_t reading;
    uint8_t read_again;
    uint8_t c1;
    uint8_t c2;
    JSValue r1;
    JSValue r2;
    PromCap cancel_cap;
} TeeState;

static TeeState *get_tee_state(JSContext *ctx, JSValueConst v) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return (cls && JS_IsObject(v)) ? (TeeState *)JS_GetOpaque(v, cls->rs_tee_state) : NULL;
}

static void tee_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    TeeState *t = (TeeState *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!t) return;
    JS_MarkValue(rt, t->reader, mf);
    JS_MarkValue(rt, t->b1, mf);
    JS_MarkValue(rt, t->b2, mf);
    JS_MarkValue(rt, t->r1, mf);
    JS_MarkValue(rt, t->r2, mf);
    prom_cap_mark(rt, &t->cancel_cap, mf);
}
static void tee_fin(JSRuntime *rt, JSValue val) {
    TeeState *t = (TeeState *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!t) return;
    JS_FreeValueRT(rt, t->reader);
    JS_FreeValueRT(rt, t->b1);
    JS_FreeValueRT(rt, t->b2);
    JS_FreeValueRT(rt, t->r1);
    JS_FreeValueRT(rt, t->r2);
    prom_cap_free_rt(rt, &t->cancel_cap);
    js_free_rt(rt, t);
}

static JSValue tee_pull_cb(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
);

static JSValue tee_read_ok(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    TeeState *t = get_tee_state(ctx, func_data[0]);
    if (!t) return JS_UNDEFINED;
    t->reading = 0u;
    JSValueConst res = argc >= 1 ? argv[0] : JS_UNDEFINED;
    bool done = false;
    if (!get_prop_bool(ctx, res, "done", &done)) {
        JSValue exc = JS_GetException(ctx);
        JsReadableStream *s1 = unwrap_rs(ctx, t->b1);
        if (s1 && rs_phase(s1) == RS_STATE_READABLE) rs_def_ctrl_error_internal(ctx, s1->controller, exc);
        JsReadableStream *s2 = unwrap_rs(ctx, t->b2);
        if (s2 && rs_phase(s2) == RS_STATE_READABLE) rs_def_ctrl_error_internal(ctx, s2->controller, exc);
        if (!t->c1 || !t->c2) {
            prom_call_settle(ctx, t->cancel_cap.resolve, JS_UNDEFINED);
        }
        JS_FreeValue(ctx, exc);
        return JS_UNDEFINED;
    }
    if (done) {
        if (!t->c1) {
            JsReadableStream *s1 = unwrap_rs(ctx, t->b1);
            if (s1 && rs_phase(s1) == RS_STATE_READABLE) rs_def_ctrl_close_internal(ctx, s1->controller);
        }
        if (!t->c2) {
            JsReadableStream *s2 = unwrap_rs(ctx, t->b2);
            if (s2 && rs_phase(s2) == RS_STATE_READABLE) rs_def_ctrl_close_internal(ctx, s2->controller);
        }
        if (!t->c1 || !t->c2) {
            prom_call_settle(ctx, t->cancel_cap.resolve, JS_UNDEFINED);
        }
        return JS_UNDEFINED;
    }
    JSValue val = JS_GetPropertyStr(ctx, res, "value");
    if (!t->c1) {
        JsReadableStream *s1 = unwrap_rs(ctx, t->b1);
        if (s1 && rs_phase(s1) == RS_STATE_READABLE) {
            if (!rs_def_ctrl_enqueue_internal(ctx, s1->controller, val)) {
                if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
            }
        }
    }
    if (!t->c2) {
        JsReadableStream *s2 = unwrap_rs(ctx, t->b2);
        if (s2 && rs_phase(s2) == RS_STATE_READABLE) {
            if (!rs_def_ctrl_enqueue_internal(ctx, s2->controller, val)) {
                if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
            }
        }
    }
    JS_FreeValue(ctx, val);
    if (t->read_again) {
        t->read_again = 0u;
        return tee_pull_cb(ctx, JS_UNDEFINED, 0, NULL, 0, func_data);
    }
    return JS_UNDEFINED;
}

static JSValue tee_read_err(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    TeeState *t = get_tee_state(ctx, func_data[0]);
    if (!t) return JS_UNDEFINED;
    t->reading = 0u;
    JSValueConst err = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JsReadableStream *s1 = unwrap_rs(ctx, t->b1);
    if (s1 && rs_phase(s1) == RS_STATE_READABLE) rs_def_ctrl_error_internal(ctx, s1->controller, err);
    JsReadableStream *s2 = unwrap_rs(ctx, t->b2);
    if (s2 && rs_phase(s2) == RS_STATE_READABLE) rs_def_ctrl_error_internal(ctx, s2->controller, err);
    if (!t->c1 || !t->c2) {
        prom_call_settle(ctx, t->cancel_cap.resolve, JS_UNDEFINED);
    }
    return JS_UNDEFINED;
}

static JSValue tee_pull_cb(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    TeeState *t = get_tee_state(ctx, func_data[0]);
    if (!t) return JS_UNDEFINED;
    if (t->reading) {
        t->read_again = 1u;
        return JS_UNDEFINED;
    }
    t->reading = 1u;
    JSValue p = rs_def_reader_read(ctx, t->reader);
    if (JS_IsException(p)) { JS_FreeValue(ctx, JS_GetException(ctx)); t->reading = 0u; return JS_UNDEFINED; }
    chain_promise_then_discard(ctx, p, tee_read_ok, 1, tee_read_err, 1, 1, func_data);
    JS_FreeValue(ctx, p);
    return JS_UNDEFINED;
}

static JSValue tee_cancel_cb(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val;
    TeeState *t = get_tee_state(ctx, func_data[0]);
    if (!t) return JS_UNDEFINED;
    JSValueConst reason = argc >= 1 ? argv[0] : JS_UNDEFINED;
    if (magic == 0) {
        t->c1 = 1u;
        JS_FreeValue(ctx, t->r1);
        t->r1 = JS_DupValue(ctx, reason);
    } else {
        t->c2 = 1u;
        JS_FreeValue(ctx, t->r2);
        t->r2 = JS_DupValue(ctx, reason);
    }
    if (t->c1 && t->c2) {
        JSValue pair = JS_NewArray(ctx);
        (void)JS_DefinePropertyValueUint32(ctx, pair, 0, JS_DupValue(ctx, t->r1), JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueUint32(ctx, pair, 1, JS_DupValue(ctx, t->r2), JS_PROP_C_W_E);
        JsRsDefaultReader *dr = get_rs_def_reader(ctx, t->reader);
        JSValue cp = dr ? rs_cancel_internal(ctx, dr->stream, pair) : stream_promise_resolved(ctx, JS_UNDEFINED);
        JS_FreeValue(ctx, pair);
        JSValue ch = stream_promise_then(ctx, cp, t->cancel_cap.resolve, t->cancel_cap.reject);
        JS_FreeValue(ctx, ch);
        JS_FreeValue(ctx, cp);
    }
    return JS_DupValue(ctx, t->cancel_cap.promise);
}

static JSValue rs_tee_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsReadableStream *rs = unwrap_rs(ctx, this_val);
    if (!cls || !rs) return JS_ThrowTypeError(ctx, "Illegal invocation");
    JSValue reader = rs_def_reader_new(ctx, this_val);
    if (JS_IsException(reader)) return JS_EXCEPTION;
    JSValue st_obj = JS_NewObjectClass(ctx, cls->rs_tee_state);
    if (JS_IsException(st_obj)) { JS_FreeValue(ctx, reader); return JS_EXCEPTION; }
    TeeState *t = (TeeState *)js_mallocz(ctx, sizeof(*t));
    if (!t) { JS_FreeValue(ctx, st_obj); JS_FreeValue(ctx, reader); return JS_ThrowOutOfMemory(ctx); }
    t->reader = reader;
    t->b1 = JS_UNDEFINED;
    t->b2 = JS_UNDEFINED;
    t->r1 = JS_UNDEFINED;
    t->r2 = JS_UNDEFINED;
    prom_cap_init_undef(&t->cancel_cap);
    if (!prom_cap_new(ctx, &t->cancel_cap)) {
        rs_def_reader_release_internal(ctx, reader);
        JS_FreeValue(ctx, reader);
        js_free(ctx, t);
        JS_FreeValue(ctx, st_obj);
        return JS_EXCEPTION;
    }
    JS_SetOpaque(st_obj, t);

    JSValue pull_fn = JS_NewCFunctionData2(ctx, tee_pull_cb, "pull", 0, 0, 1, &st_obj);
    JSValue c1_fn = JS_NewCFunctionData2(ctx, tee_cancel_cb, "cancel", 1, 0, 1, &st_obj);
    JSValue c2_fn = JS_NewCFunctionData2(ctx, tee_cancel_cb, "cancel", 1, 1, 1, &st_obj);
    JSValue rs_proto = jam_web_get_cached_proto(ctx, GID_READABLE_STREAM);
    t->b1 = rs_create_internal(ctx, rs_proto, JS_UNDEFINED, JS_UNDEFINED, pull_fn, c1_fn, 1.0, JS_UNDEFINED, false, false, 0u);
    t->b2 = rs_create_internal(ctx, rs_proto, JS_UNDEFINED, JS_UNDEFINED, pull_fn, c2_fn, 1.0, JS_UNDEFINED, false, false, 0u);
    JsRsDefaultReader *dr = get_rs_def_reader(ctx, t->reader);
    if (dr) {
        JSValue err_fn = JS_NewCFunctionData2(ctx, tee_read_err, "", 1, 0, 1, &st_obj);
        JSValue ch = stream_promise_then(ctx, dr->closed.promise, JS_UNDEFINED, err_fn);
        JS_FreeValue(ctx, ch);
        JS_FreeValue(ctx, err_fn);
    }
    bool failed = JS_IsException(t->b1) || JS_IsException(t->b2);
    JSValue b1_out = failed ? JS_UNDEFINED : JS_DupValue(ctx, t->b1);
    JSValue b2_out = failed ? JS_UNDEFINED : JS_DupValue(ctx, t->b2);
    JS_FreeValue(ctx, rs_proto);
    JS_FreeValue(ctx, pull_fn);
    JS_FreeValue(ctx, c1_fn);
    JS_FreeValue(ctx, c2_fn);
    JS_FreeValue(ctx, st_obj);
    if (failed) {
        JS_FreeValue(ctx, b1_out);
        JS_FreeValue(ctx, b2_out);
        return JS_EXCEPTION;
    }

    JSValue arr = JS_NewArray(ctx);
    (void)JS_DefinePropertyValueUint32(ctx, arr, 0, b1_out, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueUint32(ctx, arr, 1, b2_out, JS_PROP_C_W_E);
    return arr;
}

/* ---- pipeTo() & pipeThrough() ---- */

typedef struct PipeState {
    uint64_t sm_bits;
    JSValue reader;
    JSValue writer;
    JSValue source;
    JSValue dest;
    JSValue signal;
    uint64_t abort_cb_id;
    PromCap done;
} PipeState;

static inline bool pipe_shutting_down(const PipeState *p) { return (p->sm_bits & 1u) != 0u; }

static PipeState *get_pipe_state(JSContext *ctx, JSValueConst v) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return (cls && JS_IsObject(v)) ? (PipeState *)JS_GetOpaque(v, cls->rs_pipe_state) : NULL;
}

static void pipe_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    PipeState *p = (PipeState *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!p) return;
    JS_MarkValue(rt, p->reader, mf);
    JS_MarkValue(rt, p->writer, mf);
    JS_MarkValue(rt, p->source, mf);
    JS_MarkValue(rt, p->dest, mf);
    JS_MarkValue(rt, p->signal, mf);
    prom_cap_mark(rt, &p->done, mf);
}
static void pipe_fin(JSRuntime *rt, JSValue val) {
    PipeState *p = (PipeState *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!p) return;
    JS_FreeValueRT(rt, p->reader);
    JS_FreeValueRT(rt, p->writer);
    JS_FreeValueRT(rt, p->source);
    JS_FreeValueRT(rt, p->dest);
    JS_FreeValueRT(rt, p->signal);
    prom_cap_free_rt(rt, &p->done);
    js_free_rt(rt, p);
}

static void pipe_finalize(JSContext *ctx, PipeState *p, bool has_err, JSValueConst err) {
    (void)pipe_sm_call(&p->sm_bits, PIPE_OP_FINALIZE, 0u);
    if (!JS_IsUndefined(p->signal) && p->abort_cb_id != 0u) {
        jam_web_abort_signal_remove_cb(ctx, p->signal, p->abort_cb_id);
        p->abort_cb_id = 0u;
    }
    rs_def_reader_release_internal(ctx, p->reader);
    ws_writer_release_internal(ctx, p->writer);
    if (has_err) prom_call_settle(ctx, p->done.reject, err);
    else prom_call_settle(ctx, p->done.resolve, JS_UNDEFINED);
}

static JSValue pipe_shutdown_ok(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    PipeState *p = get_pipe_state(ctx, func_data[0]);
    if (!p) return JS_UNDEFINED;
    pipe_finalize(ctx, p, false, JS_UNDEFINED);
    return JS_UNDEFINED;
}

static JSValue pipe_shutdown_err(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    PipeState *p = get_pipe_state(ctx, func_data[0]);
    if (!p) return JS_UNDEFINED;
    pipe_finalize(ctx, p, true, argc >= 1 ? argv[0] : JS_UNDEFINED);
    return JS_UNDEFINED;
}

static JSValue pipe_shutdown_with_err_cb(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    PipeState *p = get_pipe_state(ctx, func_data[0]);
    if (!p) return JS_UNDEFINED;
    pipe_finalize(ctx, p, true, func_data[1]);
    return JS_UNDEFINED;
}

static void pipe_begin_shutdown(
    JSContext *ctx, JSValueConst st_obj,
    bool aborted, int src_phase, int dst_phase,
    bool has_err, JSValueConst err
) {
    PipeState *p = get_pipe_state(ctx, st_obj);
    if (!p || pipe_shutting_down(p)) return;
    uint32_t flags = (aborted ? 1u : 0u) | ((uint32_t)src_phase << 1) | ((uint32_t)dst_phase << 3);
    int32_t act = pipe_sm_call(&p->sm_bits, PIPE_OP_SHUTDOWN_ACTION, flags);
    if (act == PIPE_ACT_NONE) return;
    JSValue action_prom = JS_UNDEFINED;
    if (act == PIPE_ACT_ABORT_DEST) {
        action_prom = ws_abort_internal(ctx, p->dest, err);
    } else if (act == PIPE_ACT_CLOSE_DEST) {
        action_prom = ws_writer_close(ctx, p->writer);
    } else if (act == PIPE_ACT_CANCEL_SOURCE) {
        JsReadableStream *src = unwrap_rs(ctx, p->source);
        if (src && rs_phase(src) == RS_STATE_READABLE) {
            action_prom = rs_cancel_internal(ctx, p->source, err);
        }
    } else if (act == PIPE_ACT_ABORT_AND_CANCEL) {
        action_prom = ws_abort_internal(ctx, p->dest, err);
        JsReadableStream *src = unwrap_rs(ctx, p->source);
        if (src && rs_phase(src) == RS_STATE_READABLE) {
            JSValue cp = rs_cancel_internal(ctx, p->source, err);
            if (JS_IsException(cp)) {
                JS_FreeValue(ctx, JS_GetException(ctx));
            } else {
                stream_promise_mark_handled(ctx, cp);
                JS_FreeValue(ctx, cp);
            }
        }
    }
    if (JS_IsException(action_prom)) {
        JSValue exc = JS_GetException(ctx);
        pipe_finalize(ctx, p, true, exc);
        JS_FreeValue(ctx, exc);
        return;
    }
    if (JS_IsUndefined(action_prom)) {
        pipe_finalize(ctx, p, has_err, err);
        return;
    }
    JSValue data2[2] = { st_obj, err };
    chain_promise_then_discard(
        ctx, action_prom,
        has_err ? pipe_shutdown_with_err_cb : pipe_shutdown_ok, 0,
        pipe_shutdown_err, 1,
        has_err ? 2 : 1, data2
    );
    JS_FreeValue(ctx, action_prom);
}

static void pipe_step(JSContext *ctx, JSValueConst st_obj);

static JSValue pipe_write_ok(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    pipe_step(ctx, func_data[0]);
    return JS_UNDEFINED;
}

static JSValue pipe_write_err(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    PipeState *p = get_pipe_state(ctx, func_data[0]);
    if (!p || pipe_shutting_down(p)) return JS_UNDEFINED;
    JSValueConst err = argc >= 1 ? argv[0] : JS_UNDEFINED;
    pipe_begin_shutdown(ctx, func_data[0], false, RS_STATE_READABLE, WS_STATE_ERRORED, true, err);
    return JS_UNDEFINED;
}

static JSValue pipe_read_ok(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    PipeState *p = get_pipe_state(ctx, func_data[0]);
    if (!p || pipe_shutting_down(p)) return JS_UNDEFINED;
    JSValueConst res = argc >= 1 ? argv[0] : JS_UNDEFINED;
    bool done = false;
    if (!get_prop_bool(ctx, res, "done", &done)) {
        JSValue exc = JS_GetException(ctx);
        pipe_begin_shutdown(ctx, func_data[0], false, RS_STATE_READABLE, WS_STATE_WRITABLE, true, exc);
        JS_FreeValue(ctx, exc);
        return JS_UNDEFINED;
    }
    if (done) {
        pipe_begin_shutdown(ctx, func_data[0], false, RS_STATE_CLOSED, WS_STATE_WRITABLE, false, JS_UNDEFINED);
        return JS_UNDEFINED;
    }
    JSValue val = JS_GetPropertyStr(ctx, res, "value");
    JSValue wp = ws_writer_write(ctx, p->writer, val);
    JS_FreeValue(ctx, val);
    if (JS_IsException(wp)) {
        JSValue exc = JS_GetException(ctx);
        pipe_begin_shutdown(ctx, func_data[0], false, RS_STATE_READABLE, WS_STATE_WRITABLE, true, exc);
        JS_FreeValue(ctx, exc);
        return JS_UNDEFINED;
    }
    chain_promise_then_discard(ctx, wp, pipe_write_ok, 0, pipe_write_err, 1, 1, func_data);
    JS_FreeValue(ctx, wp);
    return JS_UNDEFINED;
}

static JSValue pipe_read_err(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    PipeState *p = get_pipe_state(ctx, func_data[0]);
    if (!p || pipe_shutting_down(p)) return JS_UNDEFINED;
    JSValueConst err = argc >= 1 ? argv[0] : JS_UNDEFINED;
    pipe_begin_shutdown(ctx, func_data[0], false, RS_STATE_ERRORED, WS_STATE_WRITABLE, true, err);
    return JS_UNDEFINED;
}

static void pipe_step(JSContext *ctx, JSValueConst st_obj) {
    PipeState *p = get_pipe_state(ctx, st_obj);
    if (!p || pipe_shutting_down(p)) return;
    JSValue rp = rs_def_reader_read(ctx, p->reader);
    if (JS_IsException(rp)) {
        JSValue exc = JS_GetException(ctx);
        pipe_begin_shutdown(ctx, st_obj, false, RS_STATE_READABLE, WS_STATE_WRITABLE, true, exc);
        JS_FreeValue(ctx, exc);
        return;
    }
    JSValue d = st_obj;
    chain_promise_then_discard(ctx, rp, pipe_read_ok, 1, pipe_read_err, 1, 1, &d);
    JS_FreeValue(ctx, rp);
}

static JSValue pipe_on_abort(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    PipeState *p = get_pipe_state(ctx, func_data[0]);
    if (!p || pipe_shutting_down(p)) return JS_UNDEFINED;
    JSValue reason = jam_web_abort_signal_reason(ctx, p->signal);
    pipe_begin_shutdown(ctx, func_data[0], true, RS_STATE_READABLE, WS_STATE_WRITABLE, true, reason);
    JS_FreeValue(ctx, reason);
    return JS_UNDEFINED;
}

static JSValue pipe_dest_closed(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    PipeState *p = get_pipe_state(ctx, func_data[0]);
    if (!p || pipe_shutting_down(p)) return JS_UNDEFINED;
    JSValue te = make_type_error(ctx, "Cannot pipe to a closed WritableStream");
    pipe_begin_shutdown(ctx, func_data[0], false, RS_STATE_READABLE, WS_STATE_CLOSED, true, te);
    JS_FreeValue(ctx, te);
    return JS_UNDEFINED;
}

static JSValue pipe_dest_errored(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    PipeState *p = get_pipe_state(ctx, func_data[0]);
    if (!p || pipe_shutting_down(p)) return JS_UNDEFINED;
    JSValueConst err = argc >= 1 ? argv[0] : JS_UNDEFINED;
    pipe_begin_shutdown(ctx, func_data[0], false, RS_STATE_READABLE, WS_STATE_ERRORED, true, err);
    return JS_UNDEFINED;
}

static JSValue pipe_src_errored(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    PipeState *p = get_pipe_state(ctx, func_data[0]);
    if (!p || pipe_shutting_down(p)) return JS_UNDEFINED;
    JSValueConst err = argc >= 1 ? argv[0] : JS_UNDEFINED;
    pipe_begin_shutdown(ctx, func_data[0], false, RS_STATE_ERRORED, WS_STATE_WRITABLE, true, err);
    return JS_UNDEFINED;
}

static bool extract_pipe_opts(
    JSContext *ctx, JSValueConst opts_val,
    bool *out_pc, bool *out_pa, bool *out_px, JSValue *out_sig
) {
    *out_pc = false;
    *out_pa = false;
    *out_px = false;
    *out_sig = JS_UNDEFINED;
    if (JS_IsUndefined(opts_val)) return true;
    int has_opts = jam_web_check_dict(ctx, opts_val, "options");
    if (has_opts < 0) return false;
    if (has_opts == 0) return true;
    JSValue v = JS_UNDEFINED;
    if (!extract_dict_prop(ctx, opts_val, "preventAbort", &v)) return false;
    int ba = JS_ToBool(ctx, v);
    JS_FreeValue(ctx, v);
    if (ba < 0) return false;
    *out_pa = (ba != 0);
    if (!extract_dict_prop(ctx, opts_val, "preventCancel", &v)) return false;
    int bx = JS_ToBool(ctx, v);
    JS_FreeValue(ctx, v);
    if (bx < 0) return false;
    *out_px = (bx != 0);
    if (!extract_dict_prop(ctx, opts_val, "preventClose", &v)) return false;
    int bc = JS_ToBool(ctx, v);
    JS_FreeValue(ctx, v);
    if (bc < 0) return false;
    *out_pc = (bc != 0);
    if (!extract_dict_prop(ctx, opts_val, "signal", &v)) return false;
    if (!JS_IsUndefined(v)) {
        if (!jam_web_is_abort_signal(ctx, v)) {
            JS_FreeValue(ctx, v);
            JS_ThrowTypeError(ctx, "signal must be an AbortSignal");
            return false;
        }
        *out_sig = v;
    }
    return true;
}

static JSValue rs_pipe_to_internal(
    JSContext *ctx, JSValueConst src_val, JSValueConst dst_val,
    bool pc, bool pa, bool px, JSValue signal
) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsReadableStream *src = unwrap_rs(ctx, src_val);
    JsWritableStream *dst = unwrap_ws(ctx, dst_val);
    if (!cls || !src || !dst) {
        JS_FreeValue(ctx, signal);
        return reject_type_err(ctx, "Illegal invocation");
    }
    if (!JS_IsUndefined(src->reader) || !JS_IsUndefined(dst->writer)) {
        JS_FreeValue(ctx, signal);
        return reject_type_err(ctx, "Cannot pipe a locked stream");
    }

    JSValue reader = rs_def_reader_new(ctx, src_val);
    if (JS_IsException(reader)) {
        JS_FreeValue(ctx, signal);
        JSValue exc = JS_GetException(ctx);
        JSValue rej = stream_promise_rejected(ctx, exc);
        JS_FreeValue(ctx, exc);
        return rej;
    }
    JSValue writer = ws_writer_new(ctx, dst_val);
    if (JS_IsException(writer)) {
        JSValue exc = JS_GetException(ctx);
        rs_def_reader_release_internal(ctx, reader);
        JS_FreeValue(ctx, reader);
        JS_FreeValue(ctx, signal);
        JSValue rej = stream_promise_rejected(ctx, exc);
        JS_FreeValue(ctx, exc);
        return rej;
    }

    JSValue st_obj = JS_NewObjectClass(ctx, cls->rs_pipe_state);
    PipeState *p = (PipeState *)js_mallocz(ctx, sizeof(*p));
    if (!p || JS_IsException(st_obj)) {
        rs_def_reader_release_internal(ctx, reader);
        ws_writer_release_internal(ctx, writer);
        JS_FreeValue(ctx, reader);
        JS_FreeValue(ctx, writer);
        JS_FreeValue(ctx, signal);
        JS_FreeValue(ctx, st_obj);
        js_free(ctx, p);
        return JS_ThrowOutOfMemory(ctx);
    }
    p->reader = reader;
    p->writer = writer;
    p->source = JS_DupValue(ctx, src_val);
    p->dest = JS_DupValue(ctx, dst_val);
    p->signal = signal;
    uint32_t pflags = (pc ? 1u : 0u) | (pa ? 2u : 0u) | (px ? 4u : 0u);
    (void)pipe_sm_call(&p->sm_bits, PIPE_OP_NEW, pflags);
    prom_cap_init_undef(&p->done);
    if (!prom_cap_new(ctx, &p->done)) {
        rs_def_reader_release_internal(ctx, reader);
        ws_writer_release_internal(ctx, writer);
        JS_FreeValue(ctx, p->reader);
        JS_FreeValue(ctx, p->writer);
        JS_FreeValue(ctx, p->source);
        JS_FreeValue(ctx, p->dest);
        JS_FreeValue(ctx, p->signal);
        js_free(ctx, p);
        JS_FreeValue(ctx, st_obj);
        return JS_EXCEPTION;
    }
    JS_SetOpaque(st_obj, p);
    JSValue ret = JS_DupValue(ctx, p->done.promise);

    if (!JS_IsUndefined(p->signal)) {
        if (jam_web_abort_signal_is_aborted(ctx, p->signal)) {
            JSValue tmp = st_obj;
            (void)pipe_on_abort(ctx, JS_UNDEFINED, 0, NULL, 0, &tmp);
            JS_FreeValue(ctx, st_obj);
            return ret;
        }
        JSValue cb = JS_NewCFunctionData2(ctx, pipe_on_abort, "", 0, 0, 1, &st_obj);
        if (!JS_IsException(cb)) {
            p->abort_cb_id = jam_web_abort_signal_add_cb(ctx, p->signal, cb);
            JS_FreeValue(ctx, cb);
        }
    }

    JsRsDefaultReader *dr = get_rs_def_reader(ctx, p->reader);
    if (dr) {
        JSValue ch = chain_promise_then(ctx, dr->closed.promise, NULL, 0, pipe_src_errored, 1, 1, &st_obj);
        if (JS_IsException(ch)) JS_FreeValue(ctx, JS_GetException(ctx));
        else { stream_promise_mark_handled(ctx, ch); JS_FreeValue(ctx, ch); }
    }
    JsWsDefaultWriter *w = get_ws_writer(ctx, p->writer);
    if (w) {
        JSValue ch = chain_promise_then(ctx, w->closed.promise, pipe_dest_closed, 0, pipe_dest_errored, 1, 1, &st_obj);
        if (JS_IsException(ch)) JS_FreeValue(ctx, JS_GetException(ctx));
        else { stream_promise_mark_handled(ctx, ch); JS_FreeValue(ctx, ch); }
    }

    pipe_step(ctx, st_obj);
    JS_FreeValue(ctx, st_obj);
    return ret;
}

static JSValue rs_pipe_to_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (!unwrap_rs(ctx, this_val)) return reject_type_err(ctx, "Illegal invocation");
    if (argc < 1 || !unwrap_ws(ctx, argv[0])) {
        return reject_type_err(ctx, "pipeTo destination must be a WritableStream");
    }
    bool pc = false, pa = false, px = false;
    JSValue signal = JS_UNDEFINED;
    if (argc >= 2 && !extract_pipe_opts(ctx, argv[1], &pc, &pa, &px, &signal)) {
        JSValue exc = JS_GetException(ctx);
        JSValue rej = stream_promise_rejected(ctx, exc);
        JS_FreeValue(ctx, exc);
        return rej;
    }
    return rs_pipe_to_internal(ctx, this_val, argv[0], pc, pa, px, signal);
}

static JSValue rs_pipe_through_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    JsReadableStream *src = unwrap_rs(ctx, this_val);
    if (!src) return JS_ThrowTypeError(ctx, "Illegal invocation");
    if (argc < 1 || !is_obj_or_fn(ctx, argv[0])) return JS_ThrowTypeError(ctx, "transform must be an object");
    JSValue readable = JS_GetPropertyStr(ctx, argv[0], "readable");
    if (JS_IsException(readable)) return JS_EXCEPTION;
    if (!unwrap_rs(ctx, readable)) {
        JS_FreeValue(ctx, readable);
        return JS_ThrowTypeError(ctx, "transform.readable must be a ReadableStream");
    }
    JSValue writable = JS_GetPropertyStr(ctx, argv[0], "writable");
    if (JS_IsException(writable)) { JS_FreeValue(ctx, readable); return JS_EXCEPTION; }
    JsWritableStream *dst = unwrap_ws(ctx, writable);
    if (!dst) {
        JS_FreeValue(ctx, writable);
        JS_FreeValue(ctx, readable);
        return JS_ThrowTypeError(ctx, "transform.writable must be a WritableStream");
    }
    bool pc = false, pa = false, px = false;
    JSValue signal = JS_UNDEFINED;
    if (argc >= 2 && !extract_pipe_opts(ctx, argv[1], &pc, &pa, &px, &signal)) {
        JS_FreeValue(ctx, writable);
        JS_FreeValue(ctx, readable);
        return JS_EXCEPTION;
    }
    if (!JS_IsUndefined(src->reader)) {
        JS_FreeValue(ctx, signal);
        JS_FreeValue(ctx, writable);
        JS_FreeValue(ctx, readable);
        return JS_ThrowTypeError(ctx, "Cannot pipe a locked ReadableStream");
    }
    if (!JS_IsUndefined(dst->writer)) {
        JS_FreeValue(ctx, signal);
        JS_FreeValue(ctx, writable);
        JS_FreeValue(ctx, readable);
        return JS_ThrowTypeError(ctx, "Cannot pipe to a locked WritableStream");
    }
    JSValue pp = rs_pipe_to_internal(ctx, this_val, writable, pc, pa, px, signal);
    JS_FreeValue(ctx, writable);
    if (JS_IsException(pp)) { JS_FreeValue(ctx, readable); return JS_EXCEPTION; }
    stream_promise_mark_handled(ctx, pp);
    JS_FreeValue(ctx, pp);
    return readable;
}

/* ---- Async Iterator (values / [Symbol.asyncIterator]) ---- */

static JSValue rs_ai_read_ok(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsRsAsyncIter *it = cls ? (JsRsAsyncIter *)JS_GetOpaque(func_data[0], cls->rs_async_iter) : NULL;
    JSValueConst res = argc >= 1 ? argv[0] : JS_UNDEFINED;
    bool done = false;
    if (!get_prop_bool(ctx, res, "done", &done)) return JS_EXCEPTION;
    if (done && it) {
        it->finished = 1u;
        rs_def_reader_release_internal(ctx, it->reader);
    }
    return JS_DupValue(ctx, res);
}

static JSValue rs_ai_next(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsRsAsyncIter *it = cls ? (JsRsAsyncIter *)JS_GetOpaque2(ctx, this_val, cls->rs_async_iter) : NULL;
    if (!it) return JS_EXCEPTION;
    if (it->finished) {
        JSValue r = make_read_result(ctx, JS_UNDEFINED, true);
        JSValue p = stream_promise_resolved(ctx, r);
        JS_FreeValue(ctx, r);
        return p;
    }
    JSValue rp = rs_def_reader_read(ctx, it->reader);
    if (JS_IsException(rp)) return JS_EXCEPTION;
    JSValue d = this_val;
    JSValue ok_fn = JS_NewCFunctionData2(ctx, rs_ai_read_ok, "", 1, 0, 1, &d);
    JSValue out = stream_promise_then(ctx, rp, ok_fn, JS_UNDEFINED);
    JS_FreeValue(ctx, ok_fn);
    JS_FreeValue(ctx, rp);
    return out;
}

static JSValue rs_ai_return_ok(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    return make_read_result(ctx, func_data[0], true);
}

static JSValue rs_ai_return(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsRsAsyncIter *it = cls ? (JsRsAsyncIter *)JS_GetOpaque2(ctx, this_val, cls->rs_async_iter) : NULL;
    if (!it) return JS_EXCEPTION;
    JSValueConst val = argc >= 1 ? argv[0] : JS_UNDEFINED;
    if (!it->finished) {
        it->finished = 1u;
        if (!it->prevent_cancel) {
            JsRsDefaultReader *dr = get_rs_def_reader(ctx, it->reader);
            if (dr && !JS_IsUndefined(dr->stream)) {
                JSValue cp = rs_cancel_internal(ctx, dr->stream, val);
                rs_def_reader_release_internal(ctx, it->reader);
                JSValue d = val;
                JSValue ok_fn = JS_NewCFunctionData2(ctx, rs_ai_return_ok, "", 0, 0, 1, &d);
                JSValue out = stream_promise_then(ctx, cp, ok_fn, JS_UNDEFINED);
                JS_FreeValue(ctx, ok_fn);
                JS_FreeValue(ctx, cp);
                return out;
            }
        }
        rs_def_reader_release_internal(ctx, it->reader);
    }
    JSValue r = make_read_result(ctx, val, true);
    JSValue p = stream_promise_resolved(ctx, r);
    JS_FreeValue(ctx, r);
    return p;
}

static JSValue get_rs_async_iter_proto(JSContext *ctx, JamWebCtx *wc) {
    if (JS_IsObject(wc->rs_async_iter_proto)) {
        return JS_DupValue(ctx, wc->rs_async_iter_proto);
    }
    JSValue base = JS_IsObject(wc->async_iter_proto) ? JS_DupValue(ctx, wc->async_iter_proto) : JS_NewObject(ctx);
    JSValue proto = JS_NewObjectProto(ctx, base);
    JS_FreeValue(ctx, base);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    if (JS_DefinePropertyValueStr(ctx, proto, "next", JS_NewCFunction(ctx, rs_ai_next, "next", 0), JS_PROP_C_W_E) < 0 ||
        JS_DefinePropertyValueStr(ctx, proto, "return", JS_NewCFunction(ctx, rs_ai_return, "return", 1), JS_PROP_C_W_E) < 0) {
        JS_FreeValue(ctx, proto);
        return JS_EXCEPTION;
    }
    wc->rs_async_iter_proto = JS_DupValue(ctx, proto);
    return proto;
}

static JSValue rs_values_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!cls || !wc || !unwrap_rs(ctx, this_val)) return JS_ThrowTypeError(ctx, "Illegal invocation");
    bool prevent_cancel = false;
    if (argc >= 1 && !JS_IsUndefined(argv[0])) {
        int has_opts = jam_web_check_dict(ctx, argv[0], "options");
        if (has_opts < 0) return JS_EXCEPTION;
        if (has_opts > 0 && !get_prop_bool(ctx, argv[0], "preventCancel", &prevent_cancel)) return JS_EXCEPTION;
    }
    JSValue reader = rs_def_reader_new(ctx, this_val);
    if (JS_IsException(reader)) return JS_EXCEPTION;
    JSValue proto = get_rs_async_iter_proto(ctx, wc);
    if (JS_IsException(proto)) { JS_FreeValue(ctx, reader); return JS_EXCEPTION; }
    JSValue it_obj = JS_NewObjectProtoClass(ctx, proto, cls->rs_async_iter);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(it_obj)) { JS_FreeValue(ctx, reader); return JS_EXCEPTION; }
    JsRsAsyncIter *it = (JsRsAsyncIter *)js_mallocz(ctx, sizeof(*it));
    if (!it) { JS_FreeValue(ctx, it_obj); JS_FreeValue(ctx, reader); return JS_ThrowOutOfMemory(ctx); }
    it->reader = reader;
    it->prevent_cancel = prevent_cancel ? 1u : 0u;
    JS_SetOpaque(it_obj, it);
    return it_obj;
}

static JSValue rs_from_enqueue_val(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    JSValueConst ctrl = func_data[0];
    JSValueConst val = argc >= 1 ? argv[0] : JS_UNDEFINED;
    if (!rs_def_ctrl_enqueue_internal(ctx, ctrl, val)) {
        JSValue exc = JS_GetException(ctx);
        JSValue rej = stream_promise_rejected(ctx, exc);
        JS_FreeValue(ctx, exc);
        return rej;
    }
    return JS_UNDEFINED;
}

static JSValue rs_from_step_ok(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    JSValueConst ctrl = func_data[0];
    JSValueConst res = argc >= 1 ? argv[0] : JS_UNDEFINED;
    if (!JS_IsObject(res)) {
        return reject_type_err(ctx, "Iterator result is not an object");
    }
    bool done = false;
    if (!get_prop_bool(ctx, res, "done", &done)) {
        JSValue exc = JS_GetException(ctx);
        JSValue rej = stream_promise_rejected(ctx, exc);
        JS_FreeValue(ctx, exc);
        return rej;
    }
    if (done) {
        rs_def_ctrl_close_internal(ctx, ctrl);
        return JS_UNDEFINED;
    }
    JSValue val = JS_GetPropertyStr(ctx, res, "value");
    if (JS_IsException(val)) {
        JSValue exc = JS_GetException(ctx);
        JSValue rej = stream_promise_rejected(ctx, exc);
        JS_FreeValue(ctx, exc);
        return rej;
    }
    JSValue vp = stream_promise_resolved(ctx, val);
    JS_FreeValue(ctx, val);
    JSValue ok_fn = JS_NewCFunctionData2(ctx, rs_from_enqueue_val, "", 1, 0, 1, &ctrl);
    JSValue out = stream_promise_then(ctx, vp, ok_fn, JS_UNDEFINED);
    JS_FreeValue(ctx, ok_fn);
    JS_FreeValue(ctx, vp);
    return out;
}

static JSValue rs_from_return_ok(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic; (void)func_data;
    JSValueConst res = argc >= 1 ? argv[0] : JS_UNDEFINED;
    if (!JS_IsObject(res)) {
        return reject_type_err(ctx, "Iterator return result is not an object");
    }
    return JS_UNDEFINED;
}

static JSValue rs_from_cancel_cb(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    JSValueConst iter = func_data[0];
    JSValueConst reason = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JSValue ret_fn = JS_GetPropertyStr(ctx, iter, "return");
    if (JS_IsException(ret_fn)) {
        JSValue exc = JS_GetException(ctx);
        JSValue rej = stream_promise_rejected(ctx, exc);
        JS_FreeValue(ctx, exc);
        return rej;
    }
    if (JS_IsUndefined(ret_fn) || JS_IsNull(ret_fn)) {
        JS_FreeValue(ctx, ret_fn);
        return stream_promise_resolved(ctx, JS_UNDEFINED);
    }
    if (!JS_IsFunction(ctx, ret_fn)) {
        JS_FreeValue(ctx, ret_fn);
        return reject_type_err(ctx, "Iterator return is not a function");
    }
    JSValue args[1] = { reason };
    JSValue rv = JS_Call(ctx, ret_fn, iter, 1, args);
    JS_FreeValue(ctx, ret_fn);
    if (JS_IsException(rv)) {
        JSValue exc = JS_GetException(ctx);
        JSValue rej = stream_promise_rejected(ctx, exc);
        JS_FreeValue(ctx, exc);
        return rej;
    }
    JSValue sp = stream_promise_resolved(ctx, rv);
    JS_FreeValue(ctx, rv);
    JSValue ok_fn = JS_NewCFunctionData2(ctx, rs_from_return_ok, "", 1, 0, 0, NULL);
    JSValue out = stream_promise_then(ctx, sp, ok_fn, JS_UNDEFINED);
    JS_FreeValue(ctx, ok_fn);
    JS_FreeValue(ctx, sp);
    return out;
}

static JSValue rs_from_pull_cb(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    JSValueConst iter = func_data[0];
    JSValueConst ctrl = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JSValue next_fn = JS_GetPropertyStr(ctx, iter, "next");
    if (!JS_IsFunction(ctx, next_fn)) { JS_FreeValue(ctx, next_fn); return reject_type_err(ctx, "Iterator next is not a function"); }
    JSValue rv = JS_Call(ctx, next_fn, iter, 0, NULL);
    JS_FreeValue(ctx, next_fn);
    if (JS_IsException(rv)) {
        JSValue exc = JS_GetException(ctx);
        JSValue rej = stream_promise_rejected(ctx, exc);
        JS_FreeValue(ctx, exc);
        return rej;
    }
    JSValue sp = stream_promise_resolved(ctx, rv);
    JS_FreeValue(ctx, rv);
    JSValue ok_fn = JS_NewCFunctionData2(ctx, rs_from_step_ok, "", 1, 0, 1, &ctrl);
    JSValue out = stream_promise_then(ctx, sp, ok_fn, JS_UNDEFINED);
    JS_FreeValue(ctx, ok_fn);
    JS_FreeValue(ctx, sp);
    return out;
}

static JSValue get_js_iterator(JSContext *ctx, JSValueConst iterable) {
    if (!is_obj_or_fn(ctx, iterable)) {
        return JS_ThrowTypeError(ctx, "Value is not iterable");
    }
    JSValue g = JS_GetGlobalObject(ctx);
    JSValue sym = JS_GetPropertyStr(ctx, g, "Symbol");
    JS_FreeValue(ctx, g);
    if (JS_IsException(sym)) return JS_EXCEPTION;
    JSValue s_ai = JS_GetPropertyStr(ctx, sym, "asyncIterator");
    JSValue s_it = JS_GetPropertyStr(ctx, sym, "iterator");
    JS_FreeValue(ctx, sym);
    JSValue method = JS_UNDEFINED;
    if (!JS_IsException(s_ai)) {
        JSAtom at = JS_ValueToAtom(ctx, s_ai);
        if (at != JS_ATOM_NULL) {
            method = JS_GetProperty(ctx, iterable, at);
            JS_FreeAtom(ctx, at);
        }
    }
    if ((JS_IsUndefined(method) || JS_IsNull(method)) && !JS_IsException(s_it)) {
        JSAtom at = JS_ValueToAtom(ctx, s_it);
        if (at != JS_ATOM_NULL) {
            method = JS_GetProperty(ctx, iterable, at);
            JS_FreeAtom(ctx, at);
        }
    }
    JS_FreeValue(ctx, s_ai);
    JS_FreeValue(ctx, s_it);
    if (JS_IsException(method)) return JS_EXCEPTION;
    if (!JS_IsFunction(ctx, method)) {
        JS_FreeValue(ctx, method);
        return JS_ThrowTypeError(ctx, "Value is not iterable");
    }
    JSValue iter = JS_Call(ctx, method, iterable, 0, NULL);
    JS_FreeValue(ctx, method);
    if (JS_IsException(iter)) return JS_EXCEPTION;
    if (!JS_IsObject(iter)) {
        JS_FreeValue(ctx, iter);
        return JS_ThrowTypeError(ctx, "Iterator result is not an object");
    }
    return iter;
}

static JSValue rs_static_from(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_ThrowTypeError(ctx, "ReadableStream.from requires 1 argument");
    JSValue iter = get_js_iterator(ctx, argv[0]);
    if (JS_IsException(iter)) return JS_EXCEPTION;
    JSValue pull_fn = JS_NewCFunctionData2(ctx, rs_from_pull_cb, "pull", 1, 0, 1, &iter);
    JSValue cancel_fn = JS_NewCFunctionData2(ctx, rs_from_cancel_cb, "cancel", 1, 0, 1, &iter);
    JS_FreeValue(ctx, iter);
    JSValue rs_proto = jam_web_get_cached_proto(ctx, GID_READABLE_STREAM);
    JSValue rs = rs_create_internal(ctx, rs_proto, JS_UNDEFINED, JS_UNDEFINED, pull_fn, cancel_fn, 0.0, JS_UNDEFINED, false, false, 0u);
    JS_FreeValue(ctx, rs_proto);
    JS_FreeValue(ctx, pull_fn);
    JS_FreeValue(ctx, cancel_fn);
    return rs;
}

/* ============================================================================
 * 3. WritableStream
 * ============================================================================ */

static bool ws_enqueue_req(JSContext *ctx, JsWritableStream *ws, const WsWriteReq *req) {
    if (ws->wr_len == ws->wr_cap) {
        size_t ncap = ws->wr_cap == 0u ? 8u : ws->wr_cap * 2u;
        WsWriteReq *nr = (WsWriteReq *)js_malloc(ctx, ncap * sizeof(WsWriteReq));
        if (!nr) { JS_ThrowOutOfMemory(ctx); return false; }
        for (size_t i = 0; i < ws->wr_len; i++) {
            nr[i] = ws->write_reqs[(ws->wr_head + i) % ws->wr_cap];
        }
        js_free(ctx, ws->write_reqs);
        ws->write_reqs = nr;
        ws->wr_head = 0u;
        ws->wr_cap = ncap;
    }
    size_t idx = (ws->wr_head + ws->wr_len) % ws->wr_cap;
    ws->write_reqs[idx] = *req;
    ws->wr_len++;
    return true;
}

static WsWriteReq ws_dequeue_req(JsWritableStream *ws) {
    WsWriteReq wr = ws->write_reqs[ws->wr_head];
    ws->wr_head = (ws->wr_head + 1u) % ws->wr_cap;
    ws->wr_len--;
    return wr;
}

static void ws_reject_close_and_queued(JSContext *ctx, JsWritableStream *ws, bool had_close_req) {
    if (had_close_req) {
        prom_call_settle(ctx, ws->close_req.reject, ws->stored_error);
        stream_promise_mark_handled(ctx, ws->close_req.promise);
        prom_cap_free(ctx, &ws->close_req);
    }
    while (ws->wr_len > 0u) {
        WsWriteReq wr = ws_dequeue_req(ws);
        prom_call_settle(ctx, wr.cap.reject, ws->stored_error);
        stream_promise_mark_handled(ctx, wr.cap.promise);
        JS_FreeValue(ctx, wr.chunk);
        prom_cap_free(ctx, &wr.cap);
    }
}

static void ws_update_backpressure(JSContext *ctx, JSValueConst ws_obj, bool next_bp) {
    JsWritableStream *ws = unwrap_ws(ctx, ws_obj);
    if (!ws) return;
    int32_t act = ws_sm_call(&ws->sm_bits, WS_OP_UPDATE_BP, next_bp ? 1u : 0u);
    if ((act & (WS_ACT_BP_CHANGED_ON | WS_ACT_BP_CHANGED_OFF)) == 0) return;
    JsWsDefaultWriter *w = get_ws_writer(ctx, ws->writer);
    if (!w) return;
    if ((act & WS_ACT_BP_CHANGED_ON) != 0) {
        PromCap nc;
        if (prom_cap_new(ctx, &nc)) {
            prom_cap_free(ctx, &w->ready);
            w->ready = nc;
        }
    } else {
        prom_call_settle(ctx, w->ready.resolve, JS_UNDEFINED);
    }
}

static void ws_ctrl_update_bp(JSContext *ctx, JSValueConst ws_obj) {
    JsWritableStream *ws = unwrap_ws(ctx, ws_obj);
    if (!ws || ws_phase(ws) != WS_STATE_WRITABLE || !ws_started(ws) || ws_has_close_req(ws)) return;
    JsWsDefaultCtrl *c = get_ws_ctrl(ctx, ws->controller);
    if (!c) return;
    double desired = c->hwm - c->queue_total_size;
    ws_update_backpressure(ctx, ws_obj, desired <= 0.0);
}

static JSValue ws_abort_algo_done_ok(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JsWritableStream *ws = unwrap_ws(ctx, func_data[0]);
    if (!ws) return JS_UNDEFINED;
    if (!JS_IsUndefined(ws->pending_abort_cap.promise)) {
        (void)ws_sm_call(&ws->sm_bits, WS_OP_ABORT_SETTLED, 0u);
        prom_call_settle(ctx, ws->pending_abort_cap.resolve, JS_UNDEFINED);
        prom_cap_free(ctx, &ws->pending_abort_cap);
        JS_FreeValue(ctx, ws->pending_abort_reason);
        ws->pending_abort_reason = JS_UNDEFINED;
    }
    return JS_UNDEFINED;
}

static JSValue ws_abort_algo_done_err(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    JsWritableStream *ws = unwrap_ws(ctx, func_data[0]);
    if (!ws) return JS_UNDEFINED;
    if (!JS_IsUndefined(ws->pending_abort_cap.promise)) {
        (void)ws_sm_call(&ws->sm_bits, WS_OP_ABORT_SETTLED, 0u);
        prom_call_settle(ctx, ws->pending_abort_cap.reject, argc >= 1 ? argv[0] : JS_UNDEFINED);
        prom_cap_free(ctx, &ws->pending_abort_cap);
        JS_FreeValue(ctx, ws->pending_abort_reason);
        ws->pending_abort_reason = JS_UNDEFINED;
    }
    return JS_UNDEFINED;
}

static void ws_handle_erroring_side_effects(JSContext *ctx, JSValueConst ws_obj, JSValueConst reason, bool was_bp) {
    JsWritableStream *ws = unwrap_ws(ctx, ws_obj);
    if (!ws) return;
    JS_FreeValue(ctx, ws->stored_error);
    ws->stored_error = JS_DupValue(ctx, reason);
    JsWsDefaultWriter *w = get_ws_writer(ctx, ws->writer);
    if (w) {
        if (was_bp) {
            prom_call_settle(ctx, w->ready.reject, ws->stored_error);
        } else {
            PromCap nr;
            if (prom_cap_new(ctx, &nr)) {
                prom_call_settle(ctx, nr.reject, ws->stored_error);
                prom_cap_free(ctx, &w->ready);
                w->ready = nr;
            }
        }
        stream_promise_mark_handled(ctx, w->ready.promise);
    }
    JsWsDefaultCtrl *c = get_ws_ctrl(ctx, ws->controller);
    if (!JS_IsUndefined(ws->pending_abort_cap.promise) && c && !JS_IsUndefined(c->signal)) {
        jam_web_abort_signal_abort_internal(ctx, c->signal, reason);
    }
}

static void ws_handle_finished_erroring_side_effects(
    JSContext *ctx, JSValueConst ws_obj, int32_t act, bool had_close_req
) {
    JsWritableStream *ws = unwrap_ws(ctx, ws_obj);
    if (!ws) return;
    JsWsDefaultCtrl *c = get_ws_ctrl(ctx, ws->controller);
    if (c) c->queue_total_size = 0.0;
    JsWsDefaultWriter *w = get_ws_writer(ctx, ws->writer);
    if (w && (act & WS_ACT_ENTERED_ERRORING) == 0) {
        if (ws_has_bp(ws)) {
            prom_call_settle(ctx, w->ready.reject, ws->stored_error);
        } else {
            PromCap nr;
            if (prom_cap_new(ctx, &nr)) {
                prom_call_settle(ctx, nr.reject, ws->stored_error);
                prom_cap_free(ctx, &w->ready);
                w->ready = nr;
            }
        }
        stream_promise_mark_handled(ctx, w->ready.promise);
    }
    ws_reject_close_and_queued(ctx, ws, had_close_req);
    w = get_ws_writer(ctx, ws->writer);
    if (w) {
        prom_call_settle(ctx, w->closed.reject, ws->stored_error);
        stream_promise_mark_handled(ctx, w->closed.promise);
    }
    if ((act & WS_ACT_RESOLVE_PENDING_ABORT) != 0) {
        prom_call_settle(ctx, ws->pending_abort_cap.resolve, JS_UNDEFINED);
        prom_cap_free(ctx, &ws->pending_abort_cap);
        JS_FreeValue(ctx, ws->pending_abort_reason);
        ws->pending_abort_reason = JS_UNDEFINED;
    } else if ((act & WS_ACT_RUN_ABORT_ALGO) != 0) {
        c = get_ws_ctrl(ctx, ws->controller);
        if (!c || JS_IsUndefined(c->abort_algo)) {
            (void)ws_sm_call(&ws->sm_bits, WS_OP_ABORT_SETTLED, 0u);
            prom_call_settle(ctx, ws->pending_abort_cap.resolve, JS_UNDEFINED);
            prom_cap_free(ctx, &ws->pending_abort_cap);
            JS_FreeValue(ctx, ws->pending_abort_reason);
            ws->pending_abort_reason = JS_UNDEFINED;
        } else {
            JSValue args[1] = { ws->pending_abort_reason };
            JSValue abort_fn = JS_DupValue(ctx, c->abort_algo);
            JSValue sink_this = JS_DupValue(ctx, c->underlying_sink);
            JSValue p = stream_promise_call(ctx, abort_fn, sink_this, 1, args);
            JS_FreeValue(ctx, sink_this);
            JS_FreeValue(ctx, abort_fn);
            if (JS_IsException(p)) {
                JSValue exc = JS_GetException(ctx);
                (void)ws_sm_call(&ws->sm_bits, WS_OP_ABORT_SETTLED, 0u);
                prom_call_settle(ctx, ws->pending_abort_cap.reject, exc);
                JS_FreeValue(ctx, exc);
                prom_cap_free(ctx, &ws->pending_abort_cap);
                JS_FreeValue(ctx, ws->pending_abort_reason);
                ws->pending_abort_reason = JS_UNDEFINED;
                return;
            }
            JSValue d = ws_obj;
            chain_promise_then_discard(ctx, p, ws_abort_algo_done_ok, 0, ws_abort_algo_done_err, 1, 1, &d);
            JS_FreeValue(ctx, p);
        }
    }
}

static void ws_start_erroring(JSContext *ctx, JSValueConst ws_obj, JSValueConst reason) {
    JsWritableStream *ws = unwrap_ws(ctx, ws_obj);
    if (!ws) return;
    bool was_bp = ws_has_bp(ws);
    bool had_close_req = ws_has_close_req(ws);
    int32_t act = ws_sm_call(&ws->sm_bits, WS_OP_CONTROLLER_ERROR, 0u);
    if ((act & WS_ACT_ENTERED_ERRORING) == 0) return;
    ws_handle_erroring_side_effects(ctx, ws_obj, reason, was_bp);
    if ((act & WS_ACT_FINISHED_ERRORING) != 0) {
        ws_handle_finished_erroring_side_effects(ctx, ws_obj, act, had_close_req);
    }
}

static JSValue ws_write_ok(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JSValueConst ws_obj = func_data[0];
    JsWritableStream *ws = unwrap_ws(ctx, ws_obj);
    if (!ws) return JS_UNDEFINED;
    bool had_ifw = ws_has_ifw(ws);
    bool had_close_req = ws_has_close_req(ws);
    JsWsDefaultCtrl *c = get_ws_ctrl(ctx, ws->controller);
    if (c) {
        c->queue_total_size -= ws->in_flight_write_size;
        if (c->queue_total_size < 0.0) c->queue_total_size = 0.0;
    }
    if (had_ifw) {
        prom_call_settle(ctx, ws->in_flight_write.resolve, JS_UNDEFINED);
        prom_cap_free(ctx, &ws->in_flight_write);
    }
    JS_FreeValue(ctx, ws->in_flight_write_chunk);
    ws->in_flight_write_chunk = JS_UNDEFINED;
    int32_t act = ws_sm_call(&ws->sm_bits, WS_OP_FINISH_WRITE_OK, 0u);
    if ((act & WS_ACT_FINISHED_ERRORING) != 0) {
        ws_handle_finished_erroring_side_effects(ctx, ws_obj, act, had_close_req);
    } else if (ws_phase(ws) == WS_STATE_WRITABLE) {
        ws_ctrl_update_bp(ctx, ws_obj);
        ws_advance_queue_if_needed(ctx, ws_obj);
    }
    return JS_UNDEFINED;
}

static JSValue ws_write_err(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    JSValueConst ws_obj = func_data[0];
    JSValueConst err = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JsWritableStream *ws = unwrap_ws(ctx, ws_obj);
    if (!ws) return JS_UNDEFINED;
    bool had_ifw = ws_has_ifw(ws);
    bool was_bp = ws_has_bp(ws);
    bool had_close_req = ws_has_close_req(ws);
    JsWsDefaultCtrl *c = get_ws_ctrl(ctx, ws->controller);
    if (c) {
        c->queue_total_size -= ws->in_flight_write_size;
        if (c->queue_total_size < 0.0) c->queue_total_size = 0.0;
    }
    if (had_ifw) {
        prom_call_settle(ctx, ws->in_flight_write.reject, err);
        stream_promise_mark_handled(ctx, ws->in_flight_write.promise);
        prom_cap_free(ctx, &ws->in_flight_write);
    }
    JS_FreeValue(ctx, ws->in_flight_write_chunk);
    ws->in_flight_write_chunk = JS_UNDEFINED;
    int32_t act = ws_sm_call(&ws->sm_bits, WS_OP_FINISH_WRITE_ERR, 0u);
    if ((act & WS_ACT_ENTERED_ERRORING) != 0) {
        ws_handle_erroring_side_effects(ctx, ws_obj, err, was_bp);
    }
    if ((act & WS_ACT_FINISHED_ERRORING) != 0) {
        ws_handle_finished_erroring_side_effects(ctx, ws_obj, act, had_close_req);
    }
    return JS_UNDEFINED;
}

static JSValue ws_close_ok(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JSValueConst ws_obj = func_data[0];
    JsWritableStream *ws = unwrap_ws(ctx, ws_obj);
    if (!ws) return JS_UNDEFINED;
    bool had_ifc = ws_has_ifc(ws);
    bool had_close_req = ws_has_close_req(ws);
    int32_t act = ws_sm_call(&ws->sm_bits, WS_OP_FINISH_CLOSE_OK, 0u);
    if (had_ifc) {
        prom_call_settle(ctx, ws->in_flight_close.resolve, JS_UNDEFINED);
        prom_cap_free(ctx, &ws->in_flight_close);
    }
    if (had_close_req) {
        prom_cap_free(ctx, &ws->close_req);
    }
    if ((act & WS_ACT_RESOLVE_PENDING_ABORT) != 0) {
        prom_call_settle(ctx, ws->pending_abort_cap.resolve, JS_UNDEFINED);
        prom_cap_free(ctx, &ws->pending_abort_cap);
        JS_FreeValue(ctx, ws->pending_abort_reason);
        ws->pending_abort_reason = JS_UNDEFINED;
    }
    if ((act & WS_ACT_CLOSED_NOW) != 0) {
        JsWsDefaultWriter *w = get_ws_writer(ctx, ws->writer);
        if (w) {
            prom_call_settle(ctx, w->closed.resolve, JS_UNDEFINED);
        }
    }
    return JS_UNDEFINED;
}

static JSValue ws_close_err(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    JSValueConst ws_obj = func_data[0];
    JSValueConst err = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JsWritableStream *ws = unwrap_ws(ctx, ws_obj);
    if (!ws) return JS_UNDEFINED;
    bool had_ifc = ws_has_ifc(ws);
    bool was_bp = ws_has_bp(ws);
    bool had_close_req = ws_has_close_req(ws);
    int32_t act = ws_sm_call(&ws->sm_bits, WS_OP_FINISH_CLOSE_ERR, 0u);
    if (had_ifc) {
        prom_call_settle(ctx, ws->in_flight_close.reject, err);
        stream_promise_mark_handled(ctx, ws->in_flight_close.promise);
        prom_cap_free(ctx, &ws->in_flight_close);
    }
    if (had_close_req) {
        prom_cap_free(ctx, &ws->close_req);
    }
    if ((act & WS_ACT_ENTERED_ERRORING) != 0) {
        ws_handle_erroring_side_effects(ctx, ws_obj, err, was_bp);
    }
    if ((act & WS_ACT_FINISHED_ERRORING) != 0) {
        ws_handle_finished_erroring_side_effects(ctx, ws_obj, act, false);
    }
    return JS_UNDEFINED;
}

static void ws_advance_queue_if_needed(JSContext *ctx, JSValueConst ws_obj) {
    JsWritableStream *ws = unwrap_ws(ctx, ws_obj);
    if (!ws || ws_phase(ws) != WS_STATE_WRITABLE) return;
    JsWsDefaultCtrl *c = get_ws_ctrl(ctx, ws->controller);
    if (!c || !ws_started(ws) || ws_has_ifw(ws) || ws_has_ifc(ws)) return;
    if (ws->wr_len == 0u) return;
    WsWriteReq wr = ws_dequeue_req(ws);
    if (wr.kind == REQ_KIND_CLOSE) {
        if (ws_sm_call(&ws->sm_bits, WS_OP_START_CLOSE, 0u) < 0) {
            prom_cap_free(ctx, &wr.cap);
            return;
        }
        ws->in_flight_close = wr.cap;
        JSValue p;
        if (JS_IsUndefined(c->close_algo)) {
            p = stream_promise_resolved(ctx, JS_UNDEFINED);
        } else {
            JSValue close_fn = JS_DupValue(ctx, c->close_algo);
            JSValue sink_this = JS_DupValue(ctx, c->underlying_sink);
            p = stream_promise_call(ctx, close_fn, sink_this, 0, NULL);
            JS_FreeValue(ctx, sink_this);
            JS_FreeValue(ctx, close_fn);
        }
        JSValue d = ws_obj;
        chain_promise_then_discard(ctx, p, ws_close_ok, 0, ws_close_err, 1, 1, &d);
        JS_FreeValue(ctx, p);
        return;
    }
    if (ws_sm_call(&ws->sm_bits, WS_OP_START_WRITE, 0u) < 0) {
        JS_FreeValue(ctx, wr.chunk);
        prom_cap_free(ctx, &wr.cap);
        return;
    }
    ws->in_flight_write = wr.cap;
    ws->in_flight_write_chunk = wr.chunk;
    ws->in_flight_write_size = wr.size;
    JSValue args[2] = { wr.chunk, ws->controller };
    JSValue p;
    if (JS_IsUndefined(c->write_algo)) {
        p = stream_promise_resolved(ctx, JS_UNDEFINED);
    } else {
        JSValue write_fn = JS_DupValue(ctx, c->write_algo);
        JSValue sink_this = JS_DupValue(ctx, c->underlying_sink);
        p = stream_promise_call(ctx, write_fn, sink_this, 2, args);
        JS_FreeValue(ctx, sink_this);
        JS_FreeValue(ctx, write_fn);
    }
    JSValue d = ws_obj;
    chain_promise_then_discard(ctx, p, ws_write_ok, 0, ws_write_err, 1, 1, &d);
    JS_FreeValue(ctx, p);
}

static JSValue ws_abort_internal(JSContext *ctx, JSValueConst ws_obj, JSValueConst reason) {
    JsWritableStream *ws = unwrap_ws(ctx, ws_obj);
    if (!ws) return JS_ThrowTypeError(ctx, "Illegal invocation");
    int ph = ws_phase(ws);
    if (ph == WS_STATE_CLOSED || ph == WS_STATE_ERRORED) {
        return stream_promise_resolved(ctx, JS_UNDEFINED);
    }
    if (ws_has_abort(ws)) {
        return JS_DupValue(ctx, ws->pending_abort_cap.promise);
    }
    if (!prom_cap_new(ctx, &ws->pending_abort_cap)) return JS_EXCEPTION;
    JS_FreeValue(ctx, ws->pending_abort_reason);
    ws->pending_abort_reason = JS_DupValue(ctx, reason);
    JSValue ret = JS_DupValue(ctx, ws->pending_abort_cap.promise);
    bool was_bp = ws_has_bp(ws);
    bool had_close_req = ws_has_close_req(ws);
    bool was_erroring = (ph == WS_STATE_ERRORING);
    int32_t act = ws_sm_call(&ws->sm_bits, WS_OP_ABORT, 0u);
    if ((act & WS_ACT_ENTERED_ERRORING) != 0) {
        ws_handle_erroring_side_effects(ctx, ws_obj, reason, was_bp);
    } else if (was_erroring) {
        JsWsDefaultCtrl *c = get_ws_ctrl(ctx, ws->controller);
        if (c && !JS_IsUndefined(c->signal)) {
            jam_web_abort_signal_abort_internal(ctx, c->signal, reason);
        }
    }
    if ((act & WS_ACT_FINISHED_ERRORING) != 0) {
        ws_handle_finished_erroring_side_effects(ctx, ws_obj, act, had_close_req);
    }
    return ret;
}

static JSValue ws_writer_write(JSContext *ctx, JSValueConst writer_obj, JSValueConst chunk) {
    JsWsDefaultWriter *w = get_ws_writer(ctx, writer_obj);
    if (!w) return JS_ThrowTypeError(ctx, "Illegal invocation");
    if (JS_IsUndefined(w->stream)) {
        JSValue te = make_type_error(ctx, "Writer has been released");
        JSValue p = stream_promise_rejected(ctx, te);
        JS_FreeValue(ctx, te);
        return p;
    }
    JSValue ws_obj = w->stream;
    JsWritableStream *ws = unwrap_ws(ctx, ws_obj);
    if (!ws) return JS_ThrowTypeError(ctx, "writer lost stream");
    if (ws_phase(ws) == WS_STATE_ERRORING || ws_phase(ws) == WS_STATE_ERRORED) {
        return stream_promise_rejected(ctx, ws->stored_error);
    }
    if (ws_phase(ws) == WS_STATE_CLOSED || ws_has_close_req(ws)) {
        JSValue te = make_type_error(ctx, "Cannot write to a closed or closing WritableStream");
        JSValue p = stream_promise_rejected(ctx, te);
        JS_FreeValue(ctx, te);
        return p;
    }
    JsWsDefaultCtrl *c = get_ws_ctrl(ctx, ws->controller);
    double sz = 1.0;
    if (c) {
        JSValue sz_fn = JS_DupValue(ctx, c->size_algo);
        bool ok = invoke_size_algo(ctx, sz_fn, chunk, &sz);
        JS_FreeValue(ctx, sz_fn);
        if (!ok) {
            JSValue exc = JS_GetException(ctx);
            ws_start_erroring(ctx, ws_obj, exc);
            JSValue p = stream_promise_rejected(ctx, exc);
            JS_FreeValue(ctx, exc);
            return p;
        }
    }
    w = get_ws_writer(ctx, writer_obj);
    if (!w || JS_IsUndefined(w->stream)) {
        return reject_type_err(ctx, "Writer has been released");
    }
    ws_obj = w->stream;
    ws = unwrap_ws(ctx, ws_obj);
    if (!ws) return reject_type_err(ctx, "writer lost stream");
    if (ws_phase(ws) == WS_STATE_ERRORING || ws_phase(ws) == WS_STATE_ERRORED) {
        return stream_promise_rejected(ctx, ws->stored_error);
    }
    if (ws_phase(ws) == WS_STATE_CLOSED || ws_has_close_req(ws)) {
        return reject_type_err(ctx, "Cannot write to a closed or closing WritableStream");
    }
    if (ws->wr_len >= 65535u) {
        return reject_type_err(ctx, "WritableStream write queue is full");
    }
    c = get_ws_ctrl(ctx, ws->controller);
    WsWriteReq wr;
    wr.kind = REQ_KIND_WRITE;
    wr.chunk = JS_DupValue(ctx, chunk);
    wr.size = sz;
    if (!prom_cap_new(ctx, &wr.cap)) { JS_FreeValue(ctx, wr.chunk); return JS_EXCEPTION; }
    if (!ws_enqueue_req(ctx, ws, &wr)) {
        JS_FreeValue(ctx, wr.chunk);
        prom_cap_free(ctx, &wr.cap);
        return JS_EXCEPTION;
    }
    if (ws_sm_call(&ws->sm_bits, WS_OP_WRITE, 0u) < 0) {
        ws->wr_len--;
        JS_FreeValue(ctx, wr.chunk);
        prom_cap_free(ctx, &wr.cap);
        return reject_type_err(ctx, "Cannot write to WritableStream in current state");
    }
    JSValue ret = JS_DupValue(ctx, wr.cap.promise);
    if (c) c->queue_total_size += sz;
    ws_ctrl_update_bp(ctx, ws_obj);
    ws_advance_queue_if_needed(ctx, ws_obj);
    return ret;
}

static JSValue ws_writer_close(JSContext *ctx, JSValueConst writer_obj) {
    JsWsDefaultWriter *w = get_ws_writer(ctx, writer_obj);
    if (!w) return JS_ThrowTypeError(ctx, "Illegal invocation");
    if (JS_IsUndefined(w->stream)) {
        JSValue te = make_type_error(ctx, "Writer has been released");
        JSValue p = stream_promise_rejected(ctx, te);
        JS_FreeValue(ctx, te);
        return p;
    }
    JSValue ws_obj = w->stream;
    JsWritableStream *ws = unwrap_ws(ctx, ws_obj);
    if (!ws) return JS_ThrowTypeError(ctx, "writer lost stream");
    if (ws_phase(ws) == WS_STATE_CLOSED || ws_phase(ws) == WS_STATE_ERRORED || ws_has_close_req(ws)) {
        JSValue te = make_type_error(ctx, "Cannot close a closed, closing, or errored WritableStream");
        JSValue p = stream_promise_rejected(ctx, te);
        JS_FreeValue(ctx, te);
        return p;
    }
    if (ws_phase(ws) == WS_STATE_ERRORING) {
        return stream_promise_rejected(ctx, ws->stored_error);
    }
    if (!prom_cap_new(ctx, &ws->close_req)) return JS_EXCEPTION;
    WsWriteReq cr;
    cr.kind = REQ_KIND_CLOSE;
    cr.chunk = JS_UNDEFINED;
    cr.size = 0.0;
    cr.cap.promise = JS_DupValue(ctx, ws->close_req.promise);
    cr.cap.resolve = JS_DupValue(ctx, ws->close_req.resolve);
    cr.cap.reject = JS_DupValue(ctx, ws->close_req.reject);
    if (!ws_enqueue_req(ctx, ws, &cr)) {
        prom_cap_free(ctx, &cr.cap);
        prom_cap_free(ctx, &ws->close_req);
        return JS_EXCEPTION;
    }
    int32_t act = ws_sm_call(&ws->sm_bits, WS_OP_CLOSE, 0u);
    if (act < 0) {
        ws->wr_len--;
        prom_cap_free(ctx, &cr.cap);
        prom_cap_free(ctx, &ws->close_req);
        return reject_type_err(ctx, "Cannot close WritableStream in current state");
    }
    JSValue ret = JS_DupValue(ctx, ws->close_req.promise);
    if ((act & WS_ACT_BP_CHANGED_OFF) != 0) {
        prom_call_settle(ctx, w->ready.resolve, JS_UNDEFINED);
    }
    ws_advance_queue_if_needed(ctx, ws_obj);
    return ret;
}

static void ws_writer_release_internal(JSContext *ctx, JSValueConst writer_obj) {
    JsWsDefaultWriter *w = get_ws_writer(ctx, writer_obj);
    if (!w || JS_IsUndefined(w->stream)) return;
    JSValue rel_err = make_type_error(ctx, "Writer lock was released");
    JsWritableStream *ws = unwrap_ws(ctx, w->stream);
    if (ws && (ws_phase(ws) == WS_STATE_WRITABLE || ws_phase(ws) == WS_STATE_ERRORING)) {
        if (ws_has_bp(ws)) {
            prom_call_settle(ctx, w->ready.reject, rel_err);
        } else {
            PromCap nr;
            if (prom_cap_new(ctx, &nr)) {
                prom_call_settle(ctx, nr.reject, rel_err);
                prom_cap_free(ctx, &w->ready);
                w->ready = nr;
            }
        }
        prom_call_settle(ctx, w->closed.reject, rel_err);
    } else {
        PromCap nr, nc;
        if (prom_cap_new(ctx, &nr)) {
            prom_call_settle(ctx, nr.reject, rel_err);
            prom_cap_free(ctx, &w->ready);
            w->ready = nr;
        }
        if (prom_cap_new(ctx, &nc)) {
            prom_call_settle(ctx, nc.reject, rel_err);
            prom_cap_free(ctx, &w->closed);
            w->closed = nc;
        }
    }
    stream_promise_mark_handled(ctx, w->ready.promise);
    stream_promise_mark_handled(ctx, w->closed.promise);
    JS_FreeValue(ctx, rel_err);
    if (ws) {
        (void)ws_sm_call(&ws->sm_bits, WS_OP_RELEASE_LOCK, 0u);
        JS_FreeValue(ctx, ws->writer);
        ws->writer = JS_UNDEFINED;
    }
    JS_FreeValue(ctx, w->stream);
    w->stream = JS_UNDEFINED;
}

static JSValue ws_writer_new(JSContext *ctx, JSValueConst ws_obj) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsWritableStream *ws = unwrap_ws(ctx, ws_obj);
    if (!cls || !ws) return JS_ThrowTypeError(ctx, "Expected a WritableStream");
    if (ws_sm_call(&ws->sm_bits, WS_OP_LOCK, 0u) < 0) return JS_ThrowTypeError(ctx, "WritableStream is locked to a writer");
    JSValue proto = jam_web_get_cached_proto(ctx, GID_WS_DEFAULT_WRITER);
    if (JS_IsException(proto)) { (void)ws_sm_call(&ws->sm_bits, WS_OP_RELEASE_LOCK, 0u); return JS_EXCEPTION; }
    JSValue obj = JS_NewObjectProtoClass(ctx, proto, cls->ws_default_writer);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) { (void)ws_sm_call(&ws->sm_bits, WS_OP_RELEASE_LOCK, 0u); return JS_EXCEPTION; }
    JsWsDefaultWriter *w = (JsWsDefaultWriter *)js_mallocz(ctx, sizeof(*w));
    if (!w) { (void)ws_sm_call(&ws->sm_bits, WS_OP_RELEASE_LOCK, 0u); JS_FreeValue(ctx, obj); return JS_ThrowOutOfMemory(ctx); }
    prom_cap_init_undef(&w->ready);
    prom_cap_init_undef(&w->closed);
    if (!prom_cap_new(ctx, &w->ready) || !prom_cap_new(ctx, &w->closed)) {
        (void)ws_sm_call(&ws->sm_bits, WS_OP_RELEASE_LOCK, 0u);
        prom_cap_free(ctx, &w->ready);
        prom_cap_free(ctx, &w->closed);
        js_free(ctx, w);
        JS_FreeValue(ctx, obj);
        return JS_EXCEPTION;
    }
    w->stream = JS_DupValue(ctx, ws_obj);
    JS_SetOpaque(obj, w);
    ws->writer = JS_DupValue(ctx, obj);

    int ph = ws_phase(ws);
    if (ph == WS_STATE_WRITABLE) {
        if (!ws_has_bp(ws)) prom_call_settle(ctx, w->ready.resolve, JS_UNDEFINED);
    } else if (ph == WS_STATE_ERRORING) {
        prom_call_settle(ctx, w->ready.reject, ws->stored_error);
        stream_promise_mark_handled(ctx, w->ready.promise);
    } else if (ph == WS_STATE_CLOSED) {
        prom_call_settle(ctx, w->ready.resolve, JS_UNDEFINED);
        prom_call_settle(ctx, w->closed.resolve, JS_UNDEFINED);
    } else {
        prom_call_settle(ctx, w->ready.reject, ws->stored_error);
        prom_call_settle(ctx, w->closed.reject, ws->stored_error);
        stream_promise_mark_handled(ctx, w->ready.promise);
        stream_promise_mark_handled(ctx, w->closed.promise);
    }
    return obj;
}

static JSValue ws_start_ok(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JsWritableStream *ws = unwrap_ws(ctx, func_data[0]);
    if (!ws) return JS_UNDEFINED;
    (void)ws_sm_call(&ws->sm_bits, WS_OP_START_COMPLETE, 0u);
    ws_ctrl_update_bp(ctx, func_data[0]);
    ws_advance_queue_if_needed(ctx, func_data[0]);
    return JS_UNDEFINED;
}

static JSValue ws_start_err(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    ws_start_erroring(ctx, func_data[0], argc >= 1 ? argv[0] : JS_UNDEFINED);
    return JS_UNDEFINED;
}

static JSValue ws_create_internal(
    JSContext *ctx, JSValueConst proto,
    JSValueConst underlying_sink,
    JSValueConst start_fn, JSValueConst write_fn, JSValueConst close_fn, JSValueConst abort_fn,
    double hwm, JSValueConst size_fn
) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls) return JS_ThrowInternalError(ctx, "web context missing");
    JSValue ws_obj = JS_NewObjectProtoClass(ctx, proto, cls->writable_stream);
    if (JS_IsException(ws_obj)) return JS_EXCEPTION;
    JsWritableStream *ws = (JsWritableStream *)js_mallocz(ctx, sizeof(*ws));
    if (!ws) { JS_FreeValue(ctx, ws_obj); return JS_ThrowOutOfMemory(ctx); }
    (void)ws_sm_call(&ws->sm_bits, WS_OP_NEW, (hwm <= 0.0) ? 1u : 0u);
    ws->stored_error = JS_UNDEFINED;
    ws->controller = JS_UNDEFINED;
    ws->writer = JS_UNDEFINED;
    ws->in_flight_write_chunk = JS_UNDEFINED;
    ws->pending_abort_reason = JS_UNDEFINED;
    prom_cap_init_undef(&ws->in_flight_write);
    prom_cap_init_undef(&ws->in_flight_close);
    prom_cap_init_undef(&ws->close_req);
    prom_cap_init_undef(&ws->pending_abort_cap);
    JS_SetOpaque(ws_obj, ws);

    JSValue cproto = jam_web_get_cached_proto(ctx, GID_WS_DEFAULT_CONTROLLER);
    if (JS_IsException(cproto)) { JS_FreeValue(ctx, ws_obj); return JS_EXCEPTION; }
    JSValue ctrl_obj = JS_NewObjectProtoClass(ctx, cproto, cls->ws_default_controller);
    JS_FreeValue(ctx, cproto);
    if (JS_IsException(ctrl_obj)) { JS_FreeValue(ctx, ws_obj); return JS_EXCEPTION; }
    JsWsDefaultCtrl *c = (JsWsDefaultCtrl *)js_mallocz(ctx, sizeof(*c));
    if (!c) { JS_FreeValue(ctx, ctrl_obj); JS_FreeValue(ctx, ws_obj); return JS_ThrowOutOfMemory(ctx); }
    c->stream = JS_DupValue(ctx, ws_obj);
    c->signal = jam_web_abort_signal_new_internal(ctx);
    if (JS_IsException(c->signal)) {
        c->signal = JS_UNDEFINED;
        JS_FreeValue(ctx, c->stream);
        js_free(ctx, c);
        JS_FreeValue(ctx, ctrl_obj);
        JS_FreeValue(ctx, ws_obj);
        return JS_EXCEPTION;
    }
    c->write_algo = JS_DupValue(ctx, write_fn);
    c->close_algo = JS_DupValue(ctx, close_fn);
    c->abort_algo = JS_DupValue(ctx, abort_fn);
    c->size_algo = JS_DupValue(ctx, size_fn);
    c->underlying_sink = JS_DupValue(ctx, underlying_sink);
    c->hwm = hwm;
    JS_SetOpaque(ctrl_obj, c);
    ws->controller = ctrl_obj;

    JSValue start_rv = JS_UNDEFINED;
    if (JS_IsFunction(ctx, start_fn)) {
        JSValue args[1] = { ctrl_obj };
        start_rv = JS_Call(ctx, start_fn, underlying_sink, 1, args);
        if (JS_IsException(start_rv)) { JS_FreeValue(ctx, ws_obj); return JS_EXCEPTION; }
    }
    JSValue sp = stream_promise_resolved(ctx, start_rv);
    JS_FreeValue(ctx, start_rv);
    JSValue d = ws_obj;
    chain_promise_then_discard(ctx, sp, ws_start_ok, 0, ws_start_err, 1, 1, &d);
    JS_FreeValue(ctx, sp);
    return ws_obj;
}

static JSValue ws_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    JSValueConst sink = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JSValueConst strat = argc >= 2 ? argv[1] : JS_UNDEFINED;
    if (!JS_IsUndefined(sink) && !is_obj_or_fn(ctx, sink)) {
        return JS_ThrowTypeError(ctx, "underlyingSink must be an object");
    }
    if (!JS_IsUndefined(strat) && !JS_IsNull(strat) && !is_obj_or_fn(ctx, strat)) {
        return JS_ThrowTypeError(ctx, "strategy must be an object");
    }
    JSValue size_fn = JS_UNDEFINED;
    double hwm = 1.0;
    if (!extract_size_algo(ctx, strat, &size_fn) ||
        !extract_hwm(ctx, strat, 1.0, &hwm)) {
        JS_FreeValue(ctx, size_fn);
        return JS_EXCEPTION;
    }
    JSValue type_v = JS_UNDEFINED;
    if (!extract_dict_prop(ctx, sink, "type", &type_v)) {
        JS_FreeValue(ctx, size_fn);
        return JS_EXCEPTION;
    }
    if (!JS_IsUndefined(type_v)) {
        JS_FreeValue(ctx, type_v);
        JS_FreeValue(ctx, size_fn);
        return JS_ThrowRangeError(ctx, "Invalid WritableStream type");
    }
    JSValue start_fn = JS_UNDEFINED, write_fn = JS_UNDEFINED, close_fn = JS_UNDEFINED, abort_fn = JS_UNDEFINED;
    if (!extract_method_opt(ctx, sink, "start", &start_fn) ||
        !extract_method_opt(ctx, sink, "write", &write_fn) ||
        !extract_method_opt(ctx, sink, "close", &close_fn) ||
        !extract_method_opt(ctx, sink, "abort", &abort_fn)) {
        JS_FreeValue(ctx, start_fn); JS_FreeValue(ctx, write_fn); JS_FreeValue(ctx, close_fn);
        JS_FreeValue(ctx, abort_fn); JS_FreeValue(ctx, size_fn);
        return JS_EXCEPTION;
    }
    JSValue proto = jam_web_resolve_subclass_proto(ctx, new_target, GID_WRITABLE_STREAM);
    if (JS_IsException(proto)) {
        JS_FreeValue(ctx, start_fn); JS_FreeValue(ctx, write_fn); JS_FreeValue(ctx, close_fn);
        JS_FreeValue(ctx, abort_fn); JS_FreeValue(ctx, size_fn);
        return JS_EXCEPTION;
    }
    JSValue ws = ws_create_internal(ctx, proto, sink, start_fn, write_fn, close_fn, abort_fn, hwm, size_fn);
    JS_FreeValue(ctx, proto);
    JS_FreeValue(ctx, start_fn); JS_FreeValue(ctx, write_fn); JS_FreeValue(ctx, close_fn);
    JS_FreeValue(ctx, abort_fn); JS_FreeValue(ctx, size_fn);
    return ws;
}

static JSValue ws_get_locked(JSContext *ctx, JSValueConst this_val) {
    JsWritableStream *ws = unwrap_ws(ctx, this_val);
    if (!ws) return JS_ThrowTypeError(ctx, "Illegal invocation");
    return JS_NewBool(ctx, !JS_IsUndefined(ws->writer));
}
static JSValue ws_abort_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    JsWritableStream *ws = unwrap_ws(ctx, this_val);
    if (!ws) return reject_type_err(ctx, "Illegal invocation");
    if (!JS_IsUndefined(ws->writer)) return reject_type_err(ctx, "Cannot abort a locked WritableStream");
    return ws_abort_internal(ctx, this_val, argc >= 1 ? argv[0] : JS_UNDEFINED);
}
static JSValue ws_close_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    JsWritableStream *ws = unwrap_ws(ctx, this_val);
    if (!ws) return reject_type_err(ctx, "Illegal invocation");
    if (!JS_IsUndefined(ws->writer) || ws_phase(ws) == WS_STATE_CLOSED || ws_phase(ws) == WS_STATE_ERRORED || ws_has_close_req(ws)) {
        return reject_type_err(ctx, "Cannot close a locked, closed, closing, or errored WritableStream");
    }
    JSValue w = ws_writer_new(ctx, this_val);
    if (JS_IsException(w)) return JS_EXCEPTION;
    JSValue p = ws_writer_close(ctx, w);
    ws_writer_release_internal(ctx, w);
    JS_FreeValue(ctx, w);
    return p;
}
static JSValue ws_get_writer_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    return ws_writer_new(ctx, this_val);
}

static JSValue ws_wr_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    (void)new_target;
    if (argc < 1) return JS_ThrowTypeError(ctx, "WritableStreamDefaultWriter requires 1 argument");
    return ws_writer_new(ctx, argv[0]);
}
static JSValue ws_wr_get_closed(JSContext *ctx, JSValueConst this_val) {
    JsWsDefaultWriter *w = get_ws_writer(ctx, this_val);
    if (!w) {
        JSValue te = make_type_error(ctx, "Illegal invocation");
        JSValue p = stream_promise_rejected(ctx, te);
        JS_FreeValue(ctx, te);
        return p;
    }
    return JS_DupValue(ctx, w->closed.promise);
}
static JSValue ws_wr_get_ready(JSContext *ctx, JSValueConst this_val) {
    JsWsDefaultWriter *w = get_ws_writer(ctx, this_val);
    if (!w) {
        JSValue te = make_type_error(ctx, "Illegal invocation");
        JSValue p = stream_promise_rejected(ctx, te);
        JS_FreeValue(ctx, te);
        return p;
    }
    return JS_DupValue(ctx, w->ready.promise);
}
static JSValue ws_wr_get_desired(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsWsDefaultWriter *w = cls ? (JsWsDefaultWriter *)JS_GetOpaque2(ctx, this_val, cls->ws_default_writer) : NULL;
    if (!w) return JS_EXCEPTION;
    if (JS_IsUndefined(w->stream)) return JS_ThrowTypeError(ctx, "writer is released");
    JsWritableStream *ws = unwrap_ws(ctx, w->stream);
    if (!ws) return JS_NULL;
    if (ws_phase(ws) == WS_STATE_ERRORED || ws_phase(ws) == WS_STATE_ERRORING) return JS_NULL;
    if (ws_phase(ws) == WS_STATE_CLOSED) return JS_NewInt32(ctx, 0);
    JsWsDefaultCtrl *c = get_ws_ctrl(ctx, ws->controller);
    return JS_NewFloat64(ctx, c ? (c->hwm - c->queue_total_size) : 0.0);
}
static JSValue ws_wr_abort(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    JsWsDefaultWriter *w = get_ws_writer(ctx, this_val);
    if (!w) return reject_type_err(ctx, "Illegal invocation");
    if (JS_IsUndefined(w->stream)) return reject_type_err(ctx, "Writer has been released");
    return ws_abort_internal(ctx, w->stream, argc >= 1 ? argv[0] : JS_UNDEFINED);
}
static JSValue ws_wr_close_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    if (!get_ws_writer(ctx, this_val)) return reject_type_err(ctx, "Illegal invocation");
    return ws_writer_close(ctx, this_val);
}
static JSValue ws_wr_write_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (!get_ws_writer(ctx, this_val)) return reject_type_err(ctx, "Illegal invocation");
    return ws_writer_write(ctx, this_val, argc >= 1 ? argv[0] : JS_UNDEFINED);
}
static JSValue ws_wr_release_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls || !JS_GetOpaque2(ctx, this_val, cls->ws_default_writer)) return JS_EXCEPTION;
    ws_writer_release_internal(ctx, this_val);
    return JS_UNDEFINED;
}

static JSValue ws_ctrl_get_signal(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsWsDefaultCtrl *c = cls ? (JsWsDefaultCtrl *)JS_GetOpaque2(ctx, this_val, cls->ws_default_controller) : NULL;
    return c ? JS_DupValue(ctx, c->signal) : JS_EXCEPTION;
}
static JSValue ws_ctrl_error(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsWsDefaultCtrl *c = cls ? (JsWsDefaultCtrl *)JS_GetOpaque2(ctx, this_val, cls->ws_default_controller) : NULL;
    if (!c) return JS_EXCEPTION;
    ws_start_erroring(ctx, c->stream, argc >= 1 ? argv[0] : JS_UNDEFINED);
    return JS_UNDEFINED;
}

/* ============================================================================
 * 4. TransformStream
 * ============================================================================ */

static void ts_set_backpressure(JSContext *ctx, JSValueConst ts_obj, bool backpressure) {
    JsTransformStream *t = unwrap_ts(ctx, ts_obj);
    if (!t || (t->backpressure != 0u) == backpressure) return;
    if (!JS_IsUndefined(t->backpressure_change_res)) {
        prom_call_settle(ctx, t->backpressure_change_res, JS_UNDEFINED);
    }
    JS_FreeValue(ctx, t->backpressure_change_prom);
    JS_FreeValue(ctx, t->backpressure_change_res);
    JS_FreeValue(ctx, t->backpressure_change_rej);
    PromCap nc;
    if (prom_cap_new(ctx, &nc)) {
        t->backpressure_change_prom = nc.promise;
        t->backpressure_change_res = nc.resolve;
        t->backpressure_change_rej = nc.reject;
    } else {
        t->backpressure_change_prom = JS_UNDEFINED;
        t->backpressure_change_res = JS_UNDEFINED;
        t->backpressure_change_rej = JS_UNDEFINED;
    }
    t->backpressure = backpressure ? 1u : 0u;
}

static void ts_error_both(JSContext *ctx, JSValueConst ts_obj, JSValueConst e) {
    JsTransformStream *t = unwrap_ts(ctx, ts_obj);
    if (!t) return;
    JsReadableStream *rs = unwrap_rs(ctx, t->readable);
    if (rs) rs_def_ctrl_error_internal(ctx, rs->controller, e);
    ts_error_writable_and_unblock(ctx, ts_obj, e);
}

static void ts_error_writable_and_unblock(JSContext *ctx, JSValueConst ts_obj, JSValueConst e) {
    JsTransformStream *t = unwrap_ts(ctx, ts_obj);
    if (!t) return;
    JsWritableStream *ws = unwrap_ws(ctx, t->writable);
    if (ws) ws_start_erroring(ctx, t->writable, e);
    if (t->backpressure) ts_set_backpressure(ctx, ts_obj, false);
}

static JSValue ts_transform_err(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    JSValueConst err = argc >= 1 ? argv[0] : JS_UNDEFINED;
    ts_error_both(ctx, func_data[0], err);
    return stream_promise_rejected(ctx, err);
}

static JSValue ts_run_transform(JSContext *ctx, JSValueConst ts_obj, JSValueConst chunk) {
    JsTransformStream *t = unwrap_ts(ctx, ts_obj);
    if (!t) return stream_promise_resolved(ctx, JS_UNDEFINED);
    JsTsDefaultCtrl *tc = get_ts_ctrl(ctx, t->controller);
    if (!tc || JS_IsUndefined(tc->transform_algo)) {
        JsReadableStream *rs = unwrap_rs(ctx, t->readable);
        if (rs && !rs_def_ctrl_enqueue_internal(ctx, rs->controller, chunk)) {
            JSValue exc = JS_GetException(ctx);
            ts_error_both(ctx, ts_obj, exc);
            JSValue rej = stream_promise_rejected(ctx, exc);
            JS_FreeValue(ctx, exc);
            return rej;
        }
        return stream_promise_resolved(ctx, JS_UNDEFINED);
    }
    JSValue args[2] = { chunk, t->controller };
    JSValue tf_fn = JS_DupValue(ctx, tc->transform_algo);
    JSValue xform_this = JS_DupValue(ctx, tc->transformer);
    JSValue p = stream_promise_call(ctx, tf_fn, xform_this, 2, args);
    JS_FreeValue(ctx, xform_this);
    JS_FreeValue(ctx, tf_fn);
    JSValue d = ts_obj;
    JSValue err_fn = JS_NewCFunctionData2(ctx, ts_transform_err, "", 1, 0, 1, &d);
    JSValue out = stream_promise_then(ctx, p, JS_UNDEFINED, err_fn);
    JS_FreeValue(ctx, err_fn);
    JS_FreeValue(ctx, p);
    return out;
}

static JSValue ts_bp_write_then(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JSValueConst ts_obj = func_data[0];
    JSValueConst chunk = func_data[1];
    JsTransformStream *t = unwrap_ts(ctx, ts_obj);
    if (!t) return stream_promise_resolved(ctx, JS_UNDEFINED);
    JsWritableStream *ws = unwrap_ws(ctx, t->writable);
    if (ws && (ws_phase(ws) == WS_STATE_ERRORING || ws_phase(ws) == WS_STATE_ERRORED)) {
        return stream_promise_rejected(ctx, ws->stored_error);
    }
    return ts_run_transform(ctx, ts_obj, chunk);
}

static JSValue ts_sink_write(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    JSValueConst ts_obj = func_data[0];
    JsTransformStream *t = unwrap_ts(ctx, ts_obj);
    if (!t) return JS_UNDEFINED;
    JSValueConst chunk = argc >= 1 ? argv[0] : JS_UNDEFINED;
    if (t->backpressure && !JS_IsUndefined(t->backpressure_change_prom)) {
        JSValue data2[2] = { ts_obj, chunk };
        JSValue then_fn = JS_NewCFunctionData2(ctx, ts_bp_write_then, "", 0, 0, 2, data2);
        JSValue out = stream_promise_then(ctx, t->backpressure_change_prom, then_fn, JS_UNDEFINED);
        JS_FreeValue(ctx, then_fn);
        return out;
    }
    return ts_run_transform(ctx, ts_obj, chunk);
}

static JSValue ts_flush_done_ok(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JsTransformStream *t = unwrap_ts(ctx, func_data[0]);
    if (!t) return JS_UNDEFINED;
    JsReadableStream *rs = unwrap_rs(ctx, t->readable);
    if (rs && rs_phase(rs) == RS_STATE_READABLE) rs_def_ctrl_close_internal(ctx, rs->controller);
    return JS_UNDEFINED;
}

static JSValue ts_flush_done_err(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    JSValueConst err = argc >= 1 ? argv[0] : JS_UNDEFINED;
    ts_error_both(ctx, func_data[0], err);
    return JS_UNDEFINED;
}

static JSValue ts_sink_close(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JSValueConst ts_obj = func_data[0];
    JsTransformStream *t = unwrap_ts(ctx, ts_obj);
    if (!t) return JS_UNDEFINED;
    JsTsDefaultCtrl *tc = get_ts_ctrl(ctx, t->controller);
    if (!tc || JS_IsUndefined(tc->flush_algo)) {
        JsReadableStream *rs = unwrap_rs(ctx, t->readable);
        if (rs && rs_phase(rs) == RS_STATE_READABLE) rs_def_ctrl_close_internal(ctx, rs->controller);
        return stream_promise_resolved(ctx, JS_UNDEFINED);
    }
    JSValue args[1] = { t->controller };
    JSValue flush_fn = JS_DupValue(ctx, tc->flush_algo);
    JSValue xform_this = JS_DupValue(ctx, tc->transformer);
    JSValue p = stream_promise_call(ctx, flush_fn, xform_this, 1, args);
    JS_FreeValue(ctx, xform_this);
    JS_FreeValue(ctx, flush_fn);
    JSValue d = ts_obj;
    JSValue out = chain_promise_then(ctx, p, ts_flush_done_ok, 0, ts_flush_done_err, 1, 1, &d);
    JS_FreeValue(ctx, p);
    return out;
}

static JSValue ts_abort_done_ok(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JSValueConst ts_obj = func_data[0];
    JSValueConst reason = func_data[1];
    JsTransformStream *t = unwrap_ts(ctx, ts_obj);
    if (!t) return JS_UNDEFINED;
    JsReadableStream *rs = unwrap_rs(ctx, t->readable);
    if (rs && rs_phase(rs) == RS_STATE_ERRORED) {
        return stream_promise_rejected(ctx, rs->stored_error);
    }
    ts_error_both(ctx, ts_obj, reason);
    return JS_UNDEFINED;
}

static JSValue ts_abort_done_err(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    JSValueConst err = argc >= 1 ? argv[0] : JS_UNDEFINED;
    ts_error_both(ctx, func_data[0], err);
    return stream_promise_rejected(ctx, err);
}

static JSValue ts_sink_abort(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    JSValueConst ts_obj = func_data[0];
    JSValueConst reason = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JsTransformStream *t = unwrap_ts(ctx, ts_obj);
    if (!t) return JS_UNDEFINED;
    JsTsDefaultCtrl *tc = get_ts_ctrl(ctx, t->controller);
    if (tc && !JS_IsUndefined(tc->cancel_algo)) {
        JSValue args[1] = { reason };
        JSValue cancel_fn = JS_DupValue(ctx, tc->cancel_algo);
        JSValue xform_this = JS_DupValue(ctx, tc->transformer);
        JSValue p = stream_promise_call(ctx, cancel_fn, xform_this, 1, args);
        JS_FreeValue(ctx, xform_this);
        JS_FreeValue(ctx, cancel_fn);
        JSValue data2[2] = { ts_obj, reason };
        JSValue ok_fn = JS_NewCFunctionData2(ctx, ts_abort_done_ok, "", 0, 0, 2, data2);
        JSValue err_fn = JS_NewCFunctionData2(ctx, ts_abort_done_err, "", 1, 0, 1, &data2[0]);
        JSValue out = stream_promise_then(ctx, p, ok_fn, err_fn);
        JS_FreeValue(ctx, ok_fn);
        JS_FreeValue(ctx, err_fn);
        JS_FreeValue(ctx, p);
        return out;
    }
    ts_error_both(ctx, ts_obj, reason);
    return stream_promise_resolved(ctx, JS_UNDEFINED);
}

static JSValue ts_src_pull(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JSValueConst ts_obj = func_data[0];
    JsTransformStream *t = unwrap_ts(ctx, ts_obj);
    if (!t) return JS_UNDEFINED;
    ts_set_backpressure(ctx, ts_obj, false);
    return JS_IsUndefined(t->backpressure_change_prom)
        ? stream_promise_resolved(ctx, JS_UNDEFINED)
        : JS_DupValue(ctx, t->backpressure_change_prom);
}

static JSValue ts_src_cancel(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    JSValueConst ts_obj = func_data[0];
    JSValueConst reason = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JsTransformStream *t = unwrap_ts(ctx, ts_obj);
    if (!t) return JS_UNDEFINED;
    JsTsDefaultCtrl *tc = get_ts_ctrl(ctx, t->controller);
    if (tc && !JS_IsUndefined(tc->cancel_algo)) {
        JSValue args[1] = { reason };
        JSValue cancel_fn = JS_DupValue(ctx, tc->cancel_algo);
        JSValue xform_this = JS_DupValue(ctx, tc->transformer);
        JSValue p = stream_promise_call(ctx, cancel_fn, xform_this, 1, args);
        JS_FreeValue(ctx, xform_this);
        JS_FreeValue(ctx, cancel_fn);
        ts_error_writable_and_unblock(ctx, ts_obj, reason);
        return p;
    }
    ts_error_writable_and_unblock(ctx, ts_obj, reason);
    return stream_promise_resolved(ctx, JS_UNDEFINED);
}

static JSValue ts_ctrl_get_desired(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsTsDefaultCtrl *tc = cls ? (JsTsDefaultCtrl *)JS_GetOpaque2(ctx, this_val, cls->ts_default_controller) : NULL;
    if (!tc) return JS_EXCEPTION;
    JsTransformStream *t = unwrap_ts(ctx, tc->stream);
    if (!t) return JS_NULL;
    JsReadableStream *rs = unwrap_rs(ctx, t->readable);
    JsRsDefaultCtrl *rc = rs ? get_rs_def_ctrl(ctx, rs->controller) : NULL;
    if (!rc) return JS_NULL;
    double d = rs_def_ctrl_desired_size(ctx, rc);
    return isnan(d) ? JS_NULL : JS_NewFloat64(ctx, d);
}
static JSValue ts_ctrl_enqueue(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsTsDefaultCtrl *tc = cls ? (JsTsDefaultCtrl *)JS_GetOpaque2(ctx, this_val, cls->ts_default_controller) : NULL;
    if (!tc) return JS_EXCEPTION;
    JsTransformStream *t = unwrap_ts(ctx, tc->stream);
    if (!t) return JS_ThrowTypeError(ctx, "TransformStream gone");
    JsReadableStream *rs = unwrap_rs(ctx, t->readable);
    JsRsDefaultCtrl *rc = rs ? get_rs_def_ctrl(ctx, rs->controller) : NULL;
    if (!rc || rs_phase(rs) != RS_STATE_READABLE || rs_close_req(rs)) {
        return JS_ThrowTypeError(ctx, "Cannot enqueue to closed or errored TransformStream");
    }
    if (!rs_def_ctrl_enqueue_internal(ctx, rs->controller, argc >= 1 ? argv[0] : JS_UNDEFINED)) {
        JSValue exc = JS_GetException(ctx);
        ts_error_writable_and_unblock(ctx, tc->stream, exc);
        JS_Throw(ctx, exc);
        return JS_EXCEPTION;
    }
    double d = rs_def_ctrl_desired_size(ctx, rc);
    if (!isnan(d) && d <= 0.0) {
        ts_set_backpressure(ctx, tc->stream, true);
    }
    return JS_UNDEFINED;
}
static JSValue ts_ctrl_error(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsTsDefaultCtrl *tc = cls ? (JsTsDefaultCtrl *)JS_GetOpaque2(ctx, this_val, cls->ts_default_controller) : NULL;
    if (!tc) return JS_EXCEPTION;
    ts_error_both(ctx, tc->stream, argc >= 1 ? argv[0] : JS_UNDEFINED);
    return JS_UNDEFINED;
}
static JSValue ts_start_thunk(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JsTransformStream *t = unwrap_ts(ctx, func_data[0]);
    if (!t) return JS_UNDEFINED;
    return JS_DupValue(ctx, t->start_cap.promise);
}

static JSValue ts_ctrl_terminate(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsTsDefaultCtrl *tc = cls ? (JsTsDefaultCtrl *)JS_GetOpaque2(ctx, this_val, cls->ts_default_controller) : NULL;
    if (!tc) return JS_EXCEPTION;
    JsTransformStream *t = unwrap_ts(ctx, tc->stream);
    if (!t) return JS_UNDEFINED;
    JsReadableStream *rs = unwrap_rs(ctx, t->readable);
    if (rs && rs_phase(rs) == RS_STATE_READABLE) rs_def_ctrl_close_internal(ctx, rs->controller);
    JSValue te = make_type_error(ctx, "TransformStream has been terminated");
    ts_error_writable_and_unblock(ctx, tc->stream, te);
    JS_FreeValue(ctx, te);
    return JS_UNDEFINED;
}

static JSValue ts_build_obj(
    JSContext *ctx, JSValueConst proto,
    JSValueConst transformer,
    JSValueConst start_fn, JSValueConst transform_fn, JSValueConst flush_fn, JSValueConst cancel_fn,
    double w_hwm, JSValueConst w_size,
    double r_hwm, JSValueConst r_size
) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls) return JS_ThrowInternalError(ctx, "web context missing");
    JSValue ts_obj = JS_NewObjectProtoClass(ctx, proto, cls->transform_stream);
    if (JS_IsException(ts_obj)) return JS_EXCEPTION;
    JsTransformStream *t = (JsTransformStream *)js_mallocz(ctx, sizeof(*t));
    if (!t) { JS_FreeValue(ctx, ts_obj); return JS_ThrowOutOfMemory(ctx); }
    t->readable = JS_UNDEFINED;
    t->writable = JS_UNDEFINED;
    t->controller = JS_UNDEFINED;
    prom_cap_init_undef(&t->start_cap);
    t->backpressure_change_prom = JS_UNDEFINED;
    t->backpressure_change_res = JS_UNDEFINED;
    t->backpressure_change_rej = JS_UNDEFINED;
    JS_SetOpaque(ts_obj, t);

    PromCap bpc;
    if (prom_cap_new(ctx, &bpc)) {
        t->backpressure_change_prom = bpc.promise;
        t->backpressure_change_res = bpc.resolve;
        t->backpressure_change_rej = bpc.reject;
    }

    JSValue cproto = jam_web_get_cached_proto(ctx, GID_TS_DEFAULT_CONTROLLER);
    if (JS_IsException(cproto)) { JS_FreeValue(ctx, ts_obj); return JS_EXCEPTION; }
    JSValue ctrl_obj = JS_NewObjectProtoClass(ctx, cproto, cls->ts_default_controller);
    JS_FreeValue(ctx, cproto);
    JsTsDefaultCtrl *tc = (JsTsDefaultCtrl *)js_mallocz(ctx, sizeof(*tc));
    if (!tc || JS_IsException(ctrl_obj)) { js_free(ctx, tc); JS_FreeValue(ctx, ctrl_obj); JS_FreeValue(ctx, ts_obj); return JS_ThrowOutOfMemory(ctx); }
    tc->stream = JS_DupValue(ctx, ts_obj);
    tc->transform_algo = JS_DupValue(ctx, transform_fn);
    tc->flush_algo = JS_DupValue(ctx, flush_fn);
    tc->cancel_algo = JS_DupValue(ctx, cancel_fn);
    tc->transformer = JS_DupValue(ctx, transformer);
    JS_SetOpaque(ctrl_obj, tc);
    t->controller = ctrl_obj;

    if (!prom_cap_new(ctx, &t->start_cap)) { JS_FreeValue(ctx, ts_obj); return JS_EXCEPTION; }
    t->backpressure = 1u;

    JSValue start_gate = JS_NewCFunctionData2(ctx, ts_start_thunk, "start", 0, 0, 1, &ts_obj);
    JSValue w_write = JS_NewCFunctionData2(ctx, ts_sink_write, "write", 1, 0, 1, &ts_obj);
    JSValue w_close = JS_NewCFunctionData2(ctx, ts_sink_close, "close", 0, 0, 1, &ts_obj);
    JSValue w_abort = JS_NewCFunctionData2(ctx, ts_sink_abort, "abort", 1, 0, 1, &ts_obj);
    JSValue r_pull = JS_NewCFunctionData2(ctx, ts_src_pull, "pull", 0, 0, 1, &ts_obj);
    JSValue r_cancel = JS_NewCFunctionData2(ctx, ts_src_cancel, "cancel", 1, 0, 1, &ts_obj);
    JSValue ws_proto = jam_web_get_cached_proto(ctx, GID_WRITABLE_STREAM);
    JSValue rs_proto = jam_web_get_cached_proto(ctx, GID_READABLE_STREAM);
    t->writable = ws_create_internal(ctx, ws_proto, JS_UNDEFINED, start_gate, w_write, w_close, w_abort, w_hwm, w_size);
    t->readable = rs_create_internal(ctx, rs_proto, JS_UNDEFINED, start_gate, r_pull, r_cancel, r_hwm, r_size, false, false, 0u);
    JS_FreeValue(ctx, ws_proto); JS_FreeValue(ctx, rs_proto);
    JS_FreeValue(ctx, start_gate);
    JS_FreeValue(ctx, w_write); JS_FreeValue(ctx, w_close); JS_FreeValue(ctx, w_abort);
    JS_FreeValue(ctx, r_pull); JS_FreeValue(ctx, r_cancel);
    if (JS_IsException(t->writable) || JS_IsException(t->readable)) { JS_FreeValue(ctx, ts_obj); return JS_EXCEPTION; }
    JSValue start_rv = JS_UNDEFINED;
    if (JS_IsFunction(ctx, start_fn)) {
        JSValue args[1] = { ctrl_obj };
        start_rv = JS_Call(ctx, start_fn, transformer, 1, args);
        if (JS_IsException(start_rv)) { JS_FreeValue(ctx, ts_obj); return JS_EXCEPTION; }
    }
    prom_call_settle(ctx, t->start_cap.resolve, start_rv);
    JS_FreeValue(ctx, start_rv);
    return ts_obj;
}

JSValue jam_web_ts_create_pair(
    JSContext *ctx,
    JSValueConst transform_fn,
    JSValueConst flush_fn,
    JSValueConst cancel_fn,
    double writable_hwm,
    double readable_hwm
) {
    JSValue proto = jam_web_get_cached_proto(ctx, GID_TRANSFORM_STREAM);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    JSValue ts = ts_build_obj(ctx, proto, JS_UNDEFINED, JS_UNDEFINED, transform_fn, flush_fn, cancel_fn,
                              writable_hwm, JS_UNDEFINED, readable_hwm, JS_UNDEFINED);
    JS_FreeValue(ctx, proto);
    return ts;
}

static JSValue ts_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    JSValueConst xform = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JSValueConst w_strat = argc >= 2 ? argv[1] : JS_UNDEFINED;
    JSValueConst r_strat = argc >= 3 ? argv[2] : JS_UNDEFINED;
    if (!JS_IsUndefined(xform) && !is_obj_or_fn(ctx, xform)) {
        return JS_ThrowTypeError(ctx, "transformer must be an object");
    }
    JSValue w_size = JS_UNDEFINED, r_size = JS_UNDEFINED;
    double w_hwm = 1.0, r_hwm = 0.0;
    if (!extract_size_algo(ctx, w_strat, &w_size) ||
        !extract_hwm(ctx, w_strat, 1.0, &w_hwm) ||
        !extract_size_algo(ctx, r_strat, &r_size) ||
        !extract_hwm(ctx, r_strat, 0.0, &r_hwm)) {
        JS_FreeValue(ctx, w_size); JS_FreeValue(ctx, r_size);
        return JS_EXCEPTION;
    }
    JSValue rt_v = JS_UNDEFINED, wt_v = JS_UNDEFINED;
    if (!extract_dict_prop(ctx, xform, "readableType", &rt_v) ||
        !extract_dict_prop(ctx, xform, "writableType", &wt_v)) {
        JS_FreeValue(ctx, rt_v); JS_FreeValue(ctx, wt_v);
        JS_FreeValue(ctx, w_size); JS_FreeValue(ctx, r_size);
        return JS_EXCEPTION;
    }
    if (!JS_IsUndefined(rt_v) || !JS_IsUndefined(wt_v)) {
        JS_FreeValue(ctx, rt_v); JS_FreeValue(ctx, wt_v);
        JS_FreeValue(ctx, w_size); JS_FreeValue(ctx, r_size);
        return JS_ThrowRangeError(ctx, "TransformStream readableType and writableType are not supported");
    }
    JSValue start_fn = JS_UNDEFINED, tf_fn = JS_UNDEFINED, fl_fn = JS_UNDEFINED, cn_fn = JS_UNDEFINED;
    if (!extract_method_opt(ctx, xform, "start", &start_fn) ||
        !extract_method_opt(ctx, xform, "transform", &tf_fn) ||
        !extract_method_opt(ctx, xform, "flush", &fl_fn) ||
        !extract_method_opt(ctx, xform, "cancel", &cn_fn)) {
        JS_FreeValue(ctx, start_fn); JS_FreeValue(ctx, tf_fn); JS_FreeValue(ctx, fl_fn); JS_FreeValue(ctx, cn_fn);
        JS_FreeValue(ctx, w_size); JS_FreeValue(ctx, r_size);
        return JS_EXCEPTION;
    }
    JSValue proto = jam_web_resolve_subclass_proto(ctx, new_target, GID_TRANSFORM_STREAM);
    if (JS_IsException(proto)) {
        JS_FreeValue(ctx, start_fn); JS_FreeValue(ctx, tf_fn); JS_FreeValue(ctx, fl_fn); JS_FreeValue(ctx, cn_fn);
        JS_FreeValue(ctx, w_size); JS_FreeValue(ctx, r_size);
        return JS_EXCEPTION;
    }
    JSValue ts = ts_build_obj(ctx, proto, xform, start_fn, tf_fn, fl_fn, cn_fn, w_hwm, w_size, r_hwm, r_size);
    JS_FreeValue(ctx, proto);
    JS_FreeValue(ctx, start_fn); JS_FreeValue(ctx, tf_fn); JS_FreeValue(ctx, fl_fn); JS_FreeValue(ctx, cn_fn);
    JS_FreeValue(ctx, w_size); JS_FreeValue(ctx, r_size);
    return ts;
}

static JSValue ts_get_readable(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsTransformStream *t = cls ? (JsTransformStream *)JS_GetOpaque2(ctx, this_val, cls->transform_stream) : NULL;
    return t ? JS_DupValue(ctx, t->readable) : JS_EXCEPTION;
}
static JSValue ts_get_writable(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JsTransformStream *t = cls ? (JsTransformStream *)JS_GetOpaque2(ctx, this_val, cls->transform_stream) : NULL;
    return t ? JS_DupValue(ctx, t->writable) : JS_EXCEPTION;
}

/* ============================================================================
 * 5. Worker Streaming Response Bridge (`Response(ReadableStream)`)
 * ============================================================================ */

int jam_web_is_readable_stream(JSContext *ctx, JSValueConst val) {
    return unwrap_rs(ctx, val) != NULL ? 1 : 0;
}

static JSValue rs_bridge_on_fulfill(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    JSValueConst enq_fn = func_data[0];
    JSValueConst cls_fn = func_data[1];
    JSValueConst err_fn = func_data[2];
    JSValueConst res = argc >= 1 ? argv[0] : JS_UNDEFINED;
    bool done = false;
    if (!get_prop_bool(ctx, res, "done", &done)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        JSValue code = JS_NewUint32(ctx, 12u);
        JSValue er = JS_Call(ctx, err_fn, JS_UNDEFINED, 1, &code);
        JS_FreeValue(ctx, code);
        if (JS_IsException(er)) JS_FreeValue(ctx, JS_GetException(ctx));
        else JS_FreeValue(ctx, er);
        return JS_UNDEFINED;
    }
    if (done) {
        JSValue rv = JS_Call(ctx, cls_fn, JS_UNDEFINED, 0, NULL);
        if (JS_IsException(rv)) JS_FreeValue(ctx, JS_GetException(ctx));
        else JS_FreeValue(ctx, rv);
        return JS_UNDEFINED;
    }
    JSValue val = JS_GetPropertyStr(ctx, res, "value");
    JSValue rv = JS_Call(ctx, enq_fn, JS_UNDEFINED, 1, &val);
    JS_FreeValue(ctx, val);
    if (JS_IsException(rv)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        JSValue code = JS_NewUint32(ctx, 12u);
        JSValue er = JS_Call(ctx, err_fn, JS_UNDEFINED, 1, &code);
        JS_FreeValue(ctx, code);
        if (JS_IsException(er)) JS_FreeValue(ctx, JS_GetException(ctx));
        else JS_FreeValue(ctx, er);
    } else {
        JS_FreeValue(ctx, rv);
    }
    return JS_UNDEFINED;
}

static JSValue rs_bridge_on_reject(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JSValue code = JS_NewUint32(ctx, 12u);
    JSValue rv = JS_Call(ctx, func_data[0], JS_UNDEFINED, 1, &code);
    JS_FreeValue(ctx, code);
    if (JS_IsException(rv)) JS_FreeValue(ctx, JS_GetException(ctx));
    else JS_FreeValue(ctx, rv);
    return JS_UNDEFINED;
}

static JSValue rs_bridge_pull_cb(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    if (argc < 3) return JS_UNDEFINED;
    JSValue p = rs_def_reader_read(ctx, func_data[0]);
    if (JS_IsException(p)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        JSValue code = JS_NewUint32(ctx, 12u);
        JSValue er = JS_Call(ctx, argv[2], JS_UNDEFINED, 1, &code);
        JS_FreeValue(ctx, code);
        if (JS_IsException(er)) JS_FreeValue(ctx, JS_GetException(ctx));
        else JS_FreeValue(ctx, er);
        return JS_UNDEFINED;
    }
    JSValue ok_data[3] = { argv[0], argv[1], argv[2] };
    JSValue ok_fn = JS_NewCFunctionData2(ctx, rs_bridge_on_fulfill, "", 1, 0, 3, ok_data);
    JSValue err_data[1] = { argv[2] };
    JSValue err_fn = JS_NewCFunctionData2(ctx, rs_bridge_on_reject, "", 1, 0, 1, err_data);
    JSValue ch = stream_promise_then(ctx, p, ok_fn, err_fn);
    JS_FreeValue(ctx, ok_fn);
    JS_FreeValue(ctx, err_fn);
    JS_FreeValue(ctx, p);
    return ch;
}

JSValue jam_web_rs_make_pull_fn(JSContext *ctx, JSValueConst rs_val) {
    JSValue reader = rs_def_reader_new(ctx, rs_val);
    if (JS_IsException(reader)) return JS_EXCEPTION;
    JSValue pull_fn = JS_NewCFunctionData2(ctx, rs_bridge_pull_cb, "__jamStreamPull", 3, 0, 1, &reader);
    JS_FreeValue(ctx, reader);
    return pull_fn;
}

void jam_web_rs_bridge_release(JSContext *ctx, JSValueConst rs_val) {
    JsReadableStream *rs = unwrap_rs(ctx, rs_val);
    if (!rs || JS_IsUndefined(rs->reader)) return;
    JSValue reader = JS_DupValue(ctx, rs->reader);
    JsRsDefaultReader *dr = get_rs_def_reader(ctx, reader);
    if (!dr) { JS_FreeValue(ctx, reader); return; }
    if (rs_phase(rs) == RS_STATE_READABLE) {
        JSValue cp = rs_cancel_internal(ctx, rs_val, JS_UNDEFINED);
        if (JS_IsException(cp)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
        } else {
            stream_promise_mark_handled(ctx, cp);
            JS_FreeValue(ctx, cp);
        }
    }
    rs_def_reader_release_internal(ctx, reader);
    JS_FreeValue(ctx, reader);
}

/* Host-backed ReadableStream & minimal request body helpers (`qjs_adapter.c`). */

JSValue jam_web_rs_create_host_source(
    JSContext *ctx, JSValueConst pull_fn, JSValueConst cancel_fn, double hwm
) {
    JSValue rs_proto = jam_web_get_cached_proto(ctx, GID_READABLE_STREAM);
    if (JS_IsException(rs_proto)) return JS_EXCEPTION;
    JSValue rs = rs_create_internal(
        ctx, rs_proto, JS_UNDEFINED, JS_UNDEFINED, pull_fn, cancel_fn,
        hwm, JS_UNDEFINED, false, false, 0u
    );
    JS_FreeValue(ctx, rs_proto);
    return rs;
}

JSValue jam_web_rs_create_from_bytes(
    JSContext *ctx, const uint8_t *data, size_t len
) {
    JSValue rs = jam_web_rs_create_host_source(ctx, JS_UNDEFINED, JS_UNDEFINED, 1.0);
    if (JS_IsException(rs)) return JS_EXCEPTION;
    JsReadableStream *r = unwrap_rs(ctx, rs);
    if (r) {
        if (len > 0u && data != NULL) {
            if (jam_web_rs_ctrl_enqueue_bytes(ctx, r->controller, data, len) != 0) {
                JS_FreeValue(ctx, rs);
                return JS_EXCEPTION;
            }
        }
        rs_def_ctrl_close_internal(ctx, r->controller);
    }
    return rs;
}

int jam_web_rs_is_disturbed(JSContext *ctx, JSValueConst rs_val) {
    JsReadableStream *rs = unwrap_rs(ctx, rs_val);
    if (!rs) return 0;
    return ((rs->sm_bits >> 4) & 1u) != 0u ? 1 : 0;
}

JSValue jam_web_rs_get_controller(JSContext *ctx, JSValueConst rs_val) {
    JsReadableStream *rs = unwrap_rs(ctx, rs_val);
    if (!rs) return JS_UNDEFINED;
    return JS_DupValue(ctx, rs->controller);
}

int jam_web_rs_ctrl_enqueue_bytes(
    JSContext *ctx, JSValueConst ctrl_obj, const uint8_t *data, size_t len
) {
    if (len == 0u) return 0;
    if (!data) return -1;
    JSValue u8 = JS_NewUint8ArrayCopy(ctx, data, len);
    if (JS_IsException(u8)) return -1;
    bool ok = rs_def_ctrl_enqueue_internal(ctx, ctrl_obj, u8);
    JS_FreeValue(ctx, u8);
    return ok ? 0 : -1;
}

void jam_web_rs_ctrl_close(JSContext *ctx, JSValueConst ctrl_obj) {
    rs_def_ctrl_close_internal(ctx, ctrl_obj);
}

void jam_web_rs_ctrl_error(JSContext *ctx, JSValueConst ctrl_obj, const char *msg) {
    JSValue err = make_type_error(ctx, msg ? msg : "Request body stream error");
    if (JS_IsException(err)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        err = JS_UNDEFINED;
    }
    rs_def_ctrl_error_internal(ctx, ctrl_obj, err);
    JS_FreeValue(ctx, err);
}

/* Request prototype (`bodyUsed`, `bytes()`, `arrayBuffer()`, `text()`, `json()`). */
enum {
    REQ_BODY_BYTES = 0,
    REQ_BODY_ARRAY_BUFFER = 1,
    REQ_BODY_TEXT = 2,
    REQ_BODY_JSON = 3,
};

static JSValue req_finalize_bytes(JSContext *ctx, const uint8_t *buf, size_t len, int kind) {
    if (kind == REQ_BODY_BYTES) {
        return JS_NewUint8ArrayCopy(ctx, buf ? buf : (const uint8_t *)"", len);
    }
    if (kind == REQ_BODY_ARRAY_BUFFER) {
        return JS_NewArrayBufferCopy(ctx, buf ? buf : (const uint8_t *)"", len);
    }
    if (kind == REQ_BODY_TEXT) {
        return JS_NewStringLen(ctx, buf ? (const char *)buf : "", len);
    }
    /* REQ_BODY_JSON: JS_ParseJSON requires NUL-terminated buffer. */
    if (len == SIZE_MAX) return JS_ThrowRangeError(ctx, "Request body exceeds maximum size");
    char *z = (char *)js_malloc(ctx, len + 1u);
    if (!z) return JS_ThrowOutOfMemory(ctx);
    if (len > 0u && buf != NULL) memcpy(z, buf, len);
    z[len] = '\0';
    JSValue v = JS_ParseJSON(ctx, z, len, "<request>");
    js_free(ctx, z);
    return v;
}

static JSValue req_concat_chunks(JSContext *ctx, JSValueConst chunks_arr, int kind) {
    int64_t count = 0;
    if (JS_GetLength(ctx, chunks_arr, &count) < 0) return JS_EXCEPTION;
    if (count > (int64_t)UINT32_MAX) return JS_ThrowRangeError(ctx, "Request body chunk limit exceeded");
    uint8_t *buf = NULL;
    size_t len = 0u, cap = 0u;
    for (int64_t i = 0; i < count; i++) {
        JSValue item = JS_GetPropertyUint32(ctx, chunks_arr, (uint32_t)i);
        if (JS_IsException(item)) { js_free(ctx, buf); return JS_EXCEPTION; }
        const uint8_t *src = NULL;
        size_t slen = 0u;
        const char *cstr = NULL;
        if (JS_IsString(item)) {
            cstr = JS_ToCStringLen(ctx, &slen, item);
            if (!cstr) { JS_FreeValue(ctx, item); js_free(ctx, buf); return JS_EXCEPTION; }
            src = (const uint8_t *)cstr;
        } else {
            uint8_t *bp = NULL;
            if (jam_web_extract_buf(ctx, item, 0, &bp, &slen) != 0) {
                JS_FreeValue(ctx, item);
                js_free(ctx, buf);
                if (!JS_HasException(ctx)) {
                    return JS_ThrowTypeError(ctx, "Request body chunk must be a BufferSource or string");
                }
                return JS_EXCEPTION;
            }
            src = bp;
        }
        if (slen > 0u) {
            if (slen > SIZE_MAX - len) {
                if (cstr) JS_FreeCString(ctx, cstr);
                JS_FreeValue(ctx, item);
                js_free(ctx, buf);
                return JS_ThrowRangeError(ctx, "Request body exceeds maximum size");
            }
            size_t need = len + slen;
            if (need > cap) {
                size_t ncap = cap == 0u ? (need > 256u ? need : 256u) : cap;
                while (ncap < need) {
                    ncap = ncap > SIZE_MAX / 2u ? need : ncap * 2u;
                }
                uint8_t *nb = (uint8_t *)js_realloc(ctx, buf, ncap);
                if (!nb) {
                    if (cstr) JS_FreeCString(ctx, cstr);
                    JS_FreeValue(ctx, item);
                    js_free(ctx, buf);
                    return JS_ThrowOutOfMemory(ctx);
                }
                buf = nb;
                cap = ncap;
            }
            memcpy(buf + len, src, slen);
            len = need;
        }
        if (cstr) JS_FreeCString(ctx, cstr);
        JS_FreeValue(ctx, item);
    }
    JSValue out = req_finalize_bytes(ctx, buf, len, kind);
    js_free(ctx, buf);
    return out;
}

static JSValue req_read_step(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
);

static JSValue req_read_err(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    rs_def_reader_release_internal(ctx, func_data[0]);
    JSValueConst err = argc >= 1 ? argv[0] : JS_UNDEFINED;
    prom_call_settle(ctx, func_data[3], err);
    return JS_UNDEFINED;
}

static JSValue req_read_step(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    JSValueConst reader = func_data[0];
    JSValueConst chunks = func_data[1];
    JSValueConst res_fn = func_data[2];
    JSValueConst rej_fn = func_data[3];
    JSValueConst kind_v = func_data[4];
    int32_t kind = REQ_BODY_TEXT;
    (void)JS_ToInt32(ctx, &kind, kind_v);

    if (argc >= 1 && JS_IsObject(argv[0])) {
        bool done = false;
        if (!get_prop_bool(ctx, argv[0], "done", &done)) {
            JSValue exc = JS_GetException(ctx);
            rs_def_reader_release_internal(ctx, reader);
            prom_call_settle(ctx, rej_fn, exc);
            JS_FreeValue(ctx, exc);
            return JS_UNDEFINED;
        }
        if (done) {
            rs_def_reader_release_internal(ctx, reader);
            JSValue val = req_concat_chunks(ctx, chunks, kind);
            if (JS_IsException(val)) {
                JSValue exc = JS_GetException(ctx);
                prom_call_settle(ctx, rej_fn, exc);
                JS_FreeValue(ctx, exc);
            } else {
                prom_call_settle(ctx, res_fn, val);
                JS_FreeValue(ctx, val);
            }
            return JS_UNDEFINED;
        }
        JSValue chunk = JS_GetPropertyStr(ctx, argv[0], "value");
        if (JS_IsException(chunk)) {
            JSValue exc = JS_GetException(ctx);
            rs_def_reader_release_internal(ctx, reader);
            prom_call_settle(ctx, rej_fn, exc);
            JS_FreeValue(ctx, exc);
            return JS_UNDEFINED;
        }
        if (!JS_IsUndefined(chunk) && !JS_IsNull(chunk)) {
            int64_t idx = 0;
            if (JS_GetLength(ctx, chunks, &idx) < 0 || idx > (int64_t)UINT32_MAX) {
                JSValue exc = JS_HasException(ctx) ? JS_GetException(ctx) : make_type_error(ctx, "Request body chunk limit exceeded");
                JS_FreeValue(ctx, chunk);
                rs_def_reader_release_internal(ctx, reader);
                prom_call_settle(ctx, rej_fn, exc);
                JS_FreeValue(ctx, exc);
                return JS_UNDEFINED;
            }
            /* JS_DefinePropertyValueUint32 takes ownership of `chunk` on both success and failure. */
            if (JS_DefinePropertyValueUint32(ctx, chunks, (uint32_t)idx, chunk, JS_PROP_C_W_E) < 0) {
                JSValue exc = JS_GetException(ctx);
                rs_def_reader_release_internal(ctx, reader);
                prom_call_settle(ctx, rej_fn, exc);
                JS_FreeValue(ctx, exc);
                return JS_UNDEFINED;
            }
        } else {
            JS_FreeValue(ctx, chunk);
        }
    }

    JSValue p = rs_def_reader_read(ctx, reader);
    if (JS_IsException(p)) {
        JSValue exc = JS_GetException(ctx);
        rs_def_reader_release_internal(ctx, reader);
        prom_call_settle(ctx, rej_fn, exc);
        JS_FreeValue(ctx, exc);
        return JS_UNDEFINED;
    }
    JSValue data[5] = { reader, chunks, res_fn, rej_fn, kind_v };
    JSValue ch = chain_promise_then(ctx, p, req_read_step, 1, req_read_err, 1, 5, data);
    JS_FreeValue(ctx, p);
    if (JS_IsException(ch)) {
        JSValue exc = JS_GetException(ctx);
        rs_def_reader_release_internal(ctx, reader);
        prom_call_settle(ctx, rej_fn, exc);
        JS_FreeValue(ctx, exc);
    } else {
        stream_promise_mark_handled(ctx, ch);
        JS_FreeValue(ctx, ch);
    }
    return JS_UNDEFINED;
}

static JSValue req_consume_body(JSContext *ctx, JSValueConst this_val, int kind) {
    JSValue body = JS_GetPropertyStr(ctx, this_val, "body");
    if (JS_IsException(body)) {
        JSValue exc = JS_GetException(ctx);
        JSValue rej = stream_promise_rejected(ctx, exc);
        JS_FreeValue(ctx, exc);
        return rej;
    }
    if (JS_IsNull(body) || JS_IsUndefined(body)) {
        JS_FreeValue(ctx, body);
        JSValue empty = req_finalize_bytes(ctx, NULL, 0u, kind);
        if (JS_IsException(empty)) {
            JSValue exc = JS_GetException(ctx);
            JSValue rej = stream_promise_rejected(ctx, exc);
            JS_FreeValue(ctx, exc);
            return rej;
        }
        JSValue p = stream_promise_resolved(ctx, empty);
        JS_FreeValue(ctx, empty);
        return p;
    }
    if (!unwrap_rs(ctx, body)) {
        JS_FreeValue(ctx, body);
        return reject_type_err(ctx, "Request body is not a ReadableStream");
    }
    if (jam_web_rs_is_disturbed(ctx, body)) {
        JS_FreeValue(ctx, body);
        return reject_type_err(ctx, "Body is unusable: Body has already been read");
    }
    JSValue reader = rs_def_reader_new(ctx, body);
    JS_FreeValue(ctx, body);
    if (JS_IsException(reader)) {
        JSValue exc = JS_GetException(ctx);
        JSValue rej = stream_promise_rejected(ctx, exc);
        JS_FreeValue(ctx, exc);
        return rej;
    }
    JSValue chunks = JS_NewArray(ctx);
    PromCap cap;
    if (JS_IsException(chunks) || !prom_cap_new(ctx, &cap)) {
        JS_FreeValue(ctx, chunks);
        rs_def_reader_release_internal(ctx, reader);
        JS_FreeValue(ctx, reader);
        return JS_EXCEPTION;
    }
    JSValue kind_v = JS_NewInt32(ctx, kind);
    JSValue data[5] = { reader, chunks, cap.resolve, cap.reject, kind_v };
    (void)req_read_step(ctx, JS_UNDEFINED, 0, NULL, 0, data);
    JSValue ret = JS_DupValue(ctx, cap.promise);
    JS_FreeValue(ctx, kind_v);
    JS_FreeValue(ctx, chunks);
    JS_FreeValue(ctx, reader);
    prom_cap_free(ctx, &cap);
    return ret;
}

static JSValue req_get_body_used(JSContext *ctx, JSValueConst this_val) {
    JSValue body = JS_GetPropertyStr(ctx, this_val, "body");
    if (JS_IsException(body)) return JS_EXCEPTION;
    int used = jam_web_rs_is_disturbed(ctx, body);
    JS_FreeValue(ctx, body);
    return JS_NewBool(ctx, used);
}
static JSValue req_bytes_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    return req_consume_body(ctx, this_val, REQ_BODY_BYTES);
}
static JSValue req_array_buffer_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    return req_consume_body(ctx, this_val, REQ_BODY_ARRAY_BUFFER);
}
static JSValue req_text_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    return req_consume_body(ctx, this_val, REQ_BODY_TEXT);
}
static JSValue req_json_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    return req_consume_body(ctx, this_val, REQ_BODY_JSON);
}

JSValue jam_web_get_req_proto(JSContext *ctx) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) return JS_ThrowInternalError(ctx, "web context missing");
    if (JS_IsObject(wc->req_proto)) return JS_DupValue(ctx, wc->req_proto);
    static const JSCFunctionListEntry kProto[] = {
        JS_CGETSET_DEF2("bodyUsed", req_get_body_used, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CFUNC_DEF2("bytes", 0, req_bytes_fn, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("arrayBuffer", 0, req_array_buffer_fn, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("text", 0, req_text_fn, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("json", 0, req_json_fn, JS_PROP_C_W_E),
    };
    JSValue proto = JS_NewObject(ctx);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    if (JS_SetPropertyFunctionList(ctx, proto, kProto, sizeof(kProto) / sizeof(kProto[0])) < 0) {
        JS_FreeValue(ctx, proto);
        return JS_EXCEPTION;
    }
    wc->req_proto = JS_DupValue(ctx, proto);
    return proto;
}

/* ============================================================================
 * 6. Constructor Builders
 * ============================================================================ */

JSValue jam_web_build_readable_stream(JSContext *ctx, JamWebCtx *wc) {
    static const JSCFunctionListEntry kProto[] = {
        JS_CGETSET_DEF2("locked", rs_get_locked, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CFUNC_DEF2("cancel", 0, rs_cancel_fn, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("getReader", 0, rs_get_reader_fn, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("pipeThrough", 1, rs_pipe_through_fn, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("pipeTo", 1, rs_pipe_to_fn, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("tee", 0, rs_tee_fn, JS_PROP_C_W_E),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "ReadableStream", JS_PROP_CONFIGURABLE),
    };
    static const JSCFunctionListEntry kCtor[] = {
        JS_CFUNC_DEF2("from", 1, rs_static_from, JS_PROP_C_W_E),
    };
    JSValue ctor = jam_web_build_class_ctor(ctx, "ReadableStream", 0, rs_ctor,
        JS_UNDEFINED, JS_UNDEFINED, kProto, sizeof(kProto) / sizeof(kProto[0]),
        kCtor, sizeof(kCtor) / sizeof(kCtor[0]));
    if (JS_IsException(ctor)) return JS_EXCEPTION;
    JSValue proto = JS_GetPropertyStr(ctx, ctor, "prototype");
    JSValue vals_fn = JS_NewCFunction(ctx, rs_values_fn, "values", 0);
    if (JS_IsUndefined(wc->rs_values_fn)) wc->rs_values_fn = JS_DupValue(ctx, vals_fn);
    (void)JS_DefinePropertyValueStr(ctx, proto, "values", JS_DupValue(ctx, vals_fn), JS_PROP_C_W_E);
    JSValue g = JS_GetGlobalObject(ctx);
    JSValue sym = JS_GetPropertyStr(ctx, g, "Symbol");
    JS_FreeValue(ctx, g);
    JSValue sym_ai = JS_GetPropertyStr(ctx, sym, "asyncIterator");
    JSAtom ai_atom = JS_ValueToAtom(ctx, sym_ai);
    if (ai_atom != JS_ATOM_NULL) {
        (void)JS_DefinePropertyValue(ctx, proto, ai_atom, vals_fn, JS_PROP_C_W_E);
        JS_FreeAtom(ctx, ai_atom);
    } else {
        JS_FreeValue(ctx, vals_fn);
    }
    JS_FreeValue(ctx, sym_ai);
    JS_FreeValue(ctx, sym);
    JS_FreeValue(ctx, proto);
    return ctor;
}

JSValue jam_web_build_rs_default_reader(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    static const JSCFunctionListEntry kProto[] = {
        JS_CGETSET_DEF2("closed", rs_dr_get_closed, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CFUNC_DEF2("cancel", 0, rs_dr_cancel, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("read", 0, rs_dr_read_fn, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("releaseLock", 0, rs_dr_release_fn, JS_PROP_C_W_E),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "ReadableStreamDefaultReader", JS_PROP_CONFIGURABLE),
    };
    return jam_web_build_class_ctor(ctx, "ReadableStreamDefaultReader", 1, rs_dr_ctor,
        JS_UNDEFINED, JS_UNDEFINED, kProto, sizeof(kProto) / sizeof(kProto[0]), NULL, 0);
}

JSValue jam_web_build_rs_byob_reader(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    static const JSCFunctionListEntry kProto[] = {
        JS_CGETSET_DEF2("closed", rs_br_get_closed, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CFUNC_DEF2("cancel", 0, rs_br_cancel, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("read", 1, rs_br_read_fn, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("releaseLock", 0, rs_br_release_fn, JS_PROP_C_W_E),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "ReadableStreamBYOBReader", JS_PROP_CONFIGURABLE),
    };
    return jam_web_build_class_ctor(ctx, "ReadableStreamBYOBReader", 1, rs_br_ctor,
        JS_UNDEFINED, JS_UNDEFINED, kProto, sizeof(kProto) / sizeof(kProto[0]), NULL, 0);
}

JSValue jam_web_build_rs_default_controller(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    static const JSCFunctionListEntry kProto[] = {
        JS_CGETSET_DEF2("desiredSize", rs_dc_get_desired, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CFUNC_DEF2("close", 0, rs_dc_close, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("enqueue", 0, rs_dc_enqueue, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("error", 0, rs_dc_error, JS_PROP_C_W_E),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "ReadableStreamDefaultController", JS_PROP_CONFIGURABLE),
    };
    return jam_web_build_class_ctor(ctx, "ReadableStreamDefaultController", 0, illegal_ctor,
        JS_UNDEFINED, JS_UNDEFINED, kProto, sizeof(kProto) / sizeof(kProto[0]), NULL, 0);
}

JSValue jam_web_build_rs_byte_controller(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    static const JSCFunctionListEntry kProto[] = {
        JS_CGETSET_DEF2("byobRequest", rs_bc_get_byob_req, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CGETSET_DEF2("desiredSize", rs_bc_get_desired, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CFUNC_DEF2("close", 0, rs_bc_close, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("enqueue", 1, rs_bc_enqueue, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("error", 0, rs_bc_error, JS_PROP_C_W_E),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "ReadableByteStreamController", JS_PROP_CONFIGURABLE),
    };
    return jam_web_build_class_ctor(ctx, "ReadableByteStreamController", 0, illegal_ctor,
        JS_UNDEFINED, JS_UNDEFINED, kProto, sizeof(kProto) / sizeof(kProto[0]), NULL, 0);
}

JSValue jam_web_build_rs_byob_request(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    static const JSCFunctionListEntry kProto[] = {
        JS_CGETSET_DEF2("view", rs_req_get_view, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CFUNC_DEF2("respond", 1, rs_req_respond, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("respondWithNewView", 1, rs_req_respond_new_view, JS_PROP_C_W_E),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "ReadableStreamBYOBRequest", JS_PROP_CONFIGURABLE),
    };
    return jam_web_build_class_ctor(ctx, "ReadableStreamBYOBRequest", 0, illegal_ctor,
        JS_UNDEFINED, JS_UNDEFINED, kProto, sizeof(kProto) / sizeof(kProto[0]), NULL, 0);
}

JSValue jam_web_build_writable_stream(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    static const JSCFunctionListEntry kProto[] = {
        JS_CGETSET_DEF2("locked", ws_get_locked, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CFUNC_DEF2("abort", 0, ws_abort_fn, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("close", 0, ws_close_fn, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("getWriter", 0, ws_get_writer_fn, JS_PROP_C_W_E),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "WritableStream", JS_PROP_CONFIGURABLE),
    };
    return jam_web_build_class_ctor(ctx, "WritableStream", 0, ws_ctor,
        JS_UNDEFINED, JS_UNDEFINED, kProto, sizeof(kProto) / sizeof(kProto[0]), NULL, 0);
}

JSValue jam_web_build_ws_default_writer(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    static const JSCFunctionListEntry kProto[] = {
        JS_CGETSET_DEF2("closed", ws_wr_get_closed, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CGETSET_DEF2("desiredSize", ws_wr_get_desired, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CGETSET_DEF2("ready", ws_wr_get_ready, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CFUNC_DEF2("abort", 0, ws_wr_abort, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("close", 0, ws_wr_close_fn, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("releaseLock", 0, ws_wr_release_fn, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("write", 0, ws_wr_write_fn, JS_PROP_C_W_E),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "WritableStreamDefaultWriter", JS_PROP_CONFIGURABLE),
    };
    return jam_web_build_class_ctor(ctx, "WritableStreamDefaultWriter", 1, ws_wr_ctor,
        JS_UNDEFINED, JS_UNDEFINED, kProto, sizeof(kProto) / sizeof(kProto[0]), NULL, 0);
}

JSValue jam_web_build_ws_default_controller(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    static const JSCFunctionListEntry kProto[] = {
        JS_CGETSET_DEF2("signal", ws_ctrl_get_signal, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CFUNC_DEF2("error", 0, ws_ctrl_error, JS_PROP_C_W_E),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "WritableStreamDefaultController", JS_PROP_CONFIGURABLE),
    };
    return jam_web_build_class_ctor(ctx, "WritableStreamDefaultController", 0, illegal_ctor,
        JS_UNDEFINED, JS_UNDEFINED, kProto, sizeof(kProto) / sizeof(kProto[0]), NULL, 0);
}

JSValue jam_web_build_transform_stream(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    static const JSCFunctionListEntry kProto[] = {
        JS_CGETSET_DEF2("readable", ts_get_readable, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CGETSET_DEF2("writable", ts_get_writable, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "TransformStream", JS_PROP_CONFIGURABLE),
    };
    return jam_web_build_class_ctor(ctx, "TransformStream", 0, ts_ctor,
        JS_UNDEFINED, JS_UNDEFINED, kProto, sizeof(kProto) / sizeof(kProto[0]), NULL, 0);
}

JSValue jam_web_build_ts_default_controller(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    static const JSCFunctionListEntry kProto[] = {
        JS_CGETSET_DEF2("desiredSize", ts_ctrl_get_desired, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CFUNC_DEF2("enqueue", 0, ts_ctrl_enqueue, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("error", 0, ts_ctrl_error, JS_PROP_C_W_E),
        JS_CFUNC_DEF2("terminate", 0, ts_ctrl_terminate, JS_PROP_C_W_E),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "TransformStreamDefaultController", JS_PROP_CONFIGURABLE),
    };
    return jam_web_build_class_ctor(ctx, "TransformStreamDefaultController", 0, illegal_ctor,
        JS_UNDEFINED, JS_UNDEFINED, kProto, sizeof(kProto) / sizeof(kProto[0]), NULL, 0);
}
