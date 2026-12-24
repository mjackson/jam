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

#define JAM_SPAWN_PATH_MAX 512u
#define JAM_ZYGOTE_INHERITED_FD 3
#define JAM_ARENA_POOL_MAX 4u

static int g_zygote_reexec_enabled = 0;
static volatile uint8_t g_worker_interrupt_flag = 0;

void jam_zygote_enable_reexec(void) {
    g_zygote_reexec_enabled = 1;
}

static void trim_heap_pages(void) {
#if !defined(JAM_HAS_ASAN)
#if defined(__APPLE__)
    if (g_zygote_reexec_enabled) (void)malloc_zone_pressure_relief(NULL, 0);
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

static void arm_itimer_ms(int is_virtual, uint32_t timeout_ms) {
    struct itimerval it;
    memset(&it, 0, sizeof(it));
    if (timeout_ms > 0) {
        it.it_value.tv_sec = (time_t)(timeout_ms / 1000u);
        it.it_value.tv_usec = (suseconds_t)((timeout_ms % 1000u) * 1000u);
    }
    (void)setitimer(is_virtual ? ITIMER_VIRTUAL : ITIMER_REAL, &it, NULL);
}

static int arm_stream_timers(
    uint32_t cpu_budget_ms,
    uint64_t cpu_used_ns,
    uint64_t wall_deadline_ns,
    uint64_t *out_cpu_start_ns
) {
    g_worker_interrupt_flag = 0;
    *out_cpu_start_ns = jam_cpu_now_ns();
    if (wall_deadline_ns > 0) {
        uint64_t now = jam_now_ns();
        if (now >= wall_deadline_ns) {
            g_worker_interrupt_flag = 1;
            return -1;
        }
        uint64_t rem_ns = wall_deadline_ns - now;
        uint64_t rem_ms64 = (rem_ns + 999999ull) / 1000000ull;
        if (rem_ms64 == 0) rem_ms64 = 1;
        if (rem_ms64 > 600000ull) rem_ms64 = 600000ull;
        arm_itimer_ms(0, (uint32_t)rem_ms64);
    }
    if (cpu_budget_ms == 0) {
        return 0;
    }
    uint64_t budget_ns = (uint64_t)cpu_budget_ms * 1000000ull;
    if (cpu_used_ns >= budget_ns) {
        if (wall_deadline_ns > 0) {
            arm_itimer_ms(0, 0);
        }
        g_worker_interrupt_flag = 1;
        return -1;
    }
    uint64_t rem_ns = budget_ns - cpu_used_ns;
    uint32_t rem_ms = (uint32_t)((rem_ns + 999999ull) / 1000000ull);
    if (rem_ms == 0) rem_ms = 1;
    arm_itimer_ms(1, rem_ms);
    return 0;
}

static uint64_t disarm_stream_timers(
    uint32_t cpu_budget_ms,
    uint64_t cpu_used_ns,
    uint64_t wall_deadline_ns,
    uint64_t cpu_start_ns
) {
    if (cpu_budget_ms > 0) {
        arm_itimer_ms(1, 0);
    }
    if (wall_deadline_ns > 0) {
        arm_itimer_ms(0, 0);
    }
    uint64_t cpu_end_ns = jam_cpu_now_ns();
    uint64_t next_used = cpu_used_ns;
    if (cpu_end_ns > cpu_start_ns) {
        next_used += (cpu_end_ns - cpu_start_ns);
    }
    if (cpu_budget_ms > 0 && next_used >= (uint64_t)cpu_budget_ms * 1000000ull) {
        g_worker_interrupt_flag = 1;
    }
    if (wall_deadline_ns > 0 && jam_now_ns() >= wall_deadline_ns) {
        g_worker_interrupt_flag = 1;
    }
    return next_used;
}

/* ---- Zygote OS syscall wrappers ---- */

static int resolve_self_exe(char *buf, size_t cap) {
#if defined(__APPLE__)
    uint32_t sz = (uint32_t)cap;
    return _NSGetExecutablePath(buf, &sz) == 0 ? 0 : -1;
#elif defined(__linux__)
    ssize_t n = readlink("/proc/self/exe", buf, cap - 1u);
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

int32_t jam_zygote_prepare_reexec_fd(void) {
    (void)fcntl(JAM_ZYGOTE_INHERITED_FD, F_SETFD, FD_CLOEXEC);
    return JAM_ZYGOTE_INHERITED_FD;
}

static void close_fds_except2(int keep_fd1, int keep_fd2) {
    long max_fd = sysconf(_SC_OPEN_MAX);
    if (max_fd < 256 || max_fd > 4096) {
        max_fd = 1024;
    }
    for (int fd = 3; fd < (int)max_fd; fd++) {
        if (fd != keep_fd1 && fd != keep_fd2) {
            close(fd);
        }
    }
}

static void close_fds_except(int keep_fd) {
    close_fds_except2(keep_fd, -1);
}

int32_t jam_zygote_start_or_child(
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
    (void)fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    (void)fcntl(fds[1], F_SETFD, FD_CLOEXEC);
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
            close_fds_except(JAM_ZYGOTE_INHERITED_FD);
            char *argv[] = { "jam-zygote", "--jam-internal-zygote", NULL };
            char *envp[] = { NULL };
            execve(exe_path, argv, envp);
            _exit(127);
        }
        close_fds_except(fds[1]);
        *out_ctrl_fd = (int32_t)fds[1];
        *out_pid = 0;
        return 1;
    }
    close(fds[1]);
    *out_ctrl_fd = (int32_t)fds[0];
    *out_pid = (int32_t)pid;
    return 0;
}

