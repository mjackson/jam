#ifndef JAM_WEB_CRYPTO_QJS_H
#define JAM_WEB_CRYPTO_QJS_H

#include "web_qjs.h"

#ifdef __cplusplus
extern "C" {
#endif

int jam_web_crypto_init_runtime(JSRuntime *rt, JamWebClasses *cls);
void *jam_web_crypto_store_new(void);
void jam_web_crypto_store_free(void *store);

JSValue jam_web_build_crypto_instance(JSContext *ctx);
JSValue jam_web_build_crypto_ctor(JSContext *ctx);
JSValue jam_web_build_subtle_ctor(JSContext *ctx);
JSValue jam_web_build_crypto_key_ctor(JSContext *ctx);

bool jam_web_crypto_is_key(JSContext *ctx, JSValueConst val);
JSValue jam_web_crypto_clone_key(JSContext *ctx, JSValueConst val);

#ifdef __cplusplus
}
#endif

#endif /* JAM_WEB_CRYPTO_QJS_H */
