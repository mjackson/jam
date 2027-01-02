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
void jam_qjs_snapshot_baseline(JamQjsRuntime *rt);
void jam_qjs_immortalize_prefork(JamQjsRuntime *rt);
void jam_qjs_runtime_free(JamQjsRuntime *rt);
JamQjsContext *jam_qjs_context_new(JamQjsRuntime *rt);
JamQjsContext *jam_qjs_context_new_bare(JamQjsRuntime *rt);
JamQjsContext *jam_qjs_context_new_unfrozen_for_wpt(JamQjsRuntime *rt);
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

/* Request-scoped deterministic JSValue handle tracking & AOT bridge */
void jam_qjs_set_active_req(JamQjsContext *ctx, JamRequestCtx *req);
void jam_qjs_release_request_handles(JamQjsContext *ctx);
int32_t jam_qjs_snapshot_post_init(JamQjsContext *ctx);
void jam_qjs_restore_post_init(JamQjsContext *ctx);
void jam_qjs_detach_awaits(JamQjsContext *ctx);
uint64_t jam_qjs_active_handle_count(const JamQjsContext *ctx);
size_t jam_qjs_req_handle_peak(const JamQjsContext *qctx);
int32_t jam_qjs_oom_hit(const JamQjsContext *ctx);
void jam_qjs_clear_oom_hit(JamQjsContext *ctx);

