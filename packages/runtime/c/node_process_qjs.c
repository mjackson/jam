#include "node_qjs_internal.h"

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* ---- node:process & globalThis.process (sandboxed worker subset) ---- */

static const char *jam_node_platform_str(void) {
#if defined(__APPLE__)
    return "darwin";
#elif defined(__linux__)
    return "linux";
#else
    return "unknown";
#endif
}

static const char *jam_node_arch_str(void) {
#if defined(__aarch64__) || defined(_M_ARM64)
    return "arm64";
#elif defined(__x86_64__) || defined(_M_X64)
    return "x64";
#else
    return "unknown";
#endif
}

static bool process_has_listener(JSContext *ctx, JSValueConst proc, const char *event_name) {
    JSValue lc = JS_GetPropertyStr(ctx, proc, "listenerCount");
    bool has = false;
    if (JS_IsFunction(ctx, lc)) {
        JSValue ev = JS_NewString(ctx, event_name);
        if (!JS_IsException(ev)) {
            JSValue r = JS_Call(ctx, lc, proc, 1, &ev);
            if (!JS_IsException(r)) {
                int64_t n = 0;
                if (JS_ToInt64(ctx, &n, r) == 0 && n > 0) has = true;
                else jam_node_clear_pending_exception(ctx);
                JS_FreeValue(ctx, r);
            } else {
                jam_node_clear_pending_exception(ctx);
            }
            JS_FreeValue(ctx, ev);
        }
    } else {
        jam_node_clear_pending_exception(ctx);
    }
    JS_FreeValue(ctx, lc);
    return has;
}

bool jam_node_process_dispatch_uncaught(JSContext *ctx, JSValueConst err) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) return false;

    if (JS_IsFunction(ctx, wc->uncaught_exc_cb)) {
        JSValue cb = JS_DupValue(ctx, wc->uncaught_exc_cb);
        JSValue arg = JS_DupValue(ctx, err);
        JSValue r = JS_Call(ctx, cb, JS_UNDEFINED, 1, &arg);
        JS_FreeValue(ctx, arg);
        JS_FreeValue(ctx, cb);
        if (JS_IsException(r)) {
            JSValue exc = JS_GetException(ctx);
            (void)jam_web_report_error_val(ctx, exc);
            JS_FreeValue(ctx, exc);
        } else {
            JS_FreeValue(ctx, r);
        }
        return true;
    }

    JSValue proc = wc->globals[GID_PROCESS];
    if (JS_IsObject(proc) && process_has_listener(ctx, proc, "uncaughtException")) {
        JSValue emit_fn = JS_GetPropertyStr(ctx, proc, "emit");
        if (JS_IsFunction(ctx, emit_fn)) {
            JSValue ev = JS_NewString(ctx, "uncaughtException");
            JSValue origin = JS_NewString(ctx, "uncaughtException");
            JSValue args[3] = { ev, err, origin };
            JSValue r = JS_Call(ctx, emit_fn, proc, 3, args);
            JS_FreeValue(ctx, ev);
            JS_FreeValue(ctx, origin);
            JS_FreeValue(ctx, emit_fn);
            if (JS_IsException(r)) {
                JSValue exc = JS_GetException(ctx);
                (void)jam_web_report_error_val(ctx, exc);
                JS_FreeValue(ctx, exc);
            } else {
                JS_FreeValue(ctx, r);
            }
            return true;
        }
        JS_FreeValue(ctx, emit_fn);
    }
    return false;
}

