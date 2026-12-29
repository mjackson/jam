#include "node_qjs_internal.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- node:assert & node:assert/strict (reuses node_util_qjs.c deep equality) ---- */

static JSValue fmt_assert_val(JSContext *ctx, JSValueConst v) {
    JSValue s = jam_node_inspect_val(ctx, v);
    if (JS_IsException(s)) {
        jam_node_clear_pending_exception(ctx);
        return JS_NewString(ctx, "[Object]");
    }
    return s;
}

static bool is_err_obj(JSContext *ctx, JSValueConst v) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!JS_IsObject(v)) return false;
    if (JS_IsError(v)) return true;
    if (wc && JS_IsFunction(ctx, wc->err_ctor) && JS_IsInstanceOf(ctx, v, wc->err_ctor) > 0) return true;
    return false;
}

static JSValue make_assertion_error(
    JSContext *ctx,
    JSValueConst actual,
    JSValueConst expected,
    JSValueConst message,
    const char *op,
    JSValueConst stack_start_fn,
    const char *diff_mode
) {
    JSValue opts = JS_NewObject(ctx);
    if (JS_IsException(opts)) return JS_EXCEPTION;
    (void)JS_DefinePropertyValueStr(ctx, opts, "actual", JS_DupValue(ctx, actual), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, opts, "expected", JS_DupValue(ctx, expected), JS_PROP_C_W_E);
    if (!JS_IsUndefined(message)) {
        (void)JS_DefinePropertyValueStr(ctx, opts, "message", JS_DupValue(ctx, message), JS_PROP_C_W_E);
    }
    if (op) (void)JS_DefinePropertyValueStr(ctx, opts, "operator", JS_NewString(ctx, op), JS_PROP_C_W_E);
    if (JS_IsFunction(ctx, stack_start_fn)) {
        (void)JS_DefinePropertyValueStr(ctx, opts, "stackStartFn", JS_DupValue(ctx, stack_start_fn), JS_PROP_C_W_E);
    }
    if (diff_mode) {
        (void)JS_DefinePropertyValueStr(ctx, opts, "diff", JS_NewString(ctx, diff_mode), JS_PROP_C_W_E);
    }
    JSValue ae_ctor = jam_node_get_assertion_error_ctor(ctx);
    if (JS_IsException(ae_ctor)) { JS_FreeValue(ctx, opts); return JS_EXCEPTION; }
    JSValue err = JS_CallConstructor(ctx, ae_ctor, 1, &opts);
    JS_FreeValue(ctx, ae_ctor);
    JS_FreeValue(ctx, opts);
    return err;
}

static JSValue fail_with(
    JSContext *ctx,
    JSValueConst actual,
    JSValueConst expected,
    JSValueConst message,
    const char *op,
    JSValueConst stack_start_fn
) {
    if (is_err_obj(ctx, message)) {
        return JS_Throw(ctx, JS_DupValue(ctx, message));
    }
    JSValue err = make_assertion_error(ctx, actual, expected, message, op, stack_start_fn, "simple");
    if (JS_IsException(err)) return JS_EXCEPTION;
    return JS_Throw(ctx, err);
}

