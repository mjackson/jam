#include "node_qjs_internal.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

/* ---- Native QuickJS-NG built-in module registry: node:* ---- */

int jam_web_node_init_runtime(JSRuntime *rt, JamWebClasses *cls) {
    return jam_node_events_init_runtime(rt, cls);
}

static bool is_supported_builtin_name(const char *name) {
    if (!name) return false;
    return strcmp(name, "node:events") == 0 ||
           strcmp(name, "node:util") == 0 ||
           strcmp(name, "node:util/types") == 0 ||
           strcmp(name, "node:buffer") == 0 ||
           strcmp(name, "node:test") == 0 ||
           strcmp(name, "node:process") == 0 ||
           strcmp(name, "node:timers") == 0 ||
           strcmp(name, "node:timers/promises") == 0 ||
           strcmp(name, "node:assert") == 0 ||
           strcmp(name, "node:assert/strict") == 0 ||
           jam_web_builtin_has((const uint8_t *)name, strlen(name)) != 0;
}

char *jam_web_node_module_normalize(JSContext *ctx, const char *base_name, const char *name, void *opaque) {
    (void)base_name;
    (void)opaque;
    if (!is_supported_builtin_name(name)) {
        JS_ThrowReferenceError(ctx, "Cannot find module '%s'", name ? name : "");
        return NULL;
    }
    return js_strdup(ctx, name);
}

int jam_web_node_check_import_attrs(JSContext *ctx, void *opaque, JSValueConst attributes) {
    (void)opaque;
    if (JS_IsUndefined(attributes) || JS_IsNull(attributes)) return 0;
    if (!JS_IsObject(attributes)) {
        JS_ThrowTypeError(ctx, "Import attributes must be an object");
        return -1;
    }
    JSPropertyEnum *tab = NULL;
    uint32_t count = 0;
    if (JS_GetOwnPropertyNames(ctx, &tab, &count, attributes, JS_GPN_STRING_MASK | JS_GPN_SYMBOL_MASK) < 0) {
        return -1;
    }
    JS_FreePropertyEnum(ctx, tab, count);
    if (count > 0) {
        JS_ThrowTypeError(ctx, "Import attributes are not supported for built-in modules");
        return -1;
    }
    return 0;
}

