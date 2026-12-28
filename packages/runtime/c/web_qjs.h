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
} JamWebClasses;

int jam_web_init_runtime(JSRuntime *rt, JamWebClasses *out_cls);
int jam_qjs_install_web_globals(JSContext *ctx);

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
uint32_t jam_web_dom_exception_code(const uint8_t *name, size_t name_len);

#ifdef __cplusplus
}
#endif

#endif /* JAM_WEB_QJS_H */
