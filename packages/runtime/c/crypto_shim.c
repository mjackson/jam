#include "crypto_shim.h"

#include <limits.h>
#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/crypto.h>
#include <openssl/ec.h>
#include <openssl/ecdsa.h>
#include <openssl/evp.h>
#include <openssl/opensslv.h>
#include <openssl/param_build.h>
#include <openssl/rand.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

static inline uint32_t read_u32_le(const uint8_t *p) {
    return ((uint32_t)p[0]) | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline void write_u32_le(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static CRYPTO_ONCE g_crypto_once = CRYPTO_ONCE_STATIC_INIT;
static int g_crypto_init_rc = -1;
static EVP_CIPHER *g_chacha20_poly1305 = NULL;
static EVP_MD *g_sha3_256 = NULL;
static EVP_MD *g_sha3_384 = NULL;
static EVP_MD *g_sha3_512 = NULL;
static EVP_MD *g_shake128 = NULL;
static EVP_MD *g_shake256 = NULL;
static EVP_MAC *g_kmac128 = NULL;
static EVP_MAC *g_kmac256 = NULL;

static void crypto_init_once(void) {
    /* Never read /etc/ssl/openssl.cnf inside sandboxed workers (seccomp zero-FS). */
    if (OPENSSL_init_crypto(OPENSSL_INIT_NO_LOAD_CONFIG | OPENSSL_INIT_NO_ATEXIT, NULL) != 1) {
        return;
    }
    /* Eagerly activate the default OpenSSL 3 provider, method store, and DRBG before
     * Linux seccomp-bpf sealing so post-seal crypto calls require zero filesystem syscalls. */
    EVP_CIPHER *c = EVP_CIPHER_fetch(NULL, "AES-256-GCM", NULL);
    EVP_MD *md = EVP_MD_fetch(NULL, "SHA2-256", NULL);
    EVP_CIPHER *chacha = EVP_CIPHER_fetch(NULL, "ChaCha20-Poly1305", NULL);
    EVP_MD *sha3_256 = EVP_MD_fetch(NULL, OSSL_DIGEST_NAME_SHA3_256, NULL);
    EVP_MD *sha3_384 = EVP_MD_fetch(NULL, OSSL_DIGEST_NAME_SHA3_384, NULL);
    EVP_MD *sha3_512 = EVP_MD_fetch(NULL, OSSL_DIGEST_NAME_SHA3_512, NULL);
    EVP_MD *shake128 = EVP_MD_fetch(NULL, "SHAKE128", NULL);
    EVP_MD *shake256 = EVP_MD_fetch(NULL, "SHAKE256", NULL);
    EVP_MAC *kmac128 = EVP_MAC_fetch(NULL, OSSL_MAC_NAME_KMAC128, NULL);
    EVP_MAC *kmac256 = EVP_MAC_fetch(NULL, OSSL_MAC_NAME_KMAC256, NULL);
    uint8_t seed_probe = 0;
    int rand_ok = RAND_bytes(&seed_probe, 1);
    OPENSSL_cleanse(&seed_probe, 1);
    EVP_CIPHER_free(c);
    EVP_MD_free(md);
    if (!c || !md || !chacha || !sha3_256 || !sha3_384 || !sha3_512 ||
        !shake128 || !shake256 || !kmac128 || !kmac256 || rand_ok != 1) {
        EVP_CIPHER_free(chacha);
        EVP_MD_free(sha3_256);
        EVP_MD_free(sha3_384);
        EVP_MD_free(sha3_512);
        EVP_MD_free(shake128);
        EVP_MD_free(shake256);
        EVP_MAC_free(kmac128);
        EVP_MAC_free(kmac256);
        return;
    }
    g_chacha20_poly1305 = chacha;
    g_sha3_256 = sha3_256;
    g_sha3_384 = sha3_384;
    g_sha3_512 = sha3_512;
    g_shake128 = shake128;
    g_shake256 = shake256;
    g_kmac128 = kmac128;
    g_kmac256 = kmac256;
    g_crypto_init_rc = 0;
}

int jam_crypto_init(void) {
    if (!CRYPTO_THREAD_run_once(&g_crypto_once, crypto_init_once)) {
        return -1;
    }
    return g_crypto_init_rc;
}

static inline int ensure_crypto_init(void) {
    return jam_crypto_init();
}

void jam_crypto_cleanse(void *ptr, size_t len) {
    if (ptr && len > 0) OPENSSL_cleanse(ptr, len);
}

static const EVP_MD *md_for_hash(uint32_t hash_id) {
    switch (hash_id) {
    case JAM_CRYPTO_SHA1:   return EVP_sha1();
    case JAM_CRYPTO_SHA256: return EVP_sha256();
    case JAM_CRYPTO_SHA384: return EVP_sha384();
    case JAM_CRYPTO_SHA512: return EVP_sha512();
    default:                return NULL;
    }
}

static const char *group_name_for_curve(uint32_t crv_id) {
    switch (crv_id) {
    case JAM_CRYPTO_CRV_P256: return "prime256v1";
    case JAM_CRYPTO_CRV_P384: return "secp384r1";
    case JAM_CRYPTO_CRV_P521: return "secp521r1";
    default:                  return NULL;
    }
}

static size_t coord_len_for_curve(uint32_t crv_id) {
    switch (crv_id) {
    case JAM_CRYPTO_CRV_P256: return 32u;
    case JAM_CRYPTO_CRV_P384: return 48u;
    case JAM_CRYPTO_CRV_P521: return 66u;
    default:                  return 0u;
    }
}

static const EVP_CIPHER *aes_gcm_cipher(size_t key_len) {
    if (key_len == 16u) return EVP_aes_128_gcm();
    if (key_len == 24u) return EVP_aes_192_gcm();
    if (key_len == 32u) return EVP_aes_256_gcm();
    return NULL;
}

static const EVP_CIPHER *aes_cbc_cipher(size_t key_len) {
    if (key_len == 16u) return EVP_aes_128_cbc();
    if (key_len == 24u) return EVP_aes_192_cbc();
    if (key_len == 32u) return EVP_aes_256_cbc();
    return NULL;
}

static const EVP_CIPHER *aes_ecb_cipher(size_t key_len) {
    if (key_len == 16u) return EVP_aes_128_ecb();
    if (key_len == 24u) return EVP_aes_192_ecb();
    if (key_len == 32u) return EVP_aes_256_ecb();
    return NULL;
}

static const EVP_CIPHER *aes_kw_cipher(size_t key_len) {
    if (key_len == 16u) return EVP_aes_128_wrap();
    if (key_len == 24u) return EVP_aes_192_wrap();
    if (key_len == 32u) return EVP_aes_256_wrap();
    return NULL;
}

static bool valid_gcm_tag_bits(uint32_t tag_bits) {
    return tag_bits == 32u || tag_bits == 64u || tag_bits == 96u ||
           tag_bits == 104u || tag_bits == 112u || tag_bits == 120u || tag_bits == 128u;
}

static int32_t copy_out(const uint8_t *src, size_t n, uint8_t *out, size_t out_cap, size_t *out_len) {
    if (out_len) *out_len = n;
    if (n > out_cap) return JAM_CRYPTO_ERR_BUF_TOO_SMALL;
    if (n > 0 && out && src) memcpy(out, src, n);
    return JAM_CRYPTO_OK;
}

/* ---- AES-GCM ---- */

int32_t jam_crypto_aes_gcm_encrypt(
    const uint8_t *key, size_t key_len,
    const uint8_t *iv, size_t iv_len,
    const uint8_t *aad, size_t aad_len,
    uint32_t tag_bits,
    const uint8_t *in, size_t in_len,
    uint8_t *out, size_t out_cap, size_t *out_len)
{
    const EVP_CIPHER *cipher = aes_gcm_cipher(key_len);
    if (!cipher || !key || !iv || iv_len == 0 || iv_len > (size_t)INT_MAX || !valid_gcm_tag_bits(tag_bits)) {
        return JAM_CRYPTO_ERR_OPERATION;
    }
    size_t tag_len = tag_bits / 8u;
    if (in_len > SIZE_MAX - tag_len || in_len > (size_t)INT_MAX || aad_len > (size_t)INT_MAX) {
        return JAM_CRYPTO_ERR_OPERATION;
    }
    size_t need = in_len + tag_len;
    if (out_len) *out_len = need;
    if (out_cap < need) return JAM_CRYPTO_ERR_BUF_TOO_SMALL;

    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return JAM_CRYPTO_ERR_OPERATION;
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    int len = 0, flen = 0;

    if (EVP_EncryptInit_ex(ctx, cipher, NULL, NULL, NULL) != 1 ||
        EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, (int)iv_len, NULL) != 1 ||
        EVP_EncryptInit_ex(ctx, NULL, NULL, key, iv) != 1) {
        goto done;
    }
    if (aad_len > 0) {
        if (!aad) goto done;
        int aad_out = 0;
        if (EVP_EncryptUpdate(ctx, NULL, &aad_out, aad, (int)aad_len) != 1) {
            goto done;
        }
    }
    if (in_len > 0) {
        if (!in) goto done;
        if (EVP_EncryptUpdate(ctx, out, &len, in, (int)in_len) != 1) goto done;
    }
    if (EVP_EncryptFinal_ex(ctx, out + len, &flen) != 1) goto done;
    if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_GET_TAG, (int)tag_len, out + in_len) != 1) goto done;
    if (out_len) *out_len = (size_t)(len + flen) + tag_len;
    rc = JAM_CRYPTO_OK;

done:
    EVP_CIPHER_CTX_free(ctx);
    return rc;
}

int32_t jam_crypto_aes_gcm_decrypt(
    const uint8_t *key, size_t key_len,
    const uint8_t *iv, size_t iv_len,
    const uint8_t *aad, size_t aad_len,
    uint32_t tag_bits,
    const uint8_t *in, size_t in_len,
    uint8_t *out, size_t out_cap, size_t *out_len)
{
    const EVP_CIPHER *cipher = aes_gcm_cipher(key_len);
    if (!cipher || !key || !iv || iv_len == 0 || iv_len > (size_t)INT_MAX || !valid_gcm_tag_bits(tag_bits)) {
        return JAM_CRYPTO_ERR_OPERATION;
    }
    size_t tag_len = tag_bits / 8u;
    if (in_len < tag_len || !in || aad_len > (size_t)INT_MAX) {
        return JAM_CRYPTO_ERR_OPERATION;
    }
    size_t ct_len = in_len - tag_len;
    if (ct_len > (size_t)INT_MAX) return JAM_CRYPTO_ERR_OPERATION;
    if (out_len) *out_len = ct_len;
    if (out_cap < ct_len) return JAM_CRYPTO_ERR_BUF_TOO_SMALL;

    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return JAM_CRYPTO_ERR_OPERATION;
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    int len = 0, flen = 0;
    uint8_t tag_copy[16];
    memcpy(tag_copy, in + ct_len, tag_len);
    uint8_t scratch[16];
    uint8_t *dst = ct_len > 0 ? out : scratch;

    if (EVP_DecryptInit_ex(ctx, cipher, NULL, NULL, NULL) != 1 ||
        EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_IVLEN, (int)iv_len, NULL) != 1 ||
        EVP_DecryptInit_ex(ctx, NULL, NULL, key, iv) != 1) {
        goto done;
    }
    if (aad_len > 0) {
        if (!aad) goto done;
        int aad_out = 0;
        if (EVP_DecryptUpdate(ctx, NULL, &aad_out, aad, (int)aad_len) != 1) {
            goto done;
        }
    }
    if (ct_len > 0 && EVP_DecryptUpdate(ctx, dst, &len, in, (int)ct_len) != 1) {
        goto done;
    }
    if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_GCM_SET_TAG, (int)tag_len, tag_copy) != 1) {
        goto done;
    }
    if (EVP_DecryptFinal_ex(ctx, dst + len, &flen) != 1) {
        goto done;
    }
    if (out_len) *out_len = (size_t)(len + flen);
    rc = JAM_CRYPTO_OK;

done:
    if (rc != JAM_CRYPTO_OK && ct_len > 0) OPENSSL_cleanse(out, ct_len);
    OPENSSL_cleanse(tag_copy, sizeof(tag_copy));
    OPENSSL_cleanse(scratch, sizeof(scratch));
    EVP_CIPHER_CTX_free(ctx);
    return rc;
}

/* ---- AES-CBC ---- */

