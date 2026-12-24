#include "zygote.h"

#include "aot_abi.h"
#include "artifact_verify.h"
#include "ipc.h"
#include "qjs_adapter.h"
#include "sandbox.h"

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <libproc.h>
#include <mach-o/dyld.h>
#include <malloc/malloc.h>
#elif defined(__linux__)
#include <sys/prctl.h>
#if defined(__GLIBC__)
#include <malloc.h>
#endif
#endif

#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define JAM_HAS_ASAN 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__)
#define JAM_HAS_ASAN 1
#endif

#define JAM_SPAWN_PATH_MAX 512
#define JAM_ZYGOTE_INHERITED_FD 3

static int g_zygote_reexec_enabled = 0;

void jam_zygote_enable_reexec(void) {
    g_zygote_reexec_enabled = 1;
}

/* Release unused malloc pages back to the OS (`malloc_trim(0)` on Linux glibc,
 * `malloc_zone_pressure_relief(NULL, 0)` on macOS), matching jam-qjs density tuning. */
static void trim_heap_pages(void) {
#if !defined(JAM_HAS_ASAN)
#if defined(__APPLE__)
    (void)malloc_zone_pressure_relief(NULL, 0);
#elif defined(__linux__) && defined(__GLIBC__)
    (void)malloc_trim(0);
#endif
#endif
}

static void trim_heap_before_fork(void) {
    trim_heap_pages();
#if !defined(JAM_HAS_ASAN) && defined(__linux__) && defined(__GLIBC__)
    (void)mallopt(M_TOP_PAD, 256 * 1024);
    (void)mallopt(M_TRIM_THRESHOLD, 128 * 1024);
    (void)mallopt(M_MMAP_THRESHOLD, 128 * 1024);
#endif
}

static void apply_zygote_baseline_hardening(void) {
    struct rlimit zero_lim;
    zero_lim.rlim_cur = 0;
    zero_lim.rlim_max = 0;
    (void)setrlimit(RLIMIT_CORE, &zero_lim);
    signal(SIGXFSZ, SIG_IGN);
    (void)setrlimit(RLIMIT_FSIZE, &zero_lim);
#if defined(__linux__)
    (void)prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
#endif
}

struct JamZygote {
    int ctrl_fd;
    pid_t pid;
};

struct JamWorkerHandle {
    int ipc_fd;
    pid_t pid;
    uint32_t initial_window_bytes;
};

uint64_t jam_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static void encode_u16(uint8_t *dst, uint16_t v) {
    dst[0] = (uint8_t)(v & 0xffu);
    dst[1] = (uint8_t)((v >> 8) & 0xffu);
}

static uint16_t decode_u16(const uint8_t *src) {
    return (uint16_t)(((uint16_t)src[0]) | ((uint16_t)src[1] << 8));
}

static void encode_u32(uint8_t *dst, uint32_t v) {
    dst[0] = (uint8_t)(v & 0xffu);
    dst[1] = (uint8_t)((v >> 8) & 0xffu);
    dst[2] = (uint8_t)((v >> 16) & 0xffu);
    dst[3] = (uint8_t)((v >> 24) & 0xffu);
}

static uint32_t decode_u32(const uint8_t *src) {
    return ((uint32_t)src[0])
         | ((uint32_t)src[1] << 8)
         | ((uint32_t)src[2] << 16)
         | ((uint32_t)src[3] << 24);
}

/* Worker-local monotonic interrupt byte polled by LLVM loop backedges and QuickJS-NG. */
static volatile uint8_t g_worker_interrupt_flag = 0;

static void worker_sigvtalrm_handler(int sig) {
    (void)sig;
    g_worker_interrupt_flag = 1;
}

static uint64_t jam_cpu_now_ns(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &ts) == 0) {
        return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
    }
    return jam_now_ns();
}

static void arm_cpu_timer_ms(uint32_t timeout_ms) {
    struct itimerval it;
    memset(&it, 0, sizeof(it));
    if (timeout_ms > 0) {
        it.it_value.tv_sec = (time_t)(timeout_ms / 1000u);
        it.it_value.tv_usec = (suseconds_t)((timeout_ms % 1000u) * 1000u);
    }
    (void)setitimer(ITIMER_VIRTUAL, &it, NULL);
}

static void disarm_cpu_timer(void) {
    struct itimerval zero;
    memset(&zero, 0, sizeof(zero));
    (void)setitimer(ITIMER_VIRTUAL, &zero, NULL);
}

static void arm_wall_timer_ms(uint32_t timeout_ms) {
    struct itimerval it;
    memset(&it, 0, sizeof(it));
    if (timeout_ms > 0) {
        it.it_value.tv_sec = (time_t)(timeout_ms / 1000u);
        it.it_value.tv_usec = (suseconds_t)((timeout_ms % 1000u) * 1000u);
    }
    (void)setitimer(ITIMER_REAL, &it, NULL);
}

static void disarm_wall_timer(void) {
    struct itimerval zero;
    memset(&zero, 0, sizeof(zero));
    (void)setitimer(ITIMER_REAL, &zero, NULL);
}

static void set_fd_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        (void)fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
}

/* ---- Worker process concurrent multiplexed event loop ---- */

typedef enum JamStreamState {
    JAM_STREAM_UNUSED = 0,
    JAM_STREAM_RECV_BODY = 1,
    JAM_STREAM_READY = 2,
    JAM_STREAM_SUSPENDED = 3,
    JAM_STREAM_SENDING_BODY = 4,
} JamStreamState;

typedef struct JamWorkerStream {
    JamStreamState state;
    uint32_t stream_id;
    JamArena *arena;
    JamRequestCtx ctx;
    uint8_t *req_body;
    size_t req_body_len;
    size_t req_body_cap;
    int64_t recv_window;
    int64_t recv_consumed;
    int64_t send_window;
    size_t res_send_off;
    uint32_t cpu_budget_ms;
    uint64_t cpu_used_ns;
    uint64_t wall_deadline_ns;
    uint8_t res_head_sent;
} JamWorkerStream;

typedef struct JamByteQueue {
    uint8_t *data;
    size_t off;
    size_t len;
    size_t cap;
} JamByteQueue;

static int bq_reserve(JamByteQueue *q, size_t extra) {
    if (q->off > 0 && q->off == q->len) {
        q->off = 0;
        q->len = 0;
    } else if (q->off > 0 && q->len + extra > q->cap) {
        size_t rem = q->len - q->off;
        memmove(q->data, q->data + q->off, rem);
        q->off = 0;
        q->len = rem;
    }
    if (q->len + extra <= q->cap) {
        return 0;
    }
    size_t next_cap = q->cap == 0 ? 16384u : q->cap * 2u;
    while (next_cap < q->len + extra) {
        next_cap *= 2u;
    }
    uint8_t *grown = (uint8_t *)realloc(q->data, next_cap);
    if (!grown) {
        return -1;
    }
    q->data = grown;
    q->cap = next_cap;
    return 0;
}

#define JAM_IPC_MAX_TX_BYTES (8u * 1024u * 1024u)

static int bq_queue_frame(
    JamByteQueue *tx,
    uint32_t stream_id,
    uint16_t opcode,
    uint16_t flags,
    const void *payload,
    uint32_t len
) {
    size_t queued = tx->len - tx->off;
    size_t frame_bytes = JAM_IPC_HEADER_SIZE + (size_t)len;
    if (queued > JAM_IPC_MAX_TX_BYTES || frame_bytes > JAM_IPC_MAX_TX_BYTES - queued) {
        return -1;
    }
    if (bq_reserve(tx, frame_bytes) != 0) {
        return -1;
    }
    uint8_t *dst = tx->data + tx->len;
    encode_u32(dst + 0, stream_id);
    encode_u16(dst + 4, opcode);
    encode_u16(dst + 6, flags);
    encode_u32(dst + 8, len);
    if (len > 0 && payload) {
        memcpy(dst + JAM_IPC_HEADER_SIZE, payload, len);
    }
    tx->len += frame_bytes;
    return 0;
}

static void bq_maybe_shrink(JamByteQueue *q) {
    if (q->off == q->len) {
        q->off = 0;
        q->len = 0;
        if (q->cap > 65536u) {
            free(q->data);
            q->data = NULL;
            q->cap = 0;
        }
    }
}

static int bq_flush_nonblocking(int fd, JamByteQueue *tx) {
    while (tx->off < tx->len) {
        ssize_t n = write(fd, tx->data + tx->off, tx->len - tx->off);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                return 0;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        tx->off += (size_t)n;
    }
    bq_maybe_shrink(tx);
    return 0;
}

#define JAM_ARENA_POOL_MAX 4u

typedef struct JamWorkerLoop {
    int ipc_fd;
    const JamWorkerDescriptor *desc;
    const JamHostApi *api;
    JamQjsRuntime *qjs_rt;
    JamQjsContext *qjs_ctx;
    JamArena *arena_pool[JAM_ARENA_POOL_MAX];
    size_t arena_pool_len;
    size_t arena_max_bytes;
    uint32_t default_cpu_timeout_ms;
    uint32_t default_window_bytes;
    uint32_t last_js_stream_id;
    uint32_t orphan_job_turns;
    int poisoned_microtasks;
    int is_first_req;
    JamWorkerStream streams[JAM_IPC_MAX_CONCURRENT_STREAMS];
    JamByteQueue rx;
    JamByteQueue tx;
} JamWorkerLoop;

static JamArena *loop_acquire_arena(JamWorkerLoop *wl) {
    if (wl->arena_pool_len > 0) {
        JamArena *a = wl->arena_pool[--wl->arena_pool_len];
        jam_arena_set_max_bytes(a, wl->arena_max_bytes);
        jam_arena_reset(a);
        return a;
    }
    return jam_arena_create(4096u, wl->arena_max_bytes);
}

static void loop_release_arena(JamWorkerLoop *wl, JamArena *a) {
    if (!a) {
        return;
    }
    jam_arena_reset(a);
    if (wl->arena_pool_len < JAM_ARENA_POOL_MAX) {
        wl->arena_pool[wl->arena_pool_len++] = a;
    } else {
        jam_arena_destroy(a);
    }
}

static JamWorkerStream *loop_find_stream(JamWorkerLoop *wl, uint32_t stream_id) {
    for (size_t i = 0; i < JAM_IPC_MAX_CONCURRENT_STREAMS; i++) {
        if (wl->streams[i].state != JAM_STREAM_UNUSED && wl->streams[i].stream_id == stream_id) {
            return &wl->streams[i];
        }
    }
    return NULL;
}

static JamWorkerStream *loop_alloc_stream(JamWorkerLoop *wl, uint32_t stream_id) {
    for (size_t i = 0; i < JAM_IPC_MAX_CONCURRENT_STREAMS; i++) {
        if (wl->streams[i].state == JAM_STREAM_UNUSED) {
            JamWorkerStream *s = &wl->streams[i];
            memset(s, 0, sizeof(*s));
            s->stream_id = stream_id;
            s->arena = loop_acquire_arena(wl);
            if (!s->arena) {
                return NULL;
            }
            s->recv_window = (int64_t)wl->default_window_bytes;
            s->send_window = (int64_t)wl->default_window_bytes;
            return s;
        }
    }
    return NULL;
}

