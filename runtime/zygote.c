#include "zygote.h"

#include "aot_abi.h"
#include "ipc.h"
#include "os_shim.h"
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
        if (jam_os_recv_fd(ctrl_fd, &worker_ipc_fd, so_path, sizeof(so_path)) != 0) {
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
        if (jam_os_write_all_blocking(ctrl_fd, &pid_reply, sizeof(pid_reply)) != 0) {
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

/* ---- Minimal Zygote fork/reexec bootstrap (all host IPC lives in Blood) ---- */

int32_t jam_zygote_start_fd(
    int32_t *out_ctrl_fd, size_t out_ctrl_cap,
    int32_t *out_pid, size_t out_pid_cap
) {
    if (!out_ctrl_fd || out_ctrl_cap < 1u || !out_pid || out_pid_cap < 1u) {
        return -1;
    }
    *out_ctrl_fd = -1;
    *out_pid = -1;
    signal(SIGPIPE, SIG_IGN);
    int fds[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) {
        return -2;
    }
    char exe_path[1024];
    int can_reexec = g_zygote_reexec_enabled && resolve_self_exe(exe_path, sizeof(exe_path)) == 0;

    pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        return -3;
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
    *out_ctrl_fd = (int32_t)fds[0];
    *out_pid = (int32_t)pid;
    return 0;
}