static JSValue assertion_error_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    if (argc < 1 || !JS_IsObject(argv[0]) || JS_IsFunction(ctx, argv[0])) {
        return jam_node_throw_invalid_arg_type(
            ctx, "options", "of type object", argc >= 1 ? argv[0] : JS_UNDEFINED
        );
    }
    JSValueConst opts = argv[0];
    JSValue message_v = JS_GetPropertyStr(ctx, opts, "message");
    JSValue actual_v = JS_GetPropertyStr(ctx, opts, "actual");
    JSValue expected_v = JS_GetPropertyStr(ctx, opts, "expected");
    JSValue operator_v = JS_GetPropertyStr(ctx, opts, "operator");
    JSValue ssf_v = JS_GetPropertyStr(ctx, opts, "stackStartFn");
    JSValue diff_v = JS_GetPropertyStr(ctx, opts, "diff");
    if (JS_IsException(message_v) || JS_IsException(actual_v) || JS_IsException(expected_v) ||
        JS_IsException(operator_v) || JS_IsException(ssf_v) || JS_IsException(diff_v)) {
        JS_FreeValue(ctx, message_v); JS_FreeValue(ctx, actual_v); JS_FreeValue(ctx, expected_v);
        JS_FreeValue(ctx, operator_v); JS_FreeValue(ctx, ssf_v); JS_FreeValue(ctx, diff_v);
        return JS_EXCEPTION;
    }

    bool gen_msg = JS_IsUndefined(message_v);
    JSValue msg_str = JS_UNDEFINED;
    if (!gen_msg) {
        msg_str = JS_ToString(ctx, message_v);
        if (JS_IsException(msg_str)) {
            JS_FreeValue(ctx, message_v); JS_FreeValue(ctx, actual_v); JS_FreeValue(ctx, expected_v);
            JS_FreeValue(ctx, operator_v); JS_FreeValue(ctx, ssf_v); JS_FreeValue(ctx, diff_v);
            return JS_EXCEPTION;
        }
    } else {
        const char *op_s = "fail";
        JSValue op_sv = JS_UNDEFINED;
        if (JS_IsString(operator_v)) {
            op_sv = JS_DupValue(ctx, operator_v);
        } else if (!JS_IsUndefined(operator_v)) {
            op_sv = JS_ToString(ctx, operator_v);
            if (JS_IsException(op_sv)) jam_node_clear_pending_exception(ctx);
        }
        const char *op_cs = JS_IsString(op_sv) ? JS_ToCString(ctx, op_sv) : NULL;
        if (op_cs && op_cs[0] != '\0') op_s = op_cs;

        if (strcmp(op_s, "fail") == 0) {
            msg_str = JS_NewString(ctx, "Failed");
        } else {
            JSValue af = fmt_assert_val(ctx, actual_v);
            JSValue ef = fmt_assert_val(ctx, expected_v);
            const char *as = JS_IsString(af) ? JS_ToCString(ctx, af) : "";
            const char *es = JS_IsString(ef) ? JS_ToCString(ctx, ef) : "";
            size_t cap = strlen(op_s) + (as ? strlen(as) : 0) + (es ? strlen(es) : 0) + 96u;
            if (cap > 4096u) cap = 4096u;
            char *mbuf = (char *)malloc(cap);
            if (mbuf) {
                int mw = snprintf(mbuf, cap, "Expected values to be %s:\n\n%s !== %s\n",
                                  op_s, as ? as : "", es ? es : "");
                if (mw < 0) mw = 0;
                if ((size_t)mw >= cap) mw = (int)(cap - 1u);
                msg_str = JS_NewStringLen(ctx, mbuf, (size_t)mw);
                free(mbuf);
            } else {
                msg_str = JS_NewString(ctx, "Assertion failed");
            }
            if (as) JS_FreeCString(ctx, as);
            if (es) JS_FreeCString(ctx, es);
            JS_FreeValue(ctx, af);
            JS_FreeValue(ctx, ef);
        }
        if (op_cs) JS_FreeCString(ctx, op_cs);
        JS_FreeValue(ctx, op_sv);
    }
    JS_FreeValue(ctx, message_v);

    JamWebCtx *wc = jam_web_get_ctx(ctx);
    JSValue proto = JS_UNDEFINED;
    if (is_obj_or_fn(ctx, new_target)) {
        proto = JS_GetPropertyStr(ctx, new_target, "prototype");
        if (JS_IsException(proto)) jam_node_clear_pending_exception(ctx);
    }
    JSValue err = (wc && JS_IsFunction(ctx, wc->err_ctors[0]))
        ? JS_CallConstructor(ctx, wc->err_ctors[0], 1, &msg_str)
        : JS_NewError(ctx);
    JS_FreeValue(ctx, msg_str);
    if (JS_IsException(err)) {
        JS_FreeValue(ctx, proto);
        JS_FreeValue(ctx, actual_v); JS_FreeValue(ctx, expected_v);
        JS_FreeValue(ctx, operator_v); JS_FreeValue(ctx, ssf_v); JS_FreeValue(ctx, diff_v);
        return JS_EXCEPTION;
    }
    if (is_obj_or_fn(ctx, proto)) {
        (void)JS_SetPrototype(ctx, err, proto);
    }
    JS_FreeValue(ctx, proto);

    (void)JS_DefinePropertyValueStr(ctx, err, "generatedMessage", JS_NewBool(ctx, gen_msg), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, err, "code", JS_NewString(ctx, "ERR_ASSERTION"), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, err, "actual", actual_v, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, err, "expected", expected_v, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, err, "operator",
        JS_IsUndefined(operator_v) ? JS_NewString(ctx, "fail") : operator_v, JS_PROP_C_W_E);
    if (!JS_IsUndefined(diff_v)) {
        (void)JS_DefinePropertyValueStr(ctx, err, "diff", diff_v, JS_PROP_C_W_E);
    } else {
        JS_FreeValue(ctx, diff_v);
    }

    if (wc && JS_IsFunction(ctx, wc->err_ctors[0])) {
        JSValue cap_fn = JS_GetPropertyStr(ctx, wc->err_ctors[0], "captureStackTrace");
        if (JS_IsFunction(ctx, cap_fn)) {
            JSValue args[2] = { err, JS_IsFunction(ctx, ssf_v) ? ssf_v : new_target };
            JSValue r = JS_Call(ctx, cap_fn, wc->err_ctors[0], 2, args);
            if (JS_IsException(r)) jam_node_clear_pending_exception(ctx);
            else JS_FreeValue(ctx, r);
        } else jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, cap_fn);
    }
    /* Match Node/V8 stack header format (`AssertionError [ERR_ASSERTION]: <msg>\n...`) and strip internal frames. */
    {
        JSValue st = JS_GetPropertyStr(ctx, err, "stack");
        JSValue mv = JS_GetPropertyStr(ctx, err, "message");
        if (!JS_IsException(st) && JS_IsString(st) && !JS_IsException(mv) && JS_IsString(mv)) {
            const char *ss = JS_ToCString(ctx, st);
            const char *ms = JS_ToCString(ctx, mv);
            if (ss && ms && strncmp(ss, "    at ", 7) == 0) {
                const char *body = ss;
                while (strncmp(body, "    at ", 7) == 0) {
                    const char *nl = strchr(body, '\n');
                    size_t llen = nl ? (size_t)(nl - body) : strlen(body);
                    bool is_internal = (
                        (llen >= 19 && strncmp(body, "    at fail (native)", 20) == 0) ||
                        (llen >= 21 && strncmp(body, "    at throws (native)", 22) == 0) ||
                        (llen >= 27 && strncmp(body, "    at doesNotThrow (native)", 28) == 0) ||
                        (llen >= 22 && strncmp(body, "    at ifError (native)", 23) == 0) ||
                        (llen >= 17 && strncmp(body, "    at ok (native)", 18) == 0) ||
                        (strstr(body, "(<node:assert>") != NULL && (nl == NULL || strstr(body, "(<node:assert>") < nl))
                    );
                    if (!is_internal) break;
                    if (!nl) { body += llen; break; }
                    body = nl + 1;
                }
                size_t cap = strlen(ms) + strlen(body) + 80u;
                if (cap < 16384u) {
                    char *buf = (char *)malloc(cap);
                    if (buf) {
                        bool is_rej = false;
                        JSValue opv = JS_GetPropertyStr(ctx, err, "operator");
                        if (!JS_IsException(opv) && JS_IsString(opv)) {
                            const char *ops = JS_ToCString(ctx, opv);
                            if (ops && strcmp(ops, "rejects") == 0) is_rej = true;
                            if (ops) JS_FreeCString(ctx, ops);
                        } else jam_node_clear_pending_exception(ctx);
                        JS_FreeValue(ctx, opv);
                        int n = is_rej
                            ? snprintf(buf, cap, "AssertionError [ERR_ASSERTION]: %s\n    at rejects (node:assert)\n%s", ms, body)
                            : snprintf(buf, cap, "AssertionError [ERR_ASSERTION]: %s\n%s", ms, body);
                        if (n > 0) {
                            (void)JS_DefinePropertyValueStr(
                                ctx, err, "stack",
                                JS_NewStringLen(ctx, buf, (size_t)n < cap ? (size_t)n : cap - 1u),
                                JS_PROP_C_W_E
                            );
                        }
                        free(buf);
                    }
                }
            }
            if (ss) JS_FreeCString(ctx, ss);
            if (ms) JS_FreeCString(ctx, ms);
        } else {
            jam_node_clear_pending_exception(ctx);
        }
        JS_FreeValue(ctx, st);
        JS_FreeValue(ctx, mv);
    }
    JS_FreeValue(ctx, ssf_v);
    return err;
}