static void loop_finish_stream(JamWorkerLoop *wl, JamWorkerStream *s) {
    if (!s || s->state == JAM_STREAM_UNUSED) {
        return;
    }
    if (wl->qjs_ctx) {
        jam_qjs_cancel_stream(wl->qjs_ctx, s->stream_id);
        jam_qjs_set_active_req(wl->qjs_ctx, NULL);
    }
    free(s->req_body);
    s->req_body = NULL;
    s->req_body_len = 0;
    s->req_body_cap = 0;
    loop_release_arena(wl, s->arena);
    s->arena = NULL;
    s->state = JAM_STREAM_UNUSED;
    s->stream_id = 0;

    if (wl->is_first_req) {
        wl->is_first_req = 0;
        if (wl->qjs_ctx) {
            jam_qjs_run_gc(wl->qjs_ctx);
        }
        trim_heap_pages();
    }
}

static void loop_send_stream_reset(JamWorkerLoop *wl, uint32_t stream_id, uint32_t err_code) {
    uint8_t payload[4];
    encode_u32(payload, err_code);
    (void)bq_queue_frame(&wl->tx, stream_id, JAM_OP_STREAM_RESET, 0, payload, 4u);
}

static void loop_pump_stream_response_body(JamWorkerLoop *wl, JamWorkerStream *s) {
    if (!s || s->state != JAM_STREAM_SENDING_BODY) {
        return;
    }
    size_t total = (size_t)s->ctx.res_body_len;
    while (s->res_send_off < total && s->send_window > 0) {
        if ((wl->tx.len - wl->tx.off) >= (JAM_IPC_MAX_TX_BYTES / 2u)) {
            /* Pause cleanly on tx high-water backpressure; Step D resumes after POLLOUT drains. */
            return;
        }
        size_t rem = total - s->res_send_off;
        size_t chunk = rem;
        if ((int64_t)chunk > s->send_window) {
            chunk = (size_t)s->send_window;
        }
        if (chunk > 65536u) {
            chunk = 65536u;
        }
        uint16_t flags = (s->res_send_off + chunk >= total) ? JAM_RES_FLAG_END_STREAM : 0u;
        if (bq_queue_frame(
                &wl->tx,
                s->stream_id,
                JAM_OP_RES_BODY,
                flags,
                s->ctx.res_body_ptr + s->res_send_off,
                (uint32_t)chunk
            ) != 0) {
            /* Keep stream paused in JAM_STREAM_SENDING_BODY so POLLOUT drain can resume it. */
            return;
        }
        s->res_send_off += chunk;
        s->send_window -= (int64_t)chunk;
    }
    if (s->res_send_off >= total) {
        loop_finish_stream(wl, s);
    }
}

static void loop_begin_response(JamWorkerLoop *wl, JamWorkerStream *s) {
    if (!s || s->state == JAM_STREAM_UNUSED) {
        return;
    }
    /* Never emit a duplicate RES_HEAD on a stream that is already sending its body. */
    if (s->res_head_sent) {
        uint32_t sid = s->stream_id;
        loop_finish_stream(wl, s);
        loop_send_stream_reset(wl, sid, 9u);
        return;
    }
    /* Cancel any remaining timers/pending handles owned by this stream before sending response. */
    if (wl->qjs_ctx) {
        jam_qjs_cancel_stream(wl->qjs_ctx, s->stream_id);
        /* If a timed-out or finished stream left runaway microtasks in QuickJS's global job queue
         * with no other suspended stream owning them, mark worker poisoned so it recycles cleanly
         * after flushing this response instead of spinning at 100% CPU or sabotaging future streams. */
        if (jam_qjs_has_pending_jobs(wl->qjs_ctx)) {
            int other_suspended = 0;
            for (size_t i = 0; i < JAM_IPC_MAX_CONCURRENT_STREAMS; i++) {
                if (&wl->streams[i] != s && wl->streams[i].state == JAM_STREAM_SUSPENDED) {
                    other_suspended = 1;
                    break;
                }
            }
            if (!other_suspended) {
                wl->poisoned_microtasks = 1;
            }
        }
    }

    /* Guarantee catch-proof 408 timeout or 507 arena OOM response. */
    if ((g_worker_interrupt_flag != 0 || s->ctx.is_timeout) && s->ctx.res_status != 408) {
        wl->api->throw_timeout(&s->ctx);
    } else if (jam_arena_oom(s->arena) && !s->ctx.is_timeout && s->ctx.res_status != 507) {
        static const char kArenaOom[] = "JamMemoryLimitError: per-request arena limit exceeded";
        s->ctx.res_status = 507;
        s->ctx.res_body_ptr = (const uint8_t *)kArenaOom;
        s->ctx.res_body_len = sizeof(kArenaOom) - 1;
        s->ctx.res_ct_ptr = (const uint8_t *)"text/plain; charset=utf-8";
        s->ctx.res_ct_len = 25;
        s->ctx.res_ready = 1;
    }
    g_worker_interrupt_flag = 0;

    uint64_t eff_body_len = (s->ctx.res_body_ptr != NULL && s->ctx.res_body_len > 0)
        ? s->ctx.res_body_len
        : 0ull;
    if (eff_body_len > JAM_IPC_MAX_BODY_BYTES) {
        static const char kBodyTooBig[] = "JamMemoryLimitError: response body exceeds IPC limit";
        s->ctx.res_status = 507;
        s->ctx.res_body_ptr = (const uint8_t *)kBodyTooBig;
        s->ctx.res_body_len = sizeof(kBodyTooBig) - 1;
        s->ctx.res_ct_ptr = (const uint8_t *)"text/plain; charset=utf-8";
        s->ctx.res_ct_len = 25;
        eff_body_len = s->ctx.res_body_len;
    }
    s->ctx.res_body_len = eff_body_len;

    uint8_t res_head[512];
    uint16_t ct_len = s->ctx.res_ct_len < 500 ? (uint16_t)s->ctx.res_ct_len : 500;
    encode_u16(res_head + 0, (uint16_t)(s->ctx.res_status > 0 ? s->ctx.res_status : 200));
    encode_u16(res_head + 2, ct_len);
    if (ct_len > 0 && s->ctx.res_ct_ptr) {
        memcpy(res_head + 4, s->ctx.res_ct_ptr, ct_len);
    }
    uint16_t head_flags = eff_body_len == 0 ? JAM_RES_FLAG_END_STREAM : 0u;
    if (bq_queue_frame(&wl->tx, s->stream_id, JAM_OP_RES_HEAD, head_flags, res_head, (uint32_t)(4u + ct_len)) != 0) {
        loop_finish_stream(wl, s);
        return;
    }
    s->res_head_sent = 1;
    s->wall_deadline_ns = 0;
    if (eff_body_len == 0) {
        loop_finish_stream(wl, s);
        return;
    }
    s->res_send_off = 0;
    s->state = JAM_STREAM_SENDING_BODY;
    loop_pump_stream_response_body(wl, s);
}

static int loop_arm_stream_cpu(JamWorkerLoop *wl, JamWorkerStream *s, uint64_t *out_cpu_start_ns) {
    (void)wl;
    g_worker_interrupt_flag = 0;
    *out_cpu_start_ns = jam_cpu_now_ns();
    if (s->wall_deadline_ns > 0) {
        uint64_t now = jam_now_ns();
        if (now >= s->wall_deadline_ns) {
            g_worker_interrupt_flag = 1;
            return -1;
        }
        uint64_t rem_wall_ns = s->wall_deadline_ns - now;
        uint32_t rem_wall_ms = (uint32_t)((rem_wall_ns + 999999ull) / 1000000ull);
        if (rem_wall_ms == 0) {
            rem_wall_ms = 1;
        }
        if (rem_wall_ms > 600000u) {
            rem_wall_ms = 600000u;
        }
        arm_wall_timer_ms(rem_wall_ms);
    }
    if (s->cpu_budget_ms == 0) {
        return 0;
    }
    uint64_t budget_ns = (uint64_t)s->cpu_budget_ms * 1000000ull;
    if (s->cpu_used_ns >= budget_ns) {
        if (s->wall_deadline_ns > 0) {
            disarm_wall_timer();
        }
        g_worker_interrupt_flag = 1;
        return -1;
    }
    uint64_t rem_ns = budget_ns - s->cpu_used_ns;
    uint32_t rem_ms = (uint32_t)((rem_ns + 999999ull) / 1000000ull);
    if (rem_ms == 0) {
        rem_ms = 1;
    }
    arm_cpu_timer_ms(rem_ms);
    return 0;
}

static void loop_disarm_stream_cpu(JamWorkerStream *s, uint64_t cpu_start_ns) {
    if (s->cpu_budget_ms > 0) {
        disarm_cpu_timer();
    }
    if (s->wall_deadline_ns > 0) {
        disarm_wall_timer();
    }
    uint64_t cpu_end_ns = jam_cpu_now_ns();
    if (cpu_end_ns > cpu_start_ns) {
        s->cpu_used_ns += (cpu_end_ns - cpu_start_ns);
    }
    if (s->cpu_budget_ms > 0) {
        uint64_t budget_ns = (uint64_t)s->cpu_budget_ms * 1000000ull;
        if (s->cpu_used_ns >= budget_ns) {
            g_worker_interrupt_flag = 1;
        }
    }
    if (s->wall_deadline_ns > 0 && jam_now_ns() >= s->wall_deadline_ns) {
        g_worker_interrupt_flag = 1;
    }
}

static void loop_start_stream_execution(JamWorkerLoop *wl, JamWorkerStream *s) {
    s->ctx.body_ptr = s->req_body ? s->req_body : (const uint8_t *)"";
    s->ctx.body_len = s->req_body_len;
    wl->last_js_stream_id = s->stream_id;
    if (wl->qjs_ctx) {
        jam_qjs_set_active_req(wl->qjs_ctx, &s->ctx);
    }

    uint64_t cpu_start_ns = 0;
    if (loop_arm_stream_cpu(wl, s, &cpu_start_ns) != 0) {
        wl->api->throw_timeout(&s->ctx);
        loop_begin_response(wl, s);
        return;
    }

    wl->desc->fetch_fn(&s->ctx);

    /* Drive synchronous/chained AOT async state-machine continuations. */
    int steps = 0;
    while (s->ctx.has_pending && !s->ctx.has_exception && !s->ctx.is_timeout
           && g_worker_interrupt_flag == 0 && steps < 100000) {
        void *frame = s->ctx.pending_frame;
        JamAsyncResumeFn fn = s->ctx.pending_fn;
        double val = s->ctx.pending_val;
        s->ctx.has_pending = 0;
        s->ctx.pending_frame = NULL;
        s->ctx.pending_fn = NULL;
        if (fn) {
            fn(frame, val);
        }
        steps++;
    }

    loop_disarm_stream_cpu(s, cpu_start_ns);
    if (wl->qjs_ctx) {
        jam_qjs_set_active_req(wl->qjs_ctx, NULL);
    }

    if (g_worker_interrupt_flag != 0 || s->ctx.is_timeout) {
        if (wl->qjs_ctx) {
            jam_qjs_cancel_stream(wl->qjs_ctx, s->stream_id);
        }
        wl->api->throw_timeout(&s->ctx);
        loop_begin_response(wl, s);
        return;
    }
    if (s->ctx.async_pending && !s->ctx.res_ready && !s->ctx.has_exception) {
        s->state = JAM_STREAM_SUSPENDED;
        return;
    }
    loop_begin_response(wl, s);
}

