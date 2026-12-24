#include "qjs_adapter.h"

#include "quickjs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct JamQjsRuntime {
    JSRuntime *rt;
};

struct JamQjsContext {
    JSRuntime *rt;
    JSContext *ctx;
    JamRequestCtx *active_req;
    /* Request-scoped handle table: 1-based JamVal indices -> owned JSValues.
     * Released deterministically via jam_qjs_release_request_handles() at the
     * end of every request (including thrown exceptions and deopt slow paths). */
    JSValue *req_handles;
    size_t req_handle_count;
    size_t req_handle_cap;
    /* Registered AOT dual-entrypoint thunks indexed by JS_NewCFunctionMagic magic. */
    JamQjsThunkFn *thunks;
    size_t thunk_count;
    size_t thunk_cap;
};

static uint64_t track_jsval(JamQjsContext *qctx, JSValue v) {
    if (!qctx) {
        return 0;
    }
    if (qctx->req_handle_count == qctx->req_handle_cap) {
        size_t next_cap = qctx->req_handle_cap == 0 ? 64 : qctx->req_handle_cap * 2;
        JSValue *grown = (JSValue *)realloc(qctx->req_handles, next_cap * sizeof(JSValue));
        if (!grown) {
            JS_FreeValue(qctx->ctx, v);
            return 0;
        }
        qctx->req_handles = grown;
        qctx->req_handle_cap = next_cap;
    }
    qctx->req_handles[qctx->req_handle_count++] = v;
    return (uint64_t)qctx->req_handle_count; /* 1-based handle ID */
}

static JSValue lookup_jsval(const JamQjsContext *qctx, uint64_t handle) {
    if (!qctx || handle == 0 || handle > qctx->req_handle_count) {
        return JS_UNDEFINED;
    }
    return qctx->req_handles[handle - 1];
}

void jam_qjs_set_active_req(JamQjsContext *ctx, JamRequestCtx *req) {
    if (ctx) {
        ctx->active_req = req;
    }
}

void jam_qjs_release_request_handles(JamQjsContext *ctx) {
    if (!ctx || !ctx->ctx) {
        return;
    }
    for (size_t i = 0; i < ctx->req_handle_count; i++) {
        JS_FreeValue(ctx->ctx, ctx->req_handles[i]);
    }
    ctx->req_handle_count = 0;
}

uint64_t jam_qjs_active_handle_count(const JamQjsContext *ctx) {
    return ctx ? (uint64_t)ctx->req_handle_count : 0;
}

JamQjsRuntime *jam_qjs_runtime_new(uint64_t memory_limit_bytes) {
    JSRuntime *rt = JS_NewRuntime();
    if (!rt) {
        return NULL;
    }
    if (memory_limit_bytes > 0) {
        JS_SetMemoryLimit(rt, (size_t)memory_limit_bytes);
    }
    JS_SetGCThreshold(rt, 256u * 1024u);
    JS_SetMaxStackSize(rt, 1024 * 1024);
    JamQjsRuntime *wrap = (JamQjsRuntime *)malloc(sizeof(JamQjsRuntime));
    if (!wrap) {
        JS_FreeRuntime(rt);
        return NULL;
    }
    wrap->rt = rt;
    return wrap;
}

void jam_qjs_set_memory_limit(JamQjsRuntime *rt, uint64_t memory_limit_bytes) {
    if (rt && rt->rt && memory_limit_bytes > 0) {
        JS_SetMemoryLimit(rt->rt, (size_t)memory_limit_bytes);
    }
}

void jam_qjs_runtime_free(JamQjsRuntime *rt) {
    if (!rt) {
        return;
    }
    if (rt->rt) {
        /* QuickJS-NG asserts zero GC object / JSValue refcount leaks here. */
        JS_FreeRuntime(rt->rt);
        rt->rt = NULL;
    }
    free(rt);
}

