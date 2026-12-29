#include "web_crypto_qjs.h"
#include "crypto_shim.h"
#include "os_shim.h"
#include "qjs_adapter.h"

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Algorithm IDs (matches packages/web/src/web_crypto.blood). */
#define WC_ALG_UNKNOWN   0u
#define WC_ALG_SHA1      1u
#define WC_ALG_SHA256    2u
#define WC_ALG_SHA384    3u
#define WC_ALG_SHA512    4u
#define WC_ALG_HMAC      10u
#define WC_ALG_AES_CBC   11u
#define WC_ALG_AES_CTR   12u
#define WC_ALG_AES_GCM   13u
#define WC_ALG_AES_KW    14u
#define WC_ALG_RSA_PKCS1 20u
#define WC_ALG_RSA_PSS   21u
#define WC_ALG_RSA_OAEP  22u
#define WC_ALG_ECDSA     30u
#define WC_ALG_ECDH      31u
#define WC_ALG_ED25519   32u
#define WC_ALG_X25519    33u
#define WC_ALG_HKDF      40u
#define WC_ALG_PBKDF2    41u

#define WC_CRV_UNKNOWN 0u
#define WC_CRV_P256    1u
#define WC_CRV_P384    2u
#define WC_CRV_P521    3u
#define WC_CRV_ED25519 4u
#define WC_CRV_X25519  5u

#define WC_KEY_SECRET  0u
#define WC_KEY_PUBLIC  1u
#define WC_KEY_PRIVATE 2u

#define WC_USE_ENCRYPT     (1u << 0)
#define WC_USE_DECRYPT     (1u << 1)
#define WC_USE_SIGN        (1u << 2)
#define WC_USE_VERIFY      (1u << 3)
#define WC_USE_DERIVE_KEY  (1u << 4)
#define WC_USE_DERIVE_BITS (1u << 5)
#define WC_USE_WRAP_KEY    (1u << 6)
#define WC_USE_UNWRAP_KEY  (1u << 7)

#define WC_JWK_KTY_OCT 0u
#define WC_JWK_KTY_RSA 1u
#define WC_JWK_KTY_EC  2u
#define WC_JWK_KTY_OKP 3u

#define WC_JWK_F_ALG  1u
#define WC_JWK_F_USE  2u
#define WC_JWK_F_K    10u
#define WC_JWK_F_N    20u
#define WC_JWK_F_E    21u
#define WC_JWK_F_D    22u
#define WC_JWK_F_P    23u
#define WC_JWK_F_Q    24u
#define WC_JWK_F_DP   25u
#define WC_JWK_F_DQ   26u
#define WC_JWK_F_QI   27u
#define WC_JWK_F_X    30u
#define WC_JWK_F_Y    31u
#define WC_JWK_F_EC_D 32u

#define WC_MAX_KEYS 65536u
#define WC_GET_RANDOM_MAX_BYTES 65536u

static inline const uint8_t *safe_cp(const uint8_t *p, size_t n) {
    return n > 0 ? p : NULL;
}

static inline uint8_t *safe_mp(uint8_t *p, size_t n) {
    return n > 0 ? p : NULL;
}

static inline uint32_t read_u32_le(const uint8_t *p) {
    return ((uint32_t)p[0])
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

static inline void write_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static const char *alg_canonical_name(uint32_t alg_id) {
    switch (alg_id) {
    case WC_ALG_SHA1:      return "SHA-1";
    case WC_ALG_SHA256:    return "SHA-256";
    case WC_ALG_SHA384:    return "SHA-384";
    case WC_ALG_SHA512:    return "SHA-512";
    case WC_ALG_HMAC:      return "HMAC";
    case WC_ALG_AES_CBC:   return "AES-CBC";
    case WC_ALG_AES_CTR:   return "AES-CTR";
    case WC_ALG_AES_GCM:   return "AES-GCM";
    case WC_ALG_AES_KW:    return "AES-KW";
    case WC_ALG_RSA_PKCS1: return "RSASSA-PKCS1-v1_5";
    case WC_ALG_RSA_PSS:   return "RSA-PSS";
    case WC_ALG_RSA_OAEP:  return "RSA-OAEP";
    case WC_ALG_ECDSA:     return "ECDSA";
    case WC_ALG_ECDH:      return "ECDH";
    case WC_ALG_ED25519:   return "Ed25519";
    case WC_ALG_X25519:    return "X25519";
    case WC_ALG_HKDF:      return "HKDF";
    case WC_ALG_PBKDF2:    return "PBKDF2";
    default:               return "";
    }
}

static const char *curve_canonical_name(uint32_t crv_id) {
    switch (crv_id) {
    case WC_CRV_P256: return "P-256";
    case WC_CRV_P384: return "P-384";
    case WC_CRV_P521: return "P-521";
    default:          return "";
    }
}

static size_t curve_coord_len(uint32_t crv_id) {
    switch (crv_id) {
    case WC_CRV_P256: return 32u;
    case WC_CRV_P384: return 48u;
    case WC_CRV_P521: return 66u;
    default:          return 0u;
    }
}

static uint32_t hash_block_bits(uint32_t hash_id) {
    if (hash_id == WC_ALG_SHA1 || hash_id == WC_ALG_SHA256) return 512u;
    if (hash_id == WC_ALG_SHA384 || hash_id == WC_ALG_SHA512) return 1024u;
    return 0u;
}

static bool is_rsa_alg(uint32_t alg_id) {
    return alg_id == WC_ALG_RSA_PKCS1 || alg_id == WC_ALG_RSA_PSS || alg_id == WC_ALG_RSA_OAEP;
}

static bool is_ec_alg(uint32_t alg_id) {
    return alg_id == WC_ALG_ECDSA || alg_id == WC_ALG_ECDH;
}

static bool is_okp_alg(uint32_t alg_id) {
    return alg_id == WC_ALG_ED25519 || alg_id == WC_ALG_X25519;
}

static bool ct_eq_32(const uint8_t a[32], const uint8_t b[32]) {
    uint8_t diff = 0u;
    for (size_t i = 0; i < 32u; i++) {
        diff |= (uint8_t)(a[i] ^ b[i]);
    }
    return diff == 0u;
}

static bool is_aes_alg(uint32_t alg_id) {
    return alg_id == WC_ALG_AES_CBC || alg_id == WC_ALG_AES_CTR ||
           alg_id == WC_ALG_AES_GCM || alg_id == WC_ALG_AES_KW;
}

static bool is_valid_aes_bits(uint32_t bits) {
    return bits == 128u || bits == 192u || bits == 256u;
}

static bool valid_gcm_tag_bits(uint32_t tag_bits) {
    return tag_bits == 32u || tag_bits == 64u || tag_bits == 96u ||
           tag_bits == 104u || tag_bits == 112u || tag_bits == 120u || tag_bits == 128u;
}

enum {
    WC_FMT_INVALID = 0,
    WC_FMT_RAW,
    WC_FMT_SPKI,
    WC_FMT_PKCS8,
    WC_FMT_JWK
};

/* ---- Generational opaque CryptoKey handle store ---- */

typedef struct JamCryptoKeySlot {
    uint32_t gen;
    uint8_t occupied;
    uint8_t alg_id;
    uint8_t hash_id;
    uint8_t crv_id;
    uint8_t key_type;
    uint8_t extractable;
    uint16_t usages;
    uint32_t length_bits;
    uint8_t pub_exp[16];
    size_t pub_exp_len;
    uint8_t *material;
    size_t material_len;
} JamCryptoKeySlot;

typedef struct JamCryptoKeyStore {
    JamCryptoKeySlot *slots;
    size_t cap;
    uint32_t refs;
} JamCryptoKeyStore;

typedef struct JamCryptoKeyRef {
    JamCryptoKeyStore *store;
    uint32_t handle;
} JamCryptoKeyRef;

typedef struct JSCryptoObj {
    JSValue subtle;
} JSCryptoObj;

typedef struct JSCryptoKeyObj {
    JamCryptoKeyStore *store;
    uint32_t handle;
    JSValue cached_algorithm;
    JSValue cached_usages;
} JSCryptoKeyObj;

void *jam_web_crypto_store_new(void) {
    JamCryptoKeyStore *s = (JamCryptoKeyStore *)calloc(1, sizeof(*s));
    if (s) s->refs = 1u;
    return s;
}

static void key_slot_clear(JamCryptoKeySlot *slot) {
    if (slot->material) {
        jam_crypto_cleanse(slot->material, slot->material_len);
        free(slot->material);
    }
    uint32_t next_gen = slot->gen + 1u;
    if (next_gen == 0u || next_gen > 0xFFFFu) next_gen = 1u;
    memset(slot, 0, sizeof(*slot));
    slot->gen = next_gen;
}

static void key_store_unref(JamCryptoKeyStore *s) {
    if (!s) return;
    if (s->refs > 0u) s->refs--;
    if (s->refs == 0u) {
        if (s->slots) {
            for (size_t i = 0; i < s->cap; i++) {
                if (s->slots[i].occupied) {
                    key_slot_clear(&s->slots[i]);
                }
            }
            free(s->slots);
        }
        free(s);
    }
}

void jam_web_crypto_store_free(void *ptr) {
    JamCryptoKeyStore *s = (JamCryptoKeyStore *)ptr;
    if (!s) return;
    /* Cleanse all secret key material immediately on context teardown,
     * while keeping the store struct alive until every CryptoKey finalizer runs. */
    if (s->slots) {
        for (size_t i = 0; i < s->cap; i++) {
            if (s->slots[i].occupied) {
                key_slot_clear(&s->slots[i]);
            }
        }
    }
    key_store_unref(s);
}

static uint32_t key_store_alloc(
    JamCryptoKeyStore *s,
    uint8_t alg_id, uint8_t hash_id, uint8_t crv_id,
    uint8_t key_type, uint8_t extractable, uint16_t usages,
    uint32_t length_bits,
    const uint8_t *pub_exp, size_t pub_exp_len,
    const uint8_t *material, size_t material_len)
{
    if (!s) return 0u;
    size_t idx = s->cap;
    for (size_t i = 0; i < s->cap; i++) {
        if (!s->slots[i].occupied) {
            idx = i;
            break;
        }
    }
    if (idx == s->cap) {
        if (s->cap >= WC_MAX_KEYS) return 0u;
        size_t new_cap = s->cap == 0u ? 32u : s->cap * 2u;
        if (new_cap > WC_MAX_KEYS) new_cap = WC_MAX_KEYS;
        JamCryptoKeySlot *ns = (JamCryptoKeySlot *)realloc(s->slots, new_cap * sizeof(*ns));
        if (!ns) return 0u;
        memset(ns + s->cap, 0, (new_cap - s->cap) * sizeof(*ns));
        for (size_t i = s->cap; i < new_cap; i++) {
            ns[i].gen = 1u;
        }
        s->slots = ns;
        idx = s->cap;
        s->cap = new_cap;
    }

    uint8_t *mat_copy = NULL;
    if (material_len > 0) {
        mat_copy = (uint8_t *)malloc(material_len);
        if (!mat_copy) return 0u;
        memcpy(mat_copy, material, material_len);
    }
    JamCryptoKeySlot *slot = &s->slots[idx];
    slot->occupied = 1u;
    slot->alg_id = alg_id;
    slot->hash_id = hash_id;
    slot->crv_id = crv_id;
    slot->key_type = key_type;
    slot->extractable = extractable;
    slot->usages = usages;
    slot->length_bits = length_bits;
    slot->pub_exp_len = pub_exp_len <= sizeof(slot->pub_exp) ? pub_exp_len : 0u;
    if (slot->pub_exp_len > 0 && pub_exp) {
        memcpy(slot->pub_exp, pub_exp, slot->pub_exp_len);
    }
    slot->material = mat_copy;
    slot->material_len = material_len;
    return (slot->gen << 16) | (uint32_t)(idx & 0xFFFFu);
}

static const JamCryptoKeySlot *key_store_get(const JamCryptoKeyStore *s, uint32_t handle) {
    if (!s || handle == 0u) return NULL;
    uint32_t idx = handle & 0xFFFFu;
    uint32_t gen = handle >> 16;
    if (idx >= s->cap) return NULL;
    const JamCryptoKeySlot *slot = &s->slots[idx];
    if (!slot->occupied || slot->gen != gen) return NULL;
    return slot;
}

static void key_store_release(JamCryptoKeyStore *s, uint32_t handle) {
    if (!s || handle == 0u) return;
    uint32_t idx = handle & 0xFFFFu;
    uint32_t gen = handle >> 16;
    if (idx >= s->cap) return;
    JamCryptoKeySlot *slot = &s->slots[idx];
    if (slot->occupied && slot->gen == gen) {
        key_slot_clear(slot);
    }
}

/* ---- GC callbacks ---- */

static void crypto_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JSCryptoObj *c = (JSCryptoObj *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!c) return;
    JS_MarkValue(rt, c->subtle, mf);
}

static void crypto_fin(JSRuntime *rt, JSValue val) {
    JSCryptoObj *c = (JSCryptoObj *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!c) return;
    JS_FreeValueRT(rt, c->subtle);
    js_free_rt(rt, c);
}

static void crypto_key_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JSCryptoKeyObj *k = (JSCryptoKeyObj *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!k) return;
    JS_MarkValue(rt, k->cached_algorithm, mf);
    JS_MarkValue(rt, k->cached_usages, mf);
}

static void crypto_key_fin(JSRuntime *rt, JSValue val) {
    JSCryptoKeyObj *k = (JSCryptoKeyObj *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!k) return;
    if (k->store) {
        if (k->handle != 0u) {
            key_store_release(k->store, k->handle);
        }
        key_store_unref(k->store);
    }
    JS_FreeValueRT(rt, k->cached_algorithm);
    JS_FreeValueRT(rt, k->cached_usages);
    js_free_rt(rt, k);
}

int jam_web_crypto_init_runtime(JSRuntime *rt, JamWebClasses *cls) {
    static const JSClassDef kCrypto = { .class_name = "Crypto", .finalizer = crypto_fin, .gc_mark = crypto_mark };
    static const JSClassDef kSubtle = { .class_name = "SubtleCrypto" };
    static const JSClassDef kKey    = { .class_name = "CryptoKey", .finalizer = crypto_key_fin, .gc_mark = crypto_key_mark };
    JS_NewClassID(rt, &cls->crypto);
    JS_NewClassID(rt, &cls->subtle_crypto);
    JS_NewClassID(rt, &cls->crypto_key);
    if (JS_NewClass(rt, cls->crypto, &kCrypto) < 0 ||
        JS_NewClass(rt, cls->subtle_crypto, &kSubtle) < 0 ||
        JS_NewClass(rt, cls->crypto_key, &kKey) < 0) {
        return -1;
    }
    return 0;
}

/* ---- Promise & error helpers ---- */

static JSValue resolve_promise(JSContext *ctx, JSValue val) {
    JSValue funcs[2];
    JSValue prom = JS_NewPromiseCapability(ctx, funcs);
    if (JS_IsException(prom)) {
        JS_FreeValue(ctx, val);
        return JS_EXCEPTION;
    }
    JSValue r = JS_Call(ctx, funcs[0], JS_UNDEFINED, 1, &val);
    JS_FreeValue(ctx, r);
    JS_FreeValue(ctx, val);
    JS_FreeValue(ctx, funcs[0]);
    JS_FreeValue(ctx, funcs[1]);
    return prom;
}

static JSValue reject_promise(JSContext *ctx, JSValue err) {
    JSValue funcs[2];
    JSValue prom = JS_NewPromiseCapability(ctx, funcs);
    if (JS_IsException(prom)) {
        JS_FreeValue(ctx, err);
        return JS_EXCEPTION;
    }
    JSValue r = JS_Call(ctx, funcs[1], JS_UNDEFINED, 1, &err);
    JS_FreeValue(ctx, r);
    JS_FreeValue(ctx, err);
    JS_FreeValue(ctx, funcs[0]);
    JS_FreeValue(ctx, funcs[1]);
    return prom;
}

static JSValue reject_current_exception(JSContext *ctx) {
    JSValue exc = JS_GetException(ctx);
    return reject_promise(ctx, exc);
}

static JSValue throw_crypto_rc(JSContext *ctx, int32_t rc, const char *fallback_msg) {
    switch (rc) {
    case JAM_CRYPTO_ERR_TYPE:
        return JS_ThrowTypeError(ctx, "%s", fallback_msg);
    case JAM_CRYPTO_ERR_NOT_SUPPORTED:
        return jam_web_throw_dom_exception(ctx, fallback_msg, "NotSupportedError");
    case JAM_CRYPTO_ERR_DATA:
        return jam_web_throw_dom_exception(ctx, fallback_msg, "DataError");
    case JAM_CRYPTO_ERR_INVALID_ACCESS:
        return jam_web_throw_dom_exception(ctx, fallback_msg, "InvalidAccessError");
    case JAM_CRYPTO_ERR_OPERATION:
        return jam_web_throw_dom_exception(ctx, fallback_msg, "OperationError");
    case JAM_CRYPTO_ERR_SYNTAX:
        return jam_web_throw_dom_exception(ctx, fallback_msg, "SyntaxError");
    case JAM_CRYPTO_ERR_QUOTA:
        return jam_web_throw_dom_exception(ctx, fallback_msg, "QuotaExceededError");
    case JAM_CRYPTO_ERR_TYPE_MISMATCH:
        return jam_web_throw_dom_exception(ctx, fallback_msg, "TypeMismatchError");
    default:
        return jam_web_throw_dom_exception(ctx, fallback_msg, "OperationError");
    }
}

static JSValue reject_crypto_rc(JSContext *ctx, int32_t rc, const char *msg) {
    (void)throw_crypto_rc(ctx, rc, msg);
    return reject_current_exception(ctx);
}

static JSValue new_array_buffer_copy(JSContext *ctx, const uint8_t *data, size_t len) {
    static const uint8_t kEmpty = 0u;
    return JS_NewArrayBufferCopy(ctx, data ? data : &kEmpty, len);
}

static JSValue copy_unshared_buf(JSContext *ctx, JSValueConst v, uint8_t **out, size_t *out_len) {
    uint8_t *p = NULL;
    size_t n = 0;
    int rc = jam_web_extract_unshared_buf(ctx, v, &p, &n);
    if (rc == -3) {
        return JS_ThrowTypeError(ctx, "Expected an unshared BufferSource");
    }
    if (rc != 0) {
        /* Detached ArrayBuffer converts to empty byte sequence per WebIDL. */
        *out = NULL;
        *out_len = 0;
        return JS_UNDEFINED;
    }
    if (n == 0) {
        *out = NULL;
        *out_len = 0;
        return JS_UNDEFINED;
    }
    uint8_t *copy = (uint8_t *)malloc(n);
    if (!copy) return JS_ThrowOutOfMemory(ctx);
    memcpy(copy, p, n);
    *out = copy;
    *out_len = n;
    return JS_UNDEFINED;
}

static bool get_str_bytes(JSContext *ctx, JSValueConst v, uint8_t **out, size_t *out_len, JSValue *out_sv) {
    JSValue sv = JS_ToString(ctx, v);
    if (JS_IsException(sv)) return false;
    size_t len = 0;
    const char *cs = JS_ToCStringLen2(ctx, &len, sv, 0);
    if (!cs) {
        JS_FreeValue(ctx, sv);
        return false;
    }
    uint8_t *buf = len > 0 ? (uint8_t *)malloc(len) : NULL;
    if (len > 0 && !buf) {
        JS_FreeCString(ctx, cs);
        JS_FreeValue(ctx, sv);
        JS_ThrowOutOfMemory(ctx);
        return false;
    }
    if (len > 0) memcpy(buf, cs, len);
    JS_FreeCString(ctx, cs);
    *out = buf;
    *out_len = len;
    if (out_sv) *out_sv = sv;
    else JS_FreeValue(ctx, sv);
    return true;
}