int32_t jam_crypto_aes_cbc_encrypt(
    const uint8_t *key, size_t key_len,
    const uint8_t *iv, size_t iv_len,
    const uint8_t *in, size_t in_len,
    uint8_t *out, size_t out_cap, size_t *out_len)
{
    const EVP_CIPHER *cipher = aes_cbc_cipher(key_len);
    if (!cipher || !key || !iv || iv_len != 16u || in_len > (size_t)INT_MAX - 16u) {
        return JAM_CRYPTO_ERR_OPERATION;
    }
    size_t need = in_len + (16u - (in_len % 16u));
    if (out_len) *out_len = need;
    if (out_cap < need) return JAM_CRYPTO_ERR_BUF_TOO_SMALL;

    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return JAM_CRYPTO_ERR_OPERATION;
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    int len = 0, flen = 0;

    if (EVP_EncryptInit_ex(ctx, cipher, NULL, key, iv) != 1) goto done;
    if (in_len > 0) {
        if (!in || EVP_EncryptUpdate(ctx, out, &len, in, (int)in_len) != 1) goto done;
    }
    if (EVP_EncryptFinal_ex(ctx, out + len, &flen) != 1) goto done;
    if (out_len) *out_len = (size_t)(len + flen);
    rc = JAM_CRYPTO_OK;

done:
    EVP_CIPHER_CTX_free(ctx);
    return rc;
}

int32_t jam_crypto_aes_cbc_decrypt(
    const uint8_t *key, size_t key_len,
    const uint8_t *iv, size_t iv_len,
    const uint8_t *in, size_t in_len,
    uint8_t *out, size_t out_cap, size_t *out_len)
{
    const EVP_CIPHER *cipher = aes_cbc_cipher(key_len);
    if (!cipher || !key || !iv || iv_len != 16u || !in || in_len == 0 || (in_len % 16u) != 0 || in_len > (size_t)INT_MAX) {
        return JAM_CRYPTO_ERR_OPERATION;
    }
    if (out_cap < in_len) {
        if (out_len) *out_len = in_len;
        return JAM_CRYPTO_ERR_BUF_TOO_SMALL;
    }
    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return JAM_CRYPTO_ERR_OPERATION;
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    int len = 0, flen = 0;

    if (EVP_DecryptInit_ex(ctx, cipher, NULL, key, iv) != 1 ||
        EVP_DecryptUpdate(ctx, out, &len, in, (int)in_len) != 1 ||
        EVP_DecryptFinal_ex(ctx, out + len, &flen) != 1) {
        OPENSSL_cleanse(out, in_len);
        goto done;
    }
    if (out_len) *out_len = (size_t)(len + flen);
    rc = JAM_CRYPTO_OK;

done:
    EVP_CIPHER_CTX_free(ctx);
    return rc;
}

/* ---- AES-CTR (exact WebCrypto rightmost ctr_bits counter semantics) ---- */

static void ctr_inc_rightmost(uint8_t blk[16], uint32_t ctr_bits) {
    uint32_t full_bytes = ctr_bits / 8u;
    uint32_t rem_bits = ctr_bits % 8u;
    uint32_t carry = 1u;
    for (uint32_t i = 0; i < full_bytes && carry; i++) {
        size_t idx = 15u - i;
        uint32_t sum = (uint32_t)blk[idx] + carry;
        blk[idx] = (uint8_t)(sum & 0xFFu);
        carry = sum >> 8;
    }
    if (rem_bits > 0 && carry) {
        size_t idx = 15u - full_bytes;
        uint8_t mask = (uint8_t)((1u << rem_bits) - 1u);
        uint8_t fixed = (uint8_t)(blk[idx] & (uint8_t)(~mask));
        uint8_t low = (uint8_t)(((uint32_t)(blk[idx] & mask) + 1u) & mask);
        blk[idx] = (uint8_t)(fixed | low);
    }
}

int32_t jam_crypto_aes_ctr_crypt(
    const uint8_t *key, size_t key_len,
    const uint8_t *counter, size_t counter_len,
    uint32_t ctr_bits,
    const uint8_t *in, size_t in_len,
    uint8_t *out, size_t out_cap, size_t *out_len)
{
    const EVP_CIPHER *ecb = aes_ecb_cipher(key_len);
    if (!ecb || !key || !counter || counter_len != 16u || ctr_bits == 0u || ctr_bits > 128u) {
        return JAM_CRYPTO_ERR_OPERATION;
    }
    if (out_len) *out_len = in_len;
    if (in_len == 0) return JAM_CRYPTO_OK;
    if (!in) return JAM_CRYPTO_ERR_OPERATION;
    if (out_cap < in_len) return JAM_CRYPTO_ERR_BUF_TOO_SMALL;

    /* WebCrypto §24.4: reject if counter would wrap (blocks_needed > 2^ctr_bits). */
    size_t blocks = (in_len - 1u) / 16u + 1u;
    if (ctr_bits < 64u) {
        uint64_t max_blocks = UINT64_C(1) << ctr_bits;
        if ((uint64_t)blocks > max_blocks) return JAM_CRYPTO_ERR_OPERATION;
    }

    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return JAM_CRYPTO_ERR_OPERATION;
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    uint8_t ctr[16], ks[16];
    size_t off = 0;
    memcpy(ctr, counter, 16u);

    if (EVP_EncryptInit_ex(ctx, ecb, NULL, key, NULL) != 1 ||
        EVP_CIPHER_CTX_set_padding(ctx, 0) != 1) {
        goto done;
    }
    while (off < in_len) {
        int outl = 0;
        if (EVP_EncryptUpdate(ctx, ks, &outl, ctr, 16) != 1 || outl != 16) goto done;
        size_t take = (in_len - off) < 16u ? (in_len - off) : 16u;
        for (size_t i = 0; i < take; i++) {
            out[off + i] = (uint8_t)(in[off + i] ^ ks[i]);
        }
        off += take;
        if (off < in_len) ctr_inc_rightmost(ctr, ctr_bits);
    }
    rc = JAM_CRYPTO_OK;

done:
    if (rc != JAM_CRYPTO_OK && off > 0) OPENSSL_cleanse(out, off);
    OPENSSL_cleanse(ctr, sizeof(ctr));
    OPENSSL_cleanse(ks, sizeof(ks));
    EVP_CIPHER_CTX_free(ctx);
    return rc;
}

/* ---- AES-KW (RFC 3394) ---- */

int32_t jam_crypto_aes_kw_wrap(
    const uint8_t *key, size_t key_len,
    const uint8_t *in, size_t in_len,
    uint8_t *out, size_t out_cap, size_t *out_len)
{
    const EVP_CIPHER *cipher = aes_kw_cipher(key_len);
    if (!cipher || !key || !in || in_len < 16u || (in_len % 8u) != 0 || in_len > (size_t)INT_MAX - 8u) {
        return JAM_CRYPTO_ERR_OPERATION;
    }
    size_t need = in_len + 8u;
    if (out_len) *out_len = need;
    if (out_cap < need) return JAM_CRYPTO_ERR_BUF_TOO_SMALL;

    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return JAM_CRYPTO_ERR_OPERATION;
    EVP_CIPHER_CTX_set_flags(ctx, EVP_CIPHER_CTX_FLAG_WRAP_ALLOW);
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    int len = 0, flen = 0;

    if (EVP_EncryptInit_ex(ctx, cipher, NULL, key, NULL) != 1 ||
        EVP_EncryptUpdate(ctx, out, &len, in, (int)in_len) != 1 ||
        EVP_EncryptFinal_ex(ctx, out + len, &flen) != 1) {
        goto done;
    }
    if (out_len) *out_len = (size_t)(len + flen);
    rc = JAM_CRYPTO_OK;

done:
    EVP_CIPHER_CTX_free(ctx);
    return rc;
}

int32_t jam_crypto_aes_kw_unwrap(
    const uint8_t *key, size_t key_len,
    const uint8_t *in, size_t in_len,
    uint8_t *out, size_t out_cap, size_t *out_len)
{
    const EVP_CIPHER *cipher = aes_kw_cipher(key_len);
    if (!cipher || !key || !in || in_len < 24u || (in_len % 8u) != 0 || in_len > (size_t)INT_MAX) {
        return JAM_CRYPTO_ERR_OPERATION;
    }
    size_t need = in_len - 8u;
    if (out_len) *out_len = need;
    if (out_cap < need) return JAM_CRYPTO_ERR_BUF_TOO_SMALL;

    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return JAM_CRYPTO_ERR_OPERATION;
    EVP_CIPHER_CTX_set_flags(ctx, EVP_CIPHER_CTX_FLAG_WRAP_ALLOW);
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    int len = 0, flen = 0;

    if (EVP_DecryptInit_ex(ctx, cipher, NULL, key, NULL) != 1 ||
        EVP_DecryptUpdate(ctx, out, &len, in, (int)in_len) != 1 ||
        EVP_DecryptFinal_ex(ctx, out + len, &flen) != 1) {
        OPENSSL_cleanse(out, need);
        goto done;
    }
    if (out_len) *out_len = (size_t)(len + flen);
    rc = JAM_CRYPTO_OK;

done:
    EVP_CIPHER_CTX_free(ctx);
    return rc;
}

/* ---- DER / BIGNUM / JWK field-packing helpers ---- */

static int32_t export_spki_der(EVP_PKEY *pkey, uint8_t *out, size_t cap, size_t *out_len) {
    unsigned char *der = NULL;
    int dlen = i2d_PUBKEY(pkey, &der);
    if (dlen <= 0 || !der) return JAM_CRYPTO_ERR_OPERATION;
    int32_t rc = copy_out(der, (size_t)dlen, out, cap, out_len);
    OPENSSL_free(der);
    return rc;
}

static int32_t export_pkcs8_der(EVP_PKEY *pkey, uint8_t *out, size_t cap, size_t *out_len) {
    PKCS8_PRIV_KEY_INFO *p8 = EVP_PKEY2PKCS8(pkey);
    if (!p8) return JAM_CRYPTO_ERR_OPERATION;
    unsigned char *der = NULL;
    int dlen = i2d_PKCS8_PRIV_KEY_INFO(p8, &der);
    PKCS8_PRIV_KEY_INFO_free(p8);
    if (dlen <= 0 || !der) return JAM_CRYPTO_ERR_OPERATION;
    int32_t rc = copy_out(der, (size_t)dlen, out, cap, out_len);
    OPENSSL_clear_free(der, (size_t)dlen);
    return rc;
}

static EVP_PKEY *import_spki_der(const uint8_t *der, size_t len) {
    if (!der || len == 0 || len > (size_t)LONG_MAX) return NULL;
    const unsigned char *p = der;
    EVP_PKEY *pkey = d2i_PUBKEY(NULL, &p, (long)len);
    if (!pkey) return NULL;
    if ((size_t)(p - der) != len) {
        EVP_PKEY_free(pkey);
        return NULL;
    }
    return pkey;
}

static EVP_PKEY *import_pkcs8_der(const uint8_t *der, size_t len) {
    if (!der || len == 0 || len > (size_t)LONG_MAX) return NULL;
    const unsigned char *p = der;
    PKCS8_PRIV_KEY_INFO *p8 = d2i_PKCS8_PRIV_KEY_INFO(NULL, &p, (long)len);
    if (!p8) return NULL;
    if ((size_t)(p - der) != len) {
        PKCS8_PRIV_KEY_INFO_free(p8);
        return NULL;
    }
    EVP_PKEY *pkey = EVP_PKCS82PKEY(p8);
    PKCS8_PRIV_KEY_INFO_free(p8);
    return pkey;
}

static bool pkey_check_public(EVP_PKEY *pkey) {
    EVP_PKEY_CTX *pctx = EVP_PKEY_CTX_new_from_pkey(NULL, pkey, NULL);
    if (!pctx) return false;
    int ok = EVP_PKEY_public_check(pctx);
    EVP_PKEY_CTX_free(pctx);
    return ok == 1;
}

static bool pkey_check_private_pair(EVP_PKEY *pkey) {
    EVP_PKEY_CTX *pctx = EVP_PKEY_CTX_new_from_pkey(NULL, pkey, NULL);
    if (!pctx) return false;
    int ok = (EVP_PKEY_private_check(pctx) == 1) && (EVP_PKEY_pairwise_check(pctx) == 1);
    EVP_PKEY_CTX_free(pctx);
    return ok;
}

static bool append_tlv(uint8_t *out, size_t cap, size_t *pos, uint32_t tag, const uint8_t *data, size_t len) {
    if (len > UINT32_MAX || *pos > cap || cap - *pos < 8u || len > cap - *pos - 8u) {
        return false;
    }
    write_u32_le(out + *pos, tag); *pos += 4u;
    write_u32_le(out + *pos, (uint32_t)len); *pos += 4u;
    if (len > 0) memcpy(out + *pos, data, len);
    *pos += len;
    return true;
}

static bool append_bn_tlv(uint8_t *out, size_t cap, size_t *pos, uint32_t tag, const BIGNUM *bn, size_t fixed_len) {
    int bl = BN_num_bytes(bn);
    if (bl < 0) return false;
    size_t len = fixed_len > 0 ? fixed_len : (size_t)bl;
    if (len == 0) len = 1u;
    if (fixed_len > 0 && (size_t)bl > fixed_len) return false;
    if (len > UINT32_MAX || *pos > cap || cap - *pos < 8u || len > cap - *pos - 8u) {
        return false;
    }
    write_u32_le(out + *pos, tag); *pos += 4u;
    write_u32_le(out + *pos, (uint32_t)len); *pos += 4u;
    if (fixed_len > 0) {
        int wr = BN_bn2binpad(bn, out + *pos, (int)fixed_len);
        if (wr != (int)fixed_len) return false;
    } else if (bl == 0) {
        out[*pos] = 0u;
    } else {
        (void)BN_bn2bin(bn, out + *pos);
    }
    *pos += len;
    return true;
}

