#ifndef JAM_WEB_OPS_H
#define JAM_WEB_OPS_H

#include "quickjs.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Install precompiled Web globals (`packages/web/builtins/manifest.json`)
 * wired to a private non-global `ops` object backed by pure-Blood `@c_fn` entrypoints. */
int jam_qjs_install_web_globals(JSContext *ctx);
JSValue jam_web_ops_new_object(JSContext *ctx);

/* Reset post-fork per-worker PRNG seed and performance clock origin. */
void jam_web_ops_post_fork_reset(void);

/* Internal helpers implemented in `qjs_adapter.c` and called by `web_ops.c`. */
int32_t jam_qjs_arm_timer(
    JSContext *js_ctx,
    JSValueConst fn_or_code,
    int is_code_str,
    int is_interval,
    uint32_t delay_ms,
    int targc,
    JSValueConst *targv,
    uint32_t *out_id
);
int32_t jam_qjs_queue_task(JSContext *js_ctx, JSValueConst fn);
void jam_qjs_clear_timer(JSContext *js_ctx, uint32_t tid);
int32_t jam_qjs_set_promise_rejection_hook(JSContext *js_ctx, JSValueConst fn);
int32_t jam_qjs_set_microtask_checkpoint_hook(JSContext *js_ctx, JSValueConst fn);
int32_t jam_qjs_set_error_report_hook(JSContext *js_ctx, JSValueConst fn);
void jam_qjs_push_log(JSContext *js_ctx, uint8_t level, const uint8_t *msg, size_t msg_len);
uint32_t jam_qjs_push_fetch_cmd(
    JSContext *js_ctx,
    uint16_t kind,
    uint32_t subfetch_id,
    uint32_t aux,
    const uint8_t *data,
    size_t data_len
);
int32_t jam_qjs_set_fetch_deliver(JSContext *js_ctx, JSValueConst fn);
uint32_t jam_qjs_push_ws_cmd(
    JSContext *js_ctx,
    uint16_t kind,
    uint32_t ws_id,
    uint32_t aux,
    const uint8_t *data,
    size_t data_len
);
int32_t jam_qjs_set_ws_deliver(JSContext *js_ctx, JSValueConst fn);
uint32_t jam_qjs_push_cache_cmd(
    JSContext *js_ctx,
    uint32_t op,
    const uint8_t *data,
    size_t data_len
);
int32_t jam_qjs_set_cache_deliver(JSContext *js_ctx, JSValueConst fn);
int32_t jam_qjs_push_wait_until(JSContext *js_ctx, int is_reg, uint32_t token);

/* Precompiled Web global bytecode bundle (`packages/web/src/web_builtins_gen.blood`). */
uint32_t jam_web_global_count(void);
uint64_t jam_web_globals_uncompressed_size(void);
int32_t jam_web_globals_bundle(
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);

/* Core Blood Web `@c_fn("jam_web_*")` entrypoints (`packages/web/src/web_cabi.blood`). */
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
    uint8_t *dst, size_t dst_len,
    uint32_t *out_counts, size_t out_counts_cap);
int32_t jam_web_text_decoder_init(
    const uint8_t *label, size_t label_len,
    uint32_t fatal, uint32_t ignore_bom,
    uint8_t *out_state, size_t out_state_cap,
    uint8_t *out_name, size_t out_name_cap,
    uint64_t *out_name_len, size_t out_name_len_cap);
int32_t jam_web_text_decode(
    uint8_t *state_buf, size_t state_buf_len,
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
uint32_t jam_web_dom_exception_code(const uint8_t *name, size_t name_len);
int32_t jam_web_crypto_random_uuid(
    const uint8_t *rand16, size_t rand16_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_rt_crypto_dispatch(
    uint32_t op,
    const uint8_t *req, size_t req_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_compress_dispatch(
    uint32_t op,
    const uint8_t *req, size_t req_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_tz_dispatch(
    uint32_t op,
    const uint8_t *req, size_t req_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_temporal_dispatch(
    uint32_t op,
    const uint8_t *req, size_t req_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_intl_dispatch(
    uint32_t op,
    const uint8_t *req, size_t req_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_sse_dispatch(
    uint32_t op,
    const uint8_t *state_in, size_t state_in_len,
    const uint8_t *chunk, size_t chunk_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);

/* Blood AOT helper `@c_fn("jam_web_aot_*")` entrypoints (`packages/web/src/web_aot_ops.blood`). */
double jam_web_aot_str_to_f64(const uint8_t *input, size_t input_len);
int32_t jam_web_aot_json_escape(
    const uint8_t *input, size_t input_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int64_t jam_web_aot_str_index_of(
    const uint8_t *hay, size_t hay_len,
    const uint8_t *needle, size_t needle_len);
int32_t jam_web_aot_str_match(
    uint32_t op,
    const uint8_t *hay, size_t hay_len,
    const uint8_t *needle, size_t needle_len);
int32_t jam_web_aot_str_slice_bounds(
    uint64_t len,
    int64_t start,
    int64_t end,
    int32_t has_end,
    uint64_t *out_bounds, size_t out_bounds_cap);
int32_t jam_web_aot_str_transform(
    uint32_t op,
    const uint8_t *input, size_t input_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_aot_url_extract_path_search(
    const uint8_t *input, size_t input_len,
    uint32_t has_base,
    const uint8_t *base, size_t base_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_aot_urlsp_get(
    const uint8_t *search, size_t search_len,
    const uint8_t *key, size_t key_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_aot_btoa_utf8(
    const uint8_t *input, size_t input_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);
int32_t jam_web_aot_atob_utf8(
    const uint8_t *input, size_t input_len,
    uint8_t *out, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap);

#ifdef __cplusplus
}
#endif

#endif /* JAM_WEB_OPS_H */
