#ifndef JAM_WEB_QJS_H
#define JAM_WEB_QJS_H

#include "quickjs.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct JamWebClasses {
    JSClassID cache;
    JSClassID dom_exception;
    JSClassID text_encoder;
    JSClassID text_decoder;
    JSClassID url;
    JSClassID url_search_params;
    JSClassID form_data;
    JSClassID pair_iter;
    JSClassID response;
    JSClassID event;
    JSClassID event_target;
    JSClassID abort_controller;
    JSClassID abort_signal;
    JSClassID performance;
    JSClassID event_emitter;
    JSClassID crypto;
    JSClassID subtle_crypto;
    JSClassID crypto_key;
    JSClassID readable_stream;
    JSClassID rs_default_reader;
    JSClassID rs_byob_reader;
    JSClassID rs_default_controller;
    JSClassID rs_byte_controller;
    JSClassID rs_byob_request;
    JSClassID rs_async_iter;
    JSClassID rs_tee_state;
    JSClassID rs_pipe_state;
    JSClassID writable_stream;
    JSClassID ws_default_writer;
    JSClassID ws_default_controller;
    JSClassID transform_stream;
    JSClassID ts_default_controller;
    JSClassID byte_length_qs;
    JSClassID count_qs;
    JSClassID text_encoder_stream;
    JSClassID text_decoder_stream;
} JamWebClasses;

int jam_web_init_runtime(JSRuntime *rt, JamWebClasses *out_cls);
int jam_qjs_install_web_globals(JSContext *ctx);

/* Shared helpers exported by web_qjs.c for web_crypto_qjs.c. */
JSValue jam_web_make_dom_exception(JSContext *ctx, const char *msg, const char *name);
JSValue jam_web_throw_dom_exception(JSContext *ctx, const char *msg, const char *name);
JSValue jam_web_throw_quota_exceeded_error(JSContext *ctx, const char *msg);
int jam_web_extract_buf(JSContext *ctx, JSValueConst x, int mode, uint8_t **ptr, size_t *len);
int jam_web_extract_unshared_buf(JSContext *ctx, JSValueConst x, uint8_t **ptr, size_t *len);
void *jam_web_get_crypto_store(JSContext *ctx);
JSValue jam_web_sym_tag(JSContext *ctx);
JSValue jam_web_u8_ctor(JSContext *ctx);

