#include "node_qjs_internal.h"
#include "web_crypto_qjs.h"

#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NODE_INSPECT_MAX_OUT   65536u
#define NODE_INSPECT_MAX_DEPTH 32u
#define NODE_DEEP_EQ_MAX_PAIRS 128u

/* ============================================================================
 * node:util — promisify / callbackify / inherits / deprecate / stripVT
 * ============================================================================ */

static JSValue promisify_cb(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    JSValue resolve = fd[0];
    JSValue reject = fd[1];
    if (argc >= 1 && JS_ToBool(ctx, argv[0]) > 0) {
        return JS_Call(ctx, reject, JS_UNDEFINED, 1, &argv[0]);
    }
    JSValue val = argc >= 2 ? argv[1] : JS_UNDEFINED;
    return JS_Call(ctx, resolve, JS_UNDEFINED, 1, &val);
}

static JSValue promisify_exec(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    if (argc < 2) return JS_UNDEFINED;
    JSValue orig = fd[0];
    JSValue call_this = fd[1];
    int call_argc = (int)JS_VALUE_GET_INT(fd[2]);
    JSValue cb_fd[2] = { argv[0], argv[1] };
    JSValue cb = JS_NewCFunctionData(ctx, promisify_cb, 2, 0, 2, cb_fd);
    if (JS_IsException(cb)) return JS_EXCEPTION;

    JSValue *args = (JSValue *)malloc((size_t)(call_argc + 1) * sizeof(JSValue));
    if (!args) { JS_FreeValue(ctx, cb); return JS_ThrowOutOfMemory(ctx); }
    for (int i = 0; i < call_argc; i++) {
        args[i] = JS_GetPropertyUint32(ctx, fd[3], (uint32_t)i);
    }
    args[call_argc] = cb;
    JSValue rv = JS_Call(ctx, orig, call_this, call_argc + 1, args);
    for (int i = 0; i < call_argc + 1; i++) JS_FreeValue(ctx, args[i]);
    free(args);
    if (JS_IsException(rv)) {
        JSValue exc = JS_GetException(ctx);
        JSValue rr = JS_Call(ctx, argv[1], JS_UNDEFINED, 1, &exc);
        JS_FreeValue(ctx, exc);
        return rr;
    }
    JS_FreeValue(ctx, rv);
    return JS_UNDEFINED;
}

static JSValue promisify_wrapper(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)magic;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !JS_IsFunction(ctx, wc->promise_ctor)) {
        return JS_ThrowInternalError(ctx, "Promise intrinsic unavailable");
    }
    JSValue saved = JS_NewArray(ctx);
    if (JS_IsException(saved)) return JS_EXCEPTION;
    for (int i = 0; i < argc; i++) {
        if (JS_DefinePropertyValueUint32(ctx, saved, (uint32_t)i, JS_DupValue(ctx, argv[i]), JS_PROP_C_W_E) < 0) {
            JS_FreeValue(ctx, saved);
            return JS_EXCEPTION;
        }
    }
    JSValue argc_v = JS_NewInt32(ctx, argc);
    JSValue efd[4] = { fd[0], this_val, argc_v, saved };
    JSValue exec = JS_NewCFunctionData(ctx, promisify_exec, 2, 0, 4, efd);
    JS_FreeValue(ctx, argc_v);
    JS_FreeValue(ctx, saved);
    if (JS_IsException(exec)) return JS_EXCEPTION;
    JSValue p = JS_CallConstructor(ctx, wc->promise_ctor, 1, &exec);
    JS_FreeValue(ctx, exec);
    return p;
}

static JSValue util_promisify(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!jam_web_require_args(ctx, argc, 1, "util.promisify")) return JS_EXCEPTION;
    if (!JS_IsFunction(ctx, argv[0])) {
        return jam_node_throw_invalid_arg_type(ctx, "original", "of type function", argv[0]);
    }
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (wc && !JS_IsUndefined(wc->sym_promisify_custom)) {
        JSAtom custom_at = JS_ValueToAtom(ctx, wc->sym_promisify_custom);
        if (custom_at != JS_ATOM_NULL) {
            JSValue custom = JS_GetProperty(ctx, argv[0], custom_at);
            JS_FreeAtom(ctx, custom_at);
            if (JS_IsException(custom)) return JS_EXCEPTION;
            if (!JS_IsUndefined(custom)) {
                if (!JS_IsFunction(ctx, custom)) {
                    JS_FreeValue(ctx, custom);
                    return JS_ThrowTypeError(ctx, "The \"util.promisify.custom\" property must be a function");
                }
                return custom;
            }
            JS_FreeValue(ctx, custom);
        }
    }
    JSValue fd[1] = { argv[0] };
    JSValue fn = JS_NewCFunctionData(ctx, promisify_wrapper, 0, 0, 1, fd);
    if (JS_IsException(fn)) return JS_EXCEPTION;
    if (wc && !JS_IsUndefined(wc->sym_promisify_custom)) {
        JSAtom custom_at = JS_ValueToAtom(ctx, wc->sym_promisify_custom);
        if (custom_at != JS_ATOM_NULL) {
            (void)JS_DefinePropertyValue(ctx, fn, custom_at, JS_DupValue(ctx, fn), JS_PROP_CONFIGURABLE);
            JS_FreeAtom(ctx, custom_at);
        }
    }
    return fn;
}

static JSValue callbackify_ok(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    JSValue a[2] = { JS_NULL, argc > 0 ? argv[0] : JS_UNDEFINED };
    return JS_Call(ctx, fd[0], JS_UNDEFINED, 2, a);
}

static JSValue callbackify_err(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    JSValue reason = argc > 0 ? JS_DupValue(ctx, argv[0]) : JS_UNDEFINED;
    if (!JS_ToBool(ctx, reason)) {
        JSValue err = JS_NewError(ctx);
        (void)JS_SetPropertyStr(ctx, err, "message", JS_NewString(ctx, "Promise was rejected with a falsy value"));
        (void)JS_SetPropertyStr(ctx, err, "reason", reason);
        reason = err;
    }
    JSValue rv = JS_Call(ctx, fd[0], JS_UNDEFINED, 1, &reason);
    JS_FreeValue(ctx, reason);
    return rv;
}

static JSValue callbackify_wrapper(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)magic;
    if (argc < 1 || !JS_IsFunction(ctx, argv[argc - 1])) {
        return JS_ThrowTypeError(ctx, "The last argument must be of type function");
    }
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !JS_IsFunction(ctx, wc->promise_ctor) ||
        !JS_IsFunction(ctx, wc->promise_resolve) || !JS_IsFunction(ctx, wc->promise_then)) {
        return JS_ThrowInternalError(ctx, "Promise intrinsic unavailable");
    }
    JSValue cb = argv[argc - 1];
    JSValue res = JS_Call(ctx, fd[0], this_val, argc - 1, argv);
    if (JS_IsException(res)) return JS_EXCEPTION;
    JSValue p = JS_Call(ctx, wc->promise_resolve, wc->promise_ctor, 1, &res);
    JS_FreeValue(ctx, res);
    if (JS_IsException(p)) return JS_EXCEPTION;
    JSValue ok_fn = JS_NewCFunctionData(ctx, callbackify_ok, 1, 0, 1, &cb);
    JSValue err_fn = JS_NewCFunctionData(ctx, callbackify_err, 1, 0, 1, &cb);
    if (JS_IsException(ok_fn) || JS_IsException(err_fn)) {
        JS_FreeValue(ctx, ok_fn);
        JS_FreeValue(ctx, err_fn);
        JS_FreeValue(ctx, p);
        return JS_EXCEPTION;
    }
    JSValue args[2] = { ok_fn, err_fn };
    JSValue chained = JS_Call(ctx, wc->promise_then, p, 2, args);
    JS_FreeValue(ctx, ok_fn);
    JS_FreeValue(ctx, err_fn);
    JS_FreeValue(ctx, p);
    if (JS_IsException(chained)) return JS_EXCEPTION;
    JS_FreeValue(ctx, chained);
    return JS_UNDEFINED;
}

static JSValue util_callbackify(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!jam_web_require_args(ctx, argc, 1, "util.callbackify")) return JS_EXCEPTION;
    if (!JS_IsFunction(ctx, argv[0])) {
        return jam_node_throw_invalid_arg_type(ctx, "original", "of type function", argv[0]);
    }
    JSValue fd[1] = { argv[0] };
    return JS_NewCFunctionData(ctx, callbackify_wrapper, 0, 0, 1, fd);
}

static JSValue util_inherits(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !is_obj_or_fn(ctx, argv[0])) {
        return jam_node_throw_invalid_arg_type(ctx, "ctor", "of type function", argc >= 1 ? argv[0] : JS_UNDEFINED);
    }
    if (argc < 2 || !is_obj_or_fn(ctx, argv[1])) {
        return jam_node_throw_invalid_arg_type(ctx, "superCtor", "of type function", argc >= 2 ? argv[1] : JS_UNDEFINED);
    }
    JSValue sp = JS_GetPropertyStr(ctx, argv[1], "prototype");
    if (JS_IsException(sp)) return JS_EXCEPTION;
    if (!is_obj_or_fn(ctx, sp)) {
        JS_FreeValue(ctx, sp);
        return jam_node_throw_err(
            ctx, JAM_NODE_ERR_TYPE, "ERR_INVALID_ARG_TYPE",
            "The \"superCtor.prototype\" property must be of type object. Received undefined"
        );
    }
    JSValue cp = JS_GetPropertyStr(ctx, argv[0], "prototype");
    if (JS_IsException(cp)) {
        JS_FreeValue(ctx, sp);
        return JS_EXCEPTION;
    }
    if (JS_DefinePropertyValueStr(ctx, argv[0], "super_", JS_DupValue(ctx, argv[1]), JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE) < 0) {
        JS_FreeValue(ctx, sp);
        JS_FreeValue(ctx, cp);
        return JS_EXCEPTION;
    }
    int proto_rc = 0;
    if (is_obj_or_fn(ctx, cp)) {
        proto_rc = JS_SetPrototype(ctx, cp, sp);
    }
    JS_FreeValue(ctx, sp);
    JS_FreeValue(ctx, cp);
    return proto_rc < 0 ? JS_EXCEPTION : JS_UNDEFINED;
}

static void deprecate_warn_once(JSContext *ctx, JSValueConst msg, JSValueConst state) {
    JSValue warned = JS_GetPropertyUint32(ctx, state, 0);
    if (JS_IsException(warned)) { jam_node_clear_pending_exception(ctx); return; }
    bool did = JS_ToBool(ctx, warned) != 0;
    JS_FreeValue(ctx, warned);
    if (!did) {
        if (JS_SetPropertyUint32(ctx, state, 0, JS_NewBool(ctx, 1)) < 0) {
            jam_node_clear_pending_exception(ctx);
        }
        size_t ml = 0;
        const char *ms = JS_ToCStringLen(ctx, &ml, msg);
        if (ms) {
            jam_qjs_push_log(ctx, 2u /* WARN */, (const uint8_t *)ms, ml);
            JS_FreeCString(ctx, ms);
        } else {
            jam_node_clear_pending_exception(ctx);
        }
    }
}

static JSValue deprecate_apply_trap(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    deprecate_warn_once(ctx, fd[0], fd[1]);
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !JS_IsFunction(ctx, wc->reflect_apply)) {
        return JS_ThrowInternalError(ctx, "Reflect.apply intrinsic unavailable");
    }
    if (argc < 3) return JS_ThrowTypeError(ctx, "Invalid Proxy apply trap arguments");
    return JS_Call(ctx, wc->reflect_apply, JS_UNDEFINED, 3, argv);
}

static JSValue deprecate_construct_trap(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    deprecate_warn_once(ctx, fd[0], fd[1]);
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !JS_IsFunction(ctx, wc->reflect_construct)) {
        return JS_ThrowInternalError(ctx, "Reflect.construct intrinsic unavailable");
    }
    if (argc < 3) return JS_ThrowTypeError(ctx, "Invalid Proxy construct trap arguments");
    return JS_Call(ctx, wc->reflect_construct, JS_UNDEFINED, 3, argv);
}

static JSValue util_deprecate(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
        return jam_node_throw_invalid_arg_type(ctx, "fn", "of type function", argc >= 1 ? argv[0] : JS_UNDEFINED);
    }
    if (argc >= 3 && !JS_IsUndefined(argv[2]) && !JS_IsString(argv[2])) {
        return jam_node_throw_invalid_arg_type(ctx, "code", "of type string", argv[2]);
    }
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !JS_IsFunction(ctx, wc->proxy_ctor)) {
        return JS_ThrowInternalError(ctx, "Proxy intrinsic unavailable");
    }
    JSValue state = JS_NewArray(ctx);
    if (JS_IsException(state)) return JS_EXCEPTION;
    if (JS_SetPropertyUint32(ctx, state, 0, JS_NewBool(ctx, 0)) < 0) {
        JS_FreeValue(ctx, state);
        return JS_EXCEPTION;
    }
    JSValue msg = JS_ToString(ctx, argc >= 2 ? argv[1] : JS_UNDEFINED);
    if (JS_IsException(msg)) { JS_FreeValue(ctx, state); return JS_EXCEPTION; }
    JSValue handler = JS_NewObject(ctx);
    if (JS_IsException(handler)) {
        JS_FreeValue(ctx, msg);
        JS_FreeValue(ctx, state);
        return JS_EXCEPTION;
    }
    JSValue tfd[2] = { msg, state };
    JSValue apply_fn = JS_NewCFunctionData(ctx, deprecate_apply_trap, 3, 0, 2, tfd);
    JSValue ctor_fn = JS_NewCFunctionData(ctx, deprecate_construct_trap, 3, 0, 2, tfd);
    JS_FreeValue(ctx, msg);
    JS_FreeValue(ctx, state);
    if (JS_IsException(apply_fn) || JS_IsException(ctor_fn)) {
        JS_FreeValue(ctx, apply_fn);
        JS_FreeValue(ctx, ctor_fn);
        JS_FreeValue(ctx, handler);
        return JS_EXCEPTION;
    }
    (void)JS_DefinePropertyValueStr(ctx, handler, "apply", apply_fn, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, handler, "construct", ctor_fn, JS_PROP_C_W_E);
    JSValue pargs[2] = { argv[0], handler };
    JSValue proxy = JS_CallConstructor(ctx, wc->proxy_ctor, 2, pargs);
    JS_FreeValue(ctx, handler);
    return proxy;
}

static JSValue util_strip_vt(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!jam_web_require_args(ctx, argc, 1, "util.stripVTControlCharacters")) return JS_EXCEPTION;
    if (!JS_IsString(argv[0])) {
        return jam_node_throw_invalid_arg_type(ctx, "str", "of type string", argv[0]);
    }
    size_t len = 0;
    const char *cs = JS_ToCStringLen(ctx, &len, argv[0]);
    if (!cs) return JS_EXCEPTION;
    if (len == 0) { JS_FreeCString(ctx, cs); return JS_NewString(ctx, ""); }
    uint8_t *out = (uint8_t *)malloc(len);
    if (!out) { JS_FreeCString(ctx, cs); return JS_ThrowOutOfMemory(ctx); }
    uint64_t olen = 0;
    int32_t rc = jam_web_util_strip_vt((const uint8_t *)cs, len, out, len, &olen, 1u);
    JS_FreeCString(ctx, cs);
    if (rc != 0) {
        free(out);
        return JS_ThrowInternalError(ctx, "stripVTControlCharacters failed");
    }
    JSValue res = JS_NewStringLen(ctx, (const char *)out, (size_t)olen);
    free(out);
    return res;
}

/* ============================================================================
 * node:util — Cycle-safe inspect() with colors, getters, showHidden, RegExp
 * ============================================================================ */

typedef struct InspBuf {
    char *data;
    size_t len;
    size_t cap;
    uintptr_t stack[NODE_INSPECT_MAX_DEPTH + 2u];
    uint32_t stack_ref[NODE_INSPECT_MAX_DEPTH + 2u];
    size_t stack_len;
    uint32_t next_ref;
    int64_t max_depth;
    int64_t max_array;
    int64_t compact;
    int64_t indent;
    uint8_t sorted;
    uint8_t custom_inspect;
    uint8_t show_hidden;
    uint8_t getters;
    uint8_t colors;
    uint8_t numeric_separator;
    uint8_t suppress_ctor;
    uint8_t oom;
    bool has_error;
} InspBuf;

static void ib_append(InspBuf *b, const char *s, size_t n) {
    if (b->oom || b->len >= NODE_INSPECT_MAX_OUT || n == 0) return;
    size_t take = n < (NODE_INSPECT_MAX_OUT - b->len) ? n : (NODE_INSPECT_MAX_OUT - b->len);
    if (b->len + take + 1u > b->cap) {
        size_t ncap = b->cap == 0 ? 256u : b->cap * 2u;
        while (ncap < b->len + take + 1u) ncap *= 2u;
        if (ncap > NODE_INSPECT_MAX_OUT + 1u) ncap = NODE_INSPECT_MAX_OUT + 1u;
        char *nd = (char *)realloc(b->data, ncap);
        if (!nd) { b->oom = 1u; return; }
        b->data = nd;
        b->cap = ncap;
    }
    memcpy(b->data + b->len, s, take);
    b->len += take;
    b->data[b->len] = '\0';
}
static void ib_str(InspBuf *b, const char *s) { ib_append(b, s, strlen(s)); }
static void ib_ch(InspBuf *b, char c) { ib_append(b, &c, 1u); }
static void ib_append_snprintf_clamped(InspBuf *b, const char *buf, size_t buf_sz, int nw) {
    if (nw <= 0 || buf_sz == 0) return;
    size_t n = (size_t)nw < buf_sz ? (size_t)nw : (buf_sz - 1u);
    ib_append(b, buf, n);
}

static void ib_quoted_str(InspBuf *b, const char *s, size_t n) {
    ib_ch(b, '\'');
    for (size_t i = 0; i < n && !b->oom && b->len < NODE_INSPECT_MAX_OUT; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\\') ib_str(b, "\\\\");
        else if (c == '\'') ib_str(b, "\\'");
        else if (c == '\n') ib_str(b, "\\n");
        else if (c == '\r') ib_str(b, "\\r");
        else if (c == '\t') ib_str(b, "\\t");
        else if (c < 0x20u) {
            char hex[8];
            int w = snprintf(hex, sizeof(hex), "\\x%02x", (unsigned int)c);
            ib_append_snprintf_clamped(b, hex, sizeof(hex), w);
        } else {
            ib_ch(b, (char)c);
        }
    }
    ib_ch(b, '\'');
}