static const char *WORKERS_SHIM_JS =
    "if (typeof globalThis.Response === 'undefined') {\n"
    "  globalThis.Response = class Response {\n"
    "    constructor(body, init) {\n"
    "      this.body = body == null ? '' : String(body);\n"
    "      this.status = (init && typeof init.status === 'number') ? init.status : 200;\n"
    "      this.contentType = (init && init.headers && init.headers['content-type']) || 'application/json; charset=utf-8';\n"
    "    }\n"
    "  };\n"
    "}\n";

static int qjs_interrupt_handler(JSContext *ctx, void *opaque) {
    (void)ctx;
    JamQjsContext *qctx = (JamQjsContext *)opaque;
    if (qctx && qctx->active_req && qctx->active_req->interrupt_flag
        && *qctx->active_req->interrupt_flag != 0) {
        return 1;
    }
    return 0;
}

JamQjsContext *jam_qjs_context_new(JamQjsRuntime *rt) {
    if (!rt || !rt->rt) {
        return NULL;
    }
    JS_UpdateStackTop(rt->rt);
    JSContext *ctx = JS_NewContext(rt->rt);
    if (!ctx) {
        return NULL;
    }
    JamQjsContext *wrap = (JamQjsContext *)calloc(1, sizeof(JamQjsContext));
    if (!wrap) {
        JS_FreeContext(ctx);
        return NULL;
    }
    wrap->rt = rt->rt;
    wrap->ctx = ctx;
    JS_SetContextOpaque(ctx, wrap);
    JS_SetInterruptHandler(rt->rt, qjs_interrupt_handler, wrap);

    JSValue shim = JS_Eval(ctx, WORKERS_SHIM_JS, strlen(WORKERS_SHIM_JS), "<jam:workers>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(shim)) {
        JSValue exc = JS_GetException(ctx);
        JS_FreeValue(ctx, exc);
    } else {
        JS_FreeValue(ctx, shim);
    }
    return wrap;
}

void jam_qjs_context_free(JamQjsContext *ctx) {
    if (!ctx) {
        return;
    }
    jam_qjs_release_request_handles(ctx);
    free(ctx->req_handles);
    ctx->req_handles = NULL;
    ctx->req_handle_cap = 0;
    free(ctx->thunks);
    ctx->thunks = NULL;
    ctx->thunk_count = 0;
    ctx->thunk_cap = 0;
    if (ctx->rt) {
        JS_SetInterruptHandler(ctx->rt, NULL, NULL);
    }
    if (ctx->ctx) {
        JS_SetContextOpaque(ctx->ctx, NULL);
        JS_FreeContext(ctx->ctx);
        ctx->ctx = NULL;
    }
    free(ctx);
}

int32_t jam_qjs_load_script(JamQjsContext *ctx, const char *code, size_t code_len, const char *filename) {
    if (!ctx || !ctx->ctx || !code) {
        return -1;
    }
    JS_UpdateStackTop(ctx->rt);
    char *buf = (char *)malloc(code_len + 1);
    if (!buf) {
        return -2;
    }
    memcpy(buf, code, code_len);
    buf[code_len] = '\0';
    JSValue val = JS_Eval(ctx->ctx, buf, code_len, filename ? filename : "<bundle>", JS_EVAL_TYPE_GLOBAL);
    free(buf);
    if (JS_IsException(val)) {
        JSValue exc = JS_GetException(ctx->ctx);
        const char *msg = JS_ToCString(ctx->ctx, exc);
        if (msg) {
            fprintf(stderr, "jam_qjs_load_script error: %s\n", msg);
            JS_FreeCString(ctx->ctx, msg);
        }
        JS_FreeValue(ctx->ctx, exc);
        return -3;
    }
    JS_FreeValue(ctx->ctx, val);
    return 0;
}

