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

static void worker_sigalrm_handler(int sig) {
    (void)sig;
    g_worker_interrupt_flag = 1;
}

static void arm_request_timer_ms(uint32_t timeout_ms) {
    struct itimerval it;
    memset(&it, 0, sizeof(it));
    if (timeout_ms > 0) {
        it.it_value.tv_sec = (time_t)(timeout_ms / 1000u);
        it.it_value.tv_usec = (suseconds_t)((timeout_ms % 1000u) * 1000u);
    }
    (void)setitimer(ITIMER_REAL, &it, NULL);
}

static void disarm_request_timer(void) {
    struct itimerval zero;
    memset(&zero, 0, sizeof(zero));
    (void)setitimer(ITIMER_REAL, &zero, NULL);
}

/* ---- Worker process event loop ---- */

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

    /* Step 2: Install SIGALRM preemption handler and apply full OS sandbox lockdown
     * strictly BEFORE any untrusted module init or QuickJS-NG evaluation runs. */
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = worker_sigalrm_handler;
    sa.sa_flags = SA_RESTART;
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

    /* Tiny 4 KiB initial Tier-2 per-request bump arena (grows on demand up to 8 MiB
     * and releases overflow chunks back to 4 KiB on every jam_arena_reset()). */
    JamArena *arena = jam_arena_create(4096u, 8u * 1024u * 1024u);
    if (!arena) {
        _exit(12);
    }

    const JamHostApi *api = jam_host_api_default();
    if (desc->init_fn) {
        desc->init_fn(api);
    }

    /* Pure AOT workers (`JAM_WORKER_FLAG_PURE_AOT`) never allocate a QuickJS-NG runtime or
     * context (zero JS heap pages!). Hybrid/fallback workers construct a fresh JSRuntime +
     * JSContext strictly AFTER fork() so every sibling tenant receives independent OS CSPRNG
     * entropy and zero cross-tenant HashDoS seed leakage, loading precompiled bytecode when
     * `JAM_WORKER_FLAG_HAS_BYTECODE` is set. */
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

    /* Return freed dlopen/init scratch pages immediately before serving traffic. */
    trim_heap_pages();

    /* Reusable scratch buffers for decoding one incoming request frame. */
    uint8_t head_buf[8192];
    uint8_t *body_buf = NULL;
    size_t body_cap = 0;
    int is_first_req = 1;
    uint32_t default_timeout_ms = 0;

    for (;;) {
        JamIpcHeader hdr;
        if (jam_ipc_recv_header(ipc_fd, &hdr) != 0) {
            break;
        }
        if (hdr.opcode == JAM_OP_SHUTDOWN) {
            break;
        }
        if (hdr.opcode == JAM_OP_SET_LIMITS) {
            if (hdr.length == 16u) {
                uint8_t lbuf[16];
                if (jam_ipc_read_all(ipc_fd, lbuf, 16u) != 0) {
                    break;
                }
                default_timeout_ms = decode_u32(lbuf + 0);
                uint32_t qjs_kb = decode_u32(lbuf + 4);
                uint32_t arena_kb = decode_u32(lbuf + 8);
                if (qjs_kb > 0 && qjs_rt) {
                    jam_qjs_set_memory_limit(qjs_rt, (uint64_t)qjs_kb * 1024ull);
                }
                if (arena_kb > 0) {
                    jam_arena_set_max_bytes(arena, (size_t)arena_kb * 1024u);
                }
                if (jam_ipc_send_frame(ipc_fd, hdr.stream_id, JAM_OP_PONG, 0, NULL, 0) != 0) {
                    break;
                }
            }
            continue;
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
        uint32_t base_len = (uint32_t)(4u + method_len + url_len);
        if (base_len > hdr.length) {
            break;
        }
        uint32_t req_timeout_ms = default_timeout_ms;
        if ((hdr.flags & JAM_REQ_FLAG_HAS_TIMEOUT) != 0 && base_len + 4u <= hdr.length) {
            req_timeout_ms = decode_u32(head_buf + base_len);
        }
        const uint8_t *method_ptr = head_buf + 4;
        const uint8_t *url_ptr = head_buf + 4 + method_len;

        size_t body_len = 0;
        /* Read optional REQ_BODY frames until STREAM_END. */
        if ((hdr.flags & JAM_REQ_FLAG_NO_BODY) == 0) {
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

        /* Execute AOT async fetch(req) inside Tier-2 per-request bump arena
         * armed with the monotonic preemption interrupt flag & deadline timer. */
        g_worker_interrupt_flag = 0;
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
        ctx.interrupt_flag = &g_worker_interrupt_flag;
        if (qjs_ctx) {
            jam_qjs_set_active_req(qjs_ctx, &ctx);
        }

        if (req_timeout_ms > 0) {
            arm_request_timer_ms(req_timeout_ms);
        }

        desc->fetch_fn(&ctx);

        /* Drive any suspended async state-machine continuations on the worker loop. */
        int steps = 0;
        while (ctx.has_pending && !ctx.has_exception && !ctx.is_timeout && g_worker_interrupt_flag == 0 && steps < 100000) {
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

        if (req_timeout_ms > 0) {
            disarm_request_timer();
        }
        /* Guarantee catch-proof 408 timeout or 507 arena OOM response even if user code
         * exited early without setting a response. */
        if ((g_worker_interrupt_flag != 0 || ctx.is_timeout) && ctx.res_status != 408) {
            api->throw_timeout(&ctx);
        } else if (jam_arena_oom(arena) && !ctx.is_timeout && ctx.res_status != 507) {
            static const char kArenaOom[] = "JamMemoryLimitError: per-request arena limit exceeded";
            ctx.res_status = 507;
            ctx.res_body_ptr = (const uint8_t *)kArenaOom;
            ctx.res_body_len = sizeof(kArenaOom) - 1;
            ctx.res_ct_ptr = (const uint8_t *)"text/plain; charset=utf-8";
            ctx.res_ct_len = 25;
            ctx.res_ready = 1;
        }
        g_worker_interrupt_flag = 0;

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
        if (is_first_req) {
            /* Response #1 has already been flushed: compact cold-start GC garbage,
             * drop temporary request-body buffer, and return freed pages to the OS. */
            is_first_req = 0;
            if (body_buf) {
                free(body_buf);
                body_buf = NULL;
                body_cap = 0;
            }
            if (qjs_ctx) {
                jam_qjs_run_gc(qjs_ctx);
            }
            trim_heap_pages();
        }
    }

done:
    free(body_buf);
    close(ipc_fd);
    jam_arena_destroy(arena);
    if (qjs_ctx) {
        jam_qjs_context_free(qjs_ctx);
    }
    if (qjs_rt) {
        jam_qjs_runtime_free(qjs_rt);
    }
    _exit(0);
}

/* ---- Zygote fork-server loop ---- */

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

static int send_request_frames_ex(
    int fd,
    uint32_t stream_id,
    const uint8_t *method, size_t method_len,
    const uint8_t *url, size_t url_len,
    const uint8_t *body, size_t body_len,
    uint32_t soft_timeout_ms
) {
    if (method_len > 64 || url_len > 4096) {
        return -1;
    }
    uint8_t head[4 + 64 + 4096 + 4];
    encode_u16(head + 0, (uint16_t)method_len);
    encode_u16(head + 2, (uint16_t)url_len);
    memcpy(head + 4, method, method_len);
    memcpy(head + 4 + method_len, url, url_len);
    uint32_t head_len = (uint32_t)(4u + method_len + url_len);
    uint16_t flags = body_len == 0 ? JAM_REQ_FLAG_NO_BODY : 0u;
    if (soft_timeout_ms > 0) {
        flags |= JAM_REQ_FLAG_HAS_TIMEOUT;
        encode_u32(head + head_len, soft_timeout_ms);
        head_len += 4u;
    }
    if (jam_ipc_send_frame(fd, stream_id, JAM_OP_REQ_HEAD, flags, head, head_len) != 0) {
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

static int send_request_frames(
    int fd,
    uint32_t stream_id,
    const uint8_t *method, size_t method_len,
    const uint8_t *url, size_t url_len,
    const uint8_t *body, size_t body_len
) {
    return send_request_frames_ex(fd, stream_id, method, method_len, url, url_len, body, body_len, 0u);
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

static int wait_readable_timeout(int fd, uint32_t timeout_ms) {
    uint64_t deadline = jam_now_ns() + (uint64_t)timeout_ms * 1000000ull;
    for (;;) {
        uint64_t now = jam_now_ns();
        if (now >= deadline) {
            return 0; /* timed out */
        }
        int rem_ms = (int)((deadline - now + 999999ull) / 1000000ull);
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
            return 0; /* timed out */
        }
        return 1; /* readable / hup */
    }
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
    if (!worker || worker->ipc_fd < 0) {
        return -1;
    }
    if (send_request_frames_ex(
            worker->ipc_fd, stream_id, method, method_len, url, url_len,
            body, body_len, soft_timeout_ms
        ) != 0) {
        return -2;
    }
    uint32_t watchdog = host_watchdog_ms;
    if (watchdog == 0 && soft_timeout_ms > 0) {
        watchdog = soft_timeout_ms + 300u;
    }
    if (watchdog > 0) {
        int ready = wait_readable_timeout(worker->ipc_fd, watchdog);
        if (ready == 0) {
            /* Belt-and-suspenders host watchdog SIGKILL backstop: kill the worker's
             * entire process group immediately so an uncooperative worker cannot hang the host. */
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
        if (ready < 0) {
            return -3;
        }
    }
    return recv_response_frames(worker->ipc_fd, out_status, out_body, out_body_cap, out_body_len);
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