static void ib_num_sep(InspBuf *b, const char *s, size_t n, bool is_bigint) {
    if (!b->numeric_separator) {
        ib_append(b, s, n);
        if (is_bigint) ib_ch(b, 'n');
        return;
    }
    size_t start = 0;
    if (n > 0 && (s[0] == '-' || s[0] == '+')) {
        ib_ch(b, s[0]);
        start = 1;
    }
    size_t int_end = start;
    while (int_end < n && s[int_end] >= '0' && s[int_end] <= '9') int_end++;
    /* Do not insert separators when scientific notation is present or <= 4 integer digits. */
    bool has_exp = false;
    for (size_t k = int_end; k < n; k++) {
        if (s[k] == 'e' || s[k] == 'E') { has_exp = true; break; }
    }
    size_t digits = int_end - start;
    if (has_exp || digits <= 4u) {
        ib_append(b, s + start, n - start);
    } else {
        for (size_t i = start; i < int_end; i++) {
            size_t rem = int_end - i;
            if (i > start && (rem % 3u) == 0u) ib_ch(b, '_');
            ib_ch(b, s[i]);
        }
        if (int_end < n) ib_append(b, s + int_end, n - int_end);
    }
    if (is_bigint) ib_ch(b, 'n');
}

static bool get_ansi_pair(JSContext *ctx, const char *color_name, int *open_code, int *close_code) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!color_name || !wc || !JS_IsObject(wc->util_inspect_colors)) return false;
    JSValue arr = JS_GetPropertyStr(ctx, wc->util_inspect_colors, color_name);
    if (JS_IsException(arr)) { jam_node_clear_pending_exception(ctx); return false; }
    if (!JS_IsArray(arr)) { JS_FreeValue(ctx, arr); return false; }
    JSValue c0 = JS_GetPropertyUint32(ctx, arr, 0);
    JSValue c1 = JS_GetPropertyUint32(ctx, arr, 1);
    JS_FreeValue(ctx, arr);
    if (JS_IsException(c0) || JS_IsException(c1)) {
        jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, c0);
        JS_FreeValue(ctx, c1);
        return false;
    }
    int32_t o = 0, cl = 0;
    bool ok = (JS_ToInt32(ctx, &o, c0) == 0 && JS_ToInt32(ctx, &cl, c1) == 0);
    if (!ok) jam_node_clear_pending_exception(ctx);
    JS_FreeValue(ctx, c0);
    JS_FreeValue(ctx, c1);
    if (!ok) return false;
    *open_code = (int)o;
    *close_code = (int)cl;
    return true;
}

static void ib_style_open(JSContext *ctx, InspBuf *b, const char *color_name, int *out_close) {
    *out_close = -1;
    if (!b->colors || !color_name) return;
    int o = 0, cl = 0;
    if (!get_ansi_pair(ctx, color_name, &o, &cl)) return;
    char esc[24];
    int w = snprintf(esc, sizeof(esc), "\x1b[%dm", o);
    ib_append_snprintf_clamped(b, esc, sizeof(esc), w);
    *out_close = cl;
}

static void ib_style_close(InspBuf *b, int close_code) {
    if (!b->colors || close_code < 0) return;
    char esc[24];
    int w = snprintf(esc, sizeof(esc), "\x1b[%dm", close_code);
    ib_append_snprintf_clamped(b, esc, sizeof(esc), w);
}

static void ib_styled_str(JSContext *ctx, InspBuf *b, const char *style_name, const char *s, size_t n) {
    if (!b->colors) {
        ib_append(b, s, n);
        return;
    }
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    const char *cname = NULL;
    JSValue st_val = JS_UNDEFINED;
    if (wc && JS_IsObject(wc->util_inspect_styles)) {
        st_val = JS_GetPropertyStr(ctx, wc->util_inspect_styles, style_name);
        if (JS_IsException(st_val)) {
            jam_node_clear_pending_exception(ctx);
            st_val = JS_UNDEFINED;
        }
    }
    const char *dyn = NULL;
    if (JS_IsString(st_val)) {
        dyn = JS_ToCString(ctx, st_val);
        cname = dyn;
    }
    int cl = -1;
    if (cname) ib_style_open(ctx, b, cname, &cl);
    ib_append(b, s, n);
    if (cl >= 0) ib_style_close(b, cl);
    if (dyn) JS_FreeCString(ctx, dyn);
    JS_FreeValue(ctx, st_val);
}

/* Node.js v26 highlightRegExp implementation matching test-util-inspect-regexp.js */
static const char *const kDefaultRegexpColors[5] = { "green", "red", "yellow", "cyan", "magenta" };

typedef struct ReHighlightColors {
    char names[5][32];
    size_t count;
} ReHighlightColors;

static void ib_emit_re_seg(
    JSContext *ctx, InspBuf *b, const ReHighlightColors *cols, int idx, const char *s, size_t n
) {
    if (n == 0) return;
    if (cols->count == 0) {
        ib_append(b, s, n);
        return;
    }
    int cnt = (int)cols->count;
    int slot = ((idx % cnt) + cnt) % cnt;
    const char *cname = cols->names[slot];
    int cl = -1;
    ib_style_open(ctx, b, cname, &cl);
    ib_append(b, s, n);
    ib_style_close(b, cl);
}

static bool re_is_digit(char c) { return c >= '0' && c <= '9'; }

static void ib_highlight_regexp(JSContext *ctx, InspBuf *b, const char *src, size_t src_len, const char *flags, size_t flags_len) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    ReHighlightColors cols;
    cols.count = 0;
    if (wc && JS_IsObject(wc->util_inspect_styles)) {
        JSValue rstyle = JS_GetPropertyStr(ctx, wc->util_inspect_styles, "regexp");
        if (JS_IsException(rstyle)) {
            jam_node_clear_pending_exception(ctx);
        } else if (JS_IsString(rstyle)) {
            const char *cs = JS_ToCString(ctx, rstyle);
            if (cs) {
                int cl = -1;
                ib_style_open(ctx, b, cs, &cl);
                ib_ch(b, '/');
                ib_append(b, src, src_len);
                ib_ch(b, '/');
                ib_append(b, flags, flags_len);
                ib_style_close(b, cl);
                JS_FreeCString(ctx, cs);
            } else {
                jam_node_clear_pending_exception(ctx);
            }
            JS_FreeValue(ctx, rstyle);
            return;
        } else if (JS_IsObject(rstyle)) {
            JSValue carr = JS_GetPropertyStr(ctx, rstyle, "colors");
            if (JS_IsException(carr)) {
                jam_node_clear_pending_exception(ctx);
            } else if (JS_IsArray(carr)) {
                int64_t clen = 0;
                if (JS_GetLength(ctx, carr, &clen) == 0 && clen > 0) {
                    size_t lim = (size_t)(clen < 5 ? clen : 5);
                    for (size_t i = 0; i < lim; i++) {
                        JSValue cv = JS_GetPropertyUint32(ctx, carr, (uint32_t)i);
                        if (!JS_IsException(cv) && JS_IsString(cv)) {
                            const char *cs = JS_ToCString(ctx, cv);
                            if (cs) {
                                (void)snprintf(cols.names[cols.count], sizeof(cols.names[cols.count]), "%s", cs);
                                cols.count++;
                                JS_FreeCString(ctx, cs);
                            } else {
                                jam_node_clear_pending_exception(ctx);
                            }
                        } else {
                            jam_node_clear_pending_exception(ctx);
                        }
                        JS_FreeValue(ctx, cv);
                    }
                }
            }
            JS_FreeValue(ctx, carr);
        }
        JS_FreeValue(ctx, rstyle);
    }
    if (cols.count == 0) {
        for (size_t i = 0; i < 5; i++) {
            (void)snprintf(cols.names[i], sizeof(cols.names[i]), "%s", kDefaultRegexpColors[i]);
        }
        cols.count = 5;
    }

    int depth = 0;
    ib_emit_re_seg(ctx, b, &cols, 0, "/", 1u);
    size_t i = 0;
    while (i < src_len && !b->oom && b->len < NODE_INSPECT_MAX_OUT) {
        char ch = src[i];
        if (ch == '\\') {
            if (i + 1u < src_len) {
                char next = src[i + 1u];
                if (next == 'p' || next == 'P') {
                    if (i + 2u < src_len && src[i + 2u] == '{') {
                        size_t j = i + 3u;
                        while (j < src_len && src[j] != '}') j++;
                        if (j < src_len && src[j] == '}') {
                            ib_emit_re_seg(ctx, b, &cols, depth + 1, src + i, 3u);
                            ib_emit_re_seg(ctx, b, &cols, depth + 2, src + i + 3u, j - (i + 3u));
                            ib_emit_re_seg(ctx, b, &cols, depth + 1, "}", 1u);
                            i = j + 1u;
                            continue;
                        }
                        ib_emit_re_seg(ctx, b, &cols, depth + 2, src + i, 3u);
                        i += 3u;
                        continue;
                    }
                    ib_emit_re_seg(ctx, b, &cols, depth + 2, src + i, 2u);
                    i += 2u;
                    continue;
                }
                if (next == 'k' && i + 2u < src_len && src[i + 2u] == '<') {
                    size_t j = i + 3u;
                    while (j < src_len && src[j] != '>') j++;
                    if (j < src_len) {
                        int kdepth = depth < 0 ? 0 : depth;
                        int kinner = depth < 0 ? 0 : depth + 1;
                        ib_emit_re_seg(ctx, b, &cols, kdepth, src + i, 3u);
                        ib_emit_re_seg(ctx, b, &cols, kinner, src + i + 3u, j - (i + 3u));
                        ib_emit_re_seg(ctx, b, &cols, kdepth, ">", 1u);
                        i = j + 1u;
                        continue;
                    }
                }
                if (next == 'u' && i + 2u < src_len && src[i + 2u] == '{') {
                    size_t j = i + 3u;
                    while (j < src_len && src[j] != '}') j++;
                    if (j < src_len) {
                        ib_emit_re_seg(ctx, b, &cols, depth + 1, src + i, 3u);
                        ib_emit_re_seg(ctx, b, &cols, depth + 2, src + i + 3u, j - (i + 3u));
                        ib_emit_re_seg(ctx, b, &cols, depth + 1, "}", 1u);
                        i = j + 1u;
                        continue;
                    }
                }
                if (next == 'x' && i + 3u < src_len) {
                    ib_emit_re_seg(ctx, b, &cols, depth + 2, src + i, 4u);
                    i += 4u;
                    continue;
                }
                ib_emit_re_seg(ctx, b, &cols, depth + 2, src + i, 2u);
                i += 2u;
                continue;
            }
            ib_emit_re_seg(ctx, b, &cols, depth + 2, src + i, 1u);
            i += 1u;
            continue;
        }
        if (ch == '(') {
            depth++;
            ib_emit_re_seg(ctx, b, &cols, depth, "(", 1u);
            i++;
            if (i < src_len && src[i] == '?') {
                if (i + 1u < src_len && (src[i + 1u] == ':' || src[i + 1u] == '=' || src[i + 1u] == '!')) {
                    ib_emit_re_seg(ctx, b, &cols, depth, src + i, 2u);
                    i += 2u;
                } else if (i + 2u < src_len && src[i + 1u] == '<' && (src[i + 2u] == '=' || src[i + 2u] == '!')) {
                    ib_emit_re_seg(ctx, b, &cols, depth, src + i, 3u);
                    i += 3u;
                } else if (i + 1u < src_len && src[i + 1u] == '<') {
                    size_t j = i + 2u;
                    while (j < src_len && src[j] != '>') j++;
                    if (j < src_len) {
                        ib_emit_re_seg(ctx, b, &cols, depth, src + i, 2u);
                        ib_emit_re_seg(ctx, b, &cols, depth + 1, src + i + 2u, j - (i + 2u));
                        ib_emit_re_seg(ctx, b, &cols, depth, ">", 1u);
                        i = j + 1u;
                    }
                }
            }
            continue;
        }
        if (ch == ')') {
            ib_emit_re_seg(ctx, b, &cols, depth, ")", 1u);
            depth--;
            i++;
            continue;
        }
        if (ch == '[') {
            depth++;
            ib_emit_re_seg(ctx, b, &cols, depth, "[", 1u);
            i++;
            while (i < src_len && src[i] != ']' && !b->oom && b->len < NODE_INSPECT_MAX_OUT) {
                char c2 = src[i];
                if (c2 == '\\' && i + 1u < src_len) {
                    char n2 = src[i + 1u];
                    if ((n2 == 'p' || n2 == 'P') && i + 2u < src_len && src[i + 2u] == '{') {
                        size_t j = i + 3u;
                        while (j < src_len && src[j] != '}') j++;
                        if (j < src_len) {
                            ib_emit_re_seg(ctx, b, &cols, depth + 1, src + i, 3u);
                            ib_emit_re_seg(ctx, b, &cols, depth + 2, src + i + 3u, j - (i + 3u));
                            ib_emit_re_seg(ctx, b, &cols, depth + 1, "}", 1u);
                            i = j + 1u;
                            continue;
                        }
                    }
                    if (n2 == 'u' && i + 2u < src_len && src[i + 2u] == '{') {
                        size_t j = i + 3u;
                        while (j < src_len && src[j] != '}') j++;
                        if (j < src_len) {
                            ib_emit_re_seg(ctx, b, &cols, depth + 1, src + i, 3u);
                            ib_emit_re_seg(ctx, b, &cols, depth + 2, src + i + 3u, j - (i + 3u));
                            ib_emit_re_seg(ctx, b, &cols, depth + 1, "}", 1u);
                            i = j + 1u;
                            continue;
                        }
                    }
                    if (n2 == 'x' && i + 3u < src_len) {
                        ib_emit_re_seg(ctx, b, &cols, depth + 1, src + i, 4u);
                        i += 4u;
                        continue;
                    }
                    ib_emit_re_seg(ctx, b, &cols, depth + 1, src + i, 2u);
                    i += 2u;
                    continue;
                }
                if (c2 == '-') {
                    /* Range hyphen is depth+2 when between two chars inside class, else depth+1. */
                    bool is_range = (i > 0 && src[i - 1u] != '[' && i + 1u < src_len && src[i + 1u] != ']');
                    ib_emit_re_seg(ctx, b, &cols, is_range ? depth + 2 : depth + 1, "-", 1u);
                    i++;
                    continue;
                }
                ib_emit_re_seg(ctx, b, &cols, depth + 1, src + i, 1u);
                i++;
            }
            if (i < src_len && src[i] == ']') {
                ib_emit_re_seg(ctx, b, &cols, depth, "]", 1u);
                i++;
            }
            depth--;
            continue;
        }
        if (ch == '{') {
            size_t j = i + 1u;
            while (j < src_len && re_is_digit(src[j])) j++;
            bool has_comma = (j < src_len && src[j] == ',');
            size_t k = has_comma ? j + 1u : j;
            if (has_comma) {
                while (k < src_len && re_is_digit(src[k])) k++;
            }
            if (j > i + 1u && k < src_len && src[k] == '}') {
                ib_emit_re_seg(ctx, b, &cols, depth + 1, "{", 1u);
                ib_emit_re_seg(ctx, b, &cols, depth + 3, src + i + 1u, j - (i + 1u));
                if (has_comma) {
                    ib_emit_re_seg(ctx, b, &cols, depth + 2, ",", 1u);
                    if (k > j + 1u) {
                        ib_emit_re_seg(ctx, b, &cols, depth + 3, src + j + 1u, k - (j + 1u));
                    }
                }
                ib_emit_re_seg(ctx, b, &cols, depth + 1, "}", 1u);
                i = k + 1u;
                continue;
            }
            ib_emit_re_seg(ctx, b, &cols, depth + 2, "{", 1u);
            i++;
            continue;
        }
        if (ch == '.') {
            ib_emit_re_seg(ctx, b, &cols, depth + 3, src + i, 1u);
            i++;
            continue;
        }
        if (ch == '|' || ch == '^' || ch == '$' || ch == '*' || ch == '+' || ch == '?' || ch == ',') {
            ib_emit_re_seg(ctx, b, &cols, depth + 4, src + i, 1u);
            i++;
            continue;
        }
        ib_emit_re_seg(ctx, b, &cols, depth + 2, src + i, 1u);
        i++;
    }
    ib_emit_re_seg(ctx, b, &cols, 0, "/", 1u);
    if (flags_len > 0) {
        ib_emit_re_seg(ctx, b, &cols, 1, flags, flags_len);
    }
}

static JSValue util_inspect_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);

static void get_ctor_name(JSContext *ctx, JSValueConst v, char *out, size_t cap) {
    out[0] = '\0';
    JSValue ctor = JS_GetPropertyStr(ctx, v, "constructor");
    if (JS_IsException(ctor)) {
        jam_node_clear_pending_exception(ctx);
        return;
    }
    if (is_obj_or_fn(ctx, ctor)) {
        JSValue nm = JS_GetPropertyStr(ctx, ctor, "name");
        if (JS_IsException(nm)) {
            jam_node_clear_pending_exception(ctx);
        } else if (JS_IsString(nm)) {
            const char *cs = JS_ToCString(ctx, nm);
            if (cs) {
                (void)snprintf(out, cap, "%s", cs);
                JS_FreeCString(ctx, cs);
            } else {
                jam_node_clear_pending_exception(ctx);
            }
        }
        JS_FreeValue(ctx, nm);
    }
    JS_FreeValue(ctx, ctor);
}

static void inspect_raw_hex_bytes(InspBuf *b, const uint8_t *p, size_t sz, size_t max_bytes) {
    static const char kHex[] = "0123456789abcdef";
    size_t lim = sz < max_bytes ? sz : max_bytes;
    ib_ch(b, '<');
    for (size_t i = 0; i < lim && !b->oom && b->len < NODE_INSPECT_MAX_OUT; i++) {
        if (i > 0) ib_ch(b, ' ');
        char pair[2] = { kHex[p[i] >> 4], kHex[p[i] & 0x0Fu] };
        ib_append(b, pair, 2u);
    }
    if (sz > lim) {
        char more[48];
        int mw = snprintf(more, sizeof(more), "%s... %zu more bytes", lim > 0 ? " " : "", sz - lim);
        ib_append_snprintf_clamped(b, more, sizeof(more), mw);
    }
    ib_ch(b, '>');
}

