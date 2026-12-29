#include "web_qjs_internal.h"

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* ---- HTML Timers, queueMicrotask, Performance, Date.now & Math.random ---- */

int jam_web_perf_init_runtime(JSRuntime *rt, JamWebClasses *cls) {
    static const JSClassDef kPerf = { .class_name = "Performance" };
    JS_NewClassID(rt, &cls->performance);
    if (JS_NewClass(rt, cls->performance, &kPerf) < 0) {
        return -1;
    }
    return 0;
}

static JSValue schedule_timer_common(JSContext *ctx, int is_interval, int argc, JSValueConst *argv) {
    if (!jam_web_require_args(ctx, argc, 1, is_interval ? "setInterval" : "setTimeout")) {
        return JS_EXCEPTION;
    }
    JSValue handler = JS_UNDEFINED;
    int is_code_str = 0;
    bool owned_handler = false;
    if (JS_IsFunction(ctx, argv[0])) {
        handler = argv[0];
    } else {
        handler = JS_ToString(ctx, argv[0]);
        if (JS_IsException(handler)) return JS_EXCEPTION;
        is_code_str = 1;
        owned_handler = true;
    }

    int32_t delay_i32 = 0;
    if (argc >= 2 && !JS_IsUndefined(argv[1])) {
        if (JS_ToInt32(ctx, &delay_i32, argv[1]) != 0) {
            if (owned_handler) JS_FreeValue(ctx, handler);
            return JS_EXCEPTION;
        }
    }
    uint32_t delay_ms = delay_i32 > 0 ? (uint32_t)delay_i32 : 0u;
    int targc = (!is_code_str && argc > 2) ? (argc - 2) : 0;
    JSValueConst *targv = targc > 0 ? (argv + 2) : NULL;

    uint32_t tid = 0;
    int32_t rc = jam_qjs_arm_timer(ctx, handler, is_code_str, is_interval, 0, delay_ms, targc, targv, &tid);
    if (owned_handler) JS_FreeValue(ctx, handler);
    if (rc != 0) return JS_EXCEPTION;
    return JS_NewUint32(ctx, tid);
}

JSValue jam_web_fn_set_timeout(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    return schedule_timer_common(ctx, 0, argc, argv);
}

JSValue jam_web_fn_set_interval(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    return schedule_timer_common(ctx, 1, argc, argv);
}

static JSValue clear_timer_common(JSContext *ctx, int argc, JSValueConst *argv) {
    if (argc < 1 || JS_IsUndefined(argv[0]) || JS_IsNull(argv[0])) {
        return JS_UNDEFINED;
    }
    if (JS_IsObject(argv[0]) && jam_node_timer_destroy_if_obj(ctx, argv[0])) {
        return JS_UNDEFINED;
    }
    int32_t id = 0;
    if (JS_ToInt32(ctx, &id, argv[0]) != 0) return JS_EXCEPTION;
    if (id > 0) {
        jam_qjs_clear_timer(ctx, (uint32_t)id, 0);
    }
    return JS_UNDEFINED;
}

JSValue jam_web_fn_clear_timeout(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    return clear_timer_common(ctx, argc, argv);
}

JSValue jam_web_fn_clear_interval(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    return clear_timer_common(ctx, argc, argv);
}

static JSValue microtask_job_cb(JSContext *ctx, int argc, JSValueConst *argv) {
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) return JS_UNDEFINED;
    JSValue rv = JS_Call(ctx, argv[0], JS_UNDEFINED, 0, NULL);
    if (JS_IsException(rv)) {
        JSValue exc = JS_GetException(ctx);
        (void)jam_web_report_error_val(ctx, exc);
        JS_FreeValue(ctx, exc);
    } else {
        JS_FreeValue(ctx, rv);
    }
    return JS_UNDEFINED;
}

JSValue jam_web_fn_queue_microtask(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!jam_web_require_args(ctx, argc, 1, "queueMicrotask")) return JS_EXCEPTION;
    if (!JS_IsFunction(ctx, argv[0])) {
        return JS_ThrowTypeError(ctx, "queueMicrotask: argument 1 is not a function");
    }
    JSValue fn = argv[0];
    if (JS_EnqueueJob(ctx, microtask_job_cb, 1, &fn) < 0) {
        return JS_EXCEPTION;
    }
    return JS_UNDEFINED;
}

/* ---- Performance (High Resolution Time Level 3, 100 us Spectre coarsening) ---- */

double jam_web_perf_now_ms(JSContext *ctx) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    const JamHostApi *api = jam_host_api_default();
    if (!wc || !api || !api->clock_monotonic_ns) return 0.0;
    uint64_t now_ns = api->clock_monotonic_ns();
    if (now_ns < wc->perf_origin_mono_ns) return 0.0;
    return (double)(now_ns - wc->perf_origin_mono_ns) / 1000000.0;
}

static bool is_perf_brand(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls || !JS_IsObject(this_val)) return false;
    return JS_GetClassID(this_val) == cls->performance;
}

static JSValue perf_ctor_illegal(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    (void)new_target; (void)argc; (void)argv;
    return JS_ThrowTypeError(ctx, "Illegal constructor");
}

static JSValue perf_now(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    if (!is_perf_brand(ctx, this_val)) return JS_ThrowTypeError(ctx, "Illegal invocation");
    return JS_NewFloat64(ctx, jam_web_perf_now_ms(ctx));
}

