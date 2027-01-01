#ifndef JAM_ZYGOTE_H
#define JAM_ZYGOTE_H

#include "aot_abi.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Minimal OS/C-ABI bootstrap primitives for the Blood Zygote & Worker event loops
 * (`packages/runtime/src/ipc/worker_loop.blood` and `packages/runtime/src/ipc/zygote.blood`). All IPC framing, stream state machines, flow control,
 * and scheduling live in native Blood. */

typedef struct JamWorkerRt JamWorkerRt;

void jam_zygote_enable_reexec(void);
int32_t jam_zygote_prepare_reexec_fd(void);
int32_t jam_zygote_start_or_child(
    int32_t *out_ctrl_fd, size_t out_ctrl_cap,
    int32_t *out_pid, size_t out_pid_cap
);
int32_t jam_zygote_harden_self(int32_t *out_has_ns, size_t out_cap);
int32_t jam_zygote_prewarm_qjs(void);
int32_t jam_zygote_recv_spawn_req(
    int32_t ctrl_fd,
    int32_t *out_ipc_fd, size_t out_ipc_cap,
    int32_t *out_artifact_fd, size_t out_artifact_cap,
    uint64_t *out_mem_limit_bytes, size_t out_mem_cap
);
int32_t jam_zygote_fork_worker(int32_t ctrl_fd, int32_t worker_ipc_fd, int32_t artifact_fd);
void jam_zygote_exit(int32_t code);
void jam_zygote_install_stop_signals(void);
int32_t jam_zygote_stop_requested(void);

/* Worker C-ABI runtime & single-request execution primitives (flat JAM1 mmap, seccomp, ITIMER, QuickJS). */
JamWorkerRt *jam_worker_rt_open(
    int32_t ipc_fd,
    int32_t artifact_fd,
    int32_t zygote_has_ns,
    uint64_t os_mem_limit_bytes
);
void jam_worker_rt_close(JamWorkerRt *rt, int32_t ipc_fd);
int32_t jam_worker_rt_has_qjs(const JamWorkerRt *rt);
int32_t jam_worker_has_pending_logs(const JamWorkerRt *rt);
void jam_worker_rt_set_limits(JamWorkerRt *rt, uint32_t qjs_kb, uint32_t arena_kb, uint32_t max_response_bytes);
void jam_worker_rt_trim_after_first_req(JamWorkerRt *rt);
int32_t jam_worker_rt_enable_pgo(JamWorkerRt *rt, uint32_t site_count);
uint64_t jam_worker_rt_export_pgo(
    const JamWorkerRt *rt,
    uint32_t start_idx,
    uint8_t *out_buf, size_t out_cap,
    uint32_t *out_next_idx, size_t out_next_cap
);

int32_t jam_worker_slot_init(
    JamWorkerRt *rt,
    uint32_t stream_id,
    const uint8_t *method, size_t method_len,
    const uint8_t *url, size_t url_len
);
int32_t jam_worker_slot_exec_sync(
    JamWorkerRt *rt,
    const uint8_t *body, size_t body_len,
    uint32_t cpu_budget_ms,
    uint64_t cpu_used_ns,
    uint64_t wall_deadline_ns,
    uint64_t *out_cpu_used_ns, size_t out_cpu_cap
);
void jam_worker_slot_force_timeout(JamWorkerRt *rt, uint32_t stream_id);
int32_t jam_worker_slot_prepare_response(
    JamWorkerRt *rt,
    uint32_t stream_id,
    uint16_t *out_status, size_t out_status_cap,
    uint8_t *out_ct, size_t out_ct_cap,
    uint16_t *out_ct_len, size_t out_ct_len_cap,
    uint64_t *out_body_len, size_t out_body_len_cap,
    int32_t *out_poisoned, size_t out_poisoned_cap,
    int32_t *out_is_streaming, size_t out_is_streaming_cap
);
int32_t jam_worker_slot_step_res_stream(
    JamWorkerRt *rt,
    int32_t invoke_pull,
    uint32_t cpu_budget_ms,
    uint64_t cpu_used_ns,
    uint64_t wall_deadline_ns,
    uint32_t default_cpu_ms,
    uint64_t *out_cpu_used_ns, size_t out_cpu_cap,
    uint8_t *out_buf, size_t out_cap,
    uint64_t *out_len, size_t out_len_cap,
    uint32_t *out_flags, size_t out_flags_cap
);
uint64_t jam_worker_slot_copy_body(
    const JamWorkerRt *rt,
    uint64_t offset,
    uint8_t *out_buf, size_t out_cap
);
void jam_worker_slot_finish(JamWorkerRt *rt, uint32_t stream_id);
int32_t jam_worker_shm_exec_fast(
    JamWorkerRt *rt,
    void *shm_ptr,
    int32_t done_efd,
    uint32_t default_cpu_ms,
    uint64_t *out_fallback_meta, size_t out_meta_cap
);