static int loop_handle_frame(JamWorkerLoop *wl, const JamIpcHeader *hdr, const uint8_t *payload) {
    if (hdr->opcode == JAM_OP_SHUTDOWN) {
        return 1;
    }
    if (hdr->opcode == JAM_OP_PING) {
        (void)bq_queue_frame(&wl->tx, hdr->stream_id, JAM_OP_PONG, 0, NULL, 0);
        return 0;
    }
    if (hdr->opcode == JAM_OP_SET_LIMITS) {
        if (hdr->length == 16u) {
            uint32_t t_ms = decode_u32(payload + 0);
            uint32_t qjs_kb = decode_u32(payload + 4);
            uint32_t arena_kb = decode_u32(payload + 8);
            uint32_t win_bytes = decode_u32(payload + 12);
            if (t_ms > 0) {
                wl->default_cpu_timeout_ms = t_ms;
            }
            if (qjs_kb > 0 && wl->qjs_rt) {
                jam_qjs_set_memory_limit(wl->qjs_rt, (uint64_t)qjs_kb * 1024ull);
            }
            if (arena_kb > 0) {
                wl->arena_max_bytes = (size_t)arena_kb * 1024u;
                for (size_t i = 0; i < wl->arena_pool_len; i++) {
                    jam_arena_set_max_bytes(wl->arena_pool[i], wl->arena_max_bytes);
                }
            }
            if (win_bytes > 0) {
                if (win_bytes > JAM_IPC_MAX_BODY_BYTES) {
                    win_bytes = JAM_IPC_MAX_BODY_BYTES;
                }
                wl->default_window_bytes = win_bytes;
            }
            (void)bq_queue_frame(&wl->tx, hdr->stream_id, JAM_OP_PONG, 0, NULL, 0);
        }
        return 0;
    }
    if (hdr->opcode == JAM_OP_WINDOW_UPDATE) {
        JamWorkerStream *s = loop_find_stream(wl, hdr->stream_id);
        if (hdr->length != 4u) {
            if (s) {
                uint32_t sid = s->stream_id;
                loop_finish_stream(wl, s);
                loop_send_stream_reset(wl, sid, 8u);
            } else if (hdr->stream_id != 0u) {
                loop_send_stream_reset(wl, hdr->stream_id, 8u);
            }
            return 0;
        }
        uint32_t credit = decode_u32(payload);
        if (s) {
            if (credit == 0u || s->send_window > (int64_t)0x7FFFFFFFull - (int64_t)credit) {
                uint32_t sid = s->stream_id;
                loop_finish_stream(wl, s);
                loop_send_stream_reset(wl, sid, 8u);
                return 0;
            }
            s->send_window += (int64_t)credit;
            if (s->state == JAM_STREAM_SENDING_BODY) {
                loop_pump_stream_response_body(wl, s);
            }
        }
        return 0;
    }
    if (hdr->opcode == JAM_OP_STREAM_RESET) {
        JamWorkerStream *s = loop_find_stream(wl, hdr->stream_id);
        if (s) {
            loop_finish_stream(wl, s);
        }
        return 0;
    }
    if (hdr->opcode == JAM_OP_REQ_HEAD) {
        if (hdr->stream_id == 0u) {
            loop_send_stream_reset(wl, 0u, 10u);
            return 0;
        }
        if (hdr->length < 4u || hdr->length > JAM_IPC_MAX_HEAD_BYTES) {
            loop_send_stream_reset(wl, hdr->stream_id, 1u);
            return 0;
        }
        uint16_t method_len = decode_u16(payload + 0);
        uint16_t url_len = decode_u16(payload + 2);
        uint32_t off = (uint32_t)(4u + method_len + url_len);
        if (off > hdr->length) {
            loop_send_stream_reset(wl, hdr->stream_id, 2u);
            return 0;
        }
        uint32_t cpu_timeout_ms = wl->default_cpu_timeout_ms;
        uint32_t wall_timeout_ms = 0u;
        if ((hdr->flags & JAM_REQ_FLAG_HAS_TIMEOUT) != 0 && off + 4u <= hdr->length) {
            cpu_timeout_ms = decode_u32(payload + off);
            off += 4u;
        }
        if ((hdr->flags & JAM_REQ_FLAG_HAS_WALL_TIMEOUT) != 0 && off + 4u <= hdr->length) {
            wall_timeout_ms = decode_u32(payload + off);
            off += 4u;
        }
        if (loop_find_stream(wl, hdr->stream_id) != NULL) {
            loop_send_stream_reset(wl, hdr->stream_id, 3u);
            return 0;
        }
        JamWorkerStream *s = loop_alloc_stream(wl, hdr->stream_id);
        if (!s) {
            loop_send_stream_reset(wl, hdr->stream_id, 4u);
            return 0;
        }
        /* Copy method & URL into per-stream Tier-2 arena so concurrent frames cannot alias them. */
        uint8_t *mcopy = method_len > 0 ? (uint8_t *)jam_arena_alloc(s->arena, method_len, 1) : (uint8_t *)"";
        uint8_t *ucopy = url_len > 0 ? (uint8_t *)jam_arena_alloc(s->arena, url_len, 1) : (uint8_t *)"";
        if ((method_len > 0 && !mcopy) || (url_len > 0 && !ucopy)) {
            loop_finish_stream(wl, s);
            loop_send_stream_reset(wl, hdr->stream_id, 5u);
            return 0;
        }
        if (method_len > 0) {
            memcpy(mcopy, payload + 4, method_len);
        }
        if (url_len > 0) {
            memcpy(ucopy, payload + 4 + method_len, url_len);
        }
        memset(&s->ctx, 0, sizeof(s->ctx));
        s->ctx.arena = s->arena;
        s->ctx.api = wl->api;
        s->ctx.method_ptr = mcopy;
        s->ctx.method_len = method_len;
        s->ctx.url_ptr = ucopy;
        s->ctx.url_len = url_len;
        s->ctx.body_ptr = (const uint8_t *)"";
        s->ctx.body_len = 0;
        s->ctx.res_status = 200;
        s->ctx.qjs_ctx = wl->qjs_ctx;
        s->ctx.frames = wl->desc->frames;
        s->ctx.frame_count = wl->desc->frame_count;
        s->ctx.interrupt_flag = &g_worker_interrupt_flag;
        s->ctx.stream_id = hdr->stream_id;
        s->cpu_budget_ms = cpu_timeout_ms;
        s->cpu_used_ns = 0;
        s->wall_deadline_ns = wall_timeout_ms > 0 ? (jam_now_ns() + (uint64_t)wall_timeout_ms * 1000000ull) : 0ull;

        if ((hdr->flags & JAM_REQ_FLAG_NO_BODY) != 0) {
            s->state = JAM_STREAM_READY;
        } else {
            s->state = JAM_STREAM_RECV_BODY;
        }
        return 0;
    }
    if (hdr->opcode == JAM_OP_REQ_BODY) {
        JamWorkerStream *s = loop_find_stream(wl, hdr->stream_id);
        if (!s || s->state != JAM_STREAM_RECV_BODY) {
            return 0;
        }
        if (hdr->length > 0) {
            if (s->req_body_len + hdr->length > JAM_IPC_MAX_BODY_BYTES || (int64_t)hdr->length > s->recv_window) {
                uint32_t sid = s->stream_id;
                loop_finish_stream(wl, s);
                loop_send_stream_reset(wl, sid, 6u);
                return 0;
            }
            if (s->req_body_len + hdr->length > s->req_body_cap) {
                size_t next_cap = (s->req_body_len + hdr->length) * 2u;
                if (next_cap < 4096u) {
                    next_cap = 4096u;
                }
                if (next_cap > JAM_IPC_MAX_BODY_BYTES) {
                    next_cap = JAM_IPC_MAX_BODY_BYTES;
                }
                uint8_t *grown = (uint8_t *)realloc(s->req_body, next_cap);
                if (!grown) {
                    uint32_t sid = s->stream_id;
                    loop_finish_stream(wl, s);
                    loop_send_stream_reset(wl, sid, 7u);
                    return 0;
                }
                s->req_body = grown;
                s->req_body_cap = next_cap;
            }
            memcpy(s->req_body + s->req_body_len, payload, hdr->length);
            s->req_body_len += hdr->length;
            s->recv_window -= (int64_t)hdr->length;
            s->recv_consumed += (int64_t)hdr->length;
            int64_t half_win = (int64_t)(wl->default_window_bytes / 2u);
            if (half_win < 1) {
                half_win = 1;
            }
            if (s->recv_consumed >= half_win) {
                uint32_t credit = (uint32_t)s->recv_consumed;
                uint8_t cbuf[4];
                encode_u32(cbuf, credit);
                s->recv_window += (int64_t)credit;
                s->recv_consumed = 0;
                (void)bq_queue_frame(&wl->tx, s->stream_id, JAM_OP_WINDOW_UPDATE, 0, cbuf, 4u);
            }
        }
        return 0;
    }
    if (hdr->opcode == JAM_OP_STREAM_END) {
        JamWorkerStream *s = loop_find_stream(wl, hdr->stream_id);
        if (s && s->state == JAM_STREAM_RECV_BODY) {
            s->state = JAM_STREAM_READY;
        }
        return 0;
    }
    return 0;
}

static int loop_compute_poll_timeout_ms(const JamWorkerLoop *wl) {
    uint64_t now = jam_now_ns();
    uint64_t earliest = UINT64_MAX;
    int tx_ok = (wl->tx.len - wl->tx.off) < (JAM_IPC_MAX_TX_BYTES / 2u);
    for (size_t i = 0; i < JAM_IPC_MAX_CONCURRENT_STREAMS; i++) {
        const JamWorkerStream *s = &wl->streams[i];
        if (s->state == JAM_STREAM_READY && tx_ok) {
            return 0;
        }
        if (s->state == JAM_STREAM_SENDING_BODY && s->send_window > 0 && tx_ok) {
            return 0;
        }
        if ((s->state == JAM_STREAM_SUSPENDED || s->state == JAM_STREAM_RECV_BODY)
            && s->wall_deadline_ns > 0 && s->wall_deadline_ns < earliest) {
            earliest = s->wall_deadline_ns;
        }
    }
    if (wl->qjs_ctx) {
        if (!wl->poisoned_microtasks && jam_qjs_has_pending_jobs(wl->qjs_ctx)) {
            return 0;
        }
        uint64_t next_t = jam_qjs_next_timer_ns(wl->qjs_ctx);
        if (next_t < earliest) {
            earliest = next_t;
        }
    }
    if (earliest == UINT64_MAX) {
        return -1;
    }
    if (earliest <= now) {
        return 0;
    }
    uint64_t delta_ms = (earliest - now + 999999ull) / 1000000ull;
    if (delta_ms > 60000ull) {
        delta_ms = 60000ull;
    }
    return (int)delta_ms;
}