static bool is_url_proto_obj(JSContext *ctx, JSValueConst v) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !JS_IsObject(v)) return false;
    JSValue url_ctor = jam_web_get_cached_global(ctx, GID_URL);
    if (JS_IsException(url_ctor)) { jam_node_clear_pending_exception(ctx); return false; }
    JSValue url_proto = JS_GetPropertyStr(ctx, url_ctor, "prototype");
    JS_FreeValue(ctx, url_ctor);
    if (JS_IsException(url_proto)) { jam_node_clear_pending_exception(ctx); return false; }
    bool match = (JS_VALUE_GET_PTR(v) == JS_VALUE_GET_PTR(url_proto));
    if (!match) {
        JSValue p = JS_GetPrototype(ctx, v);
        if (!JS_IsException(p) && JS_IsObject(p) && JS_VALUE_GET_PTR(p) == JS_VALUE_GET_PTR(url_proto)) {
            const JamWebClasses *cls = jam_web_get_cls(ctx);
            if (!cls || JS_GetClassID(v) != cls->url) match = true;
        }
        JS_FreeValue(ctx, p);
    }
    JS_FreeValue(ctx, url_proto);
    return match;
}

static void inspect_val(JSContext *ctx, InspBuf *b, JSValueConst v, int64_t depth);

static void inspect_fn_hidden(
    JSContext *ctx, InspBuf *b, JSValueConst v, const char *fname, uintptr_t fptr, int64_t depth
) {
    size_t sidx = b->stack_len;
    b->stack[sidx] = fptr;
    b->stack_ref[sidx] = 0;
    b->stack_len++;
    /* Inspect function with showHidden (length, name, prototype) into temp buffer to support <ref *N>. */
    InspBuf *tmp = (InspBuf *)calloc(1, sizeof(InspBuf));
    if (!tmp) { b->stack_len--; b->oom = 1u; return; }
    memcpy(tmp->stack, b->stack, b->stack_len * sizeof(tmp->stack[0]));
    memcpy(tmp->stack_ref, b->stack_ref, b->stack_len * sizeof(tmp->stack_ref[0]));
    tmp->stack_len = b->stack_len;
    tmp->next_ref = b->next_ref;
    tmp->max_depth = b->max_depth;
    tmp->max_array = b->max_array;
    tmp->compact = b->compact;
    tmp->indent = b->indent + 2;
    tmp->custom_inspect = b->custom_inspect;
    tmp->show_hidden = b->show_hidden;
    tmp->getters = b->getters;
    tmp->colors = b->colors;
    tmp->numeric_separator = b->numeric_separator;

    ib_str(tmp, "[Function");
    if (fname[0] != '\0') { ib_str(tmp, ": "); ib_str(tmp, fname); }
    else ib_str(tmp, " (anonymous)");
    ib_str(tmp, "] {\n");
    JSPropertyEnum *tab = NULL;
    uint32_t count = 0;
    if (JS_GetOwnPropertyNames(ctx, &tab, &count, v, JS_GPN_STRING_MASK) == 0) {
        bool first = true;
        for (uint32_t i = 0; i < count && !tmp->oom && !tmp->has_error; i++) {
            size_t kl = 0;
            const char *ks = JS_AtomToCStringLen(ctx, &kl, tab[i].atom);
            if (!ks) { jam_node_clear_pending_exception(ctx); continue; }
            bool is_enum = false;
            JSPropertyDescriptor desc;
            if (JS_GetOwnProperty(ctx, &desc, v, tab[i].atom) > 0) {
                is_enum = (desc.flags & JS_PROP_ENUMERABLE) != 0;
                JS_FreeValue(ctx, desc.value);
                JS_FreeValue(ctx, desc.getter);
                JS_FreeValue(ctx, desc.setter);
            }
            if (!first) ib_str(tmp, ",\n");
            first = false;
            for (int64_t sp = 0; sp < tmp->indent; sp++) ib_ch(tmp, ' ');
            if (!is_enum) ib_ch(tmp, '[');
            ib_append(tmp, ks, kl);
            if (!is_enum) ib_ch(tmp, ']');
            bool is_fn_proto = (kl == 9 && memcmp(ks, "prototype", 9) == 0);
            JS_FreeCString(ctx, ks);
            ib_str(tmp, ": ");
            JSValue pv = JS_GetProperty(ctx, v, tab[i].atom);
            if (JS_IsException(pv)) { jam_node_clear_pending_exception(ctx); ib_str(tmp, "[Throws]"); }
            else {
                uint8_t prev_sp = tmp->suppress_ctor;
                if (is_fn_proto) tmp->suppress_ctor = 1u;
                inspect_val(ctx, tmp, pv, depth + 1);
                tmp->suppress_ctor = prev_sp;
                JS_FreeValue(ctx, pv);
            }
        }
        JS_FreePropertyEnum(ctx, tab, count);
    } else {
        jam_node_clear_pending_exception(ctx);
    }
    ib_ch(tmp, '\n');
    for (int64_t sp = 0; sp < b->indent; sp++) ib_ch(tmp, ' ');
    ib_ch(tmp, '}');
    b->next_ref = tmp->next_ref;
    b->stack_len--;
    uint32_t ref_id = tmp->stack_ref[sidx];
    if (sidx > 0) memcpy(b->stack_ref, tmp->stack_ref, sidx * sizeof(b->stack_ref[0]));
    if (ref_id > 0) {
        char rp[32];
        int rw = snprintf(rp, sizeof(rp), "<ref *%u> ", (unsigned int)ref_id);
        ib_append_snprintf_clamped(b, rp, sizeof(rp), rw);
    }
    if (tmp->data) ib_append(b, tmp->data, tmp->len);
    b->oom |= tmp->oom;
    b->has_error |= tmp->has_error;
    free(tmp->data);
    free(tmp);
}

static void inspect_plain_object(
    JSContext *ctx, InspBuf *b, JamWebCtx *wc, JSValueConst v, size_t sidx, int64_t depth
) {
    JSValue proto = JS_GetPrototype(ctx, v);
    bool is_null_proto = JS_IsNull(proto);
    JS_FreeValue(ctx, proto);

    char cname[128] = {0};
    if (is_null_proto) {
        if (wc && !JS_IsUndefined(wc->sym_tag)) {
            JSAtom tat = JS_ValueToAtom(ctx, wc->sym_tag);
            if (tat != JS_ATOM_NULL) {
                JSValue tv = JS_GetProperty(ctx, v, tat);
                JS_FreeAtom(ctx, tat);
                if (!JS_IsException(tv) && JS_IsString(tv)) {
                    const char *ts = JS_ToCString(ctx, tv);
                    if (ts) { (void)snprintf(cname, sizeof(cname), "%s", ts); JS_FreeCString(ctx, ts); }
                    else jam_node_clear_pending_exception(ctx);
                } else {
                    jam_node_clear_pending_exception(ctx);
                }
                JS_FreeValue(ctx, tv);
            }
        }
        if (cname[0] == '\0' && wc && !JS_IsUndefined(wc->null_proto_ctor_map)) {
            JSValue saved = JS_Call(ctx, wc->wm_get, wc->null_proto_ctor_map, 1, &v);
            if (!JS_IsException(saved) && JS_IsString(saved)) {
                const char *cs = JS_ToCString(ctx, saved);
                if (cs) { (void)snprintf(cname, sizeof(cname), "%s", cs); JS_FreeCString(ctx, cs); }
                else jam_node_clear_pending_exception(ctx);
            } else {
                jam_node_clear_pending_exception(ctx);
            }
            JS_FreeValue(ctx, saved);
        }
        if (cname[0] == '\0') (void)snprintf(cname, sizeof(cname), "Object");
    } else {
        get_ctor_name(ctx, v, cname, sizeof(cname));
    }

    /* Collect own properties (+ prototype getters when b->getters is enabled). */
    typedef struct PropItem {
        JSAtom atom;
        uint8_t is_enum;
        uint8_t is_getter;
        uint8_t is_setter;
    } PropItem;
    PropItem *items = NULL;
    size_t nitems = 0, cap = 0;

    JSPropertyEnum *tab = NULL;
    uint32_t count = 0;
    int gpn_flags = JS_GPN_STRING_MASK | (b->show_hidden ? 0 : JS_GPN_ENUM_ONLY);
    if (JS_GetOwnPropertyNames(ctx, &tab, &count, v, gpn_flags) == 0) {
        for (uint32_t i = 0; i < count; i++) {
            JSPropertyDescriptor desc;
            int has = JS_GetOwnProperty(ctx, &desc, v, tab[i].atom);
            uint8_t ie = 1, ig = 0, is = 0;
            if (has > 0) {
                ie = (desc.flags & JS_PROP_ENUMERABLE) ? 1u : 0u;
                ig = JS_IsFunction(ctx, desc.getter) ? 1u : 0u;
                is = JS_IsFunction(ctx, desc.setter) ? 1u : 0u;
                JS_FreeValue(ctx, desc.value);
                JS_FreeValue(ctx, desc.getter);
                JS_FreeValue(ctx, desc.setter);
            } else if (has < 0) {
                jam_node_clear_pending_exception(ctx);
            }
            if (nitems == cap) {
                size_t nc = cap == 0 ? 8u : cap * 2u;
                PropItem *ni = (PropItem *)realloc(items, nc * sizeof(PropItem));
                if (!ni) break;
                items = ni; cap = nc;
            }
            items[nitems].atom = JS_DupAtom(ctx, tab[i].atom);
            items[nitems].is_enum = ie;
            items[nitems].is_getter = ig;
            items[nitems].is_setter = is;
            nitems++;
        }
        JS_FreePropertyEnum(ctx, tab, count);
    } else {
        jam_node_clear_pending_exception(ctx);
    }

    if (b->getters && b->show_hidden) {
        JSValue cur_p = JS_GetPrototype(ctx, v);
        for (int pdepth = 0; pdepth < 8 && JS_IsObject(cur_p); pdepth++) {
            JSValue next_p = JS_GetPrototype(ctx, cur_p);
            if (JS_IsNull(next_p)) { JS_FreeValue(ctx, next_p); break; }
            JSPropertyEnum *ptab = NULL;
            uint32_t pcount = 0;
            if (JS_GetOwnPropertyNames(ctx, &ptab, &pcount, cur_p, JS_GPN_STRING_MASK) == 0) {
                for (uint32_t i = 0; i < pcount; i++) {
                    JSPropertyDescriptor desc;
                    int has = JS_GetOwnProperty(ctx, &desc, cur_p, ptab[i].atom);
                    if (has > 0) {
                        bool ig = JS_IsFunction(ctx, desc.getter);
                        bool is = JS_IsFunction(ctx, desc.setter);
                        bool ie = (desc.flags & JS_PROP_ENUMERABLE) != 0;
                        JS_FreeValue(ctx, desc.value);
                        JS_FreeValue(ctx, desc.getter);
                        JS_FreeValue(ctx, desc.setter);
                        if (ig) {
                            bool dup = false;
                            for (size_t k = 0; k < nitems; k++) {
                                if (items[k].atom == ptab[i].atom) { dup = true; break; }
                            }
                            if (!dup) {
                                if (nitems == cap) {
                                    size_t nc = cap == 0 ? 8u : cap * 2u;
                                    PropItem *ni = (PropItem *)realloc(items, nc * sizeof(PropItem));
                                    if (ni) { items = ni; cap = nc; }
                                }
                                if (nitems < cap) {
                                    items[nitems].atom = JS_DupAtom(ctx, ptab[i].atom);
                                    items[nitems].is_enum = ie ? 1u : 0u;
                                    items[nitems].is_getter = 1u;
                                    items[nitems].is_setter = is ? 1u : 0u;
                                    nitems++;
                                }
                            }
                        }
                    } else if (has < 0) {
                        jam_node_clear_pending_exception(ctx);
                    }
                }
                JS_FreePropertyEnum(ctx, ptab, pcount);
            } else {
                jam_node_clear_pending_exception(ctx);
            }
            JS_FreeValue(ctx, cur_p);
            cur_p = next_p;
        }
        JS_FreeValue(ctx, cur_p);
    }

    InspBuf *body = (InspBuf *)calloc(1, sizeof(InspBuf));
    if (!body) {
        for (size_t i = 0; i < nitems; i++) JS_FreeAtom(ctx, items[i].atom);
        free(items);
        b->oom = 1u;
        return;
    }
    memcpy(body->stack, b->stack, b->stack_len * sizeof(body->stack[0]));
    memcpy(body->stack_ref, b->stack_ref, b->stack_len * sizeof(body->stack_ref[0]));
    body->stack_len = b->stack_len;
    body->next_ref = b->next_ref;
    body->max_depth = b->max_depth;
    body->max_array = b->max_array;
    body->compact = b->compact;
    body->indent = b->indent;
    body->custom_inspect = b->custom_inspect;
    body->show_hidden = b->show_hidden;
    body->getters = b->getters;
    body->colors = b->colors;
    body->numeric_separator = b->numeric_separator;

    if (is_null_proto) {
        ib_str(body, "[");
        ib_str(body, cname);
        ib_str(body, ": null prototype] ");
    } else if (!b->suppress_ctor && cname[0] != '\0' && strcmp(cname, "Object") != 0) {
        ib_str(body, cname);
        ib_ch(body, ' ');
    }

    if (nitems == 0) {
        ib_str(body, "{}");
    } else {
        bool has_multiline = false;
        InspBuf *entries = (InspBuf *)calloc(nitems, sizeof(InspBuf));
        size_t total_len = 0;
        for (size_t i = 0; i < nitems && entries; i++) {
            InspBuf *eb = &entries[i];
            memcpy(eb->stack, body->stack, body->stack_len * sizeof(eb->stack[0]));
            memcpy(eb->stack_ref, body->stack_ref, body->stack_len * sizeof(eb->stack_ref[0]));
            eb->stack_len = body->stack_len;
            eb->next_ref = body->next_ref;
            eb->max_depth = body->max_depth;
            eb->max_array = body->max_array;
            eb->compact = body->compact;
            eb->indent = body->indent + 2;
            eb->custom_inspect = body->custom_inspect;
            eb->show_hidden = body->show_hidden;
            eb->getters = body->getters;
            eb->colors = body->colors;
            eb->numeric_separator = body->numeric_separator;

            size_t kl = 0;
            const char *ks = JS_AtomToCStringLen(ctx, &kl, items[i].atom);
            if (ks) {
                if (!items[i].is_enum) ib_ch(eb, '[');
                ib_append(eb, ks, kl);
                if (!items[i].is_enum) ib_ch(eb, ']');
                JS_FreeCString(ctx, ks);
            } else {
                jam_node_clear_pending_exception(ctx);
            }
            ib_str(eb, ": ");
            if (items[i].is_getter && !b->getters) {
                ib_str(eb, items[i].is_setter ? "[Getter/Setter]" : "[Getter]");
            } else if (items[i].is_getter && b->getters) {
                JSValue pv = JS_GetProperty(ctx, v, items[i].atom);
                if (JS_IsException(pv)) {
                    jam_node_clear_pending_exception(ctx);
                    ib_str(eb, "[Throws]");
                } else {
                    InspBuf *vb = (InspBuf *)calloc(1, sizeof(InspBuf));
                    if (!vb) {
                        JS_FreeValue(ctx, pv);
                        body->oom = 1u;
                    } else {
                        memcpy(vb->stack, eb->stack, eb->stack_len * sizeof(vb->stack[0]));
                        memcpy(vb->stack_ref, eb->stack_ref, eb->stack_len * sizeof(vb->stack_ref[0]));
                        vb->stack_len = eb->stack_len;
                        vb->next_ref = eb->next_ref;
                        vb->max_depth = eb->max_depth;
                        vb->max_array = eb->max_array;
                        vb->compact = eb->compact;
                        vb->indent = eb->indent;
                        vb->custom_inspect = eb->custom_inspect;
                        vb->show_hidden = eb->show_hidden;
                        vb->getters = eb->getters;
                        vb->colors = eb->colors;
                        vb->numeric_separator = eb->numeric_separator;
                        inspect_val(ctx, vb, pv, depth + 1);
                        JS_FreeValue(ctx, pv);
                        if (vb->data && (strstr(vb->data, "[Circular") != NULL || vb->data[0] == '{' ||
                                         vb->data[0] == '<' || strchr(vb->data, '{') != NULL)) {
                            ib_str(eb, items[i].is_setter ? "[Getter/Setter] " : "[Getter] ");
                            ib_append(eb, vb->data, vb->len);
                        } else {
                            ib_str(eb, items[i].is_setter ? "[Getter/Setter: " : "[Getter: ");
                            if (vb->data) ib_append(eb, vb->data, vb->len);
                            ib_ch(eb, ']');
                        }
                        memcpy(body->stack_ref, vb->stack_ref, body->stack_len * sizeof(body->stack_ref[0]));
                        body->next_ref = vb->next_ref;
                        body->oom |= vb->oom;
                        body->has_error |= vb->has_error;
                        free(vb->data);
                        free(vb);
                    }
                }
            } else {
                JSValue pv = JS_GetProperty(ctx, v, items[i].atom);
                if (JS_IsException(pv)) { jam_node_clear_pending_exception(ctx); ib_str(eb, "[Throws]"); }
                else {
                    inspect_val(ctx, eb, pv, depth + 1);
                    JS_FreeValue(ctx, pv);
                }
                memcpy(body->stack_ref, eb->stack_ref, body->stack_len * sizeof(body->stack_ref[0]));
                body->next_ref = eb->next_ref;
                body->oom |= eb->oom;
                body->has_error |= eb->has_error;
            }
            if (eb->data && strchr(eb->data, '\n') != NULL) has_multiline = true;
            total_len += eb->len;
        }
        bool multiline = has_multiline || (total_len > 60u && nitems > 1u && b->compact != 0 && b->show_hidden && b->getters);
        if (multiline) {
            ib_str(body, "{\n");
            for (size_t i = 0; i < nitems && entries; i++) {
                if (i > 0) ib_str(body, ",\n");
                for (int64_t sp = 0; sp < body->indent + 2; sp++) ib_ch(body, ' ');
                if (entries[i].data) ib_append(body, entries[i].data, entries[i].len);
            }
            ib_ch(body, '\n');
            for (int64_t sp = 0; sp < body->indent; sp++) ib_ch(body, ' ');
            ib_ch(body, '}');
        } else {
            ib_str(body, "{ ");
            for (size_t i = 0; i < nitems && entries; i++) {
                if (i > 0) ib_str(body, ", ");
                if (entries[i].data) ib_append(body, entries[i].data, entries[i].len);
            }
            ib_str(body, " }");
        }
        if (entries) {
            for (size_t i = 0; i < nitems; i++) free(entries[i].data);
            free(entries);
        }
    }
    for (size_t i = 0; i < nitems; i++) JS_FreeAtom(ctx, items[i].atom);
    free(items);

    b->next_ref = body->next_ref;
    b->oom |= body->oom;
    b->has_error |= body->has_error;
    uint32_t ref_id = body->stack_ref[sidx];
    if (sidx > 0) memcpy(b->stack_ref, body->stack_ref, sidx * sizeof(b->stack_ref[0]));
    if (ref_id > 0) {
        char rp[32];
        int rw = snprintf(rp, sizeof(rp), "<ref *%u> ", (unsigned int)ref_id);
        ib_append_snprintf_clamped(b, rp, sizeof(rp), rw);
    }
    if (body->data) ib_append(b, body->data, body->len);
    free(body->data);
    free(body);
}

