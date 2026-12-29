#include "node_qjs_internal.h"

#define NODE_BUFFER_MAX_LEN    2147483647u
#define NODE_BUFFER_MAX_STRLEN 536870888u

/* ============================================================================
 * node:buffer
 * ============================================================================ */

int jam_node_init_buffer_module(JSContext *ctx, JSModuleDef *m) {
    JSValue buf = jam_web_get_cached_global(ctx, GID_BUFFER);
    JSValue atob_fn = jam_web_get_cached_global(ctx, GID_ATOB);
    JSValue btoa_fn = jam_web_get_cached_global(ctx, GID_BTOA);
    if (JS_IsException(buf) || JS_IsException(atob_fn) || JS_IsException(btoa_fn)) {
        JS_FreeValue(ctx, buf);
        JS_FreeValue(ctx, atob_fn);
        JS_FreeValue(ctx, btoa_fn);
        return -1;
    }
    JSValue constants = JS_NewObject(ctx);
    JSValue def = JS_NewObject(ctx);
    if (JS_IsException(constants) || JS_IsException(def)) {
        JS_FreeValue(ctx, constants);
        JS_FreeValue(ctx, def);
        JS_FreeValue(ctx, buf);
        JS_FreeValue(ctx, atob_fn);
        JS_FreeValue(ctx, btoa_fn);
        return -1;
    }
    (void)JS_DefinePropertyValueStr(ctx, constants, "MAX_LENGTH", JS_NewUint32(ctx, NODE_BUFFER_MAX_LEN), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, constants, "MAX_STRING_LENGTH", JS_NewUint32(ctx, NODE_BUFFER_MAX_STRLEN), JS_PROP_C_W_E);

    (void)JS_DefinePropertyValueStr(ctx, def, "Buffer", JS_DupValue(ctx, buf), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "SlowBuffer", JS_DupValue(ctx, buf), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "INSPECT_MAX_BYTES", JS_NewUint32(ctx, 50u), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "kMaxLength", JS_NewUint32(ctx, NODE_BUFFER_MAX_LEN), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "kStringMaxLength", JS_NewUint32(ctx, NODE_BUFFER_MAX_STRLEN), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "constants", JS_DupValue(ctx, constants), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "atob", JS_DupValue(ctx, atob_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "btoa", JS_DupValue(ctx, btoa_fn), JS_PROP_C_W_E);

    if (jam_node_set_export_checked(ctx, m, "default", def) < 0 ||
        jam_node_set_export_checked(ctx, m, "Buffer", JS_DupValue(ctx, buf)) < 0 ||
        jam_node_set_export_checked(ctx, m, "SlowBuffer", buf) < 0 ||
        jam_node_set_export_checked(ctx, m, "INSPECT_MAX_BYTES", JS_NewUint32(ctx, 50u)) < 0 ||
        jam_node_set_export_checked(ctx, m, "kMaxLength", JS_NewUint32(ctx, NODE_BUFFER_MAX_LEN)) < 0 ||
        jam_node_set_export_checked(ctx, m, "kStringMaxLength", JS_NewUint32(ctx, NODE_BUFFER_MAX_STRLEN)) < 0 ||
        jam_node_set_export_checked(ctx, m, "constants", constants) < 0 ||
        jam_node_set_export_checked(ctx, m, "atob", atob_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "btoa", btoa_fn) < 0) {
        return -1;
    }
    return 0;
}

