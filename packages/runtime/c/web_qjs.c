#include "web_qjs.h"
#include "web_crypto_qjs.h"
#include "crypto_shim.h"
#include "qjs_adapter.h"

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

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
    GID_COUNT
};

static const char *const kGlobalNames[GID_COUNT] = {
    "DOMException",
    "QuotaExceededError",
    "atob",
    "btoa",
    "TextEncoder",
    "TextDecoder",
    "URLSearchParams",
    "URL",
    "FormData",
    "Buffer",
    "Response",
    "crypto",
    "Crypto",
    "SubtleCrypto",
    "CryptoKey",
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
    JSValue lazy_getters[GID_COUNT];
    uint8_t loading[GID_COUNT];
    JSValue usp_iter_proto;
    JSValue fd_iter_proto;
    /* Tamper-proof intrinsics captured before user code runs. */
    JSValue sym_iter;
    JSValue sym_tag;
    JSValue err_ctor;
    JSValue err_proto;
    JSValue err_stack_get;
    JSValue u8_ctor;
    JSValue u8_proto;
    JSValue ta_buf_get;
    JSValue iter_proto;
    JSValue dv_buf_get;
    JSValue dv_off_get;
    JSValue dv_len_get;
    void *crypto_store;
} JamWebCtx;

typedef struct JSDomException {
    JSValue name;
    JSValue message;
    JSValue requested;
    JSValue quota;
    uint32_t code;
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

#define FOR_EACH_WC_VAL(wc, FN, ...) \
    do { \
        FN(__VA_ARGS__, (wc)->usp_iter_proto); \
        FN(__VA_ARGS__, (wc)->fd_iter_proto); \
        FN(__VA_ARGS__, (wc)->sym_iter); \
        FN(__VA_ARGS__, (wc)->sym_tag); \
        FN(__VA_ARGS__, (wc)->err_ctor); \
        FN(__VA_ARGS__, (wc)->err_proto); \
        FN(__VA_ARGS__, (wc)->err_stack_get); \
        FN(__VA_ARGS__, (wc)->u8_ctor); \
        FN(__VA_ARGS__, (wc)->u8_proto); \
        FN(__VA_ARGS__, (wc)->ta_buf_get); \
        FN(__VA_ARGS__, (wc)->iter_proto); \
        FN(__VA_ARGS__, (wc)->dv_buf_get); \
        FN(__VA_ARGS__, (wc)->dv_off_get); \
        FN(__VA_ARGS__, (wc)->dv_len_get); \
    } while (0)

#define WC_MARK_ONE(rt, mf, v) JS_MarkValue((rt), (v), (mf))
#define WC_FREE_ONE(rt, v)     JS_FreeValueRT((rt), (v))

static void web_cache_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JamWebCtx *wc = (JamWebCtx *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!wc) return;
    for (int i = 0; i < GID_COUNT; i++) {
        JS_MarkValue(rt, wc->globals[i], mf);
        JS_MarkValue(rt, wc->lazy_getters[i], mf);
    }
    FOR_EACH_WC_VAL(wc, WC_MARK_ONE, rt, mf);
}

static void web_cache_fin(JSRuntime *rt, JSValue val) {
    JamWebCtx *wc = (JamWebCtx *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!wc) return;
    for (int i = 0; i < GID_COUNT; i++) {
        JS_FreeValueRT(rt, wc->globals[i]);
        JS_FreeValueRT(rt, wc->lazy_getters[i]);
    }
    FOR_EACH_WC_VAL(wc, WC_FREE_ONE, rt);
    if (wc->crypto_store) {
        jam_web_crypto_store_free(wc->crypto_store);
        wc->crypto_store = NULL;
    }
    js_free_rt(rt, wc);
}

static void dom_exc_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JSDomException *d = (JSDomException *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!d) return;
    JS_MarkValue(rt, d->name, mf);
    JS_MarkValue(rt, d->message, mf);
    JS_MarkValue(rt, d->requested, mf);
    JS_MarkValue(rt, d->quota, mf);
}

static void dom_exc_fin(JSRuntime *rt, JSValue val) {
    JSDomException *d = (JSDomException *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!d) return;
    JS_FreeValueRT(rt, d->name);
    JS_FreeValueRT(rt, d->message);
    JS_FreeValueRT(rt, d->requested);
    JS_FreeValueRT(rt, d->quota);
    js_free_rt(rt, d);
}

static void td_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JSTextDecoder *d = (JSTextDecoder *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!d) return;
    JS_MarkValue(rt, d->encoding, mf);
}

static void td_fin(JSRuntime *rt, JSValue val) {
    JSTextDecoder *d = (JSTextDecoder *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!d) return;
    JS_FreeValueRT(rt, d->encoding);
    js_free_rt(rt, d);
}

static void url_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JSUrl *u = (JSUrl *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!u) return;
    for (int i = 0; i < URL_FLD_COUNT; i++) {
        JS_MarkValue(rt, u->fields[i], mf);
    }
    JS_MarkValue(rt, u->search_params, mf);
}

static void url_fin(JSRuntime *rt, JSValue val) {
    JSUrl *u = (JSUrl *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!u) return;
    for (int i = 0; i < URL_FLD_COUNT; i++) {
        JS_FreeValueRT(rt, u->fields[i]);
    }
    JS_FreeValueRT(rt, u->search_params);
    js_free_rt(rt, u);
}

static void pair_list_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JSPairList *pl = (JSPairList *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!pl) return;
    for (size_t i = 0; i < pl->len; i++) {
        JS_MarkValue(rt, pl->pairs[i].key, mf);
        JS_MarkValue(rt, pl->pairs[i].val, mf);
    }
    JS_MarkValue(rt, pl->url_obj, mf);
}

static void pair_list_fin(JSRuntime *rt, JSValue val) {
    JSPairList *pl = (JSPairList *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!pl) return;
    for (size_t i = 0; i < pl->len; i++) {
        JS_FreeValueRT(rt, pl->pairs[i].key);
        JS_FreeValueRT(rt, pl->pairs[i].val);
    }
    js_free_rt(rt, pl->pairs);
    JS_FreeValueRT(rt, pl->url_obj);
    js_free_rt(rt, pl);
}

static void pair_iter_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JSPairIter *it = (JSPairIter *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!it) return;
    JS_MarkValue(rt, it->target, mf);
}

static void pair_iter_fin(JSRuntime *rt, JSValue val) {
    JSPairIter *it = (JSPairIter *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!it) return;
    JS_FreeValueRT(rt, it->target);
    js_free_rt(rt, it);
}

int jam_web_init_runtime(JSRuntime *rt, JamWebClasses *out_cls) {
    static const JSClassDef kCache = { .class_name = "JamWebCache", .finalizer = web_cache_fin, .gc_mark = web_cache_mark };
    static const JSClassDef kDom   = { .class_name = "DOMException", .finalizer = dom_exc_fin, .gc_mark = dom_exc_mark };
    static const JSClassDef kTe    = { .class_name = "TextEncoder" };
    static const JSClassDef kTd    = { .class_name = "TextDecoder", .finalizer = td_fin, .gc_mark = td_mark };
    static const JSClassDef kUrl   = { .class_name = "URL", .finalizer = url_fin, .gc_mark = url_mark };
    static const JSClassDef kUsp   = { .class_name = "URLSearchParams", .finalizer = pair_list_fin, .gc_mark = pair_list_mark };
    static const JSClassDef kFd    = { .class_name = "FormData", .finalizer = pair_list_fin, .gc_mark = pair_list_mark };
    static const JSClassDef kIter  = { .class_name = "JamPairIter", .finalizer = pair_iter_fin, .gc_mark = pair_iter_mark };

    memset(out_cls, 0, sizeof(*out_cls));
    JS_NewClassID(rt, &out_cls->cache);
    JS_NewClassID(rt, &out_cls->dom_exception);
    JS_NewClassID(rt, &out_cls->text_encoder);
    JS_NewClassID(rt, &out_cls->text_decoder);
    JS_NewClassID(rt, &out_cls->url);
    JS_NewClassID(rt, &out_cls->url_search_params);
    JS_NewClassID(rt, &out_cls->form_data);
    JS_NewClassID(rt, &out_cls->pair_iter);

    if (JS_NewClass(rt, out_cls->cache, &kCache) < 0 ||
        JS_NewClass(rt, out_cls->dom_exception, &kDom) < 0 ||
        JS_NewClass(rt, out_cls->text_encoder, &kTe) < 0 ||
        JS_NewClass(rt, out_cls->text_decoder, &kTd) < 0 ||
        JS_NewClass(rt, out_cls->url, &kUrl) < 0 ||
        JS_NewClass(rt, out_cls->url_search_params, &kUsp) < 0 ||
        JS_NewClass(rt, out_cls->form_data, &kFd) < 0 ||
        JS_NewClass(rt, out_cls->pair_iter, &kIter) < 0) {
        return -1;
    }
    if (jam_crypto_init() != 0) {
        return -1;
    }
    if (jam_web_crypto_init_runtime(rt, out_cls) != 0) {
        return -1;
    }
    return 0;
}

static const JamWebClasses *get_cls(JSContext *ctx) {
    return jam_qjs_web_classes(ctx);
}

static JamWebCtx *get_web_ctx(JSContext *ctx) {
    const JamWebClasses *cls = get_cls(ctx);
    if (!cls) return NULL;
    JSValue proto = JS_GetClassProto(ctx, cls->cache);
    JamWebCtx *wc = (JamWebCtx *)JS_GetOpaque(proto, cls->cache);
    JS_FreeValue(ctx, proto);
    return wc;
}

static JSValue build_global(JSContext *ctx, JamWebCtx *wc, int gid);

static JSValue get_cached_global(JSContext *ctx, int gid) {
    JamWebCtx *wc = get_web_ctx(ctx);
    if (!wc) return JS_ThrowInternalError(ctx, "web context missing");
    if (!JS_IsUndefined(wc->globals[gid])) {
        return JS_DupValue(ctx, wc->globals[gid]);
    }
    if (wc->loading[gid]) {
        return JS_ThrowTypeError(ctx, "Re-entrant web global load");
    }
    wc->loading[gid] = 1;
    JSValue val = build_global(ctx, wc, gid);
    wc->loading[gid] = 0;
    if (JS_IsException(val)) {
        return JS_EXCEPTION;
    }
    wc->globals[gid] = JS_DupValue(ctx, val);
    return val;
}

static JSValue get_cached_proto(JSContext *ctx, int gid) {
    JSValue ctor = get_cached_global(ctx, gid);
    if (JS_IsException(ctor)) return JS_EXCEPTION;
    JSValue proto = JS_GetPropertyStr(ctx, ctor, "prototype");
    JS_FreeValue(ctx, ctor);
    return proto;
}

static JSValue resolve_subclass_proto(JSContext *ctx, JSValueConst new_target, int gid) {
    JSValue def_proto = get_cached_proto(ctx, gid);
    if (JS_IsException(def_proto)) return JS_EXCEPTION;
    if (is_obj_or_fn(ctx, new_target)) {
        JSValue ntp = JS_GetPropertyStr(ctx, new_target, "prototype");
        if (JS_IsException(ntp)) {
            JS_FreeValue(ctx, def_proto);
            return JS_EXCEPTION;
        }
        if (is_obj_or_fn(ctx, ntp)) {
            JS_FreeValue(ctx, def_proto);
            return ntp;
        }
        JS_FreeValue(ctx, ntp);
    }
    return def_proto;
}

static JSValue build_class_ctor(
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
) {
    JSValue ctor = JS_NewCFunction2(ctx, ctor_fn, name, arity, JS_CFUNC_constructor, 0);
    JSValue proto = JS_IsUndefined(parent_proto) ? JS_NewObject(ctx) : JS_NewObjectProto(ctx, parent_proto);
    if (JS_IsException(ctor) || JS_IsException(proto)) {
        JS_FreeValue(ctx, ctor);
        JS_FreeValue(ctx, proto);
        return JS_EXCEPTION;
    }
    if ((!JS_IsUndefined(parent_ctor) && JS_SetPrototype(ctx, ctor, parent_ctor) < 0) ||
        JS_SetConstructor(ctx, ctor, proto) < 0 ||
        (proto_funcs && JS_SetPropertyFunctionList(ctx, proto, proto_funcs, (int)proto_len) < 0) ||
        (ctor_funcs && JS_SetPropertyFunctionList(ctx, ctor, ctor_funcs, (int)ctor_len) < 0)) {
        JS_FreeValue(ctx, ctor);
        JS_FreeValue(ctx, proto);
        return JS_EXCEPTION;
    }
    JS_FreeValue(ctx, proto);
    return ctor;
}

static bool require_args(JSContext *ctx, int argc, int min, const char *prefix) {
    if (argc < min) {
        const char *pl = min == 1 ? "" : "s";
        if (prefix && prefix[0] != '\0') {
            JS_ThrowTypeError(ctx, "%s: %d argument%s required, but only %d present.", prefix, min, pl, argc);
        } else {
            JS_ThrowTypeError(ctx, "%d argument%s required, but only %d present.", min, pl, argc);
        }
        return false;
    }
    return true;
}

static int check_dict(JSContext *ctx, JSValueConst v, const char *label) {
    if (JS_IsUndefined(v) || JS_IsNull(v)) return 0;
    if (is_obj_or_fn(ctx, v)) return 1;
    JS_ThrowTypeError(ctx, "%s must be an object", label);
    return -1;
}

/* ---- WebIDL string conversions (single coercion, zero double toString()) ---- */

static bool str_to_usv(JSContext *ctx, JSValueConst v, uint8_t **out_buf, size_t *out_len, bool *out_replaced, JSValue *out_sv) {
    *out_buf = NULL;
    *out_len = 0;
    if (out_replaced) *out_replaced = false;
    if (out_sv) *out_sv = JS_UNDEFINED;

    JSValue sv = JS_IsString(v) ? JS_DupValue(ctx, v) : JS_ToString(ctx, v);
    if (JS_IsException(sv)) return false;

    size_t len = 0;
    const char *cs = JS_ToCStringLen2(ctx, &len, sv, 0);
    if (!cs) {
        JS_FreeValue(ctx, sv);
        return false;
    }
    bool has_sur = false;
    if (len >= 3) {
        const uint8_t *p = (const uint8_t *)cs;
        for (size_t i = 0; i + 2 < len; i++) {
            if (p[i] == 0xEDu && (p[i + 1] & 0xE0u) == 0xA0u) {
                has_sur = true;
                break;
            }
        }
    }
    if (len > 0) {
        uint8_t *buf = (uint8_t *)js_malloc(ctx, len);
        if (!buf) {
            JS_FreeCString(ctx, cs);
            JS_FreeValue(ctx, sv);
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        memcpy(buf, cs, len);
        if (has_sur) {
            for (size_t i = 0; i + 2 < len; ) {
                if (buf[i] == 0xEDu && (buf[i + 1] & 0xE0u) == 0xA0u) {
                    buf[i] = 0xEFu;
                    buf[i + 1] = 0xBFu;
                    buf[i + 2] = 0xBDu;
                    if (out_replaced) *out_replaced = true;
                    i += 3;
                } else {
                    i += 1;
                }
            }
        }
        *out_buf = buf;
        *out_len = len;
    }
    JS_FreeCString(ctx, cs);
    if (out_sv) {
        if (has_sur) {
            JSValue fixed = JS_NewStringLen(ctx, *out_buf ? (const char *)*out_buf : "", *out_len);
            JS_FreeValue(ctx, sv);
            if (JS_IsException(fixed)) {
                js_free(ctx, *out_buf);
                *out_buf = NULL;
                *out_len = 0;
                return false;
            }
            *out_sv = fixed;
        } else {
            *out_sv = sv;
        }
    } else {
        JS_FreeValue(ctx, sv);
    }
    return true;
}

static bool str_to_utf16le(JSContext *ctx, JSValueConst v, uint8_t **out_buf, size_t *out_len) {
    *out_buf = NULL;
    *out_len = 0;
    JSValue sv = JS_IsString(v) ? JS_DupValue(ctx, v) : JS_ToString(ctx, v);
    if (JS_IsException(sv)) return false;

    size_t u16_units = 0;
    const uint16_t *u16 = JS_ToCStringLenUTF16(ctx, &u16_units, sv);
    if (!u16) {
        JS_FreeValue(ctx, sv);
        return false;
    }
    if (u16_units == 0) {
        JS_FreeCStringUTF16(ctx, u16);
        JS_FreeValue(ctx, sv);
        return true;
    }
    if (u16_units > SIZE_MAX / 2u) {
        JS_FreeCStringUTF16(ctx, u16);
        JS_FreeValue(ctx, sv);
        JS_ThrowOutOfMemory(ctx);
        return false;
    }
    size_t nbytes = u16_units * 2u;
    uint8_t *out = (uint8_t *)js_malloc(ctx, nbytes);
    if (!out) {
        JS_FreeCStringUTF16(ctx, u16);
        JS_FreeValue(ctx, sv);
        JS_ThrowOutOfMemory(ctx);
        return false;
    }
    static const uint16_t kEndianProbe = 1u;
    if (*(const uint8_t *)&kEndianProbe == 1u) {
        memcpy(out, u16, nbytes);
    } else {
        for (size_t i = 0; i < u16_units; i++) {
            out[i * 2u] = (uint8_t)(u16[i] & 0xFFu);
            out[i * 2u + 1u] = (uint8_t)(u16[i] >> 8);
        }
    }
    JS_FreeCStringUTF16(ctx, u16);
    JS_FreeValue(ctx, sv);
    *out_buf = out;
    *out_len = nbytes;
    return true;
}

/* ---- Tamper-proof BufferSource / DataView extraction ---- */

static int extract_buf(JSContext *ctx, JSValueConst x, int mode, uint8_t **ptr, size_t *len) {
    /* mode: 0=any BufferSource, 1=Uint8Array only, 2=ArrayBuffer/SAB only, 3=ArrayBufferView only */
    *ptr = NULL;
    *len = 0;
    if (JS_HasException(ctx)) return -4;

    if ((mode == 0 || mode == 3) && JS_IsDataView(x)) {
        JamWebCtx *wc = get_web_ctx(ctx);
        if (!wc) return -4;
        JSValue ab = JS_Call(ctx, wc->dv_buf_get, x, 0, NULL);
        if (JS_IsException(ab)) return -4;
        size_t asz = 0;
        uint8_t *ap = JS_GetArrayBuffer(ctx, &asz, ab);
        if (!ap) {
            if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
            JS_FreeValue(ctx, ab);
            return -4;
        }
        JSValue vo = JS_Call(ctx, wc->dv_off_get, x, 0, NULL);
        if (JS_IsException(vo)) {
            JS_FreeValue(ctx, ab);
            return -4;
        }
        JSValue vl = JS_Call(ctx, wc->dv_len_get, x, 0, NULL);
        if (JS_IsException(vl)) {
            JS_FreeValue(ctx, vo);
            JS_FreeValue(ctx, ab);
            return -4;
        }
        double off_f = 0.0, len_f = 0.0;
        int ro = JS_ToFloat64(ctx, &off_f, vo);
        int rl = JS_ToFloat64(ctx, &len_f, vl);
        JS_FreeValue(ctx, vo);
        JS_FreeValue(ctx, vl);
        JS_FreeValue(ctx, ab);
        if (ro != 0 || rl != 0 || !isfinite(off_f) || !isfinite(len_f) ||
            off_f < 0.0 || len_f < 0.0 || off_f > (double)asz || len_f > (double)asz) return -4;
        size_t bo = (size_t)off_f;
        size_t bl = (size_t)len_f;
        if (bo > asz || bl > asz - bo) return -4;
        *ptr = ap + bo;
        *len = bl;
        return 0;
    }

    int ta = JS_GetTypedArrayType(x);
    if (mode == 1 && ta != JS_TYPED_ARRAY_UINT8) return -3;
    if (ta >= 0) {
        if (mode == 2) return -3;
        size_t bo = 0, bl = 0, asz = 0;
        JSValue ab = JS_GetTypedArrayBuffer(ctx, x, &bo, &bl, NULL);
        if (JS_IsException(ab)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
            return -4;
        }
        uint8_t *ap = JS_GetArrayBuffer(ctx, &asz, ab);
        JS_FreeValue(ctx, ab);
        if (!ap) {
            if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
            return -4;
        }
        if (bo > asz || bl > asz - bo) return -4;
        *ptr = ap + bo;
        *len = bl;
        return 0;
    }
    if (mode == 3) return -3;
    size_t asz = 0;
    uint8_t *ap = JS_GetArrayBuffer(ctx, &asz, x);
    if (ap) {
        *ptr = ap;
        *len = asz;
        return 0;
    }
    if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
    return JS_IsArrayBuffer(x) ? -4 : -3;
}

static bool is_buffer_source(JSContext *ctx, JSValueConst v) {
    if (!JS_IsObject(v)) return false;
    if (JS_IsDataView(v)) return true;
    uint8_t *p = NULL;
    size_t l = 0;
    return extract_buf(ctx, v, 0, &p, &l) != -3;
}

/* ---- DOMException (WebIDL §2.8) ---- */

static JSValue new_dom_exception_obj(JSContext *ctx, JSValueConst new_target, JSValue name, JSValue message, uint32_t code) {
    const JamWebClasses *cls = get_cls(ctx);
    JamWebCtx *wc = get_web_ctx(ctx);
    if (!cls || !wc) {
        JS_FreeValue(ctx, name);
        JS_FreeValue(ctx, message);
        return JS_ThrowInternalError(ctx, "web context missing");
    }
    JSValue proto = resolve_subclass_proto(ctx, new_target, GID_DOM_EXCEPTION);
    if (JS_IsException(proto)) {
        JS_FreeValue(ctx, name);
        JS_FreeValue(ctx, message);
        return JS_EXCEPTION;
    }
    JSValue obj = JS_NewObjectProtoClass(ctx, proto, cls->dom_exception);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) {
        JS_FreeValue(ctx, name);
        JS_FreeValue(ctx, message);
        return JS_EXCEPTION;
    }
    JSDomException *d = (JSDomException *)js_mallocz(ctx, sizeof(*d));
    if (!d) {
        JS_FreeValue(ctx, obj);
        JS_FreeValue(ctx, name);
        JS_FreeValue(ctx, message);
        return JS_ThrowOutOfMemory(ctx);
    }
    d->name = name;
    d->message = message;
    d->requested = JS_UNDEFINED;
    d->quota = JS_UNDEFINED;
    d->code = code;
    JS_SetOpaque(obj, d);

    /* Capture stack via cached intrinsic `Error.prototype.stack` getter (tamper-proof). */
    JSValue tmp_err = JS_NewError(ctx);
    if (!JS_IsException(tmp_err)) {
        JSValue st = JS_IsFunction(ctx, wc->err_stack_get)
            ? JS_Call(ctx, wc->err_stack_get, tmp_err, 0, NULL)
            : JS_GetPropertyStr(ctx, tmp_err, "stack");
        JS_FreeValue(ctx, tmp_err);
        if (!JS_IsException(st)) {
            if (JS_DefinePropertyValueStr(ctx, obj, "stack", st, JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE) < 0 &&
                JS_HasException(ctx)) {
                JS_FreeValue(ctx, JS_GetException(ctx));
            }
        } else {
            JS_FreeValue(ctx, JS_GetException(ctx));
        }
    } else {
        JS_FreeValue(ctx, JS_GetException(ctx));
    }
    return obj;
}