JSValue jam_node_make_err(JSContext *ctx, int err_kind, const char *code, const char *msg) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    JSValue err = JS_UNDEFINED;
    int ctor_idx = (err_kind == JAM_NODE_ERR_TYPE) ? 5 : (err_kind == JAM_NODE_ERR_RANGE) ? 2 : 0;
    const char *name = (err_kind == JAM_NODE_ERR_TYPE) ? "TypeError" : (err_kind == JAM_NODE_ERR_RANGE) ? "RangeError" : "Error";
    JSValue msg_v = JS_NewString(ctx, msg ? msg : "");
    if (wc && JS_IsFunction(ctx, wc->err_ctors[ctor_idx])) {
        err = JS_CallConstructor(ctx, wc->err_ctors[ctor_idx], 1, &msg_v);
    } else {
        err = JS_NewError(ctx);
        if (!JS_IsException(err)) {
            (void)JS_DefinePropertyValueStr(ctx, err, "name", JS_NewString(ctx, name), JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
            (void)JS_DefinePropertyValueStr(ctx, err, "message", JS_DupValue(ctx, msg_v), JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
        }
    }
    JS_FreeValue(ctx, msg_v);
    if (JS_IsException(err)) return JS_EXCEPTION;
    if (code) {
        (void)JS_DefinePropertyValueStr(ctx, err, "code", JS_NewString(ctx, code), JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
    }
    return err;
}

JSValue jam_node_throw_err(JSContext *ctx, int err_kind, const char *code, const char *msg) {
    JSValue err = jam_node_make_err(ctx, err_kind, code, msg);
    if (JS_IsException(err)) return JS_EXCEPTION;
    return JS_Throw(ctx, err);
}

static const char *jam_node_received_type(JSContext *ctx, JSValueConst v, char *buf, size_t cap) {
    if (JS_IsUndefined(v)) return "Received undefined";
    if (JS_IsNull(v)) return "Received null";
    if (JS_IsBool(v)) {
        (void)snprintf(buf, cap, "Received type boolean (%s)", JS_ToBool(ctx, v) ? "true" : "false");
        return buf;
    }
    if (JS_IsNumber(v)) {
        JSValue sv = JS_ToString(ctx, v);
        if (!JS_IsException(sv)) {
            const char *cs = JS_ToCString(ctx, sv);
            if (cs) {
                (void)snprintf(buf, cap, "Received type number (%s)", cs);
                JS_FreeCString(ctx, cs);
                JS_FreeValue(ctx, sv);
                return buf;
            }
            jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, sv);
        } else {
            jam_node_clear_pending_exception(ctx);
        }
        return "Received type number";
    }
    if (JS_IsBigInt(v)) {
        JSValue sv = JS_ToString(ctx, v);
        if (!JS_IsException(sv)) {
            const char *cs = JS_ToCString(ctx, sv);
            if (cs) {
                (void)snprintf(buf, cap, "Received type bigint (%sn)", cs);
                JS_FreeCString(ctx, cs);
                JS_FreeValue(ctx, sv);
                return buf;
            }
            jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, sv);
        } else {
            jam_node_clear_pending_exception(ctx);
        }
        return "Received type bigint";
    }
    if (JS_IsString(v)) {
        const char *cs = JS_ToCString(ctx, v);
        if (cs) {
            (void)snprintf(buf, cap, "Received type string ('%.40s')", cs);
            JS_FreeCString(ctx, cs);
            return buf;
        }
        jam_node_clear_pending_exception(ctx);
        return "Received type string";
    }
    if (JS_IsSymbol(v)) return "Received type symbol";
    if (JS_IsFunction(ctx, v)) {
        JSValue nv = JS_GetPropertyStr(ctx, v, "name");
        const char *ns = (!JS_IsException(nv) && JS_IsString(nv)) ? JS_ToCString(ctx, nv) : NULL;
        (void)snprintf(buf, cap, "Received function %.64s", (ns && ns[0] != '\0') ? ns : "anonymous");
        if (ns) JS_FreeCString(ctx, ns);
        else jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, nv);
        return buf;
    }
    if (JS_IsObject(v)) {
        JSValue ctor = JS_GetPropertyStr(ctx, v, "constructor");
        if (!JS_IsException(ctor) && is_obj_or_fn(ctx, ctor)) {
            JSValue nm = JS_GetPropertyStr(ctx, ctor, "name");
            if (!JS_IsException(nm) && JS_IsString(nm)) {
                const char *ns = JS_ToCString(ctx, nm);
                if (ns && ns[0] != '\0') {
                    (void)snprintf(buf, cap, "Received an instance of %.64s", ns);
                    JS_FreeCString(ctx, ns);
                    JS_FreeValue(ctx, nm);
                    JS_FreeValue(ctx, ctor);
                    return buf;
                }
                if (ns) JS_FreeCString(ctx, ns);
                else jam_node_clear_pending_exception(ctx);
            } else jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, nm);
        } else jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, ctor);
    }
    return "Received an instance of Object";
}

JSValue jam_node_throw_invalid_arg_type(JSContext *ctx, const char *name, const char *expected, JSValueConst actual) {
    char rbuf[96];
    char msg[512];
    const char *rec = jam_node_received_type(ctx, actual, rbuf, sizeof(rbuf));
    (void)snprintf(msg, sizeof(msg), "The \"%s\" argument must be %s. %s", name ? name : "value", expected ? expected : "valid", rec);
    return jam_node_throw_err(ctx, JAM_NODE_ERR_TYPE, "ERR_INVALID_ARG_TYPE", msg);
}

JSValue jam_node_sym_to_desc_string(JSContext *ctx, JSValueConst v) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (wc && JS_IsFunction(ctx, wc->sym_to_string)) {
        JSValue sv = JS_Call(ctx, wc->sym_to_string, v, 0, NULL);
        if (!JS_IsException(sv)) return sv;
        JS_FreeValue(ctx, JS_GetException(ctx));
    }
    return JS_NewString(ctx, "Symbol()");
}

