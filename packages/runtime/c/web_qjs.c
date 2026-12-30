#include "web_qjs_internal.h"
#include "web_crypto_qjs.h"
#include "crypto_shim.h"

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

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
    "structuredClone",
    "Event",
    "CustomEvent",
    "ErrorEvent",
    "MessageEvent",
    "EventTarget",
    "AbortController",
    "AbortSignal",
    "Performance",
    "performance",
    "setTimeout",
    "clearTimeout",
    "setInterval",
    "clearInterval",
    "queueMicrotask",
    "reportError",
    "console",
    "ReadableStream",
    "ReadableStreamDefaultReader",
    "ReadableStreamBYOBReader",
    "ReadableStreamDefaultController",
    "ReadableByteStreamController",
    "ReadableStreamBYOBRequest",
    "WritableStream",
    "WritableStreamDefaultWriter",
    "WritableStreamDefaultController",
    "TransformStream",
    "TransformStreamDefaultController",
    "ByteLengthQueuingStrategy",
    "CountQueuingStrategy",
    "TextEncoderStream",
    "TextDecoderStream",
    "process",
    "setImmediate",
    "clearImmediate",
};

#define FOR_EACH_WC_VAL(wc, FN, ...) \
    do { \
        FN(__VA_ARGS__, (wc)->usp_iter_proto); \
        FN(__VA_ARGS__, (wc)->fd_iter_proto); \
        FN(__VA_ARGS__, (wc)->sym_iter); \
        FN(__VA_ARGS__, (wc)->sym_tag); \
        FN(__VA_ARGS__, (wc)->err_ctor); \
        FN(__VA_ARGS__, (wc)->err_proto); \
        FN(__VA_ARGS__, (wc)->wm_get); \
        FN(__VA_ARGS__, (wc)->wm_set); \
        FN(__VA_ARGS__, (wc)->dom_exc_map); \
        FN(__VA_ARGS__, (wc)->u8_ctor); \
        FN(__VA_ARGS__, (wc)->u8_proto); \
        FN(__VA_ARGS__, (wc)->ta_buf_get); \
        FN(__VA_ARGS__, (wc)->iter_proto); \
        FN(__VA_ARGS__, (wc)->dv_buf_get); \
        FN(__VA_ARGS__, (wc)->dv_off_get); \
        FN(__VA_ARGS__, (wc)->dv_len_get); \
        FN(__VA_ARGS__, (wc)->obj_ctor); \
        FN(__VA_ARGS__, (wc)->ab_ctor); \
        FN(__VA_ARGS__, (wc)->ab_detached_get); \
        FN(__VA_ARGS__, (wc)->ab_resizable_get); \
        FN(__VA_ARGS__, (wc)->ab_maxlen_get); \
        FN(__VA_ARGS__, (wc)->ab_len_get); \
        FN(__VA_ARGS__, (wc)->dv_ctor); \
        FN(__VA_ARGS__, (wc)->date_ctor); \
        FN(__VA_ARGS__, (wc)->date_get_time); \
        FN(__VA_ARGS__, (wc)->re_ctor); \
        FN(__VA_ARGS__, (wc)->re_src_get); \
        FN(__VA_ARGS__, (wc)->re_flags_get); \
        FN(__VA_ARGS__, (wc)->map_ctor); \
        FN(__VA_ARGS__, (wc)->map_entries); \
        FN(__VA_ARGS__, (wc)->map_set); \
        FN(__VA_ARGS__, (wc)->set_ctor); \
        FN(__VA_ARGS__, (wc)->set_values); \
        FN(__VA_ARGS__, (wc)->set_add); \
        FN(__VA_ARGS__, (wc)->bool_ctor); \
        FN(__VA_ARGS__, (wc)->bool_val); \
        FN(__VA_ARGS__, (wc)->num_ctor); \
        FN(__VA_ARGS__, (wc)->num_val); \
        FN(__VA_ARGS__, (wc)->str_ctor); \
        FN(__VA_ARGS__, (wc)->str_val); \
        FN(__VA_ARGS__, (wc)->bi_val); \
        FN(__VA_ARGS__, (wc)->err_ctors[0]); \
        FN(__VA_ARGS__, (wc)->err_ctors[1]); \
        FN(__VA_ARGS__, (wc)->err_ctors[2]); \
        FN(__VA_ARGS__, (wc)->err_ctors[3]); \
        FN(__VA_ARGS__, (wc)->err_ctors[4]); \
        FN(__VA_ARGS__, (wc)->err_ctors[5]); \
        FN(__VA_ARGS__, (wc)->err_ctors[6]); \
        FN(__VA_ARGS__, (wc)->err_ctors[7]); \
        FN(__VA_ARGS__, (wc)->et_map); \
        FN(__VA_ARGS__, (wc)->ev_is_trusted_get); \
        FN(__VA_ARGS__, (wc)->ee_map); \
        FN(__VA_ARGS__, (wc)->sym_error_monitor); \
        FN(__VA_ARGS__, (wc)->sym_capture_rej); \
        FN(__VA_ARGS__, (wc)->sym_promisify_custom); \
        FN(__VA_ARGS__, (wc)->sym_inspect_custom); \
        FN(__VA_ARGS__, (wc)->sym_dispose); \
        FN(__VA_ARGS__, (wc)->sym_to_string); \
        FN(__VA_ARGS__, (wc)->promise_ctor); \
        FN(__VA_ARGS__, (wc)->promise_resolve); \
        FN(__VA_ARGS__, (wc)->promise_then); \
        FN(__VA_ARGS__, (wc)->proxy_ctor); \
        FN(__VA_ARGS__, (wc)->reflect_apply); \
        FN(__VA_ARGS__, (wc)->reflect_construct); \
        FN(__VA_ARGS__, (wc)->util_inspect_default_opts); \
        FN(__VA_ARGS__, (wc)->util_inspect_styles); \
        FN(__VA_ARGS__, (wc)->util_inspect_colors); \
        FN(__VA_ARGS__, (wc)->util_types_obj); \
        FN(__VA_ARGS__, (wc)->null_proto_ctor_map); \
        FN(__VA_ARGS__, (wc)->node_test_state); \
        FN(__VA_ARGS__, (wc)->async_iter_proto); \
        FN(__VA_ARGS__, (wc)->rs_async_iter_proto); \
        FN(__VA_ARGS__, (wc)->req_proto); \
        FN(__VA_ARGS__, (wc)->blqs_size_fn); \
        FN(__VA_ARGS__, (wc)->cqs_size_fn); \
        FN(__VA_ARGS__, (wc)->rs_values_fn); \
        FN(__VA_ARGS__, (wc)->ee_ctor); \
        FN(__VA_ARGS__, (wc)->next_tick_queue); \
        FN(__VA_ARGS__, (wc)->uncaught_exc_cb); \
        FN(__VA_ARGS__, (wc)->assertion_error_ctor); \
        FN(__VA_ARGS__, (wc)->assert_ns); \
        FN(__VA_ARGS__, (wc)->assert_strict_ns); \
        FN(__VA_ARGS__, (wc)->timers_promises_obj); \
    } while (0)

#define WC_MARK_ONE(rt, mf, v) JS_MarkValue((rt), (v), (mf))
#define WC_FREE_ONE(rt, v)     JS_FreeValueRT((rt), (v))

