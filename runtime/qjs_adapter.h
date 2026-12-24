#ifndef JAM_QJS_ADAPTER_H
#define JAM_QJS_ADAPTER_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct JamQjsRuntime JamQjsRuntime;
typedef struct JamQjsContext JamQjsContext;

/* Lifecycle */
JamQjsRuntime *jam_qjs_runtime_new(uint64_t memory_limit_bytes);
void jam_qjs_runtime_free(JamQjsRuntime *rt);
JamQjsContext *jam_qjs_context_new(JamQjsRuntime *rt);
void jam_qjs_context_free(JamQjsContext *ctx);

/* Evaluation helpers (zero-leak: all intermediate JSValues freed before return) */
int32_t jam_qjs_eval_f64(
    JamQjsContext *ctx,
    const uint8_t *code,
    size_t code_len,
    double *out_value
);

int32_t jam_qjs_eval_utf8(
    JamQjsContext *ctx,
    const uint8_t *code,
    size_t code_len,
    uint8_t *out_buf,
    size_t out_cap,
    size_t *out_len
);

/* Telemetry & smoke verification */
uint64_t jam_qjs_memory_used(JamQjsRuntime *rt);
int32_t jam_qjs_smoke_eval_i64(const uint8_t *code, size_t code_len, int64_t *out_value);

#ifdef __cplusplus
}
#endif

#endif /* JAM_QJS_ADAPTER_H */