static bool read_bn_field_ex(const uint8_t *fields, size_t fields_len, uint32_t fcount, uint32_t want_tag, bool minimal, size_t max_len, BIGNUM **out_bn) {
    *out_bn = NULL;
    size_t pos = 0;
    for (uint32_t i = 0; i < fcount; i++) {
        if (fields_len - pos < 8u) return false;
        uint32_t tag = read_u32_le(fields + pos); pos += 4u;
        uint32_t flen = read_u32_le(fields + pos); pos += 4u;
        if (flen > fields_len - pos) return false;
        if (tag == want_tag) {
            if (flen == 0 || flen > (size_t)INT_MAX) return false;
            if (max_len > 0u && flen > max_len) return false;
            if (minimal && flen > 1u && fields[pos] == 0x00u) return false;
            BIGNUM *bn = BN_bin2bn(fields + pos, (int)flen, NULL);
            if (!bn) return false;
            *out_bn = bn;
            return true;
        }
        pos += flen;
    }
    return false;
}

static bool read_bn_field(const uint8_t *fields, size_t fields_len, uint32_t fcount, uint32_t want_tag, BIGNUM **out_bn) {
    return read_bn_field_ex(fields, fields_len, fcount, want_tag, false, 0u, out_bn);
}

/* ---- RSA primitives ---- */

static int32_t extract_rsa_meta(EVP_PKEY *pkey, uint32_t *out_mod_bits, uint8_t *out_e, size_t e_cap, size_t *out_e_len) {
    if (EVP_PKEY_base_id(pkey) != EVP_PKEY_RSA) return JAM_CRYPTO_ERR_DATA;
    int bits = EVP_PKEY_get_bits(pkey);
    if (bits <= 0) return JAM_CRYPTO_ERR_DATA;
    if (out_mod_bits) *out_mod_bits = (uint32_t)bits;
    if (out_e || out_e_len) {
        BIGNUM *e = NULL;
        if (EVP_PKEY_get_bn_param(pkey, OSSL_PKEY_PARAM_RSA_E, &e) != 1 || !e) {
            BN_free(e);
            return JAM_CRYPTO_ERR_DATA;
        }
        int el = BN_num_bytes(e);
        if (el <= 0) { BN_free(e); return JAM_CRYPTO_ERR_DATA; }
        if (out_e_len) *out_e_len = (size_t)el;
        if ((size_t)el > e_cap) { BN_free(e); return JAM_CRYPTO_ERR_BUF_TOO_SMALL; }
        if (out_e) (void)BN_bn2bin(e, out_e);
        BN_free(e);
    }
    return JAM_CRYPTO_OK;
}

int32_t jam_crypto_rsa_generate(
    uint32_t mod_bits,
    const uint8_t *pub_exp, size_t pub_exp_len,
    uint8_t *out_spki, size_t spki_cap, size_t *out_spki_len,
    uint8_t *out_pkcs8, size_t pkcs8_cap, size_t *out_pkcs8_len)
{
    if (mod_bits < 256u || mod_bits > 16384u || !pub_exp || pub_exp_len == 0 || pub_exp_len > (size_t)INT_MAX) {
        return JAM_CRYPTO_ERR_OPERATION;
    }
    while (pub_exp_len > 1u && pub_exp[0] == 0u) {
        pub_exp++;
        pub_exp_len--;
    }
    if (pub_exp_len > 256u) {
        return JAM_CRYPTO_ERR_OPERATION;
    }
    BIGNUM *ebn = BN_bin2bn(pub_exp, (int)pub_exp_len, NULL);
    if (!ebn) return JAM_CRYPTO_ERR_OPERATION;
    /* WebCrypto requires odd public exponent >= 3 (typically 3 or 65537). */
    if (!BN_is_odd(ebn) || BN_cmp(ebn, BN_value_one()) <= 0 || BN_num_bits(ebn) >= (int)mod_bits) {
        BN_free(ebn);
        return JAM_CRYPTO_ERR_OPERATION;
    }
    EVP_PKEY_CTX *ctx = EVP_PKEY_CTX_new_from_name(NULL, "RSA", NULL);
    EVP_PKEY *pkey = NULL;
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    if (!ctx || EVP_PKEY_keygen_init(ctx) != 1 ||
        EVP_PKEY_CTX_set_rsa_keygen_bits(ctx, (int)mod_bits) != 1 ||
        EVP_PKEY_CTX_set1_rsa_keygen_pubexp(ctx, ebn) != 1 ||
        EVP_PKEY_keygen(ctx, &pkey) != 1 || !pkey) {
        goto done;
    }
    int32_t r1 = export_spki_der(pkey, out_spki, spki_cap, out_spki_len);
    int32_t r2 = export_pkcs8_der(pkey, out_pkcs8, pkcs8_cap, out_pkcs8_len);
    if (r1 == JAM_CRYPTO_ERR_BUF_TOO_SMALL || r2 == JAM_CRYPTO_ERR_BUF_TOO_SMALL) {
        rc = JAM_CRYPTO_ERR_BUF_TOO_SMALL;
    } else if (r1 == JAM_CRYPTO_OK && r2 == JAM_CRYPTO_OK) {
        rc = JAM_CRYPTO_OK;
    }

done:
    EVP_PKEY_free(pkey);
    EVP_PKEY_CTX_free(ctx);
    BN_free(ebn);
    return rc;
}

static bool setup_rsa_sig_ctx(EVP_PKEY_CTX *pctx, int is_pss, const EVP_MD *md, uint32_t salt_len) {
    if (EVP_PKEY_CTX_set_signature_md(pctx, md) != 1) return false;
    if (is_pss) {
        if (EVP_PKEY_CTX_set_rsa_padding(pctx, RSA_PKCS1_PSS_PADDING) != 1 ||
            EVP_PKEY_CTX_set_rsa_mgf1_md(pctx, md) != 1 ||
            EVP_PKEY_CTX_set_rsa_pss_saltlen(pctx, (int)salt_len) != 1) {
            return false;
        }
    } else {
        if (EVP_PKEY_CTX_set_rsa_padding(pctx, RSA_PKCS1_PADDING) != 1) return false;
    }
    return true;
}

int32_t jam_crypto_rsa_sign(
    int is_pss, uint32_t hash_id, uint32_t salt_len,
    const uint8_t *pkcs8, size_t pkcs8_len,
    const uint8_t *msg, size_t msg_len,
    uint8_t *out_sig, size_t sig_cap, size_t *out_sig_len)
{
    const EVP_MD *md = md_for_hash(hash_id);
    if (!md) return JAM_CRYPTO_ERR_NOT_SUPPORTED;
    if (is_pss && salt_len > (uint32_t)INT_MAX) return JAM_CRYPTO_ERR_OPERATION;
    if (!msg && msg_len > 0) return JAM_CRYPTO_ERR_OPERATION;
    EVP_PKEY *pkey = import_pkcs8_der(pkcs8, pkcs8_len);
    if (!pkey || EVP_PKEY_base_id(pkey) != EVP_PKEY_RSA) {
        EVP_PKEY_free(pkey);
        return JAM_CRYPTO_ERR_OPERATION;
    }
    EVP_MD_CTX *mctx = EVP_MD_CTX_new();
    EVP_PKEY_CTX *pctx = NULL;
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    size_t slen = 0;
    if (!mctx || EVP_DigestSignInit(mctx, &pctx, md, NULL, pkey) != 1 ||
        !setup_rsa_sig_ctx(pctx, is_pss, md, salt_len) ||
        EVP_DigestSignUpdate(mctx, msg ? msg : (const uint8_t *)"", msg_len) != 1 ||
        EVP_DigestSignFinal(mctx, NULL, &slen) != 1) {
        goto done;
    }
    if (out_sig_len) *out_sig_len = slen;
    if (sig_cap < slen) { rc = JAM_CRYPTO_ERR_BUF_TOO_SMALL; goto done; }
    if (EVP_DigestSignFinal(mctx, out_sig, &slen) != 1) goto done;
    if (out_sig_len) *out_sig_len = slen;
    rc = JAM_CRYPTO_OK;

done:
    EVP_MD_CTX_free(mctx);
    EVP_PKEY_free(pkey);
    return rc;
}

int32_t jam_crypto_rsa_verify(
    int is_pss, uint32_t hash_id, uint32_t salt_len,
    const uint8_t *spki, size_t spki_len,
    const uint8_t *sig, size_t sig_len,
    const uint8_t *msg, size_t msg_len)
{
    const EVP_MD *md = md_for_hash(hash_id);
    if (!md) return JAM_CRYPTO_ERR_NOT_SUPPORTED;
    if (is_pss && salt_len > (uint32_t)INT_MAX) return 0;
    if ((!msg && msg_len > 0) || (!sig && sig_len > 0)) return JAM_CRYPTO_ERR_OPERATION;
    EVP_PKEY *pkey = import_spki_der(spki, spki_len);
    if (!pkey || EVP_PKEY_base_id(pkey) != EVP_PKEY_RSA) {
        EVP_PKEY_free(pkey);
        return JAM_CRYPTO_ERR_OPERATION;
    }
    EVP_MD_CTX *mctx = EVP_MD_CTX_new();
    EVP_PKEY_CTX *pctx = NULL;
    int32_t rc = 0;
    if (!mctx || EVP_DigestVerifyInit(mctx, &pctx, md, NULL, pkey) != 1 ||
        !setup_rsa_sig_ctx(pctx, is_pss, md, salt_len) ||
        EVP_DigestVerifyUpdate(mctx, msg ? msg : (const uint8_t *)"", msg_len) != 1) {
        goto done;
    }
    int vr = EVP_DigestVerifyFinal(mctx, sig ? sig : (const uint8_t *)"", sig_len);
    rc = (vr == 1) ? 1 : 0;

done:
    EVP_MD_CTX_free(mctx);
    EVP_PKEY_free(pkey);
    return rc;
}

static bool setup_oaep_ctx(EVP_PKEY_CTX *pctx, const EVP_MD *md, const uint8_t *label, size_t label_len) {
    if (EVP_PKEY_CTX_set_rsa_padding(pctx, RSA_PKCS1_OAEP_PADDING) != 1 ||
        EVP_PKEY_CTX_set_rsa_oaep_md(pctx, md) != 1 ||
        EVP_PKEY_CTX_set_rsa_mgf1_md(pctx, md) != 1) {
        return false;
    }
    if (label_len > 0 && label) {
        if (label_len > (size_t)INT_MAX) return false;
        /* OpenSSL takes ownership of the label buffer allocated via OPENSSL_malloc. */
        uint8_t *lcopy = (uint8_t *)OPENSSL_malloc(label_len);
        if (!lcopy) return false;
        memcpy(lcopy, label, label_len);
        if (EVP_PKEY_CTX_set0_rsa_oaep_label(pctx, lcopy, (int)label_len) != 1) {
            OPENSSL_free(lcopy);
            return false;
        }
    }
    return true;
}

int32_t jam_crypto_rsa_oaep_encrypt(
    uint32_t hash_id,
    const uint8_t *label, size_t label_len,
    const uint8_t *spki, size_t spki_len,
    const uint8_t *plain, size_t plain_len,
    uint8_t *out, size_t out_cap, size_t *out_len)
{
    const EVP_MD *md = md_for_hash(hash_id);
    if (!md) return JAM_CRYPTO_ERR_NOT_SUPPORTED;
    EVP_PKEY *pkey = import_spki_der(spki, spki_len);
    if (!pkey || EVP_PKEY_base_id(pkey) != EVP_PKEY_RSA) {
        EVP_PKEY_free(pkey);
        return JAM_CRYPTO_ERR_OPERATION;
    }
    EVP_PKEY_CTX *pctx = EVP_PKEY_CTX_new_from_pkey(NULL, pkey, NULL);
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    size_t need = 0;
    if (!pctx || EVP_PKEY_encrypt_init(pctx) != 1 ||
        !setup_oaep_ctx(pctx, md, label, label_len) ||
        EVP_PKEY_encrypt(pctx, NULL, &need, plain ? plain : (const uint8_t *)"", plain_len) != 1) {
        goto done;
    }
    if (out_len) *out_len = need;
    if (out_cap < need) { rc = JAM_CRYPTO_ERR_BUF_TOO_SMALL; goto done; }
    if (EVP_PKEY_encrypt(pctx, out, &need, plain ? plain : (const uint8_t *)"", plain_len) != 1) {
        goto done;
    }
    if (out_len) *out_len = need;
    rc = JAM_CRYPTO_OK;

done:
    EVP_PKEY_CTX_free(pctx);
    EVP_PKEY_free(pkey);
    return rc;
}