static JSValue process_drain_next_tick_job(JSContext *ctx, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) return JS_UNDEFINED;

    size_t idx = 0;
    for (;;) {
        if (!JS_IsObject(wc->next_tick_queue)) break;
        JSValue len_v = JS_GetPropertyStr(ctx, wc->next_tick_queue, "length");
        uint32_t qlen = 0;
        if (JS_IsException(len_v) || JS_ToUint32(ctx, &qlen, len_v) != 0) {
            jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, len_v);
            break;
        }
        JS_FreeValue(ctx, len_v);
        if (idx >= (size_t)qlen) break;

        JSValue item = JS_GetPropertyUint32(ctx, wc->next_tick_queue, (uint32_t)idx);
        /* Clear slot immediately so callbacks and args are eligible for GC during drain. */
        if (JS_SetPropertyUint32(ctx, wc->next_tick_queue, (uint32_t)idx, JS_UNDEFINED) < 0) {
            jam_node_clear_pending_exception(ctx);
        }
        idx++;
        if (JS_IsException(item) || !JS_IsObject(item)) {
            jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, item);
            continue;
        }

        JSValue cb = JS_GetPropertyUint32(ctx, item, 0);
        JSValue args_arr = JS_GetPropertyUint32(ctx, item, 1);
        JS_FreeValue(ctx, item);

        if (JS_IsFunction(ctx, cb)) {
            uint32_t alen = 0;
            if (JS_IsObject(args_arr)) {
                JSValue alv = JS_GetPropertyStr(ctx, args_arr, "length");
                if (JS_IsException(alv) || JS_ToUint32(ctx, &alen, alv) != 0) {
                    jam_node_clear_pending_exception(ctx);
                    alen = 0;
                }
                JS_FreeValue(ctx, alv);
            }
            JSValue stack_args[8];
            JSValue *call_args = stack_args;
            if (alen > 8u) {
                call_args = (JSValue *)js_malloc(ctx, (size_t)alen * sizeof(JSValue));
                if (!call_args) {
                    alen = 0;
                    call_args = stack_args;
                }
            }
            for (uint32_t i = 0; i < alen; i++) {
                JSValue av = JS_GetPropertyUint32(ctx, args_arr, i);
                if (JS_IsException(av)) { jam_node_clear_pending_exception(ctx); av = JS_UNDEFINED; }
                call_args[i] = av;
            }
            JSValue rv = JS_Call(ctx, cb, JS_UNDEFINED, (int)alen, call_args);
            for (uint32_t i = 0; i < alen; i++) JS_FreeValue(ctx, call_args[i]);
            if (call_args != stack_args) js_free(ctx, call_args);

            if (JS_IsException(rv)) {
                JSValue exc = JS_GetException(ctx);
                if (!jam_node_process_dispatch_uncaught(ctx, exc)) {
                    (void)jam_web_report_error_val(ctx, exc);
                }
                JS_FreeValue(ctx, exc);
            } else {
                JS_FreeValue(ctx, rv);
            }
        }
        JS_FreeValue(ctx, args_arr);
        JS_FreeValue(ctx, cb);
    }

    if (JS_IsObject(wc->next_tick_queue)) {
        if (JS_SetPropertyStr(ctx, wc->next_tick_queue, "length", JS_NewUint32(ctx, 0)) < 0) {
            jam_node_clear_pending_exception(ctx);
        }
    }
    wc->next_tick_scheduled = 0u;
    return JS_UNDEFINED;
}