static void worker_process_main(int ipc_fd, const char *so_path, int32_t zygote_has_ns) {
    /* Step 1: Load and resolve the verified worker artifact BEFORE installing
     * seccomp-bpf / W^X lockdown (dlopen requires openat + mmap(PROT_EXEC)). */
    void *handle = dlopen(so_path, RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
        fprintf(stderr, "jam worker: dlopen(%s) failed: %s\n", so_path, dlerror());
        _exit(10);
    }
    const JamWorkerDescriptor *desc = (const JamWorkerDescriptor *)dlsym(handle, "jam_worker_descriptor");
    if (!desc || desc->abi_version != JAM_AOT_ABI_VERSION || !desc->fetch_fn) {
        fprintf(stderr, "jam worker: invalid jam_worker_descriptor in %s\n", so_path);
        _exit(11);
    }

    /* Step 2: Configure non-blocking IPC and install SIGVTALRM (ITIMER_VIRTUAL CPU-time) +
     * SIGALRM (ITIMER_REAL wall-time) handlers strictly BEFORE seccomp-bpf lockdown so fcntl
     * is never invoked after the seccomp filter is installed. */
    set_fd_nonblocking(ipc_fd);

    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = worker_sigvtalrm_handler;
    sa.sa_flags = SA_RESTART;
    (void)sigaction(SIGVTALRM, &sa, NULL);
    (void)sigaction(SIGALRM, &sa, NULL);

    JamSandboxConfig sb_cfg;
    memset(&sb_cfg, 0, sizeof(sb_cfg));
    sb_cfg.max_memory_bytes = 64u * 1024u * 1024u;
    sb_cfg.max_open_files = 64u;
    sb_cfg.require_namespaces = 0;
    sb_cfg.enable_seccomp = 1;
    sb_cfg.enable_mdwe = 1;
    int32_t worker_posture = JAM_SANDBOX_PROCESS_ONLY;
    if (jam_sandbox_apply_worker(&sb_cfg, zygote_has_ns, &worker_posture) != 0) {
        fprintf(stderr, "jam worker: sandbox lockdown failed\n");
        _exit(13);
    }

    /* Pre-allocate 1 tiny 4 KiB Tier-2 arena in the pool so steady-state memory footprint
     * matches Milestone 2/3 while supporting concurrent multi-stream arenas on demand. */
    JamArena *initial_arena = jam_arena_create(4096u, 8u * 1024u * 1024u);
    if (!initial_arena) {
        _exit(12);
    }

    const JamHostApi *api = jam_host_api_default();
    if (desc->init_fn) {
        desc->init_fn(api);
    }

    int pure_aot = (desc->flags & JAM_WORKER_FLAG_PURE_AOT) != 0
        && desc->fallback_js_len == 0
        && desc->qjs_thunk_count == 0;

    JamQjsRuntime *qjs_rt = NULL;
    JamQjsContext *qjs_ctx = NULL;
    if (!pure_aot) {
        qjs_rt = jam_qjs_runtime_new(16u * 1024u * 1024u);
        qjs_ctx = qjs_rt ? jam_qjs_context_new(qjs_rt) : NULL;
        if (qjs_ctx && desc->qjs_thunks && desc->qjs_thunk_count > 0) {
            for (uint32_t i = 0; i < desc->qjs_thunk_count; i++) {
                jam_qjs_register_thunk(qjs_ctx, &desc->qjs_thunks[i]);
            }
        }
        if (qjs_ctx && desc->fallback_js && desc->fallback_js_len > 0) {
            if ((desc->flags & JAM_WORKER_FLAG_HAS_BYTECODE) != 0) {
                jam_qjs_load_bytecode(qjs_ctx, (const uint8_t *)desc->fallback_js, (size_t)desc->fallback_js_len);
            } else {
                jam_qjs_load_script(qjs_ctx, desc->fallback_js, (size_t)desc->fallback_js_len, "<jam:bundle>");
            }
        }
    }

    trim_heap_pages();

    JamWorkerLoop wl;
    memset(&wl, 0, sizeof(wl));
    wl.ipc_fd = ipc_fd;
    wl.desc = desc;
    wl.api = api;
    wl.qjs_rt = qjs_rt;
    wl.qjs_ctx = qjs_ctx;
    wl.arena_pool[0] = initial_arena;
    wl.arena_pool_len = 1;
    wl.arena_max_bytes = 8u * 1024u * 1024u;
    wl.default_cpu_timeout_ms = 0u;
    wl.default_window_bytes = JAM_IPC_DEFAULT_WINDOW_BYTES;
    wl.is_first_req = 1;

    int shutdown_req = 0;
    while (!shutdown_req) {
        if (bq_flush_nonblocking(ipc_fd, &wl.tx) != 0) {
            break;
        }
        if (wl.poisoned_microtasks && wl.tx.off == wl.tx.len) {
            int any_sending = 0;
            for (size_t i = 0; i < JAM_IPC_MAX_CONCURRENT_STREAMS; i++) {
                if (wl.streams[i].state == JAM_STREAM_SENDING_BODY) {
                    any_sending = 1;
                    break;
                }
            }
            if (!any_sending) {
                break;
            }
        }

        int tx_high_water = (wl.tx.len - wl.tx.off) >= (JAM_IPC_MAX_TX_BYTES / 2u);
        int timeout_ms = loop_compute_poll_timeout_ms(&wl);
        struct pollfd pfd;
        pfd.fd = ipc_fd;
        pfd.events = (tx_high_water ? 0 : POLLIN) | (wl.tx.off < wl.tx.len ? POLLOUT : 0);
        pfd.revents = 0;
        int ready = poll(&pfd, 1, timeout_ms);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if ((pfd.revents & (POLLERR | POLLNVAL)) != 0) {
            break;
        }

        if ((pfd.revents & POLLOUT) != 0) {
            if (bq_flush_nonblocking(ipc_fd, &wl.tx) != 0) {
                break;
            }
        }

        /* Drain immediately available bytes from the non-blocking IPC socketpair with a
         * bounded per-turn cap and early header length validation. */
        if ((pfd.revents & (POLLIN | POLLHUP)) != 0) {
            int eof = 0;
            size_t read_this_turn = 0;
            const size_t max_rx_buffered = JAM_IPC_HEADER_SIZE + JAM_IPC_MAX_PAYLOAD;
            while (read_this_turn < 262144u) {
                size_t buffered = wl.rx.len - wl.rx.off;
                if (buffered >= JAM_IPC_HEADER_SIZE) {
                    uint32_t peek_len = decode_u32(wl.rx.data + wl.rx.off + 8);
                    if (peek_len > JAM_IPC_MAX_PAYLOAD) {
                        shutdown_req = 1;
                        break;
                    }
                }
                if (buffered >= max_rx_buffered) {
                    break;
                }
                if (bq_reserve(&wl.rx, 4096u) != 0) {
                    eof = 1;
                    break;
                }
                size_t avail_cap = wl.rx.cap - wl.rx.len;
                size_t max_want = max_rx_buffered - buffered;
                if (avail_cap > max_want) {
                    avail_cap = max_want;
                }
                if (avail_cap > 65536u) {
                    avail_cap = 65536u;
                }
                ssize_t n = read(ipc_fd, wl.rx.data + wl.rx.len, avail_cap);
                if (n > 0) {
                    wl.rx.len += (size_t)n;
                    read_this_turn += (size_t)n;
                    continue;
                }
                if (n == 0) {
                    eof = 1;
                    break;
                }
                if (errno == EINTR) {
                    continue;
                }
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    break;
                }
                eof = 1;
                break;
            }

            /* Parse all complete multiplexed frames currently in rx buffer. */
            while (!shutdown_req && wl.rx.len - wl.rx.off >= JAM_IPC_HEADER_SIZE) {
                const uint8_t *h = wl.rx.data + wl.rx.off;
                JamIpcHeader hdr;
                hdr.stream_id = decode_u32(h + 0);
                hdr.opcode = decode_u16(h + 4);
                hdr.flags = decode_u16(h + 6);
                hdr.length = decode_u32(h + 8);
                if (hdr.length > JAM_IPC_MAX_PAYLOAD) {
                    shutdown_req = 1;
                    break;
                }
                if (wl.rx.len - wl.rx.off < JAM_IPC_HEADER_SIZE + (size_t)hdr.length) {
                    break;
                }
                const uint8_t *payload = h + JAM_IPC_HEADER_SIZE;
                wl.rx.off += JAM_IPC_HEADER_SIZE + (size_t)hdr.length;
                if (loop_handle_frame(&wl, &hdr, payload) != 0) {
                    shutdown_req = 1;
                    break;
                }
            }
            bq_maybe_shrink(&wl.rx);
            if (eof) {
                break;
            }
        }
        if (shutdown_req) {
            break;
        }

        /* Step A: Start any streams whose request headers/bodies are ready (respecting tx high-water). */
        for (size_t i = 0; i < JAM_IPC_MAX_CONCURRENT_STREAMS; i++) {
            if ((wl.tx.len - wl.tx.off) >= (JAM_IPC_MAX_TX_BYTES / 2u)) {
                break;
            }
            if (wl.streams[i].state == JAM_STREAM_READY) {
                loop_start_stream_execution(&wl, &wl.streams[i]);
            }
        }

        /* Step B: Fire due non-blocking QuickJS timers & pump pending microtasks under CPU/wall budgets. */
        if (wl.qjs_ctx) {
            uint64_t now = jam_now_ns();
            uint32_t owner_sid = 0;
            int fired = 0;
            while (fired < 64 && jam_qjs_has_due_timer(wl.qjs_ctx, now, &owner_sid)) {
                JamWorkerStream *owner = loop_find_stream(&wl, owner_sid);
                if (owner && owner->state == JAM_STREAM_SENDING_BODY) {
                    owner = NULL;
                }
                uint64_t cpu_start_ns = 0;
                if (owner) {
                    wl.last_js_stream_id = owner->stream_id;
                    if (loop_arm_stream_cpu(&wl, owner, &cpu_start_ns) != 0) {
                        jam_qjs_cancel_stream(wl.qjs_ctx, owner->stream_id);
                        wl.api->throw_timeout(&owner->ctx);
                        loop_begin_response(&wl, owner);
                        fired++;
                        continue;
                    }
                    jam_qjs_run_next_due_timer(wl.qjs_ctx, now, &owner->ctx);
                    loop_disarm_stream_cpu(owner, cpu_start_ns);
                    if (g_worker_interrupt_flag != 0 || owner->ctx.is_timeout) {
                        jam_qjs_cancel_stream(wl.qjs_ctx, owner->stream_id);
                        wl.api->throw_timeout(&owner->ctx);
                        loop_begin_response(&wl, owner);
                    } else if (owner->ctx.has_exception) {
                        jam_qjs_cancel_stream(wl.qjs_ctx, owner->stream_id);
                        loop_begin_response(&wl, owner);
                    }
                } else {
                    /* Orphan/top-level timer (stream_id == 0 or already finished): still enforce CPU preemption! */
                    JamRequestCtx orphan_ctx;
                    memset(&orphan_ctx, 0, sizeof(orphan_ctx));
                    orphan_ctx.api = wl.api;
                    orphan_ctx.interrupt_flag = &g_worker_interrupt_flag;
                    g_worker_interrupt_flag = 0;
                    uint32_t orphan_ms = wl.default_cpu_timeout_ms > 0 ? wl.default_cpu_timeout_ms : 250u;
                    arm_cpu_timer_ms(orphan_ms);
                    jam_qjs_run_next_due_timer(wl.qjs_ctx, now, &orphan_ctx);
                    disarm_cpu_timer();
                    g_worker_interrupt_flag = 0;
                }
                fired++;
                now = jam_now_ns();
            }

            /* Continue pumping any queued microtasks (e.g. >10,000 chained Promises) across turns
             * under the owning stream's CPU and wall-time budgets. */
            if (!wl.poisoned_microtasks && jam_qjs_has_pending_jobs(wl.qjs_ctx)) {
                JamWorkerStream *owner = loop_find_stream(&wl, wl.last_js_stream_id);
                if (!owner || owner->state != JAM_STREAM_SUSPENDED) {
                    owner = NULL;
                    for (size_t i = 0; i < JAM_IPC_MAX_CONCURRENT_STREAMS; i++) {
                        if (wl.streams[i].state == JAM_STREAM_SUSPENDED) {
                            owner = &wl.streams[i];
                            break;
                        }
                    }
                }
                if (owner) {
                    wl.orphan_job_turns = 0;
                    uint64_t cpu_start_ns = 0;
                    if (loop_arm_stream_cpu(&wl, owner, &cpu_start_ns) != 0) {
                        jam_qjs_cancel_stream(wl.qjs_ctx, owner->stream_id);
                        wl.api->throw_timeout(&owner->ctx);
                        loop_begin_response(&wl, owner);
                    } else {
                        jam_qjs_pump_pending_jobs(wl.qjs_ctx, &owner->ctx);
                        loop_disarm_stream_cpu(owner, cpu_start_ns);
                        if (g_worker_interrupt_flag != 0 || owner->ctx.is_timeout) {
                            jam_qjs_cancel_stream(wl.qjs_ctx, owner->stream_id);
                            wl.api->throw_timeout(&owner->ctx);
                            loop_begin_response(&wl, owner);
                        } else if (owner->ctx.has_exception) {
                            jam_qjs_cancel_stream(wl.qjs_ctx, owner->stream_id);
                            loop_begin_response(&wl, owner);
                        }
                    }
                } else {
                    wl.orphan_job_turns++;
                    if (wl.orphan_job_turns > 4u) {
                        wl.poisoned_microtasks = 1;
                    } else {
                        JamRequestCtx orphan_ctx;
                        memset(&orphan_ctx, 0, sizeof(orphan_ctx));
                        orphan_ctx.api = wl.api;
                        orphan_ctx.interrupt_flag = &g_worker_interrupt_flag;
                        g_worker_interrupt_flag = 0;
                        uint32_t orphan_ms = wl.default_cpu_timeout_ms > 0 ? wl.default_cpu_timeout_ms : 100u;
                        arm_cpu_timer_ms(orphan_ms);
                        jam_qjs_pump_pending_jobs(wl.qjs_ctx, &orphan_ctx);
                        disarm_cpu_timer();
                        if (g_worker_interrupt_flag != 0 || jam_qjs_has_pending_jobs(wl.qjs_ctx)) {
                            wl.poisoned_microtasks = 1;
                        }
                        g_worker_interrupt_flag = 0;
                    }
                }
            } else if (!jam_qjs_has_pending_jobs(wl.qjs_ctx)) {
                wl.orphan_job_turns = 0;
            }

            /* Check whether any suspended stream's Promise settled during timer/microtask turns. */
            for (size_t i = 0; i < JAM_IPC_MAX_CONCURRENT_STREAMS; i++) {
                JamWorkerStream *s = &wl.streams[i];
                if (s->state == JAM_STREAM_SUSPENDED) {
                    if (jam_qjs_poll_settled_fetch(wl.qjs_ctx, s->stream_id, &s->ctx) > 0) {
                        loop_begin_response(&wl, s);
                    }
                }
            }
        }

        /* Step C: Enforce per-stream wall-clock deadlines without disturbing sibling streams. */
        uint64_t now_wall = jam_now_ns();
        for (size_t i = 0; i < JAM_IPC_MAX_CONCURRENT_STREAMS; i++) {
            JamWorkerStream *s = &wl.streams[i];
            if ((s->state == JAM_STREAM_SUSPENDED || s->state == JAM_STREAM_RECV_BODY)
                && s->wall_deadline_ns > 0 && now_wall >= s->wall_deadline_ns) {
                if (wl.qjs_ctx) {
                    jam_qjs_cancel_stream(wl.qjs_ctx, s->stream_id);
                }
                wl.api->throw_timeout(&s->ctx);
                loop_begin_response(&wl, s);
            }
        }

        /* Step D: Pump any credit-unblocked response body streams and flush tx queue immediately. */
        if ((wl.tx.len - wl.tx.off) < (JAM_IPC_MAX_TX_BYTES / 2u)) {
            for (size_t i = 0; i < JAM_IPC_MAX_CONCURRENT_STREAMS; i++) {
                if (wl.streams[i].state == JAM_STREAM_SENDING_BODY && wl.streams[i].send_window > 0) {
                    loop_pump_stream_response_body(&wl, &wl.streams[i]);
                }
            }
        }
        if (bq_flush_nonblocking(ipc_fd, &wl.tx) != 0) {
            break;
        }
        if (wl.poisoned_microtasks && wl.tx.off == wl.tx.len) {
            int any_sending = 0;
            for (size_t i = 0; i < JAM_IPC_MAX_CONCURRENT_STREAMS; i++) {
                if (wl.streams[i].state == JAM_STREAM_SENDING_BODY) {
                    any_sending = 1;
                    break;
                }
            }
            if (!any_sending) {
                break;
            }
        }
    }

    for (size_t i = 0; i < JAM_IPC_MAX_CONCURRENT_STREAMS; i++) {
        if (wl.streams[i].state != JAM_STREAM_UNUSED) {
            loop_finish_stream(&wl, &wl.streams[i]);
        }
    }
    for (size_t i = 0; i < wl.arena_pool_len; i++) {
        jam_arena_destroy(wl.arena_pool[i]);
    }
    free(wl.rx.data);
    free(wl.tx.data);
    close(ipc_fd);
    if (qjs_ctx) {
        jam_qjs_context_free(qjs_ctx);
    }
    if (qjs_rt) {
        jam_qjs_runtime_free(qjs_rt);
    }
    _exit(0);
}