int32_t jam_zygote_harden_self(int32_t *out_has_ns, size_t out_cap) {
    if (!out_has_ns || out_cap < 1u) {
        return -1;
    }
    signal(SIGCHLD, SIG_IGN);
    signal(SIGPIPE, SIG_IGN);
    struct rlimit zero_lim;
    zero_lim.rlim_cur = 0;
    zero_lim.rlim_max = 0;
    (void)setrlimit(RLIMIT_CORE, &zero_lim);
    signal(SIGXFSZ, SIG_IGN);
    (void)setrlimit(RLIMIT_FSIZE, &zero_lim);
#if defined(__linux__)
    (void)prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
#endif
    int32_t has_ns = 0;
    (void)jam_sandbox_apply_zygote(&has_ns);
    *out_has_ns = has_ns;
    trim_heap_before_fork();
    return 0;
}

int32_t jam_zygote_recv_spawn_req(
    int32_t ctrl_fd,
    int32_t *out_ipc_fd, size_t out_ipc_cap,
    int32_t *out_artifact_fd, size_t out_artifact_cap,
    uint8_t *out_path, size_t out_path_cap
) {
    if (!out_ipc_fd || out_ipc_cap < 1u || !out_artifact_fd || out_artifact_cap < 1u
        || !out_path || out_path_cap < JAM_SPAWN_PATH_MAX) {
        return -1;
    }
    *out_ipc_fd = -1;
    *out_artifact_fd = -1;
    struct pollfd pfd;
    pfd.fd = ctrl_fd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    for (;;) {
        int n = poll(&pfd, 1, -1);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -2;
        }
        if ((pfd.revents & (POLLIN | POLLHUP | POLLERR)) != 0) {
            break;
        }
        return -3;
    }
    memset(out_path, 0, JAM_SPAWN_PATH_MAX);
    int worker_ipc_fd = -1;
    int artifact_fd = -1;
    if (jam_os_recv_fds(ctrl_fd, &worker_ipc_fd, &artifact_fd, out_path, JAM_SPAWN_PATH_MAX) != 0) {
        return -4;
    }
    out_path[JAM_SPAWN_PATH_MAX - 1u] = '\0';
    *out_ipc_fd = (int32_t)worker_ipc_fd;
    *out_artifact_fd = (int32_t)artifact_fd;
    return (int32_t)strlen((const char *)out_path);
}

int32_t jam_zygote_fork_worker(int32_t ctrl_fd, int32_t worker_ipc_fd, int32_t artifact_fd) {
    pid_t zygote_pid = getpid();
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
        close_fds_except2(worker_ipc_fd, artifact_fd);
        return 0;
    }
    if (child > 0) {
        (void)setpgid(child, child);
    }
    close(worker_ipc_fd);
    if (artifact_fd >= 0) {
        close(artifact_fd);
    }
    int32_t pid_reply = (int32_t)child;
    if (jam_os_write_all_blocking(ctrl_fd, &pid_reply, sizeof(pid_reply)) != 0) {
        return -1;
    }
    return 1;
}