static int process_enqueue_tick(JSContext *ctx, JSValueConst cb, int argc, JSValueConst *argv) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) {
        JS_ThrowInternalError(ctx, "web context missing");
        return -1;
    }
    if (!JS_IsObject(wc->next_tick_queue)) {
        wc->next_tick_queue = JS_NewArray(ctx);
        if (JS_IsException(wc->next_tick_queue)) {
            wc->next_tick_queue = JS_UNDEFINED;
            return -1;
        }
    }
    JSValue args_arr = JS_NewArray(ctx);
    if (JS_IsException(args_arr)) return -1;
    for (int i = 0; i < argc; i++) {
        if (JS_SetPropertyUint32(ctx, args_arr, (uint32_t)i, JS_DupValue(ctx, argv[i])) < 0) {
            JS_FreeValue(ctx, args_arr);
            return -1;
        }
    }
    JSValue pair = JS_NewArray(ctx);
    if (JS_IsException(pair)) {
        JS_FreeValue(ctx, args_arr);
        return -1;
    }
    if (JS_SetPropertyUint32(ctx, pair, 0, JS_DupValue(ctx, cb)) < 0 ||
        JS_SetPropertyUint32(ctx, pair, 1, args_arr) < 0) {
        JS_FreeValue(ctx, pair);
        return -1;
    }

    JSValue len_v = JS_GetPropertyStr(ctx, wc->next_tick_queue, "length");
    uint32_t qlen = 0;
    if (JS_IsException(len_v) || JS_ToUint32(ctx, &qlen, len_v) != 0) {
        JS_FreeValue(ctx, len_v);
        JS_FreeValue(ctx, pair);
        return -1;
    }
    JS_FreeValue(ctx, len_v);
    if (JS_SetPropertyUint32(ctx, wc->next_tick_queue, qlen, pair) < 0) {
        return -1;
    }
    if (!wc->next_tick_scheduled) {
        if (JS_EnqueueJob(ctx, process_drain_next_tick_job, 0, NULL) < 0) {
            return -1;
        }
        wc->next_tick_scheduled = 1u;
    }
    return 0;
}

static JSValue process_next_tick(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
        return jam_node_throw_invalid_arg_type(
            ctx, "callback", "of type function", argc >= 1 ? argv[0] : JS_UNDEFINED
        );
    }
    if (process_enqueue_tick(ctx, argv[0], argc - 1, argv + 1) < 0) {
        return JS_EXCEPTION;
    }
    return JS_UNDEFINED;
}

static JSValue process_emit_warning_tick(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv
) {
    (void)this_val;
    if (argc < 1) return JS_UNDEFINED;
    JSValue proc = jam_web_get_cached_global(ctx, GID_PROCESS);
    if (JS_IsException(proc) || !JS_IsObject(proc)) {
        jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, proc);
        return JS_UNDEFINED;
    }
    JSValue emit_fn = JS_GetPropertyStr(ctx, proc, "emit");
    if (JS_IsFunction(ctx, emit_fn)) {
        JSValue ev = JS_NewString(ctx, "warning");
        if (!JS_IsException(ev)) {
            JSValue args[2] = { ev, argv[0] };
            JSValue r = JS_Call(ctx, emit_fn, proc, 2, args);
            if (JS_IsException(r)) {
                JSValue exc = JS_GetException(ctx);
                if (!jam_node_process_dispatch_uncaught(ctx, exc)) {
                    (void)jam_web_report_error_val(ctx, exc);
                }
                JS_FreeValue(ctx, exc);
            } else {
                JS_FreeValue(ctx, r);
            }
            JS_FreeValue(ctx, ev);
        }
    }
    JS_FreeValue(ctx, emit_fn);
    JS_FreeValue(ctx, proc);
    return JS_UNDEFINED;
}

void jam_node_process_emit_warning(JSContext *ctx, JSValueConst warning_err) {
    JSValue tick_fn = JS_NewCFunction(ctx, process_emit_warning_tick, "", 1);
    if (JS_IsException(tick_fn)) {
        jam_node_clear_pending_exception(ctx);
        return;
    }
    JSValue arg = warning_err;
    if (process_enqueue_tick(ctx, tick_fn, 1, &arg) < 0) {
        jam_node_clear_pending_exception(ctx);
    }
    JS_FreeValue(ctx, tick_fn);
}