/* ---- Algorithm / usage / key helpers ---- */

static bool parse_alg_id(JSContext *ctx, JSValueConst alg, uint32_t *out_alg_id, JSValue *out_obj) {
    *out_alg_id = WC_ALG_UNKNOWN;
    if (out_obj) *out_obj = JS_UNDEFINED;
    JSValue name_val = JS_UNDEFINED;
    if (JS_IsString(alg)) {
        name_val = JS_DupValue(ctx, alg);
    } else if (JS_IsObject(alg)) {
        name_val = JS_GetPropertyStr(ctx, alg, "name");
        if (JS_IsException(name_val)) return false;
        if (JS_IsUndefined(name_val)) {
            JS_ThrowTypeError(ctx, "Algorithm dictionary requires a 'name' member");
            return false;
        }
        if (out_obj) *out_obj = JS_DupValue(ctx, alg);
    } else {
        JS_ThrowTypeError(ctx, "Algorithm must be a string or object");
        return false;
    }
    uint8_t *nb = NULL;
    size_t nlen = 0;
    if (!get_str_bytes(ctx, name_val, &nb, &nlen, NULL)) {
        JS_FreeValue(ctx, name_val);
        if (out_obj) { JS_FreeValue(ctx, *out_obj); *out_obj = JS_UNDEFINED; }
        return false;
    }
    JS_FreeValue(ctx, name_val);
    uint32_t id = jam_web_crypto_normalize_alg(safe_cp(nb, nlen), nlen);
    free(nb);
    if (id == WC_ALG_UNKNOWN) {
        if (out_obj) { JS_FreeValue(ctx, *out_obj); *out_obj = JS_UNDEFINED; }
        jam_web_throw_dom_exception(ctx, "Unrecognized algorithm name", "NotSupportedError");
        return false;
    }
    *out_alg_id = id;
    return true;
}

static bool parse_hash_id(JSContext *ctx, JSValueConst dict, uint32_t *out_hash_id) {
    JSValue hv = JS_GetPropertyStr(ctx, dict, "hash");
    if (JS_IsException(hv)) return false;
    if (JS_IsUndefined(hv)) {
        JS_ThrowTypeError(ctx, "Missing required 'hash' member");
        return false;
    }
    uint32_t id = WC_ALG_UNKNOWN;
    JSValue name_val = JS_UNDEFINED;
    if (JS_IsString(hv)) {
        name_val = hv;
    } else if (JS_IsObject(hv)) {
        name_val = JS_GetPropertyStr(ctx, hv, "name");
        JS_FreeValue(ctx, hv);
        if (JS_IsException(name_val)) return false;
        if (JS_IsUndefined(name_val)) {
            JS_ThrowTypeError(ctx, "Hash algorithm dictionary requires 'name'");
            return false;
        }
    } else {
        JS_FreeValue(ctx, hv);
        JS_ThrowTypeError(ctx, "Hash must be a string or object");
        return false;
    }
    uint8_t *nb = NULL;
    size_t nlen = 0;
    if (!get_str_bytes(ctx, name_val, &nb, &nlen, NULL)) {
        JS_FreeValue(ctx, name_val);
        return false;
    }
    JS_FreeValue(ctx, name_val);
    id = jam_web_crypto_normalize_hash(safe_cp(nb, nlen), nlen);
    free(nb);
    if (id == WC_ALG_UNKNOWN) {
        jam_web_throw_dom_exception(ctx, "Unrecognized hash algorithm", "NotSupportedError");
        return false;
    }
    *out_hash_id = id;
    return true;
}

static bool parse_curve_id(JSContext *ctx, JSValueConst dict, uint32_t *out_crv_id) {
    JSValue cv = JS_GetPropertyStr(ctx, dict, "namedCurve");
    if (JS_IsException(cv)) return false;
    if (JS_IsUndefined(cv)) {
        JS_ThrowTypeError(ctx, "Missing required 'namedCurve' member");
        return false;
    }
    uint8_t *cb = NULL;
    size_t clen = 0;
    if (!get_str_bytes(ctx, cv, &cb, &clen, NULL)) {
        JS_FreeValue(ctx, cv);
        return false;
    }
    JS_FreeValue(ctx, cv);
    uint32_t id = jam_web_crypto_normalize_curve(safe_cp(cb, clen), clen);
    free(cb);
    if (id == WC_CRV_UNKNOWN) {
        jam_web_throw_dom_exception(ctx, "Unrecognized namedCurve", "NotSupportedError");
        return false;
    }
    *out_crv_id = id;
    return true;
}

static bool parse_usages_array(JSContext *ctx, JSValueConst v, uint16_t *out_mask) {
    *out_mask = 0u;
    if (!JS_IsObject(v)) {
        JS_ThrowTypeError(ctx, "keyUsages must be an iterable sequence");
        return false;
    }
    JSValue len_v = JS_GetPropertyStr(ctx, v, "length");
    if (JS_IsException(len_v)) return false;
    uint32_t n = 0;
    if (JS_ToUint32(ctx, &n, len_v) < 0) {
        JS_FreeValue(ctx, len_v);
        return false;
    }
    JS_FreeValue(ctx, len_v);
    uint32_t mask = 0u;
    for (uint32_t i = 0; i < n; i++) {
        JSValue item = JS_GetPropertyUint32(ctx, v, i);
        if (JS_IsException(item)) return false;
        uint8_t *sb = NULL;
        size_t slen = 0;
        bool ok = get_str_bytes(ctx, item, &sb, &slen, NULL);
        JS_FreeValue(ctx, item);
        if (!ok) return false;
        uint32_t bit = jam_web_crypto_parse_usage(safe_cp(sb, slen), slen);
        free(sb);
        if (bit == 0u) {
            JS_ThrowTypeError(ctx, "Invalid KeyUsage value");
            return false;
        }
        mask |= bit;
    }
    *out_mask = (uint16_t)mask;
    return true;
}

static bool prop_opt_buf(JSContext *ctx, JSValueConst dict, const char *key, uint8_t **out, size_t *out_len, bool *present) {
    *out = NULL;
    *out_len = 0;
    if (present) *present = false;
    JSValue v = JS_GetPropertyStr(ctx, dict, key);
    if (JS_IsException(v)) return false;
    if (JS_IsUndefined(v)) return true;
    if (present) *present = true;
    JSValue rc = copy_unshared_buf(ctx, v, out, out_len);
    JS_FreeValue(ctx, v);
    if (JS_IsException(rc)) return false;
    return true;
}

static bool prop_req_u32(JSContext *ctx, JSValueConst dict, const char *key, uint32_t *out) {
    JSValue v = JS_GetPropertyStr(ctx, dict, key);
    if (JS_IsException(v)) return false;
    if (JS_IsUndefined(v)) {
        JS_ThrowTypeError(ctx, "Missing required '%s' member", key);
        return false;
    }
    double d = 0.0;
    if (JS_ToFloat64(ctx, &d, v) < 0) {
        JS_FreeValue(ctx, v);
        return false;
    }
    JS_FreeValue(ctx, v);
    if (!isfinite(d)) {
        JS_ThrowTypeError(ctx, "Invalid '%s' value", key);
        return false;
    }
    d = trunc(d);
    if (d < 0.0 || d > 4294967295.0) {
        JS_ThrowTypeError(ctx, "Invalid '%s' value", key);
        return false;
    }
    *out = (uint32_t)d;
    return true;
}

static bool prop_opt_u32(JSContext *ctx, JSValueConst dict, const char *key, uint32_t def, uint32_t *out, bool *present) {
    *out = def;
    if (present) *present = false;
    JSValue v = JS_GetPropertyStr(ctx, dict, key);
    if (JS_IsException(v)) return false;
    if (JS_IsUndefined(v)) return true;
    if (present) *present = true;
    double d = 0.0;
    if (JS_ToFloat64(ctx, &d, v) < 0) {
        JS_FreeValue(ctx, v);
        return false;
    }
    JS_FreeValue(ctx, v);
    if (!isfinite(d)) {
        JS_ThrowTypeError(ctx, "Invalid '%s' value", key);
        return false;
    }
    d = trunc(d);
    if (d < 0.0 || d > 4294967295.0) {
        JS_ThrowTypeError(ctx, "Invalid '%s' value", key);
        return false;
    }
    *out = (uint32_t)d;
    return true;
}

static JSValue build_usages_array(JSContext *ctx, uint16_t mask) {
    static const struct { uint16_t bit; const char *name; } kUsages[8] = {
        { WC_USE_ENCRYPT,     "encrypt" },
        { WC_USE_DECRYPT,     "decrypt" },
        { WC_USE_SIGN,        "sign" },
        { WC_USE_VERIFY,      "verify" },
        { WC_USE_DERIVE_KEY,  "deriveKey" },
        { WC_USE_DERIVE_BITS, "deriveBits" },
        { WC_USE_WRAP_KEY,    "wrapKey" },
        { WC_USE_UNWRAP_KEY,  "unwrapKey" },
    };
    JSValue arr = JS_NewArray(ctx);
    if (JS_IsException(arr)) return JS_EXCEPTION;
    uint32_t idx = 0;
    for (int i = 0; i < 8; i++) {
        if ((mask & kUsages[i].bit) != 0u) {
            JS_DefinePropertyValueUint32(ctx, arr, idx++, JS_NewString(ctx, kUsages[i].name), JS_PROP_ENUMERABLE);
        }
    }
    (void)JS_PreventExtensions(ctx, arr);
    return arr;
}

static JSValue create_crypto_key(
    JSContext *ctx,
    uint8_t alg_id, uint8_t hash_id, uint8_t crv_id,
    uint8_t key_type, uint8_t extractable, uint16_t usages,
    uint32_t length_bits,
    const uint8_t *pub_exp, size_t pub_exp_len,
    const uint8_t *material, size_t material_len)
{
    const JamWebClasses *cls = jam_qjs_web_classes(ctx);
    JamCryptoKeyStore *store = (JamCryptoKeyStore *)jam_web_get_crypto_store(ctx);
    if (!cls || !store) return JS_ThrowInternalError(ctx, "crypto store missing");
    uint32_t h = key_store_alloc(store, alg_id, hash_id, crv_id, key_type, extractable, usages,
                                 length_bits, pub_exp, pub_exp_len, material, material_len);
    if (h == 0u) return JS_ThrowOutOfMemory(ctx);
    const JamCryptoKeySlot *slot = key_store_get(store, h);
    if (!slot) return JS_ThrowInternalError(ctx, "crypto key slot missing");

    JSValue proto = JS_GetClassProto(ctx, cls->crypto_key);
    JSValue obj = JS_NewObjectProtoClass(ctx, proto, cls->crypto_key);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) {
        key_store_release(store, h);
        return JS_EXCEPTION;
    }
    JSCryptoKeyObj *k = (JSCryptoKeyObj *)js_mallocz(ctx, sizeof(*k));
    if (!k) {
        key_store_release(store, h);
        JS_FreeValue(ctx, obj);
        return JS_ThrowOutOfMemory(ctx);
    }
    store->refs++;
    k->store = store;
    k->handle = h;
    k->cached_algorithm = JS_UNDEFINED;
    k->cached_usages = JS_UNDEFINED;
    JS_SetOpaque(obj, k);

    JSValue alg_obj = JS_NewObject(ctx);
    if (JS_IsException(alg_obj)) { JS_FreeValue(ctx, obj); return JS_EXCEPTION; }
    JS_SetPropertyStr(ctx, alg_obj, "name", JS_NewString(ctx, alg_canonical_name(alg_id)));
    if (is_aes_alg(alg_id) || alg_id == WC_ALG_HMAC) {
        JS_SetPropertyStr(ctx, alg_obj, "length", JS_NewUint32(ctx, length_bits));
    }
    if (alg_id == WC_ALG_HMAC || is_rsa_alg(alg_id)) {
        JSValue hobj = JS_NewObject(ctx);
        if (JS_IsException(hobj)) { JS_FreeValue(ctx, alg_obj); JS_FreeValue(ctx, obj); return JS_EXCEPTION; }
        JS_SetPropertyStr(ctx, hobj, "name", JS_NewString(ctx, alg_canonical_name(hash_id)));
        JS_SetPropertyStr(ctx, alg_obj, "hash", hobj);
    }
    if (is_rsa_alg(alg_id)) {
        JS_SetPropertyStr(ctx, alg_obj, "modulusLength", JS_NewUint32(ctx, length_bits));
        JSValue u8_ctor = jam_web_u8_ctor(ctx);
        JSValue ab = new_array_buffer_copy(ctx, pub_exp, pub_exp_len);
        if (!JS_IsException(ab) && JS_IsFunction(ctx, u8_ctor)) {
            JSValue pe = JS_CallConstructor(ctx, u8_ctor, 1, &ab);
            JS_FreeValue(ctx, ab);
            if (!JS_IsException(pe)) {
                JS_SetPropertyStr(ctx, alg_obj, "publicExponent", pe);
            } else {
                JS_FreeValue(ctx, JS_GetException(ctx));
            }
        } else {
            JS_FreeValue(ctx, ab);
        }
    }
    if (is_ec_alg(alg_id)) {
        JS_SetPropertyStr(ctx, alg_obj, "namedCurve", JS_NewString(ctx, curve_canonical_name(crv_id)));
    }
    k->cached_algorithm = alg_obj;
    k->cached_usages = build_usages_array(ctx, usages);
    if (JS_IsException(k->cached_usages)) {
        k->cached_usages = JS_UNDEFINED;
        JS_FreeValue(ctx, obj);
        return JS_EXCEPTION;
    }
    return obj;
}

static bool unwrap_crypto_key_ref(JSContext *ctx, JSValueConst v, const char *label, JamCryptoKeyRef *out) {
    out->store = NULL;
    out->handle = 0u;
    const JamWebClasses *cls = jam_qjs_web_classes(ctx);
    if (!cls) return false;
    JSCryptoKeyObj *k = (JSCryptoKeyObj *)JS_GetOpaque(v, cls->crypto_key);
    if (!k) {
        JS_ThrowTypeError(ctx, "%s must be a CryptoKey", label);
        return false;
    }
    if (!key_store_get(k->store, k->handle)) {
        jam_web_throw_dom_exception(ctx, "CryptoKey is invalid", "InvalidAccessError");
        return false;
    }
    out->store = k->store;
    out->handle = k->handle;
    return true;
}

static const JamCryptoKeySlot *resolve_key_ref(JSContext *ctx, const JamCryptoKeyRef *ref) {
    const JamCryptoKeySlot *slot = key_store_get(ref->store, ref->handle);
    if (!slot) {
        jam_web_throw_dom_exception(ctx, "CryptoKey is invalid", "InvalidAccessError");
    }
    return slot;
}

static int parse_key_format(JSContext *ctx, JSValueConst fmt_val) {
    uint8_t *fmt_b = NULL;
    size_t fmt_len = 0;
    if (!get_str_bytes(ctx, fmt_val, &fmt_b, &fmt_len, NULL)) return -1;
    int fmt = WC_FMT_INVALID;
    if (fmt_len == 3 && memcmp(fmt_b, "raw", 3) == 0) fmt = WC_FMT_RAW;
    else if (fmt_len == 4 && memcmp(fmt_b, "spki", 4) == 0) fmt = WC_FMT_SPKI;
    else if (fmt_len == 5 && memcmp(fmt_b, "pkcs8", 5) == 0) fmt = WC_FMT_PKCS8;
    else if (fmt_len == 3 && memcmp(fmt_b, "jwk", 3) == 0) fmt = WC_FMT_JWK;
    free(fmt_b);
    return fmt;
}

/* ---- CryptoKey getters ---- */

static JSValue ck_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    (void)new_target; (void)argc; (void)argv;
    return JS_ThrowTypeError(ctx, "Illegal constructor");
}

static JSCryptoKeyObj *ck_self(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_qjs_web_classes(ctx);
    if (!cls) return NULL;
    JSCryptoKeyObj *k = (JSCryptoKeyObj *)JS_GetOpaque2(ctx, this_val, cls->crypto_key);
    return k;
}

static JSValue ck_get_type(JSContext *ctx, JSValueConst this_val) {
    JSCryptoKeyObj *k = ck_self(ctx, this_val);
    if (!k) return JS_EXCEPTION;
    const JamCryptoKeySlot *s = key_store_get(k->store, k->handle);
    if (!s) return JS_UNDEFINED;
    if (s->key_type == WC_KEY_PUBLIC) return JS_NewString(ctx, "public");
    if (s->key_type == WC_KEY_PRIVATE) return JS_NewString(ctx, "private");
    return JS_NewString(ctx, "secret");
}

static JSValue ck_get_extractable(JSContext *ctx, JSValueConst this_val) {
    JSCryptoKeyObj *k = ck_self(ctx, this_val);
    if (!k) return JS_EXCEPTION;
    const JamCryptoKeySlot *s = key_store_get(k->store, k->handle);
    return JS_NewBool(ctx, s && s->extractable != 0u);
}

static JSValue ck_get_algorithm(JSContext *ctx, JSValueConst this_val) {
    JSCryptoKeyObj *k = ck_self(ctx, this_val);
    if (!k) return JS_EXCEPTION;
    return JS_DupValue(ctx, k->cached_algorithm);
}

static JSValue ck_get_usages(JSContext *ctx, JSValueConst this_val) {
    JSCryptoKeyObj *k = ck_self(ctx, this_val);
    if (!k) return JS_EXCEPTION;
    return JS_DupValue(ctx, k->cached_usages);
}

/* ---- Digest / Sign / Verify / Encrypt / Decrypt implementations ---- */

static JSValue subtle_digest_impl(JSContext *ctx, JSValueConst alg, JSValueConst data_val) {
    uint32_t hash_id = WC_ALG_UNKNOWN;
    if (!parse_alg_id(ctx, alg, &hash_id, NULL)) return JS_EXCEPTION;
    if (hash_id < WC_ALG_SHA1 || hash_id > WC_ALG_SHA512) {
        return jam_web_throw_dom_exception(ctx, "Unsupported digest algorithm", "NotSupportedError");
    }
    uint8_t *data = NULL;
    size_t data_len = 0;
    JSValue rc_v = copy_unshared_buf(ctx, data_val, &data, &data_len);
    if (JS_IsException(rc_v)) return JS_EXCEPTION;

    uint8_t out[64];
    uint64_t out_len = 0;
    int32_t rc = jam_web_crypto_digest(hash_id, safe_cp(data, data_len), data_len, out, sizeof(out), &out_len, 1);
    free(data);
    if (rc != 0) return throw_crypto_rc(ctx, rc, "digest failed");
    return new_array_buffer_copy(ctx, out, (size_t)out_len);
}