static JSValue build_assertion_error_ctor(JSContext *ctx) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    JSValue err_c = (wc && JS_IsFunction(ctx, wc->err_ctors[0])) ? wc->err_ctors[0] : JS_UNDEFINED;
    JSValue err_p = (wc && JS_IsObject(wc->err_proto)) ? wc->err_proto : JS_UNDEFINED;
    JSValue ctor = jam_web_build_class_ctor(
        ctx, "AssertionError", 1, assertion_error_ctor, err_c, err_p, NULL, 0, NULL, 0
    );
    if (JS_IsException(ctor)) return JS_EXCEPTION;
    JSValue proto = JS_GetPropertyStr(ctx, ctor, "prototype");
    if (JS_IsObject(proto)) {
        (void)JS_DefinePropertyValueStr(ctx, proto, "name", JS_NewString(ctx, "AssertionError"), JS_PROP_C_W_E);
    }
    JS_FreeValue(ctx, proto);
    return ctor;
}

JSValue jam_node_get_assertion_error_ctor(JSContext *ctx) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) return JS_ThrowInternalError(ctx, "web context missing");
    if (!JS_IsUndefined(wc->assertion_error_ctor)) {
        return JS_DupValue(ctx, wc->assertion_error_ctor);
    }
    JSValue c = build_assertion_error_ctor(ctx);
    if (JS_IsException(c)) return JS_EXCEPTION;
    wc->assertion_error_ctor = JS_DupValue(ctx, c);
    return c;
}

/* ---- Core assertion helpers ---- */

static bool js_loose_equal(JSContext *ctx, JSValueConst a, JSValueConst b) {
    if (JS_IsStrictEqual(ctx, a, b) == 1) return true;
    /* Evaluate `a == b` cleanly via a cached 1-line helper without leaking globals. */
    const char *src = "(function(a, b) { return a == b; })";
    JSValue fn = JS_Eval(ctx, src, strlen(src), "<node:assert>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(fn)) { jam_node_clear_pending_exception(ctx); return false; }
    JSValue args[2] = { a, b };
    JSValue r = JS_Call(ctx, fn, JS_UNDEFINED, 2, args);
    JS_FreeValue(ctx, fn);
    if (JS_IsException(r)) { jam_node_clear_pending_exception(ctx); return false; }
    bool ok = JS_ToBool(ctx, r) != 0;
    JS_FreeValue(ctx, r);
    return ok;
}

static JSValue assert_ok_impl(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JSValueConst val = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JSValueConst msg = argc >= 2 ? argv[1] : JS_UNDEFINED;
    if (argc == 0 && JS_IsUndefined(msg)) {
        msg = JS_NewString(ctx, "No value argument passed to `assert.ok()`");
        JSValue r = fail_with(ctx, val, JS_TRUE, msg, "==", JS_UNDEFINED);
        JS_FreeValue(ctx, msg);
        return r;
    }
    if (!JS_ToBool(ctx, val)) {
        return fail_with(ctx, val, JS_TRUE, msg, "==", JS_UNDEFINED);
    }
    return JS_UNDEFINED;
}

static JSValue assert_fail(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc == 0) {
        return fail_with(ctx, JS_UNDEFINED, JS_UNDEFINED, JS_UNDEFINED, "fail", JS_UNDEFINED);
    }
    if (argc == 1) {
        return fail_with(ctx, JS_UNDEFINED, JS_UNDEFINED, argv[0], "fail", JS_UNDEFINED);
    }
    JSValueConst actual = argv[0];
    JSValueConst expected = argv[1];
    JSValueConst msg = argc >= 3 ? argv[2] : JS_UNDEFINED;
    const char *op = "fail";
    JSValue op_sv = JS_UNDEFINED;
    if (argc >= 4 && !JS_IsUndefined(argv[3])) {
        op_sv = JS_ToString(ctx, argv[3]);
        if (!JS_IsException(op_sv)) {
            const char *cs = JS_ToCString(ctx, op_sv);
            if (cs) op = cs;
        } else jam_node_clear_pending_exception(ctx);
    }
    JSValueConst ssf = argc >= 5 ? argv[4] : JS_UNDEFINED;
    JSValue r = fail_with(ctx, actual, expected, msg, op, ssf);
    if (JS_IsString(op_sv) && op != NULL && strcmp(op, "fail") != 0) {
        JS_FreeCString(ctx, op);
    }
    JS_FreeValue(ctx, op_sv);
    return r;
}

static JSValue assert_strict_equal(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) {
        return jam_node_throw_err(ctx, JAM_NODE_ERR_ERROR, "ERR_MISSING_ARGS",
            "The \"actual\" and \"expected\" arguments must be specified");
    }
    if (JS_IsSameValue(ctx, argv[0], argv[1]) != 1) {
        return fail_with(ctx, argv[0], argv[1], argc >= 3 ? argv[2] : JS_UNDEFINED, "strictEqual", JS_UNDEFINED);
    }
    return JS_UNDEFINED;
}

static JSValue assert_not_strict_equal(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) {
        return jam_node_throw_err(ctx, JAM_NODE_ERR_ERROR, "ERR_MISSING_ARGS",
            "The \"actual\" and \"expected\" arguments must be specified");
    }
    if (JS_IsSameValue(ctx, argv[0], argv[1]) == 1) {
        return fail_with(ctx, argv[0], argv[1], argc >= 3 ? argv[2] : JS_UNDEFINED, "notStrictEqual", JS_UNDEFINED);
    }
    return JS_UNDEFINED;
}

static JSValue assert_equal(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) {
        return jam_node_throw_err(ctx, JAM_NODE_ERR_ERROR, "ERR_MISSING_ARGS",
            "The \"actual\" and \"expected\" arguments must be specified");
    }
    if (!js_loose_equal(ctx, argv[0], argv[1])) {
        return fail_with(ctx, argv[0], argv[1], argc >= 3 ? argv[2] : JS_UNDEFINED, "==", JS_UNDEFINED);
    }
    return JS_UNDEFINED;
}

static JSValue assert_not_equal(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) {
        return jam_node_throw_err(ctx, JAM_NODE_ERR_ERROR, "ERR_MISSING_ARGS",
            "The \"actual\" and \"expected\" arguments must be specified");
    }
    if (js_loose_equal(ctx, argv[0], argv[1])) {
        return fail_with(ctx, argv[0], argv[1], argc >= 3 ? argv[2] : JS_UNDEFINED, "!=", JS_UNDEFINED);
    }
    return JS_UNDEFINED;
}

static JSValue assert_deep_strict_equal(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) {
        return jam_node_throw_err(ctx, JAM_NODE_ERR_ERROR, "ERR_MISSING_ARGS",
            "The \"actual\" and \"expected\" arguments must be specified");
    }
    if (!jam_node_is_deep_strict_equal(ctx, argv[0], argv[1], false)) {
        return fail_with(ctx, argv[0], argv[1], argc >= 3 ? argv[2] : JS_UNDEFINED, "deepStrictEqual", JS_UNDEFINED);
    }
    return JS_UNDEFINED;
}

