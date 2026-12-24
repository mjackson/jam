#ifndef JAM_WEB_QJS_H
#define JAM_WEB_QJS_H

#include "quickjs.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Install Milestone 4B+ Web Standard globals (DOMException, URL, URLSearchParams,
 * TextEncoder, TextDecoder, atob, btoa, Buffer) backed by native Blood via web_bridge. */
int jam_qjs_install_web_globals(JSContext *ctx);

#ifdef __cplusplus
}
#endif

#endif /* JAM_WEB_QJS_H */