static JSValue process_emit_warning(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) {
        return jam_node_throw_invalid_arg_type(ctx, "warning", "of type string or an instance of Error", JS_UNDEFINED);
    }
    JSValue warn = JS_UNDEFINED;
    if (JS_IsString(argv[0])) {
        const char *type_s = "Warning";
        JSValue code_v = JS_UNDEFINED;
        JSValue detail_v = JS_UNDEFINED;
        JSValue type_sv = JS_UNDEFINED;
        if (argc >= 2 && !JS_IsUndefined(argv[1])) {
            if (JS_IsFunction(ctx, argv[1])) {
                /* emitWarning(msg, ctor) or emitWarning(msg, type, ctor) */
            } else if (JS_IsObject(argv[1]) && !JS_IsArray(argv[1])) {
                JSValue tv = JS_GetPropertyStr(ctx, argv[1], "type");
                if (!JS_IsException(tv) && !JS_IsUndefined(tv)) {
                    if (!JS_IsString(tv)) {
                        JS_FreeValue(ctx, tv);
                        return jam_node_throw_invalid_arg_type(ctx, "options.type", "of type string", tv);
                    }
                    type_sv = tv;
                } else if (JS_IsException(tv)) {
                    return JS_EXCEPTION;
                } else {
                    JS_FreeValue(ctx, tv);
                }
                code_v = JS_GetPropertyStr(ctx, argv[1], "code");
                if (JS_IsException(code_v)) { JS_FreeValue(ctx, type_sv); return JS_EXCEPTION; }
                JSValue dv = JS_GetPropertyStr(ctx, argv[1], "detail");
                if (JS_IsException(dv)) { JS_FreeValue(ctx, code_v); JS_FreeValue(ctx, type_sv); return JS_EXCEPTION; }
                if (JS_IsString(dv)) detail_v = dv;
                else JS_FreeValue(ctx, dv);
            } else if (JS_IsString(argv[1])) {
                type_sv = JS_DupValue(ctx, argv[1]);
                if (argc >= 3 && !JS_IsUndefined(argv[2]) && !JS_IsFunction(ctx, argv[2])) {
                    if (!JS_IsString(argv[2])) {
                        JS_FreeValue(ctx, type_sv);
                        return jam_node_throw_invalid_arg_type(ctx, "code", "of type string", argv[2]);
                    }
                    code_v = JS_DupValue(ctx, argv[2]);
                }
            } else {
                return jam_node_throw_invalid_arg_type(ctx, "type", "of type string", argv[1]);
            }
        }
        JamWebCtx *wc = jam_web_get_ctx(ctx);
        JSValue msg_v = JS_DupValue(ctx, argv[0]);
        if (wc && JS_IsFunction(ctx, wc->err_ctors[0])) {
            warn = JS_CallConstructor(ctx, wc->err_ctors[0], 1, &msg_v);
        } else {
            warn = JS_NewError(ctx);
            if (!JS_IsException(warn)) {
                (void)JS_DefinePropertyValueStr(ctx, warn, "message", JS_DupValue(ctx, msg_v), JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
            }
        }
        JS_FreeValue(ctx, msg_v);
        if (JS_IsException(warn)) {
            JS_FreeValue(ctx, type_sv);
            JS_FreeValue(ctx, code_v);
            JS_FreeValue(ctx, detail_v);
            return JS_EXCEPTION;
        }
        if (!JS_IsUndefined(type_sv)) {
            (void)JS_DefinePropertyValueStr(ctx, warn, "name", type_sv, JS_PROP_C_W_E);
        } else {
            (void)JS_DefinePropertyValueStr(ctx, warn, "name", JS_NewString(ctx, type_s), JS_PROP_C_W_E);
        }
        if (!JS_IsUndefined(code_v)) {
            (void)JS_DefinePropertyValueStr(ctx, warn, "code", code_v, JS_PROP_C_W_E);
        }
        if (!JS_IsUndefined(detail_v)) {
            (void)JS_DefinePropertyValueStr(ctx, warn, "detail", detail_v, JS_PROP_C_W_E);
        }
    } else if (JS_IsObject(argv[0]) && JS_IsError(argv[0])) {
        warn = JS_DupValue(ctx, argv[0]);
    } else {
        return jam_node_throw_invalid_arg_type(ctx, "warning", "of type string or an instance of Error", argv[0]);
    }

    jam_node_process_emit_warning(ctx, warn);
    JS_FreeValue(ctx, warn);
    return JS_UNDEFINED;
}

static JSValue process_cwd(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    return JS_NewString(ctx, "/");
}

