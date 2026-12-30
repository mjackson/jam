#ifndef JAM_WEB_QJS_INTERNAL_H
#define JAM_WEB_QJS_INTERNAL_H

#include "web_qjs.h"
#include "qjs_adapter.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Status codes returned by pure-Blood `@c_fn("jam_web_*")` entrypoints. */
#define WEB_RC_OK            0
#define WEB_RC_BUF_TOO_SMALL (-2)
#define WEB_RC_TYPE_ERROR    (-3)
#define WEB_RC_RANGE_ERROR   (-4)
#define WEB_RC_INVALID_CHAR  (-5)

/* Blood URL_FIELD_* setter IDs (packages/web/src/web_url.blood). */
#define URL_SET_HREF     0u
#define URL_SET_PROTOCOL 1u
#define URL_SET_USERNAME 2u
#define URL_SET_PASSWORD 3u
#define URL_SET_HOST     4u
#define URL_SET_HOSTNAME 5u
#define URL_SET_PORT     6u
#define URL_SET_PATHNAME 7u
#define URL_SET_SEARCH   8u
#define URL_SET_HASH     9u

/* Cached URL field indices in packed binary layout (0..10). */
#define URL_FLD_HREF     0
#define URL_FLD_ORIGIN   1
#define URL_FLD_PROTOCOL 2
#define URL_FLD_USERNAME 3
#define URL_FLD_PASSWORD 4
#define URL_FLD_HOST     5
#define URL_FLD_HOSTNAME 6
#define URL_FLD_PORT     7
#define URL_FLD_PATHNAME 8
#define URL_FLD_SEARCH   9
#define URL_FLD_HASH     10
#define URL_FLD_COUNT    11

/* Buffer encoding IDs (packages/web/src/web_buffer.blood). */
#define BUF_ENC_LATIN1       4u
#define BUF_ENC_ASCII        5u
#define BUF_ENC_LATIN1_UTF16 6u
#define BUF_ENC_UTF16LE      7u

/* Per-global lazy slots. */
enum {
    GID_DOM_EXCEPTION = 0,
    GID_QUOTA_EXCEEDED_ERROR,
    GID_ATOB,
    GID_BTOA,
    GID_TEXT_ENCODER,
    GID_TEXT_DECODER,
    GID_URL_SEARCH_PARAMS,
    GID_URL,
    GID_FORM_DATA,
    GID_BUFFER,
    GID_RESPONSE,
    GID_CRYPTO,
    GID_CRYPTO_CTOR,
    GID_SUBTLE_CRYPTO,
    GID_CRYPTO_KEY,
    GID_STRUCTURED_CLONE,
    GID_EVENT,
    GID_CUSTOM_EVENT,
    GID_ERROR_EVENT,
    GID_MESSAGE_EVENT,
    GID_EVENT_TARGET,
    GID_ABORT_CONTROLLER,
    GID_ABORT_SIGNAL,
    GID_PERFORMANCE_CTOR,
    GID_PERFORMANCE,
    GID_SET_TIMEOUT,
    GID_CLEAR_TIMEOUT,
    GID_SET_INTERVAL,
    GID_CLEAR_INTERVAL,
    GID_QUEUE_MICROTASK,
    GID_REPORT_ERROR,
    GID_CONSOLE,
    GID_READABLE_STREAM,
    GID_RS_DEFAULT_READER,
    GID_RS_BYOB_READER,
    GID_RS_DEFAULT_CONTROLLER,
    GID_RS_BYTE_CONTROLLER,
    GID_RS_BYOB_REQUEST,
    GID_WRITABLE_STREAM,
    GID_WS_DEFAULT_WRITER,
    GID_WS_DEFAULT_CONTROLLER,
    GID_TRANSFORM_STREAM,
    GID_TS_DEFAULT_CONTROLLER,
    GID_BYTE_LENGTH_QS,
    GID_COUNT_QS,
    GID_TEXT_ENCODER_STREAM,
    GID_TEXT_DECODER_STREAM,
    GID_PROCESS,
    GID_SET_IMMEDIATE,
    GID_CLEAR_IMMEDIATE,
    GID_COUNT
};

static inline const uint8_t *safe_cp(const uint8_t *p, size_t n) {
    return n > 0 ? p : NULL;
}

static inline uint8_t *safe_mp(uint8_t *p, size_t n) {
    return n > 0 ? p : NULL;
}

static inline bool is_obj_or_fn(JSContext *ctx, JSValueConst v) {
    return JS_IsObject(v) || JS_IsFunction(ctx, v);
}

