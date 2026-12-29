#include "node_qjs_internal.h"

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- node:timers, node:timers/promises, globalThis.setImmediate/clearImmediate ---- */

static JSValue node_timer_get_id_val(JSContext *ctx, JSValueConst obj, uint32_t *out_id) {
    *out_id = 0u;
    if (!JS_IsObject(obj)) return JS_UNDEFINED;
    JSValue iv = JS_GetPropertyStr(ctx, obj, "_id");
    if (JS_IsException(iv)) return JS_EXCEPTION;
    if (JS_IsNumber(iv)) {
        uint32_t id = 0u;
        if (JS_ToUint32(ctx, &id, iv) == 0) *out_id = id;
        else jam_node_clear_pending_exception(ctx);
    }
    JS_FreeValue(ctx, iv);
    return JS_UNDEFINED;
}

static JSValue timer_obj_ref(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    if (JS_IsObject(this_val)) {
        (void)JS_SetPropertyStr(ctx, this_val, "_hasRef", JS_TRUE);
    }
    return JS_DupValue(ctx, this_val);
}

static JSValue timer_obj_unref(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    if (JS_IsObject(this_val)) {
        (void)JS_SetPropertyStr(ctx, this_val, "_hasRef", JS_FALSE);
    }
    return JS_DupValue(ctx, this_val);
}

static JSValue timer_obj_has_ref(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    if (!JS_IsObject(this_val)) return JS_FALSE;
    JSValue hr = JS_GetPropertyStr(ctx, this_val, "_hasRef");
    if (JS_IsException(hr)) return JS_EXCEPTION;
    bool b = JS_ToBool(ctx, hr) != 0;
    JS_FreeValue(ctx, hr);
    return JS_NewBool(ctx, b);
}

static JSValue timer_obj_to_primitive(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    uint32_t id = 0u;
    JSValue r = node_timer_get_id_val(ctx, this_val, &id);
    if (JS_IsException(r)) return JS_EXCEPTION;
    return JS_NewUint32(ctx, id);
}

static JSValue timer_obj_dispose(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    if (!JS_IsObject(this_val)) return JS_UNDEFINED;
    uint32_t id = 0u;
    (void)node_timer_get_id_val(ctx, this_val, &id);
    if (id > 0u) {
        jam_qjs_clear_timer(ctx, id, 0);
    }
    (void)JS_SetPropertyStr(ctx, this_val, "_destroyed", JS_TRUE);
    (void)JS_SetPropertyStr(ctx, this_val, "_id", JS_NewUint32(ctx, 0u));
    return JS_UNDEFINED;
}

static JSValue timer_wrapper_fire(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JSValue obj = fd[0];
    JSValue cb = fd[1];
    JSValue args_arr = fd[2];
    bool is_interval = JS_ToBool(ctx, fd[3]) != 0;
    if (!is_interval && JS_IsObject(obj)) {
        (void)JS_SetPropertyStr(ctx, obj, "_destroyed", JS_TRUE);
    }
    if (!JS_IsFunction(ctx, cb)) return JS_UNDEFINED;
    uint32_t alen = 0u;
    if (JS_IsObject(args_arr)) {
        JSValue lv = JS_GetPropertyStr(ctx, args_arr, "length");
        if (!JS_IsException(lv)) (void)JS_ToUint32(ctx, &alen, lv);
        else jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, lv);
    }
    JSValue stack_args[8];
    JSValue *call_args = stack_args;
    if (alen > 8u) {
        call_args = (JSValue *)js_malloc(ctx, (size_t)alen * sizeof(JSValue));
        if (!call_args) { alen = 0u; call_args = stack_args; }
    }
    for (uint32_t i = 0u; i < alen; i++) {
        JSValue av = JS_GetPropertyUint32(ctx, args_arr, i);
        if (JS_IsException(av)) { jam_node_clear_pending_exception(ctx); av = JS_UNDEFINED; }
        call_args[i] = av;
    }
    JSValue rv = JS_Call(ctx, cb, obj, (int)alen, call_args);
    for (uint32_t i = 0u; i < alen; i++) JS_FreeValue(ctx, call_args[i]);
    if (call_args != stack_args) js_free(ctx, call_args);
    return rv;
}