static int32_t run_sign(
    uint32_t alg_id, const JamCryptoKeyRef *key_ref, JSValueConst alg_obj,
    JSContext *ctx, const uint8_t *data, size_t data_len,
    uint8_t **out_sig, size_t *out_len)
{
    uint32_t salt_len = 0;
    uint32_t ecdsa_hash_id = WC_ALG_UNKNOWN;
    if (alg_id == WC_ALG_RSA_PSS) {
        if (!JS_IsObject(alg_obj) || !prop_req_u32(ctx, alg_obj, "saltLength", &salt_len)) {
            return -999; /* JS exception already thrown */
        }
    } else if (alg_id == WC_ALG_ECDSA) {
        if (!JS_IsObject(alg_obj) || !parse_hash_id(ctx, alg_obj, &ecdsa_hash_id)) {
            return -999;
        }
    }
    /* Re-resolve key slot after all JS callbacks complete (no realloc UAF). */
    const JamCryptoKeySlot *key = key_store_get(key_ref->store, key_ref->handle);
    if (!key) return JAM_CRYPTO_ERR_INVALID_ACCESS;
    if (alg_id == WC_ALG_HMAC) {
        uint8_t buf[64];
        uint64_t olen = 0;
        int32_t rc = jam_web_crypto_hmac_sign(
            key->hash_id, safe_cp(key->material, key->material_len), key->material_len,
            safe_cp(data, data_len), data_len, buf, sizeof(buf), &olen, 1);
        if (rc != 0) return rc;
        uint8_t *res = (uint8_t *)malloc((size_t)olen);
        if (!res) return JAM_CRYPTO_ERR_OPERATION;
        memcpy(res, buf, (size_t)olen);
        *out_sig = res;
        *out_len = (size_t)olen;
        return 0;
    }
    if (alg_id == WC_ALG_RSA_PKCS1 || alg_id == WC_ALG_RSA_PSS) {
        size_t cap = (key->length_bits / 8u) + 64u;
        uint8_t *res = (uint8_t *)malloc(cap);
        if (!res) return JAM_CRYPTO_ERR_OPERATION;
        size_t olen = 0;
        int32_t rc = jam_crypto_rsa_sign(
            alg_id == WC_ALG_RSA_PSS ? 1 : 0, key->hash_id, salt_len,
            key->material, key->material_len,
            safe_cp(data, data_len), data_len, res, cap, &olen);
        if (rc != 0) { free(res); return rc; }
        *out_sig = res;
        *out_len = olen;
        return 0;
    }
    if (alg_id == WC_ALG_ECDSA) {
        size_t clen = curve_coord_len(key->crv_id);
        size_t cap = clen * 2u;
        uint8_t *res = (uint8_t *)malloc(cap);
        if (!res) return JAM_CRYPTO_ERR_OPERATION;
        size_t olen = 0;
        int32_t rc = jam_crypto_ec_sign(
            key->crv_id, ecdsa_hash_id, key->material, key->material_len,
            safe_cp(data, data_len), data_len, res, cap, &olen);
        if (rc != 0) { free(res); return rc; }
        *out_sig = res;
        *out_len = olen;
        return 0;
    }
    if (alg_id == WC_ALG_ED25519) {
        if (key->material_len != 32u) return JAM_CRYPTO_ERR_OPERATION;
        uint8_t *res = (uint8_t *)malloc(64u);
        if (!res) return JAM_CRYPTO_ERR_OPERATION;
        int32_t rc = jam_crypto_ed25519_sign(
            key->material, safe_cp(data, data_len), data_len, res);
        if (rc != 0) { free(res); return rc; }
        *out_sig = res;
        *out_len = 64u;
        return 0;
    }
    return JAM_CRYPTO_ERR_NOT_SUPPORTED;
}

static bool require_crypto_brand(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_qjs_web_classes(ctx);
    return cls && JS_GetOpaque2(ctx, this_val, cls->crypto) != NULL;
}

static bool require_subtle_brand(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_qjs_web_classes(ctx);
    return cls && JS_GetOpaque2(ctx, this_val, cls->subtle_crypto) != NULL;
}

static JSValue subtle_sign(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (!require_subtle_brand(ctx, this_val)) return reject_current_exception(ctx);
    if (argc < 3) return reject_promise(ctx, JS_NewTypeError(ctx, "sign requires 3 arguments"));
    uint32_t alg_id = WC_ALG_UNKNOWN;
    JSValue alg_obj = JS_UNDEFINED;
    if (!parse_alg_id(ctx, argv[0], &alg_id, &alg_obj)) return reject_current_exception(ctx);
    JamCryptoKeyRef key_ref;
    if (!unwrap_crypto_key_ref(ctx, argv[1], "key", &key_ref)) {
        JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx);
    }
    const JamCryptoKeySlot *k0 = resolve_key_ref(ctx, &key_ref);
    if (!k0) { JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx); }
    if (k0->alg_id != alg_id || (k0->usages & WC_USE_SIGN) == 0u || k0->key_type == WC_KEY_PUBLIC) {
        JS_FreeValue(ctx, alg_obj);
        return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_INVALID_ACCESS, "Key does not support sign for this algorithm");
    }
    uint8_t *data = NULL;
    size_t data_len = 0;
    JSValue rc_v = copy_unshared_buf(ctx, argv[2], &data, &data_len);
    if (JS_IsException(rc_v)) { JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx); }

    uint8_t *sig = NULL;
    size_t sig_len = 0;
    int32_t rc = run_sign(alg_id, &key_ref, alg_obj, ctx, data, data_len, &sig, &sig_len);
    if (data) { jam_crypto_cleanse(data, data_len); free(data); }
    JS_FreeValue(ctx, alg_obj);
    if (rc == -999) return reject_current_exception(ctx);
    if (rc != 0) return reject_crypto_rc(ctx, rc, "sign failed");
    JSValue ab = new_array_buffer_copy(ctx, sig, sig_len);
    free(sig);
    if (JS_IsException(ab)) return reject_current_exception(ctx);
    return resolve_promise(ctx, ab);
}

static JSValue subtle_verify(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (!require_subtle_brand(ctx, this_val)) return reject_current_exception(ctx);
    if (argc < 4) return reject_promise(ctx, JS_NewTypeError(ctx, "verify requires 4 arguments"));
    uint32_t alg_id = WC_ALG_UNKNOWN;
    JSValue alg_obj = JS_UNDEFINED;
    if (!parse_alg_id(ctx, argv[0], &alg_id, &alg_obj)) return reject_current_exception(ctx);
    JamCryptoKeyRef key_ref;
    if (!unwrap_crypto_key_ref(ctx, argv[1], "key", &key_ref)) {
        JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx);
    }
    const JamCryptoKeySlot *k0 = resolve_key_ref(ctx, &key_ref);
    if (!k0) { JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx); }
    if (k0->alg_id != alg_id || (k0->usages & WC_USE_VERIFY) == 0u || k0->key_type == WC_KEY_PRIVATE) {
        JS_FreeValue(ctx, alg_obj);
        return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_INVALID_ACCESS, "Key does not support verify for this algorithm");
    }
    uint32_t salt_len = 0;
    uint32_t ecdsa_hash_id = WC_ALG_UNKNOWN;
    if (alg_id == WC_ALG_RSA_PSS && (!JS_IsObject(alg_obj) || !prop_req_u32(ctx, alg_obj, "saltLength", &salt_len))) {
        JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx);
    }
    if (alg_id == WC_ALG_ECDSA && (!JS_IsObject(alg_obj) || !parse_hash_id(ctx, alg_obj, &ecdsa_hash_id))) {
        JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx);
    }
    uint8_t *sig = NULL, *data = NULL;
    size_t sig_len = 0, data_len = 0;
    if (JS_IsException(copy_unshared_buf(ctx, argv[2], &sig, &sig_len))) {
        JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx);
    }
    if (JS_IsException(copy_unshared_buf(ctx, argv[3], &data, &data_len))) {
        free(sig); JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx);
    }
    const JamCryptoKeySlot *key = key_store_get(key_ref.store, key_ref.handle);
    int32_t rc = JAM_CRYPTO_ERR_NOT_SUPPORTED;
    if (!key) {
        rc = JAM_CRYPTO_ERR_INVALID_ACCESS;
    } else if (alg_id == WC_ALG_HMAC) {
        rc = jam_web_crypto_hmac_verify(
            key->hash_id, safe_cp(key->material, key->material_len), key->material_len,
            safe_cp(sig, sig_len), sig_len, safe_cp(data, data_len), data_len);
    } else if (alg_id == WC_ALG_RSA_PKCS1 || alg_id == WC_ALG_RSA_PSS) {
        rc = jam_crypto_rsa_verify(
            alg_id == WC_ALG_RSA_PSS ? 1 : 0, key->hash_id, salt_len,
            key->material, key->material_len,
            safe_cp(sig, sig_len), sig_len, safe_cp(data, data_len), data_len);
    } else if (alg_id == WC_ALG_ECDSA) {
        rc = jam_crypto_ec_verify(
            key->crv_id, ecdsa_hash_id, key->material, key->material_len,
            safe_cp(sig, sig_len), sig_len, safe_cp(data, data_len), data_len);
    } else if (alg_id == WC_ALG_ED25519) {
        if (key->material_len != 32u) {
            rc = JAM_CRYPTO_ERR_OPERATION;
        } else {
            rc = jam_crypto_ed25519_verify(
                key->material, safe_cp(sig, sig_len), sig_len, safe_cp(data, data_len), data_len);
        }
    }
    free(sig);
    free(data);
    JS_FreeValue(ctx, alg_obj);
    if (rc < 0) return reject_crypto_rc(ctx, rc, "verify failed");
    return resolve_promise(ctx, JS_NewBool(ctx, rc == 1));
}

static int32_t run_encrypt_decrypt(
    JSContext *ctx, bool is_encrypt, uint32_t alg_id, JSValueConst alg_obj,
    const JamCryptoKeyRef *key_ref,
    const uint8_t *pre_in, size_t pre_in_len, bool has_data_val, JSValueConst data_val,
    uint8_t **out_buf, size_t *out_len)
{
    uint8_t *owned_in = NULL;
    const uint8_t *in = pre_in;
    size_t in_len = pre_in_len;
    if (alg_id == WC_ALG_AES_GCM) {
        uint8_t *iv = NULL, *aad = NULL;
        size_t iv_len = 0, aad_len = 0;
        bool has_iv = false;
        uint32_t tag_bits = 128u;
        if (!JS_IsObject(alg_obj) ||
            !prop_opt_buf(ctx, alg_obj, "iv", &iv, &iv_len, &has_iv) ||
            !prop_opt_buf(ctx, alg_obj, "additionalData", &aad, &aad_len, NULL) ||
            !prop_opt_u32(ctx, alg_obj, "tagLength", 128u, &tag_bits, NULL)) {
            free(iv); free(aad);
            return -999;
        }
        if (!has_iv) {
            free(iv); free(aad);
            JS_ThrowTypeError(ctx, "AesGcmParams requires 'iv'");
            return -999;
        }
        if (has_data_val) {
            if (JS_IsException(copy_unshared_buf(ctx, data_val, &owned_in, &in_len))) {
                free(iv); free(aad); return -999;
            }
            in = owned_in;
        }
        if (!valid_gcm_tag_bits(tag_bits)) {
            if (owned_in) { jam_crypto_cleanse(owned_in, in_len); free(owned_in); }
            free(iv); free(aad);
            return JAM_CRYPTO_ERR_OPERATION;
        }
        const JamCryptoKeySlot *key = key_store_get(key_ref->store, key_ref->handle);
        if (!key) {
            if (owned_in) { jam_crypto_cleanse(owned_in, in_len); free(owned_in); }
            free(iv); free(aad);
            return JAM_CRYPTO_ERR_INVALID_ACCESS;
        }
        size_t cap = is_encrypt ? (in_len + (tag_bits / 8u) + 32u) : (in_len + 16u);
        uint8_t *res = (uint8_t *)malloc(cap ? cap : 1u);
        if (!res) {
            if (owned_in) { jam_crypto_cleanse(owned_in, in_len); free(owned_in); }
            free(iv); free(aad); return JAM_CRYPTO_ERR_OPERATION;
        }
        size_t olen = 0;
        int32_t rc = is_encrypt
            ? jam_crypto_aes_gcm_encrypt(key->material, key->material_len, safe_cp(iv, iv_len), iv_len,
                                         safe_cp(aad, aad_len), aad_len, tag_bits, safe_cp(in, in_len), in_len, res, cap, &olen)
            : jam_crypto_aes_gcm_decrypt(key->material, key->material_len, safe_cp(iv, iv_len), iv_len,
                                         safe_cp(aad, aad_len), aad_len, tag_bits, safe_cp(in, in_len), in_len, res, cap, &olen);
        if (owned_in) { jam_crypto_cleanse(owned_in, in_len); free(owned_in); }
        free(iv); free(aad);
        if (rc != 0) { jam_crypto_cleanse(res, cap); free(res); return rc; }
        *out_buf = res; *out_len = olen;
        return 0;
    }
    if (alg_id == WC_ALG_AES_CBC) {
        uint8_t *iv = NULL;
        size_t iv_len = 0;
        bool has_iv = false;
        if (!JS_IsObject(alg_obj) || !prop_opt_buf(ctx, alg_obj, "iv", &iv, &iv_len, &has_iv)) {
            free(iv); return -999;
        }
        if (!has_iv) {
            free(iv);
            JS_ThrowTypeError(ctx, "AesCbcParams requires 'iv'");
            return -999;
        }
        if (has_data_val) {
            if (JS_IsException(copy_unshared_buf(ctx, data_val, &owned_in, &in_len))) {
                free(iv); return -999;
            }
            in = owned_in;
        }
        const JamCryptoKeySlot *key = key_store_get(key_ref->store, key_ref->handle);
        if (!key) {
            if (owned_in) { jam_crypto_cleanse(owned_in, in_len); free(owned_in); }
            free(iv);
            return JAM_CRYPTO_ERR_INVALID_ACCESS;
        }
        size_t cap = is_encrypt ? (in_len + 32u) : (in_len + 16u);
        uint8_t *res = (uint8_t *)malloc(cap ? cap : 1u);
        if (!res) {
            if (owned_in) { jam_crypto_cleanse(owned_in, in_len); free(owned_in); }
            free(iv); return JAM_CRYPTO_ERR_OPERATION;
        }
        size_t olen = 0;
        int32_t rc = is_encrypt
            ? jam_crypto_aes_cbc_encrypt(key->material, key->material_len, safe_cp(iv, iv_len), iv_len,
                                         safe_cp(in, in_len), in_len, res, cap, &olen)
            : jam_crypto_aes_cbc_decrypt(key->material, key->material_len, safe_cp(iv, iv_len), iv_len,
                                         safe_cp(in, in_len), in_len, res, cap, &olen);
        if (owned_in) { jam_crypto_cleanse(owned_in, in_len); free(owned_in); }
        free(iv);
        if (rc != 0) { jam_crypto_cleanse(res, cap); free(res); return rc; }
        *out_buf = res; *out_len = olen;
        return 0;
    }
    if (alg_id == WC_ALG_AES_CTR) {
        uint8_t *ctr = NULL;
        size_t ctr_len = 0;
        bool has_ctr = false;
        uint32_t ctr_bits = 0;
        if (!JS_IsObject(alg_obj) ||
            !prop_opt_buf(ctx, alg_obj, "counter", &ctr, &ctr_len, &has_ctr) ||
            !prop_req_u32(ctx, alg_obj, "length", &ctr_bits)) {
            free(ctr); return -999;
        }
        if (!has_ctr) {
            free(ctr);
            JS_ThrowTypeError(ctx, "AesCtrParams requires 'counter'");
            return -999;
        }
        if (has_data_val) {
            if (JS_IsException(copy_unshared_buf(ctx, data_val, &owned_in, &in_len))) {
                free(ctr); return -999;
            }
            in = owned_in;
        }
        const JamCryptoKeySlot *key = key_store_get(key_ref->store, key_ref->handle);
        if (!key) {
            if (owned_in) { jam_crypto_cleanse(owned_in, in_len); free(owned_in); }
            free(ctr);
            return JAM_CRYPTO_ERR_INVALID_ACCESS;
        }
        size_t cap = in_len + 16u;
        uint8_t *res = (uint8_t *)malloc(cap ? cap : 1u);
        if (!res) {
            if (owned_in) { jam_crypto_cleanse(owned_in, in_len); free(owned_in); }
            free(ctr); return JAM_CRYPTO_ERR_OPERATION;
        }
        size_t olen = 0;
        int32_t rc = jam_crypto_aes_ctr_crypt(
            key->material, key->material_len, safe_cp(ctr, ctr_len), ctr_len, ctr_bits,
            safe_cp(in, in_len), in_len, res, cap, &olen);
        if (owned_in) { jam_crypto_cleanse(owned_in, in_len); free(owned_in); }
        free(ctr);
        if (rc != 0) { jam_crypto_cleanse(res, cap); free(res); return rc; }
        *out_buf = res; *out_len = olen;
        return 0;
    }
    if (alg_id == WC_ALG_RSA_OAEP) {
        uint8_t *label = NULL;
        size_t label_len = 0;
        if (JS_IsObject(alg_obj) && !prop_opt_buf(ctx, alg_obj, "label", &label, &label_len, NULL)) {
            free(label); return -999;
        }
        if (has_data_val) {
            if (JS_IsException(copy_unshared_buf(ctx, data_val, &owned_in, &in_len))) {
                free(label); return -999;
            }
            in = owned_in;
        }
        const JamCryptoKeySlot *key = key_store_get(key_ref->store, key_ref->handle);
        if (!key) {
            if (owned_in) { jam_crypto_cleanse(owned_in, in_len); free(owned_in); }
            free(label);
            return JAM_CRYPTO_ERR_INVALID_ACCESS;
        }
        size_t cap = (key->length_bits / 8u) + 64u;
        uint8_t *res = (uint8_t *)malloc(cap ? cap : 1u);
        if (!res) {
            if (owned_in) { jam_crypto_cleanse(owned_in, in_len); free(owned_in); }
            free(label); return JAM_CRYPTO_ERR_OPERATION;
        }
        size_t olen = 0;
        int32_t rc = is_encrypt
            ? jam_crypto_rsa_oaep_encrypt(key->hash_id, safe_cp(label, label_len), label_len,
                                          key->material, key->material_len, safe_cp(in, in_len), in_len, res, cap, &olen)
            : jam_crypto_rsa_oaep_decrypt(key->hash_id, safe_cp(label, label_len), label_len,
                                          key->material, key->material_len, safe_cp(in, in_len), in_len, res, cap, &olen);
        if (owned_in) { jam_crypto_cleanse(owned_in, in_len); free(owned_in); }
        free(label);
        if (rc != 0) { jam_crypto_cleanse(res, cap); free(res); return rc; }
        *out_buf = res; *out_len = olen;
        return 0;
    }
    return JAM_CRYPTO_ERR_NOT_SUPPORTED;
}

static JSValue subtle_crypt(JSContext *ctx, int argc, JSValueConst *argv, bool is_encrypt) {
    if (argc < 3) return reject_promise(ctx, JS_NewTypeError(ctx, "encrypt/decrypt requires 3 arguments"));
    uint32_t alg_id = WC_ALG_UNKNOWN;
    JSValue alg_obj = JS_UNDEFINED;
    if (!parse_alg_id(ctx, argv[0], &alg_id, &alg_obj)) return reject_current_exception(ctx);
    JamCryptoKeyRef key_ref;
    if (!unwrap_crypto_key_ref(ctx, argv[1], "key", &key_ref)) {
        JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx);
    }
    const JamCryptoKeySlot *k0 = resolve_key_ref(ctx, &key_ref);
    if (!k0) { JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx); }
    uint16_t need = is_encrypt ? WC_USE_ENCRYPT : WC_USE_DECRYPT;
    if (k0->alg_id != alg_id || (k0->usages & need) == 0u ||
        (alg_id == WC_ALG_RSA_OAEP && ((is_encrypt && k0->key_type != WC_KEY_PUBLIC) || (!is_encrypt && k0->key_type != WC_KEY_PRIVATE)))) {
        JS_FreeValue(ctx, alg_obj);
        return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_INVALID_ACCESS, "Key does not support this operation");
    }
    uint8_t *out = NULL;
    size_t out_len = 0;
    int32_t rc = run_encrypt_decrypt(ctx, is_encrypt, alg_id, alg_obj, &key_ref, NULL, 0u, true, argv[2], &out, &out_len);
    JS_FreeValue(ctx, alg_obj);
    if (rc == -999) return reject_current_exception(ctx);
    if (rc != 0) return reject_crypto_rc(ctx, rc, is_encrypt ? "encrypt failed" : "decrypt failed");
    JSValue ab = new_array_buffer_copy(ctx, out, out_len);
    if (out) { jam_crypto_cleanse(out, out_len); free(out); }
    if (JS_IsException(ab)) return reject_current_exception(ctx);
    return resolve_promise(ctx, ab);
}

