#ifndef JAM_WEB_QJS_H
#define JAM_WEB_QJS_H

#include <stddef.h>
#include <stdint.h>
#include "quickjs.h"

#ifdef __cplusplus
extern "C" {
#endif

#define JAM_WEB_MAX_MODULES 16u

/* Register a lazy WebIDL wrapper JS module once at startup from Blood (CoW-safe; mod 0 = boot). */
int32_t jam_web_register_module_js(uint32_t mod_id, const uint8_t *js_ptr, size_t js_len);

/* Install Milestone 4B+ Web Standard globals (DOMException, URL, URLSearchParams,
 * TextEncoder, TextDecoder, atob, btoa, Buffer) backed by native Blood via web_bridge. */
int jam_qjs_install_web_globals(JSContext *ctx);

#ifdef __cplusplus
}
#endif

#endif /* JAM_WEB_QJS_H */