int32_t jam_crypto_rsa_oaep_decrypt(
    uint32_t hash_id,
    const uint8_t *label, size_t label_len,
    const uint8_t *pkcs8, size_t pkcs8_len,
    const uint8_t *ct, size_t ct_len,
    uint8_t *out, size_t out_cap, size_t *out_len)
{
    const EVP_MD *md = md_for_hash(hash_id);
    if (!md) return JAM_CRYPTO_ERR_NOT_SUPPORTED;
    EVP_PKEY *pkey = import_pkcs8_der(pkcs8, pkcs8_len);
    if (!pkey || EVP_PKEY_base_id(pkey) != EVP_PKEY_RSA) {
        EVP_PKEY_free(pkey);
        return JAM_CRYPTO_ERR_OPERATION;
    }
    EVP_PKEY_CTX *pctx = EVP_PKEY_CTX_new_from_pkey(NULL, pkey, NULL);
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    size_t max_len = 0;
    uint8_t *tmp = NULL;
    if (!pctx || EVP_PKEY_decrypt_init(pctx) != 1 ||
        !setup_oaep_ctx(pctx, md, label, label_len) ||
        EVP_PKEY_decrypt(pctx, NULL, &max_len, ct ? ct : (const uint8_t *)"", ct_len) != 1) {
        goto done;
    }
    tmp = (uint8_t *)malloc(max_len > 0 ? max_len : 1u);
    if (!tmp) goto done;
    size_t actual = max_len;
    if (EVP_PKEY_decrypt(pctx, tmp, &actual, ct ? ct : (const uint8_t *)"", ct_len) != 1) {
        goto done;
    }
    rc = copy_out(tmp, actual, out, out_cap, out_len);

done:
    if (tmp) {
        OPENSSL_cleanse(tmp, max_len);
        free(tmp);
    }
    EVP_PKEY_CTX_free(pctx);
    EVP_PKEY_free(pkey);
    return rc;
}

int32_t jam_crypto_rsa_spki_info(
    const uint8_t *spki, size_t spki_len,
    uint32_t *out_mod_bits,
    uint8_t *out_e, size_t e_cap, size_t *out_e_len)
{
    EVP_PKEY *pkey = import_spki_der(spki, spki_len);
    if (!pkey) return JAM_CRYPTO_ERR_DATA;
    int32_t rc = extract_rsa_meta(pkey, out_mod_bits, out_e, e_cap, out_e_len);
    EVP_PKEY_free(pkey);
    return rc;
}

int32_t jam_crypto_rsa_pkcs8_to_spki(
    const uint8_t *pkcs8, size_t pkcs8_len,
    uint8_t *out_spki, size_t spki_cap, size_t *out_spki_len,
    uint32_t *out_mod_bits,
    uint8_t *out_e, size_t e_cap, size_t *out_e_len)
{
    EVP_PKEY *pkey = import_pkcs8_der(pkcs8, pkcs8_len);
    if (!pkey) return JAM_CRYPTO_ERR_DATA;
    int32_t rc = extract_rsa_meta(pkey, out_mod_bits, out_e, e_cap, out_e_len);
    if (rc == JAM_CRYPTO_OK) {
        rc = export_spki_der(pkey, out_spki, spki_cap, out_spki_len);
    }
    EVP_PKEY_free(pkey);
    return rc;
}

int32_t jam_crypto_rsa_export_jwk_fields(
    const uint8_t *der, size_t der_len, int is_priv,
    uint8_t *out_fields, size_t out_cap, size_t *out_len, uint32_t *out_count)
{
    EVP_PKEY *pkey = is_priv ? import_pkcs8_der(der, der_len) : import_spki_der(der, der_len);
    if (!pkey || EVP_PKEY_base_id(pkey) != EVP_PKEY_RSA) {
        EVP_PKEY_free(pkey);
        return JAM_CRYPTO_ERR_DATA;
    }
    static const struct { uint32_t tag; const char *name; } kPub[2] = {
        { JAM_CRYPTO_JWK_F_N, OSSL_PKEY_PARAM_RSA_N },
        { JAM_CRYPTO_JWK_F_E, OSSL_PKEY_PARAM_RSA_E },
    };
    static const struct { uint32_t tag; const char *name; } kPriv[6] = {
        { JAM_CRYPTO_JWK_F_D,  OSSL_PKEY_PARAM_RSA_D },
        { JAM_CRYPTO_JWK_F_P,  OSSL_PKEY_PARAM_RSA_FACTOR1 },
        { JAM_CRYPTO_JWK_F_Q,  OSSL_PKEY_PARAM_RSA_FACTOR2 },
        { JAM_CRYPTO_JWK_F_DP, OSSL_PKEY_PARAM_RSA_EXPONENT1 },
        { JAM_CRYPTO_JWK_F_DQ, OSSL_PKEY_PARAM_RSA_EXPONENT2 },
        { JAM_CRYPTO_JWK_F_QI, OSSL_PKEY_PARAM_RSA_COEFFICIENT1 },
    };
    size_t pos = 0;
    uint32_t cnt = 0;
    bool too_small = false;
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    for (size_t i = 0; i < 2u; i++) {
        BIGNUM *bn = NULL;
        if (EVP_PKEY_get_bn_param(pkey, kPub[i].name, &bn) != 1 || !bn) {
            BN_free(bn);
            goto done;
        }
        int nb = BN_num_bytes(bn);
        size_t need = (size_t)(nb > 0 ? nb : 1) + 8u;
        if (!too_small && !append_bn_tlv(out_fields, out_cap, &pos, kPub[i].tag, bn, 0)) {
            too_small = true;
            pos += need;
        } else if (too_small) {
            pos += need;
        }
        cnt++;
        BN_free(bn);
    }
    if (is_priv) {
        for (size_t i = 0; i < 6u; i++) {
            BIGNUM *bn = NULL;
            if (EVP_PKEY_get_bn_param(pkey, kPriv[i].name, &bn) != 1 || !bn) {
                BN_free(bn);
                goto done;
            }
            int nb = BN_num_bytes(bn);
            size_t need = (size_t)(nb > 0 ? nb : 1) + 8u;
            if (!too_small && !append_bn_tlv(out_fields, out_cap, &pos, kPriv[i].tag, bn, 0)) {
                too_small = true;
                pos += need;
            } else if (too_small) {
                pos += need;
            }
            cnt++;
            BN_clear_free(bn);
        }
    }
    if (out_len) *out_len = pos;
    if (out_count) *out_count = cnt;
    rc = too_small ? JAM_CRYPTO_ERR_BUF_TOO_SMALL : JAM_CRYPTO_OK;

done:
    EVP_PKEY_free(pkey);
    return rc;
}

/* Deterministic BoringSSL-style algebraic validation for RSA JWK keys.
 * Avoids OpenSSL 3's EVP_PKEY_pairwise_check on RSA private keys, which runs
 * 64-round randomized Miller-Rabin primality tests on p and q on every import. */
static bool rsa_check_public_components(const BIGNUM *n, const BIGNUM *e) {
    int nbits = BN_num_bits(n);
    if (nbits < 256 || nbits > 16384 || !BN_is_odd(n)) return false;
    if (!BN_is_odd(e) || BN_cmp(e, BN_value_one()) <= 0 || BN_cmp(e, n) >= 0) return false;
    return true;
}

static bool rsa_check_private_components(
    const BIGNUM *n, const BIGNUM *e, const BIGNUM *d,
    const BIGNUM *p, const BIGNUM *q,
    const BIGNUM *dp, const BIGNUM *dq, const BIGNUM *qi)
{
    if (!rsa_check_public_components(n, e)) return false;
    if (!BN_is_odd(p) || !BN_is_odd(q) ||
        BN_cmp(p, BN_value_one()) <= 0 || BN_cmp(q, BN_value_one()) <= 0 ||
        BN_cmp(p, q) == 0 ||
        BN_cmp(p, n) >= 0 || BN_cmp(q, n) >= 0) {
        return false;
    }
    int nbits = BN_num_bits(n);
    int pbits = BN_num_bits(p);
    int qbits = BN_num_bits(q);
    if (pbits + qbits < nbits || pbits + qbits > nbits + 1) return false;
    if (BN_cmp(d, BN_value_one()) <= 0 || BN_cmp(d, n) >= 0) return false;
    if (BN_is_zero(dp) || BN_cmp(dp, p) >= 0) return false;
    if (BN_is_zero(dq) || BN_cmp(dq, q) >= 0) return false;
    if (BN_is_zero(qi) || BN_cmp(qi, p) >= 0) return false;

    /* Use regular BN_CTX_new (never BN_CTX_secure_new / mlock) for Linux seccomp safety,
     * and wipe every intermediate BIGNUM via BN_clear_free on exit. */
    BN_CTX *bn_ctx = BN_CTX_new();
    BIGNUM *tmp = BN_new();
    BIGNUM *p1 = BN_new();
    BIGNUM *q1 = BN_new();
    bool ok = false;
    if (!bn_ctx || !tmp || !p1 || !q1) goto done;

    /* n == p * q */
    if (BN_mul(tmp, p, q, bn_ctx) != 1 || BN_cmp(tmp, n) != 0) goto done;

    /* p1 = p - 1, q1 = q - 1 */
    if (BN_sub(p1, p, BN_value_one()) != 1 ||
        BN_sub(q1, q, BN_value_one()) != 1) {
        goto done;
    }

    /* dp == d mod (p - 1) and e * dp == 1 mod (p - 1) */
    if (BN_mod(tmp, d, p1, bn_ctx) != 1 || BN_cmp(tmp, dp) != 0) goto done;
    if (BN_mod_mul(tmp, e, dp, p1, bn_ctx) != 1 || !BN_is_one(tmp)) goto done;

    /* dq == d mod (q - 1) and e * dq == 1 mod (q - 1) */
    if (BN_mod(tmp, d, q1, bn_ctx) != 1 || BN_cmp(tmp, dq) != 0) goto done;
    if (BN_mod_mul(tmp, e, dq, q1, bn_ctx) != 1 || !BN_is_one(tmp)) goto done;

    /* q * qi == 1 mod p (also proves gcd(p, q) == 1) */
    if (BN_mod_mul(tmp, q, qi, p, bn_ctx) != 1 || !BN_is_one(tmp)) goto done;

    ok = true;

done:
    BN_clear_free(q1);
    BN_clear_free(p1);
    BN_clear_free(tmp);
    BN_CTX_free(bn_ctx);
    return ok;
}

int32_t jam_crypto_rsa_import_jwk_fields(
    const uint8_t *fields, size_t fields_len, uint32_t field_count, int is_priv,
    uint8_t *out_der, size_t out_cap, size_t *out_der_len,
    uint32_t *out_mod_bits, uint8_t *out_e, size_t e_cap, size_t *out_e_len)
{
    BIGNUM *n = NULL, *e = NULL, *d = NULL, *p = NULL, *q = NULL, *dp = NULL, *dq = NULL, *qi = NULL;
    OSSL_PARAM_BLD *bld = NULL;
    OSSL_PARAM *params = NULL;
    EVP_PKEY_CTX *ctx = NULL;
    EVP_PKEY *pkey = NULL;
    int32_t rc = JAM_CRYPTO_ERR_DATA;

    /* Cap minimal-encoded RSA JWK BIGNUM fields at 2048 B (16384 bits) upfront. */
    if (!read_bn_field_ex(fields, fields_len, field_count, JAM_CRYPTO_JWK_F_N, true, 2048u, &n) ||
        !read_bn_field_ex(fields, fields_len, field_count, JAM_CRYPTO_JWK_F_E, true, 2048u, &e)) {
        goto done;
    }
    if (is_priv) {
        if (!read_bn_field_ex(fields, fields_len, field_count, JAM_CRYPTO_JWK_F_D, true, 2048u, &d) ||
            !read_bn_field_ex(fields, fields_len, field_count, JAM_CRYPTO_JWK_F_P, true, 2048u, &p) ||
            !read_bn_field_ex(fields, fields_len, field_count, JAM_CRYPTO_JWK_F_Q, true, 2048u, &q) ||
            !read_bn_field_ex(fields, fields_len, field_count, JAM_CRYPTO_JWK_F_DP, true, 2048u, &dp) ||
            !read_bn_field_ex(fields, fields_len, field_count, JAM_CRYPTO_JWK_F_DQ, true, 2048u, &dq) ||
            !read_bn_field_ex(fields, fields_len, field_count, JAM_CRYPTO_JWK_F_QI, true, 2048u, &qi)) {
            goto done;
        }
        if (!rsa_check_private_components(n, e, d, p, q, dp, dq, qi)) {
            goto done;
        }
    } else if (!rsa_check_public_components(n, e)) {
        goto done;
    }

    bld = OSSL_PARAM_BLD_new();
    if (!bld || !OSSL_PARAM_BLD_push_BN(bld, OSSL_PKEY_PARAM_RSA_N, n) ||
        !OSSL_PARAM_BLD_push_BN(bld, OSSL_PKEY_PARAM_RSA_E, e)) {
        goto done;
    }
    if (is_priv) {
        if (!OSSL_PARAM_BLD_push_BN(bld, OSSL_PKEY_PARAM_RSA_D, d) ||
            !OSSL_PARAM_BLD_push_BN(bld, OSSL_PKEY_PARAM_RSA_FACTOR1, p) ||
            !OSSL_PARAM_BLD_push_BN(bld, OSSL_PKEY_PARAM_RSA_FACTOR2, q) ||
            !OSSL_PARAM_BLD_push_BN(bld, OSSL_PKEY_PARAM_RSA_EXPONENT1, dp) ||
            !OSSL_PARAM_BLD_push_BN(bld, OSSL_PKEY_PARAM_RSA_EXPONENT2, dq) ||
            !OSSL_PARAM_BLD_push_BN(bld, OSSL_PKEY_PARAM_RSA_COEFFICIENT1, qi)) {
            goto done;
        }
    }
    params = OSSL_PARAM_BLD_to_param(bld);
    ctx = EVP_PKEY_CTX_new_from_name(NULL, "RSA", NULL);
    if (!params || !ctx || EVP_PKEY_fromdata_init(ctx) != 1 ||
        EVP_PKEY_fromdata(ctx, &pkey, is_priv ? EVP_PKEY_KEYPAIR : EVP_PKEY_PUBLIC_KEY, params) != 1 || !pkey) {
        goto done;
    }
    rc = extract_rsa_meta(pkey, out_mod_bits, out_e, e_cap, out_e_len);
    if (rc == JAM_CRYPTO_OK) {
        rc = is_priv ? export_pkcs8_der(pkey, out_der, out_cap, out_der_len)
                     : export_spki_der(pkey, out_der, out_cap, out_der_len);
    }

done:
    EVP_PKEY_free(pkey);
    EVP_PKEY_CTX_free(ctx);
    OSSL_PARAM_free(params);
    OSSL_PARAM_BLD_free(bld);
    BN_free(n); BN_free(e);
    BN_clear_free(d); BN_clear_free(p); BN_clear_free(q);
    BN_clear_free(dp); BN_clear_free(dq); BN_clear_free(qi);
    return rc;
}