static JSValue timeout_obj_refresh(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    if (!JS_IsObject(this_val)) return JS_DupValue(ctx, this_val);
    uint32_t old_id = 0u;
    (void)node_timer_get_id_val(ctx, this_val, &old_id);
    if (old_id > 0u) jam_qjs_clear_timer(ctx, old_id, 0);

    JSValue fire_fn = JS_GetPropertyStr(ctx, this_val, "_fire");
    JSValue delay_v = JS_GetPropertyStr(ctx, this_val, "_idleTimeout");
    JSValue repeat_v = JS_GetPropertyStr(ctx, this_val, "_repeat");
    if (JS_IsException(fire_fn) || !JS_IsFunction(ctx, fire_fn)) {
        JS_FreeValue(ctx, fire_fn);
        JS_FreeValue(ctx, delay_v);
        JS_FreeValue(ctx, repeat_v);
        jam_node_clear_pending_exception(ctx);
        return JS_DupValue(ctx, this_val);
    }
    int32_t delay_i32 = 1;
    if (!JS_IsException(delay_v) && !JS_IsUndefined(delay_v)) (void)JS_ToInt32(ctx, &delay_i32, delay_v);
    else jam_node_clear_pending_exception(ctx);
    int is_interval = (!JS_IsException(repeat_v) && JS_ToBool(ctx, repeat_v)) ? 1 : 0;
    jam_node_clear_pending_exception(ctx);
    JS_FreeValue(ctx, delay_v);
    JS_FreeValue(ctx, repeat_v);

    uint32_t delay_ms = delay_i32 > 0 ? (uint32_t)delay_i32 : 0u;
    uint32_t new_id = 0u;
    if (jam_qjs_arm_timer(ctx, fire_fn, 0, is_interval, 0, delay_ms, 0, NULL, &new_id) == 0) {
        (void)JS_SetPropertyStr(ctx, this_val, "_id", JS_NewUint32(ctx, new_id));
        (void)JS_SetPropertyStr(ctx, this_val, "_destroyed", JS_FALSE);
    } else {
        jam_node_clear_pending_exception(ctx);
    }
    JS_FreeValue(ctx, fire_fn);
    return JS_DupValue(ctx, this_val);
}

