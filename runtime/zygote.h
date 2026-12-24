#ifndef JAM_ZYGOTE_H
#define JAM_ZYGOTE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct JamZygote JamZygote;
typedef struct JamWorkerHandle JamWorkerHandle;

/* Zygote fork-server lifecycle */
void jam_zygote_enable_reexec(void);
int32_t jam_zygote_run_reexec(void);
JamZygote *jam_zygote_start(void);
void jam_zygote_stop(JamZygote *zygote);

/* Spawn a new sandboxed worker process by forking the pre-warmed zygote */
JamWorkerHandle *jam_zygote_spawn(JamZygote *zygote, const uint8_t *so_path, size_t so_path_len);
int32_t jam_worker_pid(const JamWorkerHandle *worker);
uint64_t jam_worker_rss_bytes(const JamWorkerHandle *worker);
uint64_t jam_worker_footprint_bytes(const JamWorkerHandle *worker);
int32_t jam_worker_ping(JamWorkerHandle *worker);
void jam_worker_close(JamWorkerHandle *worker);

/* Dispatch a single HTTP request over the multiplexed Unix socketpair */
int32_t jam_worker_request(
    JamWorkerHandle *worker,
    uint32_t stream_id,
    const uint8_t *method, size_t method_len,
    const uint8_t *url, size_t url_len,
    const uint8_t *body, size_t body_len,
    int32_t *out_status,
    uint8_t *out_body, size_t out_body_cap,
    size_t *out_body_len
);

/* Pipelined/multiplexed batch dispatch for throughput & arena stability verification */
int32_t jam_worker_bench_batch(
    JamWorkerHandle *worker,
    uint32_t total_requests,
    uint32_t concurrency,
    const uint8_t *url, size_t url_len,
    uint64_t *out_elapsed_ns
);

/* High-resolution monotonic clock helper (nanoseconds) */
uint64_t jam_now_ns(void);

/* Compile LLVM IR bytes directly to a PIC shared library via clang -O3. */
int32_t jam_worker_compile_ll(
    const uint8_t *ll_bytes, size_t ll_len,
    const uint8_t *out_path, size_t out_path_len,
    uint64_t *out_artifact_bytes
);

/* Remove a temporary artifact file (best effort). */
void jam_worker_unlink(const uint8_t *path, size_t path_len);

#ifdef __cplusplus
}
#endif

#endif /* JAM_ZYGOTE_H */