int jam_node_set_export_checked(JSContext *ctx, JSModuleDef *m, const char *name, JSValue val) {
    if (JS_IsException(val)) return -1;
    if (JS_SetModuleExport(ctx, m, name, val) < 0) {
        JS_FreeValue(ctx, val);
        return -1;
    }
    return 0;
}

static JSModuleDef *create_builtin_module(
    JSContext *ctx,
    const char *name,
    JSModuleInitFunc *init_fn,
    const char *const *exports,
    size_t export_count
) {
    JSModuleDef *m = JS_NewCModule(ctx, name, init_fn);
    if (!m) return NULL;
    for (size_t i = 0; i < export_count; i++) {
        if (JS_AddModuleExport(ctx, m, exports[i]) < 0) {
            return NULL;
        }
    }
    return m;
}

static JSModuleDef *load_precompiled_builtin_module(JSContext *ctx, const char *module_name) {
    size_t name_len = strlen(module_name);
    uint8_t stack_buf[16384];
    uint8_t *heap_buf = NULL;
    uint8_t *bc_ptr = stack_buf;
    uint64_t need = 0u;
    int32_t rc = jam_web_builtin_bytecode(
        (const uint8_t *)module_name,
        name_len,
        stack_buf,
        sizeof(stack_buf),
        &need,
        1u
    );
    if (rc == -2 && need > 0u) {
        heap_buf = (uint8_t *)js_malloc(ctx, (size_t)need);
        if (!heap_buf) return NULL;
        bc_ptr = heap_buf;
        rc = jam_web_builtin_bytecode(
            (const uint8_t *)module_name,
            name_len,
            heap_buf,
            (size_t)need,
            &need,
            1u
        );
    }
    if (rc != 0 || need == 0u) {
        if (heap_buf) js_free(ctx, heap_buf);
        JS_ThrowReferenceError(ctx, "Cannot find module '%s'", module_name);
        return NULL;
    }
    JSValue mv = JS_ReadObject(ctx, bc_ptr, (size_t)need, JS_READ_OBJ_BYTECODE);
    if (heap_buf) js_free(ctx, heap_buf);
    if (JS_IsException(mv)) {
        return NULL;
    }
    if (JS_VALUE_GET_TAG(mv) != JS_TAG_MODULE) {
        JS_FreeValue(ctx, mv);
        JS_ThrowInternalError(ctx, "Precompiled built-in '%s' is not an ES module", module_name);
        return NULL;
    }
    JSModuleDef *m = (JSModuleDef *)JS_VALUE_GET_PTR(mv);
    JS_FreeValue(ctx, mv);
    return m;
}