static JSValue process_uptime(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    return JS_NewFloat64(ctx, jam_web_perf_now_ms(ctx) / 1000.0);
}

static uint64_t process_mono_ns(void) {
    const JamHostApi *api = jam_host_api_default();
    if (!api || !api->clock_monotonic_ns) return 0u;
    return api->clock_monotonic_ns();
}

static JSValue process_hrtime(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    uint64_t now_ns = process_mono_ns();
    uint64_t sec = now_ns / 1000000000ull;
    uint64_t nsec = now_ns % 1000000000ull;
    if (argc >= 1 && !JS_IsUndefined(argv[0])) {
        if (!JS_IsArray(argv[0])) {
            return jam_node_throw_invalid_arg_type(ctx, "time", "an instance of Array", argv[0]);
        }
        JSValue s0 = JS_GetPropertyUint32(ctx, argv[0], 0);
        JSValue s1 = JS_GetPropertyUint32(ctx, argv[0], 1);
        double ds = 0.0, dn = 0.0;
        if (JS_IsException(s0) || JS_IsException(s1) ||
            JS_ToFloat64(ctx, &ds, s0) != 0 || JS_ToFloat64(ctx, &dn, s1) != 0) {
            JS_FreeValue(ctx, s0); JS_FreeValue(ctx, s1);
            return JS_EXCEPTION;
        }
        JS_FreeValue(ctx, s0);
        JS_FreeValue(ctx, s1);
        int64_t diff_sec = (int64_t)sec - (int64_t)ds;
        int64_t diff_nsec = (int64_t)nsec - (int64_t)dn;
        if (diff_nsec < 0) {
            diff_sec -= 1;
            diff_nsec += 1000000000ll;
        }
        JSValue arr = JS_NewArray(ctx);
        if (JS_IsException(arr)) return JS_EXCEPTION;
        (void)JS_SetPropertyUint32(ctx, arr, 0, JS_NewInt64(ctx, diff_sec));
        (void)JS_SetPropertyUint32(ctx, arr, 1, JS_NewInt64(ctx, diff_nsec));
        return arr;
    }
    JSValue arr = JS_NewArray(ctx);
    if (JS_IsException(arr)) return JS_EXCEPTION;
    (void)JS_SetPropertyUint32(ctx, arr, 0, JS_NewInt64(ctx, (int64_t)sec));
    (void)JS_SetPropertyUint32(ctx, arr, 1, JS_NewInt64(ctx, (int64_t)nsec));
    return arr;
}

static JSValue process_hrtime_bigint(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    return JS_NewBigUint64(ctx, process_mono_ns());
}

static JSValue process_exit_code_get(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !wc->process_has_exit_code) return JS_UNDEFINED;
    return JS_NewInt32(ctx, wc->process_exit_code);
}

static JSValue process_exit_code_set(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) return JS_ThrowInternalError(ctx, "web context missing");
    if (argc < 1 || JS_IsUndefined(argv[0]) || JS_IsNull(argv[0])) {
        wc->process_has_exit_code = 0u;
        wc->process_exit_code = 0;
        return JS_UNDEFINED;
    }
    if (JS_IsString(argv[0])) {
        const char *cs = JS_ToCString(ctx, argv[0]);
        if (!cs) return JS_EXCEPTION;
        char *end = NULL;
        long long v = 0;
        bool ok = (cs[0] != '\0');
        if (ok) {
            for (const char *p = cs; *p; p++) {
                if (!((*p >= '0' && *p <= '9') || (p == cs && (*p == '-' || *p == '+')))) {
                    ok = false; break;
                }
            }
        }
        if (ok) {
            double d = 0.0;
            if (JS_ToFloat64(ctx, &d, argv[0]) != 0 || !isfinite(d) || floor(d) != d) ok = false;
            else v = (long long)d;
        }
        (void)end;
        JS_FreeCString(ctx, cs);
        if (!ok) {
            return jam_node_throw_invalid_arg_type(ctx, "code", "of type number", argv[0]);
        }
        wc->process_exit_code = (int32_t)v;
        wc->process_has_exit_code = 1u;
        return JS_UNDEFINED;
    }
    if (!JS_IsNumber(argv[0])) {
        return jam_node_throw_invalid_arg_type(ctx, "code", "of type number", argv[0]);
    }
    double d = 0.0;
    if (JS_ToFloat64(ctx, &d, argv[0]) != 0) return JS_EXCEPTION;
    if (!isfinite(d) || floor(d) != d) {
        return jam_node_throw_err(ctx, JAM_NODE_ERR_RANGE, "ERR_OUT_OF_RANGE",
            "The value of \"code\" is out of range. It must be an integer.");
    }
    wc->process_exit_code = (int32_t)d;
    wc->process_has_exit_code = 1u;
    return JS_UNDEFINED;
}