static void web_cache_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JamWebCtx *wc = (JamWebCtx *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!wc) return;
    for (int i = 0; i < GID_COUNT; i++) {
        JS_MarkValue(rt, wc->globals[i], mf);
    }
    FOR_EACH_WC_VAL(wc, WC_MARK_ONE, rt, mf);
}

static void web_cache_fin(JSRuntime *rt, JSValue val) {
    JamWebCtx *wc = (JamWebCtx *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!wc) return;
    for (int i = 0; i < GID_COUNT; i++) {
        JS_FreeValueRT(rt, wc->globals[i]);
    }
    FOR_EACH_WC_VAL(wc, WC_FREE_ONE, rt);
    if (wc->console_state) {
        jam_web_console_state_free(wc->console_state);
        wc->console_state = NULL;
    }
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
    static const JSClassDef kResp  = { .class_name = "Response" };

    memset(out_cls, 0, sizeof(*out_cls));
    JS_NewClassID(rt, &out_cls->cache);
    JS_NewClassID(rt, &out_cls->dom_exception);
    JS_NewClassID(rt, &out_cls->text_encoder);
    JS_NewClassID(rt, &out_cls->text_decoder);
    JS_NewClassID(rt, &out_cls->url);
    JS_NewClassID(rt, &out_cls->url_search_params);
    JS_NewClassID(rt, &out_cls->form_data);
    JS_NewClassID(rt, &out_cls->pair_iter);
    JS_NewClassID(rt, &out_cls->response);

    if (JS_NewClass(rt, out_cls->cache, &kCache) < 0 ||
        JS_NewClass(rt, out_cls->dom_exception, &kDom) < 0 ||
        JS_NewClass(rt, out_cls->text_encoder, &kTe) < 0 ||
        JS_NewClass(rt, out_cls->text_decoder, &kTd) < 0 ||
        JS_NewClass(rt, out_cls->url, &kUrl) < 0 ||
        JS_NewClass(rt, out_cls->url_search_params, &kUsp) < 0 ||
        JS_NewClass(rt, out_cls->form_data, &kFd) < 0 ||
        JS_NewClass(rt, out_cls->pair_iter, &kIter) < 0 ||
        JS_NewClass(rt, out_cls->response, &kResp) < 0) {
        return -1;
    }
    if (jam_crypto_init() != 0) {
        return -1;
    }
    if (jam_web_events_init_runtime(rt, out_cls) != 0) {
        return -1;
    }
    if (jam_web_abort_init_runtime(rt, out_cls) != 0) {
        return -1;
    }
    if (jam_web_perf_init_runtime(rt, out_cls) != 0) {
        return -1;
    }
    if (jam_web_node_init_runtime(rt, out_cls) != 0) {
        return -1;
    }
    if (jam_web_crypto_init_runtime(rt, out_cls) != 0) {
        return -1;
    }
    if (jam_web_streams_init_runtime(rt, out_cls) != 0) {
        return -1;
    }
    if (jam_web_encoding_streams_init_runtime(rt, out_cls) != 0) {
        return -1;
    }
    return 0;
}

const JamWebClasses *jam_web_get_cls(JSContext *ctx) {
    return jam_qjs_web_classes(ctx);
}

JamWebCtx *jam_web_get_ctx(JSContext *ctx) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls) return NULL;
    JSValue proto = JS_GetClassProto(ctx, cls->cache);
    JamWebCtx *wc = (JamWebCtx *)JS_GetOpaque(proto, cls->cache);
    JS_FreeValue(ctx, proto);
    return wc;
}


static JSValue build_global(JSContext *ctx, JamWebCtx *wc, int gid);

JSValue jam_web_get_cached_global(JSContext *ctx, int gid) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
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

JSValue jam_web_get_cached_proto(JSContext *ctx, int gid) {
    JSValue ctor = jam_web_get_cached_global(ctx, gid);
    if (JS_IsException(ctor)) return JS_EXCEPTION;
    JSValue proto = JS_GetPropertyStr(ctx, ctor, "prototype");
    JS_FreeValue(ctx, ctor);
    return proto;
}

JSValue jam_web_resolve_subclass_proto(JSContext *ctx, JSValueConst new_target, int gid) {
    JSValue def_proto = jam_web_get_cached_proto(ctx, gid);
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

bool jam_web_require_args(JSContext *ctx, int argc, int min, const char *prefix) {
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

int jam_web_check_dict(JSContext *ctx, JSValueConst v, const char *label) {
    if (JS_IsUndefined(v) || JS_IsNull(v)) return 0;
    if (is_obj_or_fn(ctx, v)) return 1;
    JS_ThrowTypeError(ctx, "%s must be an object", label);
    return -1;
}

/* ---- WebIDL string conversions (single coercion, zero double toString()) ---- */

bool jam_web_str_to_usv(JSContext *ctx, JSValueConst v, uint8_t **out_buf, size_t *out_len, bool *out_replaced, JSValue *out_sv) {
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

bool jam_web_str_to_utf16le(JSContext *ctx, JSValueConst v, uint8_t **out_buf, size_t *out_len) {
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
        JamWebCtx *wc = jam_web_get_ctx(ctx);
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

bool jam_web_is_buffer_source(JSContext *ctx, JSValueConst v) {
    if (!JS_IsObject(v)) return false;
    if (JS_IsDataView(v)) return true;
    uint8_t *p = NULL;
    size_t l = 0;
    return extract_buf(ctx, v, 0, &p, &l) != -3;
}

/* ---- DOMException (WebIDL §2.8) ---- */

static JSDomException *find_dom_exception(JSContext *ctx, JSValueConst this_val) {
    if (!JS_IsObject(this_val)) return NULL;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!cls || !wc) return NULL;
    JSValue box = JS_Call(ctx, wc->wm_get, wc->dom_exc_map, 1, &this_val);
    if (JS_IsException(box)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return NULL;
    }
    JSDomException *d = (JSDomException *)JS_GetOpaque(box, cls->dom_exception);
    JS_FreeValue(ctx, box);
    return d;
}

static JSDomException *unwrap_dom_exception(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!cls || !wc) {
        JS_ThrowInternalError(ctx, "web context missing");
        return NULL;
    }
    JSDomException *d = find_dom_exception(ctx, this_val);
    if (!d) {
        JS_ThrowTypeError(ctx, "Illegal invocation");
        return NULL;
    }
    return d;
}

static JSValue new_dom_exception_ex(
    JSContext *ctx,
    JSValueConst new_target,
    int gid,
    JSValue name,
    JSValue message,
    JSValue requested,
    JSValue quota,
    uint32_t code,
    uint8_t is_quota
) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!cls || !wc) {
        JS_FreeValue(ctx, name);
        JS_FreeValue(ctx, message);
        JS_FreeValue(ctx, requested);
        JS_FreeValue(ctx, quota);
        return JS_ThrowInternalError(ctx, "web context missing");
    }
    JSValue proto = jam_web_resolve_subclass_proto(ctx, new_target, gid);
    if (JS_IsException(proto)) {
        JS_FreeValue(ctx, name);
        JS_FreeValue(ctx, message);
        JS_FreeValue(ctx, requested);
        JS_FreeValue(ctx, quota);
        return JS_EXCEPTION;
    }
    JSValue obj = JS_NewError(ctx);
    if (JS_IsException(obj)) {
        JS_FreeValue(ctx, proto);
        JS_FreeValue(ctx, name);
        JS_FreeValue(ctx, message);
        JS_FreeValue(ctx, requested);
        JS_FreeValue(ctx, quota);
        return JS_EXCEPTION;
    }
    if (JS_SetPrototype(ctx, obj, proto) < 0) {
        JS_FreeValue(ctx, proto);
        JS_FreeValue(ctx, obj);
        JS_FreeValue(ctx, name);
        JS_FreeValue(ctx, message);
        JS_FreeValue(ctx, requested);
        JS_FreeValue(ctx, quota);
        return JS_EXCEPTION;
    }
    JS_FreeValue(ctx, proto);

    JSValue box = JS_NewObjectProtoClass(ctx, JS_NULL, cls->dom_exception);
    if (JS_IsException(box)) {
        JS_FreeValue(ctx, obj);
        JS_FreeValue(ctx, name);
        JS_FreeValue(ctx, message);
        JS_FreeValue(ctx, requested);
        JS_FreeValue(ctx, quota);
        return JS_EXCEPTION;
    }
    JSDomException *d = (JSDomException *)js_mallocz(ctx, sizeof(*d));
    if (!d) {
        JS_FreeValue(ctx, box);
        JS_FreeValue(ctx, obj);
        JS_FreeValue(ctx, name);
        JS_FreeValue(ctx, message);
        JS_FreeValue(ctx, requested);
        JS_FreeValue(ctx, quota);
        return JS_ThrowOutOfMemory(ctx);
    }
    d->name = name;
    d->message = message;
    d->requested = requested;
    d->quota = quota;
    d->code = code;
    d->is_quota = is_quota;
    JS_SetOpaque(box, d);

    JSValueConst args[2] = { obj, box };
    JSValue sret = JS_Call(ctx, wc->wm_set, wc->dom_exc_map, 2, args);
    JS_FreeValue(ctx, box);
    if (JS_IsException(sret)) {
        JS_FreeValue(ctx, obj);
        return JS_EXCEPTION;
    }
    JS_FreeValue(ctx, sret);
    return obj;
}