static void inspect_val(JSContext *ctx, InspBuf *b, JSValueConst v, int64_t depth) {
    if (b->oom || b->has_error || b->len >= NODE_INSPECT_MAX_OUT) return;
    if (JS_IsUndefined(v)) { ib_styled_str(ctx, b, "undefined", "undefined", 9u); return; }
    if (JS_IsNull(v))      { ib_styled_str(ctx, b, "null", "null", 4u); return; }
    if (JS_IsBool(v)) {
        const char *bs = JS_ToBool(ctx, v) ? "true" : "false";
        ib_styled_str(ctx, b, "boolean", bs, strlen(bs));
        return;
    }
    if (JS_IsNumber(v)) {
        double d = 0.0;
        if (JS_ToFloat64(ctx, &d, v) == 0 && d == 0.0 && signbit(d)) {
            ib_styled_str(ctx, b, "number", "-0", 2u);
            return;
        }
        JSValue sv = JS_ToString(ctx, v);
        if (!JS_IsException(sv)) {
            size_t sl = 0;
            const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs) {
                int cl = -1;
                if (b->colors) ib_style_open(ctx, b, "yellow", &cl);
                ib_num_sep(b, cs, sl, false);
                if (cl >= 0) ib_style_close(b, cl);
                JS_FreeCString(ctx, cs);
            } else jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, sv);
        } else jam_node_clear_pending_exception(ctx);
        return;
    }
    if (JS_IsBigInt(v)) {
        JSValue sv = JS_ToString(ctx, v);
        if (!JS_IsException(sv)) {
            size_t sl = 0;
            const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs) {
                int cl = -1;
                if (b->colors) ib_style_open(ctx, b, "yellow", &cl);
                ib_num_sep(b, cs, sl, true);
                if (cl >= 0) ib_style_close(b, cl);
                JS_FreeCString(ctx, cs);
            } else jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, sv);
        } else jam_node_clear_pending_exception(ctx);
        return;
    }
    if (JS_IsString(v)) {
        size_t sl = 0;
        const char *cs = JS_ToCStringLen(ctx, &sl, v);
        if (cs) {
            int cl = -1;
            if (b->colors) ib_style_open(ctx, b, "green", &cl);
            ib_quoted_str(b, cs, sl);
            if (cl >= 0) ib_style_close(b, cl);
            JS_FreeCString(ctx, cs);
        } else jam_node_clear_pending_exception(ctx);
        return;
    }
    if (JS_IsSymbol(v)) {
        JSValue sv = jam_node_sym_to_desc_string(ctx, v);
        if (!JS_IsException(sv)) {
            size_t sl = 0;
            const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs) { ib_styled_str(ctx, b, "symbol", cs, sl); JS_FreeCString(ctx, cs); }
            else { jam_node_clear_pending_exception(ctx); ib_styled_str(ctx, b, "symbol", "Symbol()", 8u); }
            JS_FreeValue(ctx, sv);
        } else {
            jam_node_clear_pending_exception(ctx);
            ib_styled_str(ctx, b, "symbol", "Symbol()", 8u);
        }
        return;
    }
    if (JS_IsFunction(ctx, v)) {
        uintptr_t fptr = (uintptr_t)JS_VALUE_GET_PTR(v);
        for (size_t i = 0; i < b->stack_len; i++) {
            if (b->stack[i] == fptr) {
                if (b->stack_ref[i] == 0) b->stack_ref[i] = ++b->next_ref;
                char cyc[32];
                int w = snprintf(cyc, sizeof(cyc), "[Circular *%u]", (unsigned int)b->stack_ref[i]);
                ib_append_snprintf_clamped(b, cyc, sizeof(cyc), w);
                return;
            }
        }
        char fname[128] = {0};
        JSValue nv = JS_GetPropertyStr(ctx, v, "name");
        if (!JS_IsException(nv) && JS_IsString(nv)) {
            const char *ns = JS_ToCString(ctx, nv);
            if (ns) { (void)snprintf(fname, sizeof(fname), "%s", ns); JS_FreeCString(ctx, ns); }
            else jam_node_clear_pending_exception(ctx);
        } else {
            jam_node_clear_pending_exception(ctx);
        }
        JS_FreeValue(ctx, nv);

        if (!b->show_hidden) {
            ib_str(b, "[Function");
            if (fname[0] != '\0') { ib_str(b, ": "); ib_str(b, fname); }
            else ib_str(b, " (anonymous)");
            ib_ch(b, ']');
            return;
        }
        if (b->stack_len >= NODE_INSPECT_MAX_DEPTH) {
            ib_str(b, "[Function]");
            return;
        }
        inspect_fn_hidden(ctx, b, v, fname, fptr, depth);
        return;
    }
    if (!JS_IsObject(v)) { ib_str(b, "[unknown]"); return; }

    uintptr_t ptr = (uintptr_t)JS_VALUE_GET_PTR(v);
    for (size_t i = 0; i < b->stack_len; i++) {
        if (b->stack[i] == ptr) {
            if (b->stack_ref[i] == 0) b->stack_ref[i] = ++b->next_ref;
            char cyc[32];
            int w = snprintf(cyc, sizeof(cyc), "[Circular *%u]", (unsigned int)b->stack_ref[i]);
            ib_append_snprintf_clamped(b, cyc, sizeof(cyc), w);
            return;
        }
    }

    JamWebCtx *wc = jam_web_get_ctx(ctx);
    const JamWebClasses *cls = jam_web_get_cls(ctx);

    if (b->custom_inspect && wc && !JS_IsUndefined(wc->sym_inspect_custom) && b->stack_len < NODE_INSPECT_MAX_DEPTH) {
        JSAtom custom_at = JS_ValueToAtom(ctx, wc->sym_inspect_custom);
        if (custom_at != JS_ATOM_NULL) {
            JSValue cfn = JS_GetProperty(ctx, v, custom_at);
            JS_FreeAtom(ctx, custom_at);
            if (JS_IsException(cfn)) {
                jam_node_clear_pending_exception(ctx);
            } else if (JS_IsFunction(ctx, cfn)) {
                JSValue d_arg = JS_NewInt64(ctx, b->max_depth - depth);
                JSValue opts = JS_NewObject(ctx);
                (void)JS_SetPropertyStr(ctx, opts, "depth", JS_NewInt64(ctx, b->max_depth - depth));
                (void)JS_SetPropertyStr(ctx, opts, "colors", JS_NewBool(ctx, b->colors));
                JSValue self_fn = JS_NewCFunction(ctx, util_inspect_fn, "inspect", 1);
                JSValue args[3] = { d_arg, opts, self_fn };
                size_t sidx = b->stack_len;
                b->stack[sidx] = ptr;
                b->stack_ref[sidx] = 0;
                b->stack_len++;
                JSValue rv = JS_Call(ctx, cfn, v, 3, args);
                b->stack_len--;
                JS_FreeValue(ctx, d_arg);
                JS_FreeValue(ctx, opts);
                JS_FreeValue(ctx, self_fn);
                JS_FreeValue(ctx, cfn);
                if (!JS_IsException(rv)) {
                    if (JS_IsString(rv)) {
                        size_t sl = 0;
                        const char *cs = JS_ToCStringLen(ctx, &sl, rv);
                        if (cs) { ib_append(b, cs, sl); JS_FreeCString(ctx, cs); }
                        else jam_node_clear_pending_exception(ctx);
                    } else {
                        inspect_val(ctx, b, rv, depth + 1);
                    }
                    JS_FreeValue(ctx, rv);
                    return;
                }
                b->has_error = true;
                return;
            } else {
                JS_FreeValue(ctx, cfn);
            }
        } else {
            jam_node_clear_pending_exception(ctx);
        }
    }

    /* URL prototype and URL instances (test-util-inspect-url.js). */
    if (is_url_proto_obj(ctx, v)) {
        ib_str(b, "URL {}");
        return;
    }
    if (cls && cls->url != 0 && JS_GetClassID(v) == cls->url) {
        JSValue href_v = JS_GetPropertyStr(ctx, v, "href");
        if (!JS_IsException(href_v) && JS_IsString(href_v)) {
            const char *hs = JS_ToCString(ctx, href_v);
            if (hs) { ib_str(b, hs); JS_FreeCString(ctx, hs); }
            else jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, href_v);
            return;
        }
        jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, href_v);
        char cname[128];
        get_ctor_name(ctx, v, cname, sizeof(cname));
        if (cname[0] != '\0' && strcmp(cname, "URL") != 0) {
            ib_str(b, cname);
            ib_str(b, " [URL] {}");
        } else {
            ib_str(b, "URL {}");
        }
        return;
    }

    if (JS_IsRegExp(v)) {
        JSValue src_v = JS_GetPropertyStr(ctx, v, "source");
        JSValue flg_v = JS_GetPropertyStr(ctx, v, "flags");
        size_t sl = 0, fl = 0;
        const char *ss = (!JS_IsException(src_v) && JS_IsString(src_v)) ? JS_ToCStringLen(ctx, &sl, src_v) : NULL;
        const char *fs = (!JS_IsException(flg_v) && JS_IsString(flg_v)) ? JS_ToCStringLen(ctx, &fl, flg_v) : NULL;
        if (b->colors && ss) {
            ib_highlight_regexp(ctx, b, ss, sl, fs ? fs : "", fs ? fl : 0u);
        } else if (ss) {
            ib_ch(b, '/');
            ib_append(b, ss, sl);
            ib_ch(b, '/');
            if (fs) ib_append(b, fs, fl);
        } else {
            jam_node_clear_pending_exception(ctx);
            ib_str(b, "/(?:)/");
        }
        if (ss) JS_FreeCString(ctx, ss);
        if (fs) JS_FreeCString(ctx, fs);
        JS_FreeValue(ctx, src_v);
        JS_FreeValue(ctx, flg_v);
        return;
    }

    if (JS_IsDate(v)) {
        JSValue iso = JS_UNDEFINED;
        JSValue fn = JS_GetPropertyStr(ctx, v, "toISOString");
        if (!JS_IsException(fn) && JS_IsFunction(ctx, fn)) {
            iso = JS_Call(ctx, fn, v, 0, NULL);
            if (JS_IsException(iso)) { jam_node_clear_pending_exception(ctx); iso = JS_UNDEFINED; }
        } else {
            jam_node_clear_pending_exception(ctx);
        }
        JS_FreeValue(ctx, fn);
        if (JS_IsString(iso)) {
            size_t sl = 0;
            const char *cs = JS_ToCStringLen(ctx, &sl, iso);
            if (cs) { ib_append(b, cs, sl); JS_FreeCString(ctx, cs); }
            else jam_node_clear_pending_exception(ctx);
        } else {
            ib_str(b, "Invalid Date");
        }
        JS_FreeValue(ctx, iso);
        return;
    }

    bool is_err_obj = JS_IsError(v);
    if (!is_err_obj && wc && JS_IsFunction(ctx, wc->err_ctor)) {
        int io = JS_IsInstanceOf(ctx, v, wc->err_ctor);
        if (io > 0) is_err_obj = true;
        else if (io < 0) jam_node_clear_pending_exception(ctx);
    }
    if (is_err_obj) {
        JSValue sv = JS_GetPropertyStr(ctx, v, "stack");
        if (!JS_IsException(sv) && JS_IsString(sv)) {
            size_t sl = 0;
            const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs && sl > 0) {
                ib_append(b, cs, sl);
                JS_FreeCString(ctx, cs);
                JS_FreeValue(ctx, sv);
                return;
            }
            if (cs) JS_FreeCString(ctx, cs);
            else jam_node_clear_pending_exception(ctx);
        } else {
            jam_node_clear_pending_exception(ctx);
        }
        JS_FreeValue(ctx, sv);
        JSValue tv = JS_ToString(ctx, v);
        if (!JS_IsException(tv)) {
            size_t sl = 0;
            const char *cs = JS_ToCStringLen(ctx, &sl, tv);
            if (cs) {
                if (!JS_IsError(v)) ib_ch(b, '[');
                ib_append(b, cs, sl);
                if (!JS_IsError(v)) ib_ch(b, ']');
                JS_FreeCString(ctx, cs);
            } else jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, tv);
        } else {
            jam_node_clear_pending_exception(ctx);
            ib_str(b, "[Error]");
        }
        return;
    }

    /* ArrayBuffer / SharedArrayBuffer direct inspection (no JS Buffer.prototype calls!). */
    if (JS_IsArrayBuffer(v) || (wc && wc->cid_sab != 0 && JS_GetClassID(v) == wc->cid_sab)) {
        bool is_sab = (wc && wc->cid_sab != 0 && JS_GetClassID(v) == wc->cid_sab);
        size_t sz = 0;
        const uint8_t *ap = JS_GetArrayBuffer(ctx, &sz, v);
        ib_str(b, is_sab ? "SharedArrayBuffer { [Uint8Contents]: " : "ArrayBuffer { [Uint8Contents]: ");
        if (ap) {
            inspect_raw_hex_bytes(b, ap, sz, wc ? (size_t)wc->inspect_max_bytes : 50u);
        } else {
            ib_str(b, "<detached>");
        }
        char blbuf[48];
        int bw = snprintf(blbuf, sizeof(blbuf), ", [byteLength]: %zu }", sz);
        ib_append_snprintf_clamped(b, blbuf, sizeof(blbuf), bw);
        return;
    }

    int ta_type = JS_GetTypedArrayType(v);
    if (ta_type >= 0) {
        char tname[128];
        get_ctor_name(ctx, v, tname, sizeof(tname));
        if (tname[0] == '\0') (void)snprintf(tname, sizeof(tname), "TypedArray");

        bool is_buf_ta = (ta_type == JS_TYPED_ARRAY_UINT8 && strcmp(tname, "Buffer") == 0);
        size_t bo = 0, bl = 0, bpe = 1;
        JSValue ab = JS_GetTypedArrayBuffer(ctx, v, &bo, &bl, &bpe);
        if (JS_IsException(ab)) {
            jam_node_clear_pending_exception(ctx);
            if (is_buf_ta) { ib_str(b, "<Buffer >"); }
            else { ib_str(b, tname); ib_str(b, "(0) []"); }
            return;
        }
        size_t asz = 0;
        uint8_t *ap = JS_GetArrayBuffer(ctx, &asz, ab);
        if (!ap || bpe == 0 || bo > asz) {
            jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, ab);
            if (is_buf_ta) { ib_str(b, "<Buffer >"); }
            else { ib_str(b, tname); ib_str(b, "(0) []"); }
            return;
        }
        size_t avail = asz - bo;
        size_t byte_len = bl < avail ? bl : avail;
        if (is_buf_ta) {
            ib_str(b, "<Buffer");
            size_t max_b = wc ? (size_t)wc->inspect_max_bytes : 50u;
            size_t lim = byte_len < max_b ? byte_len : max_b;
            const uint8_t *base = ap + bo;
            static const char kHex[] = "0123456789abcdef";
            for (size_t i = 0; i < lim && !b->oom && b->len < NODE_INSPECT_MAX_OUT; i++) {
                char sp3[3] = { ' ', kHex[base[i] >> 4], kHex[base[i] & 0x0Fu] };
                ib_append(b, sp3, 3u);
            }
            if (byte_len > lim) {
                char more[48];
                int mw = snprintf(more, sizeof(more), " ... %zu more byte%s",
                                  byte_len - lim, (byte_len - lim == 1u) ? "" : "s");
                ib_append_snprintf_clamped(b, more, sizeof(more), mw);
            }
            ib_ch(b, '>');
            JS_FreeValue(ctx, ab);
            return;
        }
        size_t count = byte_len / bpe;
        ib_str(b, tname);
        char hdr[48];
        int w = snprintf(hdr, sizeof(hdr), "(%zu) [", count);
        ib_append_snprintf_clamped(b, hdr, sizeof(hdr), w);
        size_t max_items = b->max_array > 0 ? (size_t)b->max_array : 0u;
        size_t lim = count < max_items ? count : max_items;
        const uint8_t *base = ap + bo;
        for (size_t i = 0; i < lim && !b->oom && b->len < NODE_INSPECT_MAX_OUT; i++) {
            const uint8_t *ep = base + (i * bpe);
            char eb[64];
            int ew = 0;
            ib_str(b, i == 0 ? " " : ", ");
            switch (ta_type) {
                case JS_TYPED_ARRAY_UINT8:
                case JS_TYPED_ARRAY_UINT8C:
                    ew = snprintf(eb, sizeof(eb), "%u", (unsigned int)ep[0]);
                    break;
                case JS_TYPED_ARRAY_INT8: {
                    int8_t x = 0; memcpy(&x, ep, sizeof(x));
                    ew = snprintf(eb, sizeof(eb), "%d", (int)x);
                    break;
                }
                case JS_TYPED_ARRAY_UINT16: {
                    uint16_t x = 0; memcpy(&x, ep, sizeof(x));
                    ew = snprintf(eb, sizeof(eb), "%u", (unsigned int)x);
                    break;
                }
                case JS_TYPED_ARRAY_INT16: {
                    int16_t x = 0; memcpy(&x, ep, sizeof(x));
                    ew = snprintf(eb, sizeof(eb), "%d", (int)x);
                    break;
                }
                case JS_TYPED_ARRAY_UINT32: {
                    uint32_t x = 0; memcpy(&x, ep, sizeof(x));
                    ew = snprintf(eb, sizeof(eb), "%u", (unsigned int)x);
                    break;
                }
                case JS_TYPED_ARRAY_INT32: {
                    int32_t x = 0; memcpy(&x, ep, sizeof(x));
                    ew = snprintf(eb, sizeof(eb), "%d", (int)x);
                    break;
                }
                case JS_TYPED_ARRAY_FLOAT32: {
                    float x = 0.0f; memcpy(&x, ep, sizeof(x));
                    if (isnan(x)) { ib_str(b, "NaN"); break; }
                    if (isinf(x)) { ib_str(b, signbit(x) ? "-Infinity" : "Infinity"); break; }
                    ew = snprintf(eb, sizeof(eb), "%g", (double)x);
                    break;
                }
                case JS_TYPED_ARRAY_FLOAT64: {
                    double x = 0.0; memcpy(&x, ep, sizeof(x));
                    if (isnan(x)) { ib_str(b, "NaN"); break; }
                    if (isinf(x)) { ib_str(b, signbit(x) ? "-Infinity" : "Infinity"); break; }
                    ew = snprintf(eb, sizeof(eb), "%g", x);
                    break;
                }
                case JS_TYPED_ARRAY_BIG_INT64: {
                    int64_t x = 0; memcpy(&x, ep, sizeof(x));
                    ew = snprintf(eb, sizeof(eb), "%lldn", (long long)x);
                    break;
                }
                case JS_TYPED_ARRAY_BIG_UINT64: {
                    uint64_t x = 0; memcpy(&x, ep, sizeof(x));
                    ew = snprintf(eb, sizeof(eb), "%llun", (unsigned long long)x);
                    break;
                }
                default:
                    ew = snprintf(eb, sizeof(eb), "%u", (unsigned int)ep[0]);
                    break;
            }
            if (ew > 0) ib_append_snprintf_clamped(b, eb, sizeof(eb), ew);
        }
        if (count > lim) {
            char more[48];
            int mw = snprintf(more, sizeof(more), "%s... %zu more items", lim > 0 ? ", " : " ", count - lim);
            ib_append_snprintf_clamped(b, more, sizeof(more), mw);
        }
        if (count > 0) ib_str(b, " ]");
        else ib_ch(b, ']');
        JS_FreeValue(ctx, ab);
        return;
    }

    if (depth > b->max_depth || b->stack_len >= NODE_INSPECT_MAX_DEPTH) {
        if (JS_IsArray(v)) { ib_styled_str(ctx, b, "special", "[Array]", 7u); }
        else { ib_styled_str(ctx, b, "special", "[Object]", 8u); }
        return;
    }

    size_t sidx = b->stack_len;
    b->stack[sidx] = ptr;
    b->stack_ref[sidx] = 0;
    b->stack_len++;

    if (JS_IsArray(v)) {
        char cname[128];
        get_ctor_name(ctx, v, cname, sizeof(cname));
        bool is_sub = (cname[0] != '\0' && strcmp(cname, "Array") != 0);
        int64_t len = 0;
        if (JS_GetLength(ctx, v, &len) < 0) {
            jam_node_clear_pending_exception(ctx);
            ib_str(b, "[Array]");
            b->stack_len--;
            return;
        }
        /* Extra non-index own properties (e.g., Foobar extends Array { aaa: true }). */
        JSPropertyEnum *tab = NULL;
        uint32_t pcnt = 0;
        uint32_t extra_cnt = 0;
        if (JS_GetOwnPropertyNames(ctx, &tab, &pcnt, v, JS_GPN_STRING_MASK | (b->show_hidden ? 0 : JS_GPN_ENUM_ONLY)) == 0) {
            for (uint32_t i = 0; i < pcnt; i++) {
                const char *ks = JS_AtomToCString(ctx, tab[i].atom);
                if (!ks) { jam_node_clear_pending_exception(ctx); continue; }
                bool is_idx = (ks[0] != '\0');
                for (const char *p = ks; *p; p++) {
                    if (*p < '0' || *p > '9') { is_idx = false; break; }
                }
                if (strcmp(ks, "length") != 0 && !is_idx) extra_cnt++;
                JS_FreeCString(ctx, ks);
            }
        }
        if (is_sub) {
            char hdr[160];
            int w = snprintf(hdr, sizeof(hdr), "%s(%lld) ", cname, (long long)len);
            ib_append_snprintf_clamped(b, hdr, sizeof(hdr), w);
        }
        if (len <= 0 && extra_cnt == 0 && !b->show_hidden) {
            if (tab) JS_FreePropertyEnum(ctx, tab, pcnt);
            ib_str(b, "[]");
            b->stack_len--;
            return;
        }
        bool multiline = (b->show_hidden && b->compact != 0 && len > 0);
        ib_str(b, multiline ? "[\n" : "[ ");
        int64_t lim = len < b->max_array ? len : b->max_array;
        int64_t i = 0;
        bool wrote = false;
        while (i < lim && !b->oom && !b->has_error && b->len < NODE_INSPECT_MAX_OUT) {
            JSAtom idx_at = JS_NewAtomUInt32(ctx, (uint32_t)i);
            JSPropertyDescriptor desc;
            int has = JS_GetOwnProperty(ctx, &desc, v, idx_at);
            JS_FreeAtom(ctx, idx_at);
            if (has == 0) {
                int64_t empty_start = i;
                while (i < lim) {
                    JSAtom ia = JS_NewAtomUInt32(ctx, (uint32_t)i);
                    JSPropertyDescriptor d2;
                    int h2 = JS_GetOwnProperty(ctx, &d2, v, ia);
                    JS_FreeAtom(ctx, ia);
                    if (h2 != 0) {
                        if (h2 > 0) { JS_FreeValue(ctx, d2.value); JS_FreeValue(ctx, d2.getter); JS_FreeValue(ctx, d2.setter); }
                        break;
                    }
                    i++;
                }
                if (wrote) ib_str(b, multiline ? ",\n" : ", ");
                if (multiline) for (int64_t sp = 0; sp < b->indent + 2; sp++) ib_ch(b, ' ');
                int64_t ec = i - empty_start;
                char eb[48];
                int ew = snprintf(eb, sizeof(eb), "<%lld empty item%s>", (long long)ec, ec == 1 ? "" : "s");
                ib_append_snprintf_clamped(b, eb, sizeof(eb), ew);
                wrote = true;
                continue;
            }
            if (has > 0) {
                JS_FreeValue(ctx, desc.value);
                JS_FreeValue(ctx, desc.getter);
                JS_FreeValue(ctx, desc.setter);
            }
            if (wrote) ib_str(b, multiline ? ",\n" : ", ");
            if (multiline) for (int64_t sp = 0; sp < b->indent + 2; sp++) ib_ch(b, ' ');
            JSValue elem = JS_GetPropertyUint32(ctx, v, (uint32_t)i);
            if (JS_IsException(elem)) { jam_node_clear_pending_exception(ctx); ib_str(b, "[Throws]"); }
            else {
                int64_t saved_ind = b->indent;
                if (multiline) b->indent += 2;
                inspect_val(ctx, b, elem, depth + 1);
                b->indent = saved_ind;
                JS_FreeValue(ctx, elem);
            }
            wrote = true;
            i++;
        }
        if (len > lim && !b->oom) {
            if (wrote) ib_str(b, multiline ? ",\n" : ", ");
            char more[48];
            int w = snprintf(more, sizeof(more), "... %lld more items", (long long)(len - lim));
            ib_append_snprintf_clamped(b, more, sizeof(more), w);
            wrote = true;
        }
        if (tab) {
            for (uint32_t pi = 0; pi < pcnt && !b->oom && !b->has_error; pi++) {
                size_t kl = 0;
                const char *ks = JS_AtomToCStringLen(ctx, &kl, tab[pi].atom);
                if (!ks) { jam_node_clear_pending_exception(ctx); continue; }
                bool is_idx = (kl > 0);
                for (size_t k = 0; k < kl; k++) {
                    if (ks[k] < '0' || ks[k] > '9') { is_idx = false; break; }
                }
                bool is_len = (kl == 6 && memcmp(ks, "length", 6) == 0);
                if (is_idx || (!b->show_hidden && is_len)) {
                    JS_FreeCString(ctx, ks);
                    continue;
                }
                if (wrote) ib_str(b, multiline ? ",\n" : ", ");
                if (multiline) for (int64_t sp = 0; sp < b->indent + 2; sp++) ib_ch(b, ' ');
                if (is_len && b->show_hidden) ib_str(b, "[length]");
                else ib_append(b, ks, kl);
                JS_FreeCString(ctx, ks);
                ib_str(b, ": ");
                JSValue pv = JS_GetProperty(ctx, v, tab[pi].atom);
                if (JS_IsException(pv)) { jam_node_clear_pending_exception(ctx); ib_str(b, "[Throws]"); }
                else { inspect_val(ctx, b, pv, depth + 1); JS_FreeValue(ctx, pv); }
                wrote = true;
            }
            JS_FreePropertyEnum(ctx, tab, pcnt);
        }
        if (multiline) {
            ib_ch(b, '\n');
            for (int64_t sp = 0; sp < b->indent; sp++) ib_ch(b, ' ');
            ib_ch(b, ']');
        } else {
            ib_str(b, " ]");
        }
    } else if (JS_IsMap(v) && wc && JS_IsFunction(ctx, wc->map_entries)) {
        JSValue sz_v = JS_GetPropertyStr(ctx, v, "size");
        uint32_t sz = 0;
        if (!JS_IsException(sz_v)) {
            if (JS_ToUint32(ctx, &sz, sz_v) != 0) jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, sz_v);
        } else {
            jam_node_clear_pending_exception(ctx);
        }
        char hdr[32]; int w = snprintf(hdr, sizeof(hdr), "Map(%u) {", (unsigned int)sz);
        ib_append_snprintf_clamped(b, hdr, sizeof(hdr), w);
        JSValue it = JS_Call(ctx, wc->map_entries, v, 0, NULL);
        if (!JS_IsException(it)) {
            JSValue next_fn = JS_GetPropertyStr(ctx, it, "next");
            if (!JS_IsException(next_fn) && JS_IsFunction(ctx, next_fn)) {
                int64_t cnt = 0;
                while (cnt < b->max_array && !b->oom && !b->has_error && b->len < NODE_INSPECT_MAX_OUT) {
                    JSValue step = JS_Call(ctx, next_fn, it, 0, NULL);
                    if (JS_IsException(step)) { jam_node_clear_pending_exception(ctx); break; }
                    JSValue dv = JS_GetPropertyStr(ctx, step, "done");
                    if (JS_IsException(dv)) { jam_node_clear_pending_exception(ctx); JS_FreeValue(ctx, step); break; }
                    int done = JS_ToBool(ctx, dv); JS_FreeValue(ctx, dv);
                    if (done) { JS_FreeValue(ctx, step); break; }
                    JSValue pair = JS_GetPropertyStr(ctx, step, "value");
                    JS_FreeValue(ctx, step);
                    if (JS_IsException(pair)) { jam_node_clear_pending_exception(ctx); break; }
                    JSValue mk = JS_GetPropertyUint32(ctx, pair, 0);
                    JSValue mv = JS_GetPropertyUint32(ctx, pair, 1);
                    JS_FreeValue(ctx, pair);
                    if (JS_IsException(mk) || JS_IsException(mv)) {
                        jam_node_clear_pending_exception(ctx);
                        JS_FreeValue(ctx, mk); JS_FreeValue(ctx, mv);
                        break;
                    }
                    ib_str(b, cnt == 0 ? " " : ", ");
                    inspect_val(ctx, b, mk, depth + 1);
                    if (!b->has_error) {
                        ib_str(b, " => ");
                        inspect_val(ctx, b, mv, depth + 1);
                    }
                    JS_FreeValue(ctx, mk); JS_FreeValue(ctx, mv);
                    cnt++;
                }
                if (cnt > 0) ib_ch(b, ' ');
            } else {
                jam_node_clear_pending_exception(ctx);
            }
            JS_FreeValue(ctx, next_fn);
            JS_FreeValue(ctx, it);
        } else jam_node_clear_pending_exception(ctx);
        ib_ch(b, '}');
    } else if (JS_IsSet(v) && wc && JS_IsFunction(ctx, wc->set_values)) {
        JSValue sz_v = JS_GetPropertyStr(ctx, v, "size");
        uint32_t sz = 0;
        if (!JS_IsException(sz_v)) {
            if (JS_ToUint32(ctx, &sz, sz_v) != 0) jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, sz_v);
        } else {
            jam_node_clear_pending_exception(ctx);
        }
        char hdr[32]; int w = snprintf(hdr, sizeof(hdr), "Set(%u) {", (unsigned int)sz);
        ib_append_snprintf_clamped(b, hdr, sizeof(hdr), w);
        JSValue it = JS_Call(ctx, wc->set_values, v, 0, NULL);
        if (!JS_IsException(it)) {
            JSValue next_fn = JS_GetPropertyStr(ctx, it, "next");
            if (!JS_IsException(next_fn) && JS_IsFunction(ctx, next_fn)) {
                int64_t cnt = 0;
                while (cnt < b->max_array && !b->oom && !b->has_error && b->len < NODE_INSPECT_MAX_OUT) {
                    JSValue step = JS_Call(ctx, next_fn, it, 0, NULL);
                    if (JS_IsException(step)) { jam_node_clear_pending_exception(ctx); break; }
                    JSValue dv = JS_GetPropertyStr(ctx, step, "done");
                    if (JS_IsException(dv)) { jam_node_clear_pending_exception(ctx); JS_FreeValue(ctx, step); break; }
                    int done = JS_ToBool(ctx, dv); JS_FreeValue(ctx, dv);
                    if (done) { JS_FreeValue(ctx, step); break; }
                    JSValue item = JS_GetPropertyStr(ctx, step, "value");
                    JS_FreeValue(ctx, step);
                    if (JS_IsException(item)) { jam_node_clear_pending_exception(ctx); break; }
                    ib_str(b, cnt == 0 ? " " : ", ");
                    inspect_val(ctx, b, item, depth + 1);
                    JS_FreeValue(ctx, item);
                    cnt++;
                }
                if (cnt > 0) ib_ch(b, ' ');
            } else {
                jam_node_clear_pending_exception(ctx);
            }
            JS_FreeValue(ctx, next_fn);
            JS_FreeValue(ctx, it);
        } else jam_node_clear_pending_exception(ctx);
        ib_ch(b, '}');
    } else {
        inspect_plain_object(ctx, b, wc, v, sidx, depth);
    }
    b->stack_len--;
}

