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
JSValue jam_web_build_text_encoder(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_text_decoder(JSContext *ctx, JamWebCtx *wc);

/* Builders implemented in web_url_qjs.c. */
JSValue jam_web_build_url_search_params(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_url(JSContext *ctx, JamWebCtx *wc);
JSValue jam_web_build_form_data(JSContext *ctx, JamWebCtx *wc);

/* Builder implemented in web_buffer_qjs.c. */
JSValue jam_web_build_buffer(JSContext *ctx, JamWebCtx *wc);

#endif /* JAM_WEB_QJS_INTERNAL_H */