/* ---- Zygote fork-server loop ---- */

static int wait_readable(int fd) {
    struct pollfd pfd;
    pfd.fd = fd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    for (;;) {
        int n = poll(&pfd, 1, -1);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        return (pfd.revents & (POLLIN | POLLHUP | POLLERR)) != 0 ? 0 : -1;
    }
}

static void zygote_process_main(int ctrl_fd) {
    /* Reap exited worker grandchildren automatically and harden baseline RLIMITs/namespaces. */
    signal(SIGCHLD, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    apply_zygote_baseline_hardening();
    int32_t zygote_has_ns = 0;
    (void)jam_sandbox_apply_zygote(&zygote_has_ns);
    trim_heap_before_fork();

    pid_t zygote_pid = getpid();
    for (;;) {
        if (wait_readable(ctrl_fd) != 0) {
            break;
        }
        char so_path[JAM_SPAWN_PATH_MAX];
        memset(so_path, 0, sizeof(so_path));
        int worker_ipc_fd = -1;
        if (jam_ipc_recv_fd(ctrl_fd, &worker_ipc_fd, so_path, sizeof(so_path)) != 0) {
            break;
        }
        so_path[JAM_SPAWN_PATH_MAX - 1] = '\0';

        pid_t child = fork();
        if (child == 0) {
            (void)setpgid(0, 0);
#if defined(__linux__)
            (void)prctl(PR_SET_PDEATHSIG, SIGKILL, 0, 0, 0);
            if (getppid() != zygote_pid) {
                _exit(1);
            }
#else
            (void)zygote_pid;
#endif
            close(ctrl_fd);
            worker_process_main(worker_ipc_fd, so_path, zygote_has_ns);
            _exit(0);
        }
        if (child > 0) {
            (void)setpgid(child, child);
        }
        close(worker_ipc_fd);
        int32_t pid_reply = (int32_t)child;
        if (jam_ipc_write_all(ctrl_fd, &pid_reply, sizeof(pid_reply)) != 0) {
            break;
        }
    }

    close(ctrl_fd);
    _exit(0);
}

int32_t jam_zygote_run_reexec(void) {
    int ctrl_fd = JAM_ZYGOTE_INHERITED_FD;
    (void)fcntl(ctrl_fd, F_SETFD, FD_CLOEXEC);
    zygote_process_main(ctrl_fd);
    return 0;
}

static int resolve_self_exe(char *buf, size_t cap) {
#if defined(__APPLE__)
    uint32_t sz = (uint32_t)cap;
    if (_NSGetExecutablePath(buf, &sz) == 0) {
        return 0;
    }
    return -1;
#elif defined(__linux__)
    ssize_t n = readlink("/proc/self/exe", buf, cap - 1);
    if (n > 0) {
        buf[n] = '\0';
        return 0;
    }
    return -1;
#else
    (void)buf;
    (void)cap;
    return -1;
#endif
}

/* ---- Host-side Zygote & Worker API ---- */

JamZygote *jam_zygote_start(void) {
    signal(SIGPIPE, SIG_IGN);
    int fds[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) {
        return NULL;
    }
    char exe_path[1024];
    int can_reexec = g_zygote_reexec_enabled && resolve_self_exe(exe_path, sizeof(exe_path)) == 0;

    pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        return NULL;
    }
    if (pid == 0) {
        close(fds[0]);
        if (can_reexec) {
            if (fds[1] != JAM_ZYGOTE_INHERITED_FD) {
                if (dup2(fds[1], JAM_ZYGOTE_INHERITED_FD) < 0) {
                    _exit(126);
                }
                close(fds[1]);
            }
            /* Clear FD_CLOEXEC on sole inherited control FD and close any extra FDs >= 4. */
            (void)fcntl(JAM_ZYGOTE_INHERITED_FD, F_SETFD, 0);
            for (int fd = JAM_ZYGOTE_INHERITED_FD + 1; fd < 256; fd++) {
                close(fd);
            }
            char *argv[] = { "jam-zygote", "--jam-internal-zygote", NULL };
            char *envp[] = { NULL };
            execve(exe_path, argv, envp);
            _exit(127);
        }
        zygote_process_main(fds[1]);
        _exit(0);
    }
    close(fds[1]);

    JamZygote *z = (JamZygote *)malloc(sizeof(JamZygote));
    if (!z) {
        close(fds[0]);
        kill(pid, SIGTERM);
        waitpid(pid, NULL, 0);
        return NULL;
    }
    z->ctrl_fd = fds[0];
    z->pid = pid;
    return z;
}

void jam_zygote_stop(JamZygote *zygote) {
    if (!zygote) {
        return;
    }
    if (zygote->ctrl_fd >= 0) {
        close(zygote->ctrl_fd);
        zygote->ctrl_fd = -1;
    }
    if (zygote->pid > 0) {
        int status = 0;
        waitpid(zygote->pid, &status, 0);
        zygote->pid = -1;
    }
    free(zygote);
}