static JSValue make_timer_object(
    JSContext *ctx,
    JSValueConst cb,
    uint32_t delay_ms,
    int is_interval,
    int is_immediate,
    int targc,
    JSValueConst *targv
) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    JSValue obj = JS_NewObject(ctx);
    if (JS_IsException(obj)) return JS_EXCEPTION;

    JSValue args_arr = JS_NewArray(ctx);
    if (JS_IsException(args_arr)) { JS_FreeValue(ctx, obj); return JS_EXCEPTION; }
    for (int i = 0; i < targc; i++) {
        if (JS_SetPropertyUint32(ctx, args_arr, (uint32_t)i, JS_DupValue(ctx, targv[i])) < 0) {
            JS_FreeValue(ctx, args_arr);
            JS_FreeValue(ctx, obj);
            return JS_EXCEPTION;
        }
    }

    JSValue fd[4] = { obj, cb, args_arr, JS_NewBool(ctx, is_interval ? 1 : 0) };
    JSValue fire_fn = JS_NewCFunctionData(ctx, timer_wrapper_fire, 0, 0, 4, fd);
    JS_FreeValue(ctx, fd[3]);
    JS_FreeValue(ctx, args_arr);
    if (JS_IsException(fire_fn)) { JS_FreeValue(ctx, obj); return JS_EXCEPTION; }

    uint32_t tid = 0u;
    if (jam_qjs_arm_timer(ctx, fire_fn, 0, is_interval, 0, delay_ms, 0, NULL, &tid) != 0) {
        JS_FreeValue(ctx, fire_fn);
        JS_FreeValue(ctx, obj);
        return JS_EXCEPTION;
    }

    (void)JS_DefinePropertyValueStr(ctx, obj, "_id", JS_NewUint32(ctx, tid), JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
    (void)JS_DefinePropertyValueStr(ctx, obj, "__jamNodeTimer", JS_TRUE, 0);
    (void)JS_DefinePropertyValueStr(ctx, obj, "_hasRef", JS_TRUE, JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
    (void)JS_DefinePropertyValueStr(ctx, obj, "_destroyed", JS_FALSE, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "_idleTimeout", JS_NewInt32(ctx, (int32_t)delay_ms), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "_repeat", is_interval ? JS_NewInt32(ctx, (int32_t)delay_ms) : JS_NULL, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "_fire", fire_fn, JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
    if (is_immediate) {
        (void)JS_DefinePropertyValueStr(ctx, obj, "_onImmediate", JS_DupValue(ctx, cb), JS_PROP_C_W_E);
    }

    (void)JS_DefinePropertyValueStr(ctx, obj, "ref", JS_NewCFunction(ctx, timer_obj_ref, "ref", 0), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "unref", JS_NewCFunction(ctx, timer_obj_unref, "unref", 0), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "hasRef", JS_NewCFunction(ctx, timer_obj_has_ref, "hasRef", 0), JS_PROP_C_W_E);
    if (!is_immediate) {
        (void)JS_DefinePropertyValueStr(ctx, obj, "refresh", JS_NewCFunction(ctx, timeout_obj_refresh, "refresh", 0), JS_PROP_C_W_E);
    }
    JSValue g = JS_GetGlobalObject(ctx);
    JSValue sym = JS_GetPropertyStr(ctx, g, "Symbol");
    JSValue sym_tp = JS_IsObject(sym) ? JS_GetPropertyStr(ctx, sym, "toPrimitive") : JS_UNDEFINED;
    if (!JS_IsException(sym_tp) && !JS_IsUndefined(sym_tp)) {
        JSAtom tp_at = JS_ValueToAtom(ctx, sym_tp);
        if (tp_at != JS_ATOM_NULL) {
            (void)JS_DefinePropertyValue(ctx, obj, tp_at, JS_NewCFunction(ctx, timer_obj_to_primitive, "[Symbol.toPrimitive]", 1), JS_PROP_CONFIGURABLE);
            JS_FreeAtom(ctx, tp_at);
        }
    }
    JS_FreeValue(ctx, sym_tp);
    JS_FreeValue(ctx, sym);
    JS_FreeValue(ctx, g);
    if (wc && !JS_IsUndefined(wc->sym_dispose)) {
        JSAtom dp_at = JS_ValueToAtom(ctx, wc->sym_dispose);
        if (dp_at != JS_ATOM_NULL) {
            (void)JS_DefinePropertyValue(ctx, obj, dp_at, JS_NewCFunction(ctx, timer_obj_dispose, "[Symbol.dispose]", 0), JS_PROP_CONFIGURABLE);
            JS_FreeAtom(ctx, dp_at);
        }
    }
    return obj;
}

static uint32_t parse_node_delay(JSContext *ctx, int argc, JSValueConst *argv) {
    if (argc < 2 || JS_IsUndefined(argv[1])) return 1u;
    double d = 0.0;
    if (JS_ToFloat64(ctx, &d, argv[1]) != 0) {
        jam_node_clear_pending_exception(ctx);
        return 1u;
    }
    if (isnan(d) || d < 1.0 || d > 2147483647.0) return 1u;
    return (uint32_t)d;
}

JSValue jam_node_fn_set_immediate(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
        return jam_node_throw_invalid_arg_type(
            ctx, "callback", "of type function", argc >= 1 ? argv[0] : JS_UNDEFINED
        );
    }
    return make_timer_object(ctx, argv[0], 0u, 0, 1, argc - 1, argv + 1);
}

JSValue jam_node_fn_clear_immediate(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || JS_IsUndefined(argv[0]) || JS_IsNull(argv[0])) return JS_UNDEFINED;
    if (JS_IsObject(argv[0])) {
        uint32_t id = 0u;
        (void)node_timer_get_id_val(ctx, argv[0], &id);
        if (id > 0u) jam_qjs_clear_timer(ctx, id, 0);
        (void)JS_SetPropertyStr(ctx, argv[0], "_destroyed", JS_TRUE);
        (void)JS_SetPropertyStr(ctx, argv[0], "_id", JS_NewUint32(ctx, 0u));
        return JS_UNDEFINED;
    }
    return JS_UNDEFINED;
}