/* Concurrent async Promise & timer callbacks driven by the Blood WorkerScheduler outbox */
#define JAM_FETCH_PENDING 1
#define JAM_STREAM_FLAG_CLOSED        1u
#define JAM_STREAM_FLAG_ERRORED       2u
#define JAM_STREAM_FLAG_PULL_PENDING  4u
#define JAM_STREAM_FLAG_MORE_BUFFERED 8u
#define JAM_STREAM_FLAG_POISONED      16u
#define JAM_QJS_FETCH_EV_RES_HEAD 1u
#define JAM_QJS_FETCH_EV_RES_BODY 2u
#define JAM_QJS_FETCH_EV_WINDOW   3u
#define JAM_QJS_FETCH_EV_ABORT    4u
#define JAM_QJS_WS_EV_OPEN   1u
#define JAM_QJS_WS_EV_TEXT   2u
#define JAM_QJS_WS_EV_BINARY 3u
#define JAM_QJS_WS_EV_CLOSE  4u
#define JAM_QJS_WS_EV_ERROR  5u
#define JAM_QJS_WS_EV_WINDOW 6u
void jam_qjs_set_sched_outbox(JamQjsContext *ctx, JamSchedOutbox *outbox);
void jam_qjs_set_default_stream_id(JamQjsContext *ctx, uint32_t stream_id);
uint64_t jam_qjs_drain_sched_events(JamQjsContext *ctx, JamSchedEvent *out, size_t out_cap);
uint64_t jam_qjs_drain_logs(JamQjsContext *ctx, uint8_t *out_buf, size_t out_cap, uint32_t *out_dropped, size_t out_dropped_cap);
int32_t jam_qjs_has_pending_logs(const JamQjsContext *ctx);
uint64_t jam_qjs_drain_fetch_cmds(JamQjsContext *ctx, uint8_t *out_buf, size_t out_cap);
int32_t jam_qjs_has_pending_fetch_cmds(const JamQjsContext *ctx);
uint64_t jam_qjs_drain_ws_cmds(JamQjsContext *ctx, uint8_t *out_buf, size_t out_cap);
int32_t jam_qjs_has_pending_ws_cmds(const JamQjsContext *ctx);
uint64_t jam_qjs_drain_cache_cmds(JamQjsContext *ctx, uint8_t *out_buf, size_t out_cap);
int32_t jam_qjs_has_pending_cache_cmds(const JamQjsContext *ctx);
int32_t jam_qjs_has_wait_until(const JamQjsContext *ctx, uint32_t stream_id);
int32_t jam_qjs_deliver_fetch_event(
    JamQjsContext *ctx, JamRequestCtx *req,
    uint32_t kind, uint32_t subfetch_id, uint32_t flags, uint32_t code,
    const uint8_t *data, size_t len
);
int32_t jam_qjs_deliver_ws_event(
    JamQjsContext *ctx, JamRequestCtx *req,
    uint32_t kind, uint32_t ws_id, uint32_t flags, uint32_t code, uint32_t error_code,
    const uint8_t *proto, size_t proto_len,
    const uint8_t *data, size_t len
);
int32_t jam_qjs_deliver_cache_res(
    JamQjsContext *ctx, JamRequestCtx *req,
    uint32_t req_id, uint32_t op, int32_t status, uint32_t flags, int32_t bucket_index,
    const uint8_t *data, size_t len
);
uint64_t jam_qjs_take_settled_fetches(JamQjsContext *ctx, uint32_t *out_gens, size_t out_gens_cap);
int32_t jam_qjs_invoke_timer(JamQjsContext *ctx, uint32_t timer_id, JamRequestCtx *owner_req);
int32_t jam_qjs_has_pending_jobs(const JamQjsContext *ctx);
int32_t jam_qjs_pump_pending_jobs(JamQjsContext *ctx, JamRequestCtx *req);
int32_t jam_qjs_finalize_fetch(JamQjsContext *ctx, uint32_t fetch_slot, uint32_t gen, JamRequestCtx *req);
int32_t jam_qjs_has_active_res_stream(const JamQjsContext *ctx, uint32_t stream_id);
int32_t jam_qjs_res_stream_needs_pull(const JamQjsContext *ctx);
int32_t jam_qjs_step_res_stream(
    JamQjsContext *ctx,
    JamRequestCtx *req,
    int32_t invoke_pull,
    uint8_t *out_buf,
    size_t out_cap,
    uint64_t *out_len,
    uint32_t *out_flags
);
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
int32_t jam_qjs_compile_module_bytecode(
    const uint8_t *code,
    size_t code_len,
    uint8_t *out_buf,
    size_t out_cap,
    size_t *out_len
);
int32_t jam_qjs_compile_named_module_bytecode(
    JamQjsContext *ctx,
    const uint8_t *filename,
    size_t filename_len,
    const uint8_t *code,
    size_t code_len,
    uint8_t *out_buf,
    size_t out_cap,
    size_t *out_len
);
int32_t jam_qjs_compile_script_bytecode(
    JamQjsContext *ctx,
    const uint8_t *filename,
    size_t filename_len,
    const uint8_t *code,
    size_t code_len,
    uint8_t *out_buf,
    size_t out_cap,
    size_t *out_len
);
int32_t jam_qjs_load_module_bytecode(JamQjsContext *ctx, const uint8_t *bc, size_t bc_len);
int32_t jam_qjs_load_module_script(JamQjsContext *ctx, const char *code, size_t code_len, const char *filename);
void jam_qjs_run_gc(JamQjsContext *ctx);

int32_t jam_qjs_bridge_guard_f64(JamRequestCtx *req, uint64_t jam_val, double *out_f64);
int32_t jam_qjs_bridge_guard_str(JamRequestCtx *req, uint64_t jam_val, const uint8_t **out_ptr, uint64_t *out_len);
int32_t jam_qjs_bridge_guard_bool(JamRequestCtx *req, uint64_t jam_val, int32_t *out_bool);
uint64_t jam_qjs_bridge_eval_val(JamRequestCtx *req, const uint8_t *code, uint64_t code_len);
uint64_t jam_qjs_bridge_add_vals(JamRequestCtx *req, uint64_t lhs, uint64_t rhs);
void jam_qjs_bridge_val_to_str(JamRequestCtx *req, uint64_t jam_val, const uint8_t **out_ptr, uint64_t *out_len);
uint64_t jam_qjs_bridge_box_f64(JamRequestCtx *req, double val);
uint64_t jam_qjs_bridge_box_str(JamRequestCtx *req, const uint8_t *ptr, uint64_t len);
uint64_t jam_qjs_bridge_box_bool(JamRequestCtx *req, int32_t val);
uint64_t jam_qjs_bridge_call_export(JamRequestCtx *req, const uint8_t *name_ptr, uint64_t name_len, uint32_t argc, const uint64_t *argv);
int32_t jam_qjs_bridge_dispatch_fetch(JamRequestCtx *req);
uint64_t jam_qjs_bridge_aot_rt_op(JamRequestCtx *req, uint32_t op, uint64_t a0, uint64_t a1, uint32_t argc, const uint64_t *argv);
uint64_t jam_qjs_pin_arena_val(JamRequestCtx *req, uint64_t val);
void jam_qjs_format_merged_stack(JamRequestCtx *req, const char *js_exc_msg, const char *js_stack);