static void apply_inspect_opts_obj(JSContext *ctx, InspBuf *b, JSValueConst opts) {
    if (JS_IsUndefined(opts) || JS_IsNull(opts) || !is_obj_or_fn(ctx, opts)) return;

    JSValue dv = JS_GetPropertyStr(ctx, opts, "depth");
    if (!JS_IsException(dv) && !JS_IsUndefined(dv)) {
        if (JS_IsNull(dv)) {
            b->max_depth = (int64_t)NODE_INSPECT_MAX_DEPTH;
        } else {
            double d = 0.0;
            if (JS_ToFloat64(ctx, &d, dv) == 0) {
                if (isnan(d)) b->max_depth = 2;
                else if (isinf(d)) b->max_depth = d > 0.0 ? (int64_t)NODE_INSPECT_MAX_DEPTH : -1;
                else if (d >= (double)NODE_INSPECT_MAX_DEPTH) b->max_depth = (int64_t)NODE_INSPECT_MAX_DEPTH;
                else if (d < 0.0) b->max_depth = -1;
                else b->max_depth = (int64_t)d;
            } else jam_node_clear_pending_exception(ctx);
        }
    } else jam_node_clear_pending_exception(ctx);
    JS_FreeValue(ctx, dv);

    JSValue mv = JS_GetPropertyStr(ctx, opts, "maxArrayLength");
    if (!JS_IsException(mv) && !JS_IsUndefined(mv)) {
        if (JS_IsNull(mv)) b->max_array = INT64_MAX;
        else {
            int64_t ma = 100;
            if (JS_ToInt64(ctx, &ma, mv) == 0) { if (ma >= 0) b->max_array = ma; }
            else jam_node_clear_pending_exception(ctx);
        }
    } else jam_node_clear_pending_exception(ctx);
    JS_FreeValue(ctx, mv);

    JSValue ci = JS_GetPropertyStr(ctx, opts, "customInspect");
    if (!JS_IsException(ci) && !JS_IsUndefined(ci)) b->custom_inspect = JS_ToBool(ctx, ci) ? 1u : 0u;
    else jam_node_clear_pending_exception(ctx);
    JS_FreeValue(ctx, ci);

    JSValue sh = JS_GetPropertyStr(ctx, opts, "showHidden");
    if (!JS_IsException(sh) && !JS_IsUndefined(sh)) b->show_hidden = JS_ToBool(ctx, sh) ? 1u : 0u;
    else jam_node_clear_pending_exception(ctx);
    JS_FreeValue(ctx, sh);

    JSValue gt = JS_GetPropertyStr(ctx, opts, "getters");
    if (!JS_IsException(gt) && !JS_IsUndefined(gt)) b->getters = JS_ToBool(ctx, gt) ? 1u : 0u;
    else jam_node_clear_pending_exception(ctx);
    JS_FreeValue(ctx, gt);

    JSValue co = JS_GetPropertyStr(ctx, opts, "colors");
    if (!JS_IsException(co) && !JS_IsUndefined(co)) b->colors = JS_ToBool(ctx, co) ? 1u : 0u;
    else jam_node_clear_pending_exception(ctx);
    JS_FreeValue(ctx, co);

    JSValue ns = JS_GetPropertyStr(ctx, opts, "numericSeparator");
    if (!JS_IsException(ns) && !JS_IsUndefined(ns)) b->numeric_separator = JS_ToBool(ctx, ns) ? 1u : 0u;
    else jam_node_clear_pending_exception(ctx);
    JS_FreeValue(ctx, ns);

    JSValue cp = JS_GetPropertyStr(ctx, opts, "compact");
    if (!JS_IsException(cp) && !JS_IsUndefined(cp)) {
        if (JS_IsBool(cp)) b->compact = JS_ToBool(ctx, cp) ? 3 : 0;
        else {
            int64_t cv = 3;
            if (JS_ToInt64(ctx, &cv, cp) == 0) b->compact = cv;
            else jam_node_clear_pending_exception(ctx);
        }
    } else jam_node_clear_pending_exception(ctx);
    JS_FreeValue(ctx, cp);
}

static JSValue inspect_with_opts(JSContext *ctx, JSValueConst val, JSValueConst opts) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (wc && wc->inspect_active_depth >= NODE_INSPECT_MAX_DEPTH) {
        return JS_NewString(ctx, "[Object]");
    }
    InspBuf b;
    memset(&b, 0, sizeof(b));
    b.max_depth = 2;
    b.max_array = 100;
    b.compact = 3;
    b.custom_inspect = 1u;
    if (wc && !JS_IsUndefined(wc->util_inspect_default_opts)) {
        apply_inspect_opts_obj(ctx, &b, wc->util_inspect_default_opts);
    }
    apply_inspect_opts_obj(ctx, &b, opts);
    if (wc) wc->inspect_active_depth++;
    inspect_val(ctx, &b, val, 0);
    if (wc) wc->inspect_active_depth--;
    if (b.has_error) {
        free(b.data);
        return JS_EXCEPTION;
    }
    JSValue res = JS_NewStringLen(ctx, b.data ? b.data : "", b.len);
    free(b.data);
    return res;
}