static JSValue process_set_uncaught_cb(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) return JS_ThrowInternalError(ctx, "web context missing");
    if (argc >= 1 && !JS_IsNull(argv[0]) && !JS_IsFunction(ctx, argv[0])) {
        return jam_node_throw_invalid_arg_type(ctx, "fn", "of type function or null", argv[0]);
    }
    if (argc >= 1 && JS_IsFunction(ctx, argv[0])) {
        if (!JS_IsUndefined(wc->uncaught_exc_cb)) {
            return jam_node_throw_err(ctx, JAM_NODE_ERR_ERROR, "ERR_UNCAUGHT_EXCEPTION_CAPTURE_ALREADY_SET",
                "`process.setupUncaughtExceptionCapture()` was called while a capture callback was already active");
        }
        JS_FreeValue(ctx, wc->uncaught_exc_cb);
        wc->uncaught_exc_cb = JS_DupValue(ctx, argv[0]);
    } else {
        JS_FreeValue(ctx, wc->uncaught_exc_cb);
        wc->uncaught_exc_cb = JS_UNDEFINED;
    }
    return JS_UNDEFINED;
}

static JSValue process_has_uncaught_cb(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    return JS_NewBool(ctx, wc && JS_IsFunction(ctx, wc->uncaught_exc_cb));
}