static JSValue assert_not_deep_strict_equal(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) {
        return jam_node_throw_err(ctx, JAM_NODE_ERR_ERROR, "ERR_MISSING_ARGS",
            "The \"actual\" and \"expected\" arguments must be specified");
    }
    if (jam_node_is_deep_strict_equal(ctx, argv[0], argv[1], false)) {
        return fail_with(ctx, argv[0], argv[1], argc >= 3 ? argv[2] : JS_UNDEFINED, "notDeepStrictEqual", JS_UNDEFINED);
    }
    return JS_UNDEFINED;
}

static JSValue assert_partial_deep_strict_equal(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) {
        return jam_node_throw_err(ctx, JAM_NODE_ERR_ERROR, "ERR_MISSING_ARGS",
            "The \"actual\" and \"expected\" arguments must be specified");
    }
    if (!jam_node_is_partial_deep_strict_equal(ctx, argv[0], argv[1])) {
        return fail_with(ctx, argv[0], argv[1], argc >= 3 ? argv[2] : JS_UNDEFINED, "partialDeepStrictEqual", JS_UNDEFINED);
    }
    return JS_UNDEFINED;
}

static JSValue assert_deep_equal(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) {
        return jam_node_throw_err(ctx, JAM_NODE_ERR_ERROR, "ERR_MISSING_ARGS",
            "The \"actual\" and \"expected\" arguments must be specified");
    }
    if (!jam_node_is_deep_equal(ctx, argv[0], argv[1])) {
        return fail_with(ctx, argv[0], argv[1], argc >= 3 ? argv[2] : JS_UNDEFINED, "deepEqual", JS_UNDEFINED);
    }
    return JS_UNDEFINED;
}

static JSValue assert_not_deep_equal(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) {
        return jam_node_throw_err(ctx, JAM_NODE_ERR_ERROR, "ERR_MISSING_ARGS",
            "The \"actual\" and \"expected\" arguments must be specified");
    }
    if (jam_node_is_deep_equal(ctx, argv[0], argv[1])) {
        return fail_with(ctx, argv[0], argv[1], argc >= 3 ? argv[2] : JS_UNDEFINED, "notDeepEqual", JS_UNDEFINED);
    }
    return JS_UNDEFINED;
}

static JSValue assert_if_error(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || JS_IsNull(argv[0]) || JS_IsUndefined(argv[0])) return JS_UNDEFINED;
    JSValueConst value = argv[0];
    JSValue fv = JS_UNDEFINED;
    if (is_err_obj(ctx, value)) {
        JSValue mv = JS_GetPropertyStr(ctx, value, "message");
        bool has_nonempty_msg = false;
        if (!JS_IsException(mv) && JS_IsString(mv)) {
            size_t ml = 0;
            const char *mc = JS_ToCStringLen(ctx, &ml, mv);
            if (mc && ml > 0) has_nonempty_msg = true;
            if (mc) JS_FreeCString(ctx, mc);
            else jam_node_clear_pending_exception(ctx);
        }
        if (has_nonempty_msg) {
            fv = mv;
        } else {
            jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, mv);
            JSValue nv = JS_GetPropertyStr(ctx, value, "name");
            if (!JS_IsException(nv) && JS_IsString(nv)) fv = nv;
            else { jam_node_clear_pending_exception(ctx); JS_FreeValue(ctx, nv); fv = fmt_assert_val(ctx, value); }
        }
    } else if (JS_IsObject(value)) {
        JSValue mv = JS_GetPropertyStr(ctx, value, "message");
        if (!JS_IsException(mv) && JS_IsString(mv)) {
            fv = mv;
        } else {
            jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, mv);
            fv = fmt_assert_val(ctx, value);
        }
    } else {
        fv = fmt_assert_val(ctx, value);
    }
    const char *fs = JS_IsString(fv) ? JS_ToCString(ctx, fv) : "value";
    char mbuf[512];
    (void)snprintf(mbuf, sizeof(mbuf), "ifError got unwanted exception: %s", fs ? fs : "value");
    if (fs) JS_FreeCString(ctx, fs);
    JS_FreeValue(ctx, fv);
    JSValue msg = JS_NewString(ctx, mbuf);
    JSValue r = fail_with(ctx, value, JS_NULL, msg, "ifError", JS_UNDEFINED);
    JS_FreeValue(ctx, msg);
    return r;
}

static JSValue assert_match_impl(JSContext *ctx, int argc, JSValueConst *argv, bool invert) {
    if (argc < 2 || !JS_IsRegExp(argv[1])) {
        return jam_node_throw_invalid_arg_type(
            ctx, "regexp", "an instance of RegExp", argc >= 2 ? argv[1] : JS_UNDEFINED
        );
    }
    JSValueConst val = argv[0];
    JSValueConst re = argv[1];
    JSValueConst msg = argc >= 3 ? argv[2] : JS_UNDEFINED;
    const char *op = invert ? "doesNotMatch" : "match";
    if (!JS_IsString(val)) {
        return fail_with(ctx, val, re, msg, op, JS_UNDEFINED);
    }
    JSValue test_fn = JS_GetPropertyStr(ctx, re, "test");
    if (!JS_IsFunction(ctx, test_fn)) {
        JS_FreeValue(ctx, test_fn);
        return JS_ThrowTypeError(ctx, "regexp.test is not a function");
    }
    JSValue arg = JS_DupValue(ctx, val);
    JSValue tr = JS_Call(ctx, test_fn, re, 1, &arg);
    JS_FreeValue(ctx, arg);
    JS_FreeValue(ctx, test_fn);
    if (JS_IsException(tr)) return JS_EXCEPTION;
    bool matched = JS_ToBool(ctx, tr) != 0;
    JS_FreeValue(ctx, tr);
    if (invert ? matched : !matched) {
        return fail_with(ctx, val, re, msg, op, JS_UNDEFINED);
    }
    return JS_UNDEFINED;
}

static JSValue assert_match(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    return assert_match_impl(ctx, argc, argv, false);
}

static JSValue assert_does_not_match(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    return assert_match_impl(ctx, argc, argv, true);
}

