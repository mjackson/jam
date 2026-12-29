#include "node_qjs_internal.h"
#include "web_crypto_qjs.h"

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NODE_INSPECT_MAX_OUT   65536u
#define NODE_INSPECT_MAX_DEPTH 32u

/* ============================================================================
 * node:util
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
        return JS_ThrowTypeError(ctx, "The \"original\" argument must be of type function");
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
        return JS_ThrowTypeError(ctx, "The \"original\" argument must be of type function");
    }
    JSValue fd[1] = { argv[0] };
    return JS_NewCFunctionData(ctx, callbackify_wrapper, 0, 0, 1, fd);
}

static JSValue util_inherits(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!jam_web_require_args(ctx, argc, 2, "util.inherits")) return JS_EXCEPTION;
    if (!is_obj_or_fn(ctx, argv[0]) || !is_obj_or_fn(ctx, argv[1])) {
        return JS_ThrowTypeError(ctx, "util.inherits arguments must be constructors");
    }
    JSValue sp = JS_GetPropertyStr(ctx, argv[1], "prototype");
    JSValue cp = JS_GetPropertyStr(ctx, argv[0], "prototype");
    if (JS_IsException(sp) || JS_IsException(cp)) {
        JS_FreeValue(ctx, sp);
        JS_FreeValue(ctx, cp);
        return JS_EXCEPTION;
    }
    if (!is_obj_or_fn(ctx, sp)) {
        JS_FreeValue(ctx, sp);
        JS_FreeValue(ctx, cp);
        return JS_ThrowTypeError(ctx, "superCtor.prototype must be an object");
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
    if (!jam_web_require_args(ctx, argc, 2, "util.deprecate")) return JS_EXCEPTION;
    if (!JS_IsFunction(ctx, argv[0])) {
        return JS_ThrowTypeError(ctx, "util.deprecate: fn must be a function");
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
    JSValue msg = JS_ToString(ctx, argv[1]);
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
        return JS_ThrowTypeError(ctx, "The \"str\" argument must be of type string");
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

/* ---- Cycle-safe inspect() ---- */

typedef struct InspBuf {
    char *data;
    size_t len;
    size_t cap;
    uintptr_t stack[NODE_INSPECT_MAX_DEPTH + 2u];
    size_t stack_len;
    int64_t max_depth;
    int64_t max_array;
    uint8_t sorted;
    uint8_t custom_inspect;
    uint8_t oom;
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

static JSValue util_inspect_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);