void jam_zygote_exit(int32_t code) {
    _exit(code);
}

/* ---- Worker C-ABI runtime & per-slot execution primitives ---- */

typedef struct JamWorkerSlotC {
    JamArena *arena;
    JamRequestCtx ctx;
} JamWorkerSlotC;

struct JamWorkerRt {
    const JamWorkerDescriptor *desc;
    const JamHostApi *api;
    JamQjsRuntime *qjs_rt;
    JamQjsContext *qjs_ctx;
    JamArena *arena_pool[JAM_ARENA_POOL_MAX];
    size_t arena_pool_len;
    size_t arena_max_bytes;
    JamWorkerSlotC slots[JAM_IPC_MAX_CONCURRENT_STREAMS];
};

static JamArena *rt_acquire_arena(JamWorkerRt *rt) {
    if (rt->arena_pool_len > 0) {
        JamArena *a = rt->arena_pool[--rt->arena_pool_len];
        jam_arena_set_max_bytes(a, rt->arena_max_bytes);
        jam_arena_reset(a);
        return a;
    }
    return jam_arena_create(4096u, rt->arena_max_bytes);
}

static void rt_release_arena(JamWorkerRt *rt, JamArena *a) {
    if (!a) return;
    jam_arena_reset(a);
    if (rt->arena_pool_len < JAM_ARENA_POOL_MAX) {
        rt->arena_pool[rt->arena_pool_len++] = a;
    } else {
        jam_arena_destroy(a);
    }
}