static int check_expected_exception(
    JSContext *ctx,
    JSValueConst actual,
    JSValueConst expected,
    bool *out_match
) {
    *out_match = false;
    if (JS_IsUndefined(expected) || JS_IsNull(expected)) {
        *out_match = true;
        return 0;
    }
    if (JS_IsRegExp(expected)) {
        JSValue s = JS_ToString(ctx, actual);
        if (JS_IsException(s)) return -1;
        JSValue test_fn = JS_GetPropertyStr(ctx, expected, "test");
        if (!JS_IsFunction(ctx, test_fn)) {
            JS_FreeValue(ctx, test_fn);
            JS_FreeValue(ctx, s);
            return -1;
        }
        JSValue r = JS_Call(ctx, test_fn, expected, 1, &s);
        JS_FreeValue(ctx, test_fn);
        JS_FreeValue(ctx, s);
        if (JS_IsException(r)) return -1;
        *out_match = JS_ToBool(ctx, r) != 0;
        JS_FreeValue(ctx, r);
        return 0;
    }
    if (JS_IsFunction(ctx, expected)) {
        JSValue proto = JS_GetPropertyStr(ctx, expected, "prototype");
        bool has_proto = !JS_IsException(proto) && !JS_IsUndefined(proto);
        if (JS_IsException(proto)) jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, proto);
        if (has_proto && JS_IsInstanceOf(ctx, actual, expected) > 0) {
            *out_match = true;
            return 0;
        }
        if (JS_HasException(ctx)) jam_node_clear_pending_exception(ctx);
        JSValue arg = JS_DupValue(ctx, actual);
        JSValue r = JS_Call(ctx, expected, JS_UNDEFINED, 1, &arg);
        JS_FreeValue(ctx, arg);
        if (JS_IsException(r)) return -1;
        *out_match = (JS_IsBool(r) && JS_ToBool(ctx, r) == 1);
        JS_FreeValue(ctx, r);
        return 0;
    }
    if (JS_IsObject(expected)) {
        if (!JS_IsObject(actual)) return 0;
        if (JS_IsSameValue(ctx, actual, expected) == 1) {
            *out_match = true;
            return 0;
        }
        if (is_err_obj(ctx, expected)) {
            static const char *const kErrProps[3] = { "name", "message", "code" };
            for (int k = 0; k < 3; k++) {
                JSAtom ka = JS_NewAtom(ctx, kErrProps[k]);
                if (ka == JS_ATOM_NULL) continue;
                int has_p = (k < 2) ? 1 : JS_HasProperty(ctx, expected, ka);
                if (has_p > 0) {
                    JSValue ev = JS_GetProperty(ctx, expected, ka);
                    JSValue av = JS_GetProperty(ctx, actual, ka);
                    bool same = (!JS_IsException(ev) && !JS_IsException(av) &&
                                 jam_node_is_deep_strict_equal(ctx, av, ev, false));
                    if (JS_IsException(ev)) jam_node_clear_pending_exception(ctx);
                    if (JS_IsException(av)) jam_node_clear_pending_exception(ctx);
                    JS_FreeValue(ctx, ev);
                    JS_FreeValue(ctx, av);
                    if (!same) { JS_FreeAtom(ctx, ka); *out_match = false; return 0; }
                } else if (has_p < 0) {
                    jam_node_clear_pending_exception(ctx);
                }
                JS_FreeAtom(ctx, ka);
            }
        }
        JSPropertyEnum *tab = NULL;
        uint32_t count = 0;
        if (JS_GetOwnPropertyNames(ctx, &tab, &count, expected, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0) {
            return -1;
        }
        bool ok = true;
        for (uint32_t i = 0; i < count && ok; i++) {
            JSValue ev = JS_GetProperty(ctx, expected, tab[i].atom);
            JSValue av = JS_GetProperty(ctx, actual, tab[i].atom);
            if (JS_IsException(ev) || JS_IsException(av)) {
                JS_FreeValue(ctx, ev); JS_FreeValue(ctx, av);
                JS_FreePropertyEnum(ctx, tab, count);
                return -1;
            }
            if (JS_IsRegExp(ev)) {
                JSValue s = JS_ToString(ctx, av);
                JSValue tf = JS_GetPropertyStr(ctx, ev, "test");
                if (JS_IsFunction(ctx, tf) && !JS_IsException(s)) {
                    JSValue mr = JS_Call(ctx, tf, ev, 1, &s);
                    ok = !JS_IsException(mr) && JS_ToBool(ctx, mr) != 0;
                    JS_FreeValue(ctx, mr);
                } else ok = false;
                JS_FreeValue(ctx, tf);
                JS_FreeValue(ctx, s);
            } else if (JS_IsFunction(ctx, ev)) {
                ok = JS_IsSameValue(ctx, av, ev) == 1;
            } else if (is_err_obj(ctx, expected) && tab[i].atom != JS_ATOM_NULL) {
                ok = jam_node_is_deep_strict_equal(ctx, av, ev, false);
            } else {
                ok = jam_node_is_deep_strict_equal(ctx, av, ev, false);
            }
            JS_FreeValue(ctx, ev);
            JS_FreeValue(ctx, av);
        }
        JS_FreePropertyEnum(ctx, tab, count);
        *out_match = ok;
        return 0;
    }
    return 0;
}

static JSValue assert_throws(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
        return jam_node_throw_invalid_arg_type(ctx, "fn", "of type function", argc >= 1 ? argv[0] : JS_UNDEFINED);
    }
    JSValueConst expected = JS_UNDEFINED;
    JSValueConst msg = JS_UNDEFINED;
    if (argc >= 2) {
        if (JS_IsString(argv[1]) && argc == 2) {
            msg = argv[1];
        } else {
            expected = argv[1];
            if (argc >= 3) msg = argv[2];
        }
    }
    JSValue r = JS_Call(ctx, argv[0], JS_UNDEFINED, 0, NULL);
    if (!JS_IsException(r)) {
        JS_FreeValue(ctx, r);
        JSValue fm = JS_IsUndefined(msg) ? JS_NewString(ctx, "Missing expected exception.") : JS_DupValue(ctx, msg);
        JSValue fr = fail_with(ctx, JS_UNDEFINED, expected, fm, "throws", JS_UNDEFINED);
        JS_FreeValue(ctx, fm);
        return fr;
    }
    JSValue exc = JS_GetException(ctx);
    if (!JS_IsUndefined(expected)) {
        bool matched = false;
        if (check_expected_exception(ctx, exc, expected, &matched) < 0) {
            JS_FreeValue(ctx, exc);
            return JS_EXCEPTION;
        }
        if (!matched) {
            if (JS_IsFunction(ctx, expected) || JS_IsRegExp(expected) || JS_IsObject(expected)) {
                JSValue fr = fail_with(ctx, exc, expected, msg, "throws", JS_UNDEFINED);
                JS_FreeValue(ctx, exc);
                return fr;
            }
            JSValue fr = JS_Throw(ctx, exc);
            return fr;
        }
    }
    JS_FreeValue(ctx, exc);
    return JS_UNDEFINED;
}