static JSValue node_set_timeout(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
        return jam_node_throw_invalid_arg_type(
            ctx, "callback", "of type function", argc >= 1 ? argv[0] : JS_UNDEFINED
        );
    }
    uint32_t delay_ms = parse_node_delay(ctx, argc, argv);
    int targc = argc > 2 ? argc - 2 : 0;
    const JSValueConst *targv = targc > 0 ? argv + 2 : NULL;
    return make_timer_object(ctx, argv[0], delay_ms, 0, 0, targc, (JSValueConst *)targv);
}

static JSValue node_set_interval(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
        return jam_node_throw_invalid_arg_type(
            ctx, "callback", "of type function", argc >= 1 ? argv[0] : JS_UNDEFINED
        );
    }
    uint32_t delay_ms = parse_node_delay(ctx, argc, argv);
    int targc = argc > 2 ? argc - 2 : 0;
    const JSValueConst *targv = targc > 0 ? argv + 2 : NULL;
    return make_timer_object(ctx, argv[0], delay_ms, 1, 0, targc, (JSValueConst *)targv);
}

bool jam_node_timer_destroy_if_obj(JSContext *ctx, JSValueConst val) {
    if (!JS_IsObject(val)) return false;
    JSAtom marker_at = JS_NewAtom(ctx, "__jamNodeTimer");
    if (marker_at == JS_ATOM_NULL) return false;
    JSPropertyDescriptor desc;
    int has = JS_GetOwnProperty(ctx, &desc, val, marker_at);
    JS_FreeAtom(ctx, marker_at);
    if (has > 0) {
        JS_FreeValue(ctx, desc.value);
        JS_FreeValue(ctx, desc.getter);
        JS_FreeValue(ctx, desc.setter);
    } else {
        if (has < 0) jam_node_clear_pending_exception(ctx);
        return false;
    }
    uint32_t id = 0u;
    (void)node_timer_get_id_val(ctx, val, &id);
    if (id > 0u) jam_qjs_clear_timer(ctx, id, 0);
    (void)JS_SetPropertyStr(ctx, val, "_destroyed", JS_TRUE);
    (void)JS_SetPropertyStr(ctx, val, "_id", JS_NewUint32(ctx, 0u));
    return true;
}

static JSValue node_clear_timeout(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || JS_IsUndefined(argv[0]) || JS_IsNull(argv[0])) return JS_UNDEFINED;
    if (JS_IsObject(argv[0]) && jam_node_timer_destroy_if_obj(ctx, argv[0])) {
        return JS_UNDEFINED;
    }
    int32_t id = 0;
    if (JS_ToInt32(ctx, &id, argv[0]) == 0 && id > 0) {
        jam_qjs_clear_timer(ctx, (uint32_t)id, 0);
    } else {
        jam_node_clear_pending_exception(ctx);
    }
    return JS_UNDEFINED;
}

/* ---- node:timers/promises ---- */