/* ---- EC primitives (P-256 / P-384 / P-521) ---- */

static bool pkey_matches_curve(EVP_PKEY *pkey, uint32_t crv_id) {
    if (EVP_PKEY_base_id(pkey) != EVP_PKEY_EC) return false;
    const char *want = group_name_for_curve(crv_id);
    if (!want) return false;
    char gname[64];
    size_t gl = 0;
    if (EVP_PKEY_get_utf8_string_param(pkey, OSSL_PKEY_PARAM_GROUP_NAME, gname, sizeof(gname), &gl) != 1) {
        return false;
    }
    if (strcmp(gname, want) == 0) return true;
    /* OpenSSL aliases P-256 / prime256v1, P-384 / secp384r1, P-521 / secp521r1. */
    if (crv_id == JAM_CRYPTO_CRV_P256 && strcmp(gname, "P-256") == 0) return true;
    if (crv_id == JAM_CRYPTO_CRV_P384 && strcmp(gname, "P-384") == 0) return true;
    if (crv_id == JAM_CRYPTO_CRV_P521 && strcmp(gname, "P-521") == 0) return true;
    return false;
}

int32_t jam_crypto_ec_generate(
    uint32_t crv_id,
    uint8_t *out_spki, size_t spki_cap, size_t *out_spki_len,
    uint8_t *out_pkcs8, size_t pkcs8_cap, size_t *out_pkcs8_len)
{
    const char *gname = group_name_for_curve(crv_id);
    if (!gname) return JAM_CRYPTO_ERR_NOT_SUPPORTED;
    EVP_PKEY_CTX *ctx = EVP_PKEY_CTX_new_from_name(NULL, "EC", NULL);
    EVP_PKEY *pkey = NULL;
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    if (!ctx || EVP_PKEY_keygen_init(ctx) != 1 ||
        EVP_PKEY_CTX_set_group_name(ctx, gname) != 1 ||
        EVP_PKEY_keygen(ctx, &pkey) != 1 || !pkey) {
        goto done;
    }
    int32_t r1 = export_spki_der(pkey, out_spki, spki_cap, out_spki_len);
    int32_t r2 = export_pkcs8_der(pkey, out_pkcs8, pkcs8_cap, out_pkcs8_len);
    if (r1 == JAM_CRYPTO_ERR_BUF_TOO_SMALL || r2 == JAM_CRYPTO_ERR_BUF_TOO_SMALL) {
        rc = JAM_CRYPTO_ERR_BUF_TOO_SMALL;
    } else if (r1 == JAM_CRYPTO_OK && r2 == JAM_CRYPTO_OK) {
        rc = JAM_CRYPTO_OK;
    }

done:
    EVP_PKEY_free(pkey);
    EVP_PKEY_CTX_free(ctx);
    return rc;
}

int32_t jam_crypto_ec_sign(
    uint32_t crv_id, uint32_t hash_id,
    const uint8_t *pkcs8, size_t pkcs8_len,
    const uint8_t *msg, size_t msg_len,
    uint8_t *out_sig, size_t sig_cap, size_t *out_sig_len)
{
    const EVP_MD *md = md_for_hash(hash_id);
    size_t clen = coord_len_for_curve(crv_id);
    if (!md || clen == 0) return JAM_CRYPTO_ERR_NOT_SUPPORTED;
    size_t p1363_len = clen * 2u;
    if (out_sig_len) *out_sig_len = p1363_len;
    if (sig_cap < p1363_len) return JAM_CRYPTO_ERR_BUF_TOO_SMALL;

    EVP_PKEY *pkey = import_pkcs8_der(pkcs8, pkcs8_len);
    if (!pkey || !pkey_matches_curve(pkey, crv_id)) {
        EVP_PKEY_free(pkey);
        return JAM_CRYPTO_ERR_OPERATION;
    }
    EVP_MD_CTX *mctx = EVP_MD_CTX_new();
    ECDSA_SIG *esig = NULL;
    uint8_t der_buf[256];
    size_t der_len = sizeof(der_buf);
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;

    if (!mctx || EVP_DigestSignInit(mctx, NULL, md, NULL, pkey) != 1 ||
        (!msg && msg_len > 0) ||
        EVP_DigestSignUpdate(mctx, msg ? msg : (const uint8_t *)"", msg_len) != 1 ||
        EVP_DigestSignFinal(mctx, der_buf, &der_len) != 1) {
        goto done;
    }
    const unsigned char *p = der_buf;
    esig = d2i_ECDSA_SIG(NULL, &p, (long)der_len);
    if (!esig) goto done;
    const BIGNUM *r = NULL, *s = NULL;
    ECDSA_SIG_get0(esig, &r, &s);
    if (!r || !s ||
        BN_bn2binpad(r, out_sig, (int)clen) != (int)clen ||
        BN_bn2binpad(s, out_sig + clen, (int)clen) != (int)clen) {
        goto done;
    }
    rc = JAM_CRYPTO_OK;

done:
    ECDSA_SIG_free(esig);
    EVP_MD_CTX_free(mctx);
    EVP_PKEY_free(pkey);
    return rc;
}

int32_t jam_crypto_ec_verify(
    uint32_t crv_id, uint32_t hash_id,
    const uint8_t *spki, size_t spki_len,
    const uint8_t *sig, size_t sig_len,
    const uint8_t *msg, size_t msg_len)
{
    const EVP_MD *md = md_for_hash(hash_id);
    size_t clen = coord_len_for_curve(crv_id);
    if (!md || clen == 0) return JAM_CRYPTO_ERR_NOT_SUPPORTED;
    if (!sig || sig_len != clen * 2u) return 0;
    if (!msg && msg_len > 0) return JAM_CRYPTO_ERR_OPERATION;

    EVP_PKEY *pkey = import_spki_der(spki, spki_len);
    if (!pkey || !pkey_matches_curve(pkey, crv_id)) {
        EVP_PKEY_free(pkey);
        return JAM_CRYPTO_ERR_OPERATION;
    }
    ECDSA_SIG *esig = ECDSA_SIG_new();
    BIGNUM *r = BN_bin2bn(sig, (int)clen, NULL);
    BIGNUM *s = BN_bin2bn(sig + clen, (int)clen, NULL);
    unsigned char *der = NULL;
    EVP_MD_CTX *mctx = NULL;
    int32_t rc = 0;

    if (!esig || !r || !s || ECDSA_SIG_set0(esig, r, s) != 1) {
        BN_free(r);
        BN_free(s);
        ECDSA_SIG_free(esig);
        EVP_PKEY_free(pkey);
        return 0;
    }
    /* ECDSA_SIG_set0 took ownership of r and s. */
    int dlen = i2d_ECDSA_SIG(esig, &der);
    ECDSA_SIG_free(esig);
    if (dlen <= 0 || !der) {
        EVP_PKEY_free(pkey);
        return 0;
    }
    mctx = EVP_MD_CTX_new();
    if (mctx && EVP_DigestVerifyInit(mctx, NULL, md, NULL, pkey) == 1 &&
        EVP_DigestVerifyUpdate(mctx, msg ? msg : (const uint8_t *)"", msg_len) == 1 &&
        EVP_DigestVerifyFinal(mctx, der, (size_t)dlen) == 1) {
        rc = 1;
    }
    EVP_MD_CTX_free(mctx);
    OPENSSL_free(der);
    EVP_PKEY_free(pkey);
    return rc;
}

int32_t jam_crypto_ec_derive_bits(
    uint32_t crv_id,
    const uint8_t *priv_pkcs8, size_t priv_len,
    const uint8_t *pub_spki, size_t pub_len,
    uint8_t *out, size_t out_cap, size_t *out_len)
{
    size_t clen = coord_len_for_curve(crv_id);
    if (clen == 0) return JAM_CRYPTO_ERR_NOT_SUPPORTED;
    EVP_PKEY *priv = import_pkcs8_der(priv_pkcs8, priv_len);
    EVP_PKEY *pub = import_spki_der(pub_spki, pub_len);
    if (!priv || !pub || !pkey_matches_curve(priv, crv_id) || !pkey_matches_curve(pub, crv_id)) {
        EVP_PKEY_free(priv);
        EVP_PKEY_free(pub);
        return JAM_CRYPTO_ERR_INVALID_ACCESS;
    }
    EVP_PKEY_CTX *ctx = EVP_PKEY_CTX_new_from_pkey(NULL, priv, NULL);
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    uint8_t secret[128];
    size_t slen = sizeof(secret);
    if (!ctx || EVP_PKEY_derive_init(ctx) != 1 ||
        EVP_PKEY_derive_set_peer(ctx, pub) != 1 ||
        EVP_PKEY_derive(ctx, secret, &slen) != 1) {
        goto done;
    }
    rc = copy_out(secret, slen, out, out_cap, out_len);

done:
    OPENSSL_cleanse(secret, sizeof(secret));
    EVP_PKEY_CTX_free(ctx);
    EVP_PKEY_free(priv);
    EVP_PKEY_free(pub);
    return rc;
}

static EVP_PKEY *ec_from_uncompressed(uint32_t crv_id, const uint8_t *raw, size_t raw_len, const BIGNUM *d_opt) {
    const char *gname = group_name_for_curve(crv_id);
    if (!gname) return NULL;
    OSSL_PARAM_BLD *bld = OSSL_PARAM_BLD_new();
    OSSL_PARAM *params = NULL;
    EVP_PKEY_CTX *ctx = NULL;
    EVP_PKEY *pkey = NULL;
    if (!bld || !OSSL_PARAM_BLD_push_utf8_string(bld, OSSL_PKEY_PARAM_GROUP_NAME, gname, 0) ||
        !OSSL_PARAM_BLD_push_octet_string(bld, OSSL_PKEY_PARAM_PUB_KEY, raw, raw_len)) {
        goto done;
    }
    if (d_opt && !OSSL_PARAM_BLD_push_BN(bld, OSSL_PKEY_PARAM_PRIV_KEY, d_opt)) {
        goto done;
    }
    params = OSSL_PARAM_BLD_to_param(bld);
    ctx = EVP_PKEY_CTX_new_from_name(NULL, "EC", NULL);
    if (!params || !ctx || EVP_PKEY_fromdata_init(ctx) != 1 ||
        EVP_PKEY_fromdata(ctx, &pkey, d_opt ? EVP_PKEY_KEYPAIR : EVP_PKEY_PUBLIC_KEY, params) != 1 || !pkey) {
        goto done;
    }
    if (d_opt ? !pkey_check_private_pair(pkey) : !pkey_check_public(pkey)) {
        EVP_PKEY_free(pkey);
        pkey = NULL;
    }

done:
    EVP_PKEY_CTX_free(ctx);
    OSSL_PARAM_free(params);
    OSSL_PARAM_BLD_free(bld);
    return pkey;
}