static JSValue assert_does_not_throw(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
        return jam_node_throw_invalid_arg_type(ctx, "fn", "of type function", argc >= 1 ? argv[0] : JS_UNDEFINED);
    }
    JSValueConst expected = JS_UNDEFINED;
    JSValueConst msg = JS_UNDEFINED;
    if (argc >= 2) {
        if (JS_IsString(argv[1]) && argc == 2) {
            msg = argv[1];
        } else {
            expected = argv[1];
            if (argc >= 3) msg = argv[2];
        }
    }
    JSValue r = JS_Call(ctx, argv[0], JS_UNDEFINED, 0, NULL);
    if (!JS_IsException(r)) {
        JS_FreeValue(ctx, r);
        return JS_UNDEFINED;
    }
    JSValue exc = JS_GetException(ctx);
    if (!JS_IsUndefined(expected)) {
        bool matched = false;
        if (check_expected_exception(ctx, exc, expected, &matched) < 0) {
            JS_FreeValue(ctx, exc);
            return JS_EXCEPTION;
        }
        if (!matched) {
            return JS_Throw(ctx, exc);
        }
    }
    JSValue fr = fail_with(ctx, exc, expected, msg, "doesNotThrow", JS_UNDEFINED);
    JS_FreeValue(ctx, exc);
    return fr;
}

static JSValue assert_check_exc_js(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    bool matched = false;
    if (check_expected_exception(ctx, argc >= 1 ? argv[0] : JS_UNDEFINED, argc >= 2 ? argv[1] : JS_UNDEFINED, &matched) < 0) {
        return JS_EXCEPTION;
    }
    return JS_NewBool(ctx, matched);
}

static JSValue assert_fail_4_js(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JSValueConst actual = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JSValueConst expected = argc >= 2 ? argv[1] : JS_UNDEFINED;
    JSValueConst msg = argc >= 3 ? argv[2] : JS_UNDEFINED;
    const char *op = "fail";
    JSValue op_sv = JS_UNDEFINED;
    if (argc >= 4 && JS_IsString(argv[3])) {
        op_sv = JS_DupValue(ctx, argv[3]);
        const char *cs = JS_ToCString(ctx, op_sv);
        if (cs) op = cs;
    }
    bool gen_override = (argc >= 5 && JS_IsBool(argv[4]) && JS_ToBool(ctx, argv[4]) == 1);
    if (is_err_obj(ctx, msg)) {
        if (JS_IsString(op_sv) && strcmp(op, "fail") != 0) JS_FreeCString(ctx, op);
        JS_FreeValue(ctx, op_sv);
        return JS_Throw(ctx, JS_DupValue(ctx, msg));
    }
    JSValue err = make_assertion_error(ctx, actual, expected, msg, op, JS_UNDEFINED, "simple");
    if (JS_IsString(op_sv) && strcmp(op, "fail") != 0) JS_FreeCString(ctx, op);
    JS_FreeValue(ctx, op_sv);
    if (JS_IsException(err)) return JS_EXCEPTION;
    if (gen_override) {
        (void)JS_DefinePropertyValueStr(ctx, err, "generatedMessage", JS_TRUE, JS_PROP_C_W_E);
    }
    return JS_Throw(ctx, err);
}

static JSValue fmt_assert_val_js(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    return fmt_assert_val(ctx, argc >= 1 ? argv[0] : JS_UNDEFINED);
}