static JSValue subtle_digest(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (!require_subtle_brand(ctx, this_val)) return reject_current_exception(ctx);
    if (argc < 2) return reject_promise(ctx, JS_NewTypeError(ctx, "digest requires 2 arguments"));
    JSValue ab = subtle_digest_impl(ctx, argv[0], argv[1]);
    if (JS_IsException(ab)) return reject_current_exception(ctx);
    return resolve_promise(ctx, ab);
}

static JSValue subtle_encrypt(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (!require_subtle_brand(ctx, this_val)) return reject_current_exception(ctx);
    return subtle_crypt(ctx, argc, argv, true);
}

static JSValue subtle_decrypt(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (!require_subtle_brand(ctx, this_val)) return reject_current_exception(ctx);
    return subtle_crypt(ctx, argc, argv, false);
}

/* ---- generateKey ---- */

static JSValue subtle_generate_key(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (!require_subtle_brand(ctx, this_val)) return reject_current_exception(ctx);
    if (argc < 3) return reject_promise(ctx, JS_NewTypeError(ctx, "generateKey requires 3 arguments"));
    uint32_t alg_id = WC_ALG_UNKNOWN;
    JSValue alg_obj = JS_UNDEFINED;
    if (!parse_alg_id(ctx, argv[0], &alg_id, &alg_obj)) return reject_current_exception(ctx);
    bool extractable = JS_ToBool(ctx, argv[1]) != 0;
    uint16_t usages = 0;
    if (!parse_usages_array(ctx, argv[2], &usages)) {
        JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx);
    }

    if (is_aes_alg(alg_id)) {
        uint32_t length_bits = 0;
        if (!JS_IsObject(alg_obj) || !prop_req_u32(ctx, alg_obj, "length", &length_bits)) {
            JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx);
        }
        JS_FreeValue(ctx, alg_obj);
        if (!is_valid_aes_bits(length_bits)) {
            return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_OPERATION, "AES key length must be 128, 192, or 256");
        }
        if (jam_web_crypto_validate_usages(alg_id, WC_KEY_SECRET, usages, 0u) != 0) {
            return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_SYNTAX, "Invalid keyUsages for AES key");
        }
        uint8_t raw[32];
        size_t nbytes = length_bits / 8u;
        if (jam_os_fill_random(raw, nbytes) != 0) {
            return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_OPERATION, "Random generation failed");
        }
        JSValue k = create_crypto_key(ctx, (uint8_t)alg_id, 0u, 0u, WC_KEY_SECRET,
                                      extractable ? 1u : 0u, usages, length_bits, NULL, 0u, raw, nbytes);
        jam_crypto_cleanse(raw, sizeof(raw));
        if (JS_IsException(k)) return reject_current_exception(ctx);
        return resolve_promise(ctx, k);
    }

    if (alg_id == WC_ALG_HMAC) {
        uint32_t hash_id = WC_ALG_UNKNOWN;
        if (!JS_IsObject(alg_obj) || !parse_hash_id(ctx, alg_obj, &hash_id)) {
            JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx);
        }
        uint32_t length_bits = hash_block_bits(hash_id);
        bool has_len = false;
        if (!prop_opt_u32(ctx, alg_obj, "length", length_bits, &length_bits, &has_len)) {
            JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx);
        }
        JS_FreeValue(ctx, alg_obj);
        if (jam_web_crypto_validate_usages(alg_id, WC_KEY_SECRET, usages, 0u) != 0) {
            return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_SYNTAX, "Invalid keyUsages for HMAC key");
        }
        if (length_bits == 0u || length_bits > 65536u) {
            return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_OPERATION, "Invalid HMAC key length");
        }
        size_t nbytes = (length_bits + 7u) / 8u;
        uint8_t *raw = (uint8_t *)malloc(nbytes);
        if (!raw) return reject_promise(ctx, JS_ThrowOutOfMemory(ctx));
        if (jam_os_fill_random(raw, nbytes) != 0) {
            free(raw);
            return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_OPERATION, "Random generation failed");
        }
        if ((length_bits & 7u) != 0u) {
            uint8_t mask = (uint8_t)(0xFFu << (8u - (length_bits & 7u)));
            raw[nbytes - 1u] &= mask;
        }
        JSValue k = create_crypto_key(ctx, (uint8_t)alg_id, (uint8_t)hash_id, 0u, WC_KEY_SECRET,
                                      extractable ? 1u : 0u, usages, length_bits, NULL, 0u, raw, nbytes);
        jam_crypto_cleanse(raw, nbytes);
        free(raw);
        if (JS_IsException(k)) return reject_current_exception(ctx);
        return resolve_promise(ctx, k);
    }

    if (is_rsa_alg(alg_id)) {
        uint32_t mod_bits = 0, hash_id = WC_ALG_UNKNOWN;
        uint8_t *pe = NULL;
        size_t pe_len = 0;
        bool has_pe = false;
        if (!JS_IsObject(alg_obj) ||
            !prop_req_u32(ctx, alg_obj, "modulusLength", &mod_bits) ||
            !prop_opt_buf(ctx, alg_obj, "publicExponent", &pe, &pe_len, &has_pe) ||
            !parse_hash_id(ctx, alg_obj, &hash_id)) {
            free(pe); JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx);
        }
        JS_FreeValue(ctx, alg_obj);
        if (!has_pe) {
            free(pe);
            return reject_promise(ctx, JS_NewTypeError(ctx, "RSA generateKey requires 'publicExponent'"));
        }
        uint16_t pub_allowed = (alg_id == WC_ALG_RSA_OAEP) ? (WC_USE_ENCRYPT | WC_USE_WRAP_KEY) : WC_USE_VERIFY;
        uint16_t priv_allowed = (alg_id == WC_ALG_RSA_OAEP) ? (WC_USE_DECRYPT | WC_USE_UNWRAP_KEY) : WC_USE_SIGN;
        if ((usages & (uint16_t)~(pub_allowed | priv_allowed)) != 0u) {
            free(pe);
            return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_SYNTAX, "Invalid keyUsages for RSA key pair");
        }
        /* Validate publicExponent (odd integer >= 3, fits in 16 bytes) and modulusLength before alloc. */
        size_t pe_start = 0;
        while (pe_start < pe_len && pe[pe_start] == 0u) pe_start++;
        size_t pe_sig = pe_len - pe_start;
        if (pe_len == 0 || pe_len > 16u || pe_sig == 0 || (pe[pe_len - 1u] & 1u) == 0u || (pe_sig == 1u && pe[pe_start] < 3u)) {
            free(pe);
            return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_OPERATION, "Invalid RSA publicExponent");
        }
        if (mod_bits < 256u || mod_bits > 16384u) {
            free(pe);
            return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_OPERATION, "Invalid RSA modulusLength");
        }
        uint16_t pub_u = usages & pub_allowed;
        uint16_t priv_u = usages & priv_allowed;
        if (priv_u == 0u) {
            free(pe);
            return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_SYNTAX, "RSA private key usages must not be empty");
        }
        size_t spki_cap = ((size_t)mod_bits / 4u) + 512u;
        size_t pkcs8_cap = ((size_t)mod_bits * 2u) + 1024u;
        uint8_t *spki = (uint8_t *)malloc(spki_cap);
        uint8_t *pkcs8 = (uint8_t *)malloc(pkcs8_cap);
        if (!spki || !pkcs8) {
            free(pe); free(spki); free(pkcs8);
            return reject_promise(ctx, JS_ThrowOutOfMemory(ctx));
        }
        size_t spki_len = 0, pkcs8_len = 0;
        int32_t rc = jam_crypto_rsa_generate(mod_bits, pe, pe_len, spki, spki_cap, &spki_len, pkcs8, pkcs8_cap, &pkcs8_len);
        if (rc != 0) {
            free(pe); free(spki); jam_crypto_cleanse(pkcs8, pkcs8_cap); free(pkcs8);
            return reject_crypto_rc(ctx, rc, "RSA key generation failed");
        }
        JSValue pub_k = create_crypto_key(ctx, (uint8_t)alg_id, (uint8_t)hash_id, 0u, WC_KEY_PUBLIC,
                                          1u, pub_u, mod_bits, pe, pe_len, spki, spki_len);
        JSValue priv_k = create_crypto_key(ctx, (uint8_t)alg_id, (uint8_t)hash_id, 0u, WC_KEY_PRIVATE,
                                           extractable ? 1u : 0u, priv_u, mod_bits, pe, pe_len, pkcs8, pkcs8_len);
        free(pe); free(spki); jam_crypto_cleanse(pkcs8, pkcs8_cap); free(pkcs8);
        if (JS_IsException(pub_k) || JS_IsException(priv_k)) {
            JS_FreeValue(ctx, pub_k); JS_FreeValue(ctx, priv_k);
            return reject_current_exception(ctx);
        }
        JSValue pair = JS_NewObject(ctx);
        JS_SetPropertyStr(ctx, pair, "publicKey", pub_k);
        JS_SetPropertyStr(ctx, pair, "privateKey", priv_k);
        return resolve_promise(ctx, pair);
    }

    if (is_ec_alg(alg_id)) {
        uint32_t crv_id = WC_CRV_UNKNOWN;
        if (!JS_IsObject(alg_obj) || !parse_curve_id(ctx, alg_obj, &crv_id)) {
            JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx);
        }
        JS_FreeValue(ctx, alg_obj);
        uint16_t pub_allowed = (alg_id == WC_ALG_ECDSA) ? WC_USE_VERIFY : 0u;
        uint16_t priv_allowed = (alg_id == WC_ALG_ECDSA) ? WC_USE_SIGN : (WC_USE_DERIVE_KEY | WC_USE_DERIVE_BITS);
        if ((usages & (uint16_t)~(pub_allowed | priv_allowed)) != 0u) {
            return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_SYNTAX, "Invalid keyUsages for EC key pair");
        }
        uint16_t pub_u = usages & pub_allowed;
        uint16_t priv_u = usages & priv_allowed;
        if (priv_u == 0u) {
            return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_SYNTAX, "EC private key usages must not be empty");
        }
        uint8_t spki[512], pkcs8[512];
        size_t spki_len = 0, pkcs8_len = 0;
        int32_t rc = jam_crypto_ec_generate(crv_id, spki, sizeof(spki), &spki_len, pkcs8, sizeof(pkcs8), &pkcs8_len);
        if (rc != 0) {
            jam_crypto_cleanse(pkcs8, sizeof(pkcs8));
            return reject_crypto_rc(ctx, rc, "EC key generation failed");
        }
        JSValue pub_k = create_crypto_key(ctx, (uint8_t)alg_id, 0u, (uint8_t)crv_id, WC_KEY_PUBLIC,
                                          1u, pub_u, 0u, NULL, 0u, spki, spki_len);
        JSValue priv_k = create_crypto_key(ctx, (uint8_t)alg_id, 0u, (uint8_t)crv_id, WC_KEY_PRIVATE,
                                           extractable ? 1u : 0u, priv_u, 0u, NULL, 0u, pkcs8, pkcs8_len);
        jam_crypto_cleanse(pkcs8, sizeof(pkcs8));
        if (JS_IsException(pub_k) || JS_IsException(priv_k)) {
            JS_FreeValue(ctx, pub_k); JS_FreeValue(ctx, priv_k);
            return reject_current_exception(ctx);
        }
        JSValue pair = JS_NewObject(ctx);
        JS_SetPropertyStr(ctx, pair, "publicKey", pub_k);
        JS_SetPropertyStr(ctx, pair, "privateKey", priv_k);
        return resolve_promise(ctx, pair);
    }

    if (is_okp_alg(alg_id)) {
        JS_FreeValue(ctx, alg_obj);
        uint16_t pub_allowed = (alg_id == WC_ALG_ED25519) ? WC_USE_VERIFY : 0u;
        uint16_t priv_allowed = (alg_id == WC_ALG_ED25519) ? WC_USE_SIGN : (WC_USE_DERIVE_KEY | WC_USE_DERIVE_BITS);
        if ((usages & (uint16_t)~(pub_allowed | priv_allowed)) != 0u) {
            return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_SYNTAX, "Invalid keyUsages for OKP key pair");
        }
        uint16_t pub_u = usages & pub_allowed;
        uint16_t priv_u = usages & priv_allowed;
        if (priv_u == 0u) {
            return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_SYNTAX, "OKP private key usages must not be empty");
        }
        uint8_t pub32[32], priv32[32];
        int32_t rc = jam_crypto_okp_generate(alg_id == WC_ALG_X25519 ? 1 : 0, pub32, priv32);
        if (rc != 0) {
            jam_crypto_cleanse(priv32, sizeof(priv32));
            return reject_crypto_rc(ctx, rc, "OKP key generation failed");
        }
        uint8_t crv_id = (alg_id == WC_ALG_ED25519) ? WC_CRV_ED25519 : WC_CRV_X25519;
        JSValue pub_k = create_crypto_key(ctx, (uint8_t)alg_id, 0u, crv_id, WC_KEY_PUBLIC,
                                          1u, pub_u, 0u, NULL, 0u, pub32, sizeof(pub32));
        JSValue priv_k = create_crypto_key(ctx, (uint8_t)alg_id, 0u, crv_id, WC_KEY_PRIVATE,
                                           extractable ? 1u : 0u, priv_u, 0u, NULL, 0u, priv32, sizeof(priv32));
        jam_crypto_cleanse(priv32, sizeof(priv32));
        if (JS_IsException(pub_k) || JS_IsException(priv_k)) {
            JS_FreeValue(ctx, pub_k); JS_FreeValue(ctx, priv_k);
            return reject_current_exception(ctx);
        }
        JSValue pair = JS_NewObject(ctx);
        JS_SetPropertyStr(ctx, pair, "publicKey", pub_k);
        JS_SetPropertyStr(ctx, pair, "privateKey", priv_k);
        return resolve_promise(ctx, pair);
    }

    JS_FreeValue(ctx, alg_obj);
    return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_NOT_SUPPORTED, "Unsupported algorithm for generateKey");
}

/* ---- JWK helpers ---- */

static bool jwk_find_field(const uint8_t *fields, size_t len, uint32_t count, uint32_t tag, const uint8_t **out_p, size_t *out_n) {
    size_t pos = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (pos + 8u > len) return false;
        uint32_t t = read_u32_le(fields + pos);
        uint32_t flen = read_u32_le(fields + pos + 4u);
        pos += 8u;
        if (flen > len - pos) return false;
        if (t == tag) {
            *out_p = fields + pos;
            *out_n = flen;
            return true;
        }
        pos += flen;
    }
    return false;
}

static bool jwk_check_alg_str(uint32_t alg_id, uint32_t hash_id, uint32_t crv_id, uint32_t key_bits, const uint8_t *a, size_t n) {
    if (alg_id == WC_ALG_HMAC) {
        if (hash_id == WC_ALG_SHA1) return n == 3 && memcmp(a, "HS1", 3) == 0;
        if (hash_id == WC_ALG_SHA256) return n == 5 && memcmp(a, "HS256", 5) == 0;
        if (hash_id == WC_ALG_SHA384) return n == 5 && memcmp(a, "HS384", 5) == 0;
        if (hash_id == WC_ALG_SHA512) return n == 5 && memcmp(a, "HS512", 5) == 0;
        return false;
    }
    if (is_aes_alg(alg_id)) {
        char expect[12];
        size_t elen = 0;
        const char *bits_s = key_bits == 128u ? "128" : (key_bits == 192u ? "192" : "256");
        expect[0] = 'A';
        memcpy(expect + 1, bits_s, 3);
        if (alg_id == WC_ALG_AES_GCM) { memcpy(expect + 4, "GCM", 3); elen = 7; }
        else if (alg_id == WC_ALG_AES_CBC) { memcpy(expect + 4, "CBC", 3); elen = 7; }
        else if (alg_id == WC_ALG_AES_CTR) { memcpy(expect + 4, "CTR", 3); elen = 7; }
        else if (alg_id == WC_ALG_AES_KW) { memcpy(expect + 4, "KW", 2); elen = 6; }
        return n == elen && memcmp(a, expect, elen) == 0;
    }
    if (alg_id == WC_ALG_RSA_PKCS1) {
        if (hash_id == WC_ALG_SHA1) return n == 3 && memcmp(a, "RS1", 3) == 0;
        if (hash_id == WC_ALG_SHA256) return n == 5 && memcmp(a, "RS256", 5) == 0;
        if (hash_id == WC_ALG_SHA384) return n == 5 && memcmp(a, "RS384", 5) == 0;
        if (hash_id == WC_ALG_SHA512) return n == 5 && memcmp(a, "RS512", 5) == 0;
    }
    if (alg_id == WC_ALG_RSA_PSS) {
        if (hash_id == WC_ALG_SHA1) return n == 3 && memcmp(a, "PS1", 3) == 0;
        if (hash_id == WC_ALG_SHA256) return n == 5 && memcmp(a, "PS256", 5) == 0;
        if (hash_id == WC_ALG_SHA384) return n == 5 && memcmp(a, "PS384", 5) == 0;
        if (hash_id == WC_ALG_SHA512) return n == 5 && memcmp(a, "PS512", 5) == 0;
    }
    if (alg_id == WC_ALG_RSA_OAEP) {
        if (hash_id == WC_ALG_SHA1) return n == 8 && memcmp(a, "RSA-OAEP", 8) == 0;
        if (hash_id == WC_ALG_SHA256) return n == 12 && memcmp(a, "RSA-OAEP-256", 12) == 0;
        if (hash_id == WC_ALG_SHA384) return n == 12 && memcmp(a, "RSA-OAEP-384", 12) == 0;
        if (hash_id == WC_ALG_SHA512) return n == 12 && memcmp(a, "RSA-OAEP-512", 12) == 0;
    }
    if (alg_id == WC_ALG_ECDSA) {
        if (crv_id == WC_CRV_P256) return n == 5 && memcmp(a, "ES256", 5) == 0;
        if (crv_id == WC_CRV_P384) return n == 5 && memcmp(a, "ES384", 5) == 0;
        if (crv_id == WC_CRV_P521) return n == 5 && memcmp(a, "ES512", 5) == 0;
    }
    if (alg_id == WC_ALG_ED25519) {
        return (n == 5 && memcmp(a, "EdDSA", 5) == 0) || (n == 7 && memcmp(a, "Ed25519", 7) == 0);
    }
    return true;
}

