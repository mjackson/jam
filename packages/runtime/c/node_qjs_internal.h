#ifndef JAM_NODE_QJS_INTERNAL_H
#define JAM_NODE_QJS_INTERNAL_H

#include "web_qjs_internal.h"

/* Node error kinds for jam_node_make_err / jam_node_throw_err. */
#define JAM_NODE_ERR_ERROR 0
#define JAM_NODE_ERR_TYPE  1
#define JAM_NODE_ERR_RANGE 2

JSValue jam_node_make_err(JSContext *ctx, int err_kind, const char *code, const char *msg);
JSValue jam_node_throw_err(JSContext *ctx, int err_kind, const char *code, const char *msg);
JSValue jam_node_throw_invalid_arg_type(JSContext *ctx, const char *name, const char *expected, JSValueConst actual);
JSValue jam_node_sym_to_desc_string(JSContext *ctx, JSValueConst v);
int jam_node_set_export_checked(JSContext *ctx, JSModuleDef *m, const char *name, JSValue val);

static inline void jam_node_clear_pending_exception(JSContext *ctx) {
    if (JS_HasException(ctx)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
    }
}

int jam_node_events_init_runtime(JSRuntime *rt, JamWebClasses *cls);
JSValue jam_node_get_ee_ctor(JSContext *ctx);
int jam_node_ee_init_obj(JSContext *ctx, JSValueConst target);
int jam_node_init_events_module(JSContext *ctx, JSModuleDef *m);
int jam_node_init_buffer_module(JSContext *ctx, JSModuleDef *m);
int jam_node_init_util_module(JSContext *ctx, JSModuleDef *m);
int jam_node_init_util_types_module(JSContext *ctx, JSModuleDef *m);
int jam_node_init_test_module(JSContext *ctx, JSModuleDef *m);
int jam_node_init_process_module(JSContext *ctx, JSModuleDef *m);
int jam_node_init_timers_module(JSContext *ctx, JSModuleDef *m);
int jam_node_init_timers_promises_module(JSContext *ctx, JSModuleDef *m);
int jam_node_init_assert_module(JSContext *ctx, JSModuleDef *m);
int jam_node_init_assert_strict_module(JSContext *ctx, JSModuleDef *m);
JSValue jam_node_get_assertion_error_ctor(JSContext *ctx);
bool jam_node_is_deep_strict_equal(JSContext *ctx, JSValueConst a, JSValueConst b, bool skip_proto);
bool jam_node_is_partial_deep_strict_equal(JSContext *ctx, JSValueConst a, JSValueConst b);
bool jam_node_is_deep_equal(JSContext *ctx, JSValueConst a, JSValueConst b);
void jam_node_process_emit_warning(JSContext *ctx, JSValueConst warning_err);
bool jam_node_process_dispatch_uncaught(JSContext *ctx, JSValueConst err);
JSValue jam_node_inspect_val(JSContext *ctx, JSValueConst val);

#endif /* JAM_NODE_QJS_INTERNAL_H */