/* Telemetry */
uint64_t jam_qjs_memory_used(JamQjsRuntime *rt);

/* Stateless test-only wrappers so handle stress tests & WPT fixture I/O live in Blood. */
JamRequestCtx *jam_qjs_test_req_new(JamArena *arena, JamQjsContext *ctx);
void jam_qjs_test_req_free(JamRequestCtx *req);
void jam_qjs_test_req_set_timeout(JamRequestCtx *req, int32_t v);
void jam_qjs_test_req_set_stream_id(JamRequestCtx *req, uint32_t stream_id);
int32_t jam_qjs_test_eval_with_ops(JamQjsContext *ctx, const uint8_t *code, size_t code_len);
int32_t jam_qjs_test_req_val_to_str(
    JamRequestCtx *req,
    uint64_t val,
    uint8_t *out_buf,
    size_t out_cap,
    size_t *out_len
);
void jam_qjs_clear_ic_table(JamQjsContext *ctx, JamIcSlot *table, uint32_t count);
int32_t jam_qjs_init_pgo_sites(JamQjsContext *ctx, uint32_t count);
uint32_t jam_qjs_pgo_site_count(const JamQjsContext *ctx);
int32_t jam_qjs_pgo_get_site(const JamQjsContext *ctx, uint32_t idx, JamPgoSite *out);
uint64_t jam_qjs_bridge_aot_ic_get(JamRequestCtx *req, uint32_t site_id, uint64_t obj, const uint8_t *name, uint64_t name_len);
int32_t jam_qjs_bridge_aot_ic_set(JamRequestCtx *req, uint32_t site_id, uint64_t obj, const uint8_t *name, uint64_t name_len, uint64_t val);
uint64_t jam_qjs_bridge_aot_ic_call_method(JamRequestCtx *req, uint32_t site_id, uint64_t recv, const uint8_t *name, uint64_t name_len, uint32_t argc, const uint64_t *argv);
uint64_t jam_qjs_bridge_aot_obj_new(JamRequestCtx *req, uint32_t shape_id);
uint64_t jam_qjs_bridge_aot_closure_new(JamRequestCtx *req, void *fn, void *env, int32_t arity);
uint64_t jam_qjs_bridge_aot_jsval_dup(JamRequestCtx *req, uint64_t val);
void jam_qjs_bridge_aot_jsval_free(JamRequestCtx *req, uint64_t val);
uint64_t jam_qjs_bridge_aot_js_binop(JamRequestCtx *req, uint32_t op, uint64_t lhs, uint64_t rhs);
uint64_t jam_qjs_bridge_aot_js_unop(JamRequestCtx *req, uint32_t op, uint64_t src);
uint64_t jam_qjs_bridge_aot_js_call(JamRequestCtx *req, uint64_t callee, uint64_t this_val, uint32_t argc, const uint64_t *argv);
int32_t jam_qjs_test_req_exc_utf8(JamRequestCtx *req, uint8_t *out_buf, size_t out_cap, size_t *out_len);
int32_t jam_qjs_set_global_bytes(JamQjsContext *ctx, const uint8_t *name, size_t name_len, const uint8_t *data, size_t data_len);

#ifdef __cplusplus
}
#endif

#endif /* JAM_QJS_ADAPTER_H */