static JSValue throw_dom_exception(JSContext *ctx, const char *msg, const char *name) {
    uint32_t code = jam_web_dom_exception_code((const uint8_t *)name, strlen(name));
    JSValue m = JS_NewString(ctx, msg);
    JSValue n = JS_NewString(ctx, name);
    if (JS_IsException(m) || JS_IsException(n)) {
        JS_FreeValue(ctx, m);
        JS_FreeValue(ctx, n);
        return JS_EXCEPTION;
    }
    JSValue exc = new_dom_exception_obj(ctx, JS_UNDEFINED, n, m, code);
    if (JS_IsException(exc)) return JS_EXCEPTION;
    return JS_Throw(ctx, exc);
}

JSValue jam_web_make_dom_exception(JSContext *ctx, const char *msg, const char *name) {
    uint32_t code = jam_web_dom_exception_code((const uint8_t *)name, strlen(name));
    JSValue m = JS_NewString(ctx, msg);
    JSValue n = JS_NewString(ctx, name);
    if (JS_IsException(m) || JS_IsException(n)) {
        JS_FreeValue(ctx, m);
        JS_FreeValue(ctx, n);
        return JS_EXCEPTION;
    }
    return new_dom_exception_obj(ctx, JS_UNDEFINED, n, m, code);
}

JSValue jam_web_throw_dom_exception(JSContext *ctx, const char *msg, const char *name) {
    return throw_dom_exception(ctx, msg, name);
}

static JSValue quota_exc_get_requested(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = get_cls(ctx);
    if (!cls) return JS_ThrowInternalError(ctx, "web context missing");
    JSDomException *d = (JSDomException *)JS_GetOpaque2(ctx, this_val, cls->dom_exception);
    if (!d) return JS_EXCEPTION;
    if (d->code != 22u) return JS_ThrowTypeError(ctx, "Illegal invocation");
    return JS_DupValue(ctx, d->requested);
}

static JSValue quota_exc_get_quota(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = get_cls(ctx);
    if (!cls) return JS_ThrowInternalError(ctx, "web context missing");
    JSDomException *d = (JSDomException *)JS_GetOpaque2(ctx, this_val, cls->dom_exception);
    if (!d) return JS_EXCEPTION;
    if (d->code != 22u) return JS_ThrowTypeError(ctx, "Illegal invocation");
    return JS_DupValue(ctx, d->quota);
}

static JSValue new_quota_exceeded_obj(JSContext *ctx, JSValueConst new_target, JSValue msg, JSValue requested, JSValue quota) {
    const JamWebClasses *cls = get_cls(ctx);
    JamWebCtx *wc = get_web_ctx(ctx);
    if (!cls || !wc) {
        JS_FreeValue(ctx, msg);
        JS_FreeValue(ctx, requested);
        JS_FreeValue(ctx, quota);
        return JS_ThrowInternalError(ctx, "web context missing");
    }
    JSValue proto = resolve_subclass_proto(ctx, new_target, GID_QUOTA_EXCEEDED_ERROR);
    if (JS_IsException(proto)) {
        JS_FreeValue(ctx, msg);
        JS_FreeValue(ctx, requested);
        JS_FreeValue(ctx, quota);
        return JS_EXCEPTION;
    }
    JSValue obj = JS_NewObjectProtoClass(ctx, proto, cls->dom_exception);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) {
        JS_FreeValue(ctx, msg);
        JS_FreeValue(ctx, requested);
        JS_FreeValue(ctx, quota);
        return JS_EXCEPTION;
    }
    JSDomException *d = (JSDomException *)js_mallocz(ctx, sizeof(*d));
    if (!d) {
        JS_FreeValue(ctx, obj);
        JS_FreeValue(ctx, msg);
        JS_FreeValue(ctx, requested);
        JS_FreeValue(ctx, quota);
        return JS_ThrowOutOfMemory(ctx);
    }
    d->name = JS_NewString(ctx, "QuotaExceededError");
    d->message = msg;
    d->requested = requested;
    d->quota = quota;
    d->code = 22u;
    JS_SetOpaque(obj, d);

    /* Capture stack via cached intrinsic `Error.prototype.stack` getter (tamper-proof). */
    JSValue tmp_err = JS_NewError(ctx);
    if (!JS_IsException(tmp_err)) {
        JSValue st = JS_IsFunction(ctx, wc->err_stack_get)
            ? JS_Call(ctx, wc->err_stack_get, tmp_err, 0, NULL)
            : JS_GetPropertyStr(ctx, tmp_err, "stack");
        JS_FreeValue(ctx, tmp_err);
        if (!JS_IsException(st)) {
            if (JS_DefinePropertyValueStr(ctx, obj, "stack", st, JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE) < 0 &&
                JS_HasException(ctx)) {
                JS_FreeValue(ctx, JS_GetException(ctx));
            }
        } else {
            JS_FreeValue(ctx, JS_GetException(ctx));
        }
    } else {
        JS_FreeValue(ctx, JS_GetException(ctx));
    }
    return obj;
}

static JSValue quota_exc_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    JSValue msg = (argc >= 1 && !JS_IsUndefined(argv[0])) ? JS_ToString(ctx, argv[0]) : JS_NewString(ctx, "");
    if (JS_IsException(msg)) return JS_EXCEPTION;
    JSValue requested = JS_NULL;
    JSValue quota = JS_NULL;
    bool has_req = false, has_quo = false;
    double req_d = 0.0, quo_d = 0.0;
    if (argc >= 2 && !JS_IsUndefined(argv[1]) && !JS_IsNull(argv[1])) {
        if (!JS_IsObject(argv[1])) {
            JS_FreeValue(ctx, msg);
            return JS_ThrowTypeError(ctx, "QuotaExceededError options must be an object");
        }
        JSValue r = JS_GetPropertyStr(ctx, argv[1], "requested");
        if (JS_IsException(r)) { JS_FreeValue(ctx, msg); return JS_EXCEPTION; }
        if (!JS_IsUndefined(r)) {
            if (JS_ToFloat64(ctx, &req_d, r) < 0) { JS_FreeValue(ctx, r); JS_FreeValue(ctx, msg); return JS_EXCEPTION; }
            JS_FreeValue(ctx, r);
            if (!isfinite(req_d)) { JS_FreeValue(ctx, msg); return JS_ThrowTypeError(ctx, "requested must be finite"); }
            if (req_d < 0.0) { JS_FreeValue(ctx, msg); return JS_ThrowRangeError(ctx, "requested must be non-negative"); }
            has_req = true;
            requested = JS_NewFloat64(ctx, req_d);
        }
        JSValue q = JS_GetPropertyStr(ctx, argv[1], "quota");
        if (JS_IsException(q)) { JS_FreeValue(ctx, requested); JS_FreeValue(ctx, msg); return JS_EXCEPTION; }
        if (!JS_IsUndefined(q)) {
            if (JS_ToFloat64(ctx, &quo_d, q) < 0) { JS_FreeValue(ctx, q); JS_FreeValue(ctx, requested); JS_FreeValue(ctx, msg); return JS_EXCEPTION; }
            JS_FreeValue(ctx, q);
            if (!isfinite(quo_d)) { JS_FreeValue(ctx, requested); JS_FreeValue(ctx, msg); return JS_ThrowTypeError(ctx, "quota must be finite"); }
            if (quo_d < 0.0) { JS_FreeValue(ctx, requested); JS_FreeValue(ctx, msg); return JS_ThrowRangeError(ctx, "quota must be non-negative"); }
            has_quo = true;
            quota = JS_NewFloat64(ctx, quo_d);
        }
        if (has_req && has_quo && req_d < quo_d) {
            JS_FreeValue(ctx, requested); JS_FreeValue(ctx, quota); JS_FreeValue(ctx, msg);
            return JS_ThrowRangeError(ctx, "requested must not be less than quota");
        }
    }
    return new_quota_exceeded_obj(ctx, new_target, msg, requested, quota);
}

JSValue jam_web_throw_quota_exceeded_error(JSContext *ctx, const char *msg) {
    JSValue m = JS_NewString(ctx, msg);
    if (JS_IsException(m)) return JS_EXCEPTION;
    JSValue exc = new_quota_exceeded_obj(ctx, JS_UNDEFINED, m, JS_NULL, JS_NULL);
    if (JS_IsException(exc)) return JS_EXCEPTION;
    return JS_Throw(ctx, exc);
}

int jam_web_extract_buf(JSContext *ctx, JSValueConst x, int mode, uint8_t **ptr, size_t *len) {
    return extract_buf(ctx, x, mode, ptr, len);
}

int jam_web_extract_unshared_buf(JSContext *ctx, JSValueConst x, uint8_t **ptr, size_t *len) {
    *ptr = NULL;
    *len = 0;
    if (JS_HasException(ctx)) return -4;

    if (JS_IsDataView(x)) {
        JamWebCtx *wc = get_web_ctx(ctx);
        if (!wc) return -4;
        JSValue ab = JS_Call(ctx, wc->dv_buf_get, x, 0, NULL);
        if (JS_IsException(ab)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
            return -3;
        }
        if (!JS_IsArrayBuffer(ab)) {
            JS_FreeValue(ctx, ab);
            return -3;
        }
        size_t asz = 0;
        uint8_t *ap = JS_GetArrayBuffer(ctx, &asz, ab);
        if (!ap && JS_HasException(ctx)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
            JS_FreeValue(ctx, ab);
            return -4;
        }
        JSValue vo = JS_Call(ctx, wc->dv_off_get, x, 0, NULL);
        if (JS_IsException(vo)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
            JS_FreeValue(ctx, ab);
            return -3;
        }
        JSValue vl = JS_Call(ctx, wc->dv_len_get, x, 0, NULL);
        if (JS_IsException(vl)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
            JS_FreeValue(ctx, vo);
            JS_FreeValue(ctx, ab);
            return -3;
        }
        double off_f = 0.0, len_f = 0.0;
        int ro = JS_ToFloat64(ctx, &off_f, vo);
        int rl = JS_ToFloat64(ctx, &len_f, vl);
        JS_FreeValue(ctx, vo);
        JS_FreeValue(ctx, vl);
        JS_FreeValue(ctx, ab);
        if (ro != 0 || rl != 0 || !isfinite(off_f) || !isfinite(len_f) ||
            off_f < 0.0 || len_f < 0.0 || off_f > (double)asz || len_f > (double)asz) return -3;
        size_t bo = (size_t)off_f;
        size_t bl = (size_t)len_f;
        if (bo > asz || bl > asz - bo) return -3;
        *ptr = (bl > 0 && ap) ? (ap + bo) : NULL;
        *len = bl;
        return 0;
    }

    int ta = JS_GetTypedArrayType(x);
    if (ta >= 0) {
        size_t bo = 0, bl = 0, asz = 0;
        JSValue ab = JS_GetTypedArrayBuffer(ctx, x, &bo, &bl, NULL);
        if (JS_IsException(ab)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
            JamWebCtx *wc = get_web_ctx(ctx);
            if (!wc) return -4;
            JSValue raw_ab = JS_Call(ctx, wc->ta_buf_get, x, 0, NULL);
            if (JS_IsException(raw_ab)) {
                JS_FreeValue(ctx, JS_GetException(ctx));
                return -3;
            }
            if (!JS_IsArrayBuffer(raw_ab)) {
                JS_FreeValue(ctx, raw_ab);
                return -3;
            }
            size_t tmp_sz = 0;
            uint8_t *raw_ap = JS_GetArrayBuffer(ctx, &tmp_sz, raw_ab);
            JS_FreeValue(ctx, raw_ab);
            if (!raw_ap && JS_HasException(ctx)) {
                JS_FreeValue(ctx, JS_GetException(ctx));
                return -4;
            }
            return -3;
        }
        if (!JS_IsArrayBuffer(ab)) {
            JS_FreeValue(ctx, ab);
            return -3;
        }
        uint8_t *ap = JS_GetArrayBuffer(ctx, &asz, ab);
        JS_FreeValue(ctx, ab);
        if (!ap && JS_HasException(ctx)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
            return -4;
        }
        if (bo > asz || bl > asz - bo) return -3;
        *ptr = (bl > 0 && ap) ? (ap + bo) : NULL;
        *len = bl;
        return 0;
    }

    if (!JS_IsArrayBuffer(x)) {
        return -3;
    }
    size_t asz = 0;
    uint8_t *ap = JS_GetArrayBuffer(ctx, &asz, x);
    if (!ap && JS_HasException(ctx)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return -4;
    }
    *ptr = (asz > 0) ? ap : NULL;
    *len = asz;
    return 0;
}

void *jam_web_get_crypto_store(JSContext *ctx) {
    JamWebCtx *wc = get_web_ctx(ctx);
    return wc ? wc->crypto_store : NULL;
}

JSValue jam_web_sym_tag(JSContext *ctx) {
    JamWebCtx *wc = get_web_ctx(ctx);
    return wc ? wc->sym_tag : JS_UNDEFINED;
}

JSValue jam_web_u8_ctor(JSContext *ctx) {
    JamWebCtx *wc = get_web_ctx(ctx);
    return wc ? wc->u8_ctor : JS_UNDEFINED;
}

static JSValue dom_exc_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    JSValue msg = (argc >= 1 && !JS_IsUndefined(argv[0])) ? JS_ToString(ctx, argv[0]) : JS_NewString(ctx, "");
    if (JS_IsException(msg)) return JS_EXCEPTION;

    JSValue name = JS_UNDEFINED;
    uint32_t code = 0;
    if (argc >= 2 && !JS_IsUndefined(argv[1])) {
        name = JS_ToString(ctx, argv[1]);
        if (JS_IsException(name)) {
            JS_FreeValue(ctx, msg);
            return JS_EXCEPTION;
        }
        size_t nlen = 0;
        const char *ncs = JS_ToCStringLen2(ctx, &nlen, name, 0);
        if (!ncs) {
            JS_FreeValue(ctx, msg);
            JS_FreeValue(ctx, name);
            return JS_EXCEPTION;
        }
        code = jam_web_dom_exception_code(safe_cp((const uint8_t *)ncs, nlen), nlen);
        JS_FreeCString(ctx, ncs);
    } else {
        name = JS_NewString(ctx, "Error");
        if (JS_IsException(name)) {
            JS_FreeValue(ctx, msg);
            return JS_EXCEPTION;
        }
    }
    return new_dom_exception_obj(ctx, new_target, name, msg, code);
}

static JSValue dom_exc_get_name(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = get_cls(ctx);
    JSDomException *d = cls ? (JSDomException *)JS_GetOpaque2(ctx, this_val, cls->dom_exception) : NULL;
    return d ? JS_DupValue(ctx, d->name) : JS_EXCEPTION;
}

static JSValue dom_exc_get_msg(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = get_cls(ctx);
    JSDomException *d = cls ? (JSDomException *)JS_GetOpaque2(ctx, this_val, cls->dom_exception) : NULL;
    return d ? JS_DupValue(ctx, d->message) : JS_EXCEPTION;
}

static JSValue dom_exc_get_code(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = get_cls(ctx);
    JSDomException *d = cls ? (JSDomException *)JS_GetOpaque2(ctx, this_val, cls->dom_exception) : NULL;
    return d ? JS_NewUint32(ctx, d->code) : JS_EXCEPTION;
}