static JSValue assert_async_impl(JSContext *ctx, int argc, JSValueConst *argv, bool expect_reject) {
    const char *src =
        "(function(asyncFn, error, message, expectRej, checkFn, failFn, inspectFn) {"
        "  function isValidPromise(v) {"
        "    if (v instanceof Promise) return true;"
        "    return v !== null && typeof v === 'object' && typeof v.then === 'function' && typeof v.catch === 'function';"
        "  }"
        "  function recvType(v) {"
        "    if (v === undefined) return 'Received undefined';"
        "    if (v === null) return 'Received null';"
        "    if (typeof v === 'string') return \"Received type string ('\" + v + \"')\";"
        "    if (typeof v === 'number' || typeof v === 'boolean' || typeof v === 'bigint') return 'Received type ' + typeof v + ' (' + String(v) + ')';"
        "    if (typeof v === 'function') return 'Received function ' + (v.name || '');"
        "    if (typeof v === 'symbol') return 'Received type symbol (' + String(v) + ')';"
        "    return 'Received an instance of ' + ((v.constructor && v.constructor.name) || 'Object');"
        "  }"
        "  function gotVal(v) {"
        "    if (v === undefined) return 'undefined';"
        "    if (v === null) return 'null';"
        "    if (typeof v === 'object' && v.constructor && v.constructor.name && v.constructor.name !== 'Object') return 'an instance of ' + v.constructor.name;"
        "    return inspectFn(v);"
        "  }"
        "  return (async function() {"
        "    var p;"
        "    if (typeof asyncFn === 'function') {"
        "      p = asyncFn();"
        "      if (p === undefined || !isValidPromise(p)) {"
        "        var te2 = new TypeError('Expected instance of Promise to be returned from the \"promiseFn\" function but got ' + gotVal(p) + '.');"
        "        te2.code = 'ERR_INVALID_RETURN_VALUE';"
        "        throw te2;"
        "      }"
        "    } else if (isValidPromise(asyncFn)) {"
        "      p = asyncFn;"
        "    } else {"
        "      var te = new TypeError('The \"promiseFn\" argument must be of type function or an instance of Promise. ' + recvType(asyncFn));"
        "      te.code = 'ERR_INVALID_ARG_TYPE';"
        "      throw te;"
        "    }"
        "    var hasRej = false; var exc;"
        "    try { await p; } catch (e) { hasRej = true; exc = e; }"
        "    var exp = error; var msg = message;"
        "    if (typeof error === 'string' && message === undefined) { exp = undefined; msg = error; }"
        "    var gen = (msg === undefined);"
        "    if (expectRej) {"
        "      if (!hasRej) {"
        "        var fnName = (typeof exp === 'function' && exp.name) ? ' (' + exp.name + ')' : '';"
        "        return failFn(undefined, exp, msg || ('Missing expected rejection' + fnName + '.'), 'rejects', gen);"
        "      }"
        "      if (exp !== undefined) {"
        "        if (typeof exp === 'function' && exp.prototype === undefined) {"
        "          var vr = exp(exc);"
        "          if (vr !== true) {"
        "            return failFn(exc, exp, msg || ('The \"validate\" validation function is expected to return \"true\". Received ' + inspectFn(vr) + '\\n\\nCaught error:\\n\\n' + String(exc)), 'rejects', gen);"
        "          }"
        "          return undefined;"
        "        }"
        "        if (typeof exp === 'function') {"
        "          if (!(exc instanceof exp)) {"
        "            var vr2 = exp(exc);"
        "            if (vr2 !== true) {"
        "              return failFn(exc, exp, msg || ('The \"validate\" validation function is expected to return \"true\". Received ' + inspectFn(vr2) + '\\n\\nCaught error:\\n\\n' + String(exc)), 'rejects', gen);"
        "            }"
        "          }"
        "          return undefined;"
        "        }"
        "        if (!checkFn(exc, exp)) return failFn(exc, exp, msg, 'rejects', gen);"
        "      }"
        "      return undefined;"
        "    } else {"
        "      if (!hasRej) return undefined;"
        "      if (exp !== undefined && !checkFn(exc, exp)) throw exc;"
        "      var dmsg = msg;"
        "      if (dmsg === undefined) {"
        "        dmsg = (exc && typeof exc.message === 'string') ? ('Got unwanted rejection.\\nActual message: \"' + exc.message + '\"') : 'Got unwanted rejection.';"
        "      }"
        "      return failFn(exc, exp, dmsg, 'doesNotReject', gen);"
        "    }"
        "  })();"
        "})";
    JSValue factory = JS_Eval(ctx, src, strlen(src), "<node:assert>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(factory)) return JS_EXCEPTION;
    JSValue check_fn = JS_NewCFunction(ctx, assert_check_exc_js, "", 2);
    JSValue fail_fn = JS_NewCFunction(ctx, assert_fail_4_js, "", 5);
    JSValue insp_fn = JS_NewCFunction(ctx, fmt_assert_val_js, "", 1);
    JSValue args[7] = {
        argc >= 1 ? argv[0] : JS_UNDEFINED,
        argc >= 2 ? argv[1] : JS_UNDEFINED,
        argc >= 3 ? argv[2] : JS_UNDEFINED,
        JS_NewBool(ctx, expect_reject),
        check_fn,
        fail_fn,
        insp_fn,
    };
    JSValue p = JS_Call(ctx, factory, JS_UNDEFINED, 7, args);
    JS_FreeValue(ctx, args[3]);
    JS_FreeValue(ctx, insp_fn);
    JS_FreeValue(ctx, check_fn);
    JS_FreeValue(ctx, fail_fn);
    JS_FreeValue(ctx, factory);
    return p;
}

static JSValue assert_rejects(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    return assert_async_impl(ctx, argc, argv, true);
}

static JSValue assert_does_not_reject(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    return assert_async_impl(ctx, argc, argv, false);
}

static JSValue assert_class_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    (void)new_target;
    bool strict_mode = true;
    if (argc >= 1 && JS_IsObject(argv[0]) && !JS_IsFunction(ctx, argv[0])) {
        JSValue sv = JS_GetPropertyStr(ctx, argv[0], "strict");
        if (!JS_IsException(sv) && !JS_IsUndefined(sv)) {
            strict_mode = JS_ToBool(ctx, sv) != 0;
        } else jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, sv);
    }
    JSValue obj = JS_NewObject(ctx);
    if (JS_IsException(obj)) return JS_EXCEPTION;
    JSValue eq_fn = JS_NewCFunction(ctx, strict_mode ? assert_strict_equal : assert_equal, strict_mode ? "strictEqual" : "equal", 3);
    JSValue neq_fn = JS_NewCFunction(ctx, strict_mode ? assert_not_strict_equal : assert_not_equal, strict_mode ? "notStrictEqual" : "notEqual", 3);
    JSValue deq_fn = JS_NewCFunction(ctx, strict_mode ? assert_deep_strict_equal : assert_deep_equal, strict_mode ? "deepStrictEqual" : "deepEqual", 3);
    JSValue ndeq_fn = JS_NewCFunction(ctx, strict_mode ? assert_not_deep_strict_equal : assert_not_deep_equal, strict_mode ? "notDeepStrictEqual" : "notDeepEqual", 3);
    (void)JS_DefinePropertyValueStr(ctx, obj, "ok", JS_NewCFunction(ctx, assert_ok_impl, "ok", 2), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "fail", JS_NewCFunction(ctx, assert_fail, "fail", 5), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "equal", eq_fn, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "notEqual", neq_fn, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "strictEqual", JS_NewCFunction(ctx, assert_strict_equal, "strictEqual", 3), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "notStrictEqual", JS_NewCFunction(ctx, assert_not_strict_equal, "notStrictEqual", 3), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "deepEqual", deq_fn, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "notDeepEqual", ndeq_fn, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "deepStrictEqual", JS_NewCFunction(ctx, assert_deep_strict_equal, "deepStrictEqual", 3), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "notDeepStrictEqual", JS_NewCFunction(ctx, assert_not_deep_strict_equal, "notDeepStrictEqual", 3), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "partialDeepStrictEqual", JS_NewCFunction(ctx, assert_partial_deep_strict_equal, "partialDeepStrictEqual", 3), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "throws", JS_NewCFunction(ctx, assert_throws, "throws", 3), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "doesNotThrow", JS_NewCFunction(ctx, assert_does_not_throw, "doesNotThrow", 3), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "rejects", JS_NewCFunction(ctx, assert_rejects, "rejects", 3), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "doesNotReject", JS_NewCFunction(ctx, assert_does_not_reject, "doesNotReject", 3), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "ifError", JS_NewCFunction(ctx, assert_if_error, "ifError", 1), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "match", JS_NewCFunction(ctx, assert_match, "match", 3), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "doesNotMatch", JS_NewCFunction(ctx, assert_does_not_match, "doesNotMatch", 3), JS_PROP_C_W_E);
    return obj;
}