JSValue jam_node_inspect_val(JSContext *ctx, JSValueConst val) {
    return inspect_with_opts(ctx, val, JS_UNDEFINED);
}

static JSValue util_inspect_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_NewString(ctx, "undefined");
    return inspect_with_opts(ctx, argv[0], argc >= 2 ? argv[1] : JS_UNDEFINED);
}

/* ============================================================================
 * node:util — format() / formatWithOptions()
 * ============================================================================ */

static void ib_format_s_arg(JSContext *ctx, InspBuf *b, JSValueConst a, JSValueConst opts) {
    if (JS_IsUndefined(a)) { ib_str(b, "undefined"); return; }
    if (JS_IsNull(a)) { ib_str(b, "null"); return; }
    if (JS_IsBool(a)) { ib_str(b, JS_ToBool(ctx, a) ? "true" : "false"); return; }
    if (JS_IsSymbol(a)) {
        JSValue sv = jam_node_sym_to_desc_string(ctx, a);
        if (!JS_IsException(sv)) {
            size_t sl = 0; const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs) { ib_append(b, cs, sl); JS_FreeCString(ctx, cs); }
            else jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, sv);
        } else jam_node_clear_pending_exception(ctx);
        return;
    }
    if (JS_IsNumber(a)) {
        double d = 0.0;
        if (JS_ToFloat64(ctx, &d, a) == 0 && d == 0.0 && signbit(d)) { ib_str(b, "-0"); return; }
        JSValue sv = JS_ToString(ctx, a);
        if (!JS_IsException(sv)) {
            size_t sl = 0; const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs) { ib_num_sep(b, cs, sl, false); JS_FreeCString(ctx, cs); }
            else jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, sv);
        } else jam_node_clear_pending_exception(ctx);
        return;
    }
    if (JS_IsBigInt(a)) {
        JSValue sv = JS_ToString(ctx, a);
        if (!JS_IsException(sv)) {
            size_t sl = 0; const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs) { ib_num_sep(b, cs, sl, true); JS_FreeCString(ctx, cs); }
            else jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, sv);
        } else jam_node_clear_pending_exception(ctx);
        return;
    }
    if (JS_IsString(a)) {
        size_t sl = 0; const char *cs = JS_ToCStringLen(ctx, &sl, a);
        if (cs) { ib_append(b, cs, sl); JS_FreeCString(ctx, cs); }
        else jam_node_clear_pending_exception(ctx);
        return;
    }
    if (JS_IsFunction(ctx, a)) {
        JSValue sv = JS_ToString(ctx, a);
        if (!JS_IsException(sv)) {
            size_t sl = 0; const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs) { ib_append(b, cs, sl); JS_FreeCString(ctx, cs); }
            else jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, sv);
        } else jam_node_clear_pending_exception(ctx);
        return;
    }
    if (JS_IsObject(a) && !JS_IsDate(a) && !JS_IsRegExp(a) && !JS_IsError(a)) {
        /* Check custom Symbol.toPrimitive or non-default toString. */
        JSValue tp = JS_GetPropertyStr(ctx, a, "toString");
        if (!JS_IsException(tp) && JS_IsFunction(ctx, tp)) {
            JSValue obj_proto_ts = JS_UNDEFINED;
            JamWebCtx *wc = jam_web_get_ctx(ctx);
            if (wc && JS_IsObject(wc->obj_ctor)) {
                JSValue op = JS_GetPropertyStr(ctx, wc->obj_ctor, "prototype");
                if (JS_IsObject(op)) obj_proto_ts = JS_GetPropertyStr(ctx, op, "toString");
                JS_FreeValue(ctx, op);
            }
            bool is_default = JS_IsFunction(ctx, obj_proto_ts) &&
                              JS_VALUE_GET_PTR(tp) == JS_VALUE_GET_PTR(obj_proto_ts);
            JS_FreeValue(ctx, obj_proto_ts);
            if (!is_default && !JS_IsArray(a)) {
                JSValue sr = JS_Call(ctx, tp, a, 0, NULL);
                JS_FreeValue(ctx, tp);
                if (!JS_IsException(sr)) {
                    size_t sl = 0; const char *cs = JS_ToCStringLen(ctx, &sl, sr);
                    if (cs) { ib_append(b, cs, sl); JS_FreeCString(ctx, cs); }
                    else jam_node_clear_pending_exception(ctx);
                    JS_FreeValue(ctx, sr);
                    return;
                }
                jam_node_clear_pending_exception(ctx);
            } else {
                JS_FreeValue(ctx, tp);
            }
        } else {
            jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, tp);
        }
        /* Also check Symbol.toPrimitive. */
        JSValue sym_tp = JS_UNDEFINED;
        {
            JSValue g = JS_GetGlobalObject(ctx);
            JSValue sc = JS_GetPropertyStr(ctx, g, "Symbol");
            if (JS_IsObject(sc)) sym_tp = JS_GetPropertyStr(ctx, sc, "toPrimitive");
            JS_FreeValue(ctx, sc);
            JS_FreeValue(ctx, g);
        }
        if (JS_IsSymbol(sym_tp)) {
            JSAtom sat = JS_ValueToAtom(ctx, sym_tp);
            JS_FreeValue(ctx, sym_tp);
            if (sat != JS_ATOM_NULL) {
                JSValue tpf = JS_GetProperty(ctx, a, sat);
                JS_FreeAtom(ctx, sat);
                if (!JS_IsException(tpf) && JS_IsFunction(ctx, tpf)) {
                    JSValue hint = JS_NewString(ctx, "string");
                    JSValue sr = JS_Call(ctx, tpf, a, 1, &hint);
                    JS_FreeValue(ctx, hint);
                    JS_FreeValue(ctx, tpf);
                    if (!JS_IsException(sr)) {
                        JSValue sstr = JS_ToString(ctx, sr);
                        JS_FreeValue(ctx, sr);
                        if (!JS_IsException(sstr)) {
                            size_t sl = 0; const char *cs = JS_ToCStringLen(ctx, &sl, sstr);
                            if (cs) { ib_append(b, cs, sl); JS_FreeCString(ctx, cs); }
                            else jam_node_clear_pending_exception(ctx);
                            JS_FreeValue(ctx, sstr);
                            return;
                        }
                    }
                    jam_node_clear_pending_exception(ctx);
                } else {
                    jam_node_clear_pending_exception(ctx);
                    JS_FreeValue(ctx, tpf);
                }
            }
        } else {
            JS_FreeValue(ctx, sym_tp);
        }
    }
    /* Fallback: inspect with depth: 0, colors: false, compact: 3. */
    JSValue s_opts = JS_NewObject(ctx);
    (void)JS_SetPropertyStr(ctx, s_opts, "depth", JS_NewInt32(ctx, 0));
    (void)JS_SetPropertyStr(ctx, s_opts, "colors", JS_NewBool(ctx, 0));
    (void)JS_SetPropertyStr(ctx, s_opts, "compact", JS_NewInt32(ctx, 3));
    if (is_obj_or_fn(ctx, opts)) {
        JSValue cv = JS_GetPropertyStr(ctx, opts, "compact");
        if (!JS_IsException(cv) && !JS_IsUndefined(cv)) {
            (void)JS_SetPropertyStr(ctx, s_opts, "compact", cv);
        } else {
            jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, cv);
        }
    }
    JSValue iv = inspect_with_opts(ctx, a, s_opts);
    JS_FreeValue(ctx, s_opts);
    if (!JS_IsException(iv)) {
        size_t il = 0; const char *is = JS_ToCStringLen(ctx, &il, iv);
        if (is) { ib_append(b, is, il); JS_FreeCString(ctx, is); }
        else jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, iv);
    } else {
        jam_node_clear_pending_exception(ctx);
    }
}

static JSValue format_impl(JSContext *ctx, JSValueConst opts, int argc, JSValueConst *argv) {
    if (argc < 1) return JS_NewString(ctx, "");
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    InspBuf b;
    memset(&b, 0, sizeof(b));
    b.max_depth = 2;
    b.max_array = 100;
    b.compact = 3;
    b.custom_inspect = 1u;
    if (wc && !JS_IsUndefined(wc->util_inspect_default_opts)) {
        apply_inspect_opts_obj(ctx, &b, wc->util_inspect_default_opts);
    }
    apply_inspect_opts_obj(ctx, &b, opts);

    int start_idx = 0;
    if (JS_IsString(argv[0]) && argc > 1) {
        size_t flen = 0;
        const char *fmt = JS_ToCStringLen(ctx, &flen, argv[0]);
        if (fmt) {
            int ai = 1;
            for (size_t i = 0; i < flen && !b.oom && b.len < NODE_INSPECT_MAX_OUT; i++) {
                if (fmt[i] == '%' && i + 1u < flen) {
                    char sp = fmt[i + 1u];
                    if (sp == '%') { ib_ch(&b, '%'); i++; continue; }
                    if (ai < argc && (sp == 's' || sp == 'd' || sp == 'i' || sp == 'f' ||
                                      sp == 'j' || sp == 'o' || sp == 'O' || sp == 'c')) {
                        i++;
                        JSValueConst a = argv[ai++];
                        if (sp == 'c') continue;
                        if (sp == 's') {
                            ib_format_s_arg(ctx, &b, a, opts);
                        } else if (sp == 'd') {
                            if (JS_IsBigInt(a)) {
                                JSValue sv = JS_ToString(ctx, a);
                                if (!JS_IsException(sv)) {
                                    size_t sl = 0; const char *cs = JS_ToCStringLen(ctx, &sl, sv);
                                    if (cs) { ib_num_sep(&b, cs, sl, true); JS_FreeCString(ctx, cs); }
                                    else jam_node_clear_pending_exception(ctx);
                                    JS_FreeValue(ctx, sv);
                                } else jam_node_clear_pending_exception(ctx);
                            } else if (JS_IsSymbol(a)) {
                                ib_str(&b, "NaN");
                            } else {
                                double d = 0.0;
                                if (JS_ToFloat64(ctx, &d, a) == 0) {
                                    if (isnan(d)) ib_str(&b, "NaN");
                                    else if (isinf(d)) ib_str(&b, signbit(d) ? "-Infinity" : "Infinity");
                                    else if (d == 0.0 && signbit(d)) ib_str(&b, "-0");
                                    else {
                                        JSValue nv = JS_NewFloat64(ctx, d);
                                        JSValue sv = JS_ToString(ctx, nv);
                                        JS_FreeValue(ctx, nv);
                                        if (!JS_IsException(sv)) {
                                            size_t sl = 0; const char *cs = JS_ToCStringLen(ctx, &sl, sv);
                                            if (cs) { ib_num_sep(&b, cs, sl, false); JS_FreeCString(ctx, cs); }
                                            else jam_node_clear_pending_exception(ctx);
                                            JS_FreeValue(ctx, sv);
                                        } else jam_node_clear_pending_exception(ctx);
                                    }
                                } else {
                                    jam_node_clear_pending_exception(ctx);
                                    ib_str(&b, "NaN");
                                }
                            }
                        } else if (sp == 'i') {
                            if (JS_IsBigInt(a)) {
                                JSValue sv = JS_ToString(ctx, a);
                                if (!JS_IsException(sv)) {
                                    size_t sl = 0; const char *cs = JS_ToCStringLen(ctx, &sl, sv);
                                    if (cs) { ib_num_sep(&b, cs, sl, true); JS_FreeCString(ctx, cs); }
                                    else jam_node_clear_pending_exception(ctx);
                                    JS_FreeValue(ctx, sv);
                                } else jam_node_clear_pending_exception(ctx);
                            } else if (JS_IsSymbol(a)) {
                                ib_str(&b, "NaN");
                            } else {
                                JSValue g = JS_GetGlobalObject(ctx);
                                JSValue pi_fn = JS_GetPropertyStr(ctx, g, "parseInt");
                                JS_FreeValue(ctx, g);
                                JSValue parsed = JS_IsFunction(ctx, pi_fn) ? JS_Call(ctx, pi_fn, JS_UNDEFINED, 1, &a) : JS_NAN;
                                JS_FreeValue(ctx, pi_fn);
                                if (JS_IsException(parsed)) {
                                    jam_node_clear_pending_exception(ctx);
                                    ib_str(&b, "NaN");
                                } else {
                                    double d = 0.0;
                                    if (JS_ToFloat64(ctx, &d, parsed) == 0 && d == 0.0 && signbit(d)) {
                                        ib_str(&b, "-0");
                                    } else {
                                        JSValue sv = JS_ToString(ctx, parsed);
                                        if (!JS_IsException(sv)) {
                                            size_t sl = 0; const char *cs = JS_ToCStringLen(ctx, &sl, sv);
                                            if (cs) { ib_num_sep(&b, cs, sl, false); JS_FreeCString(ctx, cs); }
                                            else jam_node_clear_pending_exception(ctx);
                                            JS_FreeValue(ctx, sv);
                                        } else jam_node_clear_pending_exception(ctx);
                                    }
                                    JS_FreeValue(ctx, parsed);
                                }
                            }
                        } else if (sp == 'f') {
                            if (JS_IsSymbol(a)) {
                                ib_str(&b, "NaN");
                            } else {
                                JSValue g = JS_GetGlobalObject(ctx);
                                JSValue pf_fn = JS_GetPropertyStr(ctx, g, "parseFloat");
                                JS_FreeValue(ctx, g);
                                JSValue parsed = JS_IsFunction(ctx, pf_fn) ? JS_Call(ctx, pf_fn, JS_UNDEFINED, 1, &a) : JS_NAN;
                                JS_FreeValue(ctx, pf_fn);
                                if (JS_IsException(parsed)) {
                                    jam_node_clear_pending_exception(ctx);
                                    ib_str(&b, "NaN");
                                } else {
                                    double d = 0.0;
                                    if (JS_ToFloat64(ctx, &d, parsed) == 0 && d == 0.0 && signbit(d)) {
                                        ib_str(&b, "-0");
                                    } else {
                                        JSValue sv = JS_ToString(ctx, parsed);
                                        if (!JS_IsException(sv)) {
                                            size_t sl = 0; const char *cs = JS_ToCStringLen(ctx, &sl, sv);
                                            if (cs) { ib_append(&b, cs, sl); JS_FreeCString(ctx, cs); }
                                            else jam_node_clear_pending_exception(ctx);
                                            JS_FreeValue(ctx, sv);
                                        } else jam_node_clear_pending_exception(ctx);
                                    }
                                    JS_FreeValue(ctx, parsed);
                                }
                            }
                        } else if (sp == 'j') {
                            JSValue j = JS_JSONStringify(ctx, a, JS_UNDEFINED, JS_UNDEFINED);
                            if (JS_IsException(j)) {
                                JSValue exc = JS_GetException(ctx);
                                JSValue msg_v = JS_GetPropertyStr(ctx, exc, "message");
                                const char *ms = (!JS_IsException(msg_v) && JS_IsString(msg_v)) ? JS_ToCString(ctx, msg_v) : NULL;
                                bool is_circ = (ms && (strcmp(ms, "circular reference") == 0 ||
                                                       strstr(ms, "circular structure") != NULL ||
                                                       strstr(ms, "cyclic object") != NULL));
                                if (ms) JS_FreeCString(ctx, ms);
                                JS_FreeValue(ctx, msg_v);
                                if (is_circ) {
                                    JS_FreeValue(ctx, exc);
                                    ib_str(&b, "[Circular]");
                                } else {
                                    JS_FreeCString(ctx, fmt);
                                    free(b.data);
                                    return JS_Throw(ctx, exc);
                                }
                            } else if (JS_IsString(j)) {
                                size_t jl = 0; const char *js = JS_ToCStringLen(ctx, &jl, j);
                                if (js) { ib_append(&b, js, jl); JS_FreeCString(ctx, js); }
                                else jam_node_clear_pending_exception(ctx);
                                JS_FreeValue(ctx, j);
                            } else {
                                JS_FreeValue(ctx, j);
                                ib_str(&b, "undefined");
                            }
                        } else if (sp == 'o') {
                            JSValue o_opts = JS_NewObject(ctx);
                            (void)JS_SetPropertyStr(ctx, o_opts, "showHidden", JS_NewBool(ctx, 1));
                            (void)JS_SetPropertyStr(ctx, o_opts, "showProxy", JS_NewBool(ctx, 1));
                            (void)JS_SetPropertyStr(ctx, o_opts, "depth", JS_NewInt32(ctx, 4));
                            JSValue iv = inspect_with_opts(ctx, a, o_opts);
                            JS_FreeValue(ctx, o_opts);
                            if (!JS_IsException(iv)) {
                                size_t il = 0; const char *is = JS_ToCStringLen(ctx, &il, iv);
                                if (is) { ib_append(&b, is, il); JS_FreeCString(ctx, is); }
                                else jam_node_clear_pending_exception(ctx);
                                JS_FreeValue(ctx, iv);
                            } else jam_node_clear_pending_exception(ctx);
                        } else {
                            JSValue iv = inspect_with_opts(ctx, a, opts);
                            if (!JS_IsException(iv)) {
                                size_t il = 0; const char *is = JS_ToCStringLen(ctx, &il, iv);
                                if (is) { ib_append(&b, is, il); JS_FreeCString(ctx, is); }
                                else jam_node_clear_pending_exception(ctx);
                                JS_FreeValue(ctx, iv);
                            } else jam_node_clear_pending_exception(ctx);
                        }
                        continue;
                    }
                }
                ib_ch(&b, fmt[i]);
            }
            JS_FreeCString(ctx, fmt);
            start_idx = ai;
        } else {
            jam_node_clear_pending_exception(ctx);
        }
    }
    for (int i = start_idx; i < argc && !b.oom && b.len < NODE_INSPECT_MAX_OUT; i++) {
        if (i > start_idx || start_idx > 0) ib_ch(&b, ' ');
        if (JS_IsString(argv[i])) {
            size_t sl = 0; const char *cs = JS_ToCStringLen(ctx, &sl, argv[i]);
            if (cs) { ib_append(&b, cs, sl); JS_FreeCString(ctx, cs); }
            else jam_node_clear_pending_exception(ctx);
        } else {
            JSValue iv = inspect_with_opts(ctx, argv[i], opts);
            if (!JS_IsException(iv)) {
                size_t il = 0; const char *is = JS_ToCStringLen(ctx, &il, iv);
                if (is) { ib_append(&b, is, il); JS_FreeCString(ctx, is); }
                else jam_node_clear_pending_exception(ctx);
                JS_FreeValue(ctx, iv);
            } else jam_node_clear_pending_exception(ctx);
        }
    }
    JSValue res = JS_NewStringLen(ctx, b.data ? b.data : "", b.len);
    free(b.data);
    return res;
}