static bool jwk_alg_str_for(uint32_t alg_id, uint32_t hash_id, uint32_t key_bits, const char **out) {
    *out = NULL;
    if (alg_id == WC_ALG_HMAC) {
        if (hash_id == WC_ALG_SHA1) *out = "HS1";
        else if (hash_id == WC_ALG_SHA256) *out = "HS256";
        else if (hash_id == WC_ALG_SHA384) *out = "HS384";
        else if (hash_id == WC_ALG_SHA512) *out = "HS512";
        return *out != NULL;
    }
    if (alg_id == WC_ALG_AES_GCM) { *out = key_bits == 128u ? "A128GCM" : (key_bits == 192u ? "A192GCM" : "A256GCM"); return true; }
    if (alg_id == WC_ALG_AES_CBC) { *out = key_bits == 128u ? "A128CBC" : (key_bits == 192u ? "A192CBC" : "A256CBC"); return true; }
    if (alg_id == WC_ALG_AES_CTR) { *out = key_bits == 128u ? "A128CTR" : (key_bits == 192u ? "A192CTR" : "A256CTR"); return true; }
    if (alg_id == WC_ALG_AES_KW)  { *out = key_bits == 128u ? "A128KW"  : (key_bits == 192u ? "A192KW"  : "A256KW");  return true; }
    if (alg_id == WC_ALG_RSA_PKCS1) {
        if (hash_id == WC_ALG_SHA1) *out = "RS1";
        else if (hash_id == WC_ALG_SHA256) *out = "RS256";
        else if (hash_id == WC_ALG_SHA384) *out = "RS384";
        else if (hash_id == WC_ALG_SHA512) *out = "RS512";
        return *out != NULL;
    }
    if (alg_id == WC_ALG_RSA_PSS) {
        if (hash_id == WC_ALG_SHA1) *out = "PS1";
        else if (hash_id == WC_ALG_SHA256) *out = "PS256";
        else if (hash_id == WC_ALG_SHA384) *out = "PS384";
        else if (hash_id == WC_ALG_SHA512) *out = "PS512";
        return *out != NULL;
    }
    if (alg_id == WC_ALG_RSA_OAEP) {
        if (hash_id == WC_ALG_SHA1) *out = "RSA-OAEP";
        else if (hash_id == WC_ALG_SHA256) *out = "RSA-OAEP-256";
        else if (hash_id == WC_ALG_SHA384) *out = "RSA-OAEP-384";
        else if (hash_id == WC_ALG_SHA512) *out = "RSA-OAEP-512";
        return *out != NULL;
    }
    if (alg_id == WC_ALG_ED25519) {
        *out = "Ed25519";
        return true;
    }
    return false;
}

/* ---- importKey & exportKey ---- */

typedef struct JamByteBuf {
    uint8_t *data;
    size_t len;
    size_t cap;
} JamByteBuf;

static bool jbuf_reserve(JamByteBuf *b, size_t extra) {
    if (extra > SIZE_MAX - b->len) return false;
    size_t need = b->len + extra;
    if (need <= b->cap) return true;
    size_t ncap = b->cap == 0u ? 128u : b->cap * 2u;
    if (ncap < need) ncap = need;
    uint8_t *nd = (uint8_t *)realloc(b->data, ncap);
    if (!nd) return false;
    b->data = nd;
    b->cap = ncap;
    return true;
}

static bool jbuf_push(JamByteBuf *b, const void *p, size_t n) {
    if (!jbuf_reserve(b, n)) return false;
    if (n > 0) memcpy(b->data + b->len, p, n);
    b->len += n;
    return true;
}

static bool jbuf_push_json_str(JamByteBuf *b, const uint8_t *s, size_t n) {
    if (!jbuf_push(b, "\"", 1u)) return false;
    for (size_t i = 0; i < n; i++) {
        uint8_t c = s[i];
        if (c == '"' || c == '\\') {
            uint8_t esc[2] = { '\\', c };
            if (!jbuf_push(b, esc, 2u)) return false;
        } else if (c < 0x20u) {
            static const char kHex[] = "0123456789abcdef";
            uint8_t esc[6] = { '\\', 'u', '0', '0', (uint8_t)kHex[(c >> 4) & 0xFu], (uint8_t)kHex[c & 0xFu] };
            if (!jbuf_push(b, esc, 6u)) return false;
        } else {
            if (!jbuf_push(b, &c, 1u)) return false;
        }
    }
    return jbuf_push(b, "\"", 1u);
}

static bool jwk_append_str_prop(JSContext *ctx, JSValueConst obj, const char *name, JamByteBuf *b, bool *first, bool *bad_type) {
    JSValue v = JS_GetPropertyStr(ctx, obj, name);
    if (JS_IsException(v)) return false;
    if (JS_IsUndefined(v)) return true;
    if (!JS_IsString(v)) {
        JS_FreeValue(ctx, v);
        *bad_type = true;
        return true;
    }
    uint8_t *sb = NULL;
    size_t slen = 0;
    bool ok = get_str_bytes(ctx, v, &sb, &slen, NULL);
    JS_FreeValue(ctx, v);
    if (!ok) return false;
    if (!*first && !jbuf_push(b, ",", 1u)) { jam_crypto_cleanse(sb, slen); free(sb); return false; }
    *first = false;
    ok = jbuf_push(b, "\"", 1u) && jbuf_push(b, name, strlen(name)) &&
         jbuf_push(b, "\":", 2u) && jbuf_push_json_str(b, sb, slen);
    jam_crypto_cleanse(sb, slen);
    free(sb);
    return ok;
}

/* Directly read WebIDL JsonWebKey members without calling JS_JSONStringify (ignores toJSON()). */
static bool serialize_jwk_obj_to_json(JSContext *ctx, JSValueConst obj, uint8_t **out, size_t *out_len) {
    *out = NULL;
    *out_len = 0;
    JamByteBuf b = { NULL, 0, 0 };
    bool first = true;
    bool bad_type = false;
    if (!jbuf_push(&b, "{", 1u)) return false;

    static const char *const kStrFields[] = {
        "kty", "alg", "use", "crv", "k", "n", "e", "d", "p", "q", "dp", "dq", "qi", "x", "y"
    };
    for (size_t i = 0; i < sizeof(kStrFields) / sizeof(kStrFields[0]); i++) {
        if (!jwk_append_str_prop(ctx, obj, kStrFields[i], &b, &first, &bad_type)) goto fail;
        if (bad_type) goto data_err;
    }

    JSValue ext_v = JS_GetPropertyStr(ctx, obj, "ext");
    if (JS_IsException(ext_v)) goto fail;
    if (!JS_IsUndefined(ext_v)) {
        int ev = JS_ToBool(ctx, ext_v);
        JS_FreeValue(ctx, ext_v);
        if (ev < 0) goto fail;
        if (!first && !jbuf_push(&b, ",", 1u)) goto fail;
        first = false;
        const char *lit = ev ? "\"ext\":true" : "\"ext\":false";
        if (!jbuf_push(&b, lit, strlen(lit))) goto fail;
    }

    JSValue ops_v = JS_GetPropertyStr(ctx, obj, "key_ops");
    if (JS_IsException(ops_v)) goto fail;
    if (!JS_IsUndefined(ops_v)) {
        if (!JS_IsObject(ops_v)) { JS_FreeValue(ctx, ops_v); goto data_err; }
        JSValue lv = JS_GetPropertyStr(ctx, ops_v, "length");
        if (JS_IsException(lv)) { JS_FreeValue(ctx, ops_v); goto fail; }
        uint32_t n = 0;
        if (JS_ToUint32(ctx, &n, lv) < 0) { JS_FreeValue(ctx, lv); JS_FreeValue(ctx, ops_v); goto fail; }
        JS_FreeValue(ctx, lv);
        if (!first && !jbuf_push(&b, ",", 1u)) { JS_FreeValue(ctx, ops_v); goto fail; }
        first = false;
        if (!jbuf_push(&b, "\"key_ops\":[", 11u)) { JS_FreeValue(ctx, ops_v); goto fail; }
        for (uint32_t i = 0; i < n; i++) {
            JSValue item = JS_GetPropertyUint32(ctx, ops_v, i);
            if (JS_IsException(item)) { JS_FreeValue(ctx, ops_v); goto fail; }
            if (i > 0 && !jbuf_push(&b, ",", 1u)) { JS_FreeValue(ctx, item); JS_FreeValue(ctx, ops_v); goto fail; }
            uint8_t *sb = NULL; size_t slen = 0;
            bool ok = get_str_bytes(ctx, item, &sb, &slen, NULL);
            JS_FreeValue(ctx, item);
            if (!ok) { JS_FreeValue(ctx, ops_v); goto fail; }
            ok = jbuf_push_json_str(&b, sb, slen);
            free(sb);
            if (!ok) { JS_FreeValue(ctx, ops_v); goto fail; }
        }
        JS_FreeValue(ctx, ops_v);
        if (!jbuf_push(&b, "]", 1u)) goto fail;
    }

    JSValue oth_v = JS_GetPropertyStr(ctx, obj, "oth");
    if (JS_IsException(oth_v)) goto fail;
    if (!JS_IsUndefined(oth_v)) {
        JS_FreeValue(ctx, oth_v);
        if (!first && !jbuf_push(&b, ",", 1u)) goto fail;
        first = false;
        if (!jbuf_push(&b, "\"oth\":[]", 8u)) goto fail;
    }

    if (!jbuf_push(&b, "}", 1u)) goto fail;
    *out = b.data;
    *out_len = b.len;
    return true;

data_err:
    if (b.data) { jam_crypto_cleanse(b.data, b.cap); free(b.data); }
    jam_web_throw_dom_exception(ctx, "Invalid JWK member type", "DataError");
    return false;
fail:
    if (b.data) { jam_crypto_cleanse(b.data, b.cap); free(b.data); }
    if (!JS_HasException(ctx)) JS_ThrowOutOfMemory(ctx);
    return false;
}