static JSValue build_assert_ns(JSContext *ctx, bool strict_mode) {
    JSValue ok_fn = JS_NewCFunction(ctx, assert_ok_impl, strict_mode ? "strict" : "ok", 2);
    if (JS_IsException(ok_fn)) return JS_EXCEPTION;
    JSValue ae_ctor = jam_node_get_assertion_error_ctor(ctx);
    if (JS_IsException(ae_ctor)) { JS_FreeValue(ctx, ok_fn); return JS_EXCEPTION; }
    JSValue assert_cls = JS_NewCFunction2(ctx, assert_class_ctor, "Assert", 1, JS_CFUNC_constructor, 0);

    (void)JS_DefinePropertyValueStr(ctx, ok_fn, "ok", JS_DupValue(ctx, ok_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ok_fn, "AssertionError", ae_ctor, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ok_fn, "Assert", assert_cls, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ok_fn, "fail", JS_NewCFunction(ctx, assert_fail, "fail", 5), JS_PROP_C_W_E);
    JSValue eq_s = JS_NewCFunction(ctx, assert_strict_equal, "strictEqual", 3);
    JSValue neq_s = JS_NewCFunction(ctx, assert_not_strict_equal, "notStrictEqual", 3);
    JSValue deq_s = JS_NewCFunction(ctx, assert_deep_strict_equal, "deepStrictEqual", 3);
    JSValue ndeq_s = JS_NewCFunction(ctx, assert_not_deep_strict_equal, "notDeepStrictEqual", 3);
    (void)JS_DefinePropertyValueStr(ctx, ok_fn, "strictEqual", JS_DupValue(ctx, eq_s), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ok_fn, "notStrictEqual", JS_DupValue(ctx, neq_s), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ok_fn, "deepStrictEqual", JS_DupValue(ctx, deq_s), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ok_fn, "notDeepStrictEqual", JS_DupValue(ctx, ndeq_s), JS_PROP_C_W_E);
    if (strict_mode) {
        (void)JS_DefinePropertyValueStr(ctx, ok_fn, "equal", eq_s, JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, ok_fn, "notEqual", neq_s, JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, ok_fn, "deepEqual", deq_s, JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, ok_fn, "notDeepEqual", ndeq_s, JS_PROP_C_W_E);
    } else {
        JS_FreeValue(ctx, eq_s);
        JS_FreeValue(ctx, neq_s);
        JS_FreeValue(ctx, deq_s);
        JS_FreeValue(ctx, ndeq_s);
        (void)JS_DefinePropertyValueStr(ctx, ok_fn, "equal", JS_NewCFunction(ctx, assert_equal, "equal", 3), JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, ok_fn, "notEqual", JS_NewCFunction(ctx, assert_not_equal, "notEqual", 3), JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, ok_fn, "deepEqual", JS_NewCFunction(ctx, assert_deep_equal, "deepEqual", 3), JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, ok_fn, "notDeepEqual", JS_NewCFunction(ctx, assert_not_deep_equal, "notDeepEqual", 3), JS_PROP_C_W_E);
    }
    (void)JS_DefinePropertyValueStr(ctx, ok_fn, "partialDeepStrictEqual", JS_NewCFunction(ctx, assert_partial_deep_strict_equal, "partialDeepStrictEqual", 3), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ok_fn, "throws", JS_NewCFunction(ctx, assert_throws, "throws", 3), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ok_fn, "doesNotThrow", JS_NewCFunction(ctx, assert_does_not_throw, "doesNotThrow", 3), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ok_fn, "rejects", JS_NewCFunction(ctx, assert_rejects, "rejects", 3), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ok_fn, "doesNotReject", JS_NewCFunction(ctx, assert_does_not_reject, "doesNotReject", 3), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ok_fn, "ifError", JS_NewCFunction(ctx, assert_if_error, "ifError", 1), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ok_fn, "match", JS_NewCFunction(ctx, assert_match, "match", 3), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ok_fn, "doesNotMatch", JS_NewCFunction(ctx, assert_does_not_match, "doesNotMatch", 3), JS_PROP_C_W_E);
    if (strict_mode) {
        (void)JS_DefinePropertyValueStr(ctx, ok_fn, "strict", JS_DupValue(ctx, ok_fn), JS_PROP_C_W_E);
    }
    return ok_fn;
}

static JSValue get_assert_strict_ns(JSContext *ctx) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) return JS_ThrowInternalError(ctx, "web context missing");
    if (!JS_IsUndefined(wc->assert_strict_ns)) {
        return JS_DupValue(ctx, wc->assert_strict_ns);
    }
    JSValue s = build_assert_ns(ctx, true);
    if (JS_IsException(s)) return JS_EXCEPTION;
    wc->assert_strict_ns = JS_DupValue(ctx, s);
    return s;
}

static JSValue get_assert_ns(JSContext *ctx) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) return JS_ThrowInternalError(ctx, "web context missing");
    if (!JS_IsUndefined(wc->assert_ns)) {
        return JS_DupValue(ctx, wc->assert_ns);
    }
    JSValue a = build_assert_ns(ctx, false);
    if (JS_IsException(a)) return JS_EXCEPTION;
    JSValue s = get_assert_strict_ns(ctx);
    if (JS_IsException(s)) { JS_FreeValue(ctx, a); return JS_EXCEPTION; }
    (void)JS_DefinePropertyValueStr(ctx, a, "strict", s, JS_PROP_C_W_E);
    wc->assert_ns = JS_DupValue(ctx, a);
    return a;
}

static int export_assert_all(JSContext *ctx, JSModuleDef *m, JSValueConst ns) {
    static const char *const kExp[] = {
        "AssertionError", "Assert", "ok", "fail",
        "equal", "notEqual", "strictEqual", "notStrictEqual",
        "deepEqual", "notDeepEqual", "deepStrictEqual", "notDeepStrictEqual",
        "partialDeepStrictEqual", "throws", "doesNotThrow",
        "rejects", "doesNotReject", "ifError", "match", "doesNotMatch", "strict",
    };
    if (jam_node_set_export_checked(ctx, m, "default", JS_DupValue(ctx, ns)) < 0) return -1;
    for (size_t i = 0; i < sizeof(kExp) / sizeof(kExp[0]); i++) {
        if (jam_node_set_export_checked(ctx, m, kExp[i], JS_GetPropertyStr(ctx, ns, kExp[i])) < 0) {
            return -1;
        }
    }
    return 0;
}

int jam_node_init_assert_module(JSContext *ctx, JSModuleDef *m) {
    JSValue ns = get_assert_ns(ctx);
    if (JS_IsException(ns)) return -1;
    int rc = export_assert_all(ctx, m, ns);
    JS_FreeValue(ctx, ns);
    return rc;
}

int jam_node_init_assert_strict_module(JSContext *ctx, JSModuleDef *m) {
    JSValue ns = get_assert_strict_ns(ctx);
    if (JS_IsException(ns)) return -1;
    int rc = export_assert_all(ctx, m, ns);
    JS_FreeValue(ctx, ns);
    return rc;
}
