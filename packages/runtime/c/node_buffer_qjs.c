#include "node_qjs_internal.h"

#include <limits.h>
#include <math.h>
#include <stdint.h>

#define NODE_BUFFER_MAX_LEN    2147483647u
#define NODE_BUFFER_MAX_STRLEN 536870888u

/* ============================================================================
 * node:buffer
 * ============================================================================ */

static JSValue node_buf_inspect_max_get(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    return JS_NewUint32(ctx, wc ? wc->inspect_max_bytes : 50u);
}

static JSValue node_buf_inspect_max_set(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsNumber(argv[0])) {
        return jam_node_throw_invalid_arg_type(ctx, "INSPECT_MAX_BYTES", "of type number", argc >= 1 ? argv[0] : JS_UNDEFINED);
    }
    double d = 0.0;
    if (JS_ToFloat64(ctx, &d, argv[0]) != 0) return JS_EXCEPTION;
    if (isnan(d) || d < 0.0) {
        return jam_node_throw_err(
            ctx, JAM_NODE_ERR_RANGE, "ERR_OUT_OF_RANGE",
            "The value of \"INSPECT_MAX_BYTES\" is out of range. It must be >= 0."
        );
    }
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (wc) {
        wc->inspect_max_bytes = (isinf(d) || d >= (double)UINT32_MAX) ? UINT32_MAX : (uint32_t)d;
    }
    return JS_UNDEFINED;
}

static JSValue node_buf_is_ascii(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) {
        return jam_node_throw_invalid_arg_type(ctx, "input", "an instance of ArrayBuffer or ArrayBufferView", JS_UNDEFINED);
    }
    uint8_t *p = NULL;
    size_t len = 0;
    int rc = jam_web_extract_buf(ctx, argv[0], 0, &p, &len);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc == -3) {
        return jam_node_throw_invalid_arg_type(ctx, "input", "an instance of ArrayBuffer or ArrayBufferView", argv[0]);
    }
    if (rc == -4 || len == 0) return JS_TRUE; /* Detached/empty is valid ASCII. */
    return JS_NewBool(ctx, jam_web_buf_is_ascii(safe_cp(p, len), len) != 0);
}

static JSValue node_buf_is_utf8(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) {
        return jam_node_throw_invalid_arg_type(ctx, "input", "an instance of ArrayBuffer or ArrayBufferView", JS_UNDEFINED);
    }
    uint8_t *p = NULL;
    size_t len = 0;
    int rc = jam_web_extract_buf(ctx, argv[0], 0, &p, &len);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc == -3) {
        return jam_node_throw_invalid_arg_type(ctx, "input", "an instance of ArrayBuffer or ArrayBufferView", argv[0]);
    }
    if (rc == -4 || len == 0) return JS_TRUE; /* Detached/empty is valid UTF-8. */
    return JS_NewBool(ctx, jam_web_buf_is_utf8(safe_cp(p, len), len) != 0);
}

static JSValue node_buf_is_latin1(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsString(argv[0])) {
        return jam_node_throw_invalid_arg_type(ctx, "input", "of type string", argc >= 1 ? argv[0] : JS_UNDEFINED);
    }
    uint8_t *u16 = NULL;
    size_t u16_len = 0;
    if (!jam_web_str_to_utf16le(ctx, argv[0], &u16, &u16_len)) return JS_EXCEPTION;
    int32_t ok = (u16_len == 0) ? 1 : jam_web_buf_is_latin1_utf16(safe_cp(u16, u16_len), u16_len);
    js_free(ctx, u16);
    return JS_NewBool(ctx, ok != 0);
}