JSValue jam_web_build_process(JSContext *ctx, JamWebCtx *wc) {
    JSValue ee_ctor = jam_node_get_ee_ctor(ctx);
    if (JS_IsException(ee_ctor)) return JS_EXCEPTION;
    JSValue ee_proto = JS_GetPropertyStr(ctx, ee_ctor, "prototype");
    if (JS_IsException(ee_proto)) {
        JS_FreeValue(ctx, ee_ctor);
        return JS_EXCEPTION;
    }
    const char *pctor_src = "(function(ep){function process(){}process.prototype=Object.create(ep);Object.defineProperty(process.prototype,'constructor',{value:process,writable:true,enumerable:false,configurable:true});return process;})";
    JSValue pf = JS_Eval(ctx, pctor_src, strlen(pctor_src), "<node:process>", JS_EVAL_TYPE_GLOBAL);
    JSValue proc_ctor = JS_IsFunction(ctx, pf) ? JS_Call(ctx, pf, JS_UNDEFINED, 1, &ee_proto) : JS_UNDEFINED;
    JS_FreeValue(ctx, pf);
    JSValue proc_proto = JS_IsFunction(ctx, proc_ctor) ? JS_GetPropertyStr(ctx, proc_ctor, "prototype") : JS_DupValue(ctx, ee_proto);
    JS_FreeValue(ctx, ee_proto);
    JSValue proc = JS_NewObjectProto(ctx, proc_proto);
    JS_FreeValue(ctx, proc_proto);
    JS_FreeValue(ctx, proc_ctor);
    if (JS_IsException(proc)) {
        JS_FreeValue(ctx, ee_ctor);
        return JS_EXCEPTION;
    }
    if (jam_node_ee_init_obj(ctx, proc) < 0) {
        JS_FreeValue(ctx, proc);
        JS_FreeValue(ctx, ee_ctor);
        return JS_EXCEPTION;
    }
    JS_FreeValue(ctx, ee_ctor);

    if (wc && !JS_IsUndefined(wc->sym_tag)) {
        JSAtom tag_at = JS_ValueToAtom(ctx, wc->sym_tag);
        if (tag_at != JS_ATOM_NULL) {
            (void)JS_DefinePropertyValue(ctx, proc, tag_at, JS_NewString(ctx, "process"), JS_PROP_CONFIGURABLE);
            JS_FreeAtom(ctx, tag_at);
        }
    }

    (void)JS_DefinePropertyValueStr(ctx, proc, "env", JS_NewObject(ctx), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, proc, "version", JS_NewString(ctx, "v26.15.1"), JS_PROP_C_W_E);
    JSValue vers = JS_NewObject(ctx);
    if (!JS_IsException(vers)) {
        (void)JS_DefinePropertyValueStr(ctx, vers, "node", JS_NewString(ctx, "26.15.1"), JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, vers, "jam", JS_NewString(ctx, "0.11.1"), JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, proc, "versions", vers, JS_PROP_C_W_E);
    }
    (void)JS_DefinePropertyValueStr(ctx, proc, "platform", JS_NewString(ctx, jam_node_platform_str()), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, proc, "arch", JS_NewString(ctx, jam_node_arch_str()), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, proc, "argv", JS_NewArray(ctx), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, proc, "argv0", JS_NewString(ctx, "jam"), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, proc, "execArgv", JS_NewArray(ctx), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, proc, "execPath", JS_NewString(ctx, "/jam"), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, proc, "pid", JS_NewInt32(ctx, 1), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, proc, "ppid", JS_NewInt32(ctx, 0), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, proc, "title", JS_NewString(ctx, "jam"), JS_PROP_C_W_E);
    JSValue feats = JS_NewObject(ctx);
    if (!JS_IsException(feats)) {
        (void)JS_DefinePropertyValueStr(ctx, feats, "inspector", JS_FALSE, JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, feats, "debug", JS_FALSE, JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, feats, "uv", JS_FALSE, JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, feats, "ipv6", JS_TRUE, JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, feats, "openssl_is_boringssl", JS_FALSE, JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, feats, "dtls", JS_FALSE, JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, feats, "quic", JS_FALSE, JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, feats, "tls_alpn", JS_FALSE, JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, feats, "tls_sni", JS_FALSE, JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, feats, "tls_ocsp", JS_FALSE, JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, feats, "tls", JS_FALSE, JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, feats, "cached_builtins", JS_TRUE, JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, feats, "require_module", JS_TRUE, JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, feats, "typescript", JS_NewString(ctx, "strip"), JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, proc, "features", feats, JS_PROP_C_W_E);
    }
    if (wc && JS_IsFunction(ctx, wc->set_ctor)) {
        JSValue flags_set = JS_CallConstructor(ctx, wc->set_ctor, 0, NULL);
        if (!JS_IsException(flags_set)) {
            (void)JS_DefinePropertyValueStr(ctx, proc, "allowedNodeEnvironmentFlags", flags_set, JS_PROP_C_W_E);
        } else {
            jam_node_clear_pending_exception(ctx);
        }
    }

    JSAtom ec_at = JS_NewAtom(ctx, "exitCode");
    if (ec_at != JS_ATOM_NULL) {
        JSValue g = JS_NewCFunction2(ctx, process_exit_code_get, "get exitCode", 0, JS_CFUNC_generic, 0);
        JSValue s = JS_NewCFunction2(ctx, process_exit_code_set, "set exitCode", 1, JS_CFUNC_generic, 0);
        (void)JS_DefinePropertyGetSet(ctx, proc, ec_at, g, s, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE);
        JS_FreeAtom(ctx, ec_at);
    }

    (void)JS_DefinePropertyValueStr(ctx, proc, "cwd", JS_NewCFunction(ctx, process_cwd, "cwd", 0), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, proc, "uptime", JS_NewCFunction(ctx, process_uptime, "uptime", 0), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, proc, "nextTick", JS_NewCFunction(ctx, process_next_tick, "nextTick", 1), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, proc, "emitWarning", JS_NewCFunction(ctx, process_emit_warning, "emitWarning", 1), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, proc, "setUncaughtExceptionCaptureCallback",
        JS_NewCFunction(ctx, process_set_uncaught_cb, "setUncaughtExceptionCaptureCallback", 1), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, proc, "hasUncaughtExceptionCaptureCallback",
        JS_NewCFunction(ctx, process_has_uncaught_cb, "hasUncaughtExceptionCaptureCallback", 0), JS_PROP_C_W_E);

    JSValue hr = JS_NewCFunction(ctx, process_hrtime, "hrtime", 1);
    if (!JS_IsException(hr)) {
        (void)JS_DefinePropertyValueStr(ctx, hr, "bigint",
            JS_NewCFunction(ctx, process_hrtime_bigint, "bigint", 0), JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, proc, "hrtime", hr, JS_PROP_C_W_E);
    }
    return proc;
}