JamWorkerHandle *jam_zygote_spawn(JamZygote *zygote, const uint8_t *so_path, size_t so_path_len) {
    if (!zygote || !so_path || so_path_len == 0 || so_path_len >= JAM_SPAWN_PATH_MAX) {
        return NULL;
    }
    /* Zero-execution static ELF64 / Mach-O verification strictly BEFORE sending the
     * shared library path to the zygote for dlopen(). */
    uint8_t verify_err[256];
    size_t verify_err_len = 0;
    if (jam_verify_artifact(so_path, so_path_len, JAM_ARTIFACT_DEFAULT_MAX_BYTES,
                            verify_err, sizeof(verify_err) - 1, &verify_err_len) != JAM_VERIFY_OK) {
        verify_err[verify_err_len] = '\0';
        fprintf(stderr, "jam host: rejected worker artifact: %s\n", (const char *)verify_err);
        return NULL;
    }
    int fds[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) {
        return NULL;
    }
    char path_buf[JAM_SPAWN_PATH_MAX];
    memset(path_buf, 0, sizeof(path_buf));
    memcpy(path_buf, so_path, so_path_len);

    if (jam_ipc_send_fd(zygote->ctrl_fd, fds[1], path_buf, sizeof(path_buf)) != 0) {
        close(fds[0]);
        close(fds[1]);
        return NULL;
    }
    close(fds[1]);

    int32_t worker_pid = -1;
    if (jam_ipc_read_all(zygote->ctrl_fd, &worker_pid, sizeof(worker_pid)) != 0 || worker_pid <= 0) {
        close(fds[0]);
        return NULL;
    }

    JamWorkerHandle *w = (JamWorkerHandle *)malloc(sizeof(JamWorkerHandle));
    if (!w) {
        close(fds[0]);
        kill((pid_t)worker_pid, SIGTERM);
        return NULL;
    }
    w->ipc_fd = fds[0];
    w->pid = (pid_t)worker_pid;
    w->initial_window_bytes = JAM_IPC_DEFAULT_WINDOW_BYTES;
    return w;
}

int32_t jam_worker_pid(const JamWorkerHandle *worker) {
    return worker ? (int32_t)worker->pid : -1;
}

int32_t jam_worker_is_alive(const JamWorkerHandle *worker) {
    if (!worker || worker->pid <= 0) {
        return 0;
    }
    return (kill(worker->pid, 0) == 0) ? 1 : 0;
}

uint64_t jam_worker_rss_bytes(const JamWorkerHandle *worker) {
    if (!worker || worker->pid <= 0) {
        return 0;
    }
#if defined(__APPLE__)
    struct proc_taskinfo ti;
    memset(&ti, 0, sizeof(ti));
    int ret = proc_pidinfo((int)worker->pid, PROC_PIDTASKINFO, 0, &ti, (int)sizeof(ti));
    if (ret == (int)sizeof(ti)) {
        return (uint64_t)ti.pti_resident_size;
    }
    return 0;
#elif defined(__linux__)
    char path[64];
    snprintf(path, sizeof(path), "/proc/%d/statm", (int)worker->pid);
    FILE *f = fopen(path, "r");
    if (!f) {
        return 0;
    }
    unsigned long size_pages = 0, rss_pages = 0;
    int scanned = fscanf(f, "%lu %lu", &size_pages, &rss_pages);
    fclose(f);
    if (scanned == 2) {
        long page_size = sysconf(_SC_PAGESIZE);
        return (uint64_t)rss_pages * (uint64_t)(page_size > 0 ? page_size : 4096);
    }
    return 0;
#else
    return 0;
#endif
}

uint64_t jam_worker_footprint_bytes(const JamWorkerHandle *worker) {
    if (!worker || worker->pid <= 0) {
        return 0;
    }
#if defined(__APPLE__)
    struct rusage_info_v4 ri;
    memset(&ri, 0, sizeof(ri));
    if (proc_pid_rusage((int)worker->pid, RUSAGE_INFO_V4, (rusage_info_t *)&ri) == 0) {
        return (uint64_t)ri.ri_phys_footprint;
    }
    return jam_worker_rss_bytes(worker);
#elif defined(__linux__)
    char path[64];
    char line[256];
    snprintf(path, sizeof(path), "/proc/%d/smaps_rollup", (int)worker->pid);
    FILE *f = fopen(path, "r");
    if (f) {
        uint64_t pss_kb = 0;
        while (fgets(line, sizeof(line), f)) {
            unsigned long kb = 0;
            if (sscanf(line, "Pss: %lu kB", &kb) == 1) {
                pss_kb = (uint64_t)kb;
                break;
            }
        }
        fclose(f);
        if (pss_kb > 0) {
            return pss_kb * 1024ull;
        }
    }
    snprintf(path, sizeof(path), "/proc/%d/status", (int)worker->pid);
    f = fopen(path, "r");
    if (f) {
        uint64_t anon_kb = 0;
        while (fgets(line, sizeof(line), f)) {
            unsigned long kb = 0;
            if (sscanf(line, "RssAnon: %lu kB", &kb) == 1) {
                anon_kb = (uint64_t)kb;
                break;
            }
        }
        fclose(f);
        if (anon_kb > 0) {
            return anon_kb * 1024ull;
        }
    }
    return jam_worker_rss_bytes(worker);
#else
    return jam_worker_rss_bytes(worker);
#endif
}

int32_t jam_worker_ping(JamWorkerHandle *worker) {
    if (!worker || worker->ipc_fd < 0) {
        return -1;
    }
    if (jam_ipc_send_frame(worker->ipc_fd, 0, JAM_OP_PING, 0, NULL, 0) != 0) {
        return -2;
    }
    JamIpcHeader hdr;
    if (jam_ipc_recv_header(worker->ipc_fd, &hdr) != 0 || hdr.opcode != JAM_OP_PONG) {
        return -3;
    }
    return 0;
}

int32_t jam_worker_set_limits(
    JamWorkerHandle *worker,
    uint32_t default_timeout_ms,
    uint32_t qjs_mem_limit_kb,
    uint32_t arena_max_kb
) {
    if (!worker || worker->ipc_fd < 0) {
        return -1;
    }
    uint8_t payload[16];
    encode_u32(payload + 0, default_timeout_ms);
    encode_u32(payload + 4, qjs_mem_limit_kb);
    encode_u32(payload + 8, arena_max_kb);
    encode_u32(payload + 12, 0u);
    if (jam_ipc_send_frame(worker->ipc_fd, 0, JAM_OP_SET_LIMITS, 0, payload, 16u) != 0) {
        return -2;
    }
    JamIpcHeader hdr;
    if (jam_ipc_recv_header(worker->ipc_fd, &hdr) != 0 || hdr.opcode != JAM_OP_PONG) {
        return -3;
    }
    return 0;
}

int32_t jam_worker_set_window(JamWorkerHandle *worker, uint32_t initial_window_bytes) {
    if (!worker || worker->ipc_fd < 0 || initial_window_bytes == 0 || initial_window_bytes > JAM_IPC_MAX_BODY_BYTES) {
        return -1;
    }
    uint8_t payload[16];
    encode_u32(payload + 0, 0u);
    encode_u32(payload + 4, 0u);
    encode_u32(payload + 8, 0u);
    encode_u32(payload + 12, initial_window_bytes);
    if (jam_ipc_send_frame(worker->ipc_fd, 0, JAM_OP_SET_LIMITS, 0, payload, 16u) != 0) {
        return -2;
    }
    JamIpcHeader hdr;
    if (jam_ipc_recv_header(worker->ipc_fd, &hdr) != 0 || hdr.opcode != JAM_OP_PONG) {
        return -3;
    }
    worker->initial_window_bytes = initial_window_bytes;
    return 0;
}

void jam_worker_close(JamWorkerHandle *worker) {
    if (!worker) {
        return;
    }
    if (worker->ipc_fd >= 0) {
        jam_ipc_send_frame(worker->ipc_fd, 0, JAM_OP_SHUTDOWN, 0, NULL, 0);
        close(worker->ipc_fd);
        worker->ipc_fd = -1;
    }
    free(worker);
}

static int wait_readable_until(int fd, uint64_t deadline_ns) {
    if (deadline_ns == 0) {
        return 1;
    }
    for (;;) {
        uint64_t now = jam_now_ns();
        if (now >= deadline_ns) {
            return 0; /* timed out */
        }
        int rem_ms = (int)((deadline_ns - now + 999999ull) / 1000000ull);
        if (rem_ms <= 0) {
            rem_ms = 1;
        }
        struct pollfd pfd;
        pfd.fd = fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        int n = poll(&pfd, 1, rem_ms);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return 0;
        }
        return 1;
    }
}

static int wait_readable_timeout(int fd, uint32_t timeout_ms) {
    if (timeout_ms == 0) {
        struct pollfd pfd;
        pfd.fd = fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        int n = poll(&pfd, 1, 0);
        if (n < 0) {
            return errno == EINTR ? 0 : -1;
        }
        return n > 0 ? 1 : 0;
    }
    return wait_readable_until(fd, jam_now_ns() + (uint64_t)timeout_ms * 1000000ull);
}

static int wait_writable_until(int fd, uint64_t deadline_ns) {
    if (deadline_ns == 0) {
        return 1;
    }
    for (;;) {
        uint64_t now = jam_now_ns();
        if (now >= deadline_ns) {
            return 0;
        }
        int rem_ms = (int)((deadline_ns - now + 999999ull) / 1000000ull);
        if (rem_ms <= 0) {
            rem_ms = 1;
        }
        struct pollfd pfd;
        pfd.fd = fd;
        pfd.events = POLLOUT;
        pfd.revents = 0;
        int n = poll(&pfd, 1, rem_ms);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return 0;
        }
        return 1;
    }
}

static int ipc_read_all_until(int fd, void *buf, size_t len, uint64_t deadline_ns) {
    if (deadline_ns == 0) {
        return jam_ipc_read_all(fd, buf, len);
    }
    uint8_t *p = (uint8_t *)buf;
    size_t off = 0;
    while (off < len) {
        int r = wait_readable_until(fd, deadline_ns);
        if (r == 0) {
            return JAM_ERR_WATCHDOG_KILLED;
        }
        if (r < 0) {
            return -1;
        }
        ssize_t n = read(fd, p + off, len - off);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        off += (size_t)n;
    }
    return 0;
}

static int ipc_recv_header_until(int fd, JamIpcHeader *out_hdr, uint64_t deadline_ns) {
    if (deadline_ns == 0) {
        return jam_ipc_recv_header(fd, out_hdr);
    }
    uint8_t raw[JAM_IPC_HEADER_SIZE];
    int rc = ipc_read_all_until(fd, raw, sizeof(raw), deadline_ns);
    if (rc != 0) {
        return rc;
    }
    out_hdr->stream_id = decode_u32(raw + 0);
    out_hdr->opcode = decode_u16(raw + 4);
    out_hdr->flags = decode_u16(raw + 6);
    out_hdr->length = decode_u32(raw + 8);
    if (out_hdr->length > JAM_IPC_MAX_PAYLOAD) {
        return -2;
    }
    return 0;
}

static int ipc_write_all_until(int fd, const void *buf, size_t len, uint64_t deadline_ns) {
    if (deadline_ns == 0) {
        return jam_ipc_write_all(fd, buf, len);
    }
    const uint8_t *p = (const uint8_t *)buf;
    size_t off = 0;
    while (off < len) {
        int r = wait_writable_until(fd, deadline_ns);
        if (r == 0) {
            return JAM_ERR_WATCHDOG_KILLED;
        }
        if (r < 0) {
            return -1;
        }
        size_t chunk = len - off;
        if (chunk > 4096u) {
            chunk = 4096u;
        }
        ssize_t n = write(fd, p + off, chunk);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        off += (size_t)n;
    }
    return 0;
}

static int ipc_send_frame_until(
    int fd,
    uint32_t stream_id,
    uint16_t opcode,
    uint16_t flags,
    const void *payload,
    uint32_t len,
    uint64_t deadline_ns
) {
    if (deadline_ns == 0) {
        return jam_ipc_send_frame(fd, stream_id, opcode, flags, payload, len);
    }
    uint8_t hdr[JAM_IPC_HEADER_SIZE];
    encode_u32(hdr + 0, stream_id);
    encode_u16(hdr + 4, opcode);
    encode_u16(hdr + 6, flags);
    encode_u32(hdr + 8, len);
    int rc = ipc_write_all_until(fd, hdr, sizeof(hdr), deadline_ns);
    if (rc != 0) {
        return rc;
    }
    if (len > 0 && payload) {
        return ipc_write_all_until(fd, payload, len, deadline_ns);
    }
    return 0;
}