static JSValue util_format(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    return format_impl(ctx, JS_UNDEFINED, argc, argv);
}
static JSValue util_format_with_opts(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || JS_IsNull(argv[0]) || !is_obj_or_fn(ctx, argv[0])) {
        return jam_node_throw_invalid_arg_type(ctx, "inspectOptions", "of type object", argc >= 1 ? argv[0] : JS_UNDEFINED);
    }
    return format_impl(ctx, argv[0], argc - 1, argv + 1);
}

/* ============================================================================
 * node:util — isDeepStrictEqual & isPartialDeepStrictEqual
 * ============================================================================ */

typedef struct EqPair {
    uintptr_t a;
    uintptr_t b;
} EqPair;

typedef struct EqCtx {
    EqPair pairs[NODE_DEEP_EQ_MAX_PAIRS];
    size_t len;
    bool skip_proto;
    bool partial;
    bool loose;
} EqCtx;

static int boxed_kind(JSContext *ctx, JSValueConst v) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !JS_IsObject(v)) return 0;
    JSClassID cid = JS_GetClassID(v);
    if (wc->cid_boolean && cid == wc->cid_boolean) return 1;
    if (wc->cid_number && cid == wc->cid_number) return 2;
    if (wc->cid_string && cid == wc->cid_string) return 3;
    if (wc->cid_bigint && cid == wc->cid_bigint) return 4;
    if (!JS_IsUndefined(wc->sym_to_string) && !JS_IsSymbol(v)) {
        JSValue g = JS_GetGlobalObject(ctx);
        JSValue sc = JS_GetPropertyStr(ctx, g, "Symbol");
        JS_FreeValue(ctx, g);
        if (JS_IsObject(sc)) {
            JSValue sp = JS_GetPropertyStr(ctx, sc, "prototype");
            JSValue svf = JS_GetPropertyStr(ctx, sp, "valueOf");
            JS_FreeValue(ctx, sp);
            if (JS_IsFunction(ctx, svf)) {
                JSValue rv = JS_Call(ctx, svf, v, 0, NULL);
                JS_FreeValue(ctx, svf);
                JS_FreeValue(ctx, sc);
                if (!JS_IsException(rv)) {
                    bool is_sym = JS_IsSymbol(rv);
                    JS_FreeValue(ctx, rv);
                    if (is_sym) return 5;
                } else {
                    jam_node_clear_pending_exception(ctx);
                }
                return 0;
            }
            JS_FreeValue(ctx, svf);
        }
        JS_FreeValue(ctx, sc);
    }
    return 0;
}

static JSValue unbox_val(JSContext *ctx, JSValueConst v, int kind) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) return JS_UNDEFINED;
    if (kind == 1 && JS_IsFunction(ctx, wc->bool_val)) return JS_Call(ctx, wc->bool_val, v, 0, NULL);
    if (kind == 2 && JS_IsFunction(ctx, wc->num_val)) return JS_Call(ctx, wc->num_val, v, 0, NULL);
    if (kind == 3 && JS_IsFunction(ctx, wc->str_val)) return JS_Call(ctx, wc->str_val, v, 0, NULL);
    if (kind == 4 && JS_IsFunction(ctx, wc->bi_val)) return JS_Call(ctx, wc->bi_val, v, 0, NULL);
    if (kind == 5) {
        JSValue g = JS_GetGlobalObject(ctx);
        JSValue sc = JS_GetPropertyStr(ctx, g, "Symbol");
        JSValue sp = JS_GetPropertyStr(ctx, sc, "prototype");
        JSValue svf = JS_GetPropertyStr(ctx, sp, "valueOf");
        JS_FreeValue(ctx, g);
        JS_FreeValue(ctx, sc);
        JS_FreeValue(ctx, sp);
        JSValue rv = JS_IsFunction(ctx, svf) ? JS_Call(ctx, svf, v, 0, NULL) : JS_UNDEFINED;
        JS_FreeValue(ctx, svf);
        return rv;
    }
    return JS_UNDEFINED;
}

static bool deep_eq(JSContext *ctx, EqCtx *ec, JSValueConst a, JSValueConst b) {
    if (ec->loose) {
        if (JS_IsStrictEqual(ctx, a, b) == 1) return true;
        if (!JS_IsObject(a) || !JS_IsObject(b)) {
            const char *src = "(function(x, y) { return x == y; })";
            JSValue fn = JS_Eval(ctx, src, strlen(src), "<deepEq>", JS_EVAL_TYPE_GLOBAL);
            if (JS_IsException(fn)) { jam_node_clear_pending_exception(ctx); return false; }
            JSValue args[2] = { a, b };
            JSValue r = JS_Call(ctx, fn, JS_UNDEFINED, 2, args);
            JS_FreeValue(ctx, fn);
            if (JS_IsException(r)) { jam_node_clear_pending_exception(ctx); return false; }
            bool ok = JS_ToBool(ctx, r) != 0;
            JS_FreeValue(ctx, r);
            return ok;
        }
    } else {
        if (JS_IsSameValue(ctx, a, b) == 1) return true;
        if (!JS_IsObject(a) || !JS_IsObject(b)) return false;
    }

    uintptr_t pa = (uintptr_t)JS_VALUE_GET_PTR(a);
    uintptr_t pb = (uintptr_t)JS_VALUE_GET_PTR(b);
    for (size_t i = 0; i < ec->len; i++) {
        if (ec->pairs[i].a == pa && ec->pairs[i].b == pb) return true;
    }
    if (ec->len >= NODE_DEEP_EQ_MAX_PAIRS) return false;

    if (!ec->skip_proto && !ec->partial && !ec->loose) {
        JSValue pta = JS_GetPrototype(ctx, a);
        JSValue ptb = JS_GetPrototype(ctx, b);
        bool same_p = (JS_VALUE_GET_PTR(pta) == JS_VALUE_GET_PTR(ptb));
        JS_FreeValue(ctx, pta);
        JS_FreeValue(ctx, ptb);
        if (!same_p) return false;
    }

    int bka = boxed_kind(ctx, a);
    int bkb = boxed_kind(ctx, b);
    if (bka != bkb) return false;
    if (bka != 0) {
        JSValue ua = unbox_val(ctx, a, bka);
        JSValue ub = unbox_val(ctx, b, bkb);
        bool same_u = (!JS_IsException(ua) && !JS_IsException(ub) && JS_IsSameValue(ctx, ua, ub) == 1);
        if (JS_IsException(ua)) jam_node_clear_pending_exception(ctx);
        if (JS_IsException(ub)) jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, ua);
        JS_FreeValue(ctx, ub);
        if (!same_u) return false;
    }

    size_t save_len = ec->len;
    ec->pairs[ec->len].a = pa;
    ec->pairs[ec->len].b = pb;
    ec->len++;

    bool eq = true;

    if (JS_IsDate(a) || JS_IsDate(b)) {
        if (!(JS_IsDate(a) && JS_IsDate(b))) { ec->len = save_len; return false; }
        JamWebCtx *wc = jam_web_get_ctx(ctx);
        if (wc && JS_IsFunction(ctx, wc->date_get_time)) {
            JSValue ta = JS_Call(ctx, wc->date_get_time, a, 0, NULL);
            JSValue tb = JS_Call(ctx, wc->date_get_time, b, 0, NULL);
            eq = (!JS_IsException(ta) && !JS_IsException(tb) && JS_IsSameValue(ctx, ta, tb) == 1);
            jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, ta);
            JS_FreeValue(ctx, tb);
        }
        if (!eq) { ec->len = save_len; return false; }
    }

    if (JS_IsRegExp(a) || JS_IsRegExp(b)) {
        if (!(JS_IsRegExp(a) && JS_IsRegExp(b))) { ec->len = save_len; return false; }
        JSValue sa = JS_GetPropertyStr(ctx, a, "source");
        JSValue sb = JS_GetPropertyStr(ctx, b, "source");
        JSValue fa = JS_GetPropertyStr(ctx, a, "flags");
        JSValue fb = JS_GetPropertyStr(ctx, b, "flags");
        eq = (JS_IsSameValue(ctx, sa, sb) == 1 && JS_IsSameValue(ctx, fa, fb) == 1);
        JS_FreeValue(ctx, sa); JS_FreeValue(ctx, sb);
        JS_FreeValue(ctx, fa); JS_FreeValue(ctx, fb);
        if (!eq) { ec->len = save_len; return false; }
    }

    {
        JamWebCtx *wc_ab = jam_web_get_ctx(ctx);
        bool sab_a = wc_ab && wc_ab->cid_sab != 0 && JS_GetClassID(a) == wc_ab->cid_sab;
        bool sab_b = wc_ab && wc_ab->cid_sab != 0 && JS_GetClassID(b) == wc_ab->cid_sab;
        bool ab_a = JS_IsArrayBuffer(a) || sab_a;
        bool ab_b = JS_IsArrayBuffer(b) || sab_b;
        if (ab_a || ab_b) {
            if (!(ab_a && ab_b && sab_a == sab_b)) { ec->len = save_len; return false; }
            size_t sza = 0, szb = 0;
            const uint8_t *pa_buf = JS_GetArrayBuffer(ctx, &sza, a);
            const uint8_t *pb_buf = JS_GetArrayBuffer(ctx, &szb, b);
            eq = (pa_buf && pb_buf &&
                  (ec->partial ? (sza >= szb && (szb == 0 || memcmp(pa_buf, pb_buf, szb) == 0))
                               : (sza == szb && (sza == 0 || memcmp(pa_buf, pb_buf, sza) == 0))));
            if (!eq) { ec->len = save_len; return false; }
        }
    }

    int taa = JS_GetTypedArrayType(a);
    int tab = JS_GetTypedArrayType(b);
    if (taa >= 0 || tab >= 0) {
        if (taa < 0 || tab < 0 || ((!ec->skip_proto || ec->loose) && taa != tab)) {
            ec->len = save_len; return false;
        }
        size_t boa = 0, bla = 0, bpea = 1, bob = 0, blb = 0, bpeb = 1;
        JSValue aba = JS_GetTypedArrayBuffer(ctx, a, &boa, &bla, &bpea);
        JSValue abb = JS_GetTypedArrayBuffer(ctx, b, &bob, &blb, &bpeb);
        if (JS_IsException(aba) || JS_IsException(abb)) {
            jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, aba); JS_FreeValue(ctx, abb);
            ec->len = save_len; return false;
        }
        size_t sza = 0, szb = 0;
        uint8_t *dpa = JS_GetArrayBuffer(ctx, &sza, aba);
        uint8_t *dpb = JS_GetArrayBuffer(ctx, &szb, abb);
        eq = (dpa && dpb && boa + bla <= sza && bob + blb <= szb &&
              (ec->partial ? (bla >= blb && (blb == 0 || memcmp(dpa + boa, dpb + bob, blb) == 0))
                           : (bla == blb && (bla == 0 || memcmp(dpa + boa, dpb + bob, bla) == 0))));
        if (!eq && ec->loose && dpa && dpb && bla == blb && bpea == bpeb && bpea > 0 &&
            (taa == JS_TYPED_ARRAY_FLOAT32 || taa == JS_TYPED_ARRAY_FLOAT64 ||
             taa == JS_TYPED_ARRAY_FLOAT16)) {
            size_t cnt = bla / bpea;
            bool ok_f = true;
            for (size_t i = 0; i < cnt && ok_f; i++) {
                JSValue va = JS_GetPropertyUint32(ctx, a, (uint32_t)i);
                JSValue vb = JS_GetPropertyUint32(ctx, b, (uint32_t)i);
                double da = 0.0, db = 0.0;
                if (JS_IsException(va) || JS_IsException(vb) ||
                    JS_ToFloat64(ctx, &da, va) != 0 || JS_ToFloat64(ctx, &db, vb) != 0) {
                    jam_node_clear_pending_exception(ctx);
                    ok_f = false;
                } else {
                    ok_f = (da == db);
                }
                JS_FreeValue(ctx, va);
                JS_FreeValue(ctx, vb);
            }
            eq = ok_f;
        }
        JS_FreeValue(ctx, aba);
        JS_FreeValue(ctx, abb);
        if (!eq) { ec->len = save_len; return false; }
    }

    if (JS_IsArray(a) || JS_IsArray(b)) {
        if (!(JS_IsArray(a) && JS_IsArray(b))) { ec->len = save_len; return false; }
        int64_t la = 0, lb = 0;
        if (JS_GetLength(ctx, a, &la) < 0 || JS_GetLength(ctx, b, &lb) < 0) {
            jam_node_clear_pending_exception(ctx);
            ec->len = save_len; return false;
        }
        if (ec->partial) {
            int64_t ai = 0;
            for (int64_t bi = 0; bi < lb; bi++) {
                JSValue vb = JS_GetPropertyUint32(ctx, b, (uint32_t)bi);
                bool found = false;
                while (ai < la) {
                    JSValue va = JS_GetPropertyUint32(ctx, a, (uint32_t)ai);
                    ai++;
                    if (deep_eq(ctx, ec, va, vb)) {
                        JS_FreeValue(ctx, va);
                        found = true;
                        break;
                    }
                    JS_FreeValue(ctx, va);
                }
                JS_FreeValue(ctx, vb);
                if (!found) { ec->len = save_len; return false; }
            }
            ec->len = save_len;
            return true;
        } else {
            if (la != lb) { ec->len = save_len; return false; }
            for (int64_t i = 0; i < la; i++) {
                JSAtom ia = JS_NewAtomUInt32(ctx, (uint32_t)i);
                JSPropertyDescriptor da, db;
                int ha = JS_GetOwnProperty(ctx, &da, a, ia);
                int hb = JS_GetOwnProperty(ctx, &db, b, ia);
                JS_FreeAtom(ctx, ia);
                if (ha != hb) {
                    if (ha > 0) { JS_FreeValue(ctx, da.value); JS_FreeValue(ctx, da.getter); JS_FreeValue(ctx, da.setter); }
                    if (hb > 0) { JS_FreeValue(ctx, db.value); JS_FreeValue(ctx, db.getter); JS_FreeValue(ctx, db.setter); }
                    ec->len = save_len; return false;
                }
                if (ha > 0) {
                    JS_FreeValue(ctx, da.value); JS_FreeValue(ctx, da.getter); JS_FreeValue(ctx, da.setter);
                    JS_FreeValue(ctx, db.value); JS_FreeValue(ctx, db.getter); JS_FreeValue(ctx, db.setter);
                    JSValue va = JS_GetPropertyUint32(ctx, a, (uint32_t)i);
                    JSValue vb = JS_GetPropertyUint32(ctx, b, (uint32_t)i);
                    bool ok = deep_eq(ctx, ec, va, vb);
                    JS_FreeValue(ctx, va);
                    JS_FreeValue(ctx, vb);
                    if (!ok) { ec->len = save_len; return false; }
                }
            }
        }
    }

    /* Own enumerable string + symbol keys. */
    JSPropertyEnum *ka = NULL, *kb = NULL;
    uint32_t nka = 0, nkb = 0;
    int gmask = JS_GPN_STRING_MASK | JS_GPN_SYMBOL_MASK | JS_GPN_ENUM_ONLY;
    if (JS_GetOwnPropertyNames(ctx, &ka, &nka, a, gmask) < 0 ||
        JS_GetOwnPropertyNames(ctx, &kb, &nkb, b, gmask) < 0) {
        jam_node_clear_pending_exception(ctx);
        if (ka) JS_FreePropertyEnum(ctx, ka, nka);
        if (kb) JS_FreePropertyEnum(ctx, kb, nkb);
        ec->len = save_len; return false;
    }
    if (ec->partial) {
        for (uint32_t i = 0; i < nkb && eq; i++) {
            JSPropertyDescriptor da;
            int ha = JS_GetOwnProperty(ctx, &da, a, kb[i].atom);
            if (ha > 0) {
                bool is_enum = (da.flags & JS_PROP_ENUMERABLE) != 0;
                JS_FreeValue(ctx, da.value); JS_FreeValue(ctx, da.getter); JS_FreeValue(ctx, da.setter);
                if (!is_enum) { eq = false; break; }
            } else {
                jam_node_clear_pending_exception(ctx);
                eq = false; break;
            }
            JSValue va = JS_GetProperty(ctx, a, kb[i].atom);
            JSValue vb = JS_GetProperty(ctx, b, kb[i].atom);
            eq = deep_eq(ctx, ec, va, vb);
            JS_FreeValue(ctx, va);
            JS_FreeValue(ctx, vb);
        }
    } else {
        if (nka != nkb) {
            eq = false;
        } else {
            for (uint32_t i = 0; i < nka && eq; i++) {
                JSPropertyDescriptor db;
                int hb = JS_GetOwnProperty(ctx, &db, b, ka[i].atom);
                if (hb > 0) {
                    bool is_enum = (db.flags & JS_PROP_ENUMERABLE) != 0;
                    JS_FreeValue(ctx, db.value); JS_FreeValue(ctx, db.getter); JS_FreeValue(ctx, db.setter);
                    if (!is_enum) { eq = false; break; }
                } else {
                    jam_node_clear_pending_exception(ctx);
                    eq = false; break;
                }
                JSValue va = JS_GetProperty(ctx, a, ka[i].atom);
                JSValue vb = JS_GetProperty(ctx, b, ka[i].atom);
                eq = deep_eq(ctx, ec, va, vb);
                JS_FreeValue(ctx, va);
                JS_FreeValue(ctx, vb);
            }
        }
    }
    JS_FreePropertyEnum(ctx, ka, nka);
    JS_FreePropertyEnum(ctx, kb, nkb);
    ec->len = save_len;
    return eq;
}

bool jam_node_is_deep_strict_equal(JSContext *ctx, JSValueConst a, JSValueConst b, bool skip_proto) {
    EqCtx ec;
    ec.len = 0;
    ec.skip_proto = skip_proto;
    ec.partial = false;
    ec.loose = false;
    return deep_eq(ctx, &ec, a, b);
}