JamWorkerRt *jam_worker_rt_open(
    int32_t ipc_fd,
    int32_t artifact_fd,
    const uint8_t *so_path, size_t so_path_len,
    int32_t zygote_has_ns
) {
    if (!so_path || so_path_len == 0 || so_path_len >= JAM_SPAWN_PATH_MAX) {
        if (artifact_fd >= 0) close(artifact_fd);
        return NULL;
    }
    char path_cstr[JAM_SPAWN_PATH_MAX];
    memcpy(path_cstr, so_path, so_path_len);
    path_cstr[so_path_len] = '\0';

    void *handle = NULL;
#if defined(__linux__)
    if (artifact_fd >= 0) {
        /* Temporarily restore dumpable so /proc/self/fd/<fd> is accessible even under
         * non-root PR_SET_DUMPABLE=0, then immediately re-lock before running any user code. */
        (void)prctl(PR_SET_DUMPABLE, 1, 0, 0, 0);
        char fd_path[64];
        snprintf(fd_path, sizeof(fd_path), "/proc/self/fd/%d", (int)artifact_fd);
        handle = dlopen(fd_path, RTLD_NOW | RTLD_LOCAL);
        (void)prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
        close(artifact_fd);
        if (!handle) {
            fprintf(stderr, "jam worker: dlopen(%s) failed: %s\n", fd_path, dlerror());
            return NULL;
        }
    }
#endif
    if (!handle) {
        if (artifact_fd >= 0) {
            close(artifact_fd);
        }
        handle = dlopen(path_cstr, RTLD_NOW | RTLD_LOCAL);
        if (!handle) {
            fprintf(stderr, "jam worker: dlopen(%s) failed: %s\n", path_cstr, dlerror());
            return NULL;
        }
    }
    const JamWorkerDescriptor *desc = (const JamWorkerDescriptor *)dlsym(handle, "jam_worker_descriptor");
    if (!desc || desc->abi_version != JAM_AOT_ABI_VERSION || !desc->fetch_fn) {
        fprintf(stderr, "jam worker: invalid jam_worker_descriptor in %s\n", path_cstr);
        return NULL;
    }

    int flags = fcntl(ipc_fd, F_GETFL, 0);
    if (flags >= 0) {
        (void)fcntl(ipc_fd, F_SETFL, flags | O_NONBLOCK);
    }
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
    sb_cfg.enable_seccomp = 1;
    sb_cfg.enable_mdwe = 1;
    int32_t worker_posture = JAM_SANDBOX_PROCESS_ONLY;
    if (jam_sandbox_apply_worker(&sb_cfg, zygote_has_ns, &worker_posture) != 0) {
        fprintf(stderr, "jam worker: sandbox lockdown failed\n");
        return NULL;
    }

    JamWorkerRt *rt = (JamWorkerRt *)calloc(1, sizeof(JamWorkerRt));
    if (!rt) {
        return NULL;
    }
    rt->desc = desc;
    rt->api = jam_host_api_default();
    rt->arena_max_bytes = 8u * 1024u * 1024u;

    JamArena *initial_arena = jam_arena_create(4096u, rt->arena_max_bytes);
    if (!initial_arena) {
        free(rt);
        return NULL;
    }
    rt->arena_pool[0] = initial_arena;
    rt->arena_pool_len = 1;

    if (desc->init_fn) {
        desc->init_fn(rt->api);
    }

    int pure_aot = (desc->flags & JAM_WORKER_FLAG_PURE_AOT) != 0
        && desc->fallback_js_len == 0
        && desc->qjs_thunk_count == 0;
    if (!pure_aot) {
        rt->qjs_rt = jam_qjs_runtime_new(16u * 1024u * 1024u);
        rt->qjs_ctx = rt->qjs_rt ? jam_qjs_context_new(rt->qjs_rt) : NULL;
        if (!rt->qjs_ctx) {
            jam_worker_rt_close(rt, -1);
            return NULL;
        }
        if (desc->qjs_thunks && desc->qjs_thunk_count > 0) {
            for (uint32_t i = 0; i < desc->qjs_thunk_count; i++) {
                if (jam_qjs_register_thunk(rt->qjs_ctx, &desc->qjs_thunks[i]) != 0) {
                    jam_worker_rt_close(rt, -1);
                    return NULL;
                }
            }
        }
        if (desc->fallback_js && desc->fallback_js_len > 0) {
            int32_t lrc = ((desc->flags & JAM_WORKER_FLAG_HAS_BYTECODE) != 0)
                ? jam_qjs_load_bytecode(rt->qjs_ctx, (const uint8_t *)desc->fallback_js, (size_t)desc->fallback_js_len)
                : jam_qjs_load_script(rt->qjs_ctx, desc->fallback_js, (size_t)desc->fallback_js_len, "<jam:bundle>");
            if (lrc != 0) {
                jam_worker_rt_close(rt, -1);
                return NULL;
            }
        }
    }
    trim_heap_pages();
    return rt;
}

void jam_worker_rt_close(JamWorkerRt *rt, int32_t ipc_fd) {
    if (rt) {
        for (size_t i = 0; i < JAM_IPC_MAX_CONCURRENT_STREAMS; i++) {
            if (rt->slots[i].arena) {
                rt_release_arena(rt, rt->slots[i].arena);
                rt->slots[i].arena = NULL;
            }
        }
        for (size_t i = 0; i < rt->arena_pool_len; i++) {
            jam_arena_destroy(rt->arena_pool[i]);
        }
        if (rt->qjs_ctx) jam_qjs_context_free(rt->qjs_ctx);
        if (rt->qjs_rt) jam_qjs_runtime_free(rt->qjs_rt);
        free(rt);
    }
    if (ipc_fd >= 0) {
        close(ipc_fd);
    }
}

int32_t jam_worker_rt_has_qjs(const JamWorkerRt *rt) {
    return (rt && rt->qjs_ctx) ? 1 : 0;
}

void jam_worker_rt_set_limits(JamWorkerRt *rt, uint32_t qjs_kb, uint32_t arena_kb) {
    if (!rt) return;
    if (qjs_kb > 0 && rt->qjs_rt) {
        jam_qjs_set_memory_limit(rt->qjs_rt, (uint64_t)qjs_kb * 1024ull);
    }
    if (arena_kb > 0) {
        rt->arena_max_bytes = (size_t)arena_kb * 1024u;
        for (size_t i = 0; i < rt->arena_pool_len; i++) {
            jam_arena_set_max_bytes(rt->arena_pool[i], rt->arena_max_bytes);
        }
        for (size_t i = 0; i < JAM_IPC_MAX_CONCURRENT_STREAMS; i++) {
            if (rt->slots[i].arena) {
                jam_arena_set_max_bytes(rt->slots[i].arena, rt->arena_max_bytes);
            }
        }
    }
}