static JSValue bind_method(JSContext *ctx, JSValueConst obj, const char *name) {
    JSValue fn = JS_GetPropertyStr(ctx, obj, name);
    if (JS_IsException(fn)) return JS_EXCEPTION;
    if (!JS_IsFunction(ctx, fn)) return fn;
    JSValue bind = JS_GetPropertyStr(ctx, fn, "bind");
    if (JS_IsFunction(ctx, bind)) {
        JSValue arg = JS_DupValue(ctx, obj);
        JSValue b = JS_Call(ctx, bind, fn, 1, &arg);
        JS_FreeValue(ctx, arg);
        JS_FreeValue(ctx, bind);
        JS_FreeValue(ctx, fn);
        return b;
    }
    JS_FreeValue(ctx, bind);
    return fn;
}

int jam_node_init_process_module(JSContext *ctx, JSModuleDef *m) {
    JSValue proc = jam_web_get_cached_global(ctx, GID_PROCESS);
    if (JS_IsException(proc)) return -1;
    int rc = 0;
    static const char *const kDataExports[] = {
        "env", "version", "versions", "platform", "arch",
        "argv", "argv0", "execArgv", "execPath", "pid", "ppid",
        "title", "exitCode", "features", "allowedNodeEnvironmentFlags",
    };
    static const char *const kBoundExports[] = {
        "cwd", "uptime", "hrtime", "nextTick", "emitWarning",
        "setUncaughtExceptionCaptureCallback", "hasUncaughtExceptionCaptureCallback",
        "on", "once", "off", "emit", "addListener", "removeListener",
        "removeAllListeners", "listeners", "rawListeners", "listenerCount",
        "eventNames", "setMaxListeners", "getMaxListeners",
    };
    if (jam_node_set_export_checked(ctx, m, "default", JS_DupValue(ctx, proc)) < 0) {
        JS_FreeValue(ctx, proc);
        return -1;
    }
    for (size_t i = 0; i < sizeof(kDataExports) / sizeof(kDataExports[0]); i++) {
        if (jam_node_set_export_checked(ctx, m, kDataExports[i], JS_GetPropertyStr(ctx, proc, kDataExports[i])) < 0) {
            rc = -1;
            break;
        }
    }
    for (size_t i = 0; rc == 0 && i < sizeof(kBoundExports) / sizeof(kBoundExports[0]); i++) {
        if (strcmp(kBoundExports[i], "hrtime") == 0) {
            if (jam_node_set_export_checked(ctx, m, "hrtime", JS_GetPropertyStr(ctx, proc, "hrtime")) < 0) {
                rc = -1;
                break;
            }
        } else {
            if (jam_node_set_export_checked(ctx, m, kBoundExports[i], bind_method(ctx, proc, kBoundExports[i])) < 0) {
                rc = -1;
                break;
            }
        }
    }
    JS_FreeValue(ctx, proc);
    return rc;
}