static JSValue import_key_impl(
    JSContext *ctx,
    int fmt_id,
    const uint8_t *raw_data, size_t raw_len, bool is_jwk,
    JSValueConst alg_val,
    bool extractable,
    uint16_t usages)
{
    bool f_raw   = (fmt_id == WC_FMT_RAW);
    bool f_spki  = (fmt_id == WC_FMT_SPKI);
    bool f_pkcs8 = (fmt_id == WC_FMT_PKCS8);
    bool f_jwk   = (fmt_id == WC_FMT_JWK);
    if (!f_raw && !f_spki && !f_pkcs8 && !f_jwk) {
        return jam_web_throw_dom_exception(ctx, "Unsupported key format", "NotSupportedError");
    }
    if (f_jwk != is_jwk) {
        return JS_ThrowTypeError(ctx, "Key data type does not match format");
    }

    uint32_t alg_id = WC_ALG_UNKNOWN;
    JSValue alg_obj = JS_UNDEFINED;
    if (!parse_alg_id(ctx, alg_val, &alg_id, &alg_obj)) return JS_EXCEPTION;

    uint32_t hash_id = WC_ALG_UNKNOWN, crv_id = WC_CRV_UNKNOWN;
    if (alg_id == WC_ALG_HMAC || is_rsa_alg(alg_id)) {
        if (!JS_IsObject(alg_obj) || !parse_hash_id(ctx, alg_obj, &hash_id)) {
            JS_FreeValue(ctx, alg_obj); return JS_EXCEPTION;
        }
    }
    if (is_ec_alg(alg_id)) {
        if (!JS_IsObject(alg_obj) || !parse_curve_id(ctx, alg_obj, &crv_id)) {
            JS_FreeValue(ctx, alg_obj); return JS_EXCEPTION;
        }
    }

    uint32_t kty = 0, jwk_crv = 0, jwk_is_priv = 0, has_ext = 0, ext_val = 0, has_ops = 0, ops_mask = 0, fcount = 0;
    uint8_t *packed = NULL;
    size_t packed_len = 0;
    if (f_jwk) {
        size_t pcap = raw_len + 256u;
        packed = (uint8_t *)malloc(pcap);
        if (!packed) { JS_FreeValue(ctx, alg_obj); return JS_ThrowOutOfMemory(ctx); }
        uint64_t plen = 0;
        int32_t rc = jam_web_crypto_jwk_parse(safe_cp(raw_data, raw_len), raw_len, packed, pcap, &plen, 1);
        if (rc != 0) {
            jam_crypto_cleanse(packed, pcap); free(packed); JS_FreeValue(ctx, alg_obj);
            return throw_crypto_rc(ctx, rc, "Invalid JWK");
        }
        packed_len = (size_t)plen;
        kty = read_u32_le(packed);
        jwk_crv = read_u32_le(packed + 4u);
        jwk_is_priv = read_u32_le(packed + 8u);
        has_ext = read_u32_le(packed + 12u);
        ext_val = read_u32_le(packed + 16u);
        has_ops = read_u32_le(packed + 20u);
        ops_mask = read_u32_le(packed + 24u);
        fcount = read_u32_le(packed + 28u);
        if (has_ext && !ext_val && extractable) {
            jam_crypto_cleanse(packed, pcap); free(packed); JS_FreeValue(ctx, alg_obj);
            return jam_web_throw_dom_exception(ctx, "JWK ext=false conflicts with extractable=true", "DataError");
        }
        if (has_ops && (usages & (uint16_t)~ops_mask) != 0u) {
            jam_crypto_cleanse(packed, pcap); free(packed); JS_FreeValue(ctx, alg_obj);
            return jam_web_throw_dom_exception(ctx, "Requested usages exceed JWK key_ops", "DataError");
        }
        const uint8_t *up = NULL; size_t un = 0;
        if (jwk_find_field(packed + 32u, packed_len - 32u, fcount, WC_JWK_F_USE, &up, &un)) {
            const char *want = (alg_id == WC_ALG_HMAC || alg_id == WC_ALG_RSA_PKCS1 ||
                                alg_id == WC_ALG_RSA_PSS || alg_id == WC_ALG_ECDSA ||
                                alg_id == WC_ALG_ED25519)
                ? "sig"
                : ((is_aes_alg(alg_id) || alg_id == WC_ALG_RSA_OAEP || alg_id == WC_ALG_ECDH ||
                    alg_id == WC_ALG_X25519) ? "enc" : NULL);
            if (want && (un != 3u || memcmp(up, want, 3u) != 0)) {
                jam_crypto_cleanse(packed, pcap); free(packed); JS_FreeValue(ctx, alg_obj);
                return jam_web_throw_dom_exception(ctx, "JWK 'use' does not match algorithm", "DataError");
            }
        }
    }

    JSValue out_key = JS_EXCEPTION;
    if (is_aes_alg(alg_id) || alg_id == WC_ALG_HMAC || alg_id == WC_ALG_HKDF || alg_id == WC_ALG_PBKDF2) {
        if ((alg_id == WC_ALG_HKDF || alg_id == WC_ALG_PBKDF2) && !f_raw) {
            if (packed) { jam_crypto_cleanse(packed, packed_len); free(packed); }
            JS_FreeValue(ctx, alg_obj);
            return jam_web_throw_dom_exception(ctx, "Format not supported for HKDF/PBKDF2", "NotSupportedError");
        }
        if ((alg_id == WC_ALG_HKDF || alg_id == WC_ALG_PBKDF2) && extractable) {
            if (packed) { jam_crypto_cleanse(packed, packed_len); free(packed); }
            JS_FreeValue(ctx, alg_obj);
            return jam_web_throw_dom_exception(ctx, "HKDF/PBKDF2 keys cannot be extractable", "SyntaxError");
        }
        const uint8_t *kb = raw_data;
        size_t klen = raw_len;
        if (f_jwk) {
            if (kty != WC_JWK_KTY_OCT || !jwk_find_field(packed + 32u, packed_len - 32u, fcount, WC_JWK_F_K, &kb, &klen)) {
                jam_crypto_cleanse(packed, packed_len); free(packed); JS_FreeValue(ctx, alg_obj);
                return jam_web_throw_dom_exception(ctx, "Invalid oct JWK", "DataError");
            }
        } else if (!f_raw) {
            JS_FreeValue(ctx, alg_obj);
            return jam_web_throw_dom_exception(ctx, "Format not supported for symmetric key", "NotSupportedError");
        }
        if (jam_web_crypto_validate_usages(alg_id, WC_KEY_SECRET, usages, 0u) != 0) {
            if (packed) { jam_crypto_cleanse(packed, packed_len); free(packed); }
            JS_FreeValue(ctx, alg_obj);
            return jam_web_throw_dom_exception(ctx, "Invalid keyUsages for symmetric key", "SyntaxError");
        }
        uint32_t bits = (uint32_t)(klen * 8u);
        if (is_aes_alg(alg_id) && !is_valid_aes_bits(bits)) {
            if (packed) { jam_crypto_cleanse(packed, packed_len); free(packed); }
            JS_FreeValue(ctx, alg_obj);
            return jam_web_throw_dom_exception(ctx, "AES key must be 128, 192, or 256 bits", "DataError");
        }
        if (alg_id == WC_ALG_HMAC) {
            bool has_len = false;
            uint32_t opt_len = bits;
            if (JS_IsObject(alg_obj) && !prop_opt_u32(ctx, alg_obj, "length", bits, &opt_len, &has_len)) {
                if (packed) { jam_crypto_cleanse(packed, packed_len); free(packed); }
                JS_FreeValue(ctx, alg_obj); return JS_EXCEPTION;
            }
            if (klen == 0) {
                if (packed) { jam_crypto_cleanse(packed, packed_len); free(packed); }
                JS_FreeValue(ctx, alg_obj);
                return jam_web_throw_dom_exception(ctx, "HMAC key must not be empty", "DataError");
            }
            if (has_len) {
                if (opt_len == 0u || opt_len > bits || opt_len <= bits - 8u) {
                    if (packed) { jam_crypto_cleanse(packed, packed_len); free(packed); }
                    JS_FreeValue(ctx, alg_obj);
                    return jam_web_throw_dom_exception(ctx, "HMAC length mismatch", "DataError");
                }
                bits = opt_len;
            }
        }
        if (f_jwk) {
            const uint8_t *ap = NULL; size_t an = 0;
            if (jwk_find_field(packed + 32u, packed_len - 32u, fcount, WC_JWK_F_ALG, &ap, &an) &&
                !jwk_check_alg_str(alg_id, hash_id, 0u, bits, ap, an)) {
                jam_crypto_cleanse(packed, packed_len); free(packed); JS_FreeValue(ctx, alg_obj);
                return jam_web_throw_dom_exception(ctx, "JWK alg does not match import algorithm", "DataError");
            }
        }
        out_key = create_crypto_key(ctx, (uint8_t)alg_id, (uint8_t)hash_id, 0u, WC_KEY_SECRET,
                                    extractable ? 1u : 0u, usages, bits, NULL, 0u, kb, klen);
    } else if (is_rsa_alg(alg_id)) {
        if (f_raw) { JS_FreeValue(ctx, alg_obj); return jam_web_throw_dom_exception(ctx, "RSA does not support raw format", "NotSupportedError"); }
        uint32_t ktype = f_spki ? WC_KEY_PUBLIC : (f_pkcs8 ? WC_KEY_PRIVATE : (jwk_is_priv ? WC_KEY_PRIVATE : WC_KEY_PUBLIC));
        if (jam_web_crypto_validate_usages(alg_id, ktype, usages, ktype == WC_KEY_PUBLIC ? 1u : 0u) != 0) {
            if (packed) { jam_crypto_cleanse(packed, packed_len); free(packed); }
            JS_FreeValue(ctx, alg_obj);
            return jam_web_throw_dom_exception(ctx, "Invalid keyUsages for RSA key", "SyntaxError");
        }
        uint32_t mod_bits = 0;
        uint8_t pe[16];
        size_t pe_len = 0;
        uint8_t *der = NULL;
        size_t der_len = 0;
        int32_t rc = 0;
        if (f_spki) {
            rc = jam_crypto_rsa_spki_info(safe_cp(raw_data, raw_len), raw_len, &mod_bits, pe, sizeof(pe), &pe_len);
            if (rc == 0 && raw_len > 0) {
                der = (uint8_t *)malloc(raw_len);
                if (!der) {
                    JS_FreeValue(ctx, alg_obj);
                    return JS_ThrowOutOfMemory(ctx);
                }
                memcpy(der, raw_data, raw_len);
                der_len = raw_len;
            }
        } else if (f_pkcs8) {
            uint8_t spki_tmp[4096];
            size_t spki_tmp_len = 0;
            rc = jam_crypto_rsa_pkcs8_to_spki(safe_cp(raw_data, raw_len), raw_len,
                                              spki_tmp, sizeof(spki_tmp), &spki_tmp_len, &mod_bits, pe, sizeof(pe), &pe_len);
            if (rc == 0 && raw_len > 0) {
                der = (uint8_t *)malloc(raw_len);
                if (!der) {
                    JS_FreeValue(ctx, alg_obj);
                    return JS_ThrowOutOfMemory(ctx);
                }
                memcpy(der, raw_data, raw_len);
                der_len = raw_len;
            }
        } else {
            if (kty != WC_JWK_KTY_RSA) {
                jam_crypto_cleanse(packed, packed_len); free(packed); JS_FreeValue(ctx, alg_obj);
                return jam_web_throw_dom_exception(ctx, "Expected RSA JWK", "DataError");
            }
            const uint8_t *ap = NULL; size_t an = 0;
            if (jwk_find_field(packed + 32u, packed_len - 32u, fcount, WC_JWK_F_ALG, &ap, &an) &&
                !jwk_check_alg_str(alg_id, hash_id, 0u, 0u, ap, an)) {
                jam_crypto_cleanse(packed, packed_len); free(packed); JS_FreeValue(ctx, alg_obj);
                return jam_web_throw_dom_exception(ctx, "JWK alg mismatch", "DataError");
            }
            size_t dcap = raw_len * 4u + 1024u;
            der = (uint8_t *)malloc(dcap);
            if (!der) { jam_crypto_cleanse(packed, packed_len); free(packed); JS_FreeValue(ctx, alg_obj); return JS_ThrowOutOfMemory(ctx); }
            rc = jam_crypto_rsa_import_jwk_fields(packed + 32u, packed_len - 32u, fcount, jwk_is_priv ? 1 : 0,
                                                  der, dcap, &der_len, &mod_bits, pe, sizeof(pe), &pe_len);
        }
        if (rc != 0) {
            if (der) { jam_crypto_cleanse(der, der_len); free(der); }
            if (packed) { jam_crypto_cleanse(packed, packed_len); free(packed); }
            JS_FreeValue(ctx, alg_obj);
            return throw_crypto_rc(ctx, rc, "Invalid RSA key data");
        }
        out_key = create_crypto_key(ctx, (uint8_t)alg_id, (uint8_t)hash_id, 0u, (uint8_t)ktype,
                                    extractable ? 1u : 0u, usages, mod_bits, pe, pe_len, der, der_len);
        if (der) { jam_crypto_cleanse(der, der_len); free(der); }
    } else if (is_ec_alg(alg_id)) {
        uint32_t ktype = (f_raw || f_spki) ? WC_KEY_PUBLIC : (f_pkcs8 ? WC_KEY_PRIVATE : (jwk_is_priv ? WC_KEY_PRIVATE : WC_KEY_PUBLIC));
        if (jam_web_crypto_validate_usages(alg_id, ktype, usages, ktype == WC_KEY_PUBLIC ? 1u : 0u) != 0) {
            if (packed) { jam_crypto_cleanse(packed, packed_len); free(packed); }
            JS_FreeValue(ctx, alg_obj);
            return jam_web_throw_dom_exception(ctx, "Invalid keyUsages for EC key", "SyntaxError");
        }
        uint8_t der[512];
        size_t der_len = 0;
        int32_t rc = 0;
        if (f_raw) {
            rc = jam_crypto_ec_import_raw(crv_id, safe_cp(raw_data, raw_len), raw_len, der, sizeof(der), &der_len);
        } else if (f_spki) {
            rc = jam_crypto_ec_spki_validate(crv_id, safe_cp(raw_data, raw_len), raw_len);
            if (rc == 0) {
                uint8_t raw_pt[256];
                size_t raw_pt_len = 0;
                rc = jam_crypto_ec_export_raw(crv_id, safe_cp(raw_data, raw_len), raw_len, raw_pt, sizeof(raw_pt), &raw_pt_len);
                if (rc == 0) {
                    rc = jam_crypto_ec_import_raw(crv_id, raw_pt, raw_pt_len, der, sizeof(der), &der_len);
                }
            }
        } else if (f_pkcs8) {
            uint8_t spki_tmp[512]; size_t spki_tmp_len = 0;
            rc = jam_crypto_ec_pkcs8_to_spki(crv_id, safe_cp(raw_data, raw_len), raw_len, spki_tmp, sizeof(spki_tmp), &spki_tmp_len);
            if (rc == 0 && raw_len <= sizeof(der)) { memcpy(der, raw_data, raw_len); der_len = raw_len; }
            else if (rc == 0) rc = JAM_CRYPTO_ERR_DATA;
        } else {
            if (kty != WC_JWK_KTY_EC || jwk_crv != crv_id) {
                jam_crypto_cleanse(packed, packed_len); free(packed); JS_FreeValue(ctx, alg_obj);
                return jam_web_throw_dom_exception(ctx, "EC JWK kty/crv mismatch", "DataError");
            }
            const uint8_t *ap = NULL; size_t an = 0;
            if (jwk_find_field(packed + 32u, packed_len - 32u, fcount, WC_JWK_F_ALG, &ap, &an) &&
                !jwk_check_alg_str(alg_id, 0u, crv_id, 0u, ap, an)) {
                jam_crypto_cleanse(packed, packed_len); free(packed); JS_FreeValue(ctx, alg_obj);
                return jam_web_throw_dom_exception(ctx, "EC JWK alg mismatch", "DataError");
            }
            rc = jam_crypto_ec_import_jwk_fields(crv_id, packed + 32u, packed_len - 32u, fcount,
                                                 jwk_is_priv ? 1 : 0, der, sizeof(der), &der_len);
        }
        if (rc != 0) {
            jam_crypto_cleanse(der, sizeof(der));
            if (packed) { jam_crypto_cleanse(packed, packed_len); free(packed); }
            JS_FreeValue(ctx, alg_obj);
            return throw_crypto_rc(ctx, rc, "Invalid EC key data");
        }
        out_key = create_crypto_key(ctx, (uint8_t)alg_id, 0u, (uint8_t)crv_id, (uint8_t)ktype,
                                    extractable ? 1u : 0u, usages, 0u, NULL, 0u, der, der_len);
        jam_crypto_cleanse(der, sizeof(der));
    } else if (is_okp_alg(alg_id)) {
        uint32_t expected_crv = (alg_id == WC_ALG_ED25519) ? WC_CRV_ED25519 : WC_CRV_X25519;
        uint32_t ktype = (f_raw || f_spki) ? WC_KEY_PUBLIC : (f_pkcs8 ? WC_KEY_PRIVATE : (jwk_is_priv ? WC_KEY_PRIVATE : WC_KEY_PUBLIC));
        if (jam_web_crypto_validate_usages(alg_id, ktype, usages, ktype == WC_KEY_PUBLIC ? 1u : 0u) != 0) {
            if (packed) { jam_crypto_cleanse(packed, packed_len); free(packed); }
            JS_FreeValue(ctx, alg_obj);
            return jam_web_throw_dom_exception(ctx, "Invalid keyUsages for OKP key", "SyntaxError");
        }
        uint8_t mat[32];
        int32_t rc = JAM_CRYPTO_ERR_DATA;
        if (f_raw) {
            if (raw_len == 32u) {
                memcpy(mat, raw_data, 32u);
                rc = JAM_CRYPTO_OK;
            }
        } else if (f_spki) {
            uint64_t mlen = 0u;
            rc = jam_web_crypto_okp_parse_spki(alg_id, safe_cp(raw_data, raw_len), raw_len, mat, sizeof(mat), &mlen, 1);
            if (rc == JAM_CRYPTO_OK && mlen != 32u) rc = JAM_CRYPTO_ERR_DATA;
        } else if (f_pkcs8) {
            uint8_t parsed[64];
            uint64_t plen = 0u;
            rc = jam_web_crypto_okp_parse_pkcs8(alg_id, safe_cp(raw_data, raw_len), raw_len, parsed, sizeof(parsed), &plen, 1);
            if (rc == JAM_CRYPTO_OK && (plen == 32u || plen == 64u)) {
                memcpy(mat, parsed, 32u);
                if (plen == 64u) {
                    uint8_t derived_pub[32];
                    rc = jam_crypto_okp_pub_from_priv(alg_id == WC_ALG_X25519 ? 1 : 0, mat, derived_pub);
                    if (rc == JAM_CRYPTO_OK && !ct_eq_32(derived_pub, parsed + 32u)) {
                        rc = JAM_CRYPTO_ERR_DATA;
                    }
                }
            } else if (rc == JAM_CRYPTO_OK) {
                rc = JAM_CRYPTO_ERR_DATA;
            }
            jam_crypto_cleanse(parsed, sizeof(parsed));
        } else {
            if (kty != WC_JWK_KTY_OKP || jwk_crv != expected_crv) {
                jam_crypto_cleanse(packed, packed_len); free(packed); JS_FreeValue(ctx, alg_obj);
                return jam_web_throw_dom_exception(ctx, "OKP JWK kty/crv mismatch", "DataError");
            }
            const uint8_t *ap = NULL; size_t an = 0;
            if (jwk_find_field(packed + 32u, packed_len - 32u, fcount, WC_JWK_F_ALG, &ap, &an) &&
                !jwk_check_alg_str(alg_id, 0u, expected_crv, 0u, ap, an)) {
                jam_crypto_cleanse(packed, packed_len); free(packed); JS_FreeValue(ctx, alg_obj);
                return jam_web_throw_dom_exception(ctx, "OKP JWK alg mismatch", "DataError");
            }
            const uint8_t *xp = NULL; size_t xn = 0;
            if (!jwk_find_field(packed + 32u, packed_len - 32u, fcount, WC_JWK_F_X, &xp, &xn) || xn != 32u) {
                rc = JAM_CRYPTO_ERR_DATA;
            } else if (jwk_is_priv) {
                const uint8_t *dp = NULL; size_t dn = 0;
                if (!jwk_find_field(packed + 32u, packed_len - 32u, fcount, WC_JWK_F_EC_D, &dp, &dn) || dn != 32u) {
                    rc = JAM_CRYPTO_ERR_DATA;
                } else {
                    memcpy(mat, dp, 32u);
                    uint8_t derived_pub[32];
                    rc = jam_crypto_okp_pub_from_priv(alg_id == WC_ALG_X25519 ? 1 : 0, mat, derived_pub);
                    if (rc == JAM_CRYPTO_OK && !ct_eq_32(derived_pub, xp)) {
                        rc = JAM_CRYPTO_ERR_DATA;
                    }
                }
            } else {
                memcpy(mat, xp, 32u);
                rc = JAM_CRYPTO_OK;
            }
        }
        if (rc != JAM_CRYPTO_OK) {
            jam_crypto_cleanse(mat, sizeof(mat));
            if (packed) { jam_crypto_cleanse(packed, packed_len); free(packed); }
            JS_FreeValue(ctx, alg_obj);
            return throw_crypto_rc(ctx, rc, "Invalid OKP key data");
        }
        out_key = create_crypto_key(ctx, (uint8_t)alg_id, 0u, (uint8_t)expected_crv, (uint8_t)ktype,
                                    extractable ? 1u : 0u, usages, 0u, NULL, 0u, mat, sizeof(mat));
        jam_crypto_cleanse(mat, sizeof(mat));
    } else {
        out_key = jam_web_throw_dom_exception(ctx, "Unsupported importKey algorithm", "NotSupportedError");
    }

    if (packed) { jam_crypto_cleanse(packed, packed_len); free(packed); }
    JS_FreeValue(ctx, alg_obj);
    return out_key;
}

static JSValue subtle_import_key(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (!require_subtle_brand(ctx, this_val)) return reject_current_exception(ctx);
    if (argc < 5) return reject_promise(ctx, JS_NewTypeError(ctx, "importKey requires 5 arguments"));
    int fmt_id = parse_key_format(ctx, argv[0]);
    if (fmt_id < 0) return reject_current_exception(ctx);
    bool is_jwk = (fmt_id == WC_FMT_JWK);

    /* Normalize algorithm (and trigger any getters) BEFORE snapshotting keyData per WebCrypto spec. */
    uint32_t pre_alg_id = WC_ALG_UNKNOWN;
    JSValue pre_alg_obj = JS_UNDEFINED;
    if (!parse_alg_id(ctx, argv[2], &pre_alg_id, &pre_alg_obj)) return reject_current_exception(ctx);
    JSValue norm_alg = JS_NewObject(ctx);
    if (JS_IsException(norm_alg)) { JS_FreeValue(ctx, pre_alg_obj); return reject_current_exception(ctx); }
    JS_SetPropertyStr(ctx, norm_alg, "name", JS_NewString(ctx, alg_canonical_name(pre_alg_id)));
    if (pre_alg_id == WC_ALG_HMAC || is_rsa_alg(pre_alg_id)) {
        uint32_t h_id = WC_ALG_UNKNOWN;
        if (!JS_IsObject(pre_alg_obj) || !parse_hash_id(ctx, pre_alg_obj, &h_id)) {
            JS_FreeValue(ctx, norm_alg); JS_FreeValue(ctx, pre_alg_obj);
            return reject_current_exception(ctx);
        }
        JS_SetPropertyStr(ctx, norm_alg, "hash", JS_NewString(ctx, alg_canonical_name(h_id)));
        if (pre_alg_id == WC_ALG_HMAC) {
            bool has_len = false;
            uint32_t opt_len = 0;
            if (!prop_opt_u32(ctx, pre_alg_obj, "length", 0u, &opt_len, &has_len)) {
                JS_FreeValue(ctx, norm_alg); JS_FreeValue(ctx, pre_alg_obj);
                return reject_current_exception(ctx);
            }
            if (has_len) JS_SetPropertyStr(ctx, norm_alg, "length", JS_NewUint32(ctx, opt_len));
        }
    } else if (is_ec_alg(pre_alg_id)) {
        uint32_t c_id = WC_CRV_UNKNOWN;
        if (!JS_IsObject(pre_alg_obj) || !parse_curve_id(ctx, pre_alg_obj, &c_id)) {
            JS_FreeValue(ctx, norm_alg); JS_FreeValue(ctx, pre_alg_obj);
            return reject_current_exception(ctx);
        }
        JS_SetPropertyStr(ctx, norm_alg, "namedCurve", JS_NewString(ctx, curve_canonical_name(c_id)));
    }
    JS_FreeValue(ctx, pre_alg_obj);

    bool extractable = JS_ToBool(ctx, argv[3]) != 0;
    uint16_t usages = 0;
    if (!parse_usages_array(ctx, argv[4], &usages)) {
        JS_FreeValue(ctx, norm_alg); return reject_current_exception(ctx);
    }

    uint8_t *raw = NULL; size_t raw_len = 0;
    if (is_jwk) {
        if (!JS_IsObject(argv[1])) {
            JS_FreeValue(ctx, norm_alg);
            return reject_promise(ctx, JS_NewTypeError(ctx, "JWK keyData must be an object"));
        }
        if (!serialize_jwk_obj_to_json(ctx, argv[1], &raw, &raw_len)) {
            JS_FreeValue(ctx, norm_alg); return reject_current_exception(ctx);
        }
    } else {
        if (JS_IsException(copy_unshared_buf(ctx, argv[1], &raw, &raw_len))) {
            JS_FreeValue(ctx, norm_alg); return reject_current_exception(ctx);
        }
    }
    JSValue key = import_key_impl(ctx, fmt_id, raw, raw_len, is_jwk, norm_alg, extractable, usages);
    JS_FreeValue(ctx, norm_alg);
    if (raw) { jam_crypto_cleanse(raw, raw_len); free(raw); }
    if (JS_IsException(key)) return reject_current_exception(ctx);
    return resolve_promise(ctx, key);
}