void jam_worker_rt_trim_after_first_req(JamWorkerRt *rt) {
    if (rt && rt->qjs_ctx) {
        jam_qjs_run_gc(rt->qjs_ctx);
    }
    trim_heap_pages();
}

int32_t jam_worker_slot_init(
    JamWorkerRt *rt,
    uint32_t slot_idx,
    uint32_t stream_id,
    const uint8_t *method, size_t method_len,
    const uint8_t *url, size_t url_len
) {
    if (!rt || slot_idx >= JAM_IPC_MAX_CONCURRENT_STREAMS) {
        return -1;
    }
    JamWorkerSlotC *sc = &rt->slots[slot_idx];
    if (sc->arena) {
        rt_release_arena(rt, sc->arena);
        sc->arena = NULL;
    }
    sc->arena = rt_acquire_arena(rt);
    if (!sc->arena) {
        return -2;
    }
    if (!method) method_len = 0;
    if (!url) url_len = 0;
    uint8_t *mcopy = method_len > 0 ? (uint8_t *)jam_arena_alloc(sc->arena, method_len, 1) : (uint8_t *)"";
    uint8_t *ucopy = url_len > 0 ? (uint8_t *)jam_arena_alloc(sc->arena, url_len, 1) : (uint8_t *)"";
    if ((method_len > 0 && !mcopy) || (url_len > 0 && !ucopy)) {
        rt_release_arena(rt, sc->arena);
        sc->arena = NULL;
        return -3;
    }
    if (method_len > 0) memcpy(mcopy, method, method_len);
    if (url_len > 0) memcpy(ucopy, url, url_len);

    memset(&sc->ctx, 0, sizeof(sc->ctx));
    sc->ctx.arena = sc->arena;
    sc->ctx.api = rt->api;
    sc->ctx.method_ptr = mcopy;
    sc->ctx.method_len = method_len;
    sc->ctx.url_ptr = ucopy;
    sc->ctx.url_len = url_len;
    sc->ctx.body_ptr = (const uint8_t *)"";
    sc->ctx.body_len = 0;
    sc->ctx.res_status = 200;
    sc->ctx.qjs_ctx = rt->qjs_ctx;
    sc->ctx.frames = rt->desc->frames;
    sc->ctx.frame_count = rt->desc->frame_count;
    sc->ctx.interrupt_flag = &g_worker_interrupt_flag;
    sc->ctx.stream_id = stream_id;
    return 0;
}

