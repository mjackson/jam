#ifndef JAM_CRYPTO_SHIM_H
#define JAM_CRYPTO_SHIM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* WebCrypto status codes (matches packages/web/src/web_crypto.blood). */
#define JAM_CRYPTO_OK                 0
#define JAM_CRYPTO_ERR_BUF_TOO_SMALL (-2)
#define JAM_CRYPTO_ERR_TYPE          (-3)
#define JAM_CRYPTO_ERR_NOT_SUPPORTED (-4)
#define JAM_CRYPTO_ERR_DATA          (-5)
#define JAM_CRYPTO_ERR_INVALID_ACCESS (-6)
#define JAM_CRYPTO_ERR_OPERATION     (-7)
#define JAM_CRYPTO_ERR_SYNTAX        (-8)
#define JAM_CRYPTO_ERR_QUOTA         (-9)
#define JAM_CRYPTO_ERR_TYPE_MISMATCH (-10)

/* Hash / curve / JWK constants (matches packages/web/src/web_crypto.blood). */
#define JAM_CRYPTO_SHA1     1u
#define JAM_CRYPTO_SHA256   2u
#define JAM_CRYPTO_SHA384   3u
#define JAM_CRYPTO_SHA512   4u
#define JAM_CRYPTO_SHA3_256 5u
#define JAM_CRYPTO_SHA3_384 6u
#define JAM_CRYPTO_SHA3_512 7u
#define JAM_CRYPTO_SHAKE128 8u
#define JAM_CRYPTO_SHAKE256 9u

#define JAM_CRYPTO_CRV_P256 1u
#define JAM_CRYPTO_CRV_P384 2u
#define JAM_CRYPTO_CRV_P521 3u

#define JAM_CRYPTO_JWK_F_N    20u
#define JAM_CRYPTO_JWK_F_E    21u
#define JAM_CRYPTO_JWK_F_D    22u
#define JAM_CRYPTO_JWK_F_P    23u
#define JAM_CRYPTO_JWK_F_Q    24u
#define JAM_CRYPTO_JWK_F_DP   25u
#define JAM_CRYPTO_JWK_F_DQ   26u
#define JAM_CRYPTO_JWK_F_QI   27u
#define JAM_CRYPTO_JWK_F_X    30u
#define JAM_CRYPTO_JWK_F_Y    31u
#define JAM_CRYPTO_JWK_F_EC_D 32u

/* Initializes OpenSSL 3 without loading external config files (seccomp-safe). */
int jam_crypto_init(void);

/* Symmetric AES primitives (100% stateless). */
int32_t jam_crypto_aes_gcm_encrypt(
    const uint8_t *key, size_t key_len,
    const uint8_t *iv, size_t iv_len,
    const uint8_t *aad, size_t aad_len,
    uint32_t tag_bits,
    const uint8_t *in, size_t in_len,
    uint8_t *out, size_t out_cap, size_t *out_len);

int32_t jam_crypto_aes_gcm_decrypt(
    const uint8_t *key, size_t key_len,
    const uint8_t *iv, size_t iv_len,
    const uint8_t *aad, size_t aad_len,
    uint32_t tag_bits,
    const uint8_t *in, size_t in_len,
    uint8_t *out, size_t out_cap, size_t *out_len);

int32_t jam_crypto_aes_cbc_encrypt(
    const uint8_t *key, size_t key_len,
    const uint8_t *iv, size_t iv_len,
    const uint8_t *in, size_t in_len,
    uint8_t *out, size_t out_cap, size_t *out_len);

int32_t jam_crypto_aes_cbc_decrypt(
    const uint8_t *key, size_t key_len,
    const uint8_t *iv, size_t iv_len,
    const uint8_t *in, size_t in_len,
    uint8_t *out, size_t out_cap, size_t *out_len);

int32_t jam_crypto_aes_ctr_crypt(
    const uint8_t *key, size_t key_len,
    const uint8_t *counter, size_t counter_len,
    uint32_t ctr_bits,
    const uint8_t *in, size_t in_len,
    uint8_t *out, size_t out_cap, size_t *out_len);

int32_t jam_crypto_aes_kw_wrap(
    const uint8_t *key, size_t key_len,
    const uint8_t *in, size_t in_len,
    uint8_t *out, size_t out_cap, size_t *out_len);

int32_t jam_crypto_aes_kw_unwrap(
    const uint8_t *key, size_t key_len,
    const uint8_t *in, size_t in_len,
    uint8_t *out, size_t out_cap, size_t *out_len);