static JSValue export_key_impl(
    JSContext *ctx, int fmt_id, const JamCryptoKeyRef *key_ref,
    bool *out_is_jwk, uint8_t **out_jwk_json, size_t *out_jwk_len)
{
    if (out_is_jwk) *out_is_jwk = false;
    if (out_jwk_json) *out_jwk_json = NULL;
    if (out_jwk_len) *out_jwk_len = 0;
    const JamCryptoKeySlot *key = resolve_key_ref(ctx, key_ref);
    if (!key) return JS_EXCEPTION;
    /* WebCrypto exportKey: NotSupportedError checks precede InvalidAccessError (extractable). */
    if (key->alg_id == WC_ALG_HKDF || key->alg_id == WC_ALG_PBKDF2) {
        return jam_web_throw_dom_exception(ctx, "Algorithm does not support exportKey", "NotSupportedError");
    }
    bool f_raw   = (fmt_id == WC_FMT_RAW);
    bool f_spki  = (fmt_id == WC_FMT_SPKI);
    bool f_pkcs8 = (fmt_id == WC_FMT_PKCS8);
    bool f_jwk   = (fmt_id == WC_FMT_JWK);
    if (!f_raw && !f_spki && !f_pkcs8 && !f_jwk) {
        return jam_web_throw_dom_exception(ctx, "Unsupported export format", "NotSupportedError");
    }
    if (f_raw && (is_rsa_alg(key->alg_id) || ((is_ec_alg(key->alg_id) || is_okp_alg(key->alg_id)) && key->key_type != WC_KEY_PUBLIC))) {
        return jam_web_throw_dom_exception(ctx, "Format 'raw' is not supported for this key", "NotSupportedError");
    }
    if ((f_spki || f_pkcs8) && key->key_type == WC_KEY_SECRET) {
        return jam_web_throw_dom_exception(ctx, "Format not supported for symmetric key", "NotSupportedError");
    }
    if (!key->extractable) {
        return jam_web_throw_dom_exception(ctx, "CryptoKey is not extractable", "InvalidAccessError");
    }
    if (f_raw) {
        if (key->key_type == WC_KEY_SECRET) {
            return new_array_buffer_copy(ctx, key->material, key->material_len);
        }
        if (is_ec_alg(key->alg_id) && key->key_type == WC_KEY_PUBLIC) {
            uint8_t raw[256]; size_t rlen = 0;
            int32_t rc = jam_crypto_ec_export_raw(key->crv_id, key->material, key->material_len, raw, sizeof(raw), &rlen);
            if (rc != 0) return throw_crypto_rc(ctx, rc, "EC raw export failed");
            return new_array_buffer_copy(ctx, raw, rlen);
        }
        if (is_okp_alg(key->alg_id) && key->key_type == WC_KEY_PUBLIC) {
            return new_array_buffer_copy(ctx, key->material, key->material_len);
        }
        return jam_web_throw_dom_exception(ctx, "Key does not support raw export", "NotSupportedError");
    }
    if (f_spki) {
        if (key->key_type != WC_KEY_PUBLIC) {
            return jam_web_throw_dom_exception(ctx, "Only public keys support spki export", "InvalidAccessError");
        }
        if (is_okp_alg(key->alg_id)) {
            uint8_t spki[44]; uint64_t slen = 0u;
            int32_t rc = jam_web_crypto_okp_encode_spki(key->alg_id, key->material, key->material_len, spki, sizeof(spki), &slen, 1);
            if (rc != 0 || slen != 44u) return throw_crypto_rc(ctx, rc != 0 ? rc : JAM_CRYPTO_ERR_OPERATION, "OKP spki export failed");
            return new_array_buffer_copy(ctx, spki, (size_t)slen);
        }
        return new_array_buffer_copy(ctx, key->material, key->material_len);
    }
    if (f_pkcs8) {
        if (key->key_type != WC_KEY_PRIVATE) {
            return jam_web_throw_dom_exception(ctx, "Only private keys support pkcs8 export", "InvalidAccessError");
        }
        if (is_okp_alg(key->alg_id)) {
            uint8_t pkcs8[48]; uint64_t plen = 0u;
            int32_t rc = jam_web_crypto_okp_encode_pkcs8(key->alg_id, key->material, key->material_len, pkcs8, sizeof(pkcs8), &plen, 1);
            if (rc != 0 || plen != 48u) {
                jam_crypto_cleanse(pkcs8, sizeof(pkcs8));
                return throw_crypto_rc(ctx, rc != 0 ? rc : JAM_CRYPTO_ERR_OPERATION, "OKP pkcs8 export failed");
            }
            JSValue ab = new_array_buffer_copy(ctx, pkcs8, (size_t)plen);
            jam_crypto_cleanse(pkcs8, sizeof(pkcs8));
            return ab;
        }
        return new_array_buffer_copy(ctx, key->material, key->material_len);
    }
    /* f_jwk */
    if (out_is_jwk) *out_is_jwk = true;
    uint32_t kty = (key->key_type == WC_KEY_SECRET)
        ? WC_JWK_KTY_OCT
        : (is_rsa_alg(key->alg_id)
            ? WC_JWK_KTY_RSA
            : (is_okp_alg(key->alg_id) ? WC_JWK_KTY_OKP : WC_JWK_KTY_EC));
    const char *alg_s = NULL;
    bool has_alg = jwk_alg_str_for(key->alg_id, key->hash_id, key->length_bits, &alg_s);
    size_t pcap = key->material_len * 2u + 512u;
    uint8_t *packed = (uint8_t *)malloc(pcap);
    if (!packed) return JS_ThrowOutOfMemory(ctx);
    size_t pos = 32u;
    uint32_t fcount = 0u;
    if (has_alg) {
        size_t slen = strlen(alg_s);
        write_u32_le(packed + pos, WC_JWK_F_ALG);
        write_u32_le(packed + pos + 4u, (uint32_t)slen);
        memcpy(packed + pos + 8u, alg_s, slen);
        pos += 8u + slen;
        fcount++;
    }
    if (kty == WC_JWK_KTY_OCT) {
        write_u32_le(packed + pos, WC_JWK_F_K);
        write_u32_le(packed + pos + 4u, (uint32_t)key->material_len);
        if (key->material_len > 0) memcpy(packed + pos + 8u, key->material, key->material_len);
        pos += 8u + key->material_len;
        fcount++;
    } else if (kty == WC_JWK_KTY_RSA) {
        size_t flen = 0; uint32_t rcnt = 0;
        int32_t rc = jam_crypto_rsa_export_jwk_fields(key->material, key->material_len, key->key_type == WC_KEY_PRIVATE ? 1 : 0,
                                                      packed + pos, pcap - pos, &flen, &rcnt);
        if (rc != 0) { jam_crypto_cleanse(packed, pcap); free(packed); return throw_crypto_rc(ctx, rc, "RSA JWK export failed"); }
        pos += flen;
        fcount += rcnt;
    } else if (kty == WC_JWK_KTY_OKP) {
        if (key->material_len != 32u) {
            jam_crypto_cleanse(packed, pcap); free(packed);
            return throw_crypto_rc(ctx, JAM_CRYPTO_ERR_OPERATION, "OKP key material invalid");
        }
        uint8_t pub32[32];
        if (key->key_type == WC_KEY_PRIVATE) {
            int32_t rc = jam_crypto_okp_pub_from_priv(key->alg_id == WC_ALG_X25519 ? 1 : 0, key->material, pub32);
            if (rc != 0) {
                jam_crypto_cleanse(packed, pcap); free(packed);
                return throw_crypto_rc(ctx, rc, "OKP public key derivation failed");
            }
        } else {
            memcpy(pub32, key->material, 32u);
        }
        write_u32_le(packed + pos, WC_JWK_F_X);
        write_u32_le(packed + pos + 4u, 32u);
        memcpy(packed + pos + 8u, pub32, 32u);
        pos += 40u;
        fcount++;
        if (key->key_type == WC_KEY_PRIVATE) {
            write_u32_le(packed + pos, WC_JWK_F_EC_D);
            write_u32_le(packed + pos + 4u, 32u);
            memcpy(packed + pos + 8u, key->material, 32u);
            pos += 40u;
            fcount++;
        }
    } else {
        size_t flen = 0; uint32_t ecnt = 0;
        int32_t rc = jam_crypto_ec_export_jwk_fields(key->crv_id, key->material, key->material_len, key->key_type == WC_KEY_PRIVATE ? 1 : 0,
                                                     packed + pos, pcap - pos, &flen, &ecnt);
        if (rc != 0) { jam_crypto_cleanse(packed, pcap); free(packed); return throw_crypto_rc(ctx, rc, "EC JWK export failed"); }
        pos += flen;
        fcount += ecnt;
    }
    write_u32_le(packed, kty);
    write_u32_le(packed + 4u, key->crv_id);
    write_u32_le(packed + 8u, key->key_type == WC_KEY_PRIVATE ? 1u : 0u);
    write_u32_le(packed + 12u, 1u);
    write_u32_le(packed + 16u, key->extractable ? 1u : 0u);
    write_u32_le(packed + 20u, 1u);
    write_u32_le(packed + 24u, key->usages);
    write_u32_le(packed + 28u, fcount);

    size_t jcap = pos * 2u + 512u;
    uint8_t *json = (uint8_t *)malloc(jcap + 1u);
    if (!json) { jam_crypto_cleanse(packed, pcap); free(packed); return JS_ThrowOutOfMemory(ctx); }
    uint64_t jlen = 0;
    int32_t rc = jam_web_crypto_jwk_format(packed, pos, json, jcap, &jlen, 1);
    jam_crypto_cleanse(packed, pcap);
    free(packed);
    if (rc != 0 || jlen > jcap) { jam_crypto_cleanse(json, jcap + 1u); free(json); return throw_crypto_rc(ctx, rc != 0 ? rc : JAM_CRYPTO_ERR_OPERATION, "JWK format failed"); }
    json[jlen] = '\0';
    if (out_jwk_json && out_jwk_len) {
        *out_jwk_json = json;
        *out_jwk_len = (size_t)jlen;
        return JS_UNDEFINED;
    }
    JSValue obj = JS_ParseJSON(ctx, (const char *)json, (size_t)jlen, "<jwk>");
    jam_crypto_cleanse(json, jcap + 1u);
    free(json);
    return obj;
}

static JSValue subtle_export_key(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (!require_subtle_brand(ctx, this_val)) return reject_current_exception(ctx);
    if (argc < 2) return reject_promise(ctx, JS_NewTypeError(ctx, "exportKey requires 2 arguments"));
    JamCryptoKeyRef key_ref;
    if (!unwrap_crypto_key_ref(ctx, argv[1], "key", &key_ref)) return reject_current_exception(ctx);
    int fmt_id = parse_key_format(ctx, argv[0]);
    if (fmt_id < 0) return reject_current_exception(ctx);
    JSValue res = export_key_impl(ctx, fmt_id, &key_ref, NULL, NULL, NULL);
    if (JS_IsException(res)) return reject_current_exception(ctx);
    return resolve_promise(ctx, res);
}

/* ---- deriveBits & deriveKey ---- */

static int32_t run_derive_bits(
    JSContext *ctx, uint32_t alg_id, JSValueConst alg_obj,
    const JamCryptoKeyRef *base_ref, bool has_len, uint32_t length_bits,
    uint8_t **out_buf, size_t *out_len)
{
    size_t nbytes = (size_t)(((uint64_t)length_bits + 7u) / 8u);
    if (alg_id == WC_ALG_HKDF) {
        uint32_t hash_id = WC_ALG_UNKNOWN;
        uint8_t *salt = NULL, *info = NULL;
        size_t salt_len = 0, info_len = 0;
        bool has_salt = false, has_info = false;
        if (!JS_IsObject(alg_obj) || !parse_hash_id(ctx, alg_obj, &hash_id) ||
            !prop_opt_buf(ctx, alg_obj, "salt", &salt, &salt_len, &has_salt) ||
            !prop_opt_buf(ctx, alg_obj, "info", &info, &info_len, &has_info)) {
            free(salt); free(info); return -999;
        }
        if (!has_salt || !has_info) {
            free(salt); free(info);
            JS_ThrowTypeError(ctx, "HkdfParams requires 'salt' and 'info'");
            return -999;
        }
        if (!has_len || (length_bits & 7u) != 0u) {
            free(salt); free(info);
            return JAM_CRYPTO_ERR_OPERATION;
        }
        const JamCryptoKeySlot *base_key = key_store_get(base_ref->store, base_ref->handle);
        if (!base_key) { free(salt); free(info); return JAM_CRYPTO_ERR_INVALID_ACCESS; }
        uint8_t *res = (uint8_t *)malloc(nbytes ? nbytes : 1u);
        if (!res) { free(salt); free(info); return JAM_CRYPTO_ERR_OPERATION; }
        uint64_t olen = 0;
        int32_t rc = jam_web_crypto_hkdf_derive(
            hash_id, safe_cp(base_key->material, base_key->material_len), base_key->material_len,
            safe_cp(salt, salt_len), salt_len, safe_cp(info, info_len), info_len,
            nbytes, safe_mp(res, nbytes), nbytes, &olen, 1);
        free(salt); free(info);
        if (rc != 0) { jam_crypto_cleanse(res, nbytes ? nbytes : 1u); free(res); return rc; }
        *out_buf = res; *out_len = nbytes;
        return 0;
    }
    if (alg_id == WC_ALG_PBKDF2) {
        uint32_t hash_id = WC_ALG_UNKNOWN, iterations = 0;
        uint8_t *salt = NULL; size_t salt_len = 0; bool has_salt = false;
        if (!JS_IsObject(alg_obj) || !parse_hash_id(ctx, alg_obj, &hash_id) ||
            !prop_opt_buf(ctx, alg_obj, "salt", &salt, &salt_len, &has_salt) ||
            !prop_req_u32(ctx, alg_obj, "iterations", &iterations)) {
            free(salt); return -999;
        }
        if (!has_salt) { free(salt); JS_ThrowTypeError(ctx, "Pbkdf2Params requires 'salt'"); return -999; }
        if (!has_len || (length_bits & 7u) != 0u) {
            free(salt); return JAM_CRYPTO_ERR_OPERATION;
        }
        if (nbytes == 0u) {
            free(salt);
            *out_buf = NULL;
            *out_len = 0u;
            return 0;
        }
        const JamCryptoKeySlot *base_key = key_store_get(base_ref->store, base_ref->handle);
        if (!base_key) { free(salt); return JAM_CRYPTO_ERR_INVALID_ACCESS; }
        uint8_t *res = (uint8_t *)malloc(nbytes);
        if (!res) { free(salt); return JAM_CRYPTO_ERR_OPERATION; }
        int32_t rc = jam_crypto_pbkdf2_derive(
            hash_id, safe_cp(base_key->material, base_key->material_len), base_key->material_len,
            safe_cp(salt, salt_len), salt_len, iterations, res, nbytes);
        free(salt);
        if (rc != 0) { jam_crypto_cleanse(res, nbytes); free(res); return rc; }
        *out_buf = res; *out_len = nbytes;
        return 0;
    }
    if (alg_id == WC_ALG_ECDH || alg_id == WC_ALG_X25519) {
        if (!JS_IsObject(alg_obj)) return JAM_CRYPTO_ERR_TYPE;
        JSValue pv = JS_GetPropertyStr(ctx, alg_obj, "public");
        if (JS_IsException(pv)) return -999;
        JamCryptoKeyRef pub_ref;
        if (!unwrap_crypto_key_ref(ctx, pv, "public", &pub_ref)) {
            JS_FreeValue(ctx, pv);
            return -999;
        }
        const JamCryptoKeySlot *base_key = key_store_get(base_ref->store, base_ref->handle);
        const JamCryptoKeySlot *pub = key_store_get(pub_ref.store, pub_ref.handle);
        if (!base_key || !pub || pub->alg_id != alg_id || pub->key_type != WC_KEY_PUBLIC ||
            (alg_id == WC_ALG_ECDH && pub->crv_id != base_key->crv_id)) {
            JS_FreeValue(ctx, pv);
            return JAM_CRYPTO_ERR_INVALID_ACCESS;
        }
        uint8_t full[128];
        size_t full_len = 0;
        int32_t rc = 0;
        if (alg_id == WC_ALG_X25519) {
            if (base_key->material_len != 32u || pub->material_len != 32u) {
                rc = JAM_CRYPTO_ERR_OPERATION;
            } else {
                rc = jam_crypto_x25519_derive(base_key->material, pub->material, full);
                full_len = 32u;
            }
        } else {
            rc = jam_crypto_ec_derive_bits(
                base_key->crv_id, base_key->material, base_key->material_len,
                pub->material, pub->material_len, full, sizeof(full), &full_len);
        }
        JS_FreeValue(ctx, pv);
        if (rc != 0) return rc;
        if (has_len && (uint64_t)length_bits > (uint64_t)full_len * 8u) {
            jam_crypto_cleanse(full, sizeof(full));
            return JAM_CRYPTO_ERR_OPERATION;
        }
        size_t out_n = has_len ? nbytes : full_len;
        uint8_t *res = (uint8_t *)malloc(out_n ? out_n : 1u);
        if (!res) { jam_crypto_cleanse(full, sizeof(full)); return JAM_CRYPTO_ERR_OPERATION; }
        if (out_n > 0) memcpy(res, full, out_n);
        if (has_len && out_n > 0 && (length_bits & 7u) != 0u) {
            uint8_t mask = (uint8_t)(0xFFu << (8u - (length_bits & 7u)));
            res[out_n - 1u] &= mask;
        }
        jam_crypto_cleanse(full, sizeof(full));
        *out_buf = res; *out_len = out_n;
        return 0;
    }
    return JAM_CRYPTO_ERR_NOT_SUPPORTED;
}

static JSValue subtle_derive_bits(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (!require_subtle_brand(ctx, this_val)) return reject_current_exception(ctx);
    if (argc < 2) return reject_promise(ctx, JS_NewTypeError(ctx, "deriveBits requires at least 2 arguments"));
    uint32_t alg_id = WC_ALG_UNKNOWN;
    JSValue alg_obj = JS_UNDEFINED;
    if (!parse_alg_id(ctx, argv[0], &alg_id, &alg_obj)) return reject_current_exception(ctx);
    JamCryptoKeyRef base_ref;
    if (!unwrap_crypto_key_ref(ctx, argv[1], "baseKey", &base_ref)) {
        JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx);
    }
    const JamCryptoKeySlot *b0 = resolve_key_ref(ctx, &base_ref);
    if (!b0) { JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx); }
    if (b0->alg_id != alg_id || (b0->usages & WC_USE_DERIVE_BITS) == 0u) {
        JS_FreeValue(ctx, alg_obj);
        return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_INVALID_ACCESS, "baseKey does not support deriveBits");
    }
    bool has_len = (argc >= 3 && !JS_IsUndefined(argv[2]) && !JS_IsNull(argv[2]));
    uint32_t length_bits = 0;
    if (has_len) {
        double d = 0.0;
        if (JS_ToFloat64(ctx, &d, argv[2]) < 0) {
            JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx);
        }
        if (!isfinite(d)) {
            JS_FreeValue(ctx, alg_obj);
            return reject_promise(ctx, JS_NewTypeError(ctx, "deriveBits length is out of range"));
        }
        d = trunc(d);
        if (d < 0.0 || d > 4294967295.0) {
            JS_FreeValue(ctx, alg_obj);
            return reject_promise(ctx, JS_NewTypeError(ctx, "deriveBits length is out of range"));
        }
        length_bits = (uint32_t)d;
    }
    uint8_t *out = NULL; size_t out_len = 0;
    int32_t rc = run_derive_bits(ctx, alg_id, alg_obj, &base_ref, has_len, length_bits, &out, &out_len);
    JS_FreeValue(ctx, alg_obj);
    if (rc == -999) return reject_current_exception(ctx);
    if (rc != 0) return reject_crypto_rc(ctx, rc, "deriveBits failed");
    JSValue ab = new_array_buffer_copy(ctx, out, out_len);
    if (out) { jam_crypto_cleanse(out, out_len); free(out); }
    if (JS_IsException(ab)) return reject_current_exception(ctx);
    return resolve_promise(ctx, ab);
}

static JSValue subtle_derive_key(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (!require_subtle_brand(ctx, this_val)) return reject_current_exception(ctx);
    if (argc < 5) return reject_promise(ctx, JS_NewTypeError(ctx, "deriveKey requires 5 arguments"));
    uint32_t alg_id = WC_ALG_UNKNOWN, dk_alg = WC_ALG_UNKNOWN;
    JSValue alg_obj = JS_UNDEFINED, dk_obj = JS_UNDEFINED;
    if (!parse_alg_id(ctx, argv[0], &alg_id, &alg_obj)) return reject_current_exception(ctx);
    JamCryptoKeyRef base_ref;
    if (!unwrap_crypto_key_ref(ctx, argv[1], "baseKey", &base_ref)) {
        JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx);
    }
    const JamCryptoKeySlot *b0 = resolve_key_ref(ctx, &base_ref);
    if (!b0) { JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx); }
    if (b0->alg_id != alg_id || (b0->usages & WC_USE_DERIVE_KEY) == 0u) {
        JS_FreeValue(ctx, alg_obj);
        return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_INVALID_ACCESS, "baseKey does not support deriveKey");
    }
    if (!parse_alg_id(ctx, argv[2], &dk_alg, &dk_obj)) {
        JS_FreeValue(ctx, alg_obj); return reject_current_exception(ctx);
    }
    bool extractable = JS_ToBool(ctx, argv[3]) != 0;
    uint16_t usages = 0;
    if (!parse_usages_array(ctx, argv[4], &usages)) {
        JS_FreeValue(ctx, alg_obj); JS_FreeValue(ctx, dk_obj); return reject_current_exception(ctx);
    }
    JSValue norm_dk = JS_NewObject(ctx);
    if (JS_IsException(norm_dk)) {
        JS_FreeValue(ctx, alg_obj); JS_FreeValue(ctx, dk_obj); return reject_current_exception(ctx);
    }
    JS_SetPropertyStr(ctx, norm_dk, "name", JS_NewString(ctx, alg_canonical_name(dk_alg)));
    uint32_t length_bits = 0;
    if (is_aes_alg(dk_alg)) {
        if (!JS_IsObject(dk_obj) || !prop_req_u32(ctx, dk_obj, "length", &length_bits) || !is_valid_aes_bits(length_bits)) {
            JS_FreeValue(ctx, norm_dk); JS_FreeValue(ctx, alg_obj); JS_FreeValue(ctx, dk_obj);
            return JS_HasException(ctx) ? reject_current_exception(ctx) : reject_crypto_rc(ctx, JAM_CRYPTO_ERR_OPERATION, "Invalid AES derived length");
        }
        JS_SetPropertyStr(ctx, norm_dk, "length", JS_NewUint32(ctx, length_bits));
    } else if (dk_alg == WC_ALG_HMAC) {
        uint32_t h_id = WC_ALG_UNKNOWN;
        if (!JS_IsObject(dk_obj) || !parse_hash_id(ctx, dk_obj, &h_id)) {
            JS_FreeValue(ctx, norm_dk); JS_FreeValue(ctx, alg_obj); JS_FreeValue(ctx, dk_obj);
            return reject_current_exception(ctx);
        }
        length_bits = hash_block_bits(h_id);
        if (!prop_opt_u32(ctx, dk_obj, "length", length_bits, &length_bits, NULL) || length_bits == 0u) {
            JS_FreeValue(ctx, norm_dk); JS_FreeValue(ctx, alg_obj); JS_FreeValue(ctx, dk_obj);
            return JS_HasException(ctx) ? reject_current_exception(ctx) : reject_crypto_rc(ctx, JAM_CRYPTO_ERR_OPERATION, "Invalid HMAC derived length");
        }
        JS_SetPropertyStr(ctx, norm_dk, "hash", JS_NewString(ctx, alg_canonical_name(h_id)));
        JS_SetPropertyStr(ctx, norm_dk, "length", JS_NewUint32(ctx, length_bits));
    } else {
        JS_FreeValue(ctx, norm_dk); JS_FreeValue(ctx, alg_obj); JS_FreeValue(ctx, dk_obj);
        return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_NOT_SUPPORTED, "Unsupported derivedKeyType");
    }

    uint8_t *derived = NULL; size_t derived_len = 0;
    int32_t rc = run_derive_bits(ctx, alg_id, alg_obj, &base_ref, true, length_bits, &derived, &derived_len);
    JS_FreeValue(ctx, alg_obj);
    JS_FreeValue(ctx, dk_obj);
    if (rc == -999) { JS_FreeValue(ctx, norm_dk); return reject_current_exception(ctx); }
    if (rc != 0) { JS_FreeValue(ctx, norm_dk); return reject_crypto_rc(ctx, rc, "deriveKey failed"); }

    JSValue key = import_key_impl(ctx, WC_FMT_RAW, derived, derived_len, false, norm_dk, extractable, usages);
    JS_FreeValue(ctx, norm_dk);
    if (derived) { jam_crypto_cleanse(derived, derived_len); free(derived); }
    if (JS_IsException(key)) return reject_current_exception(ctx);
    return resolve_promise(ctx, key);
}