static JSValue make_abort_err(JSContext *ctx, JSValueConst sig) {
    JSValue err = JS_UNDEFINED;
    if (jam_web_is_abort_signal(ctx, sig)) {
        JSValue r = JS_GetPropertyStr(ctx, sig, "reason");
        if (!JS_IsException(r) && !JS_IsUndefined(r)) err = r;
        else JS_FreeValue(ctx, r);
    }
    if (JS_IsUndefined(err)) {
        err = jam_web_make_dom_exception(ctx, "The operation was aborted", "AbortError");
    }
    if (JS_IsObject(err)) {
        JSValue ev = jam_node_make_err(ctx, JAM_NODE_ERR_ERROR, "ABORT_ERR", "The operation was aborted");
        if (!JS_IsException(ev)) {
            (void)JS_DefinePropertyValueStr(ctx, ev, "cause", err, JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
            return ev;
        }
        jam_node_clear_pending_exception(ctx);
    }
    return err;
}

static JSValue tp_reject(JSContext *ctx, JamWebCtx *wc, JSValueConst err) {
    if (wc && JS_IsFunction(ctx, wc->promise_ctor)) {
        JSValue rej = JS_GetPropertyStr(ctx, wc->promise_ctor, "reject");
        if (JS_IsFunction(ctx, rej)) {
            JSValue p = JS_Call(ctx, rej, wc->promise_ctor, 1, &err);
            JS_FreeValue(ctx, rej);
            return p;
        }
        JS_FreeValue(ctx, rej);
    }
    return JS_Throw(ctx, JS_DupValue(ctx, err));
}

static JSValue tp_on_fire(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JSValue state = fd[0];
    JSValue resolve = fd[1];
    JSValue val = fd[2];
    JSValue s0 = JS_GetPropertyUint32(ctx, state, 0);
    bool done = !JS_IsException(s0) && JS_ToBool(ctx, s0) != 0;
    JS_FreeValue(ctx, s0);
    if (done) return JS_UNDEFINED;
    (void)JS_SetPropertyUint32(ctx, state, 0, JS_TRUE);
    return JS_Call(ctx, resolve, JS_UNDEFINED, 1, &val);
}

static JSValue tp_on_abort(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JSValue state = fd[0];
    JSValue reject = fd[1];
    JSValue sig = fd[2];
    JSValue s0 = JS_GetPropertyUint32(ctx, state, 0);
    bool done = !JS_IsException(s0) && JS_ToBool(ctx, s0) != 0;
    JS_FreeValue(ctx, s0);
    if (done) return JS_UNDEFINED;
    (void)JS_SetPropertyUint32(ctx, state, 0, JS_TRUE);
    JSValue tv = JS_GetPropertyUint32(ctx, state, 1);
    uint32_t tid = 0u;
    if (!JS_IsException(tv) && JS_ToUint32(ctx, &tid, tv) == 0 && tid > 0u) {
        jam_qjs_clear_timer(ctx, tid, 0);
    }
    JS_FreeValue(ctx, tv);
    JSValue err = make_abort_err(ctx, sig);
    JSValue rv = JS_Call(ctx, reject, JS_UNDEFINED, 1, &err);
    JS_FreeValue(ctx, err);
    return rv;
}

static JSValue tp_exec(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    if (argc < 2) return JS_UNDEFINED;
    JSValue resolve = argv[0];
    JSValue reject = argv[1];
    uint32_t delay_ms = 0u;
    (void)JS_ToUint32(ctx, &delay_ms, fd[0]);
    JSValue val = fd[1];
    JSValue sig = fd[2];

    JSValue state = JS_NewArray(ctx);
    if (JS_IsException(state)) return JS_EXCEPTION;
    (void)JS_SetPropertyUint32(ctx, state, 0, JS_FALSE);

    JSValue ffd[3] = { state, resolve, val };
    JSValue fire_fn = JS_NewCFunctionData(ctx, tp_on_fire, 0, 0, 3, ffd);
    if (JS_IsException(fire_fn)) { JS_FreeValue(ctx, state); return JS_EXCEPTION; }
    uint32_t tid = 0u;
    if (jam_qjs_arm_timer(ctx, fire_fn, 0, 0, 0, delay_ms, 0, NULL, &tid) != 0) {
        JS_FreeValue(ctx, fire_fn);
        JS_FreeValue(ctx, state);
        return JS_EXCEPTION;
    }
    JS_FreeValue(ctx, fire_fn);
    (void)JS_SetPropertyUint32(ctx, state, 1, JS_NewUint32(ctx, tid));

    if (!JS_IsUndefined(sig)) {
        JSValue afd[3] = { state, reject, sig };
        JSValue ab_fn = JS_NewCFunctionData(ctx, tp_on_abort, 0, 0, 3, afd);
        if (!JS_IsException(ab_fn)) {
            (void)jam_web_abort_signal_add_cb(ctx, sig, ab_fn);
            JS_FreeValue(ctx, ab_fn);
        }
    }
    JS_FreeValue(ctx, state);
    return JS_UNDEFINED;
}

static JSValue tp_parse_opts(JSContext *ctx, JamWebCtx *wc, JSValueConst opts, JSValue *out_sig, JSValue *out_err_promise) {
    *out_sig = JS_UNDEFINED;
    *out_err_promise = JS_UNDEFINED;
    if (JS_IsUndefined(opts)) return JS_UNDEFINED;
    if (!JS_IsObject(opts) || JS_IsFunction(ctx, opts)) {
        JSValue err = jam_node_make_err(ctx, JAM_NODE_ERR_TYPE, "ERR_INVALID_ARG_TYPE",
            "The \"options\" argument must be of type object.");
        *out_err_promise = tp_reject(ctx, wc, err);
        JS_FreeValue(ctx, err);
        return JS_UNDEFINED;
    }
    JSValue sig = JS_GetPropertyStr(ctx, opts, "signal");
    if (JS_IsException(sig)) {
        JSValue exc = JS_GetException(ctx);
        *out_err_promise = tp_reject(ctx, wc, exc);
        JS_FreeValue(ctx, exc);
        return JS_UNDEFINED;
    }
    if (!JS_IsUndefined(sig)) {
        if (!jam_web_is_abort_signal(ctx, sig)) {
            JS_FreeValue(ctx, sig);
            JSValue err = jam_node_make_err(ctx, JAM_NODE_ERR_TYPE, "ERR_INVALID_ARG_TYPE",
                "The \"options.signal\" property must be an instance of AbortSignal.");
            *out_err_promise = tp_reject(ctx, wc, err);
            JS_FreeValue(ctx, err);
            return JS_UNDEFINED;
        }
        if (jam_web_abort_signal_is_aborted(ctx, sig)) {
            JSValue err = make_abort_err(ctx, sig);
            JS_FreeValue(ctx, sig);
            *out_err_promise = tp_reject(ctx, wc, err);
            JS_FreeValue(ctx, err);
            return JS_UNDEFINED;
        }
        *out_sig = sig;
    }
    return JS_UNDEFINED;
}

static JSValue tp_schedule_promise(JSContext *ctx, uint32_t delay_ms, JSValueConst val, JSValueConst opts) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !JS_IsFunction(ctx, wc->promise_ctor)) {
        return JS_ThrowInternalError(ctx, "Promise intrinsic unavailable");
    }
    JSValue sig = JS_UNDEFINED;
    JSValue err_p = JS_UNDEFINED;
    (void)tp_parse_opts(ctx, wc, opts, &sig, &err_p);
    if (!JS_IsUndefined(err_p)) return err_p;

    JSValue fd[3] = { JS_NewUint32(ctx, delay_ms), val, sig };
    JSValue exec = JS_NewCFunctionData(ctx, tp_exec, 2, 0, 3, fd);
    JS_FreeValue(ctx, fd[0]);
    JS_FreeValue(ctx, sig);
    if (JS_IsException(exec)) return JS_EXCEPTION;
    JSValue p = JS_CallConstructor(ctx, wc->promise_ctor, 1, &exec);
    JS_FreeValue(ctx, exec);
    return p;
}

