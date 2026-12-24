#ifndef JAM_WEB_BRIDGE_H
#define JAM_WEB_BRIDGE_H

#include "aot_abi.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Status codes returned by the native Blood Web Standards dispatcher. */
#define JAM_WEB_OK                  0
#define JAM_WEB_ERR_UNREGISTERED   (-1)
#define JAM_WEB_ERR_BUF_TOO_SMALL  (-2)
#define JAM_WEB_ERR_TYPE_ERROR     (-3)
#define JAM_WEB_ERR_RANGE_ERROR    (-4)
#define JAM_WEB_ERR_INVALID_CHAR   (-5)
#define JAM_WEB_ERR_SYNTAX_ERROR   (-6)
#define JAM_WEB_ERR_NOT_SUPPORTED  (-7)
#define JAM_WEB_ERR_OPERATION      (-8)
#define JAM_WEB_ERR_DATA_ERROR     (-9)

/* Native Blood Web Standards opcodes (4B: 1..39, 4C: 40..69, 4D: 70..99, 4E: 100..129, 4F: 130..159). */
enum JamWebOp {
    /* Milestone 4B: URL, Encoding, atob/btoa, JSON, Buffer */
    JAM_WEB_OP_URL_PARSE         = 1,
    JAM_WEB_OP_URL_SET           = 2,
    JAM_WEB_OP_URL_CAN_PARSE     = 3,
    JAM_WEB_OP_URLSP_PARSE       = 4,
    JAM_WEB_OP_URLSP_SERIALIZE   = 5,
    JAM_WEB_OP_URLSP_SORT        = 6,

    JAM_WEB_OP_TEXT_ENCODE       = 10,
    JAM_WEB_OP_TEXT_ENCODE_INTO  = 11,
    JAM_WEB_OP_TEXT_DECODER_INIT = 12,
    JAM_WEB_OP_TEXT_DECODE       = 13,
    JAM_WEB_OP_BTOA              = 14,
    JAM_WEB_OP_ATOB              = 15,

    JAM_WEB_OP_JSON_CANONICALIZE = 20,
    JAM_WEB_OP_BUF_ENCODE        = 21,
    JAM_WEB_OP_BUF_DECODE        = 22,
};

/* URL setter field IDs for JAM_WEB_OP_URL_SET. */
enum JamUrlField {
    JAM_URL_FIELD_HREF     = 0,
    JAM_URL_FIELD_PROTOCOL = 1,
    JAM_URL_FIELD_USERNAME = 2,
    JAM_URL_FIELD_PASSWORD = 3,
    JAM_URL_FIELD_HOST     = 4,
    JAM_URL_FIELD_HOSTNAME = 5,
    JAM_URL_FIELD_PORT     = 6,
    JAM_URL_FIELD_PATHNAME = 7,
    JAM_URL_FIELD_SEARCH   = 8,
    JAM_URL_FIELD_HASH     = 9,
};

/* Buffer encoding IDs for JAM_WEB_OP_BUF_ENCODE / JAM_WEB_OP_BUF_DECODE. */
enum JamBufEncoding {
    JAM_BUF_ENC_UTF8         = 0,
    JAM_BUF_ENC_HEX          = 1,
    JAM_BUF_ENC_BASE64       = 2,
    JAM_BUF_ENC_BASE64URL    = 3,
    JAM_BUF_ENC_LATIN1       = 4,
    JAM_BUF_ENC_ASCII        = 5,
    JAM_BUF_ENC_LATIN1_UTF16 = 6,
};

typedef int32_t (*JamWebDispatchFn)(
    uint32_t op,
    const uint8_t *in_ptr,
    size_t in_len,
    uint8_t *out_ptr,
    size_t out_cap,
    uint64_t *out_len_ptr,
    size_t out_len_count
);

/* Called once at startup by Blood (CoW-safe before zygote fork). */
void jam_web_register_dispatch(JamWebDispatchFn fn);
int32_t jam_web_is_registered(void);

/* Low-level call into native Blood dispatcher. */
int32_t jam_web_call(
    uint32_t op,
    const uint8_t *in_ptr,
    size_t in_len,
    uint8_t *out_ptr,
    size_t out_cap,
    size_t *out_len
);

/* Auto-growing malloc wrapper (caller must free(*out_ptr)). */
int32_t jam_web_call_alloc(
    uint32_t op,
    const uint8_t *in_ptr,
    size_t in_len,
    uint8_t **out_ptr,
    size_t *out_len
);

/* Tier-2 arena-backed wrapper (zero manual frees, used by JamHostApi pure-AOT workers). */
int32_t jam_web_call_arena(
    JamArena *arena,
    uint32_t op,
    const uint8_t *in_ptr,
    size_t in_len,
    const uint8_t **out_ptr,
    uint64_t *out_len
);

#ifdef __cplusplus
}
#endif

#endif /* JAM_WEB_BRIDGE_H */