/* RSA primitives (SPKI/PKCS#8 DER + JWK field-list exchange). */
int32_t jam_crypto_rsa_generate(
    uint32_t mod_bits,
    const uint8_t *pub_exp, size_t pub_exp_len,
    uint8_t *out_spki, size_t spki_cap, size_t *out_spki_len,
    uint8_t *out_pkcs8, size_t pkcs8_cap, size_t *out_pkcs8_len);

int32_t jam_crypto_rsa_sign(
    int is_pss, uint32_t hash_id, uint32_t salt_len,
    const uint8_t *pkcs8, size_t pkcs8_len,
    const uint8_t *msg, size_t msg_len,
    uint8_t *out_sig, size_t sig_cap, size_t *out_sig_len);

int32_t jam_crypto_rsa_verify(
    int is_pss, uint32_t hash_id, uint32_t salt_len,
    const uint8_t *spki, size_t spki_len,
    const uint8_t *sig, size_t sig_len,
    const uint8_t *msg, size_t msg_len);

int32_t jam_crypto_rsa_oaep_encrypt(
    uint32_t hash_id,
    const uint8_t *label, size_t label_len,
    const uint8_t *spki, size_t spki_len,
    const uint8_t *plain, size_t plain_len,
    uint8_t *out, size_t out_cap, size_t *out_len);

int32_t jam_crypto_rsa_oaep_decrypt(
    uint32_t hash_id,
    const uint8_t *label, size_t label_len,
    const uint8_t *pkcs8, size_t pkcs8_len,
    const uint8_t *ct, size_t ct_len,
    uint8_t *out, size_t out_cap, size_t *out_len);

int32_t jam_crypto_rsa_spki_info(
    const uint8_t *spki, size_t spki_len,
    uint32_t *out_mod_bits,
    uint8_t *out_e, size_t e_cap, size_t *out_e_len);

int32_t jam_crypto_rsa_pkcs8_to_spki(
    const uint8_t *pkcs8, size_t pkcs8_len,
    uint8_t *out_spki, size_t spki_cap, size_t *out_spki_len,
    uint32_t *out_mod_bits,
    uint8_t *out_e, size_t e_cap, size_t *out_e_len);

int32_t jam_crypto_rsa_export_jwk_fields(
    const uint8_t *der, size_t der_len, int is_priv,
    uint8_t *out_fields, size_t out_cap, size_t *out_len, uint32_t *out_count);

int32_t jam_crypto_rsa_import_jwk_fields(
    const uint8_t *fields, size_t fields_len, uint32_t field_count, int is_priv,
    uint8_t *out_der, size_t out_cap, size_t *out_der_len,
    uint32_t *out_mod_bits, uint8_t *out_e, size_t e_cap, size_t *out_e_len);

/* EC primitives (P-256 / P-384 / P-521; IEEE P1363 signatures; raw uncompressed SEC1 points). */
int32_t jam_crypto_ec_generate(
    uint32_t crv_id,
    uint8_t *out_spki, size_t spki_cap, size_t *out_spki_len,
    uint8_t *out_pkcs8, size_t pkcs8_cap, size_t *out_pkcs8_len);

int32_t jam_crypto_ec_sign(
    uint32_t crv_id, uint32_t hash_id,
    const uint8_t *pkcs8, size_t pkcs8_len,
    const uint8_t *msg, size_t msg_len,
    uint8_t *out_sig, size_t sig_cap, size_t *out_sig_len);

int32_t jam_crypto_ec_verify(
    uint32_t crv_id, uint32_t hash_id,
    const uint8_t *spki, size_t spki_len,
    const uint8_t *sig, size_t sig_len,
    const uint8_t *msg, size_t msg_len);

int32_t jam_crypto_ec_derive_bits(
    uint32_t crv_id,
    const uint8_t *priv_pkcs8, size_t priv_len,
    const uint8_t *pub_spki, size_t pub_len,
    uint8_t *out, size_t out_cap, size_t *out_len);

int32_t jam_crypto_ec_import_raw(
    uint32_t crv_id,
    const uint8_t *raw, size_t raw_len,
    uint8_t *out_spki, size_t spki_cap, size_t *out_spki_len);

int32_t jam_crypto_ec_export_raw(
    uint32_t crv_id,
    const uint8_t *spki, size_t spki_len,
    uint8_t *out_raw, size_t raw_cap, size_t *out_raw_len);

int32_t jam_crypto_ec_spki_validate(uint32_t crv_id, const uint8_t *spki, size_t spki_len);

int32_t jam_crypto_ec_pkcs8_to_spki(
    uint32_t crv_id,
    const uint8_t *pkcs8, size_t pkcs8_len,
    uint8_t *out_spki, size_t spki_cap, size_t *out_spki_len);