int32_t jam_crypto_ec_import_raw(
    uint32_t crv_id,
    const uint8_t *raw, size_t raw_len,
    uint8_t *out_spki, size_t spki_cap, size_t *out_spki_len)
{
    size_t clen = coord_len_for_curve(crv_id);
    if (clen == 0) return JAM_CRYPTO_ERR_NOT_SUPPORTED;
    bool ok_uncomp = (raw && raw_len == 1u + 2u * clen && raw[0] == 0x04u);
    bool ok_comp = (raw && raw_len == 1u + clen && (raw[0] == 0x02u || raw[0] == 0x03u));
    if (!ok_uncomp && !ok_comp) return JAM_CRYPTO_ERR_DATA;
    EVP_PKEY *pkey = ec_from_uncompressed(crv_id, raw, raw_len, NULL);
    if (!pkey) return JAM_CRYPTO_ERR_DATA;
    int32_t rc = export_spki_der(pkey, out_spki, spki_cap, out_spki_len);
    EVP_PKEY_free(pkey);
    return rc;
}

int32_t jam_crypto_ec_export_raw(
    uint32_t crv_id,
    const uint8_t *spki, size_t spki_len,
    uint8_t *out_raw, size_t raw_cap, size_t *out_raw_len)
{
    size_t clen = coord_len_for_curve(crv_id);
    if (clen == 0) return JAM_CRYPTO_ERR_NOT_SUPPORTED;
    EVP_PKEY *pkey = import_spki_der(spki, spki_len);
    if (!pkey || !pkey_matches_curve(pkey, crv_id)) {
        EVP_PKEY_free(pkey);
        return JAM_CRYPTO_ERR_DATA;
    }
    uint8_t buf[256];
    size_t blen = 0;
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    if (EVP_PKEY_get_octet_string_param(pkey, OSSL_PKEY_PARAM_ENCODED_PUBLIC_KEY, buf, sizeof(buf), &blen) == 1 &&
        blen == 1u + 2u * clen && buf[0] == 0x04u) {
        rc = copy_out(buf, blen, out_raw, raw_cap, out_raw_len);
    }
    EVP_PKEY_free(pkey);
    return rc;
}

int32_t jam_crypto_ec_spki_validate(uint32_t crv_id, const uint8_t *spki, size_t spki_len) {
    EVP_PKEY *pkey = import_spki_der(spki, spki_len);
    if (!pkey) return JAM_CRYPTO_ERR_DATA;
    bool ok = pkey_matches_curve(pkey, crv_id) && pkey_check_public(pkey);
    EVP_PKEY_free(pkey);
    return ok ? JAM_CRYPTO_OK : JAM_CRYPTO_ERR_DATA;
}

int32_t jam_crypto_ec_pkcs8_to_spki(
    uint32_t crv_id,
    const uint8_t *pkcs8, size_t pkcs8_len,
    uint8_t *out_spki, size_t spki_cap, size_t *out_spki_len)
{
    EVP_PKEY *pkey = import_pkcs8_der(pkcs8, pkcs8_len);
    if (!pkey || !pkey_matches_curve(pkey, crv_id) || !pkey_check_private_pair(pkey)) {
        EVP_PKEY_free(pkey);
        return JAM_CRYPTO_ERR_DATA;
    }
    int32_t rc = export_spki_der(pkey, out_spki, spki_cap, out_spki_len);
    EVP_PKEY_free(pkey);
    return rc;
}

int32_t jam_crypto_ec_export_jwk_fields(
    uint32_t crv_id,
    const uint8_t *der, size_t der_len, int is_priv,
    uint8_t *out_fields, size_t out_cap, size_t *out_len, uint32_t *out_count)
{
    size_t clen = coord_len_for_curve(crv_id);
    if (clen == 0) return JAM_CRYPTO_ERR_NOT_SUPPORTED;
    EVP_PKEY *pkey = is_priv ? import_pkcs8_der(der, der_len) : import_spki_der(der, der_len);
    if (!pkey || !pkey_matches_curve(pkey, crv_id)) {
        EVP_PKEY_free(pkey);
        return JAM_CRYPTO_ERR_DATA;
    }
    uint8_t pub[256];
    size_t pub_len = 0;
    BIGNUM *d = NULL;
    size_t pos = 0;
    uint32_t cnt = 0;
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    if (EVP_PKEY_get_octet_string_param(pkey, OSSL_PKEY_PARAM_ENCODED_PUBLIC_KEY, pub, sizeof(pub), &pub_len) != 1 ||
        pub_len != 1u + 2u * clen || pub[0] != 0x04u) {
        goto done;
    }
    if (!append_tlv(out_fields, out_cap, &pos, JAM_CRYPTO_JWK_F_X, pub + 1u, clen) ||
        !append_tlv(out_fields, out_cap, &pos, JAM_CRYPTO_JWK_F_Y, pub + 1u + clen, clen)) {
        rc = JAM_CRYPTO_ERR_BUF_TOO_SMALL;
        goto done;
    }
    cnt = 2u;
    if (is_priv) {
        if (EVP_PKEY_get_bn_param(pkey, OSSL_PKEY_PARAM_PRIV_KEY, &d) != 1 || !d) goto done;
        if (!append_bn_tlv(out_fields, out_cap, &pos, JAM_CRYPTO_JWK_F_EC_D, d, clen)) {
            rc = JAM_CRYPTO_ERR_BUF_TOO_SMALL;
            goto done;
        }
        cnt = 3u;
    }
    if (out_len) *out_len = pos;
    if (out_count) *out_count = cnt;
    rc = JAM_CRYPTO_OK;

done:
    BN_clear_free(d);
    EVP_PKEY_free(pkey);
    return rc;
}

int32_t jam_crypto_ec_import_jwk_fields(
    uint32_t crv_id,
    const uint8_t *fields, size_t fields_len, uint32_t field_count, int is_priv,
    uint8_t *out_der, size_t out_cap, size_t *out_der_len)
{
    size_t clen = coord_len_for_curve(crv_id);
    if (clen == 0) return JAM_CRYPTO_ERR_NOT_SUPPORTED;
    BIGNUM *x = NULL, *y = NULL, *d = NULL;
    int32_t rc = JAM_CRYPTO_ERR_DATA;
    if (!read_bn_field(fields, fields_len, field_count, JAM_CRYPTO_JWK_F_X, &x) ||
        !read_bn_field(fields, fields_len, field_count, JAM_CRYPTO_JWK_F_Y, &y)) {
        goto done;
    }
    if (is_priv && !read_bn_field(fields, fields_len, field_count, JAM_CRYPTO_JWK_F_EC_D, &d)) {
        goto done;
    }
    uint8_t raw[256];
    raw[0] = 0x04u;
    if (BN_bn2binpad(x, raw + 1u, (int)clen) != (int)clen ||
        BN_bn2binpad(y, raw + 1u + clen, (int)clen) != (int)clen) {
        goto done;
    }
    EVP_PKEY *pkey = ec_from_uncompressed(crv_id, raw, 1u + 2u * clen, is_priv ? d : NULL);
    if (!pkey) goto done;
    rc = is_priv ? export_pkcs8_der(pkey, out_der, out_cap, out_der_len)
                 : export_spki_der(pkey, out_der, out_cap, out_der_len);
    EVP_PKEY_free(pkey);

done:
    BN_free(x);
    BN_free(y);
    BN_clear_free(d);
    return rc;
}

int32_t jam_crypto_pbkdf2_derive(
    uint32_t hash_id,
    const uint8_t *password, size_t password_len,
    const uint8_t *salt, size_t salt_len,
    uint32_t iterations,
    uint8_t *out, size_t out_len)
{
    const EVP_MD *md = md_for_hash(hash_id);
    if (!md) return JAM_CRYPTO_ERR_NOT_SUPPORTED;
    if (iterations == 0u) return JAM_CRYPTO_ERR_OPERATION;
    if (out_len == 0u) return JAM_CRYPTO_OK;
    if (!out || password_len > (size_t)INT_MAX || salt_len > (size_t)INT_MAX ||
        iterations > (uint32_t)INT_MAX || out_len > (size_t)INT_MAX) {
        return JAM_CRYPTO_ERR_OPERATION;
    }
    static const unsigned char kEmpty = 0u;
    const char *pw = password ? (const char *)password : (const char *)&kEmpty;
    const unsigned char *st = salt ? (const unsigned char *)salt : &kEmpty;
    return PKCS5_PBKDF2_HMAC(pw, (int)password_len, st, (int)salt_len,
                             (int)iterations, md, (int)out_len, out) == 1
        ? JAM_CRYPTO_OK
        : JAM_CRYPTO_ERR_OPERATION;
}

/* ---- OKP primitives (Ed25519 / X25519) ---- */

int32_t jam_crypto_okp_generate(int is_x25519, uint8_t out_pub[32], uint8_t out_priv[32]) {
    if (!out_pub || !out_priv) return JAM_CRYPTO_ERR_OPERATION;
    int id = is_x25519 ? EVP_PKEY_X25519 : EVP_PKEY_ED25519;
    EVP_PKEY_CTX *ctx = EVP_PKEY_CTX_new_id(id, NULL);
    EVP_PKEY *pkey = NULL;
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    size_t pub_len = 32u, priv_len = 32u;
    if (!ctx || EVP_PKEY_keygen_init(ctx) != 1 || EVP_PKEY_keygen(ctx, &pkey) != 1 || !pkey) {
        goto done;
    }
    if (EVP_PKEY_get_raw_public_key(pkey, out_pub, &pub_len) != 1 || pub_len != 32u ||
        EVP_PKEY_get_raw_private_key(pkey, out_priv, &priv_len) != 1 || priv_len != 32u) {
        OPENSSL_cleanse(out_pub, 32u);
        OPENSSL_cleanse(out_priv, 32u);
        goto done;
    }
    rc = JAM_CRYPTO_OK;

done:
    EVP_PKEY_free(pkey);
    EVP_PKEY_CTX_free(ctx);
    return rc;
}

int32_t jam_crypto_okp_pub_from_priv(int is_x25519, const uint8_t priv[32], uint8_t out_pub[32]) {
    if (!priv || !out_pub) return JAM_CRYPTO_ERR_OPERATION;
    int id = is_x25519 ? EVP_PKEY_X25519 : EVP_PKEY_ED25519;
    EVP_PKEY *pkey = EVP_PKEY_new_raw_private_key(id, NULL, priv, 32u);
    if (!pkey) return JAM_CRYPTO_ERR_DATA;
    size_t pub_len = 32u;
    int32_t rc = (EVP_PKEY_get_raw_public_key(pkey, out_pub, &pub_len) == 1 && pub_len == 32u)
        ? JAM_CRYPTO_OK
        : JAM_CRYPTO_ERR_OPERATION;
    if (rc != JAM_CRYPTO_OK) OPENSSL_cleanse(out_pub, 32u);
    EVP_PKEY_free(pkey);
    return rc;
}

int32_t jam_crypto_ed25519_sign(
    const uint8_t priv[32],
    const uint8_t *msg, size_t msg_len,
    uint8_t out_sig[64])
{
    if (!priv || !out_sig || (!msg && msg_len > 0u)) return JAM_CRYPTO_ERR_OPERATION;
    EVP_PKEY *pkey = EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, NULL, priv, 32u);
    if (!pkey) return JAM_CRYPTO_ERR_DATA;
    EVP_MD_CTX *mctx = EVP_MD_CTX_new();
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    static const uint8_t kEmpty = 0u;
    size_t sig_len = 64u;
    if (mctx && EVP_DigestSignInit(mctx, NULL, NULL, NULL, pkey) == 1 &&
        EVP_DigestSign(mctx, out_sig, &sig_len, msg ? msg : &kEmpty, msg_len) == 1 &&
        sig_len == 64u) {
        rc = JAM_CRYPTO_OK;
    } else {
        OPENSSL_cleanse(out_sig, 64u);
    }
    EVP_MD_CTX_free(mctx);
    EVP_PKEY_free(pkey);
    return rc;
}

/* All 14 canonical + non-canonical 32-byte encodings of small-order points on
 * Edwards25519 (https://eprint.iacr.org/2020/1244.pdf Table 3). */
static const uint8_t kEd25519SmallOrder[14][32] = {
    { 0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
      0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0xEC,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
      0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x7F },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
      0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x80 },
    { 0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
      0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00 },
    { 0xC7,0x17,0x6A,0x70,0x3D,0x4D,0xD8,0x4F,0xBA,0x3C,0x0B,0x76,0x0D,0x10,0x67,0x0F,
      0x2A,0x20,0x53,0xFA,0x2C,0x39,0xCC,0xC6,0x4E,0xC7,0xFD,0x77,0x92,0xAC,0x03,0x7A },
    { 0xC7,0x17,0x6A,0x70,0x3D,0x4D,0xD8,0x4F,0xBA,0x3C,0x0B,0x76,0x0D,0x10,0x67,0x0F,
      0x2A,0x20,0x53,0xFA,0x2C,0x39,0xCC,0xC6,0x4E,0xC7,0xFD,0x77,0x92,0xAC,0x03,0xFA },
    { 0x26,0xE8,0x95,0x8F,0xC2,0xB2,0x27,0xB0,0x45,0xC3,0xF4,0x89,0xF2,0xEF,0x98,0xF0,
      0xD5,0xDF,0xAC,0x05,0xD3,0xC6,0x33,0x39,0xB1,0x38,0x02,0x88,0x6D,0x53,0xFC,0x05 },
    { 0x26,0xE8,0x95,0x8F,0xC2,0xB2,0x27,0xB0,0x45,0xC3,0xF4,0x89,0xF2,0xEF,0x98,0xF0,
      0xD5,0xDF,0xAC,0x05,0xD3,0xC6,0x33,0x39,0xB1,0x38,0x02,0x88,0x6D,0x53,0xFC,0x85 },
    { 0x01,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
      0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x80 },
    { 0xEC,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
      0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF },
    { 0xEE,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
      0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x7F },
    { 0xEE,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
      0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF },
    { 0xED,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
      0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF },
    { 0xED,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,
      0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0xFF,0x7F },
};

