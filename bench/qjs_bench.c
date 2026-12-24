#include "quickjs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint64_t now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static const char *COMPUTE_SRC =
    "function computeSum(n) {\n"
    "  let sum = 0;\n"
    "  let i = 1;\n"
    "  while (i <= n) { sum += i; i += 1; }\n"
    "  return sum;\n"
    "}\n"
    "function bonus(x) { return x * 2 + 1; }\n"
    "globalThis.handle = function(url) {\n"
    "  const s = computeSum(1000);\n"
    "  const b = bonus(s);\n"
    "  return '{\"url\":\"' + url + '\",\"sum\":' + s + ',\"bonus\":' + b + '}';\n"
    "};\n";

int main(int argc, char **argv) {
    int n = argc > 1 ? atoi(argv[1]) : 10000;
    uint64_t t0 = now_ns();
    JSRuntime *rt = JS_NewRuntime();
    JSContext *ctx = JS_NewContext(rt);
    JSValue mod = JS_Eval(ctx, COMPUTE_SRC, strlen(COMPUTE_SRC), "compute.js", JS_EVAL_TYPE_GLOBAL);
    JS_FreeValue(ctx, mod);
    JSValue global = JS_GetGlobalObject(ctx);
    JSValue fn = JS_GetPropertyStr(ctx, global, "handle");
    JSValue arg = JS_NewString(ctx, "/compute");
    JSValue first = JS_Call(ctx, fn, JS_UNDEFINED, 1, &arg);
    const char *first_s = JS_ToCString(ctx, first);
    uint64_t t_cold = now_ns();

    uint64_t b0 = now_ns();
    for (int i = 0; i < n; i++) {
        JSValue r = JS_Call(ctx, fn, JS_UNDEFINED, 1, &arg);
        const char *s = JS_ToCString(ctx, r);
        JS_FreeCString(ctx, s);
        JS_FreeValue(ctx, r);
    }
    uint64_t b1 = now_ns();
    JSMemoryUsage mem;
    JS_ComputeMemoryUsage(rt, &mem);

    double cold_ms = (double)(t_cold - t0) / 1e6;
    double batch_ms = (double)(b1 - b0) / 1e6;
    double rps = batch_ms > 0.0 ? ((double)n / (batch_ms / 1000.0)) : 0.0;
    printf("qjs-ng cold=%.3fms batch=%.3fms rps=%.1f mem=%lluB body=%s\n",
           cold_ms, batch_ms, rps, (unsigned long long)mem.memory_used_size,
           first_s ? first_s : "");

    JS_FreeCString(ctx, first_s);
    JS_FreeValue(ctx, first);
    JS_FreeValue(ctx, arg);
    JS_FreeValue(ctx, fn);
    JS_FreeValue(ctx, global);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    return 0;
}