int32_t jam_crypto_ec_export_jwk_fields(
    uint32_t crv_id,
    const uint8_t *der, size_t der_len, int is_priv,
    uint8_t *out_fields, size_t out_cap, size_t *out_len, uint32_t *out_count);

int32_t jam_crypto_ec_import_jwk_fields(
    uint32_t crv_id,
    const uint8_t *fields, size_t fields_len, uint32_t field_count, int is_priv,
    uint8_t *out_der, size_t out_cap, size_t *out_der_len);

/* OKP primitives (Ed25519 / X25519; raw 32-byte keys, 64-byte Ed25519 signatures). */
int32_t jam_crypto_okp_generate(int is_x25519, uint8_t out_pub[32], uint8_t out_priv[32]);
int32_t jam_crypto_okp_pub_from_priv(int is_x25519, const uint8_t priv[32], uint8_t out_pub[32]);
int32_t jam_crypto_ed25519_sign(
    const uint8_t priv[32],
    const uint8_t *msg, size_t msg_len,
    uint8_t out_sig[64]);
int32_t jam_crypto_ed25519_verify(
    const uint8_t pub[32],
    const uint8_t *sig, size_t sig_len,
    const uint8_t *msg, size_t msg_len);
int32_t jam_crypto_x25519_derive(
    const uint8_t priv[32],
    const uint8_t pub[32],
    uint8_t out_secret[32]);

/* Secret buffer wipe wrapper for WebCrypto key material cleanup. */
void jam_crypto_cleanse(void *ptr, size_t len);

/* Fast OpenSSL 3 PBKDF2-HMAC (for high-iteration WPT/production workloads). */
int32_t jam_crypto_pbkdf2_derive(
    uint32_t hash_id,
    const uint8_t *password, size_t password_len,
    const uint8_t *salt, size_t salt_len,
    uint32_t iterations,
    uint8_t *out, size_t out_len);

/* ChaCha20-Poly1305 AEAD (RFC 8439: 32-byte key, 12-byte nonce, 16-byte tag). */
int32_t jam_crypto_chacha20_poly1305_encrypt(
    const uint8_t *key, size_t key_len,
    const uint8_t *nonce, size_t nonce_len,
    const uint8_t *aad, size_t aad_len,
    const uint8_t *in, size_t in_len,
    uint8_t *out, size_t out_cap, size_t *out_len);

int32_t jam_crypto_chacha20_poly1305_decrypt(
    const uint8_t *key, size_t key_len,
    const uint8_t *nonce, size_t nonce_len,
    const uint8_t *aad, size_t aad_len,
    const uint8_t *in, size_t in_len,
    uint8_t *out, size_t out_cap, size_t *out_len);

/* SHA-3 digests (JAM_CRYPTO_SHA3_256 / 384 / 512) and SHAKE XOF (128 / 256). */
int32_t jam_crypto_sha3_digest(
    uint32_t hash_id,
    const uint8_t *data, size_t data_len,
    uint8_t *out, size_t out_cap, size_t *out_len);

int32_t jam_crypto_shake_xof(
    uint32_t xof_id,
    const uint8_t *data, size_t data_len,
    uint8_t *out, size_t out_len);

/* KMAC128 / KMAC256 (NIST SP 800-185 via OpenSSL 3 EVP_MAC). */
int32_t jam_crypto_kmac(
    int is_kmac256,
    const uint8_t *key, size_t key_len,
    const uint8_t *custom, size_t custom_len,
    const uint8_t *msg, size_t msg_len,
    uint8_t *out, size_t out_len);

/* OKP-448 primitives (Ed448 / X448; 57-byte Ed448 keys / 114-byte sigs, 56-byte X448 keys). */
int32_t jam_crypto_okp448_generate(
    int is_x448,
    uint8_t *out_pub, size_t pub_cap,
    uint8_t *out_priv, size_t priv_cap);

int32_t jam_crypto_okp448_pub_from_priv(
    int is_x448,
    const uint8_t *priv, size_t priv_len,
    uint8_t *out_pub, size_t pub_cap);

int32_t jam_crypto_ed448_sign(
    const uint8_t priv[57],
    const uint8_t *ctx, size_t ctx_len,
    const uint8_t *msg, size_t msg_len,
    uint8_t out_sig[114]);

int32_t jam_crypto_ed448_verify(
    const uint8_t pub[57],
    const uint8_t *ctx, size_t ctx_len,
    const uint8_t *sig, size_t sig_len,
    const uint8_t *msg, size_t msg_len);

int32_t jam_crypto_x448_derive(
    const uint8_t priv[56],
    const uint8_t pub[56],
    uint8_t out_secret[56]);

#ifdef __cplusplus
}
#endif

#endif /* JAM_CRYPTO_SHIM_H */
