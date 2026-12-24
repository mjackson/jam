#ifndef JAM_AOT_ABI_H
#define JAM_AOT_ABI_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define JAM_AOT_ABI_VERSION 1u

typedef struct JamArena JamArena;
typedef struct JamRequestCtx JamRequestCtx;
typedef struct JamHostApi JamHostApi;

typedef void (*JamAsyncResumeFn)(void *frame, double resolved_val);
typedef void (*JamWorkerInitFn)(const JamHostApi *api);
typedef int32_t (*JamFetchStartFn)(JamRequestCtx *ctx);

typedef struct JamFrameEntry {
    uint32_t file_id;
    uint32_t line;
    uint32_t column;
    const char *function_name;
} JamFrameEntry;

struct JamHostApi {
    uint32_t abi_version;
    uint32_t reserved;
    void *(*arena_alloc)(JamArena *arena, uint64_t size, uint64_t align);
    void (*str_concat)(
        JamArena *arena,
        const uint8_t *a_ptr, uint64_t a_len,
        const uint8_t *b_ptr, uint64_t b_len,
        const uint8_t **out_ptr, uint64_t *out_len
    );
    void (*f64_to_str)(
        JamArena *arena,
        double val,
        const uint8_t **out_ptr, uint64_t *out_len
    );
    void (*i64_to_str)(
        JamArena *arena,
        int64_t val,
        const uint8_t **out_ptr, uint64_t *out_len
    );
    void (*response_set)(
        JamRequestCtx *ctx,
        int32_t status,
        const uint8_t *body_ptr, uint64_t body_len,
        const uint8_t *ct_ptr, uint64_t ct_len
    );
    int32_t (*str_eq)(
        const uint8_t *a_ptr, uint64_t a_len,
        const uint8_t *b_ptr, uint64_t b_len
    );
    void (*schedule_resume)(
        JamRequestCtx *ctx,
        void *frame,
        JamAsyncResumeFn resume_fn,
        double resolved_val
    );
};

/* Fixed-offset layout shared between C runtime and emitted LLVM IR. */
struct JamRequestCtx {
    JamArena *arena;              /* offset 0  */
    const JamHostApi *api;        /* offset 8  */
    const uint8_t *method_ptr;    /* offset 16 */
    uint64_t method_len;          /* offset 24 */
    const uint8_t *url_ptr;       /* offset 32 */
    uint64_t url_len;             /* offset 40 */
    const uint8_t *body_ptr;      /* offset 48 */
    uint64_t body_len;            /* offset 56 */
    int32_t res_status;           /* offset 64 */
    int32_t res_ready;            /* offset 68 */
    const uint8_t *res_body_ptr;  /* offset 72 */
    uint64_t res_body_len;        /* offset 80 */
    const uint8_t *res_ct_ptr;    /* offset 88 */
    uint64_t res_ct_len;          /* offset 96 */
    void *pending_frame;          /* offset 104 */
    JamAsyncResumeFn pending_fn;  /* offset 112 */
    double pending_val;           /* offset 120 */
    int32_t has_pending;          /* offset 128 */
    int32_t pad;                  /* offset 132 */
};

typedef struct JamWorkerDescriptor {
    uint32_t abi_version;
    uint32_t flags;
    const char *entry_name;
    const JamFrameEntry *frames;
    uint32_t frame_count;
    JamWorkerInitFn init_fn;
    JamFetchStartFn fetch_fn;
} JamWorkerDescriptor;

/* Tier-2 per-request bump arena (O(1) reset between requests). */
JamArena *jam_arena_create(size_t initial_bytes, size_t max_bytes);
void *jam_arena_alloc(JamArena *arena, size_t size, size_t align);
void jam_arena_reset(JamArena *arena);
size_t jam_arena_used(const JamArena *arena);
void jam_arena_destroy(JamArena *arena);

/* Host API vtable passed to AOT worker shared libraries on load. */
const JamHostApi *jam_host_api_default(void);

#ifdef __cplusplus
}
#endif

#endif /* JAM_AOT_ABI_H */