static JSValue tp_set_timeout(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    uint32_t delay_ms = 1u;
    if (argc >= 1 && !JS_IsUndefined(argv[0])) {
        double d = 0.0;
        if (JS_ToFloat64(ctx, &d, argv[0]) == 0 && !isnan(d) && d >= 1.0 && d <= 2147483647.0) {
            delay_ms = (uint32_t)d;
        } else {
            jam_node_clear_pending_exception(ctx);
        }
    }
    JSValueConst val = argc >= 2 ? argv[1] : JS_UNDEFINED;
    JSValueConst opts = argc >= 3 ? argv[2] : JS_UNDEFINED;
    return tp_schedule_promise(ctx, delay_ms, val, opts);
}

static JSValue tp_set_immediate(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JSValueConst val = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JSValueConst opts = argc >= 2 ? argv[1] : JS_UNDEFINED;
    return tp_schedule_promise(ctx, 0u, val, opts);
}

static JSValue tp_set_interval(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    const char *src =
        "(function(delay, value, options, sleepFn) {"
        "  return (async function*() {"
        "    var sig = options && options.signal;"
        "    if (sig && sig.aborted) throw sig.reason;"
        "    for (;;) {"
        "      await sleepFn(delay, value, options);"
        "      yield value;"
        "    }"
        "  })();"
        "})";
    JSValue factory = JS_Eval(ctx, src, strlen(src), "<node:timers/promises>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(factory)) return JS_EXCEPTION;
    JSValue sleep_fn = JS_NewCFunction(ctx, tp_set_timeout, "setTimeout", 3);
    JSValue args[4] = {
        argc >= 1 ? argv[0] : JS_NewInt32(ctx, 1),
        argc >= 2 ? argv[1] : JS_UNDEFINED,
        argc >= 3 ? argv[2] : JS_UNDEFINED,
        sleep_fn,
    };
    JSValue it = JS_Call(ctx, factory, JS_UNDEFINED, 4, args);
    JS_FreeValue(ctx, sleep_fn);
    if (argc < 1) JS_FreeValue(ctx, args[0]);
    JS_FreeValue(ctx, factory);
    return it;
}

static JSValue tp_scheduler_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    (void)new_target; (void)argc; (void)argv;
    return jam_node_throw_err(ctx, JAM_NODE_ERR_TYPE, "ERR_ILLEGAL_CONSTRUCTOR", "Illegal constructor");
}