static bool ed25519_is_small_order(const uint8_t pt[32]) {
    uint32_t match = 0u;
    for (size_t i = 0; i < 14u; i++) {
        match |= (CRYPTO_memcmp(pt, kEd25519SmallOrder[i], 32u) == 0) ? 1u : 0u;
    }
    return match != 0u;
}

int32_t jam_crypto_ed25519_verify(
    const uint8_t pub[32],
    const uint8_t *sig, size_t sig_len,
    const uint8_t *msg, size_t msg_len)
{
    if (!pub || (!msg && msg_len > 0u)) return JAM_CRYPTO_ERR_OPERATION;
    if (!sig || sig_len != 64u) return 0;
    if (ed25519_is_small_order(pub) || ed25519_is_small_order(sig)) return 0;
    EVP_PKEY *pkey = EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, NULL, pub, 32u);
    if (!pkey) return 0;
    EVP_MD_CTX *mctx = EVP_MD_CTX_new();
    static const uint8_t kEmpty = 0u;
    int32_t rc = 0;
    if (mctx && EVP_DigestVerifyInit(mctx, NULL, NULL, NULL, pkey) == 1 &&
        EVP_DigestVerify(mctx, sig, 64u, msg ? msg : &kEmpty, msg_len) == 1) {
        rc = 1;
    }
    EVP_MD_CTX_free(mctx);
    EVP_PKEY_free(pkey);
    return rc;
}

int32_t jam_crypto_x25519_derive(
    const uint8_t priv[32],
    const uint8_t pub[32],
    uint8_t out_secret[32])
{
    if (!priv || !pub || !out_secret) return JAM_CRYPTO_ERR_OPERATION;
    EVP_PKEY *priv_key = EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519, NULL, priv, 32u);
    EVP_PKEY *pub_key = EVP_PKEY_new_raw_public_key(EVP_PKEY_X25519, NULL, pub, 32u);
    EVP_PKEY_CTX *ctx = NULL;
    uint8_t secret[32];
    size_t slen = sizeof(secret);
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    if (!priv_key || !pub_key) goto done;
    ctx = EVP_PKEY_CTX_new_from_pkey(NULL, priv_key, NULL);
    if (!ctx || EVP_PKEY_derive_init(ctx) != 1 ||
        EVP_PKEY_derive_set_peer(ctx, pub_key) != 1 ||
        EVP_PKEY_derive(ctx, secret, &slen) != 1 || slen != 32u) {
        goto done;
    }
    /* RFC 7748 / WebCrypto: reject all-zero shared secrets in constant time. */
    uint8_t acc = 0u;
    for (size_t i = 0; i < 32u; i++) {
        acc |= secret[i];
    }
    if (acc == 0u) goto done;
    memcpy(out_secret, secret, 32u);
    rc = JAM_CRYPTO_OK;

done:
    OPENSSL_cleanse(secret, sizeof(secret));
    EVP_PKEY_CTX_free(ctx);
    EVP_PKEY_free(priv_key);
    EVP_PKEY_free(pub_key);
    return rc;
}

/* ---- ChaCha20-Poly1305 AEAD (RFC 8439) ---- */

int32_t jam_crypto_chacha20_poly1305_encrypt(
    const uint8_t *key, size_t key_len,
    const uint8_t *nonce, size_t nonce_len,
    const uint8_t *aad, size_t aad_len,
    const uint8_t *in, size_t in_len,
    uint8_t *out, size_t out_cap, size_t *out_len)
{
    if (ensure_crypto_init() != 0 || !g_chacha20_poly1305) return JAM_CRYPTO_ERR_OPERATION;
    if (!key || key_len != 32u || !nonce || nonce_len != 12u) return JAM_CRYPTO_ERR_OPERATION;
    if (in_len > SIZE_MAX - 16u || in_len > (size_t)INT_MAX || aad_len > (size_t)INT_MAX) {
        return JAM_CRYPTO_ERR_OPERATION;
    }
    if ((aad_len > 0u && !aad) || (in_len > 0u && !in)) return JAM_CRYPTO_ERR_OPERATION;
    size_t need = in_len + 16u;
    if (out_len) *out_len = need;
    if (out_cap < need) return JAM_CRYPTO_ERR_BUF_TOO_SMALL;
    if (!out) return JAM_CRYPTO_ERR_OPERATION;

    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return JAM_CRYPTO_ERR_OPERATION;
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    int len = 0, flen = 0;

    if (EVP_EncryptInit_ex2(ctx, g_chacha20_poly1305, NULL, NULL, NULL) != 1 ||
        EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_IVLEN, 12, NULL) != 1 ||
        EVP_EncryptInit_ex2(ctx, NULL, key, nonce, NULL) != 1) {
        goto done;
    }
    if (aad_len > 0u) {
        int aad_out = 0;
        if (EVP_EncryptUpdate(ctx, NULL, &aad_out, aad, (int)aad_len) != 1) goto done;
    }
    if (in_len > 0u && EVP_EncryptUpdate(ctx, out, &len, in, (int)in_len) != 1) goto done;
    if (len < 0 || (size_t)len > in_len) goto done;
    if (EVP_EncryptFinal_ex(ctx, out + len, &flen) != 1) goto done;
    if (flen < 0 || (size_t)len + (size_t)flen != in_len) goto done;
    if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_GET_TAG, 16, out + in_len) != 1) goto done;
    if (out_len) *out_len = need;
    rc = JAM_CRYPTO_OK;

done:
    if (rc != JAM_CRYPTO_OK) OPENSSL_cleanse(out, need);
    EVP_CIPHER_CTX_free(ctx);
    return rc;
}

int32_t jam_crypto_chacha20_poly1305_decrypt(
    const uint8_t *key, size_t key_len,
    const uint8_t *nonce, size_t nonce_len,
    const uint8_t *aad, size_t aad_len,
    const uint8_t *in, size_t in_len,
    uint8_t *out, size_t out_cap, size_t *out_len)
{
    if (ensure_crypto_init() != 0 || !g_chacha20_poly1305) return JAM_CRYPTO_ERR_OPERATION;
    if (!key || key_len != 32u || !nonce || nonce_len != 12u) return JAM_CRYPTO_ERR_OPERATION;
    if (!in || in_len < 16u || aad_len > (size_t)INT_MAX) return JAM_CRYPTO_ERR_OPERATION;
    if (aad_len > 0u && !aad) return JAM_CRYPTO_ERR_OPERATION;
    size_t ct_len = in_len - 16u;
    if (ct_len > (size_t)INT_MAX) return JAM_CRYPTO_ERR_OPERATION;
    if (out_len) *out_len = ct_len;
    if (out_cap < ct_len) return JAM_CRYPTO_ERR_BUF_TOO_SMALL;
    if (ct_len > 0u && !out) return JAM_CRYPTO_ERR_OPERATION;

    EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();
    if (!ctx) return JAM_CRYPTO_ERR_OPERATION;
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    int len = 0, flen = 0;
    uint8_t tag_copy[16];
    uint8_t scratch[16];
    memcpy(tag_copy, in + ct_len, 16u);
    uint8_t *dst = ct_len > 0u ? out : scratch;

    if (EVP_DecryptInit_ex2(ctx, g_chacha20_poly1305, NULL, NULL, NULL) != 1 ||
        EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_IVLEN, 12, NULL) != 1 ||
        EVP_DecryptInit_ex2(ctx, NULL, key, nonce, NULL) != 1) {
        goto done;
    }
    if (aad_len > 0u) {
        int aad_out = 0;
        if (EVP_DecryptUpdate(ctx, NULL, &aad_out, aad, (int)aad_len) != 1) goto done;
    }
    if (ct_len > 0u && EVP_DecryptUpdate(ctx, dst, &len, in, (int)ct_len) != 1) goto done;
    if (len < 0 || (size_t)len > ct_len) goto done;
    if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_TAG, 16, tag_copy) != 1) goto done;
    if (EVP_DecryptFinal_ex(ctx, dst + len, &flen) != 1) goto done;
    if (flen < 0 || (size_t)len + (size_t)flen != ct_len) goto done;
    if (out_len) *out_len = ct_len;
    rc = JAM_CRYPTO_OK;

done:
    if (rc != JAM_CRYPTO_OK && ct_len > 0u) OPENSSL_cleanse(out, ct_len);
    OPENSSL_cleanse(tag_copy, sizeof(tag_copy));
    OPENSSL_cleanse(scratch, sizeof(scratch));
    EVP_CIPHER_CTX_free(ctx);
    return rc;
}

/* ---- SHA-3 digests & SHAKE XOF ---- */

int32_t jam_crypto_sha3_digest(
    uint32_t hash_id,
    const uint8_t *data, size_t data_len,
    uint8_t *out, size_t out_cap, size_t *out_len)
{
    if (ensure_crypto_init() != 0) return JAM_CRYPTO_ERR_OPERATION;
    const EVP_MD *md = NULL;
    size_t dlen = 0u;
    switch (hash_id) {
    case JAM_CRYPTO_SHA3_256: md = g_sha3_256; dlen = 32u; break;
    case JAM_CRYPTO_SHA3_384: md = g_sha3_384; dlen = 48u; break;
    case JAM_CRYPTO_SHA3_512: md = g_sha3_512; dlen = 64u; break;
    default: return JAM_CRYPTO_ERR_NOT_SUPPORTED;
    }
    if (!md || (!data && data_len > 0u)) return JAM_CRYPTO_ERR_OPERATION;
    if (out_len) *out_len = dlen;
    if (out_cap < dlen) return JAM_CRYPTO_ERR_BUF_TOO_SMALL;
    if (!out) return JAM_CRYPTO_ERR_OPERATION;

    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    if (!ctx) return JAM_CRYPTO_ERR_OPERATION;
    static const uint8_t kEmpty = 0u;
    unsigned int written = 0u;
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    if (EVP_DigestInit_ex2(ctx, md, NULL) == 1 &&
        EVP_DigestUpdate(ctx, data ? data : &kEmpty, data_len) == 1 &&
        EVP_DigestFinal_ex(ctx, out, &written) == 1 &&
        (size_t)written == dlen) {
        rc = JAM_CRYPTO_OK;
    } else {
        OPENSSL_cleanse(out, dlen);
    }
    EVP_MD_CTX_free(ctx);
    return rc;
}

int32_t jam_crypto_shake_xof(
    uint32_t xof_id,
    const uint8_t *data, size_t data_len,
    uint8_t *out, size_t out_len)
{
    if (ensure_crypto_init() != 0) return JAM_CRYPTO_ERR_OPERATION;
    const EVP_MD *md = NULL;
    switch (xof_id) {
    case JAM_CRYPTO_SHAKE128: md = g_shake128; break;
    case JAM_CRYPTO_SHAKE256: md = g_shake256; break;
    default: return JAM_CRYPTO_ERR_NOT_SUPPORTED;
    }
    if (!md || (!data && data_len > 0u) || out_len > (size_t)INT_MAX) {
        return JAM_CRYPTO_ERR_OPERATION;
    }
    if (out_len == 0u) return JAM_CRYPTO_OK;
    if (!out) return JAM_CRYPTO_ERR_OPERATION;

    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    if (!ctx) return JAM_CRYPTO_ERR_OPERATION;
    static const uint8_t kEmpty = 0u;
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    if (EVP_DigestInit_ex2(ctx, md, NULL) == 1 &&
        EVP_DigestUpdate(ctx, data ? data : &kEmpty, data_len) == 1 &&
        EVP_DigestFinalXOF(ctx, out, out_len) == 1) {
        rc = JAM_CRYPTO_OK;
    } else {
        OPENSSL_cleanse(out, out_len);
    }
    EVP_MD_CTX_free(ctx);
    return rc;
}

/* ---- KMAC128 / KMAC256 (NIST SP 800-185) ---- */