static void inspect_val(JSContext *ctx, InspBuf *b, JSValueConst v, int64_t depth) {
    if (b->oom || b->len >= NODE_INSPECT_MAX_OUT) return;
    if (JS_IsUndefined(v)) { ib_str(b, "undefined"); return; }
    if (JS_IsNull(v))      { ib_str(b, "null"); return; }
    if (JS_IsBool(v))      { ib_str(b, JS_ToBool(ctx, v) ? "true" : "false"); return; }
    if (JS_IsNumber(v)) {
        double d = 0.0;
        if (JS_ToFloat64(ctx, &d, v) == 0 && d == 0.0 && signbit(d)) { ib_str(b, "-0"); return; }
        JSValue sv = JS_ToString(ctx, v);
        if (!JS_IsException(sv)) {
            size_t sl = 0;
            const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs) { ib_append(b, cs, sl); JS_FreeCString(ctx, cs); }
            else jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, sv);
        } else jam_node_clear_pending_exception(ctx);
        return;
    }
    if (JS_IsBigInt(v)) {
        JSValue sv = JS_ToString(ctx, v);
        if (!JS_IsException(sv)) {
            size_t sl = 0;
            const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs) { ib_append(b, cs, sl); ib_ch(b, 'n'); JS_FreeCString(ctx, cs); }
            else jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, sv);
        } else jam_node_clear_pending_exception(ctx);
        return;
    }
    if (JS_IsString(v)) {
        size_t sl = 0;
        const char *cs = JS_ToCStringLen(ctx, &sl, v);
        if (cs) { ib_quoted_str(b, cs, sl); JS_FreeCString(ctx, cs); }
        else jam_node_clear_pending_exception(ctx);
        return;
    }
    if (JS_IsSymbol(v)) {
        JSValue sv = jam_node_sym_to_desc_string(ctx, v);
        if (!JS_IsException(sv)) {
            size_t sl = 0;
            const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs) { ib_append(b, cs, sl); JS_FreeCString(ctx, cs); }
            else { jam_node_clear_pending_exception(ctx); ib_str(b, "Symbol()"); }
            JS_FreeValue(ctx, sv);
        } else {
            jam_node_clear_pending_exception(ctx);
            ib_str(b, "Symbol()");
        }
        return;
    }
    if (JS_IsFunction(ctx, v)) {
        JSValue nv = JS_GetPropertyStr(ctx, v, "name");
        ib_str(b, "[Function");
        if (!JS_IsException(nv) && JS_IsString(nv)) {
            size_t nl = 0;
            const char *ns = JS_ToCStringLen(ctx, &nl, nv);
            if (ns && nl > 0) { ib_str(b, ": "); ib_append(b, ns, nl); }
            else if (!ns) { jam_node_clear_pending_exception(ctx); ib_str(b, " (anonymous)"); }
            else ib_str(b, " (anonymous)");
            if (ns) JS_FreeCString(ctx, ns);
        } else {
            jam_node_clear_pending_exception(ctx);
        }
        JS_FreeValue(ctx, nv);
        ib_ch(b, ']');
        return;
    }
    if (!JS_IsObject(v)) { ib_str(b, "[unknown]"); return; }

    uintptr_t ptr = (uintptr_t)JS_VALUE_GET_PTR(v);
    for (size_t i = 0; i < b->stack_len; i++) {
        if (b->stack[i] == ptr) {
            char cyc[32];
            int w = snprintf(cyc, sizeof(cyc), "[Circular *%zu]", i + 1u);
            ib_append_snprintf_clamped(b, cyc, sizeof(cyc), w);
            return;
        }
    }

    JamWebCtx *wc = jam_web_get_ctx(ctx);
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
                JSValue self_fn = JS_NewCFunction(ctx, util_inspect_fn, "inspect", 1);
                JSValue args[3] = { d_arg, opts, self_fn };
                b->stack[b->stack_len++] = ptr;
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
                jam_node_clear_pending_exception(ctx);
            } else {
                JS_FreeValue(ctx, cfn);
            }
        } else {
            jam_node_clear_pending_exception(ctx);
        }
    }

    if (JS_IsDate(v) || JS_IsRegExp(v) || JS_IsError(v)) {
        JSValue sv = JS_ToString(ctx, v);
        if (!JS_IsException(sv)) {
            size_t sl = 0;
            const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs) { ib_append(b, cs, sl); JS_FreeCString(ctx, cs); }
            else jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, sv);
        } else {
            jam_node_clear_pending_exception(ctx);
            ib_str(b, "[Object]");
        }
        return;
    }

    int ta_type = JS_GetTypedArrayType(v);
    if (ta_type >= 0) {
        /* Resolve constructor.name BEFORE acquiring the raw ArrayBuffer pointer (avoids UAF). */
        JSValue ctor = JS_GetPropertyStr(ctx, v, "constructor");
        if (JS_IsException(ctor)) {
            jam_node_clear_pending_exception(ctx);
            ib_str(b, "TypedArray");
        } else if (is_obj_or_fn(ctx, ctor)) {
            JSValue name = JS_GetPropertyStr(ctx, ctor, "name");
            JS_FreeValue(ctx, ctor);
            if (JS_IsException(name)) {
                jam_node_clear_pending_exception(ctx);
                ib_str(b, "TypedArray");
            } else {
                size_t nl = 0;
                const char *ns = JS_IsString(name) ? JS_ToCStringLen(ctx, &nl, name) : NULL;
                if (ns) {
                    ib_append(b, ns, nl);
                    JS_FreeCString(ctx, ns);
                } else {
                    jam_node_clear_pending_exception(ctx);
                    ib_str(b, "TypedArray");
                }
                JS_FreeValue(ctx, name);
            }
        } else {
            JS_FreeValue(ctx, ctor);
            ib_str(b, "TypedArray");
        }

        size_t bo = 0, bl = 0, bpe = 1;
        JSValue ab = JS_GetTypedArrayBuffer(ctx, v, &bo, &bl, &bpe);
        if (JS_IsException(ab)) {
            jam_node_clear_pending_exception(ctx);
            return;
        }
        size_t asz = 0;
        uint8_t *ap = JS_GetArrayBuffer(ctx, &asz, ab);
        if (!ap || bpe == 0 || bo > asz) {
            jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, ab);
            return;
        }
        /* No JS calls below this point while reading `ap`. */
        size_t avail = asz - bo;
        size_t byte_len = bl < avail ? bl : avail;
        size_t count = byte_len / bpe;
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
        ib_str(b, JS_IsArray(v) ? "[Array]" : "[Object]");
        return;
    }

    b->stack[b->stack_len++] = ptr;
    if (JS_IsArray(v)) {
        int64_t len = 0;
        if (JS_GetLength(ctx, v, &len) < 0) {
            jam_node_clear_pending_exception(ctx);
            ib_str(b, "[Array]");
            b->stack_len--;
            return;
        }
        if (len <= 0) { ib_str(b, "[]"); b->stack_len--; return; }
        ib_str(b, "[ ");
        int64_t lim = len < b->max_array ? len : b->max_array;
        for (int64_t i = 0; i < lim && !b->oom && b->len < NODE_INSPECT_MAX_OUT; i++) {
            if (i > 0) ib_str(b, ", ");
            JSValue elem = JS_GetPropertyUint32(ctx, v, (uint32_t)i);
            if (JS_IsException(elem)) { jam_node_clear_pending_exception(ctx); ib_str(b, "[Throws]"); }
            else { inspect_val(ctx, b, elem, depth + 1); JS_FreeValue(ctx, elem); }
        }
        if (len > lim && !b->oom) {
            char more[48];
            int w = snprintf(more, sizeof(more), ", ... %lld more items", (long long)(len - lim));
            ib_append_snprintf_clamped(b, more, sizeof(more), w);
        }
        ib_str(b, " ]");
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
                while (cnt < b->max_array && !b->oom && b->len < NODE_INSPECT_MAX_OUT) {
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
                    ib_str(b, " => ");
                    inspect_val(ctx, b, mv, depth + 1);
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
                while (cnt < b->max_array && !b->oom && b->len < NODE_INSPECT_MAX_OUT) {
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
        JSPropertyEnum *tab = NULL;
        uint32_t count = 0;
        if (JS_GetOwnPropertyNames(ctx, &tab, &count, v, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0) {
            jam_node_clear_pending_exception(ctx);
            ib_str(b, "[Object]");
            b->stack_len--;
            return;
        }
        if (count == 0) { JS_FreePropertyEnum(ctx, tab, count); ib_str(b, "{}"); b->stack_len--; return; }
        ib_str(b, "{ ");
        for (uint32_t i = 0; i < count && !b->oom && b->len < NODE_INSPECT_MAX_OUT; i++) {
            if (i > 0) ib_str(b, ", ");
            size_t kl = 0;
            const char *ks = JS_AtomToCStringLen(ctx, &kl, tab[i].atom);
            if (ks) { ib_append(b, ks, kl); JS_FreeCString(ctx, ks); }
            else jam_node_clear_pending_exception(ctx);
            ib_str(b, ": ");
            JSValue pv = JS_GetProperty(ctx, v, tab[i].atom);
            if (JS_IsException(pv)) { jam_node_clear_pending_exception(ctx); ib_str(b, "[Throws]"); }
            else { inspect_val(ctx, b, pv, depth + 1); JS_FreeValue(ctx, pv); }
        }
        JS_FreePropertyEnum(ctx, tab, count);
        ib_str(b, " }");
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
                if (isnan(d)) {
                    b->max_depth = 2;
                } else if (isinf(d)) {
                    b->max_depth = d > 0.0 ? (int64_t)NODE_INSPECT_MAX_DEPTH : -1;
                } else if (d >= (double)NODE_INSPECT_MAX_DEPTH) {
                    b->max_depth = (int64_t)NODE_INSPECT_MAX_DEPTH;
                } else if (d < 0.0) {
                    b->max_depth = -1;
                } else {
                    b->max_depth = (int64_t)d;
                }
            } else {
                jam_node_clear_pending_exception(ctx);
            }
        }
    } else {
        jam_node_clear_pending_exception(ctx);
    }
    JS_FreeValue(ctx, dv);

    JSValue mv = JS_GetPropertyStr(ctx, opts, "maxArrayLength");
    if (!JS_IsException(mv) && !JS_IsUndefined(mv)) {
        if (JS_IsNull(mv)) {
            b->max_array = INT64_MAX;
        } else {
            int64_t ma = 100;
            if (JS_ToInt64(ctx, &ma, mv) == 0) {
                if (ma >= 0) b->max_array = ma;
            } else {
                jam_node_clear_pending_exception(ctx);
            }
        }
    } else {
        jam_node_clear_pending_exception(ctx);
    }
    JS_FreeValue(ctx, mv);

    JSValue ci = JS_GetPropertyStr(ctx, opts, "customInspect");
    if (!JS_IsException(ci) && !JS_IsUndefined(ci)) {
        b->custom_inspect = JS_ToBool(ctx, ci) ? 1u : 0u;
    } else {
        jam_node_clear_pending_exception(ctx);
    }
    JS_FreeValue(ctx, ci);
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
    b.custom_inspect = 1u;
    if (wc && !JS_IsUndefined(wc->util_inspect_default_opts)) {
        apply_inspect_opts_obj(ctx, &b, wc->util_inspect_default_opts);
    }
    apply_inspect_opts_obj(ctx, &b, opts);
    if (wc) wc->inspect_active_depth++;
    inspect_val(ctx, &b, val, 0);
    if (wc) wc->inspect_active_depth--;
    JSValue res = JS_NewStringLen(ctx, b.data ? b.data : "", b.len);
    free(b.data);
    return res;
}