JSModuleDef *jam_web_node_module_loader(JSContext *ctx, const char *module_name, void *opaque) {
    (void)opaque;
    if (!module_name) return NULL;
    if (jam_web_builtin_has((const uint8_t *)module_name, strlen(module_name)) != 0) {
        return load_precompiled_builtin_module(ctx, module_name);
    }
    if (strcmp(module_name, "node:events") == 0) {
        static const char *const kExp[] = {
            "default", "EventEmitter", "once", "listenerCount", "getEventListeners",
            "setMaxListeners", "getMaxListeners", "addAbortListener", "errorMonitor",
            "captureRejectionSymbol", "defaultMaxListeners",
        };
        return create_builtin_module(ctx, module_name, jam_node_init_events_module, kExp, sizeof(kExp) / sizeof(kExp[0]));
    }
    if (strcmp(module_name, "node:buffer") == 0) {
        static const char *const kExp[] = {
            "default", "Buffer", "SlowBuffer", "INSPECT_MAX_BYTES",
            "kMaxLength", "kStringMaxLength", "constants", "atob", "btoa",
            "isAscii", "isUtf8", "isLatin1",
        };
        return create_builtin_module(ctx, module_name, jam_node_init_buffer_module, kExp, sizeof(kExp) / sizeof(kExp[0]));
    }
    if (strcmp(module_name, "node:util") == 0) {
        static const char *const kExp[] = {
            "default", "promisify", "callbackify", "TextEncoder", "TextDecoder",
            "inspect", "format", "formatWithOptions", "inherits", "deprecate",
            "stripVTControlCharacters", "types",
            "isDeepStrictEqual", "isPartialDeepStrictEqual",
        };
        return create_builtin_module(ctx, module_name, jam_node_init_util_module, kExp, sizeof(kExp) / sizeof(kExp[0]));
    }
    if (strcmp(module_name, "node:util/types") == 0) {
        static const char *const kExp[] = {
            "default",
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
        return create_builtin_module(ctx, module_name, jam_node_init_util_types_module, kExp, sizeof(kExp) / sizeof(kExp[0]));
    }
    if (strcmp(module_name, "node:test") == 0) {
        static const char *const kExp[] = {
            "default", "test", "describe", "suite", "it",
            "before", "after", "beforeEach", "afterEach",
            "mock", "run",
        };
        return create_builtin_module(ctx, module_name, jam_node_init_test_module, kExp, sizeof(kExp) / sizeof(kExp[0]));
    }
    if (strcmp(module_name, "node:process") == 0) {
        static const char *const kExp[] = {
            "default", "env", "version", "versions", "platform", "arch",
            "argv", "argv0", "execArgv", "execPath", "pid", "ppid",
            "title", "exitCode", "features", "allowedNodeEnvironmentFlags",
            "cwd", "uptime", "hrtime", "nextTick", "emitWarning",
            "setUncaughtExceptionCaptureCallback", "hasUncaughtExceptionCaptureCallback",
            "on", "once", "off", "emit", "addListener", "removeListener",
            "removeAllListeners", "listeners", "rawListeners", "listenerCount",
            "eventNames", "setMaxListeners", "getMaxListeners",
        };
        return create_builtin_module(ctx, module_name, jam_node_init_process_module, kExp, sizeof(kExp) / sizeof(kExp[0]));
    }
    if (strcmp(module_name, "node:timers") == 0) {
        static const char *const kExp[] = {
            "default", "setTimeout", "clearTimeout", "setInterval", "clearInterval",
            "setImmediate", "clearImmediate", "promises",
        };
        return create_builtin_module(ctx, module_name, jam_node_init_timers_module, kExp, sizeof(kExp) / sizeof(kExp[0]));
    }
    if (strcmp(module_name, "node:timers/promises") == 0) {
        static const char *const kExp[] = {
            "default", "setTimeout", "setImmediate", "setInterval", "scheduler",
        };
        return create_builtin_module(ctx, module_name, jam_node_init_timers_promises_module, kExp, sizeof(kExp) / sizeof(kExp[0]));
    }
    if (strcmp(module_name, "node:assert") == 0 || strcmp(module_name, "node:assert/strict") == 0) {
        static const char *const kExp[] = {
            "default", "AssertionError", "Assert", "ok", "fail",
            "equal", "notEqual", "strictEqual", "notStrictEqual",
            "deepEqual", "notDeepEqual", "deepStrictEqual", "notDeepStrictEqual",
            "partialDeepStrictEqual", "throws", "doesNotThrow",
            "rejects", "doesNotReject", "ifError", "match", "doesNotMatch", "strict",
        };
        JSModuleInitFunc *fn = strcmp(module_name, "node:assert/strict") == 0
            ? jam_node_init_assert_strict_module
            : jam_node_init_assert_module;
        return create_builtin_module(ctx, module_name, fn, kExp, sizeof(kExp) / sizeof(kExp[0]));
    }
    JS_ThrowReferenceError(ctx, "Cannot find module '%s'", module_name);
    return NULL;
}

JSModuleDef *jam_web_node_module_loader2(
    JSContext *ctx,
    const char *module_name,
    void *opaque,
    JSValueConst attributes
) {
    if (jam_web_node_check_import_attrs(ctx, opaque, attributes) < 0) {
        return NULL;
    }
    return jam_web_node_module_loader(ctx, module_name, opaque);
}