static bool is_scheduler_this(JSContext *ctx, JSValueConst this_val) {
    if (!JS_IsObject(this_val)) return false;
    JSValue tag = JS_GetPropertyStr(ctx, this_val, "__jamScheduler");
    bool ok = !JS_IsException(tag) && JS_ToBool(ctx, tag) != 0;
    if (JS_IsException(tag)) jam_node_clear_pending_exception(ctx);
    JS_FreeValue(ctx, tag);
    return ok;
}

static JSValue tp_scheduler_yield(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    if (!is_scheduler_this(ctx, this_val)) {
        return jam_node_throw_err(ctx, JAM_NODE_ERR_TYPE, "ERR_INVALID_THIS",
            "Value of \"this\" must be of type Scheduler");
    }
    return tp_schedule_promise(ctx, 0u, JS_UNDEFINED, JS_UNDEFINED);
}

static JSValue tp_scheduler_wait(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (!is_scheduler_this(ctx, this_val)) {
        return jam_node_throw_err(ctx, JAM_NODE_ERR_TYPE, "ERR_INVALID_THIS",
            "Value of \"this\" must be of type Scheduler");
    }
    uint32_t delay_ms = 0u;
    if (argc >= 1 && !JS_IsUndefined(argv[0])) {
        double d = 0.0;
        if (JS_ToFloat64(ctx, &d, argv[0]) == 0 && !isnan(d) && d > 0.0 && d <= 2147483647.0) {
            delay_ms = (uint32_t)d;
        } else {
            jam_node_clear_pending_exception(ctx);
        }
    }
    JSValueConst opts = argc >= 2 ? argv[1] : JS_UNDEFINED;
    return tp_schedule_promise(ctx, delay_ms, JS_UNDEFINED, opts);
}

static JSValue build_timers_promises_obj(JSContext *ctx) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (wc && !JS_IsUndefined(wc->timers_promises_obj)) {
        return JS_DupValue(ctx, wc->timers_promises_obj);
    }
    JSValue obj = JS_NewObject(ctx);
    if (JS_IsException(obj)) return JS_EXCEPTION;
    static const JSCFunctionListEntry kSchedProto[] = {
        JS_CFUNC_DEF("wait", 2, tp_scheduler_wait),
        JS_CFUNC_DEF("yield", 0, tp_scheduler_yield),
    };
    JSValue sched_ctor = jam_web_build_class_ctor(
        ctx, "Scheduler", 0, tp_scheduler_ctor, JS_UNDEFINED, JS_UNDEFINED,
        kSchedProto, sizeof(kSchedProto) / sizeof(kSchedProto[0]), NULL, 0
    );
    if (!JS_IsException(sched_ctor)) {
        JSValue sproto = JS_GetPropertyStr(ctx, sched_ctor, "prototype");
        JSValue sched = JS_IsObject(sproto) ? JS_NewObjectProto(ctx, sproto) : JS_NewObject(ctx);
        JS_FreeValue(ctx, sproto);
        JS_FreeValue(ctx, sched_ctor);
        if (!JS_IsException(sched)) {
            (void)JS_DefinePropertyValueStr(ctx, sched, "__jamScheduler", JS_TRUE, 0);
            (void)JS_DefinePropertyValueStr(ctx, obj, "scheduler", sched, JS_PROP_C_W_E);
        }
    } else {
        jam_node_clear_pending_exception(ctx);
    }
    (void)JS_DefinePropertyValueStr(ctx, obj, "setTimeout", JS_NewCFunction(ctx, tp_set_timeout, "setTimeout", 3), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "setImmediate", JS_NewCFunction(ctx, tp_set_immediate, "setImmediate", 2), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "setInterval", JS_NewCFunction(ctx, tp_set_interval, "setInterval", 3), JS_PROP_C_W_E);
    if (wc) wc->timers_promises_obj = JS_DupValue(ctx, obj);
    return obj;
}