static JSValue perf_get_time_origin(JSContext *ctx, JSValueConst this_val) {
    if (!is_perf_brand(ctx, this_val)) return JS_ThrowTypeError(ctx, "Illegal invocation");
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    return JS_NewFloat64(ctx, wc ? wc->perf_time_origin_ms : 0.0);
}

static JSValue perf_to_json(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    if (!is_perf_brand(ctx, this_val)) return JS_ThrowTypeError(ctx, "Illegal invocation");
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    JSValue obj = JS_NewObject(ctx);
    if (JS_IsException(obj)) return JS_EXCEPTION;
    (void)JS_DefinePropertyValueStr(ctx, obj, "timeOrigin",
        JS_NewFloat64(ctx, wc ? wc->perf_time_origin_ms : 0.0), JS_PROP_C_W_E);
    return obj;
}

JSValue jam_web_build_performance_ctor(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    JSValue et_c = jam_web_get_cached_global(ctx, GID_EVENT_TARGET);
    if (JS_IsException(et_c)) return JS_EXCEPTION;
    JSValue et_p = JS_GetPropertyStr(ctx, et_c, "prototype");
    static const JSCFunctionListEntry kPerfProto[] = {
        JS_CFUNC_DEF("now", 0, perf_now),
        JS_CGETSET_DEF2("timeOrigin", perf_get_time_origin, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CFUNC_DEF("toJSON", 0, perf_to_json),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "Performance", JS_PROP_CONFIGURABLE),
    };
    JSValue ctor = jam_web_build_class_ctor(
        ctx, "Performance", 0, perf_ctor_illegal, et_c, et_p,
        kPerfProto, sizeof(kPerfProto) / sizeof(kPerfProto[0]), NULL, 0);
    JS_FreeValue(ctx, et_p);
    JS_FreeValue(ctx, et_c);
    return ctor;
}

JSValue jam_web_build_performance_instance(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls) return JS_ThrowInternalError(ctx, "web context missing");
    JSValue proto = jam_web_get_cached_proto(ctx, GID_PERFORMANCE_CTOR);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    JSValue obj = JS_NewObjectProtoClass(ctx, proto, cls->performance);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) return JS_EXCEPTION;
    if (jam_web_et_register(ctx, obj) != 0) {
        JS_FreeValue(ctx, obj);
        return JS_EXCEPTION;
    }
    return obj;
}

/* ---- JamHostApi-wired Date.now() & lazy CSPRNG-seeded xoshiro256** Math.random() ---- */

static JSValue jam_date_now(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    const JamHostApi *api = jam_host_api_default();
    int64_t ms = (api && api->clock_wall_ms) ? api->clock_wall_ms() : 0;
    return JS_NewInt64(ctx, ms);
}

static inline uint64_t rotl64(uint64_t x, int k) {
    return (x << k) | (x >> (64 - k));
}

static uint64_t xoshiro256ss_next(uint64_t s[4]) {
    uint64_t result = rotl64(s[1] * 5ull, 7) * 9ull;
    uint64_t t = s[1] << 17;
    s[2] ^= s[0];
    s[3] ^= s[1];
    s[1] ^= s[2];
    s[0] ^= s[3];
    s[2] ^= t;
    s[3] = rotl64(s[3], 45);
    return result;
}

static JSValue jam_math_random(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) return JS_NewFloat64(ctx, 0.0);
    if (!wc->prng_seeded) {
        const JamHostApi *api = jam_host_api_default();
        if (api && api->fill_random) {
            (void)api->fill_random((uint8_t *)wc->prng_s, sizeof(wc->prng_s));
        }
        /* Guarantee non-zero state for xoshiro256**. */
        if ((wc->prng_s[0] | wc->prng_s[1] | wc->prng_s[2] | wc->prng_s[3]) == 0ull) {
            wc->prng_s[0] = 0x9E3779B97F4A7C15ull;
            wc->prng_s[1] = 0xBF58476D1CE4E5B9ull;
            wc->prng_s[2] = 0x94D049BB133111EBull;
            wc->prng_s[3] = 0x517CC1B727220A95ull;
        }
        wc->prng_seeded = 1u;
    }
    uint64_t r = xoshiro256ss_next(wc->prng_s);
    double d = (double)(r >> 11) * (1.0 / 9007199254740992.0);
    return JS_NewFloat64(ctx, d);
}

void jam_web_install_clock_and_random(JSContext *ctx, JamWebCtx *wc, JSValueConst global) {
    (void)wc;
    JSValue date_ctor = JS_GetPropertyStr(ctx, global, "Date");
    if (JS_IsFunction(ctx, date_ctor)) {
        (void)JS_DefinePropertyValueStr(ctx, date_ctor, "now",
            JS_NewCFunction(ctx, jam_date_now, "now", 0),
            JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
    }
    JS_FreeValue(ctx, date_ctor);

    JSValue math_obj = JS_GetPropertyStr(ctx, global, "Math");
    if (JS_IsObject(math_obj)) {
        (void)JS_DefinePropertyValueStr(ctx, math_obj, "random",
            JS_NewCFunction(ctx, jam_math_random, "random", 0),
            JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
    }
    JS_FreeValue(ctx, math_obj);
}