static JSValue util_inspect_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_NewString(ctx, "undefined");
    return inspect_with_opts(ctx, argv[0], argc >= 2 ? argv[1] : JS_UNDEFINED);
}

static JSValue format_impl(JSContext *ctx, JSValueConst opts, int argc, JSValueConst *argv) {
    if (argc < 1) return JS_NewString(ctx, "");
    InspBuf b;
    memset(&b, 0, sizeof(b));
    b.max_depth = 2;
    b.max_array = 100;
    b.custom_inspect = 1u;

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
                            JSValue sv = JS_IsSymbol(a) ? jam_node_sym_to_desc_string(ctx, a) : JS_ToString(ctx, a);
                            if (!JS_IsException(sv)) {
                                size_t sl = 0; const char *cs = JS_ToCStringLen(ctx, &sl, sv);
                                if (cs) { ib_append(&b, cs, sl); JS_FreeCString(ctx, cs); }
                                else jam_node_clear_pending_exception(ctx);
                                JS_FreeValue(ctx, sv);
                            } else jam_node_clear_pending_exception(ctx);
                        } else if (sp == 'd' || sp == 'i') {
                            if (JS_IsBigInt(a)) {
                                JSValue sv = JS_ToString(ctx, a);
                                if (!JS_IsException(sv)) {
                                    size_t sl = 0; const char *cs = JS_ToCStringLen(ctx, &sl, sv);
                                    if (cs) { ib_append(&b, cs, sl); ib_ch(&b, 'n'); JS_FreeCString(ctx, cs); }
                                    else jam_node_clear_pending_exception(ctx);
                                    JS_FreeValue(ctx, sv);
                                } else jam_node_clear_pending_exception(ctx);
                            } else {
                                double d = 0.0;
                                if (!JS_IsSymbol(a) && JS_ToFloat64(ctx, &d, a) == 0) {
                                    if (isnan(d)) {
                                        ib_str(&b, "NaN");
                                    } else if (isinf(d)) {
                                        if (sp == 'i') ib_str(&b, "NaN");
                                        else ib_str(&b, signbit(d) ? "-Infinity" : "Infinity");
                                    } else {
                                        char num[384];
                                        int nw = snprintf(num, sizeof(num), "%.0f", trunc(d));
                                        ib_append_snprintf_clamped(&b, num, sizeof(num), nw);
                                    }
                                } else {
                                    jam_node_clear_pending_exception(ctx);
                                    ib_str(&b, "NaN");
                                }
                            }
                        } else if (sp == 'f') {
                            double d = 0.0;
                            if (!JS_IsSymbol(a) && JS_ToFloat64(ctx, &d, a) == 0) {
                                if (isnan(d)) {
                                    ib_str(&b, "NaN");
                                } else if (isinf(d)) {
                                    ib_str(&b, signbit(d) ? "-Infinity" : "Infinity");
                                } else {
                                    char num[64];
                                    int nw = snprintf(num, sizeof(num), "%g", d);
                                    ib_append_snprintf_clamped(&b, num, sizeof(num), nw);
                                }
                            } else {
                                jam_node_clear_pending_exception(ctx);
                                ib_str(&b, "NaN");
                            }
                        } else if (sp == 'j') {
                            JSValue j = JS_JSONStringify(ctx, a, JS_UNDEFINED, JS_UNDEFINED);
                            if (JS_IsException(j)) {
                                jam_node_clear_pending_exception(ctx);
                                ib_str(&b, "[Circular]");
                            } else if (JS_IsString(j)) {
                                size_t jl = 0; const char *js = JS_ToCStringLen(ctx, &jl, j);
                                if (js) { ib_append(&b, js, jl); JS_FreeCString(ctx, js); }
                                else jam_node_clear_pending_exception(ctx);
                                JS_FreeValue(ctx, j);
                            } else {
                                JS_FreeValue(ctx, j);
                                ib_str(&b, "undefined");
                            }
                        } else {
                            JSValue iv = inspect_with_opts(ctx, a, opts);
                            if (!JS_IsException(iv)) {
                                size_t il = 0; const char *is = JS_ToCStringLen(ctx, &il, iv);
                                if (is) { ib_append(&b, is, il); JS_FreeCString(ctx, is); }
                                else jam_node_clear_pending_exception(ctx);
                                JS_FreeValue(ctx, iv);
                            } else {
                                jam_node_clear_pending_exception(ctx);
                            }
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
            } else {
                jam_node_clear_pending_exception(ctx);
            }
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
    if (argc < 1) return JS_NewString(ctx, "");
    return format_impl(ctx, argv[0], argc - 1, argv + 1);
}