static inline uint32_t read_u32_le(const uint8_t *p) {
    return ((uint32_t)p[0])
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

static inline void write_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static inline uint8_t f64_to_u8(double x) {
    /* IEEE-754 doubles with |x| >= 2^60 are exact multiples of 256 (mod 256 == 0). */
    if (!(x > -1152921504606846976.0 && x < 1152921504606846976.0)) {
        return 0u;
    }
    return (uint8_t)((int64_t)x & 255);
}

/* ---- Per-context cache & GC-traced opaque class structs ---- */

typedef struct JamWebCtx {
    JSValue globals[GID_COUNT];
    uint8_t loading[GID_COUNT];
    JSValue usp_iter_proto;
    JSValue fd_iter_proto;
    /* Tamper-proof intrinsics captured before user code runs. */
    JSValue sym_iter;
    JSValue sym_tag;
    JSValue err_ctor;
    JSValue err_proto;
    JSValue wm_get;
    JSValue wm_set;
    JSValue dom_exc_map;
    JSValue u8_ctor;
    JSValue u8_proto;
    JSValue ta_buf_get;
    JSValue iter_proto;
    JSValue dv_buf_get;
    JSValue dv_off_get;
    JSValue dv_len_get;
    /* Built-in class IDs & tamper-proof intrinsics for structuredClone(). */
    JSClassID cid_object;
    JSClassID cid_number;
    JSClassID cid_string;
    JSClassID cid_boolean;
    JSClassID cid_bigint;
    JSClassID cid_sab;
    JSClassID cid_args;
    JSClassID cid_mapped_args;
    JSValue obj_ctor;
    JSValue ab_ctor;
    JSValue ab_detached_get;
    JSValue ab_resizable_get;
    JSValue ab_maxlen_get;
    JSValue ab_len_get;
    JSValue dv_ctor;
    JSValue date_ctor;
    JSValue date_get_time;
    JSValue re_ctor;
    JSValue re_src_get;
    JSValue re_flags_get;
    JSValue map_ctor;
    JSValue map_entries;
    JSValue map_set;
    JSValue set_ctor;
    JSValue set_values;
    JSValue set_add;
    JSValue bool_ctor;
    JSValue bool_val;
    JSValue num_ctor;
    JSValue num_val;
    JSValue str_ctor;
    JSValue str_val;
    JSValue bi_val;
    JSValue err_ctors[8];
    JSValue et_map;
    JSValue ev_is_trusted_get;
    JSValue ee_map;
    JSValue sym_error_monitor;
    JSValue sym_capture_rej;
    JSValue sym_promisify_custom;
    JSValue sym_inspect_custom;
    JSValue sym_dispose;
    JSValue sym_to_string;
    JSValue promise_ctor;
    JSValue promise_resolve;
    JSValue promise_then;
    JSValue proxy_ctor;
    JSValue reflect_apply;
    JSValue reflect_construct;
    JSValue util_inspect_default_opts;
    JSValue util_inspect_styles;
    JSValue util_inspect_colors;
    JSValue util_types_obj;
    JSValue null_proto_ctor_map;
    JSValue node_test_state;
    JSValue async_iter_proto;
    JSValue rs_async_iter_proto;
    JSValue blqs_size_fn;
    JSValue cqs_size_fn;
    JSValue rs_values_fn;
    JSValue ee_ctor;
    JSValue next_tick_queue;
    JSValue uncaught_exc_cb;
    JSValue assertion_error_ctor;
    JSValue assert_ns;
    JSValue assert_strict_ns;
    JSValue timers_promises_obj;
    uint32_t ee_default_max_listeners;
    uint32_t inspect_active_depth;
    uint32_t inspect_max_bytes;
    int32_t process_exit_code;
    uint8_t process_has_exit_code;
    uint8_t next_tick_scheduled;
    uint64_t perf_origin_mono_ns;
    double perf_time_origin_ms;
    uint64_t prng_s[4];
    uint8_t prng_seeded;
    uint32_t next_abort_signal_id;
    uint8_t in_error_report;
    void *console_state;
    void *crypto_store;
} JamWebCtx;

typedef struct JSDomException {
    JSValue name;
    JSValue message;
    JSValue requested;
    JSValue quota;
    uint32_t code;
    uint8_t is_quota;
} JSDomException;

typedef struct JSTextDecoder {
    uint8_t state[16];
    JSValue encoding;
    uint8_t fatal;
    uint8_t ignore_bom;
} JSTextDecoder;

typedef struct JSUrl {
    JSValue fields[URL_FLD_COUNT];
    JSValue search_params;
} JSUrl;

typedef struct JsPair {
    JSValue key;
    JSValue val;
} JsPair;

typedef struct JSPairList {
    JsPair *pairs;
    size_t len;
    size_t cap;
    JSValue url_obj;
} JSPairList;

typedef struct JSPairIter {
    JSValue target;
    size_t index;
    uint8_t kind;      /* 0=entries, 1=keys, 2=values */
    uint8_t is_fd;     /* 0=URLSearchParams, 1=FormData */
    uint8_t exhausted;
} JSPairIter;

/* Shared helpers implemented in web_qjs.c. */
const JamWebClasses *jam_web_get_cls(JSContext *ctx);
JamWebCtx *jam_web_get_ctx(JSContext *ctx);
JSValue jam_web_get_cached_global(JSContext *ctx, int gid);
JSValue jam_web_get_cached_proto(JSContext *ctx, int gid);
JSValue jam_web_resolve_subclass_proto(JSContext *ctx, JSValueConst new_target, int gid);
JSValue jam_web_build_class_ctor(
    JSContext *ctx,
    const char *name,
    int arity,
    JSCFunction *ctor_fn,
    JSValueConst parent_ctor,
    JSValueConst parent_proto,
    const JSCFunctionListEntry *proto_funcs,
    size_t proto_len,
    const JSCFunctionListEntry *ctor_funcs,
    size_t ctor_len
);
bool jam_web_require_args(JSContext *ctx, int argc, int min, const char *prefix);
int jam_web_check_dict(JSContext *ctx, JSValueConst v, const char *label);
bool jam_web_str_to_usv(JSContext *ctx, JSValueConst v, uint8_t **out_buf, size_t *out_len, bool *out_replaced, JSValue *out_sv);
bool jam_web_str_to_utf16le(JSContext *ctx, JSValueConst v, uint8_t **out_buf, size_t *out_len);
bool jam_web_is_buffer_source(JSContext *ctx, JSValueConst v);
bool jam_web_is_dom_exception(JSContext *ctx, JSValueConst val);
JSValue jam_web_clone_dom_exception(JSContext *ctx, JSValueConst val);

/* Implemented in web_clone_qjs.c. */
JSValue jam_web_fn_structured_clone(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);

/* Builders implemented in web_encoding_qjs.c. */
JSValue jam_web_fn_btoa(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
JSValue jam_web_fn_atob(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
int jam_web_encoding_streams_init_runtime(JSRuntime *rt, JamWebClasses *cls);
JSValue jam_web_build_text_encoder(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_text_decoder(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_text_encoder_stream(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_text_decoder_stream(JSContext *ctx, JamWebCtx *wc);

/* Builders implemented in web_streams_qjs.c. */
int jam_web_streams_init_runtime(JSRuntime *rt, JamWebClasses *cls);
JSValue jam_web_build_readable_stream(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_rs_default_reader(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_rs_byob_reader(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_rs_default_controller(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_rs_byte_controller(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_rs_byob_request(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_writable_stream(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_ws_default_writer(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_ws_default_controller(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_transform_stream(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_ts_default_controller(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_byte_length_qs(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_count_qs(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_ts_create_pair(
    JSContext *ctx,
    JSValueConst transform_fn,
    JSValueConst flush_fn,
    JSValueConst cancel_fn,
    double writable_hwm,
    double readable_hwm
);

/* Builders implemented in web_url_qjs.c. */
JSValue jam_web_build_url_search_params(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_url(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_form_data(JSContext *ctx, JamWebCtx *wc);

/* Builder implemented in web_buffer_qjs.c. */
JSValue jam_web_build_buffer(JSContext *ctx, JamWebCtx *wc);

/* Internal timer/log helpers implemented in qjs_adapter.c. */
uint32_t jam_qjs_active_stream_id(JSContext *js_ctx);
JamSchedOutbox *jam_qjs_get_outbox(JSContext *js_ctx);
uint32_t jam_qjs_get_timer_nesting(JSContext *js_ctx);
int32_t jam_qjs_arm_timer(
    JSContext *js_ctx,
    JSValueConst fn_or_code,
    int is_code_str,
    int is_interval,
    int is_abort_timeout,
    uint32_t delay_ms,
    int targc,
    JSValueConst *targv,
    uint32_t *out_id
);
void jam_qjs_clear_timer(JSContext *js_ctx, uint32_t tid, int allow_abort_timeout);
void jam_qjs_push_log(JSContext *js_ctx, uint8_t level, const uint8_t *msg, size_t msg_len);

/* Events implemented in web_events_qjs.c. */
int jam_web_events_init_runtime(JSRuntime *rt, JamWebClasses *cls);
JSValue jam_web_build_event(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_custom_event(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_error_event(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_message_event(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_event_target(JSContext *ctx, JamWebCtx *wc);
int jam_web_et_register(JSContext *ctx, JSValueConst obj);
bool jam_web_et_remove_listener_by_id(JSContext *ctx, JSValueConst target, uint64_t listener_id);
bool jam_web_et_set_onhandler(JSContext *ctx, JSValueConst target, const char *type, JSValueConst fn);
JSValue jam_web_et_get_onhandler(JSContext *ctx, JSValueConst target, const char *type);
JSValue jam_web_et_get_listeners(JSContext *ctx, JSValueConst target, JSValueConst type);
JSValue jam_web_new_trusted_event(JSContext *ctx, JSValueConst target, const char *type);
int jam_web_dispatch_trusted_event(JSContext *ctx, JSValueConst target, const char *type);
bool jam_web_has_error_listener(JSContext *ctx);
bool jam_web_report_error_val(JSContext *ctx, JSValueConst err);
JSValue jam_web_fn_report_error(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);

/* Abort implemented in web_abort_qjs.c. */
int jam_web_abort_init_runtime(JSRuntime *rt, JamWebClasses *cls);
JSValue jam_web_build_abort_controller(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_abort_signal(JSContext *ctx, JamWebCtx *wc);
bool jam_web_is_abort_signal(JSContext *ctx, JSValueConst v);
bool jam_web_abort_signal_is_aborted(JSContext *ctx, JSValueConst v);
bool jam_web_abort_signal_add_listener_step(JSContext *ctx, JSValueConst sig, JSValueConst target, uint64_t listener_id);
void jam_web_abort_signal_timeout_fire(JSContext *ctx, JSValueConst sig_val);
JSValue jam_web_abort_signal_new_internal(JSContext *ctx);
void jam_web_abort_signal_abort_internal(JSContext *ctx, JSValueConst sig, JSValueConst reason);
JSValue jam_web_abort_signal_reason(JSContext *ctx, JSValueConst sig);
uint64_t jam_web_abort_signal_add_cb(JSContext *ctx, JSValueConst sig, JSValueConst fn);
void jam_web_abort_signal_remove_cb(JSContext *ctx, JSValueConst sig, uint64_t id);

/* Timers, microtasks, Performance, Date.now & Math.random implemented in web_timers_qjs.c. */
int jam_web_perf_init_runtime(JSRuntime *rt, JamWebClasses *cls);
JSValue jam_web_fn_set_timeout(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
JSValue jam_web_fn_clear_timeout(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
JSValue jam_web_fn_set_interval(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
JSValue jam_web_fn_clear_interval(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
JSValue jam_web_fn_queue_microtask(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
double jam_web_perf_now_ms(JSContext *ctx);
JSValue jam_web_build_performance_ctor(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_performance_instance(JSContext *ctx, JamWebCtx *wc);
void jam_web_install_clock_and_random(JSContext *ctx, JamWebCtx *wc, JSValueConst global);

/* Console implemented in web_console_qjs.c. */
void *jam_web_console_state_new(void);
void jam_web_console_state_free(void *st);
JSValue jam_web_build_console(JSContext *ctx, JamWebCtx *wc);

/* Precompiled JS/TS built-in module registry exported by packages/web/src/web_builtins_gen.blood. */
extern int32_t jam_web_builtin_has(const uint8_t *name, size_t name_len);
extern int32_t jam_web_builtin_bytecode(
    const uint8_t *name,
    size_t name_len,
    uint8_t *out,
    size_t out_cap,
    uint64_t *out_len,
    size_t out_len_cap
);

/* Node built-in modules (`node:events`, `node:util`, `node:buffer`, `node:test`, `node:process`, `node:timers`, `node:assert`, plus precompiled JS/TS built-ins) implemented in node_qjs.c / node_*_qjs.c / packages/web/builtins/. */
JSValue jam_web_build_process(JSContext *ctx, JamWebCtx *wc);
JSValue jam_node_fn_set_immediate(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
JSValue jam_node_fn_clear_immediate(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
bool jam_node_timer_destroy_if_obj(JSContext *ctx, JSValueConst val);
int jam_web_node_init_runtime(JSRuntime *rt, JamWebClasses *cls);
char *jam_web_node_module_normalize(JSContext *ctx, const char *base_name, const char *name, void *opaque);
int jam_web_node_check_import_attrs(JSContext *ctx, void *opaque, JSValueConst attributes);
JSModuleDef *jam_web_node_module_loader(JSContext *ctx, const char *module_name, void *opaque);
JSModuleDef *jam_web_node_module_loader2(JSContext *ctx, const char *module_name, void *opaque, JSValueConst attributes);

#endif /* JAM_WEB_QJS_INTERNAL_H */