/* Direct Blood `@c_fn("jam_web_*")` C-ABI entrypoints (`packages/web/src/web_cabi.blood`). */
int32_t jam_web_url_parse(
    const uint8_t *input, size_t input_len,
    uint32_t has_base,
    const uint8_t *base, size_t base_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_url_can_parse(
    const uint8_t *input, size_t input_len,
    uint32_t has_base,
    const uint8_t *base, size_t base_len);
int32_t jam_web_url_set(
    uint32_t field_id,
    const uint8_t *href, size_t href_len,
    const uint8_t *val, size_t val_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_urlsp_parse(
    const uint8_t *input, size_t input_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_urlsp_serialize(
    const uint8_t *packed, size_t packed_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_urlsp_sort(
    const uint8_t *packed, size_t packed_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_text_encode_utf16(
    const uint8_t *utf16le, size_t utf16le_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_text_encode_into_utf16(
    const uint8_t *utf16le, size_t utf16le_len,
    uint8_t *dst, size_t dst_cap,
    uint32_t *out_counts, size_t out_counts_cap);
int32_t jam_web_text_decoder_init(
    const uint8_t *label, size_t label_len,
    uint32_t fatal, uint32_t ignore_bom,
    uint8_t *out_state, size_t out_state_cap,
    uint8_t *out_name, size_t out_name_cap,
    uint64_t *out_name_len, size_t out_name_len_cap);
int32_t jam_web_text_decode(
    uint8_t *state_buf, size_t state_buf_cap,
    const uint8_t *input, size_t input_len,
    uint32_t stream,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_btoa_utf16(
    const uint8_t *utf16le, size_t utf16le_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_atob_utf16(
    const uint8_t *utf16le, size_t utf16le_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_buf_resolve_encoding(const uint8_t *label, size_t label_len);
int32_t jam_web_buf_encode(
    uint32_t enc_id,
    const uint8_t *raw, size_t raw_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_buf_decode(
    uint32_t enc_id,
    const uint8_t *input, size_t input_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_buf_is_utf8(const uint8_t *raw, size_t raw_len);
int32_t jam_web_buf_is_ascii(const uint8_t *raw, size_t raw_len);
int32_t jam_web_buf_is_latin1_utf16(const uint8_t *utf16le, size_t utf16le_len);
uint32_t jam_web_dom_exception_code(const uint8_t *name, size_t name_len);

/* Direct Blood `@c_fn("jam_web_crypto_*")` C-ABI entrypoints (`packages/web/src/web_cabi.blood`). */
int32_t jam_web_crypto_random_uuid(
    const uint8_t *rand16, size_t rand16_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
uint32_t jam_web_crypto_normalize_alg(const uint8_t *name, size_t name_len);
uint32_t jam_web_crypto_normalize_hash(const uint8_t *name, size_t name_len);
uint32_t jam_web_crypto_normalize_curve(const uint8_t *name, size_t name_len);
uint32_t jam_web_crypto_normalize_okp_curve(const uint8_t *name, size_t name_len);
uint32_t jam_web_crypto_parse_usage(const uint8_t *name, size_t name_len);
int32_t jam_web_crypto_validate_usages(
    uint32_t alg_id, uint32_t key_type, uint32_t usages, uint32_t allow_empty);
int32_t jam_web_crypto_digest(
    uint32_t hash_id,
    const uint8_t *data, size_t data_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_crypto_hmac_sign(
    uint32_t hash_id,
    const uint8_t *key, size_t key_len,
    const uint8_t *data, size_t data_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_crypto_hmac_verify(
    uint32_t hash_id,
    const uint8_t *key, size_t key_len,
    const uint8_t *sig, size_t sig_len,
    const uint8_t *data, size_t data_len);
int32_t jam_web_crypto_hkdf_derive(
    uint32_t hash_id,
    const uint8_t *ikm, size_t ikm_len,
    const uint8_t *salt, size_t salt_len,
    const uint8_t *info, size_t info_len,
    uint64_t out_bytes_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_crypto_pbkdf2_derive(
    uint32_t hash_id,
    const uint8_t *password, size_t password_len,
    const uint8_t *salt, size_t salt_len,
    uint32_t iterations,
    uint64_t out_bytes_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_crypto_jwk_parse(
    const uint8_t *json_bytes, size_t json_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_crypto_jwk_format(
    const uint8_t *packed, size_t packed_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_crypto_okp_parse_spki(
    uint32_t alg_id,
    const uint8_t *spki, size_t spki_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_crypto_okp_encode_spki(
    uint32_t alg_id,
    const uint8_t *pub_key, size_t pub_key_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_crypto_okp_parse_pkcs8(
    uint32_t alg_id,
    const uint8_t *pkcs8, size_t pkcs8_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_crypto_okp_encode_pkcs8(
    uint32_t alg_id,
    const uint8_t *priv_key, size_t priv_key_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);

/* Direct Blood `@c_fn("jam_web_clone_*")` C-ABI entrypoints (`packages/web/src/web_cabi.blood`). */
uint32_t jam_web_clone_normalize_error_name(const uint8_t *name, size_t name_len);
int32_t jam_web_clone_has_duplicate_ids(const uint64_t *ids, size_t ids_len);

/* Direct Blood `@c_fn("jam_web_util_*")` C-ABI entrypoints (`packages/web/src/web_cabi.blood`). */
int32_t jam_web_util_strip_vt(
    const uint8_t *input, size_t input_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);

/* Direct Blood `@c_fn` entrypoints for WHATWG Streams & TextEncoderStream. */
int32_t jam_web_text_encoder_stream_transform(
    uint16_t *pending_high, size_t pending_high_cap,
    const uint8_t *utf16le, size_t utf16le_len,
    uint32_t flush,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_stream_validate_hwm(double hwm);
int32_t jam_web_stream_validate_chunk_size(double size);
int32_t jam_web_rs_sm_step(uint64_t *bits, size_t bits_cap, uint32_t op, uint32_t flags);
int32_t jam_web_ws_sm_step(uint64_t *bits, size_t bits_cap, uint32_t op, uint32_t flags);
int32_t jam_web_pipe_sm_step(uint64_t *bits, size_t bits_cap, uint32_t op, uint32_t flags);

/* ReadableStream bridge exported to `qjs_adapter.c` & `web_qjs.c`. */
int jam_web_is_readable_stream(JSContext *ctx, JSValueConst val);
JSValue jam_web_rs_make_pull_fn(JSContext *ctx, JSValueConst rs_val);
void jam_web_rs_bridge_release(JSContext *ctx, JSValueConst rs_val);
JSValue jam_web_rs_create_host_source(
    JSContext *ctx, JSValueConst pull_fn, JSValueConst cancel_fn, double hwm);
JSValue jam_web_rs_create_from_bytes(
    JSContext *ctx, const uint8_t *data, size_t len);
int jam_web_rs_is_disturbed(JSContext *ctx, JSValueConst rs_val);
JSValue jam_web_rs_get_controller(JSContext *ctx, JSValueConst rs_val);
int jam_web_rs_ctrl_enqueue_bytes(
    JSContext *ctx, JSValueConst ctrl_obj, const uint8_t *data, size_t len);
void jam_web_rs_ctrl_close(JSContext *ctx, JSValueConst ctrl_obj);
void jam_web_rs_ctrl_error(JSContext *ctx, JSValueConst ctrl_obj, const char *msg);
JSValue jam_web_get_req_proto(JSContext *ctx);

#ifdef __cplusplus
}
#endif

#endif /* JAM_WEB_QJS_H */