static int discard_ipc_bytes_until(int fd, size_t len, uint64_t deadline_ns) {
    uint8_t scratch[512];
    size_t left = len;
    while (left > 0) {
        size_t chunk = left > sizeof(scratch) ? sizeof(scratch) : left;
        int rc = ipc_read_all_until(fd, scratch, chunk, deadline_ns);
        if (rc != 0) {
            return rc;
        }
        left -= chunk;
    }
    return 0;
}

#define JAM_ERR_IPC_DESYNC (-9)

static int send_request_frames_split(
    int fd,
    uint32_t stream_id,
    const uint8_t *method, size_t method_len,
    const uint8_t *url, size_t url_len,
    const uint8_t *body, size_t body_len,
    uint32_t cpu_timeout_ms,
    uint32_t wall_timeout_ms,
    uint32_t initial_window_bytes,
    int allow_window_wait,
    uint64_t deadline_ns
) {
    if (method_len > 64 || url_len > 4096 || body_len > JAM_IPC_MAX_BODY_BYTES) {
        return -1;
    }
    if (body_len > 0 && !body) {
        return -1;
    }
    uint8_t head[4 + 64 + 4096 + 8];
    encode_u16(head + 0, (uint16_t)method_len);
    encode_u16(head + 2, (uint16_t)url_len);
    memcpy(head + 4, method, method_len);
    memcpy(head + 4 + method_len, url, url_len);
    uint32_t head_len = (uint32_t)(4u + method_len + url_len);
    uint16_t flags = body_len == 0 ? JAM_REQ_FLAG_NO_BODY : 0u;
    if (cpu_timeout_ms > 0) {
        flags |= JAM_REQ_FLAG_HAS_TIMEOUT;
        encode_u32(head + head_len, cpu_timeout_ms);
        head_len += 4u;
    }
    if (wall_timeout_ms > 0) {
        flags |= JAM_REQ_FLAG_HAS_WALL_TIMEOUT;
        encode_u32(head + head_len, wall_timeout_ms);
        head_len += 4u;
    }
    int rc = ipc_send_frame_until(fd, stream_id, JAM_OP_REQ_HEAD, flags, head, head_len, deadline_ns);
    if (rc != 0) {
        return rc == JAM_ERR_WATCHDOG_KILLED ? JAM_ERR_WATCHDOG_KILLED : -2;
    }
    if (body_len > 0) {
        uint32_t win = initial_window_bytes > 0 ? initial_window_bytes : JAM_IPC_DEFAULT_WINDOW_BYTES;
        size_t chunk_max = (size_t)(win / 2u);
        if (chunk_max == 0) {
            chunk_max = 1u;
        }
        if (chunk_max > 32768u) {
            chunk_max = 32768u;
        }
        int64_t peer_win = (int64_t)win;
        size_t off = 0;
        while (off < body_len) {
            size_t rem = body_len - off;
            size_t chunk = rem > chunk_max ? chunk_max : rem;
            if (allow_window_wait) {
                while ((int64_t)chunk > peer_win) {
                    JamIpcHeader whdr;
                    int hrc = ipc_recv_header_until(fd, &whdr, deadline_ns);
                    if (hrc == JAM_ERR_WATCHDOG_KILLED) {
                        return JAM_ERR_WATCHDOG_KILLED;
                    }
                    if (hrc != 0) {
                        return JAM_ERR_IPC_DESYNC;
                    }
                    if (whdr.opcode == JAM_OP_WINDOW_UPDATE && whdr.length == 4u) {
                        uint8_t cbuf[4];
                        int brc = ipc_read_all_until(fd, cbuf, 4u, deadline_ns);
                        if (brc != 0) {
                            return brc == JAM_ERR_WATCHDOG_KILLED ? JAM_ERR_WATCHDOG_KILLED : JAM_ERR_IPC_DESYNC;
                        }
                        if (whdr.stream_id == stream_id) {
                            peer_win += (int64_t)decode_u32(cbuf);
                        }
                    } else if (whdr.opcode == JAM_OP_STREAM_RESET && whdr.length <= 64u) {
                        int drc = discard_ipc_bytes_until(fd, whdr.length, deadline_ns);
                        if (drc != 0) {
                            return drc == JAM_ERR_WATCHDOG_KILLED ? JAM_ERR_WATCHDOG_KILLED : JAM_ERR_IPC_DESYNC;
                        }
                        return -3;
                    } else {
                        /* Early response frame (e.g. wall timeout RES_HEAD+RES_BODY) mid-upload:
                         * mark connection desynced so host tears down the socket cleanly. */
                        return JAM_ERR_IPC_DESYNC;
                    }
                }
            }
            int wrc = ipc_send_frame_until(fd, stream_id, JAM_OP_REQ_BODY, 0, body + off, (uint32_t)chunk, deadline_ns);
            if (wrc != 0) {
                return wrc == JAM_ERR_WATCHDOG_KILLED ? JAM_ERR_WATCHDOG_KILLED : -3;
            }
            off += chunk;
            if (allow_window_wait) {
                peer_win -= (int64_t)chunk;
            }
        }
        int erc = ipc_send_frame_until(fd, stream_id, JAM_OP_STREAM_END, 0, NULL, 0, deadline_ns);
        if (erc != 0) {
            return erc == JAM_ERR_WATCHDOG_KILLED ? JAM_ERR_WATCHDOG_KILLED : -4;
        }
    }
    return 0;
}

static int send_request_frames(
    int fd,
    uint32_t stream_id,
    const uint8_t *method, size_t method_len,
    const uint8_t *url, size_t url_len,
    const uint8_t *body, size_t body_len
) {
    return send_request_frames_split(
        fd, stream_id, method, method_len, url, url_len, body, body_len,
        0u, 0u, JAM_IPC_DEFAULT_WINDOW_BYTES, 0, 0ull
    );
}

static int recv_response_frames(
    int fd,
    uint64_t deadline_ns,
    int32_t *out_status,
    uint8_t *out_body, size_t out_body_cap,
    size_t *out_body_len
) {
    JamIpcHeader hdr;
    for (;;) {
        int hrc = ipc_recv_header_until(fd, &hdr, deadline_ns);
        if (hrc == JAM_ERR_WATCHDOG_KILLED) {
            return JAM_ERR_WATCHDOG_KILLED;
        }
        if (hrc != 0) {
            return -1;
        }
        if (hdr.opcode == JAM_OP_WINDOW_UPDATE) {
            int drc = discard_ipc_bytes_until(fd, hdr.length, deadline_ns);
            if (drc != 0) {
                return drc == JAM_ERR_WATCHDOG_KILLED ? JAM_ERR_WATCHDOG_KILLED : JAM_ERR_IPC_DESYNC;
            }
            continue;
        }
        break;
    }
    if (hdr.opcode != JAM_OP_RES_HEAD || hdr.length < 4 || hdr.length > 1024) {
        /* Drain unexpected frame payload (e.g. 4-byte STREAM_RESET) so socket stays frame-aligned! */
        if (hdr.length > 0) {
            int drc = discard_ipc_bytes_until(fd, hdr.length, deadline_ns);
            if (drc == JAM_ERR_WATCHDOG_KILLED) {
                return JAM_ERR_WATCHDOG_KILLED;
            }
            if (drc != 0) {
                return JAM_ERR_IPC_DESYNC;
            }
        }
        return -1;
    }
    uint8_t head[1024];
    int brc = ipc_read_all_until(fd, head, hdr.length, deadline_ns);
    if (brc != 0) {
        return brc == JAM_ERR_WATCHDOG_KILLED ? JAM_ERR_WATCHDOG_KILLED : -2;
    }
    if (out_status) {
        *out_status = (int32_t)decode_u16(head + 0);
    }
    size_t got_body = 0;
    size_t copied = 0;
    if ((hdr.flags & JAM_RES_FLAG_END_STREAM) == 0) {
        for (;;) {
            JamIpcHeader bhdr;
            int bhrc = ipc_recv_header_until(fd, &bhdr, deadline_ns);
            if (bhrc == JAM_ERR_WATCHDOG_KILLED) {
                return JAM_ERR_WATCHDOG_KILLED;
            }
            if (bhrc != 0) {
                return -3;
            }
            if (bhdr.opcode == JAM_OP_WINDOW_UPDATE) {
                int drc = discard_ipc_bytes_until(fd, bhdr.length, deadline_ns);
                if (drc != 0) {
                    return drc == JAM_ERR_WATCHDOG_KILLED ? JAM_ERR_WATCHDOG_KILLED : JAM_ERR_IPC_DESYNC;
                }
                continue;
            }
            if (bhdr.opcode == JAM_OP_STREAM_END) {
                if (bhdr.length > 0) {
                    int drc = discard_ipc_bytes_until(fd, bhdr.length, deadline_ns);
                    if (drc != 0) {
                        return drc == JAM_ERR_WATCHDOG_KILLED ? JAM_ERR_WATCHDOG_KILLED : JAM_ERR_IPC_DESYNC;
                    }
                }
                break;
            }
            if (bhdr.opcode != JAM_OP_RES_BODY) {
                if (bhdr.length > 0) {
                    int drc = discard_ipc_bytes_until(fd, bhdr.length, deadline_ns);
                    if (drc == JAM_ERR_WATCHDOG_KILLED) {
                        return JAM_ERR_WATCHDOG_KILLED;
                    }
                    if (drc != 0) {
                        return JAM_ERR_IPC_DESYNC;
                    }
                }
                return -3;
            }
            size_t chunk_len = bhdr.length;
            if (out_body && copied + chunk_len <= out_body_cap) {
                if (chunk_len > 0) {
                    int rrc = ipc_read_all_until(fd, out_body + copied, chunk_len, deadline_ns);
                    if (rrc != 0) {
                        return rrc == JAM_ERR_WATCHDOG_KILLED ? JAM_ERR_WATCHDOG_KILLED : -4;
                    }
                }
                copied += chunk_len;
            } else {
                uint8_t scratch[512];
                size_t left = chunk_len;
                while (left > 0) {
                    size_t take_chunk = left > sizeof(scratch) ? sizeof(scratch) : left;
                    int rrc = ipc_read_all_until(fd, scratch, take_chunk, deadline_ns);
                    if (rrc != 0) {
                        return rrc == JAM_ERR_WATCHDOG_KILLED ? JAM_ERR_WATCHDOG_KILLED : -4;
                    }
                    if (out_body && copied < out_body_cap) {
                        size_t take = out_body_cap - copied;
                        if (take > take_chunk) {
                            take = take_chunk;
                        }
                        memcpy(out_body + copied, scratch, take);
                        copied += take;
                    }
                    left -= take_chunk;
                }
            }
            got_body += chunk_len;
            if ((bhdr.flags & JAM_RES_FLAG_END_STREAM) != 0) {
                break;
            }
            /* Replenish credit window automatically for multi-chunk streamed responses. */
            uint8_t cbuf[4];
            encode_u32(cbuf, (uint32_t)chunk_len);
            int wrc = ipc_send_frame_until(fd, bhdr.stream_id, JAM_OP_WINDOW_UPDATE, 0, cbuf, 4u, deadline_ns);
            if (wrc != 0) {
                return wrc == JAM_ERR_WATCHDOG_KILLED ? JAM_ERR_WATCHDOG_KILLED : -5;
            }
        }
    }
    if (out_body_len) {
        *out_body_len = got_body;
    }
    return 0;
}

