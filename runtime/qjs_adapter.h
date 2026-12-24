#ifndef JAM_QJS_ADAPTER_H
#define JAM_QJS_ADAPTER_H

#include "aot_abi.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct JamQjsRuntime JamQjsRuntime;
typedef struct JamQjsContext JamQjsContext;

/* Lifecycle */
JamQjsRuntime *jam_qjs_runtime_new(uint64_t memory_limit_bytes);
void jam_qjs_set_memory_limit(JamQjsRuntime *rt, uint64_t memory_limit_bytes);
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

/* Milestone 2: Request-scoped deterministic JSValue handle tracking & AOT bridge */
void jam_qjs_set_active_req(JamQjsContext *ctx, JamRequestCtx *req);
void jam_qjs_release_request_handles(JamQjsContext *ctx);
void jam_qjs_release_stream_handles(JamQjsContext *ctx, uint32_t stream_id);
uint64_t jam_qjs_active_handle_count(const JamQjsContext *ctx);

/* Milestone 4A: Concurrent async Promise & timer scheduling inside a single JSContext */
#define JAM_FETCH_PENDING 1
uint64_t jam_qjs_next_timer_ns(const JamQjsContext *ctx);
int32_t jam_qjs_has_due_timer(const JamQjsContext *ctx, uint64_t now_ns, uint32_t *out_stream_id);
int32_t jam_qjs_run_next_due_timer(JamQjsContext *ctx, uint64_t now_ns, JamRequestCtx *owner_req);
int32_t jam_qjs_has_pending_jobs(const JamQjsContext *ctx);
int32_t jam_qjs_pump_pending_jobs(JamQjsContext *ctx, JamRequestCtx *req);
int32_t jam_qjs_poll_settled_fetch(JamQjsContext *ctx, uint32_t stream_id, JamRequestCtx *req);
void jam_qjs_cancel_stream(JamQjsContext *ctx, uint32_t stream_id);

int32_t jam_qjs_load_script(JamQjsContext *ctx, const char *code, size_t code_len, const char *filename);
int32_t jam_qjs_compile_bytecode(
    const uint8_t *code,
    size_t code_len,
    uint8_t *out_buf,
    size_t out_cap,
    size_t *out_len
);
int32_t jam_qjs_load_bytecode(JamQjsContext *ctx, const uint8_t *bc, size_t bc_len);
void jam_qjs_run_gc(JamQjsContext *ctx);
int32_t jam_qjs_register_thunk(JamQjsContext *ctx, const JamQjsThunkEntry *entry);

int32_t jam_qjs_bridge_guard_f64(JamRequestCtx *req, uint64_t jam_val, double *out_f64);
uint64_t jam_qjs_bridge_eval_val(JamRequestCtx *req, const uint8_t *code, uint64_t code_len);
uint64_t jam_qjs_bridge_add_vals(JamRequestCtx *req, uint64_t lhs, uint64_t rhs);
void jam_qjs_bridge_val_to_str(JamRequestCtx *req, uint64_t jam_val, const uint8_t **out_ptr, uint64_t *out_len);
uint64_t jam_qjs_bridge_box_f64(JamRequestCtx *req, double val);
uint64_t jam_qjs_bridge_box_str(JamRequestCtx *req, const uint8_t *ptr, uint64_t len);
int32_t jam_qjs_bridge_dispatch_fetch(JamRequestCtx *req);
void jam_qjs_format_merged_stack(JamRequestCtx *req, const char *js_exc_msg, const char *js_stack);

/* Telemetry & smoke checks */
uint64_t jam_qjs_memory_used(JamQjsRuntime *rt);
int32_t jam_qjs_smoke_eval_i64(const uint8_t *code, size_t code_len, int64_t *out_value);

/* Stateless test-only wrappers so handle stress tests & WPT fixture I/O live in Blood. */
JamRequestCtx *jam_qjs_test_req_new(JamArena *arena, JamQjsContext *ctx);
void jam_qjs_test_req_free(JamRequestCtx *req);
int32_t jam_qjs_test_req_val_to_str(
    JamRequestCtx *req,
    uint64_t val,
    uint8_t *out_buf,
    size_t out_cap,
    size_t *out_len
);
int32_t jam_qjs_test_req_exc_utf8(
    const JamRequestCtx *req,
    uint8_t *out_buf,
    size_t out_cap,
    size_t *out_len
);

typedef int32_t (*JamWptReadCb)(
    const uint8_t *path,
    size_t path_len,
    uint8_t *out_buf,
    size_t out_cap,
    uint64_t *out_len,
    size_t out_len_count
);
int32_t jam_qjs_install_wpt_read_cb(JamQjsContext *ctx, JamWptReadCb cb);

#ifdef __cplusplus
}
#endif

#endif /* JAM_QJS_ADAPTER_H */