bool jam_node_is_partial_deep_strict_equal(JSContext *ctx, JSValueConst a, JSValueConst b) {
    EqCtx ec;
    ec.len = 0;
    ec.skip_proto = false;
    ec.partial = true;
    ec.loose = false;
    return deep_eq(ctx, &ec, a, b);
}

bool jam_node_is_deep_equal(JSContext *ctx, JSValueConst a, JSValueConst b) {
    EqCtx ec;
    ec.len = 0;
    ec.skip_proto = true;
    ec.partial = false;
    ec.loose = true;
    return deep_eq(ctx, &ec, a, b);
}

static JSValue util_is_deep_strict_equal(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JSValueConst a = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JSValueConst b = argc >= 2 ? argv[1] : JS_UNDEFINED;
    bool skip_proto = (argc >= 3 && JS_IsBool(argv[2]) && JS_ToBool(ctx, argv[2]) == 1);
    return JS_NewBool(ctx, jam_node_is_deep_strict_equal(ctx, a, b, skip_proto) ? 1 : 0);
}

static JSValue util_is_partial_deep_strict_equal(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JSValueConst a = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JSValueConst b = argc >= 2 ? argv[1] : JS_UNDEFINED;
    return JS_NewBool(ctx, jam_node_is_partial_deep_strict_equal(ctx, a, b) ? 1 : 0);
}

/* ============================================================================
 * node:util/types (cached singleton shared with util.types)
 * ============================================================================ */

static JSValue types_is_date(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_IsDate(argv[0]));
}
static JSValue types_is_regexp(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_IsRegExp(argv[0]));
}
static JSValue types_is_map(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_IsMap(argv[0]));
}
static JSValue types_is_set(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_IsSet(argv[0]));
}
static JSValue types_is_promise(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_IsPromise(argv[0]));
}
static JSValue types_is_ab(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_IsArrayBuffer(argv[0]));
}
static JSValue types_is_sab(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    return JS_NewBool(ctx, argc >= 1 && wc && wc->cid_sab != 0 && JS_IsObject(argv[0]) && JS_GetClassID(argv[0]) == wc->cid_sab);
}
static JSValue types_is_any_ab(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    bool ok = argc >= 1 && (JS_IsArrayBuffer(argv[0]) || (wc && wc->cid_sab != 0 && JS_IsObject(argv[0]) && JS_GetClassID(argv[0]) == wc->cid_sab));
    return JS_NewBool(ctx, ok);
}
static JSValue types_is_dv(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_IsDataView(argv[0]));
}
static JSValue types_is_ta(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_GetTypedArrayType(argv[0]) >= 0);
}
static JSValue types_is_abv(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && (JS_IsDataView(argv[0]) || JS_GetTypedArrayType(argv[0]) >= 0));
}
static JSValue types_is_ta_kind(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_GetTypedArrayType(argv[0]) == magic);
}
static JSValue types_is_err(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_IsError(argv[0]));
}
static JSValue types_is_proxy(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_IsProxy(argv[0]));
}
static JSValue types_is_crypto_key(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && jam_web_crypto_is_key(ctx, argv[0]));
}
static JSValue types_is_boxed(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    (void)this_val;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (argc < 1 || !wc || !JS_IsObject(argv[0])) return JS_NewBool(ctx, 0);
    JSClassID cid = JS_GetClassID(argv[0]);
    bool b = (wc->cid_boolean && cid == wc->cid_boolean);
    bool n = (wc->cid_number && cid == wc->cid_number);
    bool s = (wc->cid_string && cid == wc->cid_string);
    bool bi = (wc->cid_bigint && cid == wc->cid_bigint);
    if (magic == 1) return JS_NewBool(ctx, b);
    if (magic == 2) return JS_NewBool(ctx, n);
    if (magic == 3) return JS_NewBool(ctx, s);
    if (magic == 4) return JS_NewBool(ctx, bi);
    return JS_NewBool(ctx, b || n || s || bi);
}

static JSValue get_util_types_obj(JSContext *ctx) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) return JS_ThrowInternalError(ctx, "web context missing");
    if (!JS_IsUndefined(wc->util_types_obj)) {
        return JS_DupValue(ctx, wc->util_types_obj);
    }
    static const JSCFunctionListEntry kTypes[] = {
        JS_CFUNC_DEF("isDate", 1, types_is_date),
        JS_CFUNC_DEF("isRegExp", 1, types_is_regexp),
        JS_CFUNC_DEF("isMap", 1, types_is_map),
        JS_CFUNC_DEF("isSet", 1, types_is_set),
        JS_CFUNC_DEF("isPromise", 1, types_is_promise),
        JS_CFUNC_DEF("isArrayBuffer", 1, types_is_ab),
        JS_CFUNC_DEF("isSharedArrayBuffer", 1, types_is_sab),
        JS_CFUNC_DEF("isAnyArrayBuffer", 1, types_is_any_ab),
        JS_CFUNC_DEF("isDataView", 1, types_is_dv),
        JS_CFUNC_DEF("isTypedArray", 1, types_is_ta),
        JS_CFUNC_DEF("isArrayBufferView", 1, types_is_abv),
        JS_CFUNC_MAGIC_DEF("isUint8ClampedArray", 1, types_is_ta_kind, JS_TYPED_ARRAY_UINT8C),
        JS_CFUNC_MAGIC_DEF("isInt8Array", 1, types_is_ta_kind, JS_TYPED_ARRAY_INT8),
        JS_CFUNC_MAGIC_DEF("isUint8Array", 1, types_is_ta_kind, JS_TYPED_ARRAY_UINT8),
        JS_CFUNC_MAGIC_DEF("isInt16Array", 1, types_is_ta_kind, JS_TYPED_ARRAY_INT16),
        JS_CFUNC_MAGIC_DEF("isUint16Array", 1, types_is_ta_kind, JS_TYPED_ARRAY_UINT16),
        JS_CFUNC_MAGIC_DEF("isInt32Array", 1, types_is_ta_kind, JS_TYPED_ARRAY_INT32),
        JS_CFUNC_MAGIC_DEF("isUint32Array", 1, types_is_ta_kind, JS_TYPED_ARRAY_UINT32),
        JS_CFUNC_MAGIC_DEF("isBigInt64Array", 1, types_is_ta_kind, JS_TYPED_ARRAY_BIG_INT64),
        JS_CFUNC_MAGIC_DEF("isBigUint64Array", 1, types_is_ta_kind, JS_TYPED_ARRAY_BIG_UINT64),
        JS_CFUNC_MAGIC_DEF("isFloat32Array", 1, types_is_ta_kind, JS_TYPED_ARRAY_FLOAT32),
        JS_CFUNC_MAGIC_DEF("isFloat64Array", 1, types_is_ta_kind, JS_TYPED_ARRAY_FLOAT64),
        JS_CFUNC_DEF("isNativeError", 1, types_is_err),
        JS_CFUNC_DEF("isProxy", 1, types_is_proxy),
        JS_CFUNC_DEF("isCryptoKey", 1, types_is_crypto_key),
        JS_CFUNC_MAGIC_DEF("isBoxedPrimitive", 1, types_is_boxed, 0),
        JS_CFUNC_MAGIC_DEF("isBooleanObject", 1, types_is_boxed, 1),
        JS_CFUNC_MAGIC_DEF("isNumberObject", 1, types_is_boxed, 2),
        JS_CFUNC_MAGIC_DEF("isStringObject", 1, types_is_boxed, 3),
        JS_CFUNC_MAGIC_DEF("isBigIntObject", 1, types_is_boxed, 4),
    };
    JSValue obj = JS_NewObject(ctx);
    if (JS_IsException(obj)) return JS_EXCEPTION;
    (void)JS_SetPropertyFunctionList(ctx, obj, kTypes, (int)(sizeof(kTypes) / sizeof(kTypes[0])));
    wc->util_types_obj = JS_DupValue(ctx, obj);
    return obj;
}

static void add_color_pair(JSContext *ctx, JSValueConst colors, const char *name, int o, int cl) {
    JSValue arr = JS_NewArray(ctx);
    if (JS_IsException(arr)) { jam_node_clear_pending_exception(ctx); return; }
    (void)JS_DefinePropertyValueUint32(ctx, arr, 0, JS_NewInt32(ctx, o), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueUint32(ctx, arr, 1, JS_NewInt32(ctx, cl), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, colors, name, arr, JS_PROP_C_W_E);
}

static void init_inspect_colors_and_styles(JSContext *ctx, JamWebCtx *wc, JSValueConst inspect_fn) {
    JSValue colors = JS_NewObject(ctx);
    if (!JS_IsException(colors)) {
        add_color_pair(ctx, colors, "reset", 0, 0);
        add_color_pair(ctx, colors, "bold", 1, 22);
        add_color_pair(ctx, colors, "dim", 2, 22);
        add_color_pair(ctx, colors, "italic", 3, 23);
        add_color_pair(ctx, colors, "underline", 4, 24);
        add_color_pair(ctx, colors, "black", 30, 39);
        add_color_pair(ctx, colors, "red", 31, 39);
        add_color_pair(ctx, colors, "green", 32, 39);
        add_color_pair(ctx, colors, "yellow", 33, 39);
        add_color_pair(ctx, colors, "blue", 34, 39);
        add_color_pair(ctx, colors, "magenta", 35, 39);
        add_color_pair(ctx, colors, "cyan", 36, 39);
        add_color_pair(ctx, colors, "white", 37, 39);
        add_color_pair(ctx, colors, "gray", 90, 39);
        add_color_pair(ctx, colors, "grey", 90, 39);
        JS_FreeValue(ctx, wc->util_inspect_colors);
        wc->util_inspect_colors = JS_DupValue(ctx, colors);
        (void)JS_DefinePropertyValueStr(ctx, inspect_fn, "colors", colors, JS_PROP_C_W_E);
    } else {
        jam_node_clear_pending_exception(ctx);
    }

    JSValue styles = JS_NewObject(ctx);
    if (!JS_IsException(styles)) {
        (void)JS_DefinePropertyValueStr(ctx, styles, "special", JS_NewString(ctx, "cyan"), JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, styles, "number", JS_NewString(ctx, "yellow"), JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, styles, "bigint", JS_NewString(ctx, "yellow"), JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, styles, "boolean", JS_NewString(ctx, "yellow"), JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, styles, "undefined", JS_NewString(ctx, "grey"), JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, styles, "null", JS_NewString(ctx, "bold"), JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, styles, "string", JS_NewString(ctx, "green"), JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, styles, "symbol", JS_NewString(ctx, "green"), JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, styles, "date", JS_NewString(ctx, "magenta"), JS_PROP_C_W_E);
        JSValue re_style = JS_NewObject(ctx);
        JSValue re_cols = JS_NewArray(ctx);
        for (uint32_t i = 0; i < 5u; i++) {
            (void)JS_DefinePropertyValueUint32(ctx, re_cols, i, JS_NewString(ctx, kDefaultRegexpColors[i]), JS_PROP_C_W_E);
        }
        (void)JS_DefinePropertyValueStr(ctx, re_style, "colors", re_cols, JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, styles, "regexp", re_style, JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, styles, "module", JS_NewString(ctx, "underline"), JS_PROP_C_W_E);
        JS_FreeValue(ctx, wc->util_inspect_styles);
        wc->util_inspect_styles = JS_DupValue(ctx, styles);
        (void)JS_DefinePropertyValueStr(ctx, inspect_fn, "styles", styles, JS_PROP_C_W_E);
    } else {
        jam_node_clear_pending_exception(ctx);
    }
}

int jam_node_init_util_types_module(JSContext *ctx, JSModuleDef *m) {
    JSValue types_obj = get_util_types_obj(ctx);
    if (JS_IsException(types_obj)) return -1;
    static const char *const kNames[] = {
        "isDate", "isRegExp", "isMap", "isSet", "isPromise",
        "isArrayBuffer", "isSharedArrayBuffer", "isAnyArrayBuffer",
        "isDataView", "isTypedArray", "isArrayBufferView",
        "isUint8ClampedArray", "isInt8Array", "isUint8Array",
        "isInt16Array", "isUint16Array", "isInt32Array", "isUint32Array",
        "isBigInt64Array", "isBigUint64Array", "isFloat32Array", "isFloat64Array",
        "isNativeError", "isProxy", "isCryptoKey",
        "isBoxedPrimitive", "isBooleanObject", "isNumberObject",
        "isStringObject", "isBigIntObject",
    };
    for (size_t i = 0; i < sizeof(kNames) / sizeof(kNames[0]); i++) {
        JSValue fn = JS_GetPropertyStr(ctx, types_obj, kNames[i]);
        if (jam_node_set_export_checked(ctx, m, kNames[i], fn) < 0) {
            JS_FreeValue(ctx, types_obj);
            return -1;
        }
    }
    if (jam_node_set_export_checked(ctx, m, "default", types_obj) < 0) {
        return -1;
    }
    return 0;
}

int jam_node_init_util_module(JSContext *ctx, JSModuleDef *m) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) return -1;
    JSValue te = jam_web_get_cached_global(ctx, GID_TEXT_ENCODER);
    JSValue td = jam_web_get_cached_global(ctx, GID_TEXT_DECODER);
    JSValue promisify_fn = JS_NewCFunction(ctx, util_promisify, "promisify", 1);
    JSValue callbackify_fn = JS_NewCFunction(ctx, util_callbackify, "callbackify", 1);
    JSValue inspect_fn = JS_NewCFunction(ctx, util_inspect_fn, "inspect", 1);
    JSValue def_opts = JS_NewObject(ctx);
    JSValue format_fn = JS_NewCFunction(ctx, util_format, "format", 0);
    JSValue format_opts_fn = JS_NewCFunction(ctx, util_format_with_opts, "formatWithOptions", 1);
    JSValue inherits_fn = JS_NewCFunction(ctx, util_inherits, "inherits", 2);
    JSValue deprecate_fn = JS_NewCFunction(ctx, util_deprecate, "deprecate", 2);
    JSValue strip_vt_fn = JS_NewCFunction(ctx, util_strip_vt, "stripVTControlCharacters", 1);
    JSValue deep_eq_fn = JS_NewCFunction(ctx, util_is_deep_strict_equal, "isDeepStrictEqual", 2);
    JSValue partial_eq_fn = JS_NewCFunction(ctx, util_is_partial_deep_strict_equal, "isPartialDeepStrictEqual", 2);
    JSValue types_obj = get_util_types_obj(ctx);
    JSValue def = JS_NewObject(ctx);

    if (JS_IsException(te) || JS_IsException(td) || JS_IsException(promisify_fn) ||
        JS_IsException(callbackify_fn) || JS_IsException(inspect_fn) || JS_IsException(def_opts) ||
        JS_IsException(format_fn) || JS_IsException(format_opts_fn) || JS_IsException(inherits_fn) ||
        JS_IsException(deprecate_fn) || JS_IsException(strip_vt_fn) || JS_IsException(deep_eq_fn) ||
        JS_IsException(partial_eq_fn) || JS_IsException(types_obj) || JS_IsException(def)) {
        JS_FreeValue(ctx, te);
        JS_FreeValue(ctx, td);
        JS_FreeValue(ctx, promisify_fn);
        JS_FreeValue(ctx, callbackify_fn);
        JS_FreeValue(ctx, inspect_fn);
        JS_FreeValue(ctx, def_opts);
        JS_FreeValue(ctx, format_fn);
        JS_FreeValue(ctx, format_opts_fn);
        JS_FreeValue(ctx, inherits_fn);
        JS_FreeValue(ctx, deprecate_fn);
        JS_FreeValue(ctx, strip_vt_fn);
        JS_FreeValue(ctx, deep_eq_fn);
        JS_FreeValue(ctx, partial_eq_fn);
        JS_FreeValue(ctx, types_obj);
        JS_FreeValue(ctx, def);
        return -1;
    }

    (void)JS_DefinePropertyValueStr(ctx, promisify_fn, "custom",
        JS_DupValue(ctx, wc->sym_promisify_custom), JS_PROP_ENUMERABLE);
    (void)JS_DefinePropertyValueStr(ctx, inspect_fn, "custom",
        JS_DupValue(ctx, wc->sym_inspect_custom), JS_PROP_ENUMERABLE);
    (void)JS_DefinePropertyValueStr(ctx, def_opts, "depth", JS_NewInt32(ctx, 2), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def_opts, "maxArrayLength", JS_NewInt32(ctx, 100), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def_opts, "customInspect", JS_NewBool(ctx, 1), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def_opts, "compact", JS_NewInt32(ctx, 3), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def_opts, "breakLength", JS_NewInt32(ctx, 80), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def_opts, "numericSeparator", JS_NewBool(ctx, 0), JS_PROP_C_W_E);
    JS_FreeValue(ctx, wc->util_inspect_default_opts);
    wc->util_inspect_default_opts = JS_DupValue(ctx, def_opts);
    (void)JS_DefinePropertyValueStr(ctx, inspect_fn, "defaultOptions", def_opts, JS_PROP_C_W_E);
    init_inspect_colors_and_styles(ctx, wc, inspect_fn);

    (void)JS_DefinePropertyValueStr(ctx, def, "promisify", JS_DupValue(ctx, promisify_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "callbackify", JS_DupValue(ctx, callbackify_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "TextEncoder", JS_DupValue(ctx, te), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "TextDecoder", JS_DupValue(ctx, td), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "inspect", JS_DupValue(ctx, inspect_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "format", JS_DupValue(ctx, format_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "formatWithOptions", JS_DupValue(ctx, format_opts_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "inherits", JS_DupValue(ctx, inherits_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "deprecate", JS_DupValue(ctx, deprecate_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "stripVTControlCharacters", JS_DupValue(ctx, strip_vt_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "isDeepStrictEqual", JS_DupValue(ctx, deep_eq_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "isPartialDeepStrictEqual", JS_DupValue(ctx, partial_eq_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "types", JS_DupValue(ctx, types_obj), JS_PROP_C_W_E);

    if (jam_node_set_export_checked(ctx, m, "default", def) < 0 ||
        jam_node_set_export_checked(ctx, m, "promisify", promisify_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "callbackify", callbackify_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "TextEncoder", te) < 0 ||
        jam_node_set_export_checked(ctx, m, "TextDecoder", td) < 0 ||
        jam_node_set_export_checked(ctx, m, "inspect", inspect_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "format", format_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "formatWithOptions", format_opts_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "inherits", inherits_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "deprecate", deprecate_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "stripVTControlCharacters", strip_vt_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "isDeepStrictEqual", deep_eq_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "isPartialDeepStrictEqual", partial_eq_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "types", types_obj) < 0) {
        return -1;
    }
    return 0;
}