int32_t jam_worker_qjs_has_pending_jobs(const JamWorkerRt *rt);
uint64_t jam_worker_drain_sched_events(JamWorkerRt *rt, JamSchedEvent *out, size_t out_cap);
uint64_t jam_worker_drain_logs(
    JamWorkerRt *rt,
    uint8_t *out_buf, size_t out_cap,
    uint32_t *out_dropped, size_t out_dropped_cap
);
uint64_t jam_worker_drain_fetch_cmds(JamWorkerRt *rt, uint8_t *out_buf, size_t out_cap);
int32_t jam_worker_has_pending_fetch_cmds(const JamWorkerRt *rt);
int32_t jam_worker_deliver_fetch_event(
    JamWorkerRt *rt,
    uint32_t kind, uint32_t subfetch_id, uint32_t flags, uint32_t code,
    const uint8_t *data, size_t len,
    uint32_t cpu_budget_ms, uint64_t cpu_used_ns, uint64_t wall_deadline_ns,
    uint64_t *out_cpu_used_ns, size_t out_cpu_cap
);
uint64_t jam_worker_drain_ws_cmds(JamWorkerRt *rt, uint8_t *out_buf, size_t out_cap);
int32_t jam_worker_has_pending_ws_cmds(const JamWorkerRt *rt);
int32_t jam_worker_deliver_ws_event(
    JamWorkerRt *rt,
    uint32_t kind, uint32_t ws_id, uint32_t flags, uint32_t code, uint32_t error_code,
    const uint8_t *proto, size_t proto_len,
    const uint8_t *data, size_t len,
    uint32_t cpu_budget_ms, uint64_t cpu_used_ns, uint64_t wall_deadline_ns,
    uint64_t *out_cpu_used_ns, size_t out_cpu_cap
);
uint64_t jam_worker_drain_cache_cmds(JamWorkerRt *rt, uint8_t *out_buf, size_t out_cap);
int32_t jam_worker_has_pending_cache_cmds(const JamWorkerRt *rt);
int32_t jam_worker_deliver_cache_res(
    JamWorkerRt *rt,
    uint32_t req_id, uint32_t op, int32_t status, uint32_t flags, int32_t bucket_index,
    const uint8_t *data, size_t len,
    uint32_t cpu_budget_ms, uint64_t cpu_used_ns, uint64_t wall_deadline_ns,
    uint64_t *out_cpu_used_ns, size_t out_cpu_cap
);
uint64_t jam_worker_qjs_take_settled_fetches(JamWorkerRt *rt, uint32_t *out_gens, size_t out_gens_cap);
int32_t jam_worker_qjs_invoke_timer(
    JamWorkerRt *rt,
    int32_t is_req,
    uint32_t timer_id,
    uint32_t cpu_budget_ms,
    uint64_t cpu_used_ns,
    uint64_t wall_deadline_ns,
    uint32_t default_cpu_ms,
    uint64_t *out_cpu_used_ns, size_t out_cpu_cap
);
int32_t jam_worker_qjs_pump_jobs(
    JamWorkerRt *rt,
    int32_t is_req,
    uint32_t cpu_budget_ms,
    uint64_t cpu_used_ns,
    uint64_t wall_deadline_ns,
    uint32_t default_cpu_ms,
    uint64_t *out_cpu_used_ns, size_t out_cpu_cap
);
int32_t jam_worker_qjs_finalize_fetch(
    JamWorkerRt *rt,
    uint32_t fetch_slot,
    uint32_t gen,
    uint32_t cpu_budget_ms,
    uint64_t cpu_used_ns,
    uint64_t wall_deadline_ns,
    uint64_t *out_cpu_used_ns, size_t out_cpu_cap
);
int32_t jam_worker_slot_resume_aot(
    JamWorkerRt *rt,
    uint64_t frame_ptr,
    uint64_t resume_fn,
    uint32_t tag,
    uint64_t lo,
    uint64_t hi,
    uint32_t cpu_budget_ms,
    uint64_t cpu_used_ns,
    uint64_t wall_deadline_ns,
    uint64_t *out_cpu_used_ns, size_t out_cpu_cap
);

#ifdef __cplusplus
}
#endif

#endif /* JAM_ZYGOTE_H */