int32_t jam_worker_slot_exec_sync(
    JamWorkerRt *rt,
    uint32_t slot_idx,
    const uint8_t *body, size_t body_len,
    uint32_t cpu_budget_ms,
    uint64_t cpu_used_ns,
    uint64_t wall_deadline_ns,
    uint64_t *out_cpu_used_ns, size_t out_cpu_cap
) {
    if (!rt || slot_idx >= JAM_IPC_MAX_CONCURRENT_STREAMS || !out_cpu_used_ns || out_cpu_cap < 1u) {
        return -1;
    }
    JamWorkerSlotC *sc = &rt->slots[slot_idx];
    sc->ctx.body_ptr = (body && body_len > 0) ? body : (const uint8_t *)"";
    sc->ctx.body_len = (body && body_len > 0) ? body_len : 0u;
    if (rt->qjs_ctx) {
        jam_qjs_set_active_req(rt->qjs_ctx, &sc->ctx);
    }

    uint64_t cpu_start_ns = 0;
    if (arm_stream_timers(cpu_budget_ms, cpu_used_ns, wall_deadline_ns, &cpu_start_ns) != 0) {
        *out_cpu_used_ns = cpu_used_ns;
        if (rt->qjs_ctx) jam_qjs_set_active_req(rt->qjs_ctx, NULL);
        rt->api->throw_timeout(&sc->ctx);
        return 2;
    }

    rt->desc->fetch_fn(&sc->ctx);

    int steps = 0;
    while (sc->ctx.has_pending && !sc->ctx.has_exception && !sc->ctx.is_timeout
           && g_worker_interrupt_flag == 0 && steps < 100000) {
        void *frame = sc->ctx.pending_frame;
        JamAsyncResumeFn fn = sc->ctx.pending_fn;
        uint32_t tag = sc->ctx.pending_tag;
        uint64_t lo = sc->ctx.pending_lo;
        uint64_t hi = sc->ctx.pending_hi;
        sc->ctx.has_pending = 0;
        sc->ctx.pending_frame = NULL;
        sc->ctx.pending_fn = NULL;
        if (fn) fn(frame, tag, lo, hi);
        steps++;
    }
    if (sc->ctx.has_pending && !sc->ctx.has_exception && !sc->ctx.is_timeout
        && g_worker_interrupt_flag == 0) {
        static const char kStepCap[] = "JamRuntimeError: async coroutine exceeded synchronous resume step limit";
        sc->ctx.has_pending = 0;
        sc->ctx.pending_frame = NULL;
        sc->ctx.pending_fn = NULL;
        rt->api->throw_error(&sc->ctx, (const uint8_t *)kStepCap, sizeof(kStepCap) - 1u);
    }

    *out_cpu_used_ns = disarm_stream_timers(cpu_budget_ms, cpu_used_ns, wall_deadline_ns, cpu_start_ns);
    if (rt->qjs_ctx) {
        jam_qjs_set_active_req(rt->qjs_ctx, NULL);
    }
    if (g_worker_interrupt_flag != 0 || sc->ctx.is_timeout) {
        if (rt->qjs_ctx) jam_qjs_cancel_stream(rt->qjs_ctx, sc->ctx.stream_id);
        rt->api->throw_timeout(&sc->ctx);
        return 2;
    }
    if (sc->ctx.async_pending && !sc->ctx.res_ready && !sc->ctx.has_exception) {
        return 1;
    }
    return 0;
}

void jam_worker_slot_force_timeout(JamWorkerRt *rt, uint32_t slot_idx, uint32_t stream_id) {
    if (!rt || slot_idx >= JAM_IPC_MAX_CONCURRENT_STREAMS) return;
    if (rt->qjs_ctx) {
        jam_qjs_cancel_stream(rt->qjs_ctx, stream_id);
    }
    rt->api->throw_timeout(&rt->slots[slot_idx].ctx);
}

