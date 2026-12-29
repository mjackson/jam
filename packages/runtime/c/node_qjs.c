#include "node_qjs_internal.h"

#include <stdbool.h>
#include <string.h>

/* ---- Native QuickJS-NG built-in module registry: node:* ---- */

int jam_web_node_init_runtime(JSRuntime *rt, JamWebClasses *cls) {
    return jam_node_events_init_runtime(rt, cls);
}

static bool is_supported_builtin_name(const char *name) {
    if (!name) return false;
    return strcmp(name, "node:events") == 0 ||
           strcmp(name, "node:util") == 0 ||
           strcmp(name, "node:buffer") == 0 ||
           strcmp(name, "node:test") == 0;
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

JSModuleDef *jam_web_node_module_loader(JSContext *ctx, const char *module_name, void *opaque) {
    (void)opaque;
    if (!module_name) return NULL;
    if (strcmp(module_name, "node:events") == 0) {
        static const char *const kExp[] = {
            "default", "EventEmitter", "once", "listenerCount", "getEventListeners",
            "setMaxListeners", "addAbortListener", "errorMonitor", "captureRejectionSymbol",
            "defaultMaxListeners",
        };
        return create_builtin_module(ctx, module_name, jam_node_init_events_module, kExp, sizeof(kExp) / sizeof(kExp[0]));
    }
    if (strcmp(module_name, "node:buffer") == 0) {
        static const char *const kExp[] = {
            "default", "Buffer", "SlowBuffer", "INSPECT_MAX_BYTES",
            "kMaxLength", "kStringMaxLength", "constants", "atob", "btoa",
        };
        return create_builtin_module(ctx, module_name, jam_node_init_buffer_module, kExp, sizeof(kExp) / sizeof(kExp[0]));
    }
    if (strcmp(module_name, "node:util") == 0) {
        static const char *const kExp[] = {
            "default", "promisify", "callbackify", "TextEncoder", "TextDecoder",
            "inspect", "format", "formatWithOptions", "inherits", "deprecate",
            "stripVTControlCharacters", "types",
        };
        return create_builtin_module(ctx, module_name, jam_node_init_util_module, kExp, sizeof(kExp) / sizeof(kExp[0]));
    }
    if (strcmp(module_name, "node:test") == 0) {
        static const char *const kExp[] = {
            "default", "test", "describe", "suite", "it",
            "before", "after", "beforeEach", "afterEach",
            "mock", "run",
        };
        return create_builtin_module(ctx, module_name, jam_node_init_test_module, kExp, sizeof(kExp) / sizeof(kExp[0]));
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
