#ifndef JAM_NODE_QJS_INTERNAL_H
#define JAM_NODE_QJS_INTERNAL_H

#include "web_qjs_internal.h"

JSValue jam_node_sym_to_desc_string(JSContext *ctx, JSValueConst v);
int jam_node_set_export_checked(JSContext *ctx, JSModuleDef *m, const char *name, JSValue val);

static inline void jam_node_clear_pending_exception(JSContext *ctx) {
    if (JS_HasException(ctx)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
    }
}

int jam_node_events_init_runtime(JSRuntime *rt, JamWebClasses *cls);
int jam_node_init_events_module(JSContext *ctx, JSModuleDef *m);
int jam_node_init_buffer_module(JSContext *ctx, JSModuleDef *m);
int jam_node_init_util_module(JSContext *ctx, JSModuleDef *m);
int jam_node_init_test_module(JSContext *ctx, JSModuleDef *m);

#endif /* JAM_NODE_QJS_INTERNAL_H */
