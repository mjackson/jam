#include "zygote.h"

#include "aot_abi.h"
#include "ipc.h"
#include "qjs_adapter.h"

#include <dlfcn.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <libproc.h>
#include <sys/event.h>
#elif defined(__linux__)
#include <sys/epoll.h>
#endif

#define JAM_SPAWN_PATH_MAX 512

struct JamZygote {
    int ctrl_fd;
    pid_t pid;
};

struct JamWorkerHandle {
    int ipc_fd;
    pid_t pid;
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

/* ---- Worker process event loop ---- */

static int wait_readable(int fd) {
#if defined(__APPLE__)
    int kq = kqueue();
    if (kq < 0) {
        return 0;
    }
    struct kevent ev;
    EV_SET(&ev, fd, EVFILT_READ, EV_ADD | EV_ONESHOT, 0, 0, NULL);
    int n = kevent(kq, &ev, 1, &ev, 1, NULL);
    close(kq);
    return n > 0 ? 0 : -1;
#elif defined(__linux__)
    int ep = epoll_create1(0);
    if (ep < 0) {
        return 0;
    }
    struct epoll_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.events = EPOLLIN;
    ev.data.fd = fd;
    epoll_ctl(ep, EPOLL_CTL_ADD, fd, &ev);
    int n = epoll_wait(ep, &ev, 1, -1);
    close(ep);
    return n > 0 ? 0 : -1;
#else
    (void)fd;
    return 0;
#endif
}

static void worker_process_main(int ipc_fd, const char *so_path, JamQjsRuntime *prewarmed_qjs, JamArena *arena) {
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

    const JamHostApi *api = jam_host_api_default();
    if (desc->init_fn) {
        desc->init_fn(api);
    }

    /* Create worker QuickJS-NG JSContext from the pre-warmed zygote JSRuntime,
     * register dual-entrypoint AOT thunks, and load any bundled fallback JS. */
    JamQjsContext *qjs_ctx = prewarmed_qjs ? jam_qjs_context_new(prewarmed_qjs) : NULL;
    if (qjs_ctx && desc->qjs_thunks && desc->qjs_thunk_count > 0) {
        for (uint32_t i = 0; i < desc->qjs_thunk_count; i++) {
            jam_qjs_register_thunk(qjs_ctx, &desc->qjs_thunks[i]);
        }
    }
    if (qjs_ctx && desc->fallback_js && desc->fallback_js_len > 0) {
        jam_qjs_load_script(qjs_ctx, desc->fallback_js, (size_t)desc->fallback_js_len, "<jam:bundle>");
    }

    /* Reusable scratch buffers for decoding one incoming request frame. */
    uint8_t head_buf[8192];
    uint8_t *body_buf = NULL;
    size_t body_cap = 0;

    for (;;) {
        JamIpcHeader hdr;
        if (jam_ipc_recv_header(ipc_fd, &hdr) != 0) {
            break;
        }
        if (hdr.opcode == JAM_OP_SHUTDOWN) {
            break;
        }
        if (hdr.opcode == JAM_OP_PING) {
            if (hdr.length > 0) {
                uint8_t discard[256];
                size_t left = hdr.length;
                while (left > 0) {
                    size_t chunk = left > sizeof(discard) ? sizeof(discard) : left;
                    if (jam_ipc_read_all(ipc_fd, discard, chunk) != 0) {
                        goto done;
                    }
                    left -= chunk;
                }
            }
            if (jam_ipc_send_frame(ipc_fd, hdr.stream_id, JAM_OP_PONG, 0, NULL, 0) != 0) {
                break;
            }
            continue;
        }
        if (hdr.opcode != JAM_OP_REQ_HEAD) {
            /* Skip unknown/unexpected frame payload cleanly. */
            uint8_t discard[256];
            size_t left = hdr.length;
            while (left > 0) {
                size_t chunk = left > sizeof(discard) ? sizeof(discard) : left;
                if (jam_ipc_read_all(ipc_fd, discard, chunk) != 0) {
                    goto done;
                }
                left -= chunk;
            }
            continue;
        }
        if (hdr.length < 4 || hdr.length > sizeof(head_buf)) {
            break;
        }
        if (jam_ipc_read_all(ipc_fd, head_buf, hdr.length) != 0) {
            break;
        }
        uint16_t method_len = decode_u16(head_buf + 0);
        uint16_t url_len = decode_u16(head_buf + 2);
        if ((uint32_t)(4u + method_len + url_len) > hdr.length) {
            break;
        }
        const uint8_t *method_ptr = head_buf + 4;
        const uint8_t *url_ptr = head_buf + 4 + method_len;

        size_t body_len = 0;
        /* Read optional REQ_BODY frames until STREAM_END. */
        if ((hdr.flags & 1u) == 0) {
            for (;;) {
                JamIpcHeader bhdr;
                if (jam_ipc_recv_header(ipc_fd, &bhdr) != 0) {
                    goto done;
                }
                if (bhdr.opcode == JAM_OP_STREAM_END) {
                    break;
                }
                if (bhdr.opcode == JAM_OP_REQ_BODY && bhdr.length > 0) {
                    if (body_len + bhdr.length > body_cap) {
                        size_t next_cap = (body_len + bhdr.length) * 2;
                        if (next_cap < 4096) {
                            next_cap = 4096;
                        }
                        uint8_t *grown = (uint8_t *)realloc(body_buf, next_cap);
                        if (!grown) {
                            goto done;
                        }
                        body_buf = grown;
                        body_cap = next_cap;
                    }
                    if (jam_ipc_read_all(ipc_fd, body_buf + body_len, bhdr.length) != 0) {
                        goto done;
                    }
                    body_len += bhdr.length;
                }
            }
        }

        /* Execute AOT async fetch(req) inside Tier-2 per-request bump arena. */
        JamRequestCtx ctx;
        memset(&ctx, 0, sizeof(ctx));
        ctx.arena = arena;
        ctx.api = api;
        ctx.method_ptr = method_ptr;
        ctx.method_len = method_len;
        ctx.url_ptr = url_ptr;
        ctx.url_len = url_len;
        ctx.body_ptr = body_buf ? body_buf : (const uint8_t *)"";
        ctx.body_len = body_len;
        ctx.res_status = 200;
        ctx.qjs_ctx = qjs_ctx;
        ctx.frames = desc->frames;
        ctx.frame_count = desc->frame_count;
        if (qjs_ctx) {
            jam_qjs_set_active_req(qjs_ctx, &ctx);
        }

        desc->fetch_fn(&ctx);

        /* Drive any suspended async state-machine continuations on the worker loop. */
        int steps = 0;
        while (ctx.has_pending && !ctx.has_exception && steps < 100000) {
            void *frame = ctx.pending_frame;
            JamAsyncResumeFn fn = ctx.pending_fn;
            double val = ctx.pending_val;
            ctx.has_pending = 0;
            ctx.pending_frame = NULL;
            ctx.pending_fn = NULL;
            if (fn) {
                fn(frame, val);
            }
            steps++;
        }

        /* Send RES_HEAD (status u16 + ct_len u16 + ct_bytes) + RES_BODY + STREAM_END. */
        uint8_t res_head[512];
        uint16_t ct_len = ctx.res_ct_len < 500 ? (uint16_t)ctx.res_ct_len : 500;
        encode_u16(res_head + 0, (uint16_t)(ctx.res_status > 0 ? ctx.res_status : 200));
        encode_u16(res_head + 2, ct_len);
        if (ct_len > 0 && ctx.res_ct_ptr) {
            memcpy(res_head + 4, ctx.res_ct_ptr, ct_len);
        }
        uint16_t head_flags = ctx.res_body_len == 0 ? 1u : 0u;
        if (jam_ipc_send_frame(ipc_fd, hdr.stream_id, JAM_OP_RES_HEAD, head_flags, res_head, (uint32_t)(4u + ct_len)) != 0) {
            if (qjs_ctx) {
                jam_qjs_release_request_handles(qjs_ctx);
                jam_qjs_set_active_req(qjs_ctx, NULL);
            }
            jam_arena_reset(arena);
            break;
        }
        if (ctx.res_body_len > 0 && ctx.res_body_ptr) {
            if (jam_ipc_send_frame(ipc_fd, hdr.stream_id, JAM_OP_RES_BODY, 1u, ctx.res_body_ptr, (uint32_t)ctx.res_body_len) != 0) {
                if (qjs_ctx) {
                    jam_qjs_release_request_handles(qjs_ctx);
                    jam_qjs_set_active_req(qjs_ctx, NULL);
                }
                jam_arena_reset(arena);
                break;
            }
        }

        /* Deterministic Tier-3 handle cleanup + O(1) Tier-2 bump arena reset! */
        if (qjs_ctx) {
            jam_qjs_release_request_handles(qjs_ctx);
            jam_qjs_set_active_req(qjs_ctx, NULL);
        }
        jam_arena_reset(arena);
    }

done:
    free(body_buf);
    close(ipc_fd);
    jam_arena_destroy(arena);
    if (qjs_ctx) {
        jam_qjs_context_free(qjs_ctx);
    }
    if (prewarmed_qjs) {
        jam_qjs_runtime_free(prewarmed_qjs);
    }
    _exit(0);
}

/* ---- Zygote fork-server loop ---- */

static void zygote_process_main(int ctrl_fd) {
    /* Reap exited worker grandchildren automatically. */
    signal(SIGCHLD, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);

    /* Pre-warm base runtime + QuickJS-NG pages shared via Copy-on-Write across forks. */
    JamQjsRuntime *prewarmed_qjs = jam_qjs_runtime_new(16u * 1024u * 1024u);
    JamArena *base_arena = jam_arena_create(64u * 1024u, 8u * 1024u * 1024u);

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
            close(ctrl_fd);
            worker_process_main(worker_ipc_fd, so_path, prewarmed_qjs, base_arena);
            _exit(0);
        }
        close(worker_ipc_fd);
        int32_t pid_reply = (int32_t)child;
        if (jam_ipc_write_all(ctrl_fd, &pid_reply, sizeof(pid_reply)) != 0) {
            break;
        }
    }

    close(ctrl_fd);
    jam_arena_destroy(base_arena);
    if (prewarmed_qjs) {
        jam_qjs_runtime_free(prewarmed_qjs);
    }
    _exit(0);
}