/* ---- util.types ---- */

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

static JSValue build_util_types(JSContext *ctx) {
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
    if (!JS_IsException(obj)) {
        (void)JS_SetPropertyFunctionList(ctx, obj, kTypes, (int)(sizeof(kTypes) / sizeof(kTypes[0])));
    }
    return obj;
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
    JSValue types_obj = build_util_types(ctx);
    JSValue def = JS_NewObject(ctx);

    if (JS_IsException(te) || JS_IsException(td) || JS_IsException(promisify_fn) ||
        JS_IsException(callbackify_fn) || JS_IsException(inspect_fn) || JS_IsException(def_opts) ||
        JS_IsException(format_fn) || JS_IsException(format_opts_fn) || JS_IsException(inherits_fn) ||
        JS_IsException(deprecate_fn) || JS_IsException(strip_vt_fn) || JS_IsException(types_obj) ||
        JS_IsException(def)) {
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
    JS_FreeValue(ctx, wc->util_inspect_default_opts);
    wc->util_inspect_default_opts = JS_DupValue(ctx, def_opts);
    (void)JS_DefinePropertyValueStr(ctx, inspect_fn, "defaultOptions", def_opts, JS_PROP_C_W_E);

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
        jam_node_set_export_checked(ctx, m, "types", types_obj) < 0) {
        return -1;
    }
    return 0;
}

