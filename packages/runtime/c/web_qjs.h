#ifndef JAM_WEB_QJS_H
#define JAM_WEB_QJS_H

#include "quickjs.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct JamJsFrame JamJsFrame;

/* Blood `@c_fn("jam_web_native_cb")` callback statically linked and gated on `jam_web_is_registered()`. */
void jam_web_native_cb(JamJsFrame *frame, uint32_t kind, uint32_t id);
int jam_web_init_runtime(JSRuntime *rt, JSClassID *out_obj_cls, JSClassID *out_cache_cls);
int jam_qjs_install_web_globals(JSContext *ctx);

/* Flat, stateless QuickJS-NG marshaling primitives for Blood WebIDL bindings. */
int32_t jam_web_js_op(JamJsFrame *f, uint32_t op, int32_t a, int32_t b, int32_t c);
int32_t jam_web_js_num(JamJsFrame *f, uint32_t op, int32_t v, double *val);
int32_t jam_web_js_bytes_out(JamJsFrame *f, uint32_t op, int32_t v, int32_t arg, uint8_t *buf, size_t cap, size_t *out_len);
int32_t jam_web_js_bytes_in(JamJsFrame *f, uint32_t op, int32_t a, int32_t b, const uint8_t *data, size_t len);
int32_t jam_web_js_new_native(JamJsFrame *f, int32_t proto, int32_t new_target, uint32_t tag, uint32_t aux, const uint8_t *bytes, size_t len);
int32_t jam_web_js_prop(JamJsFrame *f, uint32_t op, int32_t obj, const uint8_t *name, size_t len, int32_t a, int32_t b, int32_t flags);
int32_t jam_web_js_call(JamJsFrame *f, int32_t fn, int32_t this_val, const int32_t *args, size_t argc);
int32_t jam_web_js_u8_subarray(JamJsFrame *f, int32_t src, size_t start, size_t end, int32_t proto);

#ifdef __cplusplus
}
#endif

#endif /* JAM_WEB_QJS_H */