/* ---- wrapKey & unwrapKey ---- */

static JSValue subtle_wrap_key(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (!require_subtle_brand(ctx, this_val)) return reject_current_exception(ctx);
    if (argc < 4) return reject_promise(ctx, JS_NewTypeError(ctx, "wrapKey requires 4 arguments"));
    JamCryptoKeyRef key_ref, wkey_ref;
    if (!unwrap_crypto_key_ref(ctx, argv[1], "key", &key_ref)) return reject_current_exception(ctx);
    if (!unwrap_crypto_key_ref(ctx, argv[2], "wrappingKey", &wkey_ref)) return reject_current_exception(ctx);
    uint32_t wrap_alg = WC_ALG_UNKNOWN;
    JSValue wrap_obj = JS_UNDEFINED;
    if (!parse_alg_id(ctx, argv[3], &wrap_alg, &wrap_obj)) return reject_current_exception(ctx);
    const JamCryptoKeySlot *w0 = resolve_key_ref(ctx, &wkey_ref);
    if (!w0) { JS_FreeValue(ctx, wrap_obj); return reject_current_exception(ctx); }
    if (w0->alg_id != wrap_alg || (w0->usages & WC_USE_WRAP_KEY) == 0u) {
        JS_FreeValue(ctx, wrap_obj);
        return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_INVALID_ACCESS, "wrappingKey does not support wrapKey");
    }
    int fmt_id = parse_key_format(ctx, argv[0]);
    if (fmt_id < 0) { JS_FreeValue(ctx, wrap_obj); return reject_current_exception(ctx); }

    bool is_jwk = false;
    uint8_t *jwk_json = NULL;
    size_t jwk_len = 0;
    JSValue exported = export_key_impl(ctx, fmt_id, &key_ref, &is_jwk, &jwk_json, &jwk_len);
    if (JS_IsException(exported)) {
        JS_FreeValue(ctx, wrap_obj);
        return reject_current_exception(ctx);
    }
    uint8_t *plain = NULL; size_t plain_len = 0;
    if (is_jwk) {
        plain = jwk_json;
        plain_len = jwk_len;
    } else {
        size_t sz = 0;
        uint8_t *p = JS_GetArrayBuffer(ctx, &sz, exported);
        if (p && sz > 0) {
            plain = (uint8_t *)malloc(sz);
            if (!plain) { JS_FreeValue(ctx, exported); JS_FreeValue(ctx, wrap_obj); return reject_promise(ctx, JS_ThrowOutOfMemory(ctx)); }
            memcpy(plain, p, sz);
            plain_len = sz;
        }
        JS_FreeValue(ctx, exported);
    }

    uint8_t *out = NULL; size_t out_len = 0;
    int32_t rc = 0;
    if (wrap_alg == WC_ALG_AES_KW) {
        const JamCryptoKeySlot *wkey = key_store_get(wkey_ref.store, wkey_ref.handle);
        if (!wkey) {
            rc = JAM_CRYPTO_ERR_INVALID_ACCESS;
        } else {
            size_t cap = plain_len + 16u;
            out = (uint8_t *)malloc(cap);
            if (!out) rc = JAM_CRYPTO_ERR_OPERATION;
            else rc = jam_crypto_aes_kw_wrap(wkey->material, wkey->material_len, safe_cp(plain, plain_len), plain_len, out, cap, &out_len);
        }
    } else {
        rc = run_encrypt_decrypt(ctx, true, wrap_alg, wrap_obj, &wkey_ref, plain, plain_len, false, JS_UNDEFINED, &out, &out_len);
    }
    if (plain) { jam_crypto_cleanse(plain, plain_len); free(plain); }
    JS_FreeValue(ctx, wrap_obj);
    if (rc == -999) return reject_current_exception(ctx);
    if (rc != 0) { free(out); return reject_crypto_rc(ctx, rc, "wrapKey failed"); }
    JSValue ab = new_array_buffer_copy(ctx, out, out_len);
    free(out);
    if (JS_IsException(ab)) return reject_current_exception(ctx);
    return resolve_promise(ctx, ab);
}

static JSValue subtle_unwrap_key(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (!require_subtle_brand(ctx, this_val)) return reject_current_exception(ctx);
    if (argc < 7) return reject_promise(ctx, JS_NewTypeError(ctx, "unwrapKey requires 7 arguments"));
    JamCryptoKeyRef ukey_ref;
    if (!unwrap_crypto_key_ref(ctx, argv[2], "unwrappingKey", &ukey_ref)) return reject_current_exception(ctx);
    uint32_t unwrap_alg = WC_ALG_UNKNOWN;
    JSValue unwrap_obj = JS_UNDEFINED;
    if (!parse_alg_id(ctx, argv[3], &unwrap_alg, &unwrap_obj)) return reject_current_exception(ctx);
    const JamCryptoKeySlot *u0 = resolve_key_ref(ctx, &ukey_ref);
    if (!u0) { JS_FreeValue(ctx, unwrap_obj); return reject_current_exception(ctx); }
    if (u0->alg_id != unwrap_alg || (u0->usages & WC_USE_UNWRAP_KEY) == 0u) {
        JS_FreeValue(ctx, unwrap_obj);
        return reject_crypto_rc(ctx, JAM_CRYPTO_ERR_INVALID_ACCESS, "unwrappingKey does not support unwrapKey");
    }
    int fmt_id = parse_key_format(ctx, argv[0]);
    if (fmt_id < 0) { JS_FreeValue(ctx, unwrap_obj); return reject_current_exception(ctx); }
    uint8_t *wrapped = NULL; size_t wrapped_len = 0;
    if (JS_IsException(copy_unshared_buf(ctx, argv[1], &wrapped, &wrapped_len))) {
        JS_FreeValue(ctx, unwrap_obj); return reject_current_exception(ctx);
    }
    bool extractable = JS_ToBool(ctx, argv[5]) != 0;
    uint16_t usages = 0;
    if (!parse_usages_array(ctx, argv[6], &usages)) {
        free(wrapped); JS_FreeValue(ctx, unwrap_obj); return reject_current_exception(ctx);
    }

    uint8_t *plain = NULL; size_t plain_len = 0;
    int32_t rc = 0;
    if (unwrap_alg == WC_ALG_AES_KW) {
        const JamCryptoKeySlot *ukey = key_store_get(ukey_ref.store, ukey_ref.handle);
        if (!ukey) {
            rc = JAM_CRYPTO_ERR_INVALID_ACCESS;
        } else {
            size_t cap = wrapped_len + 16u;
            plain = (uint8_t *)malloc(cap);
            if (!plain) rc = JAM_CRYPTO_ERR_OPERATION;
            else rc = jam_crypto_aes_kw_unwrap(ukey->material, ukey->material_len, safe_cp(wrapped, wrapped_len), wrapped_len, plain, cap, &plain_len);
        }
    } else {
        rc = run_encrypt_decrypt(ctx, false, unwrap_alg, unwrap_obj, &ukey_ref, wrapped, wrapped_len, false, JS_UNDEFINED, &plain, &plain_len);
    }
    free(wrapped);
    JS_FreeValue(ctx, unwrap_obj);
    if (rc == -999) return reject_current_exception(ctx);
    if (rc != 0) {
        if (plain) { jam_crypto_cleanse(plain, plain_len); free(plain); }
        return reject_crypto_rc(ctx, rc, "unwrapKey failed");
    }

    bool is_jwk = (fmt_id == WC_FMT_JWK);
    JSValue key = import_key_impl(ctx, fmt_id, plain, plain_len, is_jwk, argv[4], extractable, usages);
    if (plain) { jam_crypto_cleanse(plain, plain_len); free(plain); }
    if (JS_IsException(key)) return reject_current_exception(ctx);
    return resolve_promise(ctx, key);
}

/* ---- Crypto interface ---- */

static JSValue illegal_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    (void)new_target; (void)argc; (void)argv;
    return JS_ThrowTypeError(ctx, "Illegal constructor");
}

static JSValue crypto_get_random_values(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (!require_crypto_brand(ctx, this_val)) return JS_EXCEPTION;
    if (argc < 1) return JS_ThrowTypeError(ctx, "getRandomValues requires 1 argument");
    int ta = JS_GetTypedArrayType(argv[0]);
    if (ta < 0 || ta == JS_TYPED_ARRAY_FLOAT16 || ta == JS_TYPED_ARRAY_FLOAT32 || ta == JS_TYPED_ARRAY_FLOAT64) {
        return jam_web_throw_dom_exception(ctx, "getRandomValues requires an integer TypedArray", "TypeMismatchError");
    }
    uint8_t *ptr = NULL;
    size_t len = 0;
    if (jam_web_extract_buf(ctx, argv[0], 3, &ptr, &len) != 0) {
        return jam_web_throw_dom_exception(ctx, "Invalid TypedArray buffer", "TypeMismatchError");
    }
    if (len > WC_GET_RANDOM_MAX_BYTES) {
        return jam_web_throw_quota_exceeded_error(ctx, "getRandomValues quota exceeded (> 65536 bytes)");
    }
    if (len > 0 && jam_os_fill_random(ptr, len) != 0) {
        return jam_web_throw_dom_exception(ctx, "OS CSPRNG failure", "OperationError");
    }
    return JS_DupValue(ctx, argv[0]);
}

static JSValue crypto_random_uuid(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (!require_crypto_brand(ctx, this_val)) return JS_EXCEPTION;
    (void)argc; (void)argv;
    uint8_t rand16[16];
    if (jam_os_fill_random(rand16, sizeof(rand16)) != 0) {
        return jam_web_throw_dom_exception(ctx, "OS CSPRNG failure", "OperationError");
    }
    uint8_t out[40];
    uint64_t out_len = 0;
    int32_t rc = jam_web_crypto_random_uuid(rand16, sizeof(rand16), out, sizeof(out), &out_len, 1);
    if (rc != 0) {
        return jam_web_throw_dom_exception(ctx, "UUID formatting failed", "OperationError");
    }
    return JS_NewStringLen(ctx, (const char *)out, (size_t)out_len);
}

static JSValue crypto_get_subtle(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_qjs_web_classes(ctx);
    if (!cls) return JS_ThrowInternalError(ctx, "web context missing");
    JSCryptoObj *c = (JSCryptoObj *)JS_GetOpaque2(ctx, this_val, cls->crypto);
    if (!c) return JS_EXCEPTION;
    return JS_DupValue(ctx, c->subtle);
}

/* ---- Builders ---- */

static const JSCFunctionListEntry kSubtleFuncs[] = {
    JS_CFUNC_DEF2("digest", 2, subtle_digest, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("sign", 3, subtle_sign, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("verify", 4, subtle_verify, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("encrypt", 3, subtle_encrypt, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("decrypt", 3, subtle_decrypt, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("generateKey", 3, subtle_generate_key, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("importKey", 5, subtle_import_key, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("exportKey", 2, subtle_export_key, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("deriveBits", 2, subtle_derive_bits, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("deriveKey", 5, subtle_derive_key, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("wrapKey", 4, subtle_wrap_key, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("unwrapKey", 7, subtle_unwrap_key, JS_PROP_C_W_E),
};

static const JSCFunctionListEntry kCryptoFuncs[] = {
    JS_CFUNC_DEF2("getRandomValues", 1, crypto_get_random_values, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("randomUUID", 0, crypto_random_uuid, JS_PROP_C_W_E),
    JS_CGETSET_DEF2("subtle", crypto_get_subtle, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
};

static const JSCFunctionListEntry kKeyFuncs[] = {
    JS_CGETSET_DEF2("type", ck_get_type, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF2("extractable", ck_get_extractable, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF2("algorithm", ck_get_algorithm, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF2("usages", ck_get_usages, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
};

static void set_tostring_tag(JSContext *ctx, JSValueConst proto, const char *tag) {
    JSValue sym = jam_web_sym_tag(ctx);
    JSAtom at = JS_ValueToAtom(ctx, sym);
    if (at != JS_ATOM_NULL) {
        (void)JS_DefinePropertyValue(ctx, proto, at, JS_NewString(ctx, tag), JS_PROP_CONFIGURABLE);
        JS_FreeAtom(ctx, at);
    }
}

JSValue jam_web_build_crypto_key_ctor(JSContext *ctx) {
    const JamWebClasses *cls = jam_qjs_web_classes(ctx);
    if (!cls) return JS_ThrowInternalError(ctx, "web context missing");
    JSValue proto = JS_NewObject(ctx);
    JSValue ctor = JS_NewCFunction2(ctx, ck_ctor, "CryptoKey", 0, JS_CFUNC_constructor, 0);
    if (JS_IsException(proto) || JS_IsException(ctor)) {
        JS_FreeValue(ctx, proto); JS_FreeValue(ctx, ctor); return JS_EXCEPTION;
    }
    JS_SetPropertyFunctionList(ctx, proto, kKeyFuncs, (int)(sizeof(kKeyFuncs) / sizeof(kKeyFuncs[0])));
    set_tostring_tag(ctx, proto, "CryptoKey");
    JS_SetConstructor(ctx, ctor, proto);
    JS_SetClassProto(ctx, cls->crypto_key, proto);
    return ctor;
}

JSValue jam_web_build_subtle_ctor(JSContext *ctx) {
    const JamWebClasses *cls = jam_qjs_web_classes(ctx);
    if (!cls) return JS_ThrowInternalError(ctx, "web context missing");
    JSValue proto = JS_NewObject(ctx);
    JSValue ctor = JS_NewCFunction2(ctx, illegal_ctor, "SubtleCrypto", 0, JS_CFUNC_constructor, 0);
    if (JS_IsException(proto) || JS_IsException(ctor)) {
        JS_FreeValue(ctx, proto); JS_FreeValue(ctx, ctor); return JS_EXCEPTION;
    }
    JS_SetPropertyFunctionList(ctx, proto, kSubtleFuncs, (int)(sizeof(kSubtleFuncs) / sizeof(kSubtleFuncs[0])));
    set_tostring_tag(ctx, proto, "SubtleCrypto");
    JS_SetConstructor(ctx, ctor, proto);
    JS_SetClassProto(ctx, cls->subtle_crypto, proto);
    return ctor;
}

JSValue jam_web_build_crypto_ctor(JSContext *ctx) {
    const JamWebClasses *cls = jam_qjs_web_classes(ctx);
    if (!cls) return JS_ThrowInternalError(ctx, "web context missing");
    JSValue proto = JS_NewObject(ctx);
    JSValue ctor = JS_NewCFunction2(ctx, illegal_ctor, "Crypto", 0, JS_CFUNC_constructor, 0);
    if (JS_IsException(proto) || JS_IsException(ctor)) {
        JS_FreeValue(ctx, proto); JS_FreeValue(ctx, ctor); return JS_EXCEPTION;
    }
    JS_SetPropertyFunctionList(ctx, proto, kCryptoFuncs, (int)(sizeof(kCryptoFuncs) / sizeof(kCryptoFuncs[0])));
    set_tostring_tag(ctx, proto, "Crypto");
    JS_SetConstructor(ctx, ctor, proto);
    JS_SetClassProto(ctx, cls->crypto, proto);
    return ctor;
}

JSValue jam_web_build_crypto_instance(JSContext *ctx) {
    const JamWebClasses *cls = jam_qjs_web_classes(ctx);
    if (!cls) return JS_ThrowInternalError(ctx, "web context missing");
    /* Ensure Crypto, SubtleCrypto, and CryptoKey prototypes are initialized first. */
    JSValue g = JS_GetGlobalObject(ctx);
    JSValue v1 = JS_GetPropertyStr(ctx, g, "Crypto");
    JSValue v2 = JS_GetPropertyStr(ctx, g, "SubtleCrypto");
    JSValue v3 = JS_GetPropertyStr(ctx, g, "CryptoKey");
    JS_FreeValue(ctx, v1);
    JS_FreeValue(ctx, v2);
    JS_FreeValue(ctx, v3);
    JS_FreeValue(ctx, g);
    if (JS_HasException(ctx)) return JS_EXCEPTION;

    JSValue sproto = JS_GetClassProto(ctx, cls->subtle_crypto);
    JSValue subtle = JS_NewObjectProtoClass(ctx, sproto, cls->subtle_crypto);
    JS_FreeValue(ctx, sproto);
    if (JS_IsException(subtle)) return JS_EXCEPTION;
    JS_SetOpaque(subtle, (void *)(uintptr_t)1);

    JSValue cproto = JS_GetClassProto(ctx, cls->crypto);
    JSValue crypto = JS_NewObjectProtoClass(ctx, cproto, cls->crypto);
    JS_FreeValue(ctx, cproto);
    if (JS_IsException(crypto)) {
        JS_FreeValue(ctx, subtle);
        return JS_EXCEPTION;
    }
    JSCryptoObj *co = (JSCryptoObj *)js_mallocz(ctx, sizeof(*co));
    if (!co) {
        JS_FreeValue(ctx, subtle);
        JS_FreeValue(ctx, crypto);
        return JS_ThrowOutOfMemory(ctx);
    }
    co->subtle = subtle;
    JS_SetOpaque(crypto, co);
    return crypto;
}

bool jam_web_crypto_is_key(JSContext *ctx, JSValueConst val) {
    const JamWebClasses *cls = jam_qjs_web_classes(ctx);
    return cls && JS_GetOpaque(val, cls->crypto_key) != NULL;
}

JSValue jam_web_crypto_clone_key(JSContext *ctx, JSValueConst val) {
    const JamWebClasses *cls = jam_qjs_web_classes(ctx);
    if (!cls) return JS_ThrowInternalError(ctx, "crypto classes missing");
    JSCryptoKeyObj *k = (JSCryptoKeyObj *)JS_GetOpaque(val, cls->crypto_key);
    if (!k) return jam_web_throw_dom_exception(ctx, "CryptoKey is invalid", "DataCloneError");
    const JamCryptoKeySlot *s = key_store_get(k->store, k->handle);
    if (!s) return jam_web_throw_dom_exception(ctx, "CryptoKey is invalid", "DataCloneError");
    return create_crypto_key(
        ctx,
        s->alg_id, s->hash_id, s->crv_id,
        s->key_type, s->extractable, s->usages,
        s->length_bits,
        s->pub_exp, s->pub_exp_len,
        s->material, s->material_len);
}