static JSValue new_dom_exception_obj(JSContext *ctx, JSValueConst new_target, JSValue name, JSValue message, uint32_t code) {
    return new_dom_exception_ex(ctx, new_target, GID_DOM_EXCEPTION, name, message, JS_UNDEFINED, JS_UNDEFINED, code, 0u);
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
    JSDomException *d = unwrap_dom_exception(ctx, this_val);
    if (!d) return JS_EXCEPTION;
    if (!d->is_quota) return JS_ThrowTypeError(ctx, "Illegal invocation");
    return JS_DupValue(ctx, d->requested);
}

static JSValue quota_exc_get_quota(JSContext *ctx, JSValueConst this_val) {
    JSDomException *d = unwrap_dom_exception(ctx, this_val);
    if (!d) return JS_EXCEPTION;
    if (!d->is_quota) return JS_ThrowTypeError(ctx, "Illegal invocation");
    return JS_DupValue(ctx, d->quota);
}

static JSValue new_quota_exceeded_obj(JSContext *ctx, JSValueConst new_target, JSValue msg, JSValue requested, JSValue quota) {
    JSValue n = JS_NewString(ctx, "QuotaExceededError");
    if (JS_IsException(n)) {
        JS_FreeValue(ctx, msg);
        JS_FreeValue(ctx, requested);
        JS_FreeValue(ctx, quota);
        return JS_EXCEPTION;
    }
    return new_dom_exception_ex(ctx, new_target, GID_QUOTA_EXCEEDED_ERROR, n, msg, requested, quota, 22u, 1u);
}

bool jam_web_is_dom_exception(JSContext *ctx, JSValueConst val) {
    return find_dom_exception(ctx, val) != NULL;
}

JSValue jam_web_clone_dom_exception(JSContext *ctx, JSValueConst val) {
    JSDomException *d = find_dom_exception(ctx, val);
    if (!d) return jam_web_throw_dom_exception(ctx, "DOMException is invalid", "DataCloneError");
    JSValue msg = JS_DupValue(ctx, d->message);
    if (d->is_quota) {
        JSValue req = JS_DupValue(ctx, d->requested);
        JSValue quota = JS_DupValue(ctx, d->quota);
        return new_quota_exceeded_obj(ctx, JS_UNDEFINED, msg, req, quota);
    }
    JSValue name = JS_DupValue(ctx, d->name);
    return new_dom_exception_obj(ctx, JS_UNDEFINED, name, msg, d->code);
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
        JamWebCtx *wc = jam_web_get_ctx(ctx);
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
            JamWebCtx *wc = jam_web_get_ctx(ctx);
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
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    return wc ? wc->crypto_store : NULL;
}

JSValue jam_web_sym_tag(JSContext *ctx) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    return wc ? wc->sym_tag : JS_UNDEFINED;
}

JSValue jam_web_u8_ctor(JSContext *ctx) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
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
    JSDomException *d = unwrap_dom_exception(ctx, this_val);
    return d ? JS_DupValue(ctx, d->name) : JS_EXCEPTION;
}

static JSValue dom_exc_get_msg(JSContext *ctx, JSValueConst this_val) {
    JSDomException *d = unwrap_dom_exception(ctx, this_val);
    return d ? JS_DupValue(ctx, d->message) : JS_EXCEPTION;
}

static JSValue dom_exc_get_code(JSContext *ctx, JSValueConst this_val) {
    JSDomException *d = unwrap_dom_exception(ctx, this_val);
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
    return jam_web_build_class_ctor(ctx, "DOMException", 0, dom_exc_ctor, JS_UNDEFINED, wc->err_proto,
                            kDomExcProto, sizeof(kDomExcProto) / sizeof(kDomExcProto[0]),
                            kDomExcCtor, sizeof(kDomExcCtor) / sizeof(kDomExcCtor[0]));
}