int jam_node_init_buffer_module(JSContext *ctx, JSModuleDef *m) {
    JSValue buf = jam_web_get_cached_global(ctx, GID_BUFFER);
    JSValue atob_fn = jam_web_get_cached_global(ctx, GID_ATOB);
    JSValue btoa_fn = jam_web_get_cached_global(ctx, GID_BTOA);
    JSValue is_ascii_fn = JS_NewCFunction(ctx, node_buf_is_ascii, "isAscii", 1);
    JSValue is_utf8_fn = JS_NewCFunction(ctx, node_buf_is_utf8, "isUtf8", 1);
    JSValue is_latin1_fn = JS_NewCFunction(ctx, node_buf_is_latin1, "isLatin1", 1);
    if (JS_IsException(buf) || JS_IsException(atob_fn) || JS_IsException(btoa_fn) ||
        JS_IsException(is_ascii_fn) || JS_IsException(is_utf8_fn) || JS_IsException(is_latin1_fn)) {
        JS_FreeValue(ctx, buf);
        JS_FreeValue(ctx, atob_fn);
        JS_FreeValue(ctx, btoa_fn);
        JS_FreeValue(ctx, is_ascii_fn);
        JS_FreeValue(ctx, is_utf8_fn);
        JS_FreeValue(ctx, is_latin1_fn);
        return -1;
    }
    JSValue constants = JS_NewObject(ctx);
    JSValue def = JS_NewObject(ctx);
    if (JS_IsException(constants) || JS_IsException(def)) {
        JS_FreeValue(ctx, constants);
        JS_FreeValue(ctx, def);
        JS_FreeValue(ctx, buf);
        JS_FreeValue(ctx, atob_fn);
        JS_FreeValue(ctx, btoa_fn);
        JS_FreeValue(ctx, is_ascii_fn);
        JS_FreeValue(ctx, is_utf8_fn);
        JS_FreeValue(ctx, is_latin1_fn);
        return -1;
    }
    (void)JS_DefinePropertyValueStr(ctx, constants, "MAX_LENGTH", JS_NewUint32(ctx, NODE_BUFFER_MAX_LEN), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, constants, "MAX_STRING_LENGTH", JS_NewUint32(ctx, NODE_BUFFER_MAX_STRLEN), JS_PROP_C_W_E);

    (void)JS_DefinePropertyValueStr(ctx, def, "Buffer", JS_DupValue(ctx, buf), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "SlowBuffer", JS_DupValue(ctx, buf), JS_PROP_C_W_E);
    JSAtom imb_at = JS_NewAtom(ctx, "INSPECT_MAX_BYTES");
    if (imb_at != JS_ATOM_NULL) {
        JSValue g = JS_NewCFunction2(ctx, node_buf_inspect_max_get, "get INSPECT_MAX_BYTES", 0, JS_CFUNC_generic, 0);
        JSValue s = JS_NewCFunction2(ctx, node_buf_inspect_max_set, "set INSPECT_MAX_BYTES", 1, JS_CFUNC_generic, 0);
        (void)JS_DefinePropertyGetSet(ctx, def, imb_at, g, s, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE);
        JS_FreeAtom(ctx, imb_at);
    }
    (void)JS_DefinePropertyValueStr(ctx, def, "kMaxLength", JS_NewUint32(ctx, NODE_BUFFER_MAX_LEN), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "kStringMaxLength", JS_NewUint32(ctx, NODE_BUFFER_MAX_STRLEN), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "constants", JS_DupValue(ctx, constants), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "atob", JS_DupValue(ctx, atob_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "btoa", JS_DupValue(ctx, btoa_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "isAscii", JS_DupValue(ctx, is_ascii_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "isUtf8", JS_DupValue(ctx, is_utf8_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "isLatin1", JS_DupValue(ctx, is_latin1_fn), JS_PROP_C_W_E);

    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (jam_node_set_export_checked(ctx, m, "default", def) < 0 ||
        jam_node_set_export_checked(ctx, m, "Buffer", JS_DupValue(ctx, buf)) < 0 ||
        jam_node_set_export_checked(ctx, m, "SlowBuffer", buf) < 0 ||
        jam_node_set_export_checked(ctx, m, "INSPECT_MAX_BYTES", JS_NewUint32(ctx, wc ? wc->inspect_max_bytes : 50u)) < 0 ||
        jam_node_set_export_checked(ctx, m, "kMaxLength", JS_NewUint32(ctx, NODE_BUFFER_MAX_LEN)) < 0 ||
        jam_node_set_export_checked(ctx, m, "kStringMaxLength", JS_NewUint32(ctx, NODE_BUFFER_MAX_STRLEN)) < 0 ||
        jam_node_set_export_checked(ctx, m, "constants", constants) < 0 ||
        jam_node_set_export_checked(ctx, m, "atob", atob_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "btoa", btoa_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "isAscii", is_ascii_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "isUtf8", is_utf8_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "isLatin1", is_latin1_fn) < 0) {
        return -1;
    }
    return 0;
}