int32_t jam_crypto_kmac(
    int is_kmac256,
    const uint8_t *key, size_t key_len,
    const uint8_t *custom, size_t custom_len,
    const uint8_t *msg, size_t msg_len,
    uint8_t *out, size_t out_len)
{
    if (ensure_crypto_init() != 0) return JAM_CRYPTO_ERR_OPERATION;
    EVP_MAC *mac = is_kmac256 ? g_kmac256 : g_kmac128;
    if (!mac) return JAM_CRYPTO_ERR_OPERATION;
    if ((!key && key_len > 0u) || (!custom && custom_len > 0u) || (!msg && msg_len > 0u)) {
        return JAM_CRYPTO_ERR_OPERATION;
    }
    if (out_len > (size_t)INT_MAX) return JAM_CRYPTO_ERR_OPERATION;
    /* OpenSSL 3.0's EVP_MAC-KMAC enforces key_len in [4, 512] and custom_len <= 256
     * on older 3.0 builds; return NOT_SUPPORTED so callers can run pure-Blood KMAC. */
    if (key_len < 4u || key_len > 512u || custom_len > 256u) {
        return JAM_CRYPTO_ERR_NOT_SUPPORTED;
    }
    if (out_len == 0u) return JAM_CRYPTO_OK;
    if (!out) return JAM_CRYPTO_ERR_OPERATION;

    EVP_MAC_CTX *ctx = EVP_MAC_CTX_new(mac);
    if (!ctx) return JAM_CRYPTO_ERR_OPERATION;
    static const uint8_t kEmpty = 0u;
    uint8_t custom_copy[256];
    OSSL_PARAM params[3];
    size_t nparams = 0u;
    params[nparams++] = OSSL_PARAM_construct_size_t(OSSL_MAC_PARAM_SIZE, &out_len);
    if (custom_len > 0u) {
        memcpy(custom_copy, custom, custom_len);
        params[nparams++] = OSSL_PARAM_construct_octet_string(
            OSSL_MAC_PARAM_CUSTOM, custom_copy, custom_len);
    }
    params[nparams] = OSSL_PARAM_construct_end();

    size_t written = 0u;
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    if (EVP_MAC_init(ctx, key ? key : &kEmpty, key_len, params) == 1 &&
        EVP_MAC_update(ctx, msg ? msg : &kEmpty, msg_len) == 1 &&
        EVP_MAC_final(ctx, out, &written, out_len) == 1 &&
        written == out_len) {
        rc = JAM_CRYPTO_OK;
    } else {
        OPENSSL_cleanse(out, out_len);
    }
    if (custom_len > 0u) OPENSSL_cleanse(custom_copy, custom_len);
    EVP_MAC_CTX_free(ctx);
    return rc;
}

/* ---- OKP-448 primitives (Ed448 / X448) ---- */

int32_t jam_crypto_okp448_generate(
    int is_x448,
    uint8_t *out_pub, size_t pub_cap,
    uint8_t *out_priv, size_t priv_cap)
{
    if (ensure_crypto_init() != 0) return JAM_CRYPTO_ERR_OPERATION;
    size_t need = is_x448 ? 56u : 57u;
    if (!out_pub || !out_priv) return JAM_CRYPTO_ERR_OPERATION;
    if (pub_cap < need || priv_cap < need) return JAM_CRYPTO_ERR_BUF_TOO_SMALL;
    int id = is_x448 ? EVP_PKEY_X448 : EVP_PKEY_ED448;
    EVP_PKEY_CTX *ctx = EVP_PKEY_CTX_new_id(id, NULL);
    EVP_PKEY *pkey = NULL;
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    size_t pub_len = need, priv_len = need;
    if (!ctx || EVP_PKEY_keygen_init(ctx) != 1 || EVP_PKEY_keygen(ctx, &pkey) != 1 || !pkey) {
        goto done;
    }
    if (EVP_PKEY_get_raw_public_key(pkey, out_pub, &pub_len) != 1 || pub_len != need ||
        EVP_PKEY_get_raw_private_key(pkey, out_priv, &priv_len) != 1 || priv_len != need) {
        OPENSSL_cleanse(out_pub, need);
        OPENSSL_cleanse(out_priv, need);
        goto done;
    }
    rc = JAM_CRYPTO_OK;

done:
    EVP_PKEY_free(pkey);
    EVP_PKEY_CTX_free(ctx);
    return rc;
}

int32_t jam_crypto_okp448_pub_from_priv(
    int is_x448,
    const uint8_t *priv, size_t priv_len,
    uint8_t *out_pub, size_t pub_cap)
{
    if (ensure_crypto_init() != 0) return JAM_CRYPTO_ERR_OPERATION;
    size_t need = is_x448 ? 56u : 57u;
    if (!priv || priv_len != need || !out_pub) return JAM_CRYPTO_ERR_OPERATION;
    if (pub_cap < need) return JAM_CRYPTO_ERR_BUF_TOO_SMALL;
    int id = is_x448 ? EVP_PKEY_X448 : EVP_PKEY_ED448;
    EVP_PKEY *pkey = EVP_PKEY_new_raw_private_key(id, NULL, priv, need);
    if (!pkey) return JAM_CRYPTO_ERR_DATA;
    size_t pub_len = need;
    int32_t rc = (EVP_PKEY_get_raw_public_key(pkey, out_pub, &pub_len) == 1 && pub_len == need)
        ? JAM_CRYPTO_OK
        : JAM_CRYPTO_ERR_OPERATION;
    if (rc != JAM_CRYPTO_OK) OPENSSL_cleanse(out_pub, need);
    EVP_PKEY_free(pkey);
    return rc;
}

int32_t jam_crypto_ed448_sign(
    const uint8_t priv[57],
    const uint8_t *ctx, size_t ctx_len,
    const uint8_t *msg, size_t msg_len,
    uint8_t out_sig[114])
{
    if (ensure_crypto_init() != 0) return JAM_CRYPTO_ERR_OPERATION;
    if (!priv || !out_sig || (!ctx && ctx_len > 0u) || (!msg && msg_len > 0u) || ctx_len > 255u) {
        return JAM_CRYPTO_ERR_OPERATION;
    }
    uint8_t ctx_copy[255];
    if (ctx_len > 0u) {
#if defined(OPENSSL_VERSION_NUMBER) && OPENSSL_VERSION_NUMBER >= 0x30200000L && defined(OSSL_SIGNATURE_PARAM_CONTEXT_STRING)
        memcpy(ctx_copy, ctx, ctx_len);
#else
        /* OpenSSL 3.0.x lacks OSSL_SIGNATURE_PARAM_CONTEXT_STRING; fail closed rather
         * than silently producing an un-contextualized signature. */
        return JAM_CRYPTO_ERR_NOT_SUPPORTED;
#endif
    }
    EVP_PKEY *pkey = EVP_PKEY_new_raw_private_key(EVP_PKEY_ED448, NULL, priv, 57u);
    if (!pkey) {
        if (ctx_len > 0u) OPENSSL_cleanse(ctx_copy, ctx_len);
        return JAM_CRYPTO_ERR_DATA;
    }
    EVP_MD_CTX *mctx = EVP_MD_CTX_new();
    int init_ok = 0;
    if (mctx) {
#if defined(OPENSSL_VERSION_NUMBER) && OPENSSL_VERSION_NUMBER >= 0x30200000L && defined(OSSL_SIGNATURE_PARAM_CONTEXT_STRING)
        if (ctx_len > 0u) {
            OSSL_PARAM params[3];
            params[0] = OSSL_PARAM_construct_utf8_string(OSSL_SIGNATURE_PARAM_INSTANCE, (char *)"Ed448", 0u);
            params[1] = OSSL_PARAM_construct_octet_string(OSSL_SIGNATURE_PARAM_CONTEXT_STRING, ctx_copy, ctx_len);
            params[2] = OSSL_PARAM_construct_end();
            init_ok = EVP_DigestSignInit_ex(mctx, NULL, NULL, NULL, NULL, pkey, params) == 1;
        } else
#endif
        {
            init_ok = EVP_DigestSignInit(mctx, NULL, NULL, NULL, pkey) == 1;
        }
    }
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    static const uint8_t kEmpty = 0u;
    size_t sig_len = 114u;
    if (init_ok && EVP_DigestSign(mctx, out_sig, &sig_len, msg ? msg : &kEmpty, msg_len) == 1 &&
        sig_len == 114u) {
        rc = JAM_CRYPTO_OK;
    } else {
        OPENSSL_cleanse(out_sig, 114u);
    }
    if (ctx_len > 0u) OPENSSL_cleanse(ctx_copy, ctx_len);
    EVP_MD_CTX_free(mctx);
    EVP_PKEY_free(pkey);
    return rc;
}

int32_t jam_crypto_ed448_verify(
    const uint8_t pub[57],
    const uint8_t *ctx, size_t ctx_len,
    const uint8_t *sig, size_t sig_len,
    const uint8_t *msg, size_t msg_len)
{
    if (ensure_crypto_init() != 0) return JAM_CRYPTO_ERR_OPERATION;
    if (!pub || (!ctx && ctx_len > 0u) || (!msg && msg_len > 0u) || ctx_len > 255u) {
        return JAM_CRYPTO_ERR_OPERATION;
    }
    if (!sig || sig_len != 114u) return 0;
    uint8_t ctx_copy[255];
    if (ctx_len > 0u) {
#if defined(OPENSSL_VERSION_NUMBER) && OPENSSL_VERSION_NUMBER >= 0x30200000L && defined(OSSL_SIGNATURE_PARAM_CONTEXT_STRING)
        memcpy(ctx_copy, ctx, ctx_len);
#else
        return JAM_CRYPTO_ERR_NOT_SUPPORTED;
#endif
    }
    EVP_PKEY *pkey = EVP_PKEY_new_raw_public_key(EVP_PKEY_ED448, NULL, pub, 57u);
    if (!pkey) {
        if (ctx_len > 0u) OPENSSL_cleanse(ctx_copy, ctx_len);
        return 0;
    }
    EVP_MD_CTX *mctx = EVP_MD_CTX_new();
    int init_ok = 0;
    if (mctx) {
#if defined(OPENSSL_VERSION_NUMBER) && OPENSSL_VERSION_NUMBER >= 0x30200000L && defined(OSSL_SIGNATURE_PARAM_CONTEXT_STRING)
        if (ctx_len > 0u) {
            OSSL_PARAM params[3];
            params[0] = OSSL_PARAM_construct_utf8_string(OSSL_SIGNATURE_PARAM_INSTANCE, (char *)"Ed448", 0u);
            params[1] = OSSL_PARAM_construct_octet_string(OSSL_SIGNATURE_PARAM_CONTEXT_STRING, ctx_copy, ctx_len);
            params[2] = OSSL_PARAM_construct_end();
            init_ok = EVP_DigestVerifyInit_ex(mctx, NULL, NULL, NULL, NULL, pkey, params) == 1;
        } else
#endif
        {
            init_ok = EVP_DigestVerifyInit(mctx, NULL, NULL, NULL, pkey) == 1;
        }
    }
    static const uint8_t kEmpty = 0u;
    int32_t rc = 0;
    if (init_ok && EVP_DigestVerify(mctx, sig, 114u, msg ? msg : &kEmpty, msg_len) == 1) {
        rc = 1;
    }
    if (ctx_len > 0u) OPENSSL_cleanse(ctx_copy, ctx_len);
    EVP_MD_CTX_free(mctx);
    EVP_PKEY_free(pkey);
    return rc;
}

int32_t jam_crypto_x448_derive(
    const uint8_t priv[56],
    const uint8_t pub[56],
    uint8_t out_secret[56])
{
    if (ensure_crypto_init() != 0) return JAM_CRYPTO_ERR_OPERATION;
    if (!priv || !pub || !out_secret) return JAM_CRYPTO_ERR_OPERATION;
    EVP_PKEY *priv_key = EVP_PKEY_new_raw_private_key(EVP_PKEY_X448, NULL, priv, 56u);
    EVP_PKEY *pub_key = EVP_PKEY_new_raw_public_key(EVP_PKEY_X448, NULL, pub, 56u);
    EVP_PKEY_CTX *ctx = NULL;
    uint8_t secret[56];
    size_t slen = sizeof(secret);
    int32_t rc = JAM_CRYPTO_ERR_OPERATION;
    if (!priv_key || !pub_key) goto done;
    ctx = EVP_PKEY_CTX_new_from_pkey(NULL, priv_key, NULL);
    if (!ctx || EVP_PKEY_derive_init(ctx) != 1 ||
        EVP_PKEY_derive_set_peer(ctx, pub_key) != 1 ||
        EVP_PKEY_derive(ctx, secret, &slen) != 1 || slen != 56u) {
        goto done;
    }
    /* RFC 7748 / WebCrypto: reject all-zero shared secrets in constant time. */
    uint8_t acc = 0u;
    for (size_t i = 0u; i < 56u; i++) {
        acc |= secret[i];
    }
    if (acc == 0u) goto done;
    memcpy(out_secret, secret, 56u);
    rc = JAM_CRYPTO_OK;

done:
    OPENSSL_cleanse(secret, sizeof(secret));
    EVP_PKEY_CTX_free(ctx);
    EVP_PKEY_free(priv_key);
    EVP_PKEY_free(pub_key);
    return rc;
}
