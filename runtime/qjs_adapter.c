#include "qjs_adapter.h"

#include "quickjs.h"

#include <stdlib.h>
#include <string.h>

struct JamQjsRuntime {
    JSRuntime *rt;
};

struct JamQjsContext {
    JSContext *ctx;
};

JamQjsRuntime *jam_qjs_runtime_new(uint64_t memory_limit_bytes) {
    JSRuntime *rt = JS_NewRuntime();
    if (!rt) {
        return NULL;
    }
    if (memory_limit_bytes > 0) {
        JS_SetMemoryLimit(rt, (size_t)memory_limit_bytes);
    }
    JS_SetMaxStackSize(rt, 512 * 1024);
    JamQjsRuntime *wrap = (JamQjsRuntime *)malloc(sizeof(JamQjsRuntime));
    if (!wrap) {
        JS_FreeRuntime(rt);
        return NULL;
    }
    wrap->rt = rt;
    return wrap;
}

void jam_qjs_runtime_free(JamQjsRuntime *rt) {
    if (!rt) {
        return;
    }
    if (rt->rt) {
        JS_FreeRuntime(rt->rt);
        rt->rt = NULL;
    }
    free(rt);
}

JamQjsContext *jam_qjs_context_new(JamQjsRuntime *rt) {
    if (!rt || !rt->rt) {
        return NULL;
    }
    JSContext *ctx = JS_NewContext(rt->rt);
    if (!ctx) {
        return NULL;
    }
    JamQjsContext *wrap = (JamQjsContext *)malloc(sizeof(JamQjsContext));
    if (!wrap) {
        JS_FreeContext(ctx);
        return NULL;
    }
    wrap->ctx = ctx;
    return wrap;
}

void jam_qjs_context_free(JamQjsContext *ctx) {
    if (!ctx) {
        return;
    }
    if (ctx->ctx) {
        JS_FreeContext(ctx->ctx);
        ctx->ctx = NULL;
    }
    free(ctx);
}

int32_t jam_qjs_eval_f64(
    JamQjsContext *ctx,
    const uint8_t *code,
    size_t code_len,
    double *out_value
) {
    if (!ctx || !ctx->ctx || !code || !out_value) {
        return -1;
    }
    /* QuickJS JS_Eval requires a NUL-terminated buffer of length code_len. */
    char *buf = (char *)malloc(code_len + 1);
    if (!buf) {
        return -2;
    }
    memcpy(buf, code, code_len);
    buf[code_len] = '\0';

    JSValue val = JS_Eval(ctx->ctx, buf, code_len, "<jam>", JS_EVAL_TYPE_GLOBAL);
    free(buf);
    if (JS_IsException(val)) {
        JSValue exc = JS_GetException(ctx->ctx);
        JS_FreeValue(ctx->ctx, exc);
        return -3;
    }
    double num = 0.0;
    int rc = JS_ToFloat64(ctx->ctx, &num, val);
    JS_FreeValue(ctx->ctx, val);
    if (rc != 0) {
        JSValue exc = JS_GetException(ctx->ctx);
        JS_FreeValue(ctx->ctx, exc);
        return -4;
    }
    *out_value = num;
    return 0;
}

int32_t jam_qjs_eval_utf8(
    JamQjsContext *ctx,
    const uint8_t *code,
    size_t code_len,
    uint8_t *out_buf,
    size_t out_cap,
    size_t *out_len
) {
    if (!ctx || !ctx->ctx || !code || !out_buf || !out_len) {
        return -1;
    }
    char *buf = (char *)malloc(code_len + 1);
    if (!buf) {
        return -2;
    }
    memcpy(buf, code, code_len);
    buf[code_len] = '\0';

    JSValue val = JS_Eval(ctx->ctx, buf, code_len, "<jam>", JS_EVAL_TYPE_GLOBAL);
    free(buf);
    if (JS_IsException(val)) {
        JSValue exc = JS_GetException(ctx->ctx);
        JS_FreeValue(ctx->ctx, exc);
        return -3;
    }
    size_t len = 0;
    const char *str = JS_ToCStringLen(ctx->ctx, &len, val);
    JS_FreeValue(ctx->ctx, val);
    if (!str) {
        JSValue exc = JS_GetException(ctx->ctx);
        JS_FreeValue(ctx->ctx, exc);
        return -4;
    }
    *out_len = len;
    if (len > out_cap) {
        JS_FreeCString(ctx->ctx, str);
        return -5;
    }
    memcpy(out_buf, str, len);
    JS_FreeCString(ctx->ctx, str);
    return 0;
}

uint64_t jam_qjs_memory_used(JamQjsRuntime *rt) {
    if (!rt || !rt->rt) {
        return 0;
    }
    JSMemoryUsage stats;
    memset(&stats, 0, sizeof(stats));
    JS_ComputeMemoryUsage(rt->rt, &stats);
    return (uint64_t)stats.memory_used_size;
}

int32_t jam_qjs_smoke_eval_i64(const uint8_t *code, size_t code_len, int64_t *out_value) {
    if (!code || !out_value) {
        return -1;
    }
    JamQjsRuntime *rt = jam_qjs_runtime_new(4u * 1024u * 1024u);
    if (!rt) {
        return -2;
    }
    JamQjsContext *ctx = jam_qjs_context_new(rt);
    if (!ctx) {
        jam_qjs_runtime_free(rt);
        return -3;
    }
    double result = 0.0;
    int32_t rc = jam_qjs_eval_f64(ctx, code, code_len, &result);
    jam_qjs_context_free(ctx);
    jam_qjs_runtime_free(rt);
    if (rc != 0) {
        return rc;
    }
    *out_value = (int64_t)result;
    return 0;
}