int32_t jam_qjs_compile_bytecode(
    const uint8_t *code,
    size_t code_len,
    uint8_t *out_buf,
    size_t out_cap,
    size_t *out_len
) {
    if (!code || !out_len) {
        return -1;
    }
    JSRuntime *rt = JS_NewRuntime();
    if (!rt) {
        return -2;
    }
    JS_SetMaxStackSize(rt, 1024 * 1024);
    JSContext *ctx = JS_NewContext(rt);
    if (!ctx) {
        JS_FreeRuntime(rt);
        return -3;
    }
    char *src = (char *)malloc(code_len + 1);
    if (!src) {
        JS_FreeContext(ctx);
        JS_FreeRuntime(rt);
        return -4;
    }
    memcpy(src, code, code_len);
    src[code_len] = '\0';

    JSValue obj = JS_Eval(ctx, src, code_len, "<jam:bundle>", JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
    free(src);
    if (JS_IsException(obj)) {
        JSValue exc = JS_GetException(ctx);
        const char *msg = JS_ToCString(ctx, exc);
        if (msg) {
            fprintf(stderr, "jam_qjs_compile_bytecode error: %s\n", msg);
            JS_FreeCString(ctx, msg);
        }
        JS_FreeValue(ctx, exc);
        JS_FreeContext(ctx);
        JS_FreeRuntime(rt);
        return -5;
    }

    size_t bc_len = 0;
    uint8_t *bc = JS_WriteObject(ctx, &bc_len, obj, JS_WRITE_OBJ_BYTECODE | JS_WRITE_OBJ_STRIP_SOURCE);
    JS_FreeValue(ctx, obj);
    if (!bc) {
        JS_FreeContext(ctx);
        JS_FreeRuntime(rt);
        return -6;
    }

    *out_len = bc_len;
    int32_t rc = 0;
    if (out_buf && bc_len <= out_cap) {
        memcpy(out_buf, bc, bc_len);
    } else {
        rc = -7;
    }
    js_free(ctx, bc);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    return rc;
}

int32_t jam_qjs_load_bytecode(JamQjsContext *ctx, const uint8_t *bc, size_t bc_len) {
    if (!ctx || !ctx->ctx || !bc || bc_len == 0) {
        return -1;
    }
    JS_UpdateStackTop(ctx->rt);
    JSValue obj = JS_ReadObject(ctx->ctx, bc, bc_len, JS_READ_OBJ_BYTECODE);
    if (JS_IsException(obj)) {
        JSValue exc = JS_GetException(ctx->ctx);
        const char *msg = JS_ToCString(ctx->ctx, exc);
        if (msg) {
            fprintf(stderr, "jam_qjs_load_bytecode read error: %s\n", msg);
            JS_FreeCString(ctx->ctx, msg);
        }
        JS_FreeValue(ctx->ctx, exc);
        return -2;
    }
    JSValue val = JS_EvalFunction(ctx->ctx, obj);
    if (JS_IsException(val)) {
        JSValue exc = JS_GetException(ctx->ctx);
        const char *msg = JS_ToCString(ctx->ctx, exc);
        if (msg) {
            fprintf(stderr, "jam_qjs_load_bytecode eval error: %s\n", msg);
            JS_FreeCString(ctx->ctx, msg);
        }
        JS_FreeValue(ctx->ctx, exc);
        return -3;
    }
    JS_FreeValue(ctx->ctx, val);
    return 0;
}

void jam_qjs_run_gc(JamQjsContext *ctx) {
    if (ctx && ctx->rt) {
        JS_RunGC(ctx->rt);
    }
}

static JSValue qjs_aot_thunk_trampoline(
    JSContext *js_ctx,
    JSValueConst this_val,
    int argc,
    JSValueConst *argv,
    int magic
) {
    (void)this_val;
    JamQjsContext *qctx = (JamQjsContext *)JS_GetContextOpaque(js_ctx);
    if (!qctx || !qctx->active_req || magic < 0 || (size_t)magic >= qctx->thunk_count) {
        return JS_UNDEFINED;
    }
    JamQjsThunkFn thunk_fn = qctx->thunks[magic];
    if (!thunk_fn) {
        return JS_UNDEFINED;
    }
    uint64_t handles[16];
    uint32_t n = argc > 16 ? 16u : (uint32_t)(argc > 0 ? argc : 0);
    for (uint32_t i = 0; i < n; i++) {
        handles[i] = track_jsval(qctx, JS_DupValue(js_ctx, argv[i]));
    }
    uint64_t ret_h = thunk_fn(qctx->active_req, n, handles);
    if (qctx->active_req->has_exception) {
        const char *msg = qctx->active_req->exc_msg_ptr ? (const char *)qctx->active_req->exc_msg_ptr : "AOT exception";
        return JS_ThrowInternalError(js_ctx, "%.*s", (int)qctx->active_req->exc_msg_len, msg);
    }
    return JS_DupValue(js_ctx, lookup_jsval(qctx, ret_h));
}

int32_t jam_qjs_register_thunk(JamQjsContext *ctx, const JamQjsThunkEntry *entry) {
    if (!ctx || !ctx->ctx || !entry || !entry->name || !entry->thunk_fn) {
        return -1;
    }
    if (ctx->thunk_count == ctx->thunk_cap) {
        size_t next_cap = ctx->thunk_cap == 0 ? 8 : ctx->thunk_cap * 2;
        JamQjsThunkFn *grown = (JamQjsThunkFn *)realloc(ctx->thunks, next_cap * sizeof(*grown));
        if (!grown) {
            return -2;
        }
        ctx->thunks = grown;
        ctx->thunk_cap = next_cap;
    }
    int magic = (int)ctx->thunk_count;
    ctx->thunks[ctx->thunk_count++] = entry->thunk_fn;

    JSValue fn = JS_NewCFunctionMagic(
        ctx->ctx,
        qjs_aot_thunk_trampoline,
        entry->name,
        (int)entry->arity,
        JS_CFUNC_generic_magic,
        magic
    );
    JSValue global = JS_GetGlobalObject(ctx->ctx);
    JS_SetPropertyStr(ctx->ctx, global, entry->name, fn);
    JS_FreeValue(ctx->ctx, global);
    return 0;
}

void jam_qjs_format_merged_stack(JamRequestCtx *req, const char *js_exc_msg, const char *js_stack) {
    if (!req || !req->arena) {
        return;
    }
    char buf[4096];
    int pos = 0;
    const char *msg = (js_exc_msg && js_exc_msg[0]) ? js_exc_msg : "Error";
    pos += snprintf(buf + pos, sizeof(buf) - (size_t)pos, "%s", msg);

    /* Append AOT .jam_frames shadow stack from innermost frame outward. */
    if (req->frames && req->shadow_depth > 0) {
        for (int i = (int)req->shadow_depth - 1; i >= 0 && pos < (int)sizeof(buf) - 128; i--) {
            uint32_t fid = req->shadow_stack[i];
            if (fid < req->frame_count) {
                const JamFrameEntry *fe = &req->frames[fid];
                const char *fn = fe->function_name ? fe->function_name : "<anonymous>";
                const char *file = fe->file_name ? fe->file_name : "<worker.ts>";
                pos += snprintf(
                    buf + pos, sizeof(buf) - (size_t)pos,
                    "\n    at %s (%s:%u:%u)",
                    fn, file, fe->line, fe->column
                );
            }
        }
    }
    /* Append QuickJS-NG frames if present. */
    if (js_stack && js_stack[0] && pos < (int)sizeof(buf) - 64) {
        pos += snprintf(buf + pos, sizeof(buf) - (size_t)pos, "\n%s", js_stack);
    }

    size_t len = pos > 0 ? (size_t)pos : 0;
    uint8_t *arena_copy = (uint8_t *)jam_arena_alloc(req->arena, len + 1, 1);
    if (arena_copy) {
        memcpy(arena_copy, buf, len);
        arena_copy[len] = '\0';
        req->has_exception = 1;
        req->exc_msg_ptr = arena_copy;
        req->exc_msg_len = len;
        if (!req->res_ready) {
            req->res_status = 500;
            req->res_body_ptr = arena_copy;
            req->res_body_len = len;
            req->res_ct_ptr = (const uint8_t *)"text/plain; charset=utf-8";
            req->res_ct_len = 25;
            req->res_ready = 1;
        }
    }
}

static void capture_qjs_exception(JamRequestCtx *req, JSContext *js_ctx) {
    JSValue exc = JS_GetException(js_ctx);
    const char *msg = JS_ToCString(js_ctx, exc);
    JSValue stack_val = JS_GetPropertyStr(js_ctx, exc, "stack");
    const char *stack_str = JS_IsString(stack_val) ? JS_ToCString(js_ctx, stack_val) : NULL;

    int is_timeout = (req && (req->is_timeout || (req->interrupt_flag && *req->interrupt_flag != 0)));
    int is_oom = (msg && strstr(msg, "out of memory") != NULL);

    if (is_timeout && req->api && req->api->throw_timeout) {
        req->api->throw_timeout(req);
    } else if (is_oom && req) {
        static const char kOomMsg[] = "JamMemoryLimitError: QuickJS heap limit exceeded";
        jam_qjs_format_merged_stack(req, kOomMsg, stack_str);
        if (!req->res_ready) {
            req->res_body_ptr = (const uint8_t *)kOomMsg;
            req->res_body_len = sizeof(kOomMsg) - 1;
            req->res_ct_ptr = (const uint8_t *)"text/plain; charset=utf-8";
            req->res_ct_len = 25;
            req->res_ready = 1;
        }
        req->res_status = 507;
    } else {
        jam_qjs_format_merged_stack(req, msg ? msg : "JS Exception", stack_str);
    }
    if (stack_str) {
        JS_FreeCString(js_ctx, stack_str);
    }
    JS_FreeValue(js_ctx, stack_val);
    if (msg) {
        JS_FreeCString(js_ctx, msg);
    }
    JS_FreeValue(js_ctx, exc);
}

int32_t jam_qjs_bridge_guard_f64(JamRequestCtx *req, uint64_t jam_val, double *out_f64) {
    if (!req || !req->qjs_ctx || !out_f64) {
        return 0;
    }
    JSValue v = lookup_jsval(req->qjs_ctx, jam_val);
    if (JS_IsNumber(v)) {
        double d = 0.0;
        if (JS_ToFloat64(req->qjs_ctx->ctx, &d, v) == 0) {
            *out_f64 = d;
            return 1;
        }
    }
    return 0;
}

uint64_t jam_qjs_bridge_eval_val(JamRequestCtx *req, const uint8_t *code, uint64_t code_len) {
    if (!req || !req->qjs_ctx || !code) {
        return 0;
    }
    JSContext *js_ctx = req->qjs_ctx->ctx;
    char *buf = (char *)malloc((size_t)code_len + 1);
    if (!buf) {
        return 0;
    }
    memcpy(buf, code, (size_t)code_len);
    buf[code_len] = '\0';
    JSValue val = JS_Eval(js_ctx, buf, (size_t)code_len, "<jam:eval>", JS_EVAL_TYPE_GLOBAL);
    free(buf);
    if (JS_IsException(val)) {
        capture_qjs_exception(req, js_ctx);
        return 0;
    }
    return track_jsval(req->qjs_ctx, val);
}

uint64_t jam_qjs_bridge_add_vals(JamRequestCtx *req, uint64_t lhs, uint64_t rhs) {
    if (!req || !req->qjs_ctx) {
        return 0;
    }
    JSContext *js_ctx = req->qjs_ctx->ctx;
    JSValue a = lookup_jsval(req->qjs_ctx, lhs);
    JSValue b = lookup_jsval(req->qjs_ctx, rhs);
    /* Use JS `+` helper inside QuickJS-NG for 100% ECMAScript ToPrimitive/string/number semantics. */
    JSValue global = JS_GetGlobalObject(js_ctx);
    JSValue fn = JS_GetPropertyStr(js_ctx, global, "__jam_add");
    if (!JS_IsFunction(js_ctx, fn)) {
        JS_FreeValue(js_ctx, fn);
        const char *add_src = "globalThis.__jam_add = function(a, b) { return a + b; }; globalThis.__jam_add;";
        fn = JS_Eval(js_ctx, add_src, strlen(add_src), "<jam:add>", JS_EVAL_TYPE_GLOBAL);
    }
    JS_FreeValue(js_ctx, global);
    if (JS_IsException(fn)) {
        capture_qjs_exception(req, js_ctx);
        return 0;
    }
    JSValue args[2] = { a, b };
    JSValue res = JS_Call(js_ctx, fn, JS_UNDEFINED, 2, args);
    JS_FreeValue(js_ctx, fn);
    if (JS_IsException(res)) {
        capture_qjs_exception(req, js_ctx);
        return 0;
    }
    return track_jsval(req->qjs_ctx, res);
}

void jam_qjs_bridge_val_to_str(JamRequestCtx *req, uint64_t jam_val, const uint8_t **out_ptr, uint64_t *out_len) {
    *out_ptr = (const uint8_t *)"";
    *out_len = 0;
    if (!req || !req->qjs_ctx || !req->arena) {
        return;
    }
    JSContext *js_ctx = req->qjs_ctx->ctx;
    JSValue v = lookup_jsval(req->qjs_ctx, jam_val);
    size_t len = 0;
    const char *s = JS_ToCStringLen(js_ctx, &len, v);
    if (!s) {
        capture_qjs_exception(req, js_ctx);
        return;
    }
    uint8_t *copy = (uint8_t *)jam_arena_alloc(req->arena, len > 0 ? len : 1, 1);
    if (copy && len > 0) {
        memcpy(copy, s, len);
        *out_ptr = copy;
        *out_len = (uint64_t)len;
    }
    JS_FreeCString(js_ctx, s);
}

uint64_t jam_qjs_bridge_box_f64(JamRequestCtx *req, double val) {
    if (!req || !req->qjs_ctx) {
        return 0;
    }
    return track_jsval(req->qjs_ctx, JS_NewFloat64(req->qjs_ctx->ctx, val));
}

uint64_t jam_qjs_bridge_box_str(JamRequestCtx *req, const uint8_t *ptr, uint64_t len) {
    if (!req || !req->qjs_ctx) {
        return 0;
    }
    const char *s = ptr ? (const char *)ptr : "";
    return track_jsval(req->qjs_ctx, JS_NewStringLen(req->qjs_ctx->ctx, s, (size_t)len));
}

int32_t jam_qjs_bridge_dispatch_fetch(JamRequestCtx *req) {
    if (!req || !req->qjs_ctx) {
        return -1;
    }
    JS_UpdateStackTop(req->qjs_ctx->rt);
    JSContext *js_ctx = req->qjs_ctx->ctx;
    JSRuntime *js_rt = req->qjs_ctx->rt;
    JSValue global = JS_GetGlobalObject(js_ctx);
    JSValue entry = JS_GetPropertyStr(js_ctx, global, "__jam_entry");
    JS_FreeValue(js_ctx, global);
    if (JS_IsUndefined(entry) || JS_IsNull(entry)) {
        JS_FreeValue(js_ctx, entry);
        return -2;
    }
    JSValue fetch_fn = JS_GetPropertyStr(js_ctx, entry, "fetch");
    if (!JS_IsFunction(js_ctx, fetch_fn)) {
        JS_FreeValue(js_ctx, fetch_fn);
        JS_FreeValue(js_ctx, entry);
        return -3;
    }

    JSValue req_obj = JS_NewObject(js_ctx);
    JS_SetPropertyStr(js_ctx, req_obj, "url", JS_NewStringLen(js_ctx, (const char *)req->url_ptr, (size_t)req->url_len));
    JS_SetPropertyStr(js_ctx, req_obj, "method", JS_NewStringLen(js_ctx, (const char *)req->method_ptr, (size_t)req->method_len));
    JS_SetPropertyStr(js_ctx, req_obj, "body", JS_NewStringLen(js_ctx, (const char *)req->body_ptr, (size_t)req->body_len));

    JSValue res = JS_Call(js_ctx, fetch_fn, entry, 1, &req_obj);
    JS_FreeValue(js_ctx, req_obj);
    JS_FreeValue(js_ctx, fetch_fn);
    JS_FreeValue(js_ctx, entry);

    if (JS_IsException(res)) {
        capture_qjs_exception(req, js_ctx);
        return -4;
    }
    if (req->is_timeout || (req->interrupt_flag && *req->interrupt_flag != 0)) {
        JS_FreeValue(js_ctx, res);
        if (req->api && req->api->throw_timeout) {
            req->api->throw_timeout(req);
        }
        return -4;
    }

    /* Drain QuickJS-NG microtask queue for async fetch() Promises. */
    JSContext *job_ctx = NULL;
    int jobs = 0;
    while (jobs < 10000) {
        int rc = JS_ExecutePendingJob(js_rt, &job_ctx);
        if (rc <= 0) {
            if (rc < 0 && job_ctx) {
                capture_qjs_exception(req, job_ctx);
                JS_FreeValue(js_ctx, res);
                return -5;
            }
            break;
        }
        jobs++;
    }

    /* Unwrap resolved Promise if res is a JSPromise. */
    JSPromiseStateEnum pstate = JS_PromiseState(js_ctx, res);
    if (pstate == JS_PROMISE_FULFILLED) {
        JSValue inner = JS_PromiseResult(js_ctx, res);
        JS_FreeValue(js_ctx, res);
        res = inner;
    } else if (pstate == JS_PROMISE_REJECTED) {
        JSValue reason = JS_PromiseResult(js_ctx, res);
        JS_FreeValue(js_ctx, res);
        const char *msg = JS_ToCString(js_ctx, reason);
        JSValue st = JS_GetPropertyStr(js_ctx, reason, "stack");
        const char *st_s = JS_IsString(st) ? JS_ToCString(js_ctx, st) : NULL;
        jam_qjs_format_merged_stack(req, msg ? msg : "Unhandled Promise rejection", st_s);
        if (st_s) {
            JS_FreeCString(js_ctx, st_s);
        }
        JS_FreeValue(js_ctx, st);
        if (msg) {
            JS_FreeCString(js_ctx, msg);
        }
        JS_FreeValue(js_ctx, reason);
        return -6;
    }

    int32_t status = 200;
    JSValue st_prop = JS_GetPropertyStr(js_ctx, res, "status");
    if (JS_IsNumber(st_prop)) {
        JS_ToInt32(js_ctx, &status, st_prop);
    }
    JS_FreeValue(js_ctx, st_prop);

    JSValue body_prop = JS_GetPropertyStr(js_ctx, res, "body");
    JSValue body_src = JS_IsUndefined(body_prop) ? res : body_prop;
    size_t blen = 0;
    const char *bstr = JS_ToCStringLen(js_ctx, &blen, body_src);
    uint8_t *copy = NULL;
    if (bstr && blen > 0 && req->arena) {
        copy = (uint8_t *)jam_arena_alloc(req->arena, blen, 1);
        if (copy) {
            memcpy(copy, bstr, blen);
        }
    }
    if (bstr) {
        JS_FreeCString(js_ctx, bstr);
    }
    JS_FreeValue(js_ctx, body_prop);
    JS_FreeValue(js_ctx, res);

    req->res_status = status > 0 ? status : 200;
    req->res_body_ptr = copy ? copy : (const uint8_t *)"";
    req->res_body_len = copy ? blen : 0;
    req->res_ct_ptr = (const uint8_t *)"application/json; charset=utf-8";
    req->res_ct_len = 31;
    req->res_ready = 1;
    return 0;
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

/* Stress-test 10,000 requests with mixed JSON.parse, `as any` deopts, and thrown
 * exceptions, verifying JS_FreeRuntime completes with ZERO refcount leaks! */
int32_t jam_qjs_stress_handles(uint32_t iterations) {
    JamQjsRuntime *rt = jam_qjs_runtime_new(8u * 1024u * 1024u);
    if (!rt) {
        return -1;
    }
    JamQjsContext *qctx = jam_qjs_context_new(rt);
    if (!qctx) {
        jam_qjs_runtime_free(rt);
        return -2;
    }
    JamArena *arena = jam_arena_create(65536, 4u * 1024u * 1024u);
    if (!arena) {
        jam_qjs_context_free(qctx);
        jam_qjs_runtime_free(rt);
        return -3;
    }

    static const JamFrameEntry frames[2] = {
        { 0, 12, 5, "parsePayload", "/worker.ts" },
        { 0, 24, 3, "fetch", "/worker.ts" },
    };

    const char *ok_expr = "JSON.parse('{\"v\":42}').v";
    const char *deopt_expr = "JSON.parse('{\"v\":\"oops\"}').v";
    const char *throw_expr = "(() => { throw new Error('boom'); })()";

    for (uint32_t i = 0; i < iterations; i++) {
        JamRequestCtx req;
        memset(&req, 0, sizeof(req));
        req.arena = arena;
        req.api = jam_host_api_default();
        req.qjs_ctx = qctx;
        req.frames = frames;
        req.frame_count = 2;
        jam_qjs_set_active_req(qctx, &req);

        req.api->shadow_push(&req, 1);
        req.api->shadow_push(&req, 0);

        uint32_t kind = i % 3;
        if (kind == 0) {
            uint64_t hv = req.api->qjs_eval_val(&req, (const uint8_t *)ok_expr, strlen(ok_expr));
            double d = 0.0;
            if (!req.api->qjs_guard_f64(&req, hv, &d) || d != 42.0) {
                goto fail;
            }
        } else if (kind == 1) {
            /* Type lie (`string` where `number` expected): guard returns 0 -> slow-path `+`. */
            uint64_t hv = req.api->qjs_eval_val(&req, (const uint8_t *)deopt_expr, strlen(deopt_expr));
            double d = 0.0;
            if (req.api->qjs_guard_f64(&req, hv, &d) != 0) {
                goto fail;
            }
            uint64_t ten = req.api->qjs_box_f64(&req, 10.0);
            uint64_t sum = req.api->qjs_add_vals(&req, hv, ten);
            const uint8_t *sp = NULL;
            uint64_t slen = 0;
            req.api->qjs_val_to_str(&req, sum, &sp, &slen);
            if (slen != 6 || memcmp(sp, "oops10", 6) != 0) {
                goto fail;
            }
        } else {
            /* Exception path: must merge .jam_frames + JS stack and leak ZERO handles. */
            (void)req.api->qjs_eval_val(&req, (const uint8_t *)throw_expr, strlen(throw_expr));
            if (!req.has_exception || !req.exc_msg_ptr || strstr((const char *)req.exc_msg_ptr, "parsePayload (/worker.ts:12:5)") == NULL) {
                goto fail;
            }
        }

        req.api->shadow_pop(&req);
        req.api->shadow_pop(&req);
        jam_qjs_release_request_handles(qctx);
        jam_qjs_set_active_req(qctx, NULL);
        jam_arena_reset(arena);
    }

    jam_arena_destroy(arena);
    jam_qjs_context_free(qctx);
    /* JS_FreeRuntime asserts zero QuickJS refcount leaks on exit! */
    jam_qjs_runtime_free(rt);
    return 0;

fail:
    jam_qjs_release_request_handles(qctx);
    jam_arena_destroy(arena);
    jam_qjs_context_free(qctx);
    jam_qjs_runtime_free(rt);
    return -10;
}