int32_t jam_worker_request_split_timeout(
    JamWorkerHandle *worker,
    uint32_t stream_id,
    const uint8_t *method, size_t method_len,
    const uint8_t *url, size_t url_len,
    const uint8_t *body, size_t body_len,
    uint32_t cpu_timeout_ms,
    uint32_t wall_timeout_ms,
    uint32_t host_watchdog_ms,
    int32_t *out_status,
    uint8_t *out_body, size_t out_body_cap,
    size_t *out_body_len
) {
    if (!worker || worker->ipc_fd < 0) {
        return -1;
    }
    uint32_t watchdog = host_watchdog_ms;
    if (watchdog == 0) {
        uint32_t ref = wall_timeout_ms > cpu_timeout_ms ? wall_timeout_ms : cpu_timeout_ms;
        if (ref > 0) {
            watchdog = ref + 300u;
        }
    }
    uint64_t deadline_ns = watchdog > 0 ? (jam_now_ns() + (uint64_t)watchdog * 1000000ull) : 0ull;

    int send_rc = send_request_frames_split(
        worker->ipc_fd, stream_id, method, method_len, url, url_len,
        body, body_len, cpu_timeout_ms, wall_timeout_ms,
        worker->initial_window_bytes, 1, deadline_ns
    );
    if (send_rc == JAM_ERR_WATCHDOG_KILLED) {
        if (worker->pid > 0) {
            (void)kill(-worker->pid, SIGKILL);
            (void)kill(worker->pid, SIGKILL);
        }
        close(worker->ipc_fd);
        worker->ipc_fd = -1;
        if (out_status) *out_status = 504;
        if (out_body_len) *out_body_len = 0;
        return JAM_ERR_WATCHDOG_KILLED;
    }
    if (send_rc == JAM_ERR_IPC_DESYNC) {
        close(worker->ipc_fd);
        worker->ipc_fd = -1;
        return -2;
    }
    if (send_rc != 0) {
        return -2;
    }

    int recv_rc = recv_response_frames(worker->ipc_fd, deadline_ns, out_status, out_body, out_body_cap, out_body_len);
    if (recv_rc == JAM_ERR_WATCHDOG_KILLED) {
        if (worker->pid > 0) {
            (void)kill(-worker->pid, SIGKILL);
            (void)kill(worker->pid, SIGKILL);
        }
        close(worker->ipc_fd);
        worker->ipc_fd = -1;
        if (out_status) *out_status = 504;
        if (out_body_len) *out_body_len = 0;
        return JAM_ERR_WATCHDOG_KILLED;
    }
    if (recv_rc == JAM_ERR_IPC_DESYNC) {
        close(worker->ipc_fd);
        worker->ipc_fd = -1;
        return -3;
    }
    return recv_rc;
}

int32_t jam_worker_request_with_deadline(
    JamWorkerHandle *worker,
    uint32_t stream_id,
    const uint8_t *method, size_t method_len,
    const uint8_t *url, size_t url_len,
    const uint8_t *body, size_t body_len,
    uint32_t soft_timeout_ms,
    uint32_t host_watchdog_ms,
    int32_t *out_status,
    uint8_t *out_body, size_t out_body_cap,
    size_t *out_body_len
) {
    return jam_worker_request_split_timeout(
        worker, stream_id, method, method_len, url, url_len, body, body_len,
        soft_timeout_ms, 0u, host_watchdog_ms, out_status, out_body, out_body_cap, out_body_len
    );
}

int32_t jam_worker_stream_open(
    JamWorkerHandle *worker,
    uint32_t stream_id,
    const uint8_t *method, size_t method_len,
    const uint8_t *url, size_t url_len,
    const uint8_t *body, size_t body_len,
    uint32_t cpu_timeout_ms,
    uint32_t wall_timeout_ms
) {
    if (!worker || worker->ipc_fd < 0) {
        return -1;
    }
    return send_request_frames_split(
        worker->ipc_fd, stream_id, method, method_len, url, url_len,
        body, body_len, cpu_timeout_ms, wall_timeout_ms,
        worker->initial_window_bytes, 0, 0ull
    );
}

int32_t jam_worker_stream_send_window_update(
    JamWorkerHandle *worker,
    uint32_t stream_id,
    uint32_t credit_bytes
) {
    if (!worker || worker->ipc_fd < 0 || credit_bytes == 0) {
        return -1;
    }
    uint8_t cbuf[4];
    encode_u32(cbuf, credit_bytes);
    return jam_ipc_send_frame(worker->ipc_fd, stream_id, JAM_OP_WINDOW_UPDATE, 0, cbuf, 4u);
}

int32_t jam_worker_stream_recv_frame(
    JamWorkerHandle *worker,
    uint32_t timeout_ms,
    uint32_t *out_stream_id,
    uint16_t *out_opcode,
    uint16_t *out_flags,
    uint8_t *out_buf, size_t out_cap,
    uint32_t *out_len
) {
    if (!worker || worker->ipc_fd < 0) {
        return -1;
    }
    int ready = wait_readable_timeout(worker->ipc_fd, timeout_ms);
    if (ready <= 0) {
        return ready;
    }
    JamIpcHeader hdr;
    if (jam_ipc_recv_header(worker->ipc_fd, &hdr) != 0) {
        return -2;
    }
    if (out_stream_id) *out_stream_id = hdr.stream_id;
    if (out_opcode) *out_opcode = hdr.opcode;
    if (out_flags) *out_flags = hdr.flags;
    if (out_len) *out_len = hdr.length;
    if (hdr.length > 0) {
        if (out_buf && hdr.length <= out_cap) {
            if (jam_ipc_read_all(worker->ipc_fd, out_buf, hdr.length) != 0) {
                return -3;
            }
        } else {
            size_t left = hdr.length;
            size_t copied = 0;
            uint8_t scratch[512];
            while (left > 0) {
                size_t chunk = left > sizeof(scratch) ? sizeof(scratch) : left;
                if (jam_ipc_read_all(worker->ipc_fd, scratch, chunk) != 0) {
                    return -3;
                }
                if (out_buf && copied < out_cap) {
                    size_t take = out_cap - copied;
                    if (take > chunk) take = chunk;
                    memcpy(out_buf + copied, scratch, take);
                    copied += take;
                }
                left -= chunk;
            }
        }
    }
    return 1;
}

int32_t jam_worker_request(
    JamWorkerHandle *worker,
    uint32_t stream_id,
    const uint8_t *method, size_t method_len,
    const uint8_t *url, size_t url_len,
    const uint8_t *body, size_t body_len,
    int32_t *out_status,
    uint8_t *out_body, size_t out_body_cap,
    size_t *out_body_len
) {
    return jam_worker_request_with_deadline(
        worker, stream_id, method, method_len, url, url_len,
        body, body_len, 0u, 0u, out_status, out_body, out_body_cap, out_body_len
    );
}

int32_t jam_worker_bench_batch(
    JamWorkerHandle *worker,
    uint32_t total_requests,
    uint32_t concurrency,
    const uint8_t *url, size_t url_len,
    uint64_t *out_elapsed_ns
) {
    if (!worker || worker->ipc_fd < 0 || !out_elapsed_ns) {
        return -1;
    }
    if (concurrency == 0) {
        concurrency = 1;
    }
    if (concurrency > 64) {
        concurrency = 64;
    }
    const uint8_t method[] = "GET";
    uint8_t discard[4096];
    int32_t status = 0;
    size_t body_len = 0;

    uint64_t start = jam_now_ns();
    uint32_t done = 0;
    uint32_t stream_id = 1;
    while (done < total_requests) {
        uint32_t batch = total_requests - done;
        if (batch > concurrency) {
            batch = concurrency;
        }
        for (uint32_t i = 0; i < batch; i++) {
            if (send_request_frames(worker->ipc_fd, stream_id++, method, 3, url, url_len, NULL, 0) != 0) {
                return -2;
            }
        }
        for (uint32_t i = 0; i < batch; i++) {
            if (recv_response_frames(worker->ipc_fd, 0ull, &status, discard, sizeof(discard), &body_len) != 0) {
                return -3;
            }
            if (status < 200 || status >= 300) {
                return -4;
            }
        }
        done += batch;
    }
    *out_elapsed_ns = jam_now_ns() - start;
    return 0;
}

int32_t jam_worker_compile_ll(
    const uint8_t *ll_bytes, size_t ll_len,
    const uint8_t *out_path, size_t out_path_len,
    uint64_t *out_artifact_bytes
) {
    if (!ll_bytes || !out_path || out_path_len == 0 || out_path_len >= 480) {
        return -1;
    }
    char out_cstr[512];
    char ll_cstr[520];
    memcpy(out_cstr, out_path, out_path_len);
    out_cstr[out_path_len] = '\0';
    snprintf(ll_cstr, sizeof(ll_cstr), "%s.ll", out_cstr);

    FILE *f = fopen(ll_cstr, "wb");
    if (!f) {
        return -2;
    }
    if (ll_len > 0 && fwrite(ll_bytes, 1, ll_len, f) != ll_len) {
        fclose(f);
        unlink(ll_cstr);
        return -3;
    }
    fclose(f);

    pid_t pid = fork();
    if (pid < 0) {
        unlink(ll_cstr);
        return -4;
    }
    if (pid == 0) {
        /* Ephemeral deploy-time compiler limits: strict CPU, output size, and no core dumps. */
        struct rlimit lim;
        lim.rlim_cur = 30;
        lim.rlim_max = 30;
        (void)setrlimit(RLIMIT_CPU, &lim);
        lim.rlim_cur = 32u * 1024u * 1024u;
        lim.rlim_max = 32u * 1024u * 1024u;
        (void)setrlimit(RLIMIT_FSIZE, &lim);
        lim.rlim_cur = 0;
        lim.rlim_max = 0;
        (void)setrlimit(RLIMIT_CORE, &lim);
        char *argv[] = {
            "clang", "-O3", "-fPIC", "-shared", "-Wno-override-module",
            ll_cstr, "-o", out_cstr, NULL
        };
        execvp("clang", argv);
        _exit(127);
    }

    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            unlink(ll_cstr);
            return -5;
        }
    }
    unlink(ll_cstr);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        return -6;
    }
    uint8_t verify_err[256];
    size_t verify_err_len = 0;
    if (jam_verify_artifact(out_path, out_path_len, JAM_ARTIFACT_DEFAULT_MAX_BYTES,
                            verify_err, sizeof(verify_err) - 1, &verify_err_len) != JAM_VERIFY_OK) {
        unlink(out_cstr);
        return -8;
    }
    if (out_artifact_bytes) {
        FILE *of = fopen(out_cstr, "rb");
        if (!of) {
            return -7;
        }
        fseek(of, 0, SEEK_END);
        long sz = ftell(of);
        fclose(of);
        *out_artifact_bytes = sz > 0 ? (uint64_t)sz : 0;
    }
    return 0;
}

void jam_worker_unlink(const uint8_t *path, size_t path_len) {
    if (!path || path_len == 0 || path_len >= 512) {
        return;
    }
    char cstr[512];
    memcpy(cstr, path, path_len);
    cstr[path_len] = '\0';
    unlink(cstr);
}