#define DOM_LEGACY_CONSTS \
    JS_PROP_INT32_DEF("INDEX_SIZE_ERR", 1, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("DOMSTRING_SIZE_ERR", 2, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("HIERARCHY_REQUEST_ERR", 3, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("WRONG_DOCUMENT_ERR", 4, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("INVALID_CHARACTER_ERR", 5, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("NO_DATA_ALLOWED_ERR", 6, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("NO_MODIFICATION_ALLOWED_ERR", 7, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("NOT_FOUND_ERR", 8, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("NOT_SUPPORTED_ERR", 9, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("INUSE_ATTRIBUTE_ERR", 10, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("INVALID_STATE_ERR", 11, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("SYNTAX_ERR", 12, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("INVALID_MODIFICATION_ERR", 13, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("NAMESPACE_ERR", 14, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("INVALID_ACCESS_ERR", 15, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("VALIDATION_ERR", 16, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("TYPE_MISMATCH_ERR", 17, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("SECURITY_ERR", 18, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("NETWORK_ERR", 19, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("ABORT_ERR", 20, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("URL_MISMATCH_ERR", 21, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("QUOTA_EXCEEDED_ERR", 22, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("TIMEOUT_ERR", 23, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("INVALID_NODE_TYPE_ERR", 24, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("DATA_CLONE_ERR", 25, JS_PROP_ENUMERABLE)

static const JSCFunctionListEntry kDomExcProto[] = {
    JS_CGETSET_DEF2("name", dom_exc_get_name, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF2("message", dom_exc_get_msg, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF2("code", dom_exc_get_code, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_PROP_STRING_DEF("[Symbol.toStringTag]", "DOMException", JS_PROP_CONFIGURABLE),
    DOM_LEGACY_CONSTS,
};

static const JSCFunctionListEntry kDomExcCtor[] = {
    DOM_LEGACY_CONSTS,
};

static JSValue build_dom_exception(JSContext *ctx, JamWebCtx *wc) {
    return build_class_ctor(ctx, "DOMException", 0, dom_exc_ctor, wc->err_ctor, wc->err_proto,
                            kDomExcProto, sizeof(kDomExcProto) / sizeof(kDomExcProto[0]),
                            kDomExcCtor, sizeof(kDomExcCtor) / sizeof(kDomExcCtor[0]));
}

static JSValue build_quota_exceeded_error(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    JSValue dom_ctor = get_cached_global(ctx, GID_DOM_EXCEPTION);
    if (JS_IsException(dom_ctor)) return JS_EXCEPTION;
    JSValue dom_proto = JS_GetPropertyStr(ctx, dom_ctor, "prototype");
    if (JS_IsException(dom_proto)) { JS_FreeValue(ctx, dom_ctor); return JS_EXCEPTION; }
    static const JSCFunctionListEntry kQuotaProto[] = {
        JS_CGETSET_DEF2("requested", quota_exc_get_requested, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CGETSET_DEF2("quota", quota_exc_get_quota, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "QuotaExceededError", JS_PROP_CONFIGURABLE),
    };
    JSValue ctor = build_class_ctor(ctx, "QuotaExceededError", 0, quota_exc_ctor, dom_ctor, dom_proto,
                                    kQuotaProto, sizeof(kQuotaProto) / sizeof(kQuotaProto[0]), NULL, 0);
    JS_FreeValue(ctx, dom_proto);
    JS_FreeValue(ctx, dom_ctor);
    return ctor;
}

/* ---- atob / btoa (WHATWG HTML forgiving-base64) ---- */

static JSValue fn_btoa(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!require_args(ctx, argc, 1, "")) return JS_EXCEPTION;
    uint8_t *u16 = NULL;
    size_t u16_len = 0;
    if (!str_to_utf16le(ctx, argv[0], &u16, &u16_len)) return JS_EXCEPTION;

    uint8_t stack[256];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t out_len = 0;
    int32_t rc = jam_web_btoa_utf16(safe_cp(u16, u16_len), u16_len, buf, cap, &out_len, 1);
    if (rc == WEB_RC_BUF_TOO_SMALL) {
        cap = (size_t)out_len;
        buf = (uint8_t *)js_malloc(ctx, cap > 0 ? cap : 1);
        if (!buf) {
            js_free(ctx, u16);
            return JS_ThrowOutOfMemory(ctx);
        }
        rc = jam_web_btoa_utf16(safe_cp(u16, u16_len), u16_len, safe_mp(buf, cap), cap, &out_len, 1);
    }
    js_free(ctx, u16);
    JSValue ret = (rc == WEB_RC_OK)
        ? JS_NewStringLen(ctx, out_len > 0 ? (const char *)buf : "", (size_t)out_len)
        : throw_dom_exception(ctx, "The string to be encoded contains characters outside of the Latin1 range.", "InvalidCharacterError");
    if (buf != stack) js_free(ctx, buf);
    return ret;
}

static JSValue fn_atob(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!require_args(ctx, argc, 1, "")) return JS_EXCEPTION;
    uint8_t *u16 = NULL;
    size_t u16_len = 0;
    if (!str_to_utf16le(ctx, argv[0], &u16, &u16_len)) return JS_EXCEPTION;

    uint8_t stack[256];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t out_len = 0;
    int32_t rc = jam_web_atob_utf16(safe_cp(u16, u16_len), u16_len, buf, cap, &out_len, 1);
    if (rc == WEB_RC_BUF_TOO_SMALL) {
        cap = (size_t)out_len;
        buf = (uint8_t *)js_malloc(ctx, cap > 0 ? cap : 1);
        if (!buf) {
            js_free(ctx, u16);
            return JS_ThrowOutOfMemory(ctx);
        }
        rc = jam_web_atob_utf16(safe_cp(u16, u16_len), u16_len, safe_mp(buf, cap), cap, &out_len, 1);
    }
    js_free(ctx, u16);
    JSValue ret = (rc == WEB_RC_OK)
        ? JS_NewStringLen(ctx, out_len > 0 ? (const char *)buf : "", (size_t)out_len)
        : throw_dom_exception(ctx, "The string to be decoded is not correctly encoded.", "InvalidCharacterError");
    if (buf != stack) js_free(ctx, buf);
    return ret;
}

/* ---- TextEncoder (WHATWG Encoding §7.2) ---- */

static JSValue te_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = get_cls(ctx);
    if (!cls) return JS_ThrowInternalError(ctx, "web context missing");
    JSValue proto = resolve_subclass_proto(ctx, new_target, GID_TEXT_ENCODER);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    JSValue obj = JS_NewObjectProtoClass(ctx, proto, cls->text_encoder);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) return JS_EXCEPTION;
    JS_SetOpaque(obj, (void *)(uintptr_t)1);
    return obj;
}

static JSValue te_get_encoding(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = get_cls(ctx);
    if (!cls || !JS_GetOpaque2(ctx, this_val, cls->text_encoder)) return JS_EXCEPTION;
    return JS_NewString(ctx, "utf-8");
}

static JSValue te_encode(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = get_cls(ctx);
    if (!cls || !JS_GetOpaque2(ctx, this_val, cls->text_encoder)) return JS_EXCEPTION;
    if (argc == 0 || JS_IsUndefined(argv[0])) {
        return JS_NewUint8ArrayCopy(ctx, (const uint8_t *)"", 0);
    }
    uint8_t *u16 = NULL;
    size_t u16_len = 0;
    if (!str_to_utf16le(ctx, argv[0], &u16, &u16_len)) return JS_EXCEPTION;

    uint8_t stack[256];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t out_len = 0;
    int32_t rc = jam_web_text_encode_utf16(safe_cp(u16, u16_len), u16_len, buf, cap, &out_len, 1);
    if (rc == WEB_RC_BUF_TOO_SMALL) {
        cap = (size_t)out_len;
        buf = (uint8_t *)js_malloc(ctx, cap > 0 ? cap : 1);
        if (!buf) {
            js_free(ctx, u16);
            return JS_ThrowOutOfMemory(ctx);
        }
        rc = jam_web_text_encode_utf16(safe_cp(u16, u16_len), u16_len, safe_mp(buf, cap), cap, &out_len, 1);
    }
    js_free(ctx, u16);
    JSValue ret = (rc == WEB_RC_OK)
        ? JS_NewUint8ArrayCopy(ctx, out_len > 0 ? buf : (const uint8_t *)"", (size_t)out_len)
        : JS_ThrowInternalError(ctx, "TextEncoder failed");
    if (buf != stack) js_free(ctx, buf);
    return ret;
}

static JSValue te_encode_into(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = get_cls(ctx);
    if (!cls || !JS_GetOpaque2(ctx, this_val, cls->text_encoder)) return JS_EXCEPTION;
    if (!require_args(ctx, argc, 2, "")) return JS_EXCEPTION;

    /* WebIDL order: coerce arg 1 (`source = ""`) before validating arg 2 (`destination`). */
    uint8_t *u16 = NULL;
    size_t u16_len = 0;
    if (!JS_IsUndefined(argv[0])) {
        if (!str_to_utf16le(ctx, argv[0], &u16, &u16_len)) return JS_EXCEPTION;
    }
    uint8_t *dst = NULL;
    size_t dst_len = 0;
    int rc_dst = extract_buf(ctx, argv[1], 1, &dst, &dst_len);
    if (JS_HasException(ctx)) {
        js_free(ctx, u16);
        return JS_EXCEPTION;
    }
    if (rc_dst == -3) {
        js_free(ctx, u16);
        return JS_ThrowTypeError(ctx, "destination must be a Uint8Array");
    }

    uint32_t counts[2] = { 0u, 0u };
    if (rc_dst == 0 && dst_len > 0 && u16_len > 0) {
        JSValue ab = JS_GetTypedArrayBuffer(ctx, argv[1], NULL, NULL, NULL);
        if (JS_IsException(ab)) {
            js_free(ctx, u16);
            return JS_EXCEPTION;
        }
        int imm = JS_IsImmutableArrayBuffer(ab);
        JS_FreeValue(ctx, ab);
        if (imm == 1) {
            js_free(ctx, u16);
            return JS_ThrowTypeError(ctx, "ArrayBuffer is immutable");
        }
        int32_t rc = jam_web_text_encode_into_utf16(safe_cp(u16, u16_len), u16_len, safe_mp(dst, dst_len), dst_len, counts, 2);
        if (rc != WEB_RC_OK) {
            js_free(ctx, u16);
            return JS_ThrowInternalError(ctx, "TextEncoder.encodeInto failed");
        }
    }
    js_free(ctx, u16);
    JSValue res = JS_NewObject(ctx);
    if (JS_IsException(res)) return JS_EXCEPTION;
    if (JS_DefinePropertyValueStr(ctx, res, "read", JS_NewUint32(ctx, counts[0]), JS_PROP_C_W_E) < 0 ||
        JS_DefinePropertyValueStr(ctx, res, "written", JS_NewUint32(ctx, counts[1]), JS_PROP_C_W_E) < 0) {
        JS_FreeValue(ctx, res);
        return JS_EXCEPTION;
    }
    return res;
}

static const JSCFunctionListEntry kTeProto[] = {
    JS_CGETSET_DEF2("encoding", te_get_encoding, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CFUNC_DEF2("encode", 0, te_encode, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("encodeInto", 2, te_encode_into, JS_PROP_C_W_E),
    JS_PROP_STRING_DEF("[Symbol.toStringTag]", "TextEncoder", JS_PROP_CONFIGURABLE),
};

static JSValue build_text_encoder(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    return build_class_ctor(ctx, "TextEncoder", 0, te_ctor, JS_UNDEFINED, JS_UNDEFINED,
                            kTeProto, sizeof(kTeProto) / sizeof(kTeProto[0]), NULL, 0);
}

/* ---- TextDecoder (WHATWG Encoding §7.1) ---- */

static JSValue td_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = get_cls(ctx);
    if (!cls) return JS_ThrowInternalError(ctx, "web context missing");

    uint8_t *lbl = NULL;
    size_t lbl_len = 0;
    if (argc >= 1 && !JS_IsUndefined(argv[0])) {
        if (!str_to_usv(ctx, argv[0], &lbl, &lbl_len, NULL, NULL)) return JS_EXCEPTION;
    } else {
        lbl = (uint8_t *)js_malloc(ctx, 5);
        if (!lbl) return JS_ThrowOutOfMemory(ctx);
        memcpy(lbl, "utf-8", 5);
        lbl_len = 5;
    }

    int has_opts = argc >= 2 ? check_dict(ctx, argv[1], "options") : 0;
    if (has_opts < 0) {
        js_free(ctx, lbl);
        return JS_EXCEPTION;
    }
    uint8_t fatal = 0, ignore_bom = 0;
    if (has_opts > 0) {
        JSValue fv = JS_GetPropertyStr(ctx, argv[1], "fatal");
        if (JS_IsException(fv)) { js_free(ctx, lbl); return JS_EXCEPTION; }
        int fb = JS_ToBool(ctx, fv);
        JS_FreeValue(ctx, fv);
        if (fb < 0) { js_free(ctx, lbl); return JS_EXCEPTION; }
        fatal = (uint8_t)(fb != 0);

        JSValue ibv = JS_GetPropertyStr(ctx, argv[1], "ignoreBOM");
        if (JS_IsException(ibv)) { js_free(ctx, lbl); return JS_EXCEPTION; }
        int ib = JS_ToBool(ctx, ibv);
        JS_FreeValue(ctx, ibv);
        if (ib < 0) { js_free(ctx, lbl); return JS_EXCEPTION; }
        ignore_bom = (uint8_t)(ib != 0);
    }

    uint8_t state[16];
    uint8_t cname[64];
    uint64_t cname_len = 0;
    int32_t rc = jam_web_text_decoder_init(safe_cp(lbl, lbl_len), lbl_len, fatal, ignore_bom, state, sizeof(state), cname, sizeof(cname), &cname_len, 1);
    js_free(ctx, lbl);
    if (rc != WEB_RC_OK) {
        return JS_ThrowRangeError(ctx, "The encoding label provided is invalid.");
    }

    JSValue proto = resolve_subclass_proto(ctx, new_target, GID_TEXT_DECODER);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    JSValue obj = JS_NewObjectProtoClass(ctx, proto, cls->text_decoder);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) return JS_EXCEPTION;

    JSTextDecoder *td = (JSTextDecoder *)js_mallocz(ctx, sizeof(*td));
    if (!td) {
        JS_FreeValue(ctx, obj);
        return JS_ThrowOutOfMemory(ctx);
    }
    memcpy(td->state, state, 16);
    td->encoding = JS_NewStringLen(ctx, (const char *)cname, (size_t)cname_len);
    td->fatal = fatal;
    td->ignore_bom = ignore_bom;
    if (JS_IsException(td->encoding)) {
        js_free(ctx, td);
        JS_FreeValue(ctx, obj);
        return JS_EXCEPTION;
    }
    JS_SetOpaque(obj, td);
    return obj;
}

static JSValue td_get_encoding(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = get_cls(ctx);
    JSTextDecoder *td = cls ? (JSTextDecoder *)JS_GetOpaque2(ctx, this_val, cls->text_decoder) : NULL;
    return td ? JS_DupValue(ctx, td->encoding) : JS_EXCEPTION;
}

static JSValue td_get_fatal(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = get_cls(ctx);
    JSTextDecoder *td = cls ? (JSTextDecoder *)JS_GetOpaque2(ctx, this_val, cls->text_decoder) : NULL;
    return td ? JS_NewBool(ctx, td->fatal != 0) : JS_EXCEPTION;
}

static JSValue td_get_ignore_bom(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = get_cls(ctx);
    JSTextDecoder *td = cls ? (JSTextDecoder *)JS_GetOpaque2(ctx, this_val, cls->text_decoder) : NULL;
    return td ? JS_NewBool(ctx, td->ignore_bom != 0) : JS_EXCEPTION;
}

static JSValue td_decode(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = get_cls(ctx);
    JSTextDecoder *td = cls ? (JSTextDecoder *)JS_GetOpaque2(ctx, this_val, cls->text_decoder) : NULL;
    if (!td) return JS_EXCEPTION;

    /* Brand check -> validate input type -> read options.stream -> extract bytes (re-entrancy safe). */
    bool has_input = argc >= 1 && !JS_IsUndefined(argv[0]);
    if (has_input && !is_buffer_source(ctx, argv[0])) {
        return JS_ThrowTypeError(ctx, "Failed to execute decode: parameter 1 is not of type BufferSource");
    }
    int has_opts = argc >= 2 ? check_dict(ctx, argv[1], "options") : 0;
    if (has_opts < 0) return JS_EXCEPTION;
    uint32_t stream = 0;
    if (has_opts > 0) {
        JSValue sv = JS_GetPropertyStr(ctx, argv[1], "stream");
        if (JS_IsException(sv)) return JS_EXCEPTION;
        int sb = JS_ToBool(ctx, sv);
        JS_FreeValue(ctx, sv);
        if (sb < 0) return JS_EXCEPTION;
        stream = sb != 0 ? 1u : 0u;
    }

    uint8_t *inp = NULL;
    size_t inp_len = 0;
    if (has_input) {
        int rc_in = extract_buf(ctx, argv[0], 0, &inp, &inp_len);
        if (JS_HasException(ctx)) return JS_EXCEPTION;
        if (rc_in != 0) {
            inp = NULL;
            inp_len = 0;
        }
    }

    uint8_t stack[256];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t out_len = 0;
    int32_t rc = jam_web_text_decode(td->state, 16, safe_cp(inp, inp_len), inp_len, stream, buf, cap, &out_len, 1);
    if (rc == WEB_RC_BUF_TOO_SMALL) {
        cap = (size_t)out_len;
        buf = (uint8_t *)js_malloc(ctx, cap > 0 ? cap : 1);
        if (!buf) return JS_ThrowOutOfMemory(ctx);
        rc = jam_web_text_decode(td->state, 16, safe_cp(inp, inp_len), inp_len, stream, safe_mp(buf, cap), cap, &out_len, 1);
    }
    if (rc != WEB_RC_OK) {
        if (buf != stack) js_free(ctx, buf);
        const char *enc = JS_ToCString(ctx, td->encoding);
        JSValue err = JS_ThrowTypeError(ctx, "The encoded data was not valid for encoding %s", enc ? enc : "utf-8");
        if (enc) JS_FreeCString(ctx, enc);
        return err;
    }
    JSValue ret = JS_NewStringLen(ctx, out_len > 0 ? (const char *)buf : "", (size_t)out_len);
    if (buf != stack) js_free(ctx, buf);
    return ret;
}

static const JSCFunctionListEntry kTdProto[] = {
    JS_CGETSET_DEF2("encoding", td_get_encoding, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF2("fatal", td_get_fatal, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF2("ignoreBOM", td_get_ignore_bom, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CFUNC_DEF2("decode", 0, td_decode, JS_PROP_C_W_E),
    JS_PROP_STRING_DEF("[Symbol.toStringTag]", "TextDecoder", JS_PROP_CONFIGURABLE),
};

static JSValue build_text_decoder(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    return build_class_ctor(ctx, "TextDecoder", 0, td_ctor, JS_UNDEFINED, JS_UNDEFINED,
                            kTdProto, sizeof(kTdProto) / sizeof(kTdProto[0]), NULL, 0);
}

/* ---- PairIterator (shared live iterator for URLSearchParams & FormData) ---- */

static JSValue pair_iter_next(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = get_cls(ctx);
    JSPairIter *it = cls ? (JSPairIter *)JS_GetOpaque2(ctx, this_val, cls->pair_iter) : NULL;
    if (!it) return JS_EXCEPTION;

    JSValue val = JS_UNDEFINED;
    bool done = true;
    if (!it->exhausted) {
        JSClassID target_cls = it->is_fd ? cls->form_data : cls->url_search_params;
        JSPairList *pl = (JSPairList *)JS_GetOpaque(it->target, target_cls);
        if (pl && it->index < pl->len) {
            const JsPair *p = &pl->pairs[it->index++];
            done = false;
            if (it->kind == 1) {
                val = JS_DupValue(ctx, p->key);
            } else if (it->kind == 2) {
                val = JS_DupValue(ctx, p->val);
            } else {
                val = JS_NewArray(ctx);
                if (JS_IsException(val)) return JS_EXCEPTION;
                if (JS_DefinePropertyValueUint32(ctx, val, 0, JS_DupValue(ctx, p->key), JS_PROP_C_W_E) < 0 ||
                    JS_DefinePropertyValueUint32(ctx, val, 1, JS_DupValue(ctx, p->val), JS_PROP_C_W_E) < 0) {
                    JS_FreeValue(ctx, val);
                    return JS_EXCEPTION;
                }
            }
        } else {
            it->exhausted = 1;
            JS_FreeValue(ctx, it->target);
            it->target = JS_UNDEFINED;
        }
    }
    JSValue res = JS_NewObject(ctx);
    if (JS_IsException(res)) {
        JS_FreeValue(ctx, val);
        return JS_EXCEPTION;
    }
    if (JS_DefinePropertyValueStr(ctx, res, "value", val, JS_PROP_C_W_E) < 0 ||
        JS_DefinePropertyValueStr(ctx, res, "done", JS_NewBool(ctx, done), JS_PROP_C_W_E) < 0) {
        JS_FreeValue(ctx, res);
        return JS_EXCEPTION;
    }
    return res;
}

static JSValue make_pair_iter(JSContext *ctx, JSValueConst target, int kind, int is_fd) {
    const JamWebClasses *cls = get_cls(ctx);
    JamWebCtx *wc = get_web_ctx(ctx);
    if (!cls || !wc) return JS_ThrowInternalError(ctx, "web context missing");
    JSValue *slot = is_fd ? &wc->fd_iter_proto : &wc->usp_iter_proto;
    if (JS_IsUndefined(*slot)) {
        JSValue p = JS_NewObjectProto(ctx, wc->iter_proto);
        if (JS_IsException(p)) return JS_EXCEPTION;
        JSValue next_fn = JS_NewCFunction(ctx, pair_iter_next, "next", 0);
        if (JS_IsException(next_fn)) {
            JS_FreeValue(ctx, p);
            return JS_EXCEPTION;
        }
        JSAtom tag_atom = JS_ValueToAtom(ctx, wc->sym_tag);
        if (tag_atom == JS_ATOM_NULL) {
            JS_FreeValue(ctx, next_fn);
            JS_FreeValue(ctx, p);
            return JS_EXCEPTION;
        }
        if (JS_DefinePropertyValueStr(ctx, p, "next", next_fn, JS_PROP_C_W_E) < 0 ||
            JS_DefinePropertyValue(ctx, p, tag_atom,
                JS_NewString(ctx, is_fd ? "FormData Iterator" : "URLSearchParams Iterator"),
                JS_PROP_CONFIGURABLE) < 0) {
            JS_FreeAtom(ctx, tag_atom);
            JS_FreeValue(ctx, p);
            return JS_EXCEPTION;
        }
        JS_FreeAtom(ctx, tag_atom);
        *slot = p;
    }
    JSValue it_obj = JS_NewObjectProtoClass(ctx, *slot, cls->pair_iter);
    if (JS_IsException(it_obj)) return JS_EXCEPTION;
    JSPairIter *it = (JSPairIter *)js_mallocz(ctx, sizeof(*it));
    if (!it) {
        JS_FreeValue(ctx, it_obj);
        return JS_ThrowOutOfMemory(ctx);
    }
    it->target = JS_DupValue(ctx, target);
    it->kind = (uint8_t)kind;
    it->is_fd = (uint8_t)is_fd;
    JS_SetOpaque(it_obj, it);
    return it_obj;
}

/* ---- PairList helpers ---- */

static bool pair_list_push(JSContext *ctx, JSPairList *pl, JSValue key, JSValue val) {
    if (pl->len == pl->cap) {
        size_t ncap = pl->cap == 0 ? 4 : pl->cap * 2;
        if (ncap < pl->cap || ncap > SIZE_MAX / sizeof(JsPair)) {
            JS_FreeValue(ctx, key);
            JS_FreeValue(ctx, val);
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        JsPair *np = (JsPair *)js_realloc(ctx, pl->pairs, ncap * sizeof(JsPair));
        if (!np) {
            JS_FreeValue(ctx, key);
            JS_FreeValue(ctx, val);
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        pl->pairs = np;
        pl->cap = ncap;
    }
    pl->pairs[pl->len].key = key;
    pl->pairs[pl->len].val = val;
    pl->len++;
    return true;
}

static void pair_list_clear(JSContext *ctx, JSPairList *pl) {
    for (size_t i = 0; i < pl->len; i++) {
        JS_FreeValue(ctx, pl->pairs[i].key);
        JS_FreeValue(ctx, pl->pairs[i].val);
    }
    js_free(ctx, pl->pairs);
    pl->pairs = NULL;
    pl->len = 0;
    pl->cap = 0;
}

static bool js_str_eq(JSContext *ctx, JSValueConst a, JSValueConst b) {
    size_t la = 0, lb = 0;
    const char *sa = JS_ToCStringLen2(ctx, &la, a, 0);
    const char *sb = JS_ToCStringLen2(ctx, &lb, b, 0);
    bool eq = sa && sb && la == lb && (la == 0 || memcmp(sa, sb, la) == 0);
    if (sa) JS_FreeCString(ctx, sa);
    if (sb) JS_FreeCString(ctx, sb);
    return eq;
}

static bool pack_pairs(JSContext *ctx, const JSPairList *pl, uint8_t **out_buf, size_t *out_len) {
    *out_buf = NULL;
    *out_len = 0;
    if (pl->len > UINT32_MAX) {
        JS_ThrowOutOfMemory(ctx);
        return false;
    }
    size_t total = 4;
    for (size_t i = 0; i < pl->len; i++) {
        size_t kl = 0, vl = 0;
        const char *ks = JS_ToCStringLen2(ctx, &kl, pl->pairs[i].key, 0);
        const char *vs = JS_ToCStringLen2(ctx, &vl, pl->pairs[i].val, 0);
        if (!ks || !vs || kl > UINT32_MAX || vl > UINT32_MAX ||
            kl > SIZE_MAX - 8 || vl > SIZE_MAX - 8 - kl || total > SIZE_MAX - (8 + kl + vl)) {
            if (ks) JS_FreeCString(ctx, ks);
            if (vs) JS_FreeCString(ctx, vs);
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        total += 8 + kl + vl;
        JS_FreeCString(ctx, ks);
        JS_FreeCString(ctx, vs);
    }
    uint8_t *buf = (uint8_t *)js_malloc(ctx, total);
    if (!buf) {
        JS_ThrowOutOfMemory(ctx);
        return false;
    }
    write_u32_le(buf, (uint32_t)pl->len);
    size_t pos = 4;
    for (size_t i = 0; i < pl->len; i++) {
        size_t kl = 0, vl = 0;
        const char *ks = JS_ToCStringLen2(ctx, &kl, pl->pairs[i].key, 0);
        const char *vs = JS_ToCStringLen2(ctx, &vl, pl->pairs[i].val, 0);
        if (!ks || !vs || pos + 8 + kl + vl > total) {
            if (ks) JS_FreeCString(ctx, ks);
            if (vs) JS_FreeCString(ctx, vs);
            js_free(ctx, buf);
            JS_ThrowInternalError(ctx, "pair packing failed");
            return false;
        }
        write_u32_le(buf + pos, (uint32_t)kl); pos += 4;
        if (kl > 0) memcpy(buf + pos, ks, kl); pos += kl;
        write_u32_le(buf + pos, (uint32_t)vl); pos += 4;
        if (vl > 0) memcpy(buf + pos, vs, vl); pos += vl;
        JS_FreeCString(ctx, ks);
        JS_FreeCString(ctx, vs);
    }
    *out_buf = buf;
    *out_len = total;
    return true;
}

static bool unpack_pairs_into(JSContext *ctx, const uint8_t *buf, size_t len, JSPairList *pl) {
    if (len < 4) return true;
    uint32_t count = read_u32_le(buf);
    size_t pos = 4;
    if ((size_t)count > (len - pos) / 8u) return false;
    for (uint32_t i = 0; i < count; i++) {
        if (len - pos < 4) return false;
        uint32_t kl = read_u32_le(buf + pos); pos += 4;
        if (kl > len - pos) return false;
        JSValue k = JS_NewStringLen(ctx, kl > 0 ? (const char *)(buf + pos) : "", kl);
        pos += kl;
        if (JS_IsException(k) || len - pos < 4) {
            JS_FreeValue(ctx, k);
            return false;
        }
        uint32_t vl = read_u32_le(buf + pos); pos += 4;
        if (vl > len - pos) {
            JS_FreeValue(ctx, k);
            return false;
        }
        JSValue v = JS_NewStringLen(ctx, vl > 0 ? (const char *)(buf + pos) : "", vl);
        pos += vl;
        if (JS_IsException(v)) {
            JS_FreeValue(ctx, k);
            return false;
        }
        if (!pair_list_push(ctx, pl, k, v)) return false;
    }
    return true;
}

static bool load_usp_from_bytes(JSContext *ctx, const uint8_t *raw, size_t raw_len, JSPairList *pl) {
    uint8_t stack[256];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t out_len = 0;
    int32_t rc = jam_web_urlsp_parse(safe_cp(raw, raw_len), raw_len, buf, cap, &out_len, 1);
    if (rc == WEB_RC_BUF_TOO_SMALL) {
        cap = (size_t)out_len;
        buf = (uint8_t *)js_malloc(ctx, cap > 0 ? cap : 1);
        if (!buf) {
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        rc = jam_web_urlsp_parse(safe_cp(raw, raw_len), raw_len, safe_mp(buf, cap), cap, &out_len, 1);
    }
    bool ok = (rc == WEB_RC_OK) && unpack_pairs_into(ctx, buf, (size_t)out_len, pl);
    if (buf != stack) js_free(ctx, buf);
    return ok;
}

static bool serialize_usp(JSContext *ctx, const JSPairList *pl, uint8_t **out_buf, size_t *out_len) {
    *out_buf = NULL;
    *out_len = 0;
    uint8_t *packed = NULL;
    size_t packed_len = 0;
    if (!pack_pairs(ctx, pl, &packed, &packed_len)) return false;

    uint8_t stack[256];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t slen = 0;
    int32_t rc = jam_web_urlsp_serialize(safe_cp(packed, packed_len), packed_len, buf, cap, &slen, 1);
    if (rc == WEB_RC_BUF_TOO_SMALL) {
        cap = (size_t)slen;
        buf = (uint8_t *)js_malloc(ctx, cap > 0 ? cap : 1);
        if (!buf) {
            js_free(ctx, packed);
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        rc = jam_web_urlsp_serialize(safe_cp(packed, packed_len), packed_len, safe_mp(buf, cap), cap, &slen, 1);
    }
    js_free(ctx, packed);
    if (rc != WEB_RC_OK) {
        if (buf != stack) js_free(ctx, buf);
        return false;
    }
    if (slen > 0) {
        uint8_t *res = (uint8_t *)js_malloc(ctx, (size_t)slen);
        if (!res) {
            if (buf != stack) js_free(ctx, buf);
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        memcpy(res, buf, (size_t)slen);
        *out_buf = res;
        *out_len = (size_t)slen;
    }
    if (buf != stack) js_free(ctx, buf);
    return true;
}

static void apply_url_setter_bytes(JSContext *ctx, JSValueConst url_obj, uint32_t field_id, const uint8_t *val, size_t val_len, bool from_sp);

static bool sync_usp_to_url(JSContext *ctx, const JSPairList *pl) {
    if (!JS_IsObject(pl->url_obj)) return true;
    uint8_t *ser = NULL;
    size_t ser_len = 0;
    if (!serialize_usp(ctx, pl, &ser, &ser_len)) return false;
    if (ser_len > 0) {
        if (ser_len == SIZE_MAX) {
            js_free(ctx, ser);
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        uint8_t *q = (uint8_t *)js_malloc(ctx, ser_len + 1);
        if (!q) {
            js_free(ctx, ser);
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        q[0] = '?';
        memcpy(q + 1, ser, ser_len);
        apply_url_setter_bytes(ctx, pl->url_obj, URL_SET_SEARCH, q, ser_len + 1, true);
        js_free(ctx, q);
        js_free(ctx, ser);
    } else {
        apply_url_setter_bytes(ctx, pl->url_obj, URL_SET_SEARCH, NULL, 0, true);
    }
    return !JS_HasException(ctx);
}

static void iterator_close_on_err(JSContext *ctx, JSValueConst iter) {
    bool had_exc = JS_HasException(ctx);
    JSValue saved = had_exc ? JS_GetException(ctx) : JS_UNDEFINED;
    JSValue ret_fn = JS_GetPropertyStr(ctx, iter, "return");
    if (JS_IsException(ret_fn)) {
        if (had_exc) {
            JS_FreeValue(ctx, JS_GetException(ctx));
            JS_Throw(ctx, saved);
        }
        return;
    }
    if (JS_IsFunction(ctx, ret_fn)) {
        JSValue r = JS_Call(ctx, ret_fn, iter, 0, NULL);
        if (JS_IsException(r)) {
            if (had_exc) {
                JS_FreeValue(ctx, JS_GetException(ctx));
                JS_Throw(ctx, saved);
            }
            JS_FreeValue(ctx, ret_fn);
            return;
        }
        if (!had_exc && !is_obj_or_fn(ctx, r)) {
            JS_FreeValue(ctx, r);
            JS_FreeValue(ctx, ret_fn);
            JS_ThrowTypeError(ctx, "Iterator result is not an object");
            return;
        }
        JS_FreeValue(ctx, r);
    }
    JS_FreeValue(ctx, ret_fn);
    if (had_exc) JS_Throw(ctx, saved);
}

/* ---- URLSearchParams (WHATWG URL §6.1) ---- */

static JSValue new_usp_object(JSContext *ctx, JSValueConst proto) {
    const JamWebClasses *cls = get_cls(ctx);
    JSValue obj = JS_NewObjectProtoClass(ctx, proto, cls->url_search_params);
    if (JS_IsException(obj)) return JS_EXCEPTION;
    JSPairList *pl = (JSPairList *)js_mallocz(ctx, sizeof(*pl));
    if (!pl) {
        JS_FreeValue(ctx, obj);
        return JS_ThrowOutOfMemory(ctx);
    }
    pl->url_obj = JS_UNDEFINED;
    JS_SetOpaque(obj, pl);
    return obj;
}

static JSValue usp_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    JamWebCtx *wc = get_web_ctx(ctx);
    if (!wc) return JS_ThrowInternalError(ctx, "web context missing");
    JSValue proto = resolve_subclass_proto(ctx, new_target, GID_URL_SEARCH_PARAMS);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    JSValue obj = new_usp_object(ctx, proto);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) return JS_EXCEPTION;
    JSPairList *pl = (JSPairList *)JS_GetOpaque(obj, get_cls(ctx)->url_search_params);

    if (argc >= 1 && !JS_IsUndefined(argv[0])) {
        if (JS_IsString(argv[0])) {
            uint8_t *raw = NULL;
            size_t raw_len = 0;
            if (!str_to_usv(ctx, argv[0], &raw, &raw_len, NULL, NULL)) {
                JS_FreeValue(ctx, obj);
                return JS_EXCEPTION;
            }
            bool ok = load_usp_from_bytes(ctx, raw, raw_len, pl);
            js_free(ctx, raw);
            if (!ok) {
                JS_FreeValue(ctx, obj);
                return JS_EXCEPTION;
            }
        } else if (is_obj_or_fn(ctx, argv[0])) {
            JSAtom iter_atom = JS_ValueToAtom(ctx, wc->sym_iter);
            JSValue iter_fn = iter_atom != JS_ATOM_NULL ? JS_GetProperty(ctx, argv[0], iter_atom) : JS_EXCEPTION;
            if (JS_IsException(iter_fn)) {
                if (iter_atom != JS_ATOM_NULL) JS_FreeAtom(ctx, iter_atom);
                JS_FreeValue(ctx, obj);
                return JS_EXCEPTION;
            }
            if (JS_IsFunction(ctx, iter_fn)) {
                JSValue iter = JS_Call(ctx, iter_fn, argv[0], 0, NULL);
                JS_FreeValue(ctx, iter_fn);
                if (JS_IsException(iter)) {
                    JS_FreeAtom(ctx, iter_atom);
                    JS_FreeValue(ctx, obj);
                    return JS_EXCEPTION;
                }
                if (!is_obj_or_fn(ctx, iter)) {
                    JS_FreeValue(ctx, iter);
                    JS_FreeAtom(ctx, iter_atom);
                    JS_FreeValue(ctx, obj);
                    return JS_ThrowTypeError(ctx, "Iterator result is not an object");
                }
                JSValue next_fn = JS_GetPropertyStr(ctx, iter, "next");
                if (JS_IsException(next_fn)) {
                    JS_FreeValue(ctx, iter);
                    JS_FreeAtom(ctx, iter_atom);
                    JS_FreeValue(ctx, obj);
                    return JS_EXCEPTION;
                }
                for (;;) {
                    JSValue step = JS_Call(ctx, next_fn, iter, 0, NULL);
                    if (JS_IsException(step)) goto iter_fail;
                    if (!is_obj_or_fn(ctx, step)) {
                        JS_FreeValue(ctx, step);
                        JS_ThrowTypeError(ctx, "Iterator result is not an object");
                        goto iter_fail;
                    }
                    JSValue dv = JS_GetPropertyStr(ctx, step, "done");
                    if (JS_IsException(dv)) { JS_FreeValue(ctx, step); goto iter_fail; }
                    int done = JS_ToBool(ctx, dv);
                    JS_FreeValue(ctx, dv);
                    if (done < 0) { JS_FreeValue(ctx, step); goto iter_fail; }
                    if (done) { JS_FreeValue(ctx, step); break; }

                    JSValue item = JS_GetPropertyStr(ctx, step, "value");
                    JS_FreeValue(ctx, step);
                    if (JS_IsException(item)) goto iter_fail;
                    if (!is_obj_or_fn(ctx, item)) {
                        JS_FreeValue(ctx, item);
                        iterator_close_on_err(ctx, iter);
                        if (!JS_HasException(ctx)) JS_ThrowTypeError(ctx, "Failed to construct URLSearchParams: sequence element is not iterable");
                        goto iter_fail;
                    }
                    JSValue i_fn = JS_GetProperty(ctx, item, iter_atom);
                    if (JS_IsException(i_fn)) { JS_FreeValue(ctx, item); goto iter_fail; }
                    if (!JS_IsFunction(ctx, i_fn)) {
                        JS_FreeValue(ctx, i_fn);
                        JS_FreeValue(ctx, item);
                        iterator_close_on_err(ctx, iter);
                        if (!JS_HasException(ctx)) JS_ThrowTypeError(ctx, "Failed to construct URLSearchParams: sequence element is not iterable");
                        goto iter_fail;
                    }
                    JSValue i_it = JS_Call(ctx, i_fn, item, 0, NULL);
                    JS_FreeValue(ctx, i_fn);
                    JS_FreeValue(ctx, item);
                    if (JS_IsException(i_it)) goto iter_fail;
                    if (!is_obj_or_fn(ctx, i_it)) {
                        JS_FreeValue(ctx, i_it);
                        iterator_close_on_err(ctx, iter);
                        if (!JS_HasException(ctx)) JS_ThrowTypeError(ctx, "Iterator result is not an object");
                        goto iter_fail;
                    }
                    JSValue n2 = JS_GetPropertyStr(ctx, i_it, "next");
                    if (JS_IsException(n2)) { JS_FreeValue(ctx, i_it); goto iter_fail; }
                    JSValue e0 = JS_UNDEFINED, e1 = JS_UNDEFINED;
                    int cnt = 0;
                    for (;;) {
                        JSValue s2 = JS_Call(ctx, n2, i_it, 0, NULL);
                        if (JS_IsException(s2)) {
                            JS_FreeValue(ctx, e0); JS_FreeValue(ctx, e1);
                            JS_FreeValue(ctx, n2); JS_FreeValue(ctx, i_it);
                            goto iter_fail;
                        }
                        if (!is_obj_or_fn(ctx, s2)) {
                            JS_FreeValue(ctx, s2);
                            JS_FreeValue(ctx, e0); JS_FreeValue(ctx, e1);
                            JS_FreeValue(ctx, n2); JS_FreeValue(ctx, i_it);
                            iterator_close_on_err(ctx, iter);
                            if (!JS_HasException(ctx)) JS_ThrowTypeError(ctx, "Iterator result is not an object");
                            goto iter_fail;
                        }
                        JSValue d2 = JS_GetPropertyStr(ctx, s2, "done");
                        if (JS_IsException(d2)) {
                            JS_FreeValue(ctx, s2);
                            JS_FreeValue(ctx, e0); JS_FreeValue(ctx, e1);
                            JS_FreeValue(ctx, n2); JS_FreeValue(ctx, i_it);
                            goto iter_fail;
                        }
                        int is_d2 = JS_ToBool(ctx, d2);
                        JS_FreeValue(ctx, d2);
                        if (is_d2 < 0) {
                            JS_FreeValue(ctx, s2);
                            JS_FreeValue(ctx, e0); JS_FreeValue(ctx, e1);
                            JS_FreeValue(ctx, n2); JS_FreeValue(ctx, i_it);
                            goto iter_fail;
                        }
                        if (is_d2) { JS_FreeValue(ctx, s2); break; }
                        JSValue v2 = JS_GetPropertyStr(ctx, s2, "value");
                        JS_FreeValue(ctx, s2);
                        if (JS_IsException(v2)) {
                            JS_FreeValue(ctx, e0); JS_FreeValue(ctx, e1);
                            JS_FreeValue(ctx, n2); JS_FreeValue(ctx, i_it);
                            goto iter_fail;
                        }
                        if (cnt == 0) e0 = v2;
                        else if (cnt == 1) e1 = v2;
                        else JS_FreeValue(ctx, v2);
                        cnt++;
                        if (cnt > 2) {
                            iterator_close_on_err(ctx, i_it);
                            break;
                        }
                    }
                    JS_FreeValue(ctx, n2);
                    JS_FreeValue(ctx, i_it);
                    if (cnt != 2) {
                        JS_FreeValue(ctx, e0); JS_FreeValue(ctx, e1);
                        iterator_close_on_err(ctx, iter);
                        if (!JS_HasException(ctx)) JS_ThrowTypeError(ctx, "Failed to construct URLSearchParams: sequence tuple must have length 2");
                        goto iter_fail;
                    }
                    uint8_t *kb = NULL, *vb = NULL;
                    size_t kl = 0, vl = 0;
                    JSValue ks = JS_UNDEFINED, vs = JS_UNDEFINED;
                    bool okk = str_to_usv(ctx, e0, &kb, &kl, NULL, &ks);
                    JS_FreeValue(ctx, e0);
                    js_free(ctx, kb);
                    bool okv = okk && str_to_usv(ctx, e1, &vb, &vl, NULL, &vs);
                    JS_FreeValue(ctx, e1);
                    js_free(ctx, vb);
                    if (!okv || !pair_list_push(ctx, pl, ks, vs)) {
                        if (okk && !okv) JS_FreeValue(ctx, ks);
                        goto iter_fail;
                    }
                }
                JS_FreeValue(ctx, next_fn);
                JS_FreeValue(ctx, iter);
                JS_FreeAtom(ctx, iter_atom);
                return obj;
            iter_fail:
                JS_FreeValue(ctx, next_fn);
                JS_FreeValue(ctx, iter);
                JS_FreeAtom(ctx, iter_atom);
                JS_FreeValue(ctx, obj);
                return JS_EXCEPTION;
            }
            JS_FreeAtom(ctx, iter_atom);
            if (!JS_IsUndefined(iter_fn) && !JS_IsNull(iter_fn)) {
                JS_FreeValue(ctx, iter_fn);
                JS_FreeValue(ctx, obj);
                return JS_ThrowTypeError(ctx, "Failed to construct URLSearchParams: object is not iterable");
            }
            JS_FreeValue(ctx, iter_fn);

            /* Record<USVString, USVString>: own enumerable string keys; deduplicate on surrogate collision. */
            JSPropertyEnum *tab = NULL;
            uint32_t klen = 0;
            if (JS_GetOwnPropertyNames(ctx, &tab, &klen, argv[0], JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0) {
                JS_FreeValue(ctx, obj);
                return JS_EXCEPTION;
            }
            bool any_sur = false;
            for (uint32_t i = 0; i < klen; i++) {
                JSValue kv = JS_AtomToString(ctx, tab[i].atom);
                if (JS_IsException(kv)) {
                    JS_FreePropertyEnum(ctx, tab, klen);
                    JS_FreeValue(ctx, obj);
                    return JS_EXCEPTION;
                }
                JSValue vv = JS_GetProperty(ctx, argv[0], tab[i].atom);
                if (JS_IsException(vv)) {
                    JS_FreeValue(ctx, kv);
                    JS_FreePropertyEnum(ctx, tab, klen);
                    JS_FreeValue(ctx, obj);
                    return JS_EXCEPTION;
                }
                uint8_t *kb = NULL, *vb = NULL;
                size_t kl = 0, vl = 0;
                bool rep = false;
                JSValue ks = JS_UNDEFINED, vs = JS_UNDEFINED;
                bool ok = str_to_usv(ctx, kv, &kb, &kl, &rep, &ks) &&
                          str_to_usv(ctx, vv, &vb, &vl, NULL, &vs);
                JS_FreeValue(ctx, kv);
                JS_FreeValue(ctx, vv);
                js_free(ctx, kb);
                js_free(ctx, vb);
                if (!ok) {
                    JS_FreeValue(ctx, ks);
                    JS_FreeValue(ctx, vs);
                    JS_FreePropertyEnum(ctx, tab, klen);
                    JS_FreeValue(ctx, obj);
                    return JS_EXCEPTION;
                }
                if (rep) any_sur = true;
                bool replaced = false;
                if (any_sur) {
                    for (size_t j = 0; j < pl->len; j++) {
                        if (js_str_eq(ctx, pl->pairs[j].key, ks)) {
                            JS_FreeValue(ctx, pl->pairs[j].val);
                            pl->pairs[j].val = vs;
                            JS_FreeValue(ctx, ks);
                            replaced = true;
                            break;
                        }
                    }
                }
                if (!replaced && !pair_list_push(ctx, pl, ks, vs)) {
                    JS_FreePropertyEnum(ctx, tab, klen);
                    JS_FreeValue(ctx, obj);
                    return JS_EXCEPTION;
                }
            }
            JS_FreePropertyEnum(ctx, tab, klen);
        } else {
            uint8_t *raw = NULL;
            size_t raw_len = 0;
            if (!str_to_usv(ctx, argv[0], &raw, &raw_len, NULL, NULL)) {
                JS_FreeValue(ctx, obj);
                return JS_EXCEPTION;
            }
            bool ok = load_usp_from_bytes(ctx, raw, raw_len, pl);
            js_free(ctx, raw);
            if (!ok) {
                JS_FreeValue(ctx, obj);
                return JS_EXCEPTION;
            }
        }
    }
    return obj;
}

static JSValue usp_get_size(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = get_cls(ctx);
    JSPairList *pl = cls ? (JSPairList *)JS_GetOpaque2(ctx, this_val, cls->url_search_params) : NULL;
    return pl ? JS_NewUint32(ctx, (uint32_t)pl->len) : JS_EXCEPTION;
}

static bool coerce_pair_str(JSContext *ctx, JSValueConst v, bool is_usv, JSValue *out) {
    if (!is_usv) {
        JSValue s = JS_ToString(ctx, v);
        if (JS_IsException(s)) return false;
        *out = s;
        return true;
    }
    uint8_t *tmp = NULL;
    size_t len = 0;
    bool ok = str_to_usv(ctx, v, &tmp, &len, NULL, out);
    js_free(ctx, tmp);
    return ok;
}

static JSValue pair_op_append(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, JSClassID cid, bool is_usv, bool sync_url) {
    JSPairList *pl = (JSPairList *)JS_GetOpaque2(ctx, this_val, cid);
    if (!pl || !require_args(ctx, argc, 2, "")) return JS_EXCEPTION;
    JSValue ks = JS_UNDEFINED, vs = JS_UNDEFINED;
    if (!coerce_pair_str(ctx, argv[0], is_usv, &ks)) return JS_EXCEPTION;
    if (!coerce_pair_str(ctx, argv[1], is_usv, &vs)) { JS_FreeValue(ctx, ks); return JS_EXCEPTION; }
    if (!pair_list_push(ctx, pl, ks, vs)) return JS_EXCEPTION;
    return (!sync_url || sync_usp_to_url(ctx, pl)) ? JS_UNDEFINED : JS_EXCEPTION;
}

static JSValue pair_op_delete(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, JSClassID cid, bool is_usv, bool allow_val, bool sync_url) {
    JSPairList *pl = (JSPairList *)JS_GetOpaque2(ctx, this_val, cid);
    if (!pl || !require_args(ctx, argc, 1, "")) return JS_EXCEPTION;
    JSValue ks = JS_UNDEFINED, vs = JS_UNDEFINED;
    bool has_v = allow_val && argc >= 2 && !JS_IsUndefined(argv[1]);
    if (!coerce_pair_str(ctx, argv[0], is_usv, &ks)) return JS_EXCEPTION;
    if (has_v && !coerce_pair_str(ctx, argv[1], is_usv, &vs)) { JS_FreeValue(ctx, ks); return JS_EXCEPTION; }
    size_t w = 0;
    for (size_t i = 0; i < pl->len; i++) {
        if (js_str_eq(ctx, pl->pairs[i].key, ks) && (!has_v || js_str_eq(ctx, pl->pairs[i].val, vs))) {
            JS_FreeValue(ctx, pl->pairs[i].key);
            JS_FreeValue(ctx, pl->pairs[i].val);
        } else {
            pl->pairs[w++] = pl->pairs[i];
        }
    }
    pl->len = w;
    JS_FreeValue(ctx, ks);
    JS_FreeValue(ctx, vs);
    return (!sync_url || sync_usp_to_url(ctx, pl)) ? JS_UNDEFINED : JS_EXCEPTION;
}

static JSValue pair_op_get(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, JSClassID cid, bool is_usv) {
    JSPairList *pl = (JSPairList *)JS_GetOpaque2(ctx, this_val, cid);
    if (!pl || !require_args(ctx, argc, 1, "")) return JS_EXCEPTION;
    JSValue ks = JS_UNDEFINED;
    if (!coerce_pair_str(ctx, argv[0], is_usv, &ks)) return JS_EXCEPTION;
    JSValue ret = JS_NULL;
    for (size_t i = 0; i < pl->len; i++) {
        if (js_str_eq(ctx, pl->pairs[i].key, ks)) {
            ret = JS_DupValue(ctx, pl->pairs[i].val);
            break;
        }
    }
    JS_FreeValue(ctx, ks);
    return ret;
}

static JSValue pair_op_get_all(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, JSClassID cid, bool is_usv) {
    JSPairList *pl = (JSPairList *)JS_GetOpaque2(ctx, this_val, cid);
    if (!pl || !require_args(ctx, argc, 1, "")) return JS_EXCEPTION;
    JSValue ks = JS_UNDEFINED;
    if (!coerce_pair_str(ctx, argv[0], is_usv, &ks)) return JS_EXCEPTION;
    JSValue arr = JS_NewArray(ctx);
    if (JS_IsException(arr)) { JS_FreeValue(ctx, ks); return JS_EXCEPTION; }
    uint32_t idx = 0;
    for (size_t i = 0; i < pl->len; i++) {
        if (js_str_eq(ctx, pl->pairs[i].key, ks)) {
            if (JS_DefinePropertyValueUint32(ctx, arr, idx++, JS_DupValue(ctx, pl->pairs[i].val), JS_PROP_C_W_E) < 0) {
                JS_FreeValue(ctx, arr);
                JS_FreeValue(ctx, ks);
                return JS_EXCEPTION;
            }
        }
    }
    JS_FreeValue(ctx, ks);
    return arr;
}

static JSValue pair_op_has(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, JSClassID cid, bool is_usv, bool allow_val) {
    JSPairList *pl = (JSPairList *)JS_GetOpaque2(ctx, this_val, cid);
    if (!pl || !require_args(ctx, argc, 1, "")) return JS_EXCEPTION;
    JSValue ks = JS_UNDEFINED, vs = JS_UNDEFINED;
    bool has_v = allow_val && argc >= 2 && !JS_IsUndefined(argv[1]);
    if (!coerce_pair_str(ctx, argv[0], is_usv, &ks)) return JS_EXCEPTION;
    if (has_v && !coerce_pair_str(ctx, argv[1], is_usv, &vs)) { JS_FreeValue(ctx, ks); return JS_EXCEPTION; }
    bool found = false;
    for (size_t i = 0; i < pl->len; i++) {
        if (js_str_eq(ctx, pl->pairs[i].key, ks) && (!has_v || js_str_eq(ctx, pl->pairs[i].val, vs))) {
            found = true;
            break;
        }
    }
    JS_FreeValue(ctx, ks);
    JS_FreeValue(ctx, vs);
    return JS_NewBool(ctx, found);
}

static JSValue pair_op_set(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, JSClassID cid, bool is_usv, bool sync_url) {
    JSPairList *pl = (JSPairList *)JS_GetOpaque2(ctx, this_val, cid);
    if (!pl || !require_args(ctx, argc, 2, "")) return JS_EXCEPTION;
    JSValue ks = JS_UNDEFINED, vs = JS_UNDEFINED;
    if (!coerce_pair_str(ctx, argv[0], is_usv, &ks)) return JS_EXCEPTION;
    if (!coerce_pair_str(ctx, argv[1], is_usv, &vs)) { JS_FreeValue(ctx, ks); return JS_EXCEPTION; }
    bool found = false;
    size_t w = 0;
    for (size_t i = 0; i < pl->len; i++) {
        if (js_str_eq(ctx, pl->pairs[i].key, ks)) {
            if (!found) {
                JS_FreeValue(ctx, pl->pairs[i].val);
                pl->pairs[i].val = JS_DupValue(ctx, vs);
                pl->pairs[w++] = pl->pairs[i];
                found = true;
            } else {
                JS_FreeValue(ctx, pl->pairs[i].key);
                JS_FreeValue(ctx, pl->pairs[i].val);
            }
        } else {
            pl->pairs[w++] = pl->pairs[i];
        }
    }
    pl->len = w;
    if (!found) {
        if (!pair_list_push(ctx, pl, ks, vs)) return JS_EXCEPTION;
    } else {
        JS_FreeValue(ctx, ks);
        JS_FreeValue(ctx, vs);
    }
    return (!sync_url || sync_usp_to_url(ctx, pl)) ? JS_UNDEFINED : JS_EXCEPTION;
}

static JSValue usp_append(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = get_cls(ctx);
    return cls ? pair_op_append(ctx, this_val, argc, argv, cls->url_search_params, true, true) : JS_EXCEPTION;
}
static JSValue usp_delete(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = get_cls(ctx);
    return cls ? pair_op_delete(ctx, this_val, argc, argv, cls->url_search_params, true, true, true) : JS_EXCEPTION;
}
static JSValue usp_get(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = get_cls(ctx);
    return cls ? pair_op_get(ctx, this_val, argc, argv, cls->url_search_params, true) : JS_EXCEPTION;
}
static JSValue usp_get_all(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = get_cls(ctx);
    return cls ? pair_op_get_all(ctx, this_val, argc, argv, cls->url_search_params, true) : JS_EXCEPTION;
}
static JSValue usp_has(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = get_cls(ctx);
    return cls ? pair_op_has(ctx, this_val, argc, argv, cls->url_search_params, true, true) : JS_EXCEPTION;
}
static JSValue usp_set(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = get_cls(ctx);
    return cls ? pair_op_set(ctx, this_val, argc, argv, cls->url_search_params, true, true) : JS_EXCEPTION;
}

static JSValue usp_sort(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = get_cls(ctx);
    JSPairList *pl = cls ? (JSPairList *)JS_GetOpaque2(ctx, this_val, cls->url_search_params) : NULL;
    if (!pl) return JS_EXCEPTION;
    uint8_t *packed = NULL;
    size_t packed_len = 0;
    if (!pack_pairs(ctx, pl, &packed, &packed_len)) return JS_EXCEPTION;

    uint8_t stack[256];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t out_len = 0;
    int32_t rc = jam_web_urlsp_sort(safe_cp(packed, packed_len), packed_len, buf, cap, &out_len, 1);
    if (rc == WEB_RC_BUF_TOO_SMALL) {
        cap = (size_t)out_len;
        buf = (uint8_t *)js_malloc(ctx, cap > 0 ? cap : 1);
        if (!buf) {
            js_free(ctx, packed);
            return JS_ThrowOutOfMemory(ctx);
        }
        rc = jam_web_urlsp_sort(safe_cp(packed, packed_len), packed_len, safe_mp(buf, cap), cap, &out_len, 1);
    }
    js_free(ctx, packed);
    if (rc != WEB_RC_OK) {
        if (buf != stack) js_free(ctx, buf);
        return JS_ThrowInternalError(ctx, "URLSearchParams.sort failed");
    }
    JSPairList tmp = { 0 };
    tmp.url_obj = JS_UNDEFINED;
    if (!unpack_pairs_into(ctx, buf, (size_t)out_len, &tmp)) {
        pair_list_clear(ctx, &tmp);
        if (buf != stack) js_free(ctx, buf);
        return JS_EXCEPTION;
    }
    if (buf != stack) js_free(ctx, buf);
    pair_list_clear(ctx, pl);
    pl->pairs = tmp.pairs;
    pl->len = tmp.len;
    pl->cap = tmp.cap;
    return sync_usp_to_url(ctx, pl) ? JS_UNDEFINED : JS_EXCEPTION;
}

static JSValue usp_to_string(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = get_cls(ctx);
    JSPairList *pl = cls ? (JSPairList *)JS_GetOpaque2(ctx, this_val, cls->url_search_params) : NULL;
    if (!pl) return JS_EXCEPTION;
    uint8_t *ser = NULL;
    size_t ser_len = 0;
    if (!serialize_usp(ctx, pl, &ser, &ser_len)) return JS_EXCEPTION;
    JSValue ret = JS_NewStringLen(ctx, ser_len > 0 ? (const char *)ser : "", ser_len);
    js_free(ctx, ser);
    return ret;
}

static JSValue usp_iter_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = get_cls(ctx);
    if (!cls || !JS_GetOpaque2(ctx, this_val, cls->url_search_params)) return JS_EXCEPTION;
    return make_pair_iter(ctx, this_val, magic, 0);
}

static JSValue pair_list_for_each(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, JSClassID cid) {
    JSPairList *pl = (JSPairList *)JS_GetOpaque2(ctx, this_val, cid);
    if (!pl) return JS_EXCEPTION;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
        return JS_ThrowTypeError(ctx, "callback must be a function");
    }
    JSValueConst this_arg = argc >= 2 ? argv[1] : JS_UNDEFINED;
    for (size_t i = 0; i < pl->len; i++) {
        JSValue args[3] = {
            JS_DupValue(ctx, pl->pairs[i].val),
            JS_DupValue(ctx, pl->pairs[i].key),
            JS_DupValue(ctx, this_val),
        };
        JSValue r = JS_Call(ctx, argv[0], this_arg, 3, args);
        JS_FreeValue(ctx, args[0]);
        JS_FreeValue(ctx, args[1]);
        JS_FreeValue(ctx, args[2]);
        if (JS_IsException(r)) return JS_EXCEPTION;
        JS_FreeValue(ctx, r);
    }
    return JS_UNDEFINED;
}

static JSValue usp_for_each(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = get_cls(ctx);
    return cls ? pair_list_for_each(ctx, this_val, argc, argv, cls->url_search_params) : JS_EXCEPTION;
}

static const JSCFunctionListEntry kUspProto[] = {
    JS_CGETSET_DEF2("size", usp_get_size, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CFUNC_DEF2("append", 2, usp_append, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("delete", 1, usp_delete, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("get", 1, usp_get, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("getAll", 1, usp_get_all, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("has", 1, usp_has, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("set", 2, usp_set, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("sort", 0, usp_sort, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("toString", 0, usp_to_string, JS_PROP_C_W_E),
    { "entries", JS_PROP_C_W_E, JS_DEF_CFUNC, 0, { .func = { 0, JS_CFUNC_generic_magic, { .generic_magic = usp_iter_fn } } } },
    { "keys",    JS_PROP_C_W_E, JS_DEF_CFUNC, 1, { .func = { 0, JS_CFUNC_generic_magic, { .generic_magic = usp_iter_fn } } } },
    { "values",  JS_PROP_C_W_E, JS_DEF_CFUNC, 2, { .func = { 0, JS_CFUNC_generic_magic, { .generic_magic = usp_iter_fn } } } },
    JS_CFUNC_DEF2("forEach", 1, usp_for_each, JS_PROP_C_W_E),
    JS_ALIAS_DEF("[Symbol.iterator]", "entries"),
    JS_PROP_STRING_DEF("[Symbol.toStringTag]", "URLSearchParams", JS_PROP_CONFIGURABLE),
};

static JSValue build_url_search_params(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    return build_class_ctor(ctx, "URLSearchParams", 0, usp_ctor, JS_UNDEFINED, JS_UNDEFINED,
                            kUspProto, sizeof(kUspProto) / sizeof(kUspProto[0]), NULL, 0);
}

/* ---- URL (WHATWG URL §6) ---- */

static bool unpack_url_fields(JSContext *ctx, const uint8_t *buf, size_t len, JSValue out_fields[URL_FLD_COUNT]) {
    for (int i = 0; i < URL_FLD_COUNT; i++) out_fields[i] = JS_UNDEFINED;
    size_t pos = 0;
    for (int i = 0; i < URL_FLD_COUNT; i++) {
        if (pos > len || len - pos < 4) goto fail;
        uint32_t sl = read_u32_le(buf + pos); pos += 4;
        if (sl > len - pos) goto fail;
        JSValue s = JS_NewStringLen(ctx, sl > 0 ? (const char *)(buf + pos) : "", sl);
        pos += sl;
        if (JS_IsException(s)) goto fail;
        out_fields[i] = s;
    }
    return true;
fail:
    for (int i = 0; i < URL_FLD_COUNT; i++) {
        JS_FreeValue(ctx, out_fields[i]);
        out_fields[i] = JS_UNDEFINED;
    }
    return false;
}

static JSValue new_url_from_packed(JSContext *ctx, JSValueConst new_target, const uint8_t *buf, size_t len) {
    const JamWebClasses *cls = get_cls(ctx);
    JSValue url_proto = resolve_subclass_proto(ctx, new_target, GID_URL);
    if (JS_IsException(url_proto)) return JS_EXCEPTION;
    JSValue obj = JS_NewObjectProtoClass(ctx, url_proto, cls->url);
    JS_FreeValue(ctx, url_proto);
    if (JS_IsException(obj)) return JS_EXCEPTION;
    JSUrl *u = (JSUrl *)js_mallocz(ctx, sizeof(*u));
    if (!u) {
        JS_FreeValue(ctx, obj);
        return JS_ThrowOutOfMemory(ctx);
    }
    for (int i = 0; i < URL_FLD_COUNT; i++) u->fields[i] = JS_UNDEFINED;
    u->search_params = JS_UNDEFINED;
    if (!unpack_url_fields(ctx, buf, len, u->fields)) {
        js_free(ctx, u);
        JS_FreeValue(ctx, obj);
        return JS_EXCEPTION;
    }
    JS_SetOpaque(obj, u);
    return obj;
}

static void apply_url_setter_bytes(JSContext *ctx, JSValueConst url_obj, uint32_t field_id, const uint8_t *val, size_t val_len, bool from_sp) {
    const JamWebClasses *cls = get_cls(ctx);
    JSUrl *u = cls ? (JSUrl *)JS_GetOpaque(url_obj, cls->url) : NULL;
    if (!u) return;

    size_t hlen = 0;
    const char *hcs = JS_ToCStringLen2(ctx, &hlen, u->fields[URL_FLD_HREF], 0);
    if (!hcs) return;

    uint8_t stack[512];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t out_len = 0;
    int32_t rc = jam_web_url_set(field_id, safe_cp((const uint8_t *)hcs, hlen), hlen, safe_cp(val, val_len), val_len, buf, cap, &out_len, 1);
    if (rc == WEB_RC_BUF_TOO_SMALL) {
        cap = (size_t)out_len;
        buf = (uint8_t *)js_malloc(ctx, cap > 0 ? cap : 1);
        if (!buf) {
            JS_FreeCString(ctx, hcs);
            JS_ThrowOutOfMemory(ctx);
            return;
        }
        rc = jam_web_url_set(field_id, safe_cp((const uint8_t *)hcs, hlen), hlen, safe_cp(val, val_len), val_len, safe_mp(buf, cap), cap, &out_len, 1);
    }
    JS_FreeCString(ctx, hcs);
    if (rc != WEB_RC_OK) {
        if (buf != stack) js_free(ctx, buf);
        if (field_id == URL_SET_HREF) JS_ThrowTypeError(ctx, "Invalid URL");
        return;
    }

    JSValue nf[URL_FLD_COUNT];
    if (!unpack_url_fields(ctx, buf, (size_t)out_len, nf)) {
        if (buf != stack) js_free(ctx, buf);
        return;
    }
    if (buf != stack) js_free(ctx, buf);
    for (int i = 0; i < URL_FLD_COUNT; i++) {
        JS_FreeValue(ctx, u->fields[i]);
        u->fields[i] = nf[i];
    }
    if (!from_sp && (field_id == URL_SET_HREF || field_id == URL_SET_SEARCH) && JS_IsObject(u->search_params)) {
        JSPairList *pl = (JSPairList *)JS_GetOpaque(u->search_params, cls->url_search_params);
        if (pl) {
            size_t slen = 0;
            const char *scs = JS_ToCStringLen2(ctx, &slen, u->fields[URL_FLD_SEARCH], 0);
            if (scs) {
                pair_list_clear(ctx, pl);
                (void)load_usp_from_bytes(ctx, (const uint8_t *)scs, slen, pl);
                JS_FreeCString(ctx, scs);
            }
        }
    }
}

static JSValue url_parse_common(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv, bool throw_on_invalid, const char *prefix) {
    if (!require_args(ctx, argc, 1, prefix)) return JS_EXCEPTION;
    uint8_t *inp = NULL, *base = NULL;
    size_t inp_len = 0, base_len = 0;
    uint32_t has_base = 0;
    if (!str_to_usv(ctx, argv[0], &inp, &inp_len, NULL, NULL)) return JS_EXCEPTION;
    if (argc >= 2 && !JS_IsUndefined(argv[1])) {
        has_base = 1u;
        if (!str_to_usv(ctx, argv[1], &base, &base_len, NULL, NULL)) {
            js_free(ctx, inp);
            return JS_EXCEPTION;
        }
    }
    uint8_t stack[512];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t out_len = 0;
    int32_t rc = jam_web_url_parse(safe_cp(inp, inp_len), inp_len, has_base, safe_cp(base, base_len), base_len, buf, cap, &out_len, 1);
    if (rc == WEB_RC_BUF_TOO_SMALL) {
        cap = (size_t)out_len;
        buf = (uint8_t *)js_malloc(ctx, cap > 0 ? cap : 1);
        if (!buf) {
            js_free(ctx, inp); js_free(ctx, base);
            return JS_ThrowOutOfMemory(ctx);
        }
        rc = jam_web_url_parse(safe_cp(inp, inp_len), inp_len, has_base, safe_cp(base, base_len), base_len, safe_mp(buf, cap), cap, &out_len, 1);
    }
    js_free(ctx, inp);
    js_free(ctx, base);
    if (rc != WEB_RC_OK) {
        if (buf != stack) js_free(ctx, buf);
        return throw_on_invalid ? JS_ThrowTypeError(ctx, "Invalid URL") : JS_NULL;
    }
    JSValue obj = new_url_from_packed(ctx, new_target, buf, (size_t)out_len);
    if (buf != stack) js_free(ctx, buf);
    return obj;
}

static JSValue url_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    return url_parse_common(ctx, new_target, argc, argv, true, "Failed to construct URL");
}

static JSValue url_can_parse(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!require_args(ctx, argc, 1, "")) return JS_EXCEPTION;
    uint8_t *inp = NULL, *base = NULL;
    size_t inp_len = 0, base_len = 0;
    uint32_t has_base = 0;
    if (!str_to_usv(ctx, argv[0], &inp, &inp_len, NULL, NULL)) return JS_EXCEPTION;
    if (argc >= 2 && !JS_IsUndefined(argv[1])) {
        has_base = 1u;
        if (!str_to_usv(ctx, argv[1], &base, &base_len, NULL, NULL)) {
            js_free(ctx, inp);
            return JS_EXCEPTION;
        }
    }
    int32_t ok = jam_web_url_can_parse(safe_cp(inp, inp_len), inp_len, has_base, safe_cp(base, base_len), base_len);
    js_free(ctx, inp);
    js_free(ctx, base);
    return JS_NewBool(ctx, ok != 0);
}

static JSValue url_parse_static(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    return url_parse_common(ctx, JS_UNDEFINED, argc, argv, false, "");
}

/* Cached 0-FFI getters for all 11 URL string fields + toString + toJSON. */
static JSValue url_get_field_m(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = get_cls(ctx);
    JSUrl *u = cls ? (JSUrl *)JS_GetOpaque2(ctx, this_val, cls->url) : NULL;
    return u ? JS_DupValue(ctx, u->fields[magic]) : JS_EXCEPTION;
}

static JSValue url_get_origin(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = get_cls(ctx);
    JSUrl *u = cls ? (JSUrl *)JS_GetOpaque2(ctx, this_val, cls->url) : NULL;
    return u ? JS_DupValue(ctx, u->fields[URL_FLD_ORIGIN]) : JS_EXCEPTION;
}

static JSValue url_get_sp(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = get_cls(ctx);
    JSUrl *u = cls ? (JSUrl *)JS_GetOpaque2(ctx, this_val, cls->url) : NULL;
    if (!u) return JS_EXCEPTION;
    if (!JS_IsUndefined(u->search_params)) {
        return JS_DupValue(ctx, u->search_params);
    }
    JSValue usp_proto = get_cached_proto(ctx, GID_URL_SEARCH_PARAMS);
    if (JS_IsException(usp_proto)) return JS_EXCEPTION;
    JSValue sp = new_usp_object(ctx, usp_proto);
    JS_FreeValue(ctx, usp_proto);
    if (JS_IsException(sp)) return JS_EXCEPTION;
    JSPairList *pl = (JSPairList *)JS_GetOpaque(sp, cls->url_search_params);
    size_t slen = 0;
    const char *scs = JS_ToCStringLen2(ctx, &slen, u->fields[URL_FLD_SEARCH], 0);
    if (!scs) {
        JS_FreeValue(ctx, sp);
        return JS_EXCEPTION;
    }
    bool ok = load_usp_from_bytes(ctx, (const uint8_t *)scs, slen, pl);
    JS_FreeCString(ctx, scs);
    if (!ok) {
        JS_FreeValue(ctx, sp);
        return JS_EXCEPTION;
    }
    pl->url_obj = JS_DupValue(ctx, this_val);
    u->search_params = JS_DupValue(ctx, sp);
    return sp;
}

/* Uses JS_CFUNC_generic_magic so 0-arg setter calls throw TypeError (WebIDL). */
static JSValue url_set_field_m(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    const JamWebClasses *cls = get_cls(ctx);
    if (!cls || !JS_GetOpaque2(ctx, this_val, cls->url)) return JS_EXCEPTION;
    if (!require_args(ctx, argc, 1, "")) return JS_EXCEPTION;
    uint8_t *val = NULL;
    size_t val_len = 0;
    if (!str_to_usv(ctx, argv[0], &val, &val_len, NULL, NULL)) return JS_EXCEPTION;
    apply_url_setter_bytes(ctx, this_val, (uint32_t)magic, val, val_len, false);
    js_free(ctx, val);
    return JS_HasException(ctx) ? JS_EXCEPTION : JS_UNDEFINED;
}

static const JSCFunctionListEntry kUrlProto[] = {
    JS_CGETSET_DEF2("origin", url_get_origin, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF2("searchParams", url_get_sp, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    { "toString", JS_PROP_C_W_E, JS_DEF_CFUNC, URL_FLD_HREF, { .func = { 0, JS_CFUNC_generic_magic, { .generic_magic = url_get_field_m } } } },
    { "toJSON",   JS_PROP_C_W_E, JS_DEF_CFUNC, URL_FLD_HREF, { .func = { 0, JS_CFUNC_generic_magic, { .generic_magic = url_get_field_m } } } },
    JS_PROP_STRING_DEF("[Symbol.toStringTag]", "URL", JS_PROP_CONFIGURABLE),
};

static const JSCFunctionListEntry kUrlCtor[] = {
    JS_CFUNC_DEF("canParse", 1, url_can_parse),
    JS_CFUNC_DEF("parse", 1, url_parse_static),
};

typedef struct UrlRwProp {
    const char *name;
    int get_idx;
    int set_id;
} UrlRwProp;

static const UrlRwProp kUrlRwProps[] = {
    { "href",     URL_FLD_HREF,     (int)URL_SET_HREF },
    { "protocol", URL_FLD_PROTOCOL, (int)URL_SET_PROTOCOL },
    { "username", URL_FLD_USERNAME, (int)URL_SET_USERNAME },
    { "password", URL_FLD_PASSWORD, (int)URL_SET_PASSWORD },
    { "host",     URL_FLD_HOST,     (int)URL_SET_HOST },
    { "hostname", URL_FLD_HOSTNAME, (int)URL_SET_HOSTNAME },
    { "port",     URL_FLD_PORT,     (int)URL_SET_PORT },
    { "pathname", URL_FLD_PATHNAME, (int)URL_SET_PATHNAME },
    { "search",   URL_FLD_SEARCH,   (int)URL_SET_SEARCH },
    { "hash",     URL_FLD_HASH,     (int)URL_SET_HASH },
};

static JSValue build_url(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    JSValue ctor = JS_NewCFunction2(ctx, url_ctor, "URL", 1, JS_CFUNC_constructor, 0);
    JSValue proto = JS_NewObject(ctx);
    if (JS_IsException(ctor) || JS_IsException(proto)) {
        JS_FreeValue(ctx, ctor);
        JS_FreeValue(ctx, proto);
        return JS_EXCEPTION;
    }
    if (JS_SetConstructor(ctx, ctor, proto) < 0 ||
        JS_SetPropertyFunctionList(ctx, proto, kUrlProto, (int)(sizeof(kUrlProto) / sizeof(kUrlProto[0]))) < 0 ||
        JS_SetPropertyFunctionList(ctx, ctor, kUrlCtor, (int)(sizeof(kUrlCtor) / sizeof(kUrlCtor[0]))) < 0) {
        JS_FreeValue(ctx, ctor);
        JS_FreeValue(ctx, proto);
        return JS_EXCEPTION;
    }
    for (size_t i = 0; i < sizeof(kUrlRwProps) / sizeof(kUrlRwProps[0]); i++) {
        char gname[32], sname[32];
        snprintf(gname, sizeof(gname), "get %s", kUrlRwProps[i].name);
        snprintf(sname, sizeof(sname), "set %s", kUrlRwProps[i].name);
        JSValue g = JS_NewCFunctionMagic(ctx, url_get_field_m, gname, 0, JS_CFUNC_generic_magic, kUrlRwProps[i].get_idx);
        if (JS_IsException(g)) {
            JS_FreeValue(ctx, ctor);
            JS_FreeValue(ctx, proto);
            return JS_EXCEPTION;
        }
        JSValue s = JS_NewCFunctionMagic(ctx, url_set_field_m, sname, 1, JS_CFUNC_generic_magic, kUrlRwProps[i].set_id);
        if (JS_IsException(s)) {
            JS_FreeValue(ctx, g);
            JS_FreeValue(ctx, ctor);
            JS_FreeValue(ctx, proto);
            return JS_EXCEPTION;
        }
        JSAtom at = JS_NewAtom(ctx, kUrlRwProps[i].name);
        if (at == JS_ATOM_NULL) {
            JS_FreeValue(ctx, g);
            JS_FreeValue(ctx, s);
            JS_FreeValue(ctx, ctor);
            JS_FreeValue(ctx, proto);
            return JS_EXCEPTION;
        }
        if (JS_DefinePropertyGetSet(ctx, proto, at, g, s, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE) < 0) {
            JS_FreeAtom(ctx, at);
            JS_FreeValue(ctx, ctor);
            JS_FreeValue(ctx, proto);
            return JS_EXCEPTION;
        }
        JS_FreeAtom(ctx, at);
    }
    JS_FreeValue(ctx, proto);
    return ctor;
}

/* ---- FormData ---- */

static JSValue fd_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = get_cls(ctx);
    JSValue proto = resolve_subclass_proto(ctx, new_target, GID_FORM_DATA);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    JSValue obj = JS_NewObjectProtoClass(ctx, proto, cls->form_data);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) return JS_EXCEPTION;
    JSPairList *pl = (JSPairList *)js_mallocz(ctx, sizeof(*pl));
    if (!pl) {
        JS_FreeValue(ctx, obj);
        return JS_ThrowOutOfMemory(ctx);
    }
    pl->url_obj = JS_UNDEFINED;
    JS_SetOpaque(obj, pl);
    return obj;
}

static JSValue fd_append(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = get_cls(ctx);
    return cls ? pair_op_append(ctx, this_val, argc, argv, cls->form_data, false, false) : JS_EXCEPTION;
}
static JSValue fd_delete(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = get_cls(ctx);
    return cls ? pair_op_delete(ctx, this_val, argc, argv, cls->form_data, false, false, false) : JS_EXCEPTION;
}
static JSValue fd_get(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = get_cls(ctx);
    return cls ? pair_op_get(ctx, this_val, argc, argv, cls->form_data, false) : JS_EXCEPTION;
}
static JSValue fd_get_all(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = get_cls(ctx);
    return cls ? pair_op_get_all(ctx, this_val, argc, argv, cls->form_data, false) : JS_EXCEPTION;
}
static JSValue fd_has(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = get_cls(ctx);
    return cls ? pair_op_has(ctx, this_val, argc, argv, cls->form_data, false, false) : JS_EXCEPTION;
}
static JSValue fd_set_entry(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = get_cls(ctx);
    return cls ? pair_op_set(ctx, this_val, argc, argv, cls->form_data, false, false) : JS_EXCEPTION;
}

static JSValue fd_iter_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = get_cls(ctx);
    if (!cls || !JS_GetOpaque2(ctx, this_val, cls->form_data)) return JS_EXCEPTION;
    return make_pair_iter(ctx, this_val, magic, 1);
}

static JSValue fd_for_each(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = get_cls(ctx);
    return cls ? pair_list_for_each(ctx, this_val, argc, argv, cls->form_data) : JS_EXCEPTION;
}

static const JSCFunctionListEntry kFdProto[] = {
    JS_CFUNC_DEF2("append", 2, fd_append, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("delete", 1, fd_delete, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("get", 1, fd_get, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("getAll", 1, fd_get_all, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("has", 1, fd_has, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("set", 2, fd_set_entry, JS_PROP_C_W_E),
    { "entries", JS_PROP_C_W_E, JS_DEF_CFUNC, 0, { .func = { 0, JS_CFUNC_generic_magic, { .generic_magic = fd_iter_fn } } } },
    { "keys",    JS_PROP_C_W_E, JS_DEF_CFUNC, 1, { .func = { 0, JS_CFUNC_generic_magic, { .generic_magic = fd_iter_fn } } } },
    { "values",  JS_PROP_C_W_E, JS_DEF_CFUNC, 2, { .func = { 0, JS_CFUNC_generic_magic, { .generic_magic = fd_iter_fn } } } },
    JS_CFUNC_DEF2("forEach", 1, fd_for_each, JS_PROP_C_W_E),
    JS_ALIAS_DEF("[Symbol.iterator]", "entries"),
    JS_PROP_STRING_DEF("[Symbol.toStringTag]", "FormData", JS_PROP_CONFIGURABLE),
};

static JSValue build_form_data(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    return build_class_ctor(ctx, "FormData", 0, fd_ctor, JS_UNDEFINED, JS_UNDEFINED,
                            kFdProto, sizeof(kFdProto) / sizeof(kFdProto[0]), NULL, 0);
}

/* ---- Minimal Node Buffer (native Blood codecs, inherits Uint8Array) ---- */

static int parse_buf_enc(JSContext *ctx, JSValueConst v) {
    if (JS_IsUndefined(v) || JS_IsNull(v)) return 0;
    uint8_t *lbl = NULL;
    size_t lbl_len = 0;
    if (!str_to_usv(ctx, v, &lbl, &lbl_len, NULL, NULL)) return -1;
    int32_t id = jam_web_buf_resolve_encoding(safe_cp(lbl, lbl_len), lbl_len);
    if (id < 0) {
        JSValue sv = JS_NewStringLen(ctx, lbl_len > 0 ? (const char *)lbl : "", lbl_len);
        const char *cs = JS_IsException(sv) ? NULL : JS_ToCString(ctx, sv);
        JS_ThrowTypeError(ctx, "Unknown encoding: %s", cs ? cs : "");
        if (cs) JS_FreeCString(ctx, cs);
        JS_FreeValue(ctx, sv);
        js_free(ctx, lbl);
        return -1;
    }
    js_free(ctx, lbl);
    return id;
}

static bool check_buf_size(JSContext *ctx, JSValueConst v, size_t *out_sz) {
    if (!JS_IsNumber(v)) {
        JS_ThrowTypeError(ctx, "The \"size\" argument must be of type number");
        return false;
    }
    double n = 0.0;
    if (JS_ToFloat64(ctx, &n, v) != 0) return false;
    if (!(n >= 0.0 && n <= 2147483647.0)) {
        JS_ThrowRangeError(ctx, "The value of \"size\" is out of range");
        return false;
    }
    *out_sz = (size_t)n;
    return true;
}

static bool clamp_buf_idx(JSContext *ctx, JSValueConst v, size_t def_val, size_t max_len, size_t *out) {
    if (JS_IsUndefined(v)) { *out = def_val; return true; }
    double n = 0.0;
    if (JS_ToFloat64(ctx, &n, v) != 0) return false;
    if (isnan(n)) { *out = def_val; return true; }
    if (n <= 0.0) { *out = 0; return true; }
    if (n >= (double)max_len) { *out = max_len; return true; }
    *out = (size_t)n;
    return true;
}

static size_t buf_subarray_idx(double sr, size_t len) {
    double lf = (double)len;
    if (isnan(sr) || sr <= -lf) return 0;
    if (sr >= lf) return len;
    if (sr <= -1.0) {
        size_t t = (size_t)(-sr);
        return t >= len ? 0 : len - t;
    }
    if (sr < 1.0) return 0;
    return (size_t)sr;
}

static JSValue new_u8_with_proto(JSContext *ctx, const uint8_t *data, size_t len, JSValueConst proto) {
    JSValue u = JS_NewUint8ArrayCopy(ctx, len > 0 && data ? data : (const uint8_t *)"", len);
    if (JS_IsException(u)) return JS_EXCEPTION;
    if (JS_SetPrototype(ctx, u, proto) < 0) {
        JS_FreeValue(ctx, u);
        return JS_EXCEPTION;
    }
    return u;
}

static JSValue new_u8_zero_with_proto(JSContext *ctx, size_t len, JSValueConst proto) {
    JSValue lv = JS_NewInt64(ctx, (int64_t)len);
    JSValue u = JS_NewTypedArray(ctx, 1, &lv, JS_TYPED_ARRAY_UINT8);
    if (JS_IsException(u)) return JS_EXCEPTION;
    if (JS_SetPrototype(ctx, u, proto) < 0) {
        JS_FreeValue(ctx, u);
        return JS_EXCEPTION;
    }
    return u;
}

static JSValue u8_subarray_proto(JSContext *ctx, JSValueConst src, size_t start, size_t end, JSValueConst proto) {
    JSValue ab = JS_UNDEFINED;
    size_t bo = 0, bl = 0;
    if (JS_GetTypedArrayType(src) == JS_TYPED_ARRAY_UINT8) {
        ab = JS_GetTypedArrayBuffer(ctx, src, &bo, &bl, NULL);
        if (JS_IsException(ab)) return JS_EXCEPTION;
    } else if (JS_GetArrayBuffer(ctx, &bl, src)) {
        ab = JS_DupValue(ctx, src);
    } else {
        return JS_HasException(ctx) ? JS_EXCEPTION : JS_ThrowTypeError(ctx, "Illegal invocation");
    }
    if (start > bl) start = bl;
    if (end < start) end = start;
    if (end > bl) end = bl;
    JSValue av[3] = { ab, JS_NewInt64(ctx, (int64_t)(bo + start)), JS_NewInt64(ctx, (int64_t)(end - start)) };
    JSValue view = JS_NewTypedArray(ctx, 3, av, JS_TYPED_ARRAY_UINT8);
    JS_FreeValue(ctx, ab);
    if (JS_IsException(view)) return JS_EXCEPTION;
    if (JS_SetPrototype(ctx, view, proto) < 0) {
        JS_FreeValue(ctx, view);
        return JS_EXCEPTION;
    }
    return view;
}

static bool decode_buf_str(JSContext *ctx, JSValueConst str_v, JSValueConst enc_v, uint8_t **out_buf, size_t *out_len) {
    *out_buf = NULL;
    *out_len = 0;
    int enc_id = parse_buf_enc(ctx, enc_v);
    if (enc_id < 0) return false;
    uint32_t dec_id = (uint32_t)enc_id;
    uint8_t *inp = NULL;
    size_t inp_len = 0;
    if (enc_id == (int)BUF_ENC_LATIN1 || enc_id == (int)BUF_ENC_ASCII) {
        dec_id = BUF_ENC_LATIN1_UTF16;
        if (!str_to_utf16le(ctx, str_v, &inp, &inp_len)) return false;
    } else {
        if (!str_to_usv(ctx, str_v, &inp, &inp_len, NULL, NULL)) return false;
    }
    uint8_t stack[256];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t dlen = 0;
    int32_t rc = jam_web_buf_decode(dec_id, safe_cp(inp, inp_len), inp_len, buf, cap, &dlen, 1);
    if (rc == WEB_RC_BUF_TOO_SMALL) {
        cap = (size_t)dlen;
        buf = (uint8_t *)js_malloc(ctx, cap > 0 ? cap : 1);
        if (!buf) {
            js_free(ctx, inp);
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        rc = jam_web_buf_decode(dec_id, safe_cp(inp, inp_len), inp_len, safe_mp(buf, cap), cap, &dlen, 1);
    }
    js_free(ctx, inp);
    if (rc != WEB_RC_OK) {
        if (buf != stack) js_free(ctx, buf);
        JS_ThrowInternalError(ctx, "Buffer decode failed");
        return false;
    }
    if (dlen > 0) {
        if (buf != stack) {
            *out_buf = buf;
            *out_len = (size_t)dlen;
            return true;
        }
        uint8_t *res = (uint8_t *)js_malloc(ctx, (size_t)dlen);
        if (!res) {
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        memcpy(res, buf, (size_t)dlen);
        *out_buf = res;
        *out_len = (size_t)dlen;
    } else if (buf != stack) {
        js_free(ctx, buf);
    }
    return true;
}

static JSValue buf_new_over_ab(JSContext *ctx, JSValueConst ab, JSValueConst off_v, JSValueConst len_v, JSValueConst proto) {
    /* Coerce user offset/length BEFORE re-reading live backing length (RAB resize TOCTOU). */
    bool has_off = !JS_IsUndefined(off_v);
    double of = 0.0, lf = 0.0;
    if (has_off && JS_ToFloat64(ctx, &of, off_v) != 0) return JS_EXCEPTION;
    bool has_len = !JS_IsUndefined(len_v);
    if (has_len && JS_ToFloat64(ctx, &lf, len_v) != 0) return JS_EXCEPTION;

    uint8_t *ap = NULL;
    size_t cur_ab_len = 0;
    int rc = extract_buf(ctx, ab, 2, &ap, &cur_ab_len);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc != 0) return JS_ThrowTypeError(ctx, "Cannot construct Buffer on detached ArrayBuffer");

    size_t off = 0;
    if (has_off && !isnan(of)) {
        if (!(of >= 0.0 && of <= (double)cur_ab_len)) {
            return JS_ThrowRangeError(ctx, "Start offset is outside the bounds of the buffer");
        }
        off = (size_t)of;
    }
    size_t len = cur_ab_len - off;
    if (has_len) {
        if (!(lf >= 0.0 && lf <= (double)(cur_ab_len - off))) {
            return JS_ThrowRangeError(ctx, "Invalid typed array length");
        }
        len = (size_t)lf;
    }
    return u8_subarray_proto(ctx, ab, off, off + len, proto);
}

static JSValue buf_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    JSValue proto = resolve_subclass_proto(ctx, new_target, GID_BUFFER);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    if (argc == 0) {
        JSValue u = new_u8_zero_with_proto(ctx, 0, proto);
        JS_FreeValue(ctx, proto);
        return u;
    }
    if (JS_IsNumber(argv[0])) {
        size_t n = 0;
        if (!check_buf_size(ctx, argv[0], &n)) { JS_FreeValue(ctx, proto); return JS_EXCEPTION; }
        JSValue u = new_u8_zero_with_proto(ctx, n, proto);
        JS_FreeValue(ctx, proto);
        return u;
    }
    uint8_t *p = NULL;
    size_t l = 0;
    int ab_rc = extract_buf(ctx, argv[0], 2, &p, &l);
    if (JS_HasException(ctx)) { JS_FreeValue(ctx, proto); return JS_EXCEPTION; }
    if (ab_rc == 0) {
        JSValue u = buf_new_over_ab(ctx, argv[0], argc >= 2 ? argv[1] : JS_UNDEFINED, argc >= 3 ? argv[2] : JS_UNDEFINED, proto);
        JS_FreeValue(ctx, proto);
        return u;
    }
    if (ab_rc == -4) {
        JS_FreeValue(ctx, proto);
        return JS_ThrowTypeError(ctx, "Cannot construct Buffer on detached ArrayBuffer");
    }
    int vw_rc = extract_buf(ctx, argv[0], 3, &p, &l);
    if (JS_HasException(ctx)) { JS_FreeValue(ctx, proto); return JS_EXCEPTION; }
    if (vw_rc == 0) {
        JSValue u = new_u8_with_proto(ctx, p, l, proto);
        JS_FreeValue(ctx, proto);
        return u;
    }
    if (vw_rc == -4) {
        JSValue u = new_u8_zero_with_proto(ctx, 0, proto);
        JS_FreeValue(ctx, proto);
        return u;
    }
    size_t n = 0;
    if (!check_buf_size(ctx, argv[0], &n)) { JS_FreeValue(ctx, proto); return JS_EXCEPTION; }
    JSValue u = new_u8_zero_with_proto(ctx, n, proto);
    JS_FreeValue(ctx, proto);
    return u;
}

static JSValue buf_from(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JSValue proto = get_cached_proto(ctx, GID_BUFFER);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    JSValueConst v1 = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JSValueConst v2 = argc >= 2 ? argv[1] : JS_UNDEFINED;
    JSValueConst v3 = argc >= 3 ? argv[2] : JS_UNDEFINED;

    if (JS_IsString(v1)) {
        uint8_t *dec = NULL;
        size_t dlen = 0;
        if (!decode_buf_str(ctx, v1, v2, &dec, &dlen)) { JS_FreeValue(ctx, proto); return JS_EXCEPTION; }
        JSValue u = new_u8_with_proto(ctx, dec, dlen, proto);
        js_free(ctx, dec);
        JS_FreeValue(ctx, proto);
        return u;
    }
    uint8_t *p = NULL;
    size_t l = 0;
    int ab_rc = extract_buf(ctx, v1, 2, &p, &l);
    if (JS_HasException(ctx)) { JS_FreeValue(ctx, proto); return JS_EXCEPTION; }
    if (ab_rc == 0) {
        JSValue u = buf_new_over_ab(ctx, v1, v2, v3, proto);
        JS_FreeValue(ctx, proto);
        return u;
    }
    if (ab_rc == -4) {
        JS_FreeValue(ctx, proto);
        return JS_ThrowTypeError(ctx, "Cannot construct Buffer on detached ArrayBuffer");
    }
    int vw_rc = extract_buf(ctx, v1, 3, &p, &l);
    if (JS_HasException(ctx)) { JS_FreeValue(ctx, proto); return JS_EXCEPTION; }
    if (vw_rc == 0) {
        JSValue u = new_u8_with_proto(ctx, p, l, proto);
        JS_FreeValue(ctx, proto);
        return u;
    }
    if (vw_rc == -4) {
        JS_FreeValue(ctx, proto);
        return JS_ThrowTypeError(ctx, "Cannot construct Buffer on detached ArrayBuffer");
    }
    if (JS_IsArray(v1) || (JS_IsObject(v1) && !JS_IsFunction(ctx, v1))) {
        JSValue lv = JS_GetPropertyStr(ctx, v1, "length");
        if (JS_IsException(lv)) { JS_FreeValue(ctx, proto); return JS_EXCEPTION; }
        if (JS_IsNumber(lv)) {
            size_t n = 0;
            bool ok_sz = check_buf_size(ctx, lv, &n);
            JS_FreeValue(ctx, lv);
            if (!ok_sz) { JS_FreeValue(ctx, proto); return JS_EXCEPTION; }
            JSValue out = new_u8_zero_with_proto(ctx, n, proto);
            JS_FreeValue(ctx, proto);
            if (JS_IsException(out)) return JS_EXCEPTION;
            uint8_t *dst = NULL;
            size_t dlen = 0;
            if (extract_buf(ctx, out, 1, &dst, &dlen) != 0) return out;
            for (size_t i = 0; i < n; i++) {
                JSValue ev = JS_GetPropertyUint32(ctx, v1, (uint32_t)i);
                if (JS_IsException(ev)) { JS_FreeValue(ctx, out); return JS_EXCEPTION; }
                double ef = 0.0;
                int rf = JS_ToFloat64(ctx, &ef, ev);
                JS_FreeValue(ctx, ev);
                if (rf != 0) { JS_FreeValue(ctx, out); return JS_EXCEPTION; }
                dst[i] = f64_to_u8(ef);
            }
            return out;
        }
        JS_FreeValue(ctx, lv);
    }
    JS_FreeValue(ctx, proto);
    return JS_ThrowTypeError(ctx, "The first argument must be a string, Buffer, ArrayBuffer, or Array");
}

static void fill_bytes_pattern(uint8_t *dst, size_t total, const uint8_t *pat, size_t plen) {
    if (total == 0 || plen == 0) return;
    if (plen == 1) {
        memset(dst, pat[0], total);
        return;
    }
    size_t off = 0;
    while (off < total) {
        size_t take = total - off < plen ? total - off : plen;
        memcpy(dst + off, pat, take);
        off += take;
    }
}

static JSValue buf_alloc(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    (void)this_val;
    size_t n = 0;
    if (!check_buf_size(ctx, argc >= 1 ? argv[0] : JS_UNDEFINED, &n)) return JS_EXCEPTION;
    JSValue proto = get_cached_proto(ctx, GID_BUFFER);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    JSValue b = new_u8_zero_with_proto(ctx, n, proto);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(b)) return JS_EXCEPTION;
    if (magic == 0 && argc >= 2 && !JS_IsUndefined(argv[1]) && n > 0) {
        uint8_t *dst = NULL;
        size_t dlen = 0;
        if (extract_buf(ctx, b, 1, &dst, &dlen) != 0) return b;
        if (JS_IsNumber(argv[1])) {
            double nf = 0.0;
            if (JS_ToFloat64(ctx, &nf, argv[1]) != 0) { JS_FreeValue(ctx, b); return JS_EXCEPTION; }
            memset(dst, f64_to_u8(nf), n);
        } else {
            uint8_t *vp = NULL;
            size_t vlen = 0;
            int vrc = extract_buf(ctx, argv[1], 3, &vp, &vlen);
            if (JS_HasException(ctx)) { JS_FreeValue(ctx, b); return JS_EXCEPTION; }
            if (vrc == 0) {
                fill_bytes_pattern(dst, n, vp, vlen);
            } else if (vrc != -4) {
                uint8_t *pat = NULL;
                size_t plen = 0;
                if (!decode_buf_str(ctx, argv[1], argc >= 3 ? argv[2] : JS_UNDEFINED, &pat, &plen)) {
                    JS_FreeValue(ctx, b);
                    return JS_EXCEPTION;
                }
                fill_bytes_pattern(dst, n, pat, plen);
                js_free(ctx, pat);
            }
        }
    }
    return b;
}

static JSValue buf_is_buffer(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JSValueConst v1 = argc >= 1 ? argv[0] : JS_UNDEFINED;
    if (JS_GetTypedArrayType(v1) != JS_TYPED_ARRAY_UINT8) return JS_FALSE;
    JSValue want_proto = get_cached_proto(ctx, GID_BUFFER);
    if (JS_IsException(want_proto)) return JS_EXCEPTION;
    JSValue cur = JS_GetPrototype(ctx, v1);
    bool match = false;
    for (int depth = 0; depth < 64 && JS_IsObject(cur); depth++) {
        if (JS_VALUE_GET_TAG(cur) == JS_VALUE_GET_TAG(want_proto) &&
            JS_VALUE_GET_PTR(cur) == JS_VALUE_GET_PTR(want_proto)) {
            match = true;
            break;
        }
        JSValue next = JS_GetPrototype(ctx, cur);
        JS_FreeValue(ctx, cur);
        if (JS_IsException(next)) {
            JS_FreeValue(ctx, want_proto);
            return JS_EXCEPTION;
        }
        cur = next;
    }
    JS_FreeValue(ctx, cur);
    JS_FreeValue(ctx, want_proto);
    return JS_NewBool(ctx, match);
}

static JSValue buf_byte_length(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JSValueConst v1 = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JSValueConst v2 = argc >= 2 ? argv[1] : JS_UNDEFINED;
    uint8_t *p = NULL;
    size_t l = 0;
    int rc = extract_buf(ctx, v1, 0, &p, &l);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc == 0) return JS_NewInt64(ctx, (int64_t)l);
    if (rc == -4) return JS_NewInt32(ctx, 0);
    uint8_t *dec = NULL;
    size_t dlen = 0;
    if (!decode_buf_str(ctx, v1, v2, &dec, &dlen)) return JS_EXCEPTION;
    js_free(ctx, dec);
    return JS_NewInt64(ctx, (int64_t)dlen);
}

static JSValue buf_concat(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JSValueConst list = argc >= 1 ? argv[0] : JS_UNDEFINED;
    if (!JS_IsArray(list)) return JS_ThrowTypeError(ctx, "The \"list\" argument must be an instance of Array");
    JSValue lv = JS_GetPropertyStr(ctx, list, "length");
    if (JS_IsException(lv)) return JS_EXCEPTION;
    double lf = 0.0;
    if (JS_ToFloat64(ctx, &lf, lv) != 0) { JS_FreeValue(ctx, lv); return JS_EXCEPTION; }
    JS_FreeValue(ctx, lv);
    if (lf > 2147483647.0) return JS_ThrowRangeError(ctx, "The value of \"length\" is out of range");
    size_t count = lf >= 0.0 ? (size_t)lf : 0;

    bool has_total = argc >= 2 && !JS_IsUndefined(argv[1]);
    size_t target_total = 0;
    if (has_total && !check_buf_size(ctx, argv[1], &target_total)) return JS_EXCEPTION;

    typedef struct { uint8_t *ptr; size_t len; } Chunk;
    Chunk *chunks = NULL;
    size_t n_chunks = 0;
    size_t c_cap = 0;
    size_t sum = 0;
    if (has_total && target_total == 0) count = 0;
    for (size_t i = 0; i < count; i++) {
        if (has_total && sum >= target_total) break;
        JSValue item = JS_GetPropertyUint32(ctx, list, (uint32_t)i);
        if (JS_IsException(item)) goto fail;
        uint8_t *ip = NULL;
        size_t il = 0;
        int rc = extract_buf(ctx, item, 1, &ip, &il);
        if (JS_HasException(ctx)) { JS_FreeValue(ctx, item); goto fail; }
        if (rc == -3) {
            JS_FreeValue(ctx, item);
            JS_ThrowTypeError(ctx, "list elements must be Uint8Array");
            goto fail;
        }
        size_t take = il;
        if (has_total && take > target_total - sum) take = target_total - sum;
        if (!has_total && take > 2147483647u - sum) {
            JS_FreeValue(ctx, item);
            JS_ThrowRangeError(ctx, "The value of \"size\" is out of range");
            goto fail;
        }
        if (take > 0) {
            if (n_chunks == c_cap) {
                size_t next_cap = c_cap == 0 ? 8 : c_cap * 2;
                if (next_cap < c_cap || next_cap > SIZE_MAX / sizeof(Chunk)) {
                    JS_FreeValue(ctx, item);
                    JS_ThrowOutOfMemory(ctx);
                    goto fail;
                }
                Chunk *grown = (Chunk *)js_realloc(ctx, chunks, next_cap * sizeof(Chunk));
                if (!grown) {
                    JS_FreeValue(ctx, item);
                    JS_ThrowOutOfMemory(ctx);
                    goto fail;
                }
                chunks = grown;
                c_cap = next_cap;
            }
            uint8_t *cp = (uint8_t *)js_malloc(ctx, take);
            if (!cp) { JS_FreeValue(ctx, item); JS_ThrowOutOfMemory(ctx); goto fail; }
            memcpy(cp, ip, take);
            chunks[n_chunks].ptr = cp;
            chunks[n_chunks].len = take;
            n_chunks++;
            sum += take;
        }
        JS_FreeValue(ctx, item);
    }
    size_t final_len = has_total ? target_total : sum;
    JSValue proto = get_cached_proto(ctx, GID_BUFFER);
    if (JS_IsException(proto)) goto fail;
    JSValue out = new_u8_zero_with_proto(ctx, final_len, proto);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(out)) goto fail;
    if (final_len > 0) {
        uint8_t *dst = NULL;
        size_t dlen = 0;
        if (extract_buf(ctx, out, 1, &dst, &dlen) == 0) {
            size_t off = 0;
            for (size_t i = 0; i < n_chunks; i++) {
                memcpy(dst + off, chunks[i].ptr, chunks[i].len);
                off += chunks[i].len;
            }
        }
    }
    for (size_t i = 0; i < n_chunks; i++) js_free(ctx, chunks[i].ptr);
    js_free(ctx, chunks);
    return out;
fail:
    for (size_t i = 0; i < n_chunks; i++) js_free(ctx, chunks[i].ptr);
    js_free(ctx, chunks);
    return JS_EXCEPTION;
}

static int buf_compare_impl(JSContext *ctx, JSValueConst a, JSValueConst b, int *out_cmp) {
    uint8_t *pa = NULL, *pb = NULL;
    size_t la = 0, lb = 0;
    int ra = extract_buf(ctx, a, 1, &pa, &la);
    if (JS_HasException(ctx)) return -1;
    int rb = extract_buf(ctx, b, 1, &pb, &lb);
    if (JS_HasException(ctx)) return -1;
    if (ra == -3 || rb == -3) {
        JS_ThrowTypeError(ctx, "The \"buf1\" and \"buf2\" arguments must be instances of Buffer or Uint8Array");
        return -1;
    }
    size_t n = la < lb ? la : lb;
    if (n > 0) {
        int c = memcmp(pa, pb, n);
        if (c != 0) { *out_cmp = c < 0 ? -1 : 1; return 0; }
    }
    *out_cmp = la < lb ? -1 : (la > lb ? 1 : 0);
    return 0;
}

static JSValue buf_compare_static(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    int c = 0;
    if (buf_compare_impl(ctx, argc >= 1 ? argv[0] : JS_UNDEFINED, argc >= 2 ? argv[1] : JS_UNDEFINED, &c) < 0) return JS_EXCEPTION;
    return JS_NewInt32(ctx, c);
}

static JSValue buf_to_string(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    /* Brand check -> encoding -> start/end -> extract live bytes (re-entrancy safe). */
    uint8_t *p0 = NULL;
    size_t len0 = 0;
    int rc0 = extract_buf(ctx, this_val, 1, &p0, &len0);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc0 == -3) return JS_ThrowTypeError(ctx, "Illegal invocation");

    int enc_id = parse_buf_enc(ctx, argc >= 1 ? argv[0] : JS_UNDEFINED);
    if (enc_id < 0) return JS_EXCEPTION;
    size_t s = 0, e = len0;
    if (!clamp_buf_idx(ctx, argc >= 2 ? argv[1] : JS_UNDEFINED, 0, len0, &s) ||
        !clamp_buf_idx(ctx, argc >= 3 ? argv[2] : JS_UNDEFINED, len0, len0, &e)) {
        return JS_EXCEPTION;
    }
    uint8_t *raw = NULL;
    size_t live_len = 0;
    int rc1 = extract_buf(ctx, this_val, 1, &raw, &live_len);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc1 != 0) live_len = 0;
    if (s > live_len) s = live_len;
    if (e > live_len) e = live_len;
    if (e <= s) return JS_NewString(ctx, "");

    const uint8_t *sub = raw + s;
    size_t sub_len = e - s;
    uint8_t stack[256];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t out_len = 0;
    int32_t rc = jam_web_buf_encode((uint32_t)enc_id, sub, sub_len, buf, cap, &out_len, 1);
    if (rc == WEB_RC_BUF_TOO_SMALL) {
        cap = (size_t)out_len;
        buf = (uint8_t *)js_malloc(ctx, cap > 0 ? cap : 1);
        if (!buf) return JS_ThrowOutOfMemory(ctx);
        rc = jam_web_buf_encode((uint32_t)enc_id, sub, sub_len, safe_mp(buf, cap), cap, &out_len, 1);
    }
    JSValue ret = (rc == WEB_RC_OK)
        ? JS_NewStringLen(ctx, out_len > 0 ? (const char *)buf : "", (size_t)out_len)
        : JS_ThrowInternalError(ctx, "Buffer.toString failed");
    if (buf != stack) js_free(ctx, buf);
    return ret;
}

static JSValue buf_equals(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    int c = 0;
    if (buf_compare_impl(ctx, this_val, argc >= 1 ? argv[0] : JS_UNDEFINED, &c) < 0) return JS_EXCEPTION;
    return JS_NewBool(ctx, c == 0);
}

static JSValue buf_compare(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    int c = 0;
    if (buf_compare_impl(ctx, this_val, argc >= 1 ? argv[0] : JS_UNDEFINED, &c) < 0) return JS_EXCEPTION;
    return JS_NewInt32(ctx, c);
}

static JSValue buf_subarray(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    uint8_t *p = NULL;
    size_t len = 0;
    int rc = extract_buf(ctx, this_val, 1, &p, &len);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc == -3) return JS_ThrowTypeError(ctx, "Illegal invocation");
    size_t s = 0, e = len;
    if (argc >= 1 && !JS_IsUndefined(argv[0])) {
        double sf = 0.0;
        if (JS_ToFloat64(ctx, &sf, argv[0]) != 0) return JS_EXCEPTION;
        s = buf_subarray_idx(sf, len);
    }
    if (argc >= 2 && !JS_IsUndefined(argv[1])) {
        double ef = 0.0;
        if (JS_ToFloat64(ctx, &ef, argv[1]) != 0) return JS_EXCEPTION;
        e = buf_subarray_idx(ef, len);
    }
    JSValue proto = get_cached_proto(ctx, GID_BUFFER);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    JSValue view = u8_subarray_proto(ctx, this_val, s, e > s ? e : s, proto);
    JS_FreeValue(ctx, proto);
    return view;
}

static const JSCFunctionListEntry kBufCtor[] = {
    JS_CFUNC_DEF("from", 1, buf_from),
    { "alloc",       JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE, JS_DEF_CFUNC, 0, { .func = { 1, JS_CFUNC_generic_magic, { .generic_magic = buf_alloc } } } },
    { "allocUnsafe", JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE, JS_DEF_CFUNC, 1, { .func = { 1, JS_CFUNC_generic_magic, { .generic_magic = buf_alloc } } } },
    JS_CFUNC_DEF("isBuffer", 1, buf_is_buffer),
    JS_CFUNC_DEF("byteLength", 1, buf_byte_length),
    JS_CFUNC_DEF("concat", 1, buf_concat),
    JS_CFUNC_DEF("compare", 2, buf_compare_static),
};

static const JSCFunctionListEntry kBufProto[] = {
    JS_CFUNC_DEF2("toString", 0, buf_to_string, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("equals", 1, buf_equals, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("compare", 1, buf_compare, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("subarray", 0, buf_subarray, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("slice", 0, buf_subarray, JS_PROP_C_W_E),
};

static JSValue build_buffer(JSContext *ctx, JamWebCtx *wc) {
    return build_class_ctor(ctx, "Buffer", 0, buf_ctor, wc->u8_ctor, wc->u8_proto,
                            kBufProto, sizeof(kBufProto) / sizeof(kBufProto[0]),
                            kBufCtor, sizeof(kBufCtor) / sizeof(kBufCtor[0]));
}

/* ---- Minimal Response shim (replaced by full Fetch in later milestone) ---- */

static bool ascii_lower_eq(const char *a, size_t alen, const char *target_lower) {
    size_t blen = strlen(target_lower);
    if (alen != blen) return false;
    for (size_t i = 0; i < alen; i++) {
        unsigned char c = (unsigned char)a[i];
        if (c >= 'A' && c <= 'Z') c = (unsigned char)(c + 32u);
        if (c != (unsigned char)target_lower[i]) return false;
    }
    return true;
}

static JSValue resp_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    JSValue body = (argc >= 1 && !JS_IsUndefined(argv[0]) && !JS_IsNull(argv[0]))
        ? JS_ToString(ctx, argv[0]) : JS_NewString(ctx, "");
    if (JS_IsException(body)) return JS_EXCEPTION;

    double status = 200.0;
    JSValue ct = JS_NewString(ctx, "application/json; charset=utf-8");
    if (JS_IsException(ct)) { JS_FreeValue(ctx, body); return JS_EXCEPTION; }

    if (argc >= 2) {
        int has_init = check_dict(ctx, argv[1], "init");
        if (has_init < 0) { JS_FreeValue(ctx, body); JS_FreeValue(ctx, ct); return JS_EXCEPTION; }
        if (has_init > 0) {
            JSValue sv = JS_GetPropertyStr(ctx, argv[1], "status");
            if (JS_IsException(sv)) { JS_FreeValue(ctx, body); JS_FreeValue(ctx, ct); return JS_EXCEPTION; }
            if (!JS_IsUndefined(sv)) {
                double st = 0.0;
                int rs = JS_ToFloat64(ctx, &st, sv);
                JS_FreeValue(ctx, sv);
                if (rs != 0) { JS_FreeValue(ctx, body); JS_FreeValue(ctx, ct); return JS_EXCEPTION; }
                if (!(st >= 200.0 && st <= 599.0) || (double)(int64_t)st != st) {
                    JS_FreeValue(ctx, body); JS_FreeValue(ctx, ct);
                    return JS_ThrowRangeError(ctx, "Response status must be an integer between 200 and 599");
                }
                status = st;
            } else {
                JS_FreeValue(ctx, sv);
            }
            JSValue hv = JS_GetPropertyStr(ctx, argv[1], "headers");
            if (JS_IsException(hv)) { JS_FreeValue(ctx, body); JS_FreeValue(ctx, ct); return JS_EXCEPTION; }
            if (is_obj_or_fn(ctx, hv)) {
                JSPropertyEnum *tab = NULL;
                uint32_t hlen = 0;
                if (JS_GetOwnPropertyNames(ctx, &tab, &hlen, hv, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0) {
                    JS_FreeValue(ctx, hv); JS_FreeValue(ctx, body); JS_FreeValue(ctx, ct);
                    return JS_EXCEPTION;
                }
                for (uint32_t i = 0; i < hlen; i++) {
                    size_t klen = 0;
                    const char *kcs = JS_AtomToCStringLen(ctx, &klen, tab[i].atom);
                    if (!kcs) {
                        JS_FreePropertyEnum(ctx, tab, hlen);
                        JS_FreeValue(ctx, hv); JS_FreeValue(ctx, body); JS_FreeValue(ctx, ct);
                        return JS_EXCEPTION;
                    }
                    bool is_ct = ascii_lower_eq(kcs, klen, "content-type");
                    JS_FreeCString(ctx, kcs);
                    if (!is_ct) continue;
                    JSValue cv = JS_GetProperty(ctx, hv, tab[i].atom);
                    if (JS_IsException(cv)) {
                        JS_FreePropertyEnum(ctx, tab, hlen);
                        JS_FreeValue(ctx, hv); JS_FreeValue(ctx, body); JS_FreeValue(ctx, ct);
                        return JS_EXCEPTION;
                    }
                    if (!JS_IsUndefined(cv)) {
                        JSValue cs = JS_ToString(ctx, cv);
                        JS_FreeValue(ctx, cv);
                        if (JS_IsException(cs)) {
                            JS_FreePropertyEnum(ctx, tab, hlen);
                            JS_FreeValue(ctx, hv); JS_FreeValue(ctx, body); JS_FreeValue(ctx, ct);
                            return JS_EXCEPTION;
                        }
                        size_t clen = 0;
                        const char *cp = JS_ToCStringLen2(ctx, &clen, cs, 0);
                        if (!cp) {
                            JS_FreeValue(ctx, cs);
                            JS_FreePropertyEnum(ctx, tab, hlen);
                            JS_FreeValue(ctx, hv); JS_FreeValue(ctx, body); JS_FreeValue(ctx, ct);
                            return JS_EXCEPTION;
                        }
                        bool bad = false;
                        for (size_t j = 0; j < clen; j++) {
                            if (cp[j] == '\0' || cp[j] == '\n' || cp[j] == '\r') { bad = true; break; }
                        }
                        JS_FreeCString(ctx, cp);
                        if (bad) {
                            JS_FreeValue(ctx, cs);
                            JS_FreePropertyEnum(ctx, tab, hlen);
                            JS_FreeValue(ctx, hv); JS_FreeValue(ctx, body); JS_FreeValue(ctx, ct);
                            return JS_ThrowTypeError(ctx, "Invalid header value");
                        }
                        JS_FreeValue(ctx, ct);
                        ct = cs;
                        break;
                    }
                    JS_FreeValue(ctx, cv);
                }
                JS_FreePropertyEnum(ctx, tab, hlen);
            }
            JS_FreeValue(ctx, hv);
        }
    }

    JSValue proto = resolve_subclass_proto(ctx, new_target, GID_RESPONSE);
    if (JS_IsException(proto)) { JS_FreeValue(ctx, body); JS_FreeValue(ctx, ct); return JS_EXCEPTION; }
    JSValue obj = JS_NewObjectProto(ctx, proto);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) { JS_FreeValue(ctx, body); JS_FreeValue(ctx, ct); return JS_EXCEPTION; }
    if (JS_DefinePropertyValueStr(ctx, obj, "body", body, JS_PROP_C_W_E) < 0) {
        JS_FreeValue(ctx, ct);
        JS_FreeValue(ctx, obj);
        return JS_EXCEPTION;
    }
    if (JS_DefinePropertyValueStr(ctx, obj, "status", JS_NewFloat64(ctx, status), JS_PROP_C_W_E) < 0) {
        JS_FreeValue(ctx, ct);
        JS_FreeValue(ctx, obj);
        return JS_EXCEPTION;
    }
    if (JS_DefinePropertyValueStr(ctx, obj, "contentType", ct, JS_PROP_C_W_E) < 0) {
        JS_FreeValue(ctx, obj);
        return JS_EXCEPTION;
    }
    return obj;
}

static JSValue build_response(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    return build_class_ctor(ctx, "Response", 0, resp_ctor, JS_UNDEFINED, JS_UNDEFINED, NULL, 0, NULL, 0);
}

/* ---- Global builder, lazy accessors & context install ---- */

static JSValue build_global(JSContext *ctx, JamWebCtx *wc, int gid) {
    switch (gid) {
    case GID_DOM_EXCEPTION:     return build_dom_exception(ctx, wc);
    case GID_QUOTA_EXCEEDED_ERROR: return build_quota_exceeded_error(ctx, wc);
    case GID_ATOB:              return JS_NewCFunction(ctx, fn_atob, "atob", 1);
    case GID_BTOA:              return JS_NewCFunction(ctx, fn_btoa, "btoa", 1);
    case GID_TEXT_ENCODER:      return build_text_encoder(ctx, wc);
    case GID_TEXT_DECODER:      return build_text_decoder(ctx, wc);
    case GID_URL_SEARCH_PARAMS: return build_url_search_params(ctx, wc);
    case GID_URL:               return build_url(ctx, wc);
    case GID_FORM_DATA:         return build_form_data(ctx, wc);
    case GID_BUFFER:            return build_buffer(ctx, wc);
    case GID_RESPONSE:          return build_response(ctx, wc);
    case GID_CRYPTO:            return jam_web_build_crypto_instance(ctx);
    case GID_CRYPTO_CTOR:       return jam_web_build_crypto_ctor(ctx);
    case GID_SUBTLE_CRYPTO:     return jam_web_build_subtle_ctor(ctx);
    case GID_CRYPTO_KEY:        return jam_web_build_crypto_key_ctor(ctx);
    default:                    return JS_ThrowInternalError(ctx, "invalid web global");
    }
}

static JSValue lazy_get(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    (void)this_val; (void)argc; (void)argv;
    JamWebCtx *wc = get_web_ctx(ctx);
    if (!wc || magic < 0 || magic >= GID_COUNT) return JS_ThrowInternalError(ctx, "web context missing");
    JSValue val = get_cached_global(ctx, magic);
    if (JS_IsException(val)) return JS_EXCEPTION;

    JSValue g = JS_GetGlobalObject(ctx);
    JSAtom at = JS_NewAtom(ctx, kGlobalNames[magic]);
    JSPropertyDescriptor d;
    int has = at != JS_ATOM_NULL ? JS_GetOwnProperty(ctx, &d, g, at) : -1;
    if (has > 0) {
        bool matched = (d.flags & JS_PROP_CONFIGURABLE) && (d.flags & JS_PROP_GETSET) &&
                       JS_VALUE_GET_TAG(d.getter) == JS_VALUE_GET_TAG(wc->lazy_getters[magic]) &&
                       JS_VALUE_GET_PTR(d.getter) == JS_VALUE_GET_PTR(wc->lazy_getters[magic]);
        int is_enm = (d.flags & JS_PROP_ENUMERABLE) ? JS_PROP_ENUMERABLE : 0;
        JS_FreeValue(ctx, d.value);
        JS_FreeValue(ctx, d.getter);
        JS_FreeValue(ctx, d.setter);
        if (matched) {
            if (JS_DefinePropertyValue(ctx, g, at, JS_DupValue(ctx, val),
                                       JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE | is_enm) < 0) {
                JS_FreeAtom(ctx, at);
                JS_FreeValue(ctx, g);
                JS_FreeValue(ctx, val);
                return JS_EXCEPTION;
            }
        }
    }
    if (at != JS_ATOM_NULL) JS_FreeAtom(ctx, at);
    JS_FreeValue(ctx, g);
    return val;
}

static JSValue lazy_set(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    JamWebCtx *wc = get_web_ctx(ctx);
    if (!wc || magic < 0 || magic >= GID_COUNT) return JS_ThrowInternalError(ctx, "web context missing");
    const char *name = kGlobalNames[magic];
    if (!is_obj_or_fn(ctx, this_val)) {
        return JS_ThrowTypeError(ctx, "Cannot set property %s on non-object", name);
    }
    JSValueConst v = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JSAtom at = JS_NewAtom(ctx, name);
    if (at == JS_ATOM_NULL) return JS_EXCEPTION;

    JSPropertyDescriptor d;
    int has = JS_GetOwnProperty(ctx, &d, this_val, at);
    if (has < 0) { JS_FreeAtom(ctx, at); return JS_EXCEPTION; }
    if (has > 0) {
        bool matched = (d.flags & JS_PROP_GETSET) &&
                       JS_VALUE_GET_TAG(d.getter) == JS_VALUE_GET_TAG(wc->lazy_getters[magic]) &&
                       JS_VALUE_GET_PTR(d.getter) == JS_VALUE_GET_PTR(wc->lazy_getters[magic]);
        int dflags = d.flags;
        JS_FreeValue(ctx, d.value);
        JS_FreeValue(ctx, d.getter);
        JS_FreeValue(ctx, d.setter);
        if (matched) {
            if (!(dflags & JS_PROP_CONFIGURABLE)) {
                JS_FreeAtom(ctx, at);
                return JS_ThrowTypeError(ctx, "Cannot redefine property: %s", name);
            }
            int pf = JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE | JS_PROP_THROW | ((dflags & JS_PROP_ENUMERABLE) ? JS_PROP_ENUMERABLE : 0);
            int rc = JS_DefinePropertyValue(ctx, this_val, at, JS_DupValue(ctx, v), pf);
            JS_FreeAtom(ctx, at);
            return rc < 0 ? JS_EXCEPTION : JS_UNDEFINED;
        }
        if ((dflags & JS_PROP_GETSET) || !(dflags & JS_PROP_WRITABLE)) {
            JS_FreeAtom(ctx, at);
            return JS_ThrowTypeError(ctx, "Cannot assign to read-only property: %s", name);
        }
        int rc = JS_DefineProperty(ctx, this_val, at, v, JS_UNDEFINED, JS_UNDEFINED, JS_PROP_HAS_VALUE | JS_PROP_THROW);
        JS_FreeAtom(ctx, at);
        return rc < 0 ? JS_EXCEPTION : JS_UNDEFINED;
    }

    JSValue g = JS_GetGlobalObject(ctx);
    bool is_g = JS_VALUE_GET_TAG(this_val) == JS_VALUE_GET_TAG(g) &&
                JS_VALUE_GET_PTR(this_val) == JS_VALUE_GET_PTR(g);
    JS_FreeValue(ctx, g);
    bool is_enm = (magic == GID_ATOB || magic == GID_BTOA || magic == GID_CRYPTO);
    int pf = JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE | JS_PROP_THROW | ((is_g && !is_enm) ? 0 : JS_PROP_ENUMERABLE);
    int rc = JS_DefinePropertyValue(ctx, this_val, at, JS_DupValue(ctx, v), pf);
    JS_FreeAtom(ctx, at);
    return rc < 0 ? JS_EXCEPTION : JS_UNDEFINED;
}

static JSValue callsite_ret_undef(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)ctx; (void)this_val; (void)argc; (void)argv;
    return JS_UNDEFINED;
}

static JSValue callsite_cap(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc >= 2 && JS_IsObject(argv[1])) {
        JSValue s0 = JS_GetPropertyUint32(ctx, argv[1], 0);
        if (JS_IsObject(s0)) {
            JSValue cs_proto = JS_GetPrototype(ctx, s0);
            if (JS_IsObject(cs_proto)) {
                (void)JS_DefinePropertyValueStr(ctx, cs_proto, "getFunction",
                    JS_NewCFunction(ctx, callsite_ret_undef, "", 0), 0);
            }
            JS_FreeValue(ctx, cs_proto);
        }
        JS_FreeValue(ctx, s0);
    }
    return JS_NewString(ctx, "");
}

static JSValue callsite_trig(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    JSValue err = JS_NewError(ctx);
    JSValue st = JS_GetPropertyStr(ctx, err, "stack");
    JS_FreeValue(ctx, st);
    JS_FreeValue(ctx, err);
    return JS_UNDEFINED;
}

static JSValue cache_own_getter(JSContext *ctx, JSValueConst proto, const char *name) {
    JSAtom at = JS_NewAtom(ctx, name);
    if (at == JS_ATOM_NULL) return JS_UNDEFINED;
    JSPropertyDescriptor d;
    JSValue ret = JS_UNDEFINED;
    if (JS_GetOwnProperty(ctx, &d, proto, at) > 0) {
        ret = d.getter;
        JS_FreeValue(ctx, d.value);
        JS_FreeValue(ctx, d.setter);
    }
    JS_FreeAtom(ctx, at);
    return ret;
}

static void init_web_ctx_undef(JamWebCtx *wc) {
    for (int i = 0; i < GID_COUNT; i++) {
        wc->globals[i] = JS_UNDEFINED;
        wc->lazy_getters[i] = JS_UNDEFINED;
    }
    wc->usp_iter_proto = JS_UNDEFINED;
    wc->fd_iter_proto = JS_UNDEFINED;
    wc->sym_iter = JS_UNDEFINED;
    wc->sym_tag = JS_UNDEFINED;
    wc->err_ctor = JS_UNDEFINED;
    wc->err_proto = JS_UNDEFINED;
    wc->err_stack_get = JS_UNDEFINED;
    wc->u8_ctor = JS_UNDEFINED;
    wc->u8_proto = JS_UNDEFINED;
    wc->ta_buf_get = JS_UNDEFINED;
    wc->iter_proto = JS_UNDEFINED;
    wc->dv_buf_get = JS_UNDEFINED;
    wc->dv_off_get = JS_UNDEFINED;
    wc->dv_len_get = JS_UNDEFINED;
    wc->crypto_store = NULL;
}

int jam_qjs_install_web_globals(JSContext *ctx) {
    if (!ctx) return 0;
    const JamWebClasses *cls = get_cls(ctx);
    if (!cls) return -1;

    JamWebCtx *wc = (JamWebCtx *)js_mallocz(ctx, sizeof(*wc));
    if (!wc) return -2;
    init_web_ctx_undef(wc);
    wc->crypto_store = jam_web_crypto_store_new();
    if (!wc->crypto_store) {
        js_free(ctx, wc);
        return -2;
    }

    JSValue cache_obj = JS_NewObjectProtoClass(ctx, JS_NULL, cls->cache);
    if (JS_IsException(cache_obj)) {
        jam_web_crypto_store_free(wc->crypto_store);
        js_free(ctx, wc);
        JS_FreeValue(ctx, JS_GetException(ctx));
        return -2;
    }
    JS_SetOpaque(cache_obj, wc);
    JS_SetClassProto(ctx, cls->cache, cache_obj);

    JSValue g = JS_GetGlobalObject(ctx);

    /* Capture tamper-proof intrinsics BEFORE any user code runs. */
    JSValue sym = JS_GetPropertyStr(ctx, g, "Symbol");
    wc->sym_iter = JS_GetPropertyStr(ctx, sym, "iterator");
    wc->sym_tag = JS_GetPropertyStr(ctx, sym, "toStringTag");
    JS_FreeValue(ctx, sym);

    wc->err_ctor = JS_GetPropertyStr(ctx, g, "Error");
    wc->err_proto = JS_GetPropertyStr(ctx, wc->err_ctor, "prototype");
    wc->err_stack_get = cache_own_getter(ctx, wc->err_proto, "stack");

    wc->u8_ctor = JS_GetPropertyStr(ctx, g, "Uint8Array");
    wc->u8_proto = JS_GetPropertyStr(ctx, wc->u8_ctor, "prototype");
    JSValue ta_proto = JS_GetPrototype(ctx, wc->u8_proto);
    wc->ta_buf_get = cache_own_getter(ctx, ta_proto, "buffer");
    JS_FreeValue(ctx, ta_proto);

    JSValue tmp_arr = JS_NewArray(ctx);
    JSAtom iter_at = JS_ValueToAtom(ctx, wc->sym_iter);
    if (iter_at != JS_ATOM_NULL) {
        JSValue iter_fn = JS_GetProperty(ctx, tmp_arr, iter_at);
        JSValue arr_it = JS_Call(ctx, iter_fn, tmp_arr, 0, NULL);
        JSValue arr_it_p = JS_GetPrototype(ctx, arr_it);
        wc->iter_proto = JS_GetPrototype(ctx, arr_it_p);
        JS_FreeValue(ctx, arr_it_p);
        JS_FreeValue(ctx, arr_it);
        JS_FreeValue(ctx, iter_fn);
        JS_FreeAtom(ctx, iter_at);
    }
    JS_FreeValue(ctx, tmp_arr);

    JSValue dv_ctor = JS_GetPropertyStr(ctx, g, "DataView");
    JSValue dv_proto = JS_GetPropertyStr(ctx, dv_ctor, "prototype");
    wc->dv_buf_get = cache_own_getter(ctx, dv_proto, "buffer");
    wc->dv_off_get = cache_own_getter(ctx, dv_proto, "byteOffset");
    wc->dv_len_get = cache_own_getter(ctx, dv_proto, "byteLength");
    JS_FreeValue(ctx, dv_proto);
    JS_FreeValue(ctx, dv_ctor);

    /* Neutralize QuickJS-NG CallSite.prototype.getFunction() (matches V8 strict-mode policy). */
    JSValue prev_prep = JS_GetPropertyStr(ctx, wc->err_ctor, "prepareStackTrace");
    (void)JS_SetPropertyStr(ctx, wc->err_ctor, "prepareStackTrace",
                            JS_NewCFunction(ctx, callsite_cap, "", 2));
    JSValue trig_fn = JS_NewCFunction(ctx, callsite_trig, "", 0);
    JSValue tr = JS_Call(ctx, trig_fn, JS_UNDEFINED, 0, NULL);
    JS_FreeValue(ctx, tr);
    JS_FreeValue(ctx, trig_fn);
    (void)JS_SetPropertyStr(ctx, wc->err_ctor, "prepareStackTrace", prev_prep);

    /* Install per-global lazy native accessors on globalThis. */
    for (int gid = 0; gid < GID_COUNT; gid++) {
        JSAtom at = JS_NewAtom(ctx, kGlobalNames[gid]);
        if (at == JS_ATOM_NULL) { JS_FreeValue(ctx, g); return -3; }
        if (gid == GID_RESPONSE) {
            JSPropertyDescriptor d;
            int has = JS_GetOwnProperty(ctx, &d, g, at);
            if (has > 0) {
                JS_FreeValue(ctx, d.value);
                JS_FreeValue(ctx, d.getter);
                JS_FreeValue(ctx, d.setter);
                JS_FreeAtom(ctx, at);
                continue;
            }
        }
        JSValue getter = JS_NewCFunctionMagic(ctx, lazy_get, "", 0, JS_CFUNC_generic_magic, gid);
        JSValue setter = JS_NewCFunctionMagic(ctx, lazy_set, "", 1, JS_CFUNC_generic_magic, gid);
        if (JS_IsException(getter) || JS_IsException(setter)) {
            JS_FreeValue(ctx, getter);
            JS_FreeValue(ctx, setter);
            JS_FreeAtom(ctx, at);
            JS_FreeValue(ctx, g);
            return -3;
        }
        wc->lazy_getters[gid] = JS_DupValue(ctx, getter);
        int fl = JS_PROP_CONFIGURABLE | ((gid == GID_ATOB || gid == GID_BTOA || gid == GID_CRYPTO) ? JS_PROP_ENUMERABLE : 0);
        int rc = JS_DefinePropertyGetSet(ctx, g, at, getter, setter, fl);
        JS_FreeAtom(ctx, at);
        if (rc < 0) {
            JS_FreeValue(ctx, g);
            if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
            return -3;
        }
    }
    JS_FreeValue(ctx, g);
    return 0;
}