/* ---- Host-side Zygote & Worker API ---- */

JamZygote *jam_zygote_start(void) {
    signal(SIGPIPE, SIG_IGN);
    int fds[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) {
        return NULL;
    }
    pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        return NULL;
    }
    if (pid == 0) {
        close(fds[0]);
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
    return w;
}

int32_t jam_worker_pid(const JamWorkerHandle *worker) {
    return worker ? (int32_t)worker->pid : -1;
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

static int send_request_frames(
    int fd,
    uint32_t stream_id,
    const uint8_t *method, size_t method_len,
    const uint8_t *url, size_t url_len,
    const uint8_t *body, size_t body_len
) {
    if (method_len > 64 || url_len > 4096) {
        return -1;
    }
    uint8_t head[4 + 64 + 4096];
    encode_u16(head + 0, (uint16_t)method_len);
    encode_u16(head + 2, (uint16_t)url_len);
    memcpy(head + 4, method, method_len);
    memcpy(head + 4 + method_len, url, url_len);
    uint16_t flags = body_len == 0 ? 1u : 0u;
    if (jam_ipc_send_frame(fd, stream_id, JAM_OP_REQ_HEAD, flags, head, (uint32_t)(4u + method_len + url_len)) != 0) {
        return -2;
    }
    if (body_len > 0 && body) {
        if (jam_ipc_send_frame(fd, stream_id, JAM_OP_REQ_BODY, 0, body, (uint32_t)body_len) != 0) {
            return -3;
        }
        if (jam_ipc_send_frame(fd, stream_id, JAM_OP_STREAM_END, 0, NULL, 0) != 0) {
            return -4;
        }
    }
    return 0;
}

static int recv_response_frames(
    int fd,
    int32_t *out_status,
    uint8_t *out_body, size_t out_body_cap,
    size_t *out_body_len
) {
    JamIpcHeader hdr;
    if (jam_ipc_recv_header(fd, &hdr) != 0 || hdr.opcode != JAM_OP_RES_HEAD || hdr.length < 4 || hdr.length > 1024) {
        return -1;
    }
    uint8_t head[1024];
    if (jam_ipc_read_all(fd, head, hdr.length) != 0) {
        return -2;
    }
    if (out_status) {
        *out_status = (int32_t)decode_u16(head + 0);
    }
    size_t got_body = 0;
    if ((hdr.flags & 1u) == 0) {
        JamIpcHeader bhdr;
        if (jam_ipc_recv_header(fd, &bhdr) != 0 || bhdr.opcode != JAM_OP_RES_BODY) {
            return -3;
        }
        got_body = bhdr.length;
        if (out_body && got_body <= out_body_cap) {
            if (jam_ipc_read_all(fd, out_body, got_body) != 0) {
                return -4;
            }
        } else {
            uint8_t scratch[512];
            size_t left = got_body;
            size_t copied = 0;
            while (left > 0) {
                size_t chunk = left > sizeof(scratch) ? sizeof(scratch) : left;
                if (jam_ipc_read_all(fd, scratch, chunk) != 0) {
                    return -4;
                }
                if (out_body && copied < out_body_cap) {
                    size_t take = out_body_cap - copied;
                    if (take > chunk) {
                        take = chunk;
                    }
                    memcpy(out_body + copied, scratch, take);
                    copied += take;
                }
                left -= chunk;
            }
        }
    }
    if (out_body_len) {
        *out_body_len = got_body;
    }
    return 0;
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
    if (!worker || worker->ipc_fd < 0) {
        return -1;
    }
    if (send_request_frames(worker->ipc_fd, stream_id, method, method_len, url, url_len, body, body_len) != 0) {
        return -2;
    }
    return recv_response_frames(worker->ipc_fd, out_status, out_body, out_body_cap, out_body_len);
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
            if (recv_response_frames(worker->ipc_fd, &status, discard, sizeof(discard), &body_len) != 0) {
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