int32_t jam_worker_slot_prepare_response(
    JamWorkerRt *rt,
    uint32_t slot_idx,
    uint32_t stream_id,
    int32_t any_other_suspended,
    uint16_t *out_status, size_t out_status_cap,
    uint8_t *out_ct, size_t out_ct_cap,
    uint16_t *out_ct_len, size_t out_ct_len_cap,
    uint64_t *out_body_len, size_t out_body_len_cap,
    int32_t *out_poisoned, size_t out_poisoned_cap
) {
    if (!rt || slot_idx >= JAM_IPC_MAX_CONCURRENT_STREAMS
        || !out_status || out_status_cap < 1u
        || !out_ct || out_ct_cap < 500u
        || !out_ct_len || out_ct_len_cap < 1u
        || !out_body_len || out_body_len_cap < 1u
        || !out_poisoned || out_poisoned_cap < 1u) {
        return -1;
    }
    JamWorkerSlotC *sc = &rt->slots[slot_idx];
    *out_poisoned = 0;
    if (rt->qjs_ctx) {
        jam_qjs_cancel_stream(rt->qjs_ctx, stream_id);
        if (!any_other_suspended && jam_qjs_has_pending_jobs(rt->qjs_ctx)) {
            *out_poisoned = 1;
        }
    }
    if ((g_worker_interrupt_flag != 0 || sc->ctx.is_timeout) && sc->ctx.res_status != 408) {
        rt->api->throw_timeout(&sc->ctx);
    } else if (sc->arena && jam_arena_oom(sc->arena) && !sc->ctx.is_timeout && sc->ctx.res_status != 507) {
        static const char kArenaOom[] = "JamMemoryLimitError: per-request arena limit exceeded";
        sc->ctx.res_status = 507;
        sc->ctx.res_body_ptr = (const uint8_t *)kArenaOom;
        sc->ctx.res_body_len = sizeof(kArenaOom) - 1u;
        sc->ctx.res_ct_ptr = (const uint8_t *)"text/plain; charset=utf-8";
        sc->ctx.res_ct_len = 25u;
        sc->ctx.res_ready = 1;
    }
    g_worker_interrupt_flag = 0;

    uint64_t eff_body_len = (sc->ctx.res_body_ptr != NULL && sc->ctx.res_body_len > 0)
        ? sc->ctx.res_body_len
        : 0ull;
    if (eff_body_len > JAM_IPC_MAX_BODY_BYTES) {
        static const char kBodyTooBig[] = "JamMemoryLimitError: response body exceeds IPC limit";
        sc->ctx.res_status = 507;
        sc->ctx.res_body_ptr = (const uint8_t *)kBodyTooBig;
        sc->ctx.res_body_len = sizeof(kBodyTooBig) - 1u;
        sc->ctx.res_ct_ptr = (const uint8_t *)"text/plain; charset=utf-8";
        sc->ctx.res_ct_len = 25u;
        eff_body_len = sc->ctx.res_body_len;
    }
    sc->ctx.res_body_len = eff_body_len;

    int32_t st_val = sc->ctx.res_status;
    if (st_val < 100 || st_val > 599) {
        st_val = 200;
    }
    *out_status = (uint16_t)st_val;
    uint16_t ct_len = sc->ctx.res_ct_len < 500u ? (uint16_t)sc->ctx.res_ct_len : 500u;
    if (ct_len > 0 && sc->ctx.res_ct_ptr) {
        memcpy(out_ct, sc->ctx.res_ct_ptr, ct_len);
    }
    *out_ct_len = ct_len;
    *out_body_len = eff_body_len;
    return 0;
}

uint64_t jam_worker_slot_copy_body(
    const JamWorkerRt *rt,
    uint32_t slot_idx,
    uint64_t offset,
    uint8_t *out_buf, size_t out_cap
) {
    if (!rt || slot_idx >= JAM_IPC_MAX_CONCURRENT_STREAMS || !out_buf || out_cap == 0) {
        return 0;
    }
    const JamRequestCtx *ctx = &rt->slots[slot_idx].ctx;
    if (!ctx->res_body_ptr || offset >= ctx->res_body_len) {
        return 0;
    }
    uint64_t rem = ctx->res_body_len - offset;
    size_t take = rem < (uint64_t)out_cap ? (size_t)rem : out_cap;
    memcpy(out_buf, ctx->res_body_ptr + offset, take);
    return (uint64_t)take;
}

void jam_worker_slot_finish(JamWorkerRt *rt, uint32_t slot_idx, uint32_t stream_id) {
    if (!rt || slot_idx >= JAM_IPC_MAX_CONCURRENT_STREAMS) return;
    if (rt->qjs_ctx) {
        jam_qjs_cancel_stream(rt->qjs_ctx, stream_id);
        jam_qjs_set_active_req(rt->qjs_ctx, NULL);
    }
    JamWorkerSlotC *sc = &rt->slots[slot_idx];
    rt_release_arena(rt, sc->arena);
    sc->arena = NULL;
    memset(&sc->ctx, 0, sizeof(sc->ctx));
}

int32_t jam_worker_qjs_has_pending_jobs(const JamWorkerRt *rt) {
    return (rt && rt->qjs_ctx) ? jam_qjs_has_pending_jobs(rt->qjs_ctx) : 0;
}

uint64_t jam_worker_qjs_next_timer_ns(const JamWorkerRt *rt) {
    return (rt && rt->qjs_ctx) ? jam_qjs_next_timer_ns(rt->qjs_ctx) : UINT64_MAX;
}

int32_t jam_worker_qjs_has_due_timer(
    const JamWorkerRt *rt,
    uint64_t now_ns,
    uint32_t *out_sid, size_t out_sid_cap
) {
    if (!rt || !rt->qjs_ctx || !out_sid || out_sid_cap < 1u) {
        return 0;
    }
    return jam_qjs_has_due_timer(rt->qjs_ctx, now_ns, out_sid);
}

