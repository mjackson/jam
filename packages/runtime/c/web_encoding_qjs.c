#include "web_qjs_internal.h"

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* ---- atob / btoa (WHATWG HTML forgiving-base64) ---- */

JSValue jam_web_fn_btoa(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!jam_web_require_args(ctx, argc, 1, "")) return JS_EXCEPTION;
    uint8_t *u16 = NULL;
    size_t u16_len = 0;
    if (!jam_web_str_to_utf16le(ctx, argv[0], &u16, &u16_len)) return JS_EXCEPTION;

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
        : jam_web_throw_dom_exception(ctx, "The string to be encoded contains characters outside of the Latin1 range.", "InvalidCharacterError");
    if (buf != stack) js_free(ctx, buf);
    return ret;
}

JSValue jam_web_fn_atob(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!jam_web_require_args(ctx, argc, 1, "")) return JS_EXCEPTION;
    uint8_t *u16 = NULL;
    size_t u16_len = 0;
    if (!jam_web_str_to_utf16le(ctx, argv[0], &u16, &u16_len)) return JS_EXCEPTION;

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
        : jam_web_throw_dom_exception(ctx, "The string to be decoded is not correctly encoded.", "InvalidCharacterError");
    if (buf != stack) js_free(ctx, buf);
    return ret;
}

/* ---- TextEncoder (WHATWG Encoding §7.2) ---- */

static JSValue te_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls) return JS_ThrowInternalError(ctx, "web context missing");
    JSValue proto = jam_web_resolve_subclass_proto(ctx, new_target, GID_TEXT_ENCODER);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    JSValue obj = JS_NewObjectProtoClass(ctx, proto, cls->text_encoder);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) return JS_EXCEPTION;
    JS_SetOpaque(obj, (void *)(uintptr_t)1);
    return obj;
}

static JSValue te_get_encoding(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls || !JS_GetOpaque2(ctx, this_val, cls->text_encoder)) return JS_EXCEPTION;
    return JS_NewString(ctx, "utf-8");
}

static JSValue te_encode(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls || !JS_GetOpaque2(ctx, this_val, cls->text_encoder)) return JS_EXCEPTION;
    if (argc == 0 || JS_IsUndefined(argv[0])) {
        return JS_NewUint8ArrayCopy(ctx, (const uint8_t *)"", 0);
    }
    uint8_t *u16 = NULL;
    size_t u16_len = 0;
    if (!jam_web_str_to_utf16le(ctx, argv[0], &u16, &u16_len)) return JS_EXCEPTION;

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
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls || !JS_GetOpaque2(ctx, this_val, cls->text_encoder)) return JS_EXCEPTION;
    if (!jam_web_require_args(ctx, argc, 2, "")) return JS_EXCEPTION;

    /* WebIDL order: coerce arg 1 (`source = ""`) before validating arg 2 (`destination`). */
    uint8_t *u16 = NULL;
    size_t u16_len = 0;
    if (!JS_IsUndefined(argv[0])) {
        if (!jam_web_str_to_utf16le(ctx, argv[0], &u16, &u16_len)) return JS_EXCEPTION;
    }
    uint8_t *dst = NULL;
    size_t dst_len = 0;
    int rc_dst = jam_web_extract_buf(ctx, argv[1], 1, &dst, &dst_len);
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

JSValue jam_web_build_text_encoder(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    return jam_web_build_class_ctor(ctx, "TextEncoder", 0, te_ctor, JS_UNDEFINED, JS_UNDEFINED,
                            kTeProto, sizeof(kTeProto) / sizeof(kTeProto[0]), NULL, 0);
}

/* ---- TextDecoder (WHATWG Encoding §7.1) ---- */

static JSValue td_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls) return JS_ThrowInternalError(ctx, "web context missing");

    uint8_t *lbl = NULL;
    size_t lbl_len = 0;
    if (argc >= 1 && !JS_IsUndefined(argv[0])) {
        if (!jam_web_str_to_usv(ctx, argv[0], &lbl, &lbl_len, NULL, NULL)) return JS_EXCEPTION;
    } else {
        lbl = (uint8_t *)js_malloc(ctx, 5);
        if (!lbl) return JS_ThrowOutOfMemory(ctx);
        memcpy(lbl, "utf-8", 5);
        lbl_len = 5;
    }

    int has_opts = argc >= 2 ? jam_web_check_dict(ctx, argv[1], "options") : 0;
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

    JSValue proto = jam_web_resolve_subclass_proto(ctx, new_target, GID_TEXT_DECODER);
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
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JSTextDecoder *td = cls ? (JSTextDecoder *)JS_GetOpaque2(ctx, this_val, cls->text_decoder) : NULL;
    return td ? JS_DupValue(ctx, td->encoding) : JS_EXCEPTION;
}

static JSValue td_get_fatal(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JSTextDecoder *td = cls ? (JSTextDecoder *)JS_GetOpaque2(ctx, this_val, cls->text_decoder) : NULL;
    return td ? JS_NewBool(ctx, td->fatal != 0) : JS_EXCEPTION;
}

static JSValue td_get_ignore_bom(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JSTextDecoder *td = cls ? (JSTextDecoder *)JS_GetOpaque2(ctx, this_val, cls->text_decoder) : NULL;
    return td ? JS_NewBool(ctx, td->ignore_bom != 0) : JS_EXCEPTION;
}

static JSValue td_decode(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JSTextDecoder *td = cls ? (JSTextDecoder *)JS_GetOpaque2(ctx, this_val, cls->text_decoder) : NULL;
    if (!td) return JS_EXCEPTION;

    /* Brand check -> validate input type -> read options.stream -> extract bytes (re-entrancy safe). */
    bool has_input = argc >= 1 && !JS_IsUndefined(argv[0]);
    if (has_input && !jam_web_is_buffer_source(ctx, argv[0])) {
        return JS_ThrowTypeError(ctx, "Failed to execute decode: parameter 1 is not of type BufferSource");
    }
    int has_opts = argc >= 2 ? jam_web_check_dict(ctx, argv[1], "options") : 0;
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
        int rc_in = jam_web_extract_buf(ctx, argv[0], 0, &inp, &inp_len);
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

JSValue jam_web_build_text_decoder(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    return jam_web_build_class_ctor(ctx, "TextDecoder", 0, td_ctor, JS_UNDEFINED, JS_UNDEFINED,
                            kTdProto, sizeof(kTdProto) / sizeof(kTdProto[0]), NULL, 0);
}