int jam_node_init_timers_promises_module(JSContext *ctx, JSModuleDef *m) {
    JSValue obj = build_timers_promises_obj(ctx);
    if (JS_IsException(obj)) return -1;
    int rc = 0;
    if (jam_node_set_export_checked(ctx, m, "default", JS_DupValue(ctx, obj)) < 0 ||
        jam_node_set_export_checked(ctx, m, "setTimeout", JS_GetPropertyStr(ctx, obj, "setTimeout")) < 0 ||
        jam_node_set_export_checked(ctx, m, "setImmediate", JS_GetPropertyStr(ctx, obj, "setImmediate")) < 0 ||
        jam_node_set_export_checked(ctx, m, "setInterval", JS_GetPropertyStr(ctx, obj, "setInterval")) < 0 ||
        jam_node_set_export_checked(ctx, m, "scheduler", JS_GetPropertyStr(ctx, obj, "scheduler")) < 0) {
        rc = -1;
    }
    JS_FreeValue(ctx, obj);
    return rc;
}

int jam_node_init_timers_module(JSContext *ctx, JSModuleDef *m) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    JSValue ns = JS_NewObject(ctx);
    JSValue promises = build_timers_promises_obj(ctx);
    JSValue st = JS_NewCFunction(ctx, node_set_timeout, "setTimeout", 2);
    JSValue ct = JS_NewCFunction(ctx, node_clear_timeout, "clearTimeout", 1);
    JSValue si = JS_NewCFunction(ctx, node_set_interval, "setInterval", 2);
    JSValue ci = JS_NewCFunction(ctx, node_clear_timeout, "clearInterval", 1);
    JSValue simm = JS_NewCFunction(ctx, jam_node_fn_set_immediate, "setImmediate", 1);
    JSValue cimm = JS_NewCFunction(ctx, jam_node_fn_clear_immediate, "clearImmediate", 1);

    if (wc && !JS_IsUndefined(wc->sym_promisify_custom)) {
        JSAtom pc = JS_ValueToAtom(ctx, wc->sym_promisify_custom);
        if (pc != JS_ATOM_NULL) {
            (void)JS_DefinePropertyValue(ctx, st, pc, JS_NewCFunction(ctx, tp_set_timeout, "setTimeout", 2), JS_PROP_CONFIGURABLE);
            (void)JS_DefinePropertyValue(ctx, simm, pc, JS_NewCFunction(ctx, tp_set_immediate, "setImmediate", 1), JS_PROP_CONFIGURABLE);
            JS_FreeAtom(ctx, pc);
        }
    }

    (void)JS_DefinePropertyValueStr(ctx, ns, "setTimeout", JS_DupValue(ctx, st), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ns, "clearTimeout", JS_DupValue(ctx, ct), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ns, "setInterval", JS_DupValue(ctx, si), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ns, "clearInterval", JS_DupValue(ctx, ci), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ns, "setImmediate", JS_DupValue(ctx, simm), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ns, "clearImmediate", JS_DupValue(ctx, cimm), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ns, "promises", JS_DupValue(ctx, promises), JS_PROP_C_W_E);

    int rc = 0;
    if (jam_node_set_export_checked(ctx, m, "default", ns) < 0 ||
        jam_node_set_export_checked(ctx, m, "setTimeout", st) < 0 ||
        jam_node_set_export_checked(ctx, m, "clearTimeout", ct) < 0 ||
        jam_node_set_export_checked(ctx, m, "setInterval", si) < 0 ||
        jam_node_set_export_checked(ctx, m, "clearInterval", ci) < 0 ||
        jam_node_set_export_checked(ctx, m, "setImmediate", simm) < 0 ||
        jam_node_set_export_checked(ctx, m, "clearImmediate", cimm) < 0 ||
        jam_node_set_export_checked(ctx, m, "promises", promises) < 0) {
        rc = -1;
    }
    return rc;
}