static JSValue build_quota_exceeded_error(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    JSValue dom_ctor = jam_web_get_cached_global(ctx, GID_DOM_EXCEPTION);
    if (JS_IsException(dom_ctor)) return JS_EXCEPTION;
    JSValue dom_proto = JS_GetPropertyStr(ctx, dom_ctor, "prototype");
    if (JS_IsException(dom_proto)) { JS_FreeValue(ctx, dom_ctor); return JS_EXCEPTION; }
    static const JSCFunctionListEntry kQuotaProto[] = {
        JS_CGETSET_DEF2("requested", quota_exc_get_requested, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CGETSET_DEF2("quota", quota_exc_get_quota, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "QuotaExceededError", JS_PROP_CONFIGURABLE),
    };
    JSValue ctor = jam_web_build_class_ctor(ctx, "QuotaExceededError", 0, quota_exc_ctor, dom_ctor, dom_proto,
                                    kQuotaProto, sizeof(kQuotaProto) / sizeof(kQuotaProto[0]), NULL, 0);
    JS_FreeValue(ctx, dom_proto);
    JS_FreeValue(ctx, dom_ctor);
    return ctor;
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
    bool is_rs_body = argc >= 1 && jam_web_is_readable_stream(ctx, argv[0]) != 0;
    JSValue body = is_rs_body
        ? JS_DupValue(ctx, argv[0])
        : ((argc >= 1 && !JS_IsUndefined(argv[0]) && !JS_IsNull(argv[0]))
            ? JS_ToString(ctx, argv[0]) : JS_NewString(ctx, ""));
    if (JS_IsException(body)) return JS_EXCEPTION;

    double status = 200.0;
    JSValue ct = JS_NewString(ctx, is_rs_body ? "application/octet-stream" : "application/json; charset=utf-8");
    if (JS_IsException(ct)) { JS_FreeValue(ctx, body); return JS_EXCEPTION; }

    if (argc >= 2) {
        int has_init = jam_web_check_dict(ctx, argv[1], "init");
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

    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls) { JS_FreeValue(ctx, body); JS_FreeValue(ctx, ct); return JS_ThrowInternalError(ctx, "web context missing"); }
    JSValue proto = jam_web_resolve_subclass_proto(ctx, new_target, GID_RESPONSE);
    if (JS_IsException(proto)) { JS_FreeValue(ctx, body); JS_FreeValue(ctx, ct); return JS_EXCEPTION; }
    JSValue obj = JS_NewObjectProtoClass(ctx, proto, cls->response);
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
    return jam_web_build_class_ctor(ctx, "Response", 0, resp_ctor, JS_UNDEFINED, JS_UNDEFINED, NULL, 0, NULL, 0);
}

/* ---- Global builder, lazy accessors & context install ---- */

static JSValue build_global(JSContext *ctx, JamWebCtx *wc, int gid) {
    switch (gid) {
    case GID_DOM_EXCEPTION:     return build_dom_exception(ctx, wc);
    case GID_QUOTA_EXCEEDED_ERROR: return build_quota_exceeded_error(ctx, wc);
    case GID_ATOB:              return JS_NewCFunction(ctx, jam_web_fn_atob, "atob", 1);
    case GID_BTOA:              return JS_NewCFunction(ctx, jam_web_fn_btoa, "btoa", 1);
    case GID_TEXT_ENCODER:      return jam_web_build_text_encoder(ctx, wc);
    case GID_TEXT_DECODER:      return jam_web_build_text_decoder(ctx, wc);
    case GID_URL_SEARCH_PARAMS: return jam_web_build_url_search_params(ctx, wc);
    case GID_URL:               return jam_web_build_url(ctx, wc);
    case GID_FORM_DATA:         return jam_web_build_form_data(ctx, wc);
    case GID_BUFFER:            return jam_web_build_buffer(ctx, wc);
    case GID_RESPONSE:          return build_response(ctx, wc);
    case GID_CRYPTO:            return jam_web_build_crypto_instance(ctx);
    case GID_CRYPTO_CTOR:       return jam_web_build_crypto_ctor(ctx);
    case GID_SUBTLE_CRYPTO:     return jam_web_build_subtle_ctor(ctx);
    case GID_CRYPTO_KEY:        return jam_web_build_crypto_key_ctor(ctx);
    case GID_STRUCTURED_CLONE:  return JS_NewCFunction(ctx, jam_web_fn_structured_clone, "structuredClone", 1);
    case GID_EVENT:             return jam_web_build_event(ctx, wc);
    case GID_CUSTOM_EVENT:      return jam_web_build_custom_event(ctx, wc);
    case GID_ERROR_EVENT:       return jam_web_build_error_event(ctx, wc);
    case GID_MESSAGE_EVENT:     return jam_web_build_message_event(ctx, wc);
    case GID_EVENT_TARGET:      return jam_web_build_event_target(ctx, wc);
    case GID_ABORT_CONTROLLER:  return jam_web_build_abort_controller(ctx, wc);
    case GID_ABORT_SIGNAL:      return jam_web_build_abort_signal(ctx, wc);
    case GID_PERFORMANCE_CTOR:  return jam_web_build_performance_ctor(ctx, wc);
    case GID_PERFORMANCE:       return jam_web_build_performance_instance(ctx, wc);
    case GID_SET_TIMEOUT:       return JS_NewCFunction(ctx, jam_web_fn_set_timeout, "setTimeout", 1);
    case GID_CLEAR_TIMEOUT:     return JS_NewCFunction(ctx, jam_web_fn_clear_timeout, "clearTimeout", 0);
    case GID_SET_INTERVAL:      return JS_NewCFunction(ctx, jam_web_fn_set_interval, "setInterval", 1);
    case GID_CLEAR_INTERVAL:    return JS_NewCFunction(ctx, jam_web_fn_clear_interval, "clearInterval", 0);
    case GID_QUEUE_MICROTASK:   return JS_NewCFunction(ctx, jam_web_fn_queue_microtask, "queueMicrotask", 1);
    case GID_REPORT_ERROR:            return JS_NewCFunction(ctx, jam_web_fn_report_error, "reportError", 1);
    case GID_CONSOLE:                 return jam_web_build_console(ctx, wc);
    case GID_READABLE_STREAM:         return jam_web_build_readable_stream(ctx, wc);
    case GID_RS_DEFAULT_READER:       return jam_web_build_rs_default_reader(ctx, wc);
    case GID_RS_BYOB_READER:          return jam_web_build_rs_byob_reader(ctx, wc);
    case GID_RS_DEFAULT_CONTROLLER:   return jam_web_build_rs_default_controller(ctx, wc);
    case GID_RS_BYTE_CONTROLLER:      return jam_web_build_rs_byte_controller(ctx, wc);
    case GID_RS_BYOB_REQUEST:         return jam_web_build_rs_byob_request(ctx, wc);
    case GID_WRITABLE_STREAM:         return jam_web_build_writable_stream(ctx, wc);
    case GID_WS_DEFAULT_WRITER:       return jam_web_build_ws_default_writer(ctx, wc);
    case GID_WS_DEFAULT_CONTROLLER:   return jam_web_build_ws_default_controller(ctx, wc);
    case GID_TRANSFORM_STREAM:        return jam_web_build_transform_stream(ctx, wc);
    case GID_TS_DEFAULT_CONTROLLER:   return jam_web_build_ts_default_controller(ctx, wc);
    case GID_BYTE_LENGTH_QS:          return jam_web_build_byte_length_qs(ctx, wc);
    case GID_COUNT_QS:                return jam_web_build_count_qs(ctx, wc);
    case GID_TEXT_ENCODER_STREAM:     return jam_web_build_text_encoder_stream(ctx, wc);
    case GID_TEXT_DECODER_STREAM:     return jam_web_build_text_decoder_stream(ctx, wc);
    case GID_PROCESS:                 return jam_web_build_process(ctx, wc);
    case GID_SET_IMMEDIATE:           return JS_NewCFunction(ctx, jam_node_fn_set_immediate, "setImmediate", 1);
    case GID_CLEAR_IMMEDIATE:         return JS_NewCFunction(ctx, jam_node_fn_clear_immediate, "clearImmediate", 1);
    default:                          return JS_ThrowInternalError(ctx, "invalid web global");
    }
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

static JSValue crypto_global_get(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    return jam_web_get_cached_global(ctx, GID_CRYPTO);
}

static JSValue perf_global_get(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    return jam_web_get_cached_global(ctx, GID_PERFORMANCE);
}

static JSValue perf_global_set(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    JSValue val = argc > 0 ? JS_DupValue(ctx, argv[0]) : JS_UNDEFINED;
    JSAtom at = JS_NewAtom(ctx, "performance");
    if (at == JS_ATOM_NULL) { JS_FreeValue(ctx, val); return JS_EXCEPTION; }
    int rc = JS_DefinePropertyValue(ctx, this_val, at, val, JS_PROP_C_W_E);
    JS_FreeAtom(ctx, at);
    return rc < 0 ? JS_EXCEPTION : JS_UNDEFINED;
}

static void init_web_ctx_undef(JamWebCtx *wc) {
    for (int i = 0; i < GID_COUNT; i++) {
        wc->globals[i] = JS_UNDEFINED;
    }
    wc->usp_iter_proto = JS_UNDEFINED;
    wc->fd_iter_proto = JS_UNDEFINED;
    wc->sym_iter = JS_UNDEFINED;
    wc->sym_tag = JS_UNDEFINED;
    wc->err_ctor = JS_UNDEFINED;
    wc->err_proto = JS_UNDEFINED;
    wc->wm_get = JS_UNDEFINED;
    wc->wm_set = JS_UNDEFINED;
    wc->dom_exc_map = JS_UNDEFINED;
    wc->u8_ctor = JS_UNDEFINED;
    wc->u8_proto = JS_UNDEFINED;
    wc->ta_buf_get = JS_UNDEFINED;
    wc->iter_proto = JS_UNDEFINED;
    wc->dv_buf_get = JS_UNDEFINED;
    wc->dv_off_get = JS_UNDEFINED;
    wc->dv_len_get = JS_UNDEFINED;
    wc->obj_ctor = JS_UNDEFINED;
    wc->ab_ctor = JS_UNDEFINED;
    wc->ab_detached_get = JS_UNDEFINED;
    wc->ab_resizable_get = JS_UNDEFINED;
    wc->ab_maxlen_get = JS_UNDEFINED;
    wc->ab_len_get = JS_UNDEFINED;
    wc->dv_ctor = JS_UNDEFINED;
    wc->date_ctor = JS_UNDEFINED;
    wc->date_get_time = JS_UNDEFINED;
    wc->re_ctor = JS_UNDEFINED;
    wc->re_src_get = JS_UNDEFINED;
    wc->re_flags_get = JS_UNDEFINED;
    wc->map_ctor = JS_UNDEFINED;
    wc->map_entries = JS_UNDEFINED;
    wc->map_set = JS_UNDEFINED;
    wc->set_ctor = JS_UNDEFINED;
    wc->set_values = JS_UNDEFINED;
    wc->set_add = JS_UNDEFINED;
    wc->bool_ctor = JS_UNDEFINED;
    wc->bool_val = JS_UNDEFINED;
    wc->num_ctor = JS_UNDEFINED;
    wc->num_val = JS_UNDEFINED;
    wc->str_ctor = JS_UNDEFINED;
    wc->str_val = JS_UNDEFINED;
    wc->bi_val = JS_UNDEFINED;
    for (int i = 0; i < 8; i++) wc->err_ctors[i] = JS_UNDEFINED;
    wc->et_map = JS_UNDEFINED;
    wc->ev_is_trusted_get = JS_UNDEFINED;
    wc->ee_map = JS_UNDEFINED;
    wc->sym_error_monitor = JS_UNDEFINED;
    wc->sym_capture_rej = JS_UNDEFINED;
    wc->sym_promisify_custom = JS_UNDEFINED;
    wc->sym_inspect_custom = JS_UNDEFINED;
    wc->sym_dispose = JS_UNDEFINED;
    wc->sym_to_string = JS_UNDEFINED;
    wc->promise_ctor = JS_UNDEFINED;
    wc->promise_resolve = JS_UNDEFINED;
    wc->promise_then = JS_UNDEFINED;
    wc->proxy_ctor = JS_UNDEFINED;
    wc->reflect_apply = JS_UNDEFINED;
    wc->reflect_construct = JS_UNDEFINED;
    wc->util_inspect_default_opts = JS_UNDEFINED;
    wc->util_inspect_styles = JS_UNDEFINED;
    wc->util_inspect_colors = JS_UNDEFINED;
    wc->util_types_obj = JS_UNDEFINED;
    wc->null_proto_ctor_map = JS_UNDEFINED;
    wc->node_test_state = JS_UNDEFINED;
    wc->async_iter_proto = JS_UNDEFINED;
    wc->rs_async_iter_proto = JS_UNDEFINED;
    wc->req_proto = JS_UNDEFINED;
    wc->blqs_size_fn = JS_UNDEFINED;
    wc->cqs_size_fn = JS_UNDEFINED;
    wc->rs_values_fn = JS_UNDEFINED;
    wc->ee_ctor = JS_UNDEFINED;
    wc->next_tick_queue = JS_UNDEFINED;
    wc->uncaught_exc_cb = JS_UNDEFINED;
    wc->assertion_error_ctor = JS_UNDEFINED;
    wc->assert_ns = JS_UNDEFINED;
    wc->assert_strict_ns = JS_UNDEFINED;
    wc->timers_promises_obj = JS_UNDEFINED;
    wc->ee_default_max_listeners = 10u;
    wc->inspect_active_depth = 0u;
    wc->inspect_max_bytes = 50u;
    wc->process_exit_code = 0;
    wc->process_has_exit_code = 0u;
    wc->next_tick_scheduled = 0u;
    wc->console_state = NULL;
    wc->crypto_store = NULL;
}

static JSValue jam_web_object_set_proto_wrap(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)magic;
    JSValue orig = fd[0];
    if (argc >= 2 && JS_IsNull(argv[1]) && JS_IsObject(argv[0])) {
        JamWebCtx *wc = jam_web_get_ctx(ctx);
        if (wc && !JS_IsUndefined(wc->null_proto_ctor_map)) {
            JSValue ctor = JS_GetPropertyStr(ctx, argv[0], "constructor");
            if (!JS_IsException(ctor) && is_obj_or_fn(ctx, ctor)) {
                JSValue nm = JS_GetPropertyStr(ctx, ctor, "name");
                if (!JS_IsException(nm) && JS_IsString(nm)) {
                    const char *ns = JS_ToCString(ctx, nm);
                    if (ns && ns[0] != '\0' && strcmp(ns, "Object") != 0) {
                        JSValue args[2] = { argv[0], nm };
                        JSValue r = JS_Call(ctx, wc->wm_set, wc->null_proto_ctor_map, 2, args);
                        if (JS_IsException(r)) JS_FreeValue(ctx, JS_GetException(ctx));
                        else JS_FreeValue(ctx, r);
                    }
                    if (ns) JS_FreeCString(ctx, ns);
                    else if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
                } else if (JS_HasException(ctx)) {
                    JS_FreeValue(ctx, JS_GetException(ctx));
                }
                JS_FreeValue(ctx, nm);
            } else if (JS_HasException(ctx)) {
                JS_FreeValue(ctx, JS_GetException(ctx));
            }
            JS_FreeValue(ctx, ctor);
        }
    }
    return JS_Call(ctx, orig, this_val, argc, argv);
}

int jam_qjs_install_web_globals(JSContext *ctx) {
    if (!ctx) return 0;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls) return -1;

    JamWebCtx *wc = (JamWebCtx *)js_mallocz(ctx, sizeof(*wc));
    if (!wc) return -2;
    init_web_ctx_undef(wc);
    wc->crypto_store = jam_web_crypto_store_new();
    if (!wc->crypto_store) {
        js_free(ctx, wc);
        return -2;
    }
    wc->console_state = jam_web_console_state_new();
    if (!wc->console_state) {
        jam_web_crypto_store_free(wc->crypto_store);
        js_free(ctx, wc);
        return -2;
    }
    const JamHostApi *hapi = jam_host_api_default();
    wc->perf_origin_mono_ns = (hapi && hapi->clock_monotonic_ns) ? hapi->clock_monotonic_ns() : 0u;
    wc->perf_time_origin_ms = (hapi && hapi->clock_wall_ms) ? (double)hapi->clock_wall_ms() : 0.0;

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
    if (JS_IsException(sym)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        JS_FreeValue(ctx, g);
        return -3;
    }
    wc->sym_iter = JS_GetPropertyStr(ctx, sym, "iterator");
    wc->sym_tag = JS_GetPropertyStr(ctx, sym, "toStringTag");
    wc->sym_dispose = JS_GetPropertyStr(ctx, sym, "dispose");
    JSValue sym_proto = JS_GetPropertyStr(ctx, sym, "prototype");
    if (!JS_IsException(sym_proto)) {
        wc->sym_to_string = JS_GetPropertyStr(ctx, sym_proto, "toString");
        JS_FreeValue(ctx, sym_proto);
    } else {
        JS_FreeValue(ctx, JS_GetException(ctx));
        wc->sym_to_string = JS_UNDEFINED;
    }
    JSValue sym_for = JS_GetPropertyStr(ctx, sym, "for");
    if (JS_IsFunction(ctx, sym_for)) {
        JSValue k1 = JS_NewString(ctx, "nodejs.events.errorMonitor");
        wc->sym_error_monitor = JS_IsException(k1) ? JS_EXCEPTION : JS_Call(ctx, sym_for, sym, 1, &k1);
        JS_FreeValue(ctx, k1);
        JSValue k2 = JS_NewString(ctx, "nodejs.rejection");
        wc->sym_capture_rej = JS_IsException(k2) ? JS_EXCEPTION : JS_Call(ctx, sym_for, sym, 1, &k2);
        JS_FreeValue(ctx, k2);
        JSValue k3 = JS_NewString(ctx, "nodejs.util.promisify.custom");
        wc->sym_promisify_custom = JS_IsException(k3) ? JS_EXCEPTION : JS_Call(ctx, sym_for, sym, 1, &k3);
        JS_FreeValue(ctx, k3);
        JSValue k4 = JS_NewString(ctx, "nodejs.util.inspect.custom");
        wc->sym_inspect_custom = JS_IsException(k4) ? JS_EXCEPTION : JS_Call(ctx, sym_for, sym, 1, &k4);
        JS_FreeValue(ctx, k4);
    } else if (JS_IsException(sym_for)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
    }
    JS_FreeValue(ctx, sym_for);
    JS_FreeValue(ctx, sym);

    wc->promise_ctor = JS_GetPropertyStr(ctx, g, "Promise");
    if (!JS_IsException(wc->promise_ctor)) {
        wc->promise_resolve = JS_GetPropertyStr(ctx, wc->promise_ctor, "resolve");
        JSValue prom_proto = JS_GetPropertyStr(ctx, wc->promise_ctor, "prototype");
        if (!JS_IsException(prom_proto)) {
            wc->promise_then = JS_GetPropertyStr(ctx, prom_proto, "then");
            JS_FreeValue(ctx, prom_proto);
        } else {
            wc->promise_then = JS_EXCEPTION;
        }
    }
    wc->proxy_ctor = JS_GetPropertyStr(ctx, g, "Proxy");
    JSValue reflect_obj = JS_GetPropertyStr(ctx, g, "Reflect");
    if (!JS_IsException(reflect_obj)) {
        wc->reflect_apply = JS_GetPropertyStr(ctx, reflect_obj, "apply");
        wc->reflect_construct = JS_GetPropertyStr(ctx, reflect_obj, "construct");
        JS_FreeValue(ctx, reflect_obj);
    } else {
        wc->reflect_apply = JS_EXCEPTION;
        wc->reflect_construct = JS_EXCEPTION;
    }

    if (JS_IsException(wc->sym_iter) || JS_IsException(wc->sym_tag) ||
        JS_IsException(wc->sym_dispose) || JS_IsException(wc->sym_to_string) ||
        JS_IsException(wc->sym_error_monitor) || JS_IsException(wc->sym_capture_rej) ||
        JS_IsException(wc->sym_promisify_custom) || JS_IsException(wc->sym_inspect_custom) ||
        JS_IsException(wc->promise_ctor) || JS_IsException(wc->promise_resolve) ||
        JS_IsException(wc->promise_then) || JS_IsException(wc->proxy_ctor) ||
        JS_IsException(wc->reflect_apply) || JS_IsException(wc->reflect_construct)) {
        if (JS_IsException(wc->sym_iter)) wc->sym_iter = JS_UNDEFINED;
        if (JS_IsException(wc->sym_tag)) wc->sym_tag = JS_UNDEFINED;
        if (JS_IsException(wc->sym_dispose)) wc->sym_dispose = JS_UNDEFINED;
        if (JS_IsException(wc->sym_to_string)) wc->sym_to_string = JS_UNDEFINED;
        if (JS_IsException(wc->sym_error_monitor)) wc->sym_error_monitor = JS_UNDEFINED;
        if (JS_IsException(wc->sym_capture_rej)) wc->sym_capture_rej = JS_UNDEFINED;
        if (JS_IsException(wc->sym_promisify_custom)) wc->sym_promisify_custom = JS_UNDEFINED;
        if (JS_IsException(wc->sym_inspect_custom)) wc->sym_inspect_custom = JS_UNDEFINED;
        if (JS_IsException(wc->promise_ctor)) wc->promise_ctor = JS_UNDEFINED;
        if (JS_IsException(wc->promise_resolve)) wc->promise_resolve = JS_UNDEFINED;
        if (JS_IsException(wc->promise_then)) wc->promise_then = JS_UNDEFINED;
        if (JS_IsException(wc->proxy_ctor)) wc->proxy_ctor = JS_UNDEFINED;
        if (JS_IsException(wc->reflect_apply)) wc->reflect_apply = JS_UNDEFINED;
        if (JS_IsException(wc->reflect_construct)) wc->reflect_construct = JS_UNDEFINED;
        if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
        JS_FreeValue(ctx, g);
        return -3;
    }

    wc->err_ctor = JS_GetPropertyStr(ctx, g, "Error");
    wc->err_proto = JS_GetPropertyStr(ctx, wc->err_ctor, "prototype");

    JSValue wm_ctor = JS_GetPropertyStr(ctx, g, "WeakMap");
    JSValue wm_proto = JS_GetPropertyStr(ctx, wm_ctor, "prototype");
    wc->wm_get = JS_GetPropertyStr(ctx, wm_proto, "get");
    wc->wm_set = JS_GetPropertyStr(ctx, wm_proto, "set");
    wc->dom_exc_map = JS_CallConstructor(ctx, wm_ctor, 0, NULL);
    wc->et_map = JS_CallConstructor(ctx, wm_ctor, 0, NULL);
    wc->ee_map = JS_CallConstructor(ctx, wm_ctor, 0, NULL);
    wc->null_proto_ctor_map = JS_CallConstructor(ctx, wm_ctor, 0, NULL);
    JS_FreeValue(ctx, wm_proto);
    JS_FreeValue(ctx, wm_ctor);
    if (JS_IsException(wc->dom_exc_map) || JS_IsException(wc->et_map) || JS_IsException(wc->ee_map) || JS_IsException(wc->null_proto_ctor_map)) {
        if (JS_IsException(wc->dom_exc_map)) wc->dom_exc_map = JS_UNDEFINED;
        if (JS_IsException(wc->et_map)) wc->et_map = JS_UNDEFINED;
        if (JS_IsException(wc->ee_map)) wc->ee_map = JS_UNDEFINED;
        if (JS_IsException(wc->null_proto_ctor_map)) wc->null_proto_ctor_map = JS_UNDEFINED;
        JS_FreeValue(ctx, g);
        return -3;
    }

    /* Track constructor name across Object.setPrototypeOf(x, null) for util.inspect parity. */
    {
        JSValue obj_c = JS_GetPropertyStr(ctx, g, "Object");
        if (JS_IsObject(obj_c)) {
            JSValue orig_spo = JS_GetPropertyStr(ctx, obj_c, "setPrototypeOf");
            if (JS_IsFunction(ctx, orig_spo)) {
                JSValue wrap = JS_NewCFunctionData(ctx, jam_web_object_set_proto_wrap, 2, 0, 1, &orig_spo);
                if (!JS_IsException(wrap)) {
                    (void)JS_DefinePropertyValueStr(ctx, wrap, "name", JS_NewString(ctx, "setPrototypeOf"), JS_PROP_CONFIGURABLE);
                    (void)JS_DefinePropertyValueStr(ctx, obj_c, "setPrototypeOf", wrap, JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
                } else {
                    JS_FreeValue(ctx, JS_GetException(ctx));
                }
            } else if (JS_HasException(ctx)) {
                JS_FreeValue(ctx, JS_GetException(ctx));
            }
            JS_FreeValue(ctx, orig_spo);
        } else if (JS_HasException(ctx)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
        }
        JS_FreeValue(ctx, obj_c);
    }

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
    wc->dv_ctor = dv_ctor;

    /* Capture tamper-proof built-in constructors, methods, and class IDs for structuredClone(). */
    wc->obj_ctor = JS_GetPropertyStr(ctx, g, "Object");
    JSValue tmp_obj = JS_NewObject(ctx);
    wc->cid_object = JS_GetClassID(tmp_obj);
    JS_FreeValue(ctx, tmp_obj);

    wc->ab_ctor = JS_GetPropertyStr(ctx, g, "ArrayBuffer");
    JSValue ab_proto = JS_GetPropertyStr(ctx, wc->ab_ctor, "prototype");
    wc->ab_detached_get = cache_own_getter(ctx, ab_proto, "detached");
    wc->ab_resizable_get = cache_own_getter(ctx, ab_proto, "resizable");
    wc->ab_maxlen_get = cache_own_getter(ctx, ab_proto, "maxByteLength");
    wc->ab_len_get = cache_own_getter(ctx, ab_proto, "byteLength");
    JS_FreeValue(ctx, ab_proto);

    JSValue sab_ctor = JS_GetPropertyStr(ctx, g, "SharedArrayBuffer");
    if (JS_IsFunction(ctx, sab_ctor)) {
        JSValue z = JS_NewInt32(ctx, 0);
        JSValue tmp_sab = JS_CallConstructor(ctx, sab_ctor, 1, &z);
        JS_FreeValue(ctx, z);
        if (!JS_IsException(tmp_sab)) {
            wc->cid_sab = JS_GetClassID(tmp_sab);
        } else {
            JS_FreeValue(ctx, JS_GetException(ctx));
        }
        JS_FreeValue(ctx, tmp_sab);
    }
    JS_FreeValue(ctx, sab_ctor);

    wc->date_ctor = JS_GetPropertyStr(ctx, g, "Date");
    JSValue date_proto = JS_GetPropertyStr(ctx, wc->date_ctor, "prototype");
    wc->date_get_time = JS_GetPropertyStr(ctx, date_proto, "getTime");
    JS_FreeValue(ctx, date_proto);

    wc->re_ctor = JS_GetPropertyStr(ctx, g, "RegExp");
    JSValue re_proto = JS_GetPropertyStr(ctx, wc->re_ctor, "prototype");
    wc->re_src_get = cache_own_getter(ctx, re_proto, "source");
    wc->re_flags_get = cache_own_getter(ctx, re_proto, "flags");
    JS_FreeValue(ctx, re_proto);

    wc->map_ctor = JS_GetPropertyStr(ctx, g, "Map");
    JSValue map_proto = JS_GetPropertyStr(ctx, wc->map_ctor, "prototype");
    wc->map_entries = JS_GetPropertyStr(ctx, map_proto, "entries");
    wc->map_set = JS_GetPropertyStr(ctx, map_proto, "set");
    JS_FreeValue(ctx, map_proto);

    wc->set_ctor = JS_GetPropertyStr(ctx, g, "Set");
    JSValue set_proto = JS_GetPropertyStr(ctx, wc->set_ctor, "prototype");
    wc->set_values = JS_GetPropertyStr(ctx, set_proto, "values");
    wc->set_add = JS_GetPropertyStr(ctx, set_proto, "add");
    JS_FreeValue(ctx, set_proto);

    wc->bool_ctor = JS_GetPropertyStr(ctx, g, "Boolean");
    JSValue bool_proto = JS_GetPropertyStr(ctx, wc->bool_ctor, "prototype");
    wc->bool_val = JS_GetPropertyStr(ctx, bool_proto, "valueOf");
    JS_FreeValue(ctx, bool_proto);
    {
        JSValue t = JS_NewBool(ctx, 1);
        JSValue tmp = JS_CallConstructor(ctx, wc->bool_ctor, 1, &t);
        JS_FreeValue(ctx, t);
        if (!JS_IsException(tmp)) wc->cid_boolean = JS_GetClassID(tmp);
        else JS_FreeValue(ctx, JS_GetException(ctx));
        JS_FreeValue(ctx, tmp);
    }

    wc->num_ctor = JS_GetPropertyStr(ctx, g, "Number");
    JSValue num_proto = JS_GetPropertyStr(ctx, wc->num_ctor, "prototype");
    wc->num_val = JS_GetPropertyStr(ctx, num_proto, "valueOf");
    JS_FreeValue(ctx, num_proto);
    {
        JSValue z = JS_NewInt32(ctx, 0);
        JSValue tmp = JS_CallConstructor(ctx, wc->num_ctor, 1, &z);
        JS_FreeValue(ctx, z);
        if (!JS_IsException(tmp)) wc->cid_number = JS_GetClassID(tmp);
        else JS_FreeValue(ctx, JS_GetException(ctx));
        JS_FreeValue(ctx, tmp);
    }

    wc->str_ctor = JS_GetPropertyStr(ctx, g, "String");
    JSValue str_proto = JS_GetPropertyStr(ctx, wc->str_ctor, "prototype");
    wc->str_val = JS_GetPropertyStr(ctx, str_proto, "valueOf");
    JS_FreeValue(ctx, str_proto);
    {
        JSValue s = JS_NewString(ctx, "");
        JSValue tmp = JS_CallConstructor(ctx, wc->str_ctor, 1, &s);
        JS_FreeValue(ctx, s);
        if (!JS_IsException(tmp)) wc->cid_string = JS_GetClassID(tmp);
        else JS_FreeValue(ctx, JS_GetException(ctx));
        JS_FreeValue(ctx, tmp);
    }

    JSValue bi_ctor = JS_GetPropertyStr(ctx, g, "BigInt");
    JSValue bi_proto = JS_GetPropertyStr(ctx, bi_ctor, "prototype");
    wc->bi_val = JS_GetPropertyStr(ctx, bi_proto, "valueOf");
    JS_FreeValue(ctx, bi_proto);
    JS_FreeValue(ctx, bi_ctor);
    {
        JSValue bi_box = JS_Eval(ctx, "Object(0n)", 10, "<init>", JS_EVAL_TYPE_GLOBAL);
        if (!JS_IsException(bi_box)) wc->cid_bigint = JS_GetClassID(bi_box);
        else JS_FreeValue(ctx, JS_GetException(ctx));
        JS_FreeValue(ctx, bi_box);
    }
    {
        const char *sa_src = "(function(){'use strict';return arguments;})()";
        JSValue sa = JS_Eval(ctx, sa_src, strlen(sa_src), "<init>", JS_EVAL_TYPE_GLOBAL);
        if (!JS_IsException(sa)) wc->cid_args = JS_GetClassID(sa);
        else JS_FreeValue(ctx, JS_GetException(ctx));
        JS_FreeValue(ctx, sa);
        const char *ma_src = "(function(x){return arguments;})(0)";
        JSValue ma = JS_Eval(ctx, ma_src, strlen(ma_src), "<init>", JS_EVAL_TYPE_GLOBAL);
        if (!JS_IsException(ma)) wc->cid_mapped_args = JS_GetClassID(ma);
        else JS_FreeValue(ctx, JS_GetException(ctx));
        JS_FreeValue(ctx, ma);
    }
    static const char *const kErrNames[8] = {
        "Error", "EvalError", "RangeError", "ReferenceError",
        "SyntaxError", "TypeError", "URIError", "AggregateError",
    };
    for (int i = 0; i < 8; i++) {
        wc->err_ctors[i] = JS_GetPropertyStr(ctx, g, kErrNames[i]);
    }

    {
        const char *ag_src = "Object.getPrototypeOf(Object.getPrototypeOf((async function*(){})()))";
        JSValue aip = JS_Eval(ctx, ag_src, strlen(ag_src), "<init>", JS_EVAL_TYPE_GLOBAL);
        if (!JS_IsException(aip)) wc->async_iter_proto = aip;
        else { JS_FreeValue(ctx, JS_GetException(ctx)); wc->async_iter_proto = JS_UNDEFINED; }
    }

    /* Neutralize QuickJS-NG CallSite.prototype.getFunction() (matches V8 strict-mode policy). */
    JSValue prev_prep = JS_GetPropertyStr(ctx, wc->err_ctor, "prepareStackTrace");
    (void)JS_SetPropertyStr(ctx, wc->err_ctor, "prepareStackTrace",
                            JS_NewCFunction(ctx, callsite_cap, "", 2));
    JSValue trig_fn = JS_NewCFunction(ctx, callsite_trig, "", 0);
    JSValue tr = JS_Call(ctx, trig_fn, JS_UNDEFINED, 0, NULL);
    JS_FreeValue(ctx, tr);
    JS_FreeValue(ctx, trig_fn);
    (void)JS_SetPropertyStr(ctx, wc->err_ctor, "prepareStackTrace", prev_prep);

    /* Install spec-compliant own descriptors on globalThis. */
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
        int rc = 0;
        if (gid == GID_CRYPTO) {
            JSValue getter = JS_NewCFunction2(ctx, crypto_global_get, "get crypto", 0, JS_CFUNC_generic, 0);
            if (JS_IsException(getter)) {
                JS_FreeAtom(ctx, at);
                JS_FreeValue(ctx, g);
                return -3;
            }
            rc = JS_DefinePropertyGetSet(ctx, g, at, getter, JS_UNDEFINED, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE);
        } else if (gid == GID_PERFORMANCE) {
            JSValue getter = JS_NewCFunction2(ctx, perf_global_get, "get performance", 0, JS_CFUNC_generic, 0);
            JSValue setter = JS_NewCFunction2(ctx, perf_global_set, "set performance", 1, JS_CFUNC_generic, 0);
            if (JS_IsException(getter) || JS_IsException(setter)) {
                JS_FreeValue(ctx, getter);
                JS_FreeValue(ctx, setter);
                JS_FreeAtom(ctx, at);
                JS_FreeValue(ctx, g);
                return -3;
            }
            rc = JS_DefinePropertyGetSet(ctx, g, at, getter, setter, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE);
        } else {
            JSValue val = jam_web_get_cached_global(ctx, gid);
            if (JS_IsException(val)) {
                JS_FreeAtom(ctx, at);
                JS_FreeValue(ctx, g);
                if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
                return -3;
            }
            bool is_enum = (gid == GID_ATOB || gid == GID_BTOA || gid == GID_STRUCTURED_CLONE ||
                            gid == GID_SET_TIMEOUT || gid == GID_CLEAR_TIMEOUT ||
                            gid == GID_SET_INTERVAL || gid == GID_CLEAR_INTERVAL ||
                            gid == GID_QUEUE_MICROTASK || gid == GID_REPORT_ERROR ||
                            gid == GID_SET_IMMEDIATE || gid == GID_CLEAR_IMMEDIATE);
            int fl = is_enum ? JS_PROP_C_W_E : (JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
            rc = JS_DefinePropertyValue(ctx, g, at, val, fl);
        }
        JS_FreeAtom(ctx, at);
        if (rc < 0) {
            JS_FreeValue(ctx, g);
            if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
            return -3;
        }
    }
    /* Make globalThis inherit from EventTarget.prototype and accept listeners. */
    {
        JSValue et_proto = jam_web_get_cached_proto(ctx, GID_EVENT_TARGET);
        if (!JS_IsException(et_proto)) {
            (void)JS_SetPrototype(ctx, g, et_proto);
            JS_FreeValue(ctx, et_proto);
        } else if (JS_HasException(ctx)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
        }
        if (jam_web_et_register(ctx, g) != 0) {
            JS_FreeValue(ctx, g);
            return -3;
        }
    }
    jam_web_install_clock_and_random(ctx, wc, g);
    JS_FreeValue(ctx, g);
    return 0;
}