static int32_t run_qjs_step(
    JamWorkerRt *rt,
    int32_t slot_idx,
    int is_timer,
    uint64_t now_ns,
    uint32_t cpu_budget_ms,
    uint64_t cpu_used_ns,
    uint64_t wall_deadline_ns,
    uint32_t default_cpu_ms,
    uint64_t *out_cpu_used_ns, size_t out_cpu_cap
) {
    if (!rt || !rt->qjs_ctx || !out_cpu_used_ns || out_cpu_cap < 1u) return 0;
    if (slot_idx >= 0 && (uint32_t)slot_idx < JAM_IPC_MAX_CONCURRENT_STREAMS) {
        JamWorkerSlotC *sc = &rt->slots[slot_idx];
        uint64_t cpu_start_ns = 0;
        if (arm_stream_timers(cpu_budget_ms, cpu_used_ns, wall_deadline_ns, &cpu_start_ns) != 0) {
            *out_cpu_used_ns = cpu_used_ns;
            return 1;
        }
        if (is_timer) jam_qjs_run_next_due_timer(rt->qjs_ctx, now_ns, &sc->ctx);
        else jam_qjs_pump_pending_jobs(rt->qjs_ctx, &sc->ctx);
        *out_cpu_used_ns = disarm_stream_timers(cpu_budget_ms, cpu_used_ns, wall_deadline_ns, cpu_start_ns);
        if (g_worker_interrupt_flag != 0 || sc->ctx.is_timeout) return 1;
        return sc->ctx.has_exception ? 2 : 0;
    }
    JamRequestCtx orphan_ctx;
    memset(&orphan_ctx, 0, sizeof(orphan_ctx));
    orphan_ctx.api = rt->api;
    orphan_ctx.interrupt_flag = &g_worker_interrupt_flag;
    g_worker_interrupt_flag = 0;
    arm_itimer_ms(1, default_cpu_ms > 0 ? default_cpu_ms : (is_timer ? 250u : 100u));
    if (is_timer) jam_qjs_run_next_due_timer(rt->qjs_ctx, now_ns, &orphan_ctx);
    else jam_qjs_pump_pending_jobs(rt->qjs_ctx, &orphan_ctx);
    arm_itimer_ms(1, 0);
    int32_t rc = (!is_timer && (g_worker_interrupt_flag != 0 || jam_qjs_has_pending_jobs(rt->qjs_ctx))) ? 4 : 0;
    g_worker_interrupt_flag = 0;
    *out_cpu_used_ns = cpu_used_ns;
    return rc;
}

int32_t jam_worker_qjs_run_due_timer(
    JamWorkerRt *rt, int32_t slot_idx, uint64_t now_ns,
    uint32_t cpu_budget_ms, uint64_t cpu_used_ns, uint64_t wall_deadline_ns,
    uint32_t default_cpu_ms, uint64_t *out_cpu_used_ns, size_t out_cpu_cap
) {
    return run_qjs_step(rt, slot_idx, 1, now_ns, cpu_budget_ms, cpu_used_ns,
                        wall_deadline_ns, default_cpu_ms, out_cpu_used_ns, out_cpu_cap);
}

int32_t jam_worker_qjs_pump_jobs(
    JamWorkerRt *rt, int32_t slot_idx,
    uint32_t cpu_budget_ms, uint64_t cpu_used_ns, uint64_t wall_deadline_ns,
    uint32_t default_cpu_ms, uint64_t *out_cpu_used_ns, size_t out_cpu_cap
) {
    return run_qjs_step(rt, slot_idx, 0, 0, cpu_budget_ms, cpu_used_ns,
                        wall_deadline_ns, default_cpu_ms, out_cpu_used_ns, out_cpu_cap);
}

int32_t jam_worker_qjs_poll_settled(JamWorkerRt *rt, uint32_t slot_idx, uint32_t stream_id) {
    if (!rt || !rt->qjs_ctx || slot_idx >= JAM_IPC_MAX_CONCURRENT_STREAMS) {
        return 0;
    }
    return jam_qjs_poll_settled_fetch(rt->qjs_ctx, stream_id, &rt->slots[slot_idx].ctx);
}
