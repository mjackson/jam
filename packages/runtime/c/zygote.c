#include "zygote.h"

#include "aot_abi.h"
#include "crypto_shim.h"
#include "os_shim.h"
#include "qjs_adapter.h"
#include "sandbox.h"
#include "web_ops.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <crt_externs.h>
#include <libkern/OSCacheControl.h>
#include <mach-o/dyld.h>
#include <malloc/malloc.h>
#include <pthread.h>
#elif defined(__linux__)
#include <linux/memfd.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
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

#define JAM_IPC_DEFAULT_MAX_BODY_BYTES (4u * 1024u * 1024u)
#define JAM_IPC_HARD_MAX_BODY_BYTES    (64u * 1024u * 1024u)
#define JAM_ZYGOTE_INHERITED_FD 3

static int g_zygote_reexec_enabled = 0;
static JamQjsRuntime *g_zygote_qjs_rt = NULL;
static JamQjsContext *g_zygote_qjs_ctx = NULL;
static volatile uint8_t g_worker_interrupt_flag = 0;
static volatile sig_atomic_t g_worker_in_exec = 0;
static volatile sig_atomic_t g_vtimer_armed = 0;
static volatile sig_atomic_t g_rtimer_armed = 0;
static volatile sig_atomic_t g_serve_stop = 0;
static uint32_t g_vtimer_armed_ms = 0;
static uint64_t g_vtimer_armed_mono_ns = 0;
static uint64_t g_rtimer_expire_mono_ns = 0;

typedef struct JamTimerState {
    uint64_t mono_start_ns;
    uint64_t cpu_start_ns;
    int used_exact_cpu;
    int lazy_vtimer;
    int lazy_rtimer;
} JamTimerState;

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
    if (sig == SIGVTALRM) {
        g_vtimer_armed = 0;
    } else if (sig == SIGALRM) {
        g_rtimer_armed = 0;
    }
    if (g_worker_in_exec != 0) {
        g_worker_interrupt_flag = 1;
    }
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
    JamTimerState *out_state
) {
    memset(out_state, 0, sizeof(*out_state));
    g_worker_interrupt_flag = 0;
    g_worker_in_exec = 1;
    uint64_t mono_now = jam_now_ns();
    out_state->mono_start_ns = mono_now;

    int use_exact_cpu = (cpu_budget_ms > 0 && (cpu_budget_ms < 20u || cpu_used_ns > 0));
    if (use_exact_cpu) {
        out_state->used_exact_cpu = 1;
        out_state->cpu_start_ns = jam_cpu_now_ns();
    }

    if (wall_deadline_ns > 0) {
        if (mono_now >= wall_deadline_ns) {
            g_worker_in_exec = 0;
            g_worker_interrupt_flag = 1;
            return -1;
        }
        uint64_t wall_rem_ns = wall_deadline_ns - mono_now;
        if (wall_rem_ns >= 500000000ull) {
            if (g_rtimer_armed != 0
                && mono_now < g_rtimer_expire_mono_ns
                && g_rtimer_expire_mono_ns <= wall_deadline_ns
                && (wall_deadline_ns - g_rtimer_expire_mono_ns) <= wall_rem_ns / 20ull) {
                out_state->lazy_rtimer = 1;
            } else {
                uint64_t rem_ms64 = (wall_rem_ns + 999999ull) / 1000000ull;
                if (rem_ms64 > 600000ull) rem_ms64 = 600000ull;
                g_worker_in_exec = 0;
                g_rtimer_expire_mono_ns = mono_now + rem_ms64 * 1000000ull;
                g_rtimer_armed = 1;
                arm_itimer_ms(0, (uint32_t)rem_ms64);
                g_worker_interrupt_flag = 0;
                g_worker_in_exec = 1;
                out_state->lazy_rtimer = 1;
            }
        } else {
            uint64_t rem_ms64 = (wall_rem_ns + 999999ull) / 1000000ull;
            if (rem_ms64 == 0) rem_ms64 = 1;
            g_rtimer_armed = 0;
            arm_itimer_ms(0, (uint32_t)rem_ms64);
            out_state->lazy_rtimer = 0;
        }
    }
    if (cpu_budget_ms == 0) {
        return 0;
    }
    uint64_t budget_ns = (uint64_t)cpu_budget_ms * 1000000ull;
    if (cpu_used_ns >= budget_ns) {
        g_worker_in_exec = 0;
        if (wall_deadline_ns > 0 && !out_state->lazy_rtimer) {
            g_rtimer_armed = 0;
            arm_itimer_ms(0, 0);
        }
        g_worker_interrupt_flag = 1;
        return -1;
    }
    if (cpu_budget_ms >= 20u && cpu_used_ns == 0) {
        if (g_vtimer_armed != 0
            && g_vtimer_armed_ms == cpu_budget_ms
            && mono_now >= g_vtimer_armed_mono_ns
            && (mono_now - g_vtimer_armed_mono_ns) <= (uint64_t)g_vtimer_armed_ms * 50000ull) {
            out_state->lazy_vtimer = 1;
        } else {
            g_worker_in_exec = 0;
            g_vtimer_armed_ms = cpu_budget_ms;
            g_vtimer_armed_mono_ns = mono_now;
            g_vtimer_armed = 1;
            arm_itimer_ms(1, cpu_budget_ms);
            g_worker_interrupt_flag = 0;
            g_worker_in_exec = 1;
            out_state->lazy_vtimer = 1;
        }
    } else {
        uint64_t rem_ns = budget_ns - cpu_used_ns;
        uint32_t rem_ms = (uint32_t)((rem_ns + 999999ull) / 1000000ull);
        if (rem_ms == 0) rem_ms = 1;
        g_worker_in_exec = 0;
        g_vtimer_armed = 0;
        arm_itimer_ms(1, rem_ms);
        g_worker_interrupt_flag = 0;
        g_worker_in_exec = 1;
        out_state->lazy_vtimer = 0;
    }
    return 0;
}

static uint64_t disarm_stream_timers(
    uint32_t cpu_budget_ms,
    uint64_t cpu_used_ns,
    uint64_t wall_deadline_ns,
    const JamTimerState *state
) {
    g_worker_in_exec = 0;
    if (cpu_budget_ms > 0 && !state->lazy_vtimer) {
        g_vtimer_armed = 0;
        arm_itimer_ms(1, 0);
    }
    if (wall_deadline_ns > 0 && !state->lazy_rtimer) {
        g_rtimer_armed = 0;
        arm_itimer_ms(0, 0);
    }
    uint64_t mono_end_ns = jam_now_ns();
    uint64_t next_used = cpu_used_ns;
    if (state->used_exact_cpu) {
        uint64_t cpu_end_ns = jam_cpu_now_ns();
        if (cpu_end_ns > state->cpu_start_ns) {
            next_used += (cpu_end_ns - state->cpu_start_ns);
        }
    } else if (mono_end_ns > state->mono_start_ns) {
        next_used += (mono_end_ns - state->mono_start_ns);
    }
    if (cpu_budget_ms > 0 && next_used >= (uint64_t)cpu_budget_ms * 1000000ull) {
        g_worker_interrupt_flag = 1;
    }
    if (wall_deadline_ns > 0 && mono_end_ns >= wall_deadline_ns) {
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

static int close_fds_from_dir(const char *dir_path, int keep_fd1, int keep_fd2) {
    DIR *dir = opendir(dir_path);
    if (!dir) {
        return -1;
    }
    int dfd = dirfd(dir);
    for (;;) {
        int to_close[256];
        size_t count = 0;
        rewinddir(dir);
        struct dirent *ent;
        while ((ent = readdir(dir)) != NULL && count < 256u) {
            if (ent->d_name[0] < '0' || ent->d_name[0] > '9') {
                continue;
            }
            char *endp = NULL;
            long fd_l = strtol(ent->d_name, &endp, 10);
            if (!endp || *endp != '\0' || fd_l < 3L || fd_l > 2147483647L) {
                continue;
            }
            int fd = (int)fd_l;
            if (fd == dfd || fd == keep_fd1 || fd == keep_fd2) {
                continue;
            }
            to_close[count++] = fd;
        }
        for (size_t i = 0; i < count; i++) {
            close(to_close[i]);
        }
        if (count < 256u) {
            break;
        }
    }
    closedir(dir);
    return 0;
}

static void close_fds_except2(int keep_fd1, int keep_fd2) {
#if defined(__linux__) && defined(SYS_close_range)
    int k1 = keep_fd1;
    int k2 = keep_fd2;
    if (k1 > k2) {
        int tmp = k1;
        k1 = k2;
        k2 = tmp;
    }
    int ok = 1;
    unsigned int cur = 3u;
    if (k1 >= 3) {
        if ((unsigned int)k1 > cur) {
            if (syscall(SYS_close_range, cur, (unsigned int)(k1 - 1), 0u) != 0) ok = 0;
        }
        cur = (unsigned int)k1 + 1u;
    }
    if (ok && k2 >= 3) {
        if ((unsigned int)k2 > cur) {
            if (syscall(SYS_close_range, cur, (unsigned int)(k2 - 1), 0u) != 0) ok = 0;
        }
        cur = (unsigned int)k2 + 1u;
    }
    if (ok && syscall(SYS_close_range, cur, ~0u, 0u) == 0) {
        return;
    }
#endif
#if defined(__linux__)
    if (close_fds_from_dir("/proc/self/fd", keep_fd1, keep_fd2) == 0) {
        return;
    }
#elif defined(__APPLE__)
    if (close_fds_from_dir("/dev/fd", keep_fd1, keep_fd2) == 0) {
        return;
    }
#endif
    long max_fd = sysconf(_SC_OPEN_MAX);
    if (max_fd < 256L) {
        max_fd = 1024L;
    } else if (max_fd > 65536L) {
        max_fd = 65536L;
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
    const char *prof_env = getenv("JAM_AOT_PROFILE");
    int prof_on = jam_aot_profile_is_enabled() || (prof_env && prof_env[0] == '1' && prof_env[1] == '\0');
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
            char *argv[] = {
                "jam-zygote",
                prof_on ? "--jam-internal-zygote-profile" : "--jam-internal-zygote",
                NULL
            };
            char *envp[] = { NULL };
            execve(exe_path, argv, envp);
            _exit(127);
        }
        if (prof_on) jam_aot_profile_set(1);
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

static void release_zygote_qjs(void) {
    if (g_zygote_qjs_ctx) {
        jam_qjs_context_free(g_zygote_qjs_ctx);
        g_zygote_qjs_ctx = NULL;
    }
    if (g_zygote_qjs_rt) {
        jam_qjs_runtime_free(g_zygote_qjs_rt);
        g_zygote_qjs_rt = NULL;
    }
}

static void ignore_sigchld_nocldwait(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = SIG_IGN;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_NOCLDWAIT;
    (void)sigaction(SIGCHLD, &sa, NULL);
}

int32_t jam_zygote_harden_self(int32_t *out_has_ns, size_t out_cap) {
    if (!out_has_ns || out_cap < 1u) {
        return -1;
    }
    ignore_sigchld_nocldwait();
    signal(SIGPIPE, SIG_IGN);
    struct rlimit zero_lim;
    zero_lim.rlim_cur = 0;
    zero_lim.rlim_max = 0;
    (void)setrlimit(RLIMIT_CORE, &zero_lim);
    signal(SIGXFSZ, SIG_IGN);
    /* Allow temporary memfd sizing during map_jam_image; seal_worker drops RLIMIT_FSIZE to 0. */
    struct rlimit fsize_lim;
    fsize_lim.rlim_cur = 16u * 1024u * 1024u;
    fsize_lim.rlim_max = 16u * 1024u * 1024u;
    (void)setrlimit(RLIMIT_FSIZE, &fsize_lim);
#if defined(__linux__)
    (void)clearenv();
#elif defined(__APPLE__)
    char ***ep = _NSGetEnviron();
    if (ep && *ep) {
        for (size_t guard = 0u; guard < 4096u && (*ep)[0] != NULL; guard++) {
            const char *entry = (*ep)[0];
            const char *eq = strchr(entry, '=');
            size_t klen = eq ? (size_t)(eq - entry) : strlen(entry);
            if (klen == 0u || klen >= 256u) { (*ep)[0] = NULL; break; }
            char key[256];
            memcpy(key, entry, klen);
            key[klen] = '\0';
            if (unsetenv(key) != 0 || (*ep)[0] == entry) { (*ep)[0] = NULL; break; }
        }
    }
#endif
    (void)setenv("TZ", "UTC", 1);
    tzset();
    int32_t has_ns = 0;
    if (jam_sandbox_apply_zygote(&has_ns) != 0) _exit(125);
    *out_has_ns = has_ns;
    trim_heap_before_fork();
    return 0;
}

int32_t jam_zygote_prewarm_qjs(void) {
    /* On macOS/XNU, fork() clears SA_NOCLDWAIT even with SIG_IGN; re-arm it in qjs_sub_pid. */
    ignore_sigchld_nocldwait();
    if (g_zygote_qjs_ctx) return 0;
    if (jam_crypto_init() != 0) return -1;
    release_zygote_qjs();
    JamQjsRuntime *zrt = jam_qjs_runtime_new(16u * 1024u * 1024u);
    JamQjsContext *zctx = zrt ? jam_qjs_context_new(zrt) : NULL;
    if (zctx) {
        jam_qjs_run_gc(zctx);
        jam_qjs_immortalize_prefork(zrt);
        jam_qjs_snapshot_baseline(zrt);
        g_zygote_qjs_rt = zrt;
        g_zygote_qjs_ctx = zctx;
    } else if (zrt) {
        jam_qjs_runtime_free(zrt);
    }
    trim_heap_before_fork();
    return g_zygote_qjs_ctx ? 0 : -1;
}

static uint64_t jam_rd_u64(const uint8_t *p) {
    return (uint64_t)p[0]
        | ((uint64_t)p[1] << 8)
        | ((uint64_t)p[2] << 16)
        | ((uint64_t)p[3] << 24)
        | ((uint64_t)p[4] << 32)
        | ((uint64_t)p[5] << 40)
        | ((uint64_t)p[6] << 48)
        | ((uint64_t)p[7] << 56);
}

int32_t jam_zygote_recv_spawn_req(
    int32_t ctrl_fd,
    int32_t *out_ipc_fd, size_t out_ipc_cap,
    int32_t *out_artifact_fd, size_t out_artifact_cap,
    uint64_t *out_mem_limit_bytes, size_t out_mem_cap
) {
    if (!out_ipc_fd || out_ipc_cap < 1u || !out_artifact_fd || out_artifact_cap < 1u ||
        !out_mem_limit_bytes || out_mem_cap < 1u) {
        return -1;
    }
    *out_ipc_fd = -1;
    *out_artifact_fd = -1;
    *out_mem_limit_bytes = 0u;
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
    uint8_t meta[8];
    memset(meta, 0, sizeof(meta));
    int worker_ipc_fd = -1;
    int artifact_fd = -1;
    if (jam_os_recv_fds(ctrl_fd, &worker_ipc_fd, &artifact_fd, meta, sizeof(meta)) != 0) {
        return -4;
    }
    *out_ipc_fd = (int32_t)worker_ipc_fd;
    *out_artifact_fd = (int32_t)artifact_fd;
    *out_mem_limit_bytes = jam_rd_u64(meta);
    return 0;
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
    if (ctrl_fd < 0) {
        return child > 0 ? (int32_t)child : -1;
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

static void serve_stop_handler(int sig) {
    (void)sig;
    g_serve_stop = 1;
}

void jam_zygote_install_stop_signals(void) {
    g_serve_stop = 0;
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = serve_stop_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    (void)sigaction(SIGINT, &sa, NULL);
    (void)sigaction(SIGTERM, &sa, NULL);
}

int32_t jam_zygote_stop_requested(void) {
    return g_serve_stop ? 1 : 0;
}

static void jam_wr_u32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8) & 0xFFu);
    p[2] = (uint8_t)((v >> 16) & 0xFFu);
    p[3] = (uint8_t)((v >> 24) & 0xFFu);
}

static void jam_wr_u64(uint8_t *p, uint64_t v) {
    for (size_t i = 0; i < 8u; i++) p[i] = (uint8_t)((v >> (i * 8u)) & 0xFFu);
}

/* ---- Worker C-ABI runtime & per-slot execution primitives (zero-dlopen JAM1 loader) ---- */

#define JAM_IMAGE_HEADER_SIZE 192u
#define JAM_IMAGE_FRAME_SIZE  20u
#define JAM_IMAGE_THUNK_SIZE  12u
#define JAM_IMAGE_NONE_U32    0xFFFFFFFFu
#define JAM_IMAGE_MAX_BYTES   (16u * 1024u * 1024u)

static uint16_t jam_rd_u16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t jam_rd_u32(const uint8_t *p) {
    return (uint32_t)p[0]
        | ((uint32_t)p[1] << 8)
        | ((uint32_t)p[2] << 16)
        | ((uint32_t)p[3] << 24);
}

static size_t jam_align_up_sz(size_t val, size_t align) {
    if (align <= 1u) return val;
    size_t mask = align - 1u;
    if (val > SIZE_MAX - mask) return 0u;
    return (val + mask) & ~mask;
}

static int pread_all_exact(int fd, uint8_t *buf, size_t len, uint64_t off) {
    size_t done = 0;
    while (done < len) {
        ssize_t n = pread(fd, buf + done, len - done, (off_t)(off + (uint64_t)done));
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (n == 0) return -1;
        done += (size_t)n;
    }
    return 0;
}

static int64_t find_last_nul_ro(const uint8_t *ro, size_t ro_len) {
    size_t rem = ro_len;
    while (rem > 0u) {
        rem--;
        if (ro[rem] == 0u) {
            return (int64_t)rem;
        }
    }
    return -1;
}

static const char *ro_cstr_checked(const uint8_t *ro, size_t ro_len, int64_t last_nul, uint32_t rel_off) {
    if (rel_off == JAM_IMAGE_NONE_U32 || (size_t)rel_off >= ro_len || last_nul < 0 ||
        (int64_t)rel_off > last_nul) {
        return NULL;
    }
    return (const char *)(ro + rel_off);
}

struct JamWorkerRt {
    JamWorkerDescriptor owned_desc;
    JamFrameEntry *owned_frames;
    JamQjsThunkEntry *owned_thunks;
    JamIcSlot *ic_table;
    JamAotShapeDesc *owned_shapes;
    const char **owned_shape_names;
    JamPgoSite *pgo_sites;
    uint32_t pgo_site_count;
    uint8_t *image_base;
    size_t image_code_size;
    size_t image_map_len;
    const JamWorkerDescriptor *desc;
    const JamHostApi *api;
    JamSchedOutbox *sched_outbox;
    JamQjsRuntime *qjs_rt;
    JamQjsContext *qjs_ctx;
    JamArena *arena;
    size_t arena_max_bytes;
    size_t req_handle_peak;
    uint32_t max_response_bytes;
    int32_t req_active;
    JamRequestCtx ctx;
};

static int map_jam_image(
    int artifact_fd,
    uint32_t code_file_off,
    uint32_t code_size,
    uint32_t rodata_file_off,
    uint32_t rodata_size,
    uint8_t **out_base,
    size_t *out_map_len,
    size_t *out_rodata_off
) {
    *out_base = NULL;
    *out_map_len = 0;
    *out_rodata_off = 0;
    long ps_l = sysconf(_SC_PAGESIZE);
    size_t page_sz = (ps_l >= 4096L) ? (size_t)ps_l : 4096u;
    size_t rodata_voff = (size_t)rodata_file_off - (size_t)code_file_off;
    if ((size_t)rodata_size > SIZE_MAX - rodata_voff) return -1;

#if defined(__APPLE__) && defined(__aarch64__)
    size_t raw_len = rodata_voff + (size_t)rodata_size;
    size_t map_len = jam_align_up_sz(raw_len, page_sz);
    if (map_len == 0u) return -1;
    uint8_t *tmp_code = (uint8_t *)malloc((size_t)code_size);
    uint8_t *tmp_ro = (rodata_size > 0u) ? (uint8_t *)malloc((size_t)rodata_size) : NULL;
    if (!tmp_code || (rodata_size > 0u && !tmp_ro)) {
        free(tmp_code);
        free(tmp_ro);
        return -2;
    }
    int r1 = pread_all_exact(artifact_fd, tmp_code, (size_t)code_size, (uint64_t)code_file_off);
    int r2 = (r1 == 0 && rodata_size > 0u)
        ? pread_all_exact(artifact_fd, tmp_ro, (size_t)rodata_size, (uint64_t)rodata_file_off)
        : r1;
    if (r2 != 0) {
        free(tmp_code);
        free(tmp_ro);
        return -3;
    }
    void *mem = mmap(NULL, map_len, PROT_READ | PROT_WRITE | PROT_EXEC,
                     MAP_PRIVATE | MAP_ANONYMOUS | MAP_JIT, -1, 0);
    if (mem == MAP_FAILED) {
        free(tmp_code);
        free(tmp_ro);
        return -4;
    }
    uint8_t *base = (uint8_t *)mem;
    pthread_jit_write_protect_np(0);
    memcpy(base, tmp_code, (size_t)code_size);
    if (rodata_size > 0u) {
        memcpy(base + rodata_voff, tmp_ro, (size_t)rodata_size);
    }
    pthread_jit_write_protect_np(1);
    free(tmp_code);
    free(tmp_ro);
    sys_icache_invalidate(base, (size_t)code_size);
    size_t exec_end = jam_align_up_sz(rodata_voff, page_sz);
    if (exec_end > 0u && map_len > exec_end) {
        (void)mprotect(base + exec_end, map_len - exec_end, PROT_READ);
    }
    *out_base = base;
    *out_map_len = map_len;
    *out_rodata_off = rodata_voff;
    return 0;
#elif defined(__linux__)
#ifndef MFD_EXEC
#define MFD_EXEC 0x0010U
#endif
    if ((code_file_off % page_sz) == 0u && (rodata_file_off % page_sz) == 0u) {
        size_t raw_len = rodata_voff + (size_t)rodata_size;
        size_t map_len = jam_align_up_sz(raw_len, page_sz);
        if (map_len == 0u) return -1;
        void *mem = mmap(NULL, map_len, PROT_READ, MAP_PRIVATE, artifact_fd, (off_t)code_file_off);
        if (mem == MAP_FAILED) return -2;
        void *exec_m = mmap(mem, rodata_voff, PROT_READ | PROT_EXEC,
                            MAP_PRIVATE | MAP_FIXED, artifact_fd, (off_t)code_file_off);
        if (exec_m != mem) {
            munmap(mem, map_len);
            return -3;
        }
        *out_base = (uint8_t *)mem;
        *out_map_len = map_len;
        *out_rodata_off = rodata_voff;
        return 0;
    }
    /* Larger page kernel fallback (e.g. 16 KiB / 64 KiB): re-stage code+rodata into a sealed memfd,
     * preserving the link-time rodata_voff so adrp/PC-relative offsets remain exact. */
    size_t raw_len = rodata_voff + (size_t)rodata_size;
    size_t map_len = jam_align_up_sz(raw_len, page_sz);
    if (map_len == 0u) return -4;
    int mfd = (int)syscall(SYS_memfd_create, "jam_code", MFD_CLOEXEC | MFD_ALLOW_SEALING | MFD_EXEC);
    if (mfd < 0 && errno == EINVAL) {
        mfd = (int)syscall(SYS_memfd_create, "jam_code", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    }
    if (mfd < 0) return -5;
    if (ftruncate(mfd, (off_t)map_len) != 0) {
        close(mfd);
        return -6;
    }
    void *wmem = mmap(NULL, map_len, PROT_READ | PROT_WRITE, MAP_SHARED, mfd, 0);
    if (wmem == MAP_FAILED) {
        close(mfd);
        return -7;
    }
    uint8_t *wb = (uint8_t *)wmem;
    int r1 = pread_all_exact(artifact_fd, wb, (size_t)code_size, (uint64_t)code_file_off);
    int r2 = (r1 == 0 && rodata_size > 0u)
        ? pread_all_exact(artifact_fd, wb + rodata_voff, (size_t)rodata_size, (uint64_t)rodata_file_off)
        : r1;
    munmap(wmem, map_len);
    if (r2 != 0 || fcntl(mfd, F_ADD_SEALS, F_SEAL_SEAL | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE) != 0) {
        close(mfd);
        return -8;
    }
    size_t exec_end = jam_align_up_sz(rodata_voff, page_sz);
    if (exec_end == 0u || exec_end > map_len) {
        close(mfd);
        return -9;
    }
    void *mem = mmap(NULL, map_len, PROT_READ, MAP_PRIVATE, mfd, 0);
    if (mem == MAP_FAILED) {
        close(mfd);
        return -9;
    }
    void *exec_m = mmap(mem, exec_end, PROT_READ | PROT_EXEC, MAP_PRIVATE | MAP_FIXED, mfd, 0);
    close(mfd);
    if (exec_m != mem) {
        munmap(mem, map_len);
        return -10;
    }
    *out_base = (uint8_t *)mem;
    *out_map_len = map_len;
    *out_rodata_off = rodata_voff;
    return 0;
#else
    size_t raw_len = rodata_voff + (size_t)rodata_size;
    size_t map_len = jam_align_up_sz(raw_len, page_sz);
    if (map_len == 0u) return -1;
    void *mem = mmap(NULL, map_len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mem == MAP_FAILED) return -2;
    uint8_t *base = (uint8_t *)mem;
    int r1 = pread_all_exact(artifact_fd, base, (size_t)code_size, (uint64_t)code_file_off);
    int r2 = (r1 == 0 && rodata_size > 0u)
        ? pread_all_exact(artifact_fd, base + rodata_voff, (size_t)rodata_size, (uint64_t)rodata_file_off)
        : r1;
    if (r2 != 0) {
        munmap(mem, map_len);
        return -3;
    }
    size_t exec_end = jam_align_up_sz(rodata_voff, page_sz);
    if (exec_end == 0u || exec_end > map_len ||
        mprotect(base, exec_end, PROT_READ | PROT_EXEC) != 0 ||
        (map_len > exec_end && mprotect(base + exec_end, map_len - exec_end, PROT_READ) != 0)) {
        munmap(mem, map_len);
        return -4;
    }
    __builtin___clear_cache((char *)base, (char *)base + code_size);
    *out_base = base;
    *out_map_len = map_len;
    *out_rodata_off = rodata_voff;
    return 0;
#endif
}

static JAM_NO_SANITIZE_FUNCTION void call_jam_worker_init(JamWorkerInitFn fn, const JamHostApi *api) {
    fn(api);
}

static JAM_NO_SANITIZE_FUNCTION int32_t call_jam_worker_fetch(JamFetchStartFn fn, JamRequestCtx *ctx) {
    return fn(ctx);
}

static JAM_NO_SANITIZE_FUNCTION void call_jam_worker_resume(
    JamAsyncResumeFn fn, void *frame, uint32_t tag, uint64_t lo, uint64_t hi
) {
    fn(frame, tag, lo, hi);
}

JamWorkerRt *jam_worker_rt_open(
    int32_t ipc_fd,
    int32_t artifact_fd,
    int32_t zygote_has_ns,
    uint64_t os_mem_limit_bytes
) {
    /* Fail closed: never open a filesystem path inside the worker process. */
    if (artifact_fd < 0) {
        fprintf(stderr, "jam worker: missing anonymous JAM1 artifact FD\n");
        return NULL;
    }
#if defined(__linux__)
    int req_seals = F_SEAL_SEAL | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE;
    int cur_seals = fcntl(artifact_fd, F_GET_SEALS);
    if (cur_seals < 0 || (cur_seals & req_seals) != req_seals) {
        fprintf(stderr, "jam worker: artifact FD is not fully sealed\n");
        close(artifact_fd);
        return NULL;
    }
#endif

    struct stat st;
    if (fstat(artifact_fd, &st) != 0 || !S_ISREG(st.st_mode) ||
        st.st_size < (off_t)JAM_IMAGE_HEADER_SIZE ||
        (uint64_t)st.st_size > (uint64_t)JAM_IMAGE_MAX_BYTES) {
        close(artifact_fd);
        return NULL;
    }
    uint64_t file_len = (uint64_t)st.st_size;

    uint8_t hdr[JAM_IMAGE_HEADER_SIZE];
    if (pread_all_exact(artifact_fd, hdr, sizeof(hdr), 0u) != 0) {
        close(artifact_fd);
        return NULL;
    }
    if (hdr[0] != 'J' || hdr[1] != 'A' || hdr[2] != 'M' || hdr[3] != '1') {
        fprintf(stderr, "jam worker: invalid JAM1 magic\n");
        close(artifact_fd);
        return NULL;
    }
    uint16_t fmt_ver = jam_rd_u16(hdr + 4);
    uint16_t arch = jam_rd_u16(hdr + 6);
    uint32_t abi_ver = jam_rd_u32(hdr + 8);
    uint32_t flags = jam_rd_u32(hdr + 12);
    uint32_t code_file_off = jam_rd_u32(hdr + 16);
    uint32_t code_size = jam_rd_u32(hdr + 20);
    uint32_t rodata_file_off = jam_rd_u32(hdr + 24);
    uint32_t rodata_size = jam_rd_u32(hdr + 28);
    uint32_t fetch_fn_off = jam_rd_u32(hdr + 32);
    uint32_t init_fn_off = jam_rd_u32(hdr + 36);
    uint32_t fallback_ro_off = jam_rd_u32(hdr + 40);
    uint32_t fallback_len = jam_rd_u32(hdr + 44);
    uint32_t frames_file_off = jam_rd_u32(hdr + 48);
    uint32_t frame_count = jam_rd_u32(hdr + 52);
    uint32_t thunks_file_off = jam_rd_u32(hdr + 56);
    uint32_t thunk_count = jam_rd_u32(hdr + 60);
    uint32_t entry_name_ro_off = jam_rd_u32(hdr + 64);
    uint32_t total_file_size = jam_rd_u32(hdr + 68);

    uint16_t host_arch = 0xFFFFu;
#if defined(__x86_64__)
    host_arch = 0u;
#elif defined(__aarch64__)
    host_arch = 1u;
#endif
    size_t code_padded = jam_align_up_sz((size_t)code_size, 4096u);
    if (fmt_ver != 1u || arch != host_arch || abi_ver != JAM_AOT_ABI_VERSION ||
        (flags & ~31u) != 0u || (uint64_t)total_file_size != file_len ||
        code_file_off < JAM_IMAGE_HEADER_SIZE || (code_file_off & 4095u) != 0u ||
        code_size == 0u || code_padded == 0u ||
        (uint64_t)code_file_off + (uint64_t)code_padded != (uint64_t)rodata_file_off ||
        (uint64_t)rodata_file_off > file_len ||
        (uint64_t)rodata_size != file_len - (uint64_t)rodata_file_off ||
        fetch_fn_off >= code_size ||
        (init_fn_off != JAM_IMAGE_NONE_U32 && init_fn_off >= code_size)) {
        fprintf(stderr, "jam worker: invalid JAM1 header bounds/arch/abi\n");
        close(artifact_fd);
        return NULL;
    }
    if (arch == 1u && ((fetch_fn_off & 3u) != 0u ||
        (init_fn_off != JAM_IMAGE_NONE_U32 && (init_fn_off & 3u) != 0u))) {
        close(artifact_fd);
        return NULL;
    }
    uint32_t sig_flags = jam_rd_u32(hdr + 104);
    if (sig_flags != 0u && sig_flags != 1u) {
        close(artifact_fd);
        return NULL;
    }
    uint32_t ic_site_count = jam_rd_u32(hdr + 108), shape_ro_off = jam_rd_u32(hdr + 112), shape_count = jam_rd_u32(hdr + 116), mod_init_off = jam_rd_u32(hdr + 120);
    if (ic_site_count > 65536u || shape_count > 65536u || (mod_init_off != JAM_IMAGE_NONE_U32 && (mod_init_off >= code_size || (arch == 1u && (mod_init_off & 3u) != 0u)))) { close(artifact_fd); return NULL; }
    if ((shape_count > 0u && (shape_ro_off == JAM_IMAGE_NONE_U32 || shape_ro_off > rodata_size || (uint64_t)shape_count * 40u > rodata_size - shape_ro_off)) || (shape_count == 0u && shape_ro_off != 0u && shape_ro_off != JAM_IMAGE_NONE_U32)) { close(artifact_fd); return NULL; }
    for (size_t i = 124u; i < 128u; i++) { if (hdr[i] != 0u) { close(artifact_fd); return NULL; } }
    if (sig_flags == 0u) {
        for (size_t i = 128u; i < 192u; i++) {
            if (hdr[i] != 0u) {
                close(artifact_fd);
                return NULL;
            }
        }
    }
    if (fallback_len > 0u) {
        if (fallback_ro_off == JAM_IMAGE_NONE_U32 ||
            fallback_ro_off > rodata_size ||
            fallback_len > rodata_size - fallback_ro_off) {
            close(artifact_fd);
            return NULL;
        }
    } else if (fallback_ro_off != JAM_IMAGE_NONE_U32) {
        close(artifact_fd);
        return NULL;
    }
    if (frame_count > 65536u || thunk_count > 32767u ||
        frame_count > (code_file_off - JAM_IMAGE_HEADER_SIZE) / JAM_IMAGE_FRAME_SIZE ||
        frames_file_off < JAM_IMAGE_HEADER_SIZE ||
        frames_file_off > code_file_off ||
        frame_count * JAM_IMAGE_FRAME_SIZE > code_file_off - frames_file_off ||
        thunk_count > (code_file_off - JAM_IMAGE_HEADER_SIZE) / JAM_IMAGE_THUNK_SIZE ||
        thunks_file_off < frames_file_off + frame_count * JAM_IMAGE_FRAME_SIZE ||
        thunks_file_off > code_file_off ||
        thunk_count * JAM_IMAGE_THUNK_SIZE > code_file_off - thunks_file_off) {
        close(artifact_fd);
        return NULL;
    }

    uint8_t *raw_frames = NULL;
    if (frame_count > 0u) {
        size_t fbytes = (size_t)frame_count * JAM_IMAGE_FRAME_SIZE;
        raw_frames = (uint8_t *)malloc(fbytes);
        if (!raw_frames || pread_all_exact(artifact_fd, raw_frames, fbytes, (uint64_t)frames_file_off) != 0) {
            free(raw_frames);
            close(artifact_fd);
            return NULL;
        }
    }
    uint8_t *raw_thunks = NULL;
    if (thunk_count > 0u) {
        size_t tbytes = (size_t)thunk_count * JAM_IMAGE_THUNK_SIZE;
        raw_thunks = (uint8_t *)malloc(tbytes);
        if (!raw_thunks || pread_all_exact(artifact_fd, raw_thunks, tbytes, (uint64_t)thunks_file_off) != 0) {
            free(raw_frames);
            free(raw_thunks);
            close(artifact_fd);
            return NULL;
        }
    }

    int fd_flags = fcntl(ipc_fd, F_GETFL, 0);
    if (fd_flags >= 0) {
        (void)fcntl(ipc_fd, F_SETFL, fd_flags | O_NONBLOCK);
    }
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = worker_sigvtalrm_handler;
    sa.sa_flags = SA_RESTART;
    (void)sigaction(SIGVTALRM, &sa, NULL);
    (void)sigaction(SIGALRM, &sa, NULL);

    /* Phase 1 isolation BEFORE mapping executable memory (namespaces, caps drop, NO_NEW_PRIVS). */
    JamSandboxConfig sb_cfg;
    memset(&sb_cfg, 0, sizeof(sb_cfg));
    uint64_t eff_os_mem = (os_mem_limit_bytes >= 64u * 1024u * 1024u)
        ? os_mem_limit_bytes
        : (64u * 1024u * 1024u);
    sb_cfg.max_memory_bytes = eff_os_mem;
    sb_cfg.max_open_files = 64u;
    sb_cfg.enable_seccomp = 1;
    sb_cfg.enable_mdwe = 1;
    int32_t worker_posture = JAM_SANDBOX_PROCESS_ONLY;
    if (jam_sandbox_prepare_worker(&sb_cfg, zygote_has_ns, &worker_posture) != 0) {
        fprintf(stderr, "jam worker: sandbox preparation failed\n");
        free(raw_frames);
        free(raw_thunks);
        close(artifact_fd);
        return NULL;
    }

    uint8_t *image_base = NULL;
    size_t image_map_len = 0;
    size_t rodata_off = 0;
    int map_rc = map_jam_image(
        artifact_fd, code_file_off, code_size, rodata_file_off, rodata_size,
        &image_base, &image_map_len, &rodata_off
    );
    close(artifact_fd);
    if (map_rc != 0 || !image_base) {
        fprintf(stderr, "jam worker: JAM1 mmap failed (rc=%d)\n", map_rc);
        free(raw_frames);
        free(raw_thunks);
        return NULL;
    }

    /* Pre-initialize OpenSSL 3 default provider & DRBG in this forked worker BEFORE
     * seccomp-bpf sealing if not already initialized pre-fork in jam_zygote_prewarm_qjs. */
    int pre_pure_aot = (flags & JAM_WORKER_FLAG_PURE_AOT) != 0u
        && fallback_len == 0u
        && thunk_count == 0u;
    if (!pre_pure_aot && jam_crypto_init() != 0) {
        fprintf(stderr, "jam worker: crypto initialization failed\n");
        munmap(image_base, image_map_len);
        free(raw_frames);
        free(raw_thunks);
        return NULL;
    }

    /* Phase 2 sealing (MDWE + seccomp-bpf) strictly BEFORE running any worker code or QuickJS. */
    if (jam_sandbox_seal_worker(&sb_cfg) != 0) {
        fprintf(stderr, "jam worker: sandbox sealing failed\n");
        munmap(image_base, image_map_len);
        free(raw_frames);
        free(raw_thunks);
        return NULL;
    }

    JamWorkerRt *rt = (JamWorkerRt *)calloc(1, sizeof(JamWorkerRt));
    if (!rt) {
        munmap(image_base, image_map_len);
        free(raw_frames);
        free(raw_thunks);
        return NULL;
    }
    rt->image_base = image_base;
    rt->image_code_size = (size_t)code_size;
    rt->image_map_len = image_map_len;
    const uint8_t *ro_base = image_base + rodata_off;
    size_t ro_len = (size_t)rodata_size;
    int64_t ro_last_nul = find_last_nul_ro(ro_base, ro_len);

    if (frame_count > 0u) {
        rt->owned_frames = (JamFrameEntry *)calloc((size_t)frame_count, sizeof(JamFrameEntry));
        if (!rt->owned_frames) {
            free(raw_frames);
            free(raw_thunks);
            jam_worker_rt_close(rt, -1);
            return NULL;
        }
        for (uint32_t i = 0; i < frame_count; i++) {
            const uint8_t *fp = raw_frames + (size_t)i * JAM_IMAGE_FRAME_SIZE;
            uint32_t fn_ro = jam_rd_u32(fp + 12);
            uint32_t file_ro = jam_rd_u32(fp + 16);
            const char *fn_name = (fn_ro == JAM_IMAGE_NONE_U32) ? NULL : ro_cstr_checked(ro_base, ro_len, ro_last_nul, fn_ro);
            const char *fl_name = (file_ro == JAM_IMAGE_NONE_U32) ? NULL : ro_cstr_checked(ro_base, ro_len, ro_last_nul, file_ro);
            if ((fn_ro != JAM_IMAGE_NONE_U32 && !fn_name) || (file_ro != JAM_IMAGE_NONE_U32 && !fl_name)) {
                free(raw_frames);
                free(raw_thunks);
                jam_worker_rt_close(rt, -1);
                return NULL;
            }
            rt->owned_frames[i].file_id = jam_rd_u32(fp + 0);
            rt->owned_frames[i].line = jam_rd_u32(fp + 4);
            rt->owned_frames[i].column = jam_rd_u32(fp + 8);
            rt->owned_frames[i].function_name = fn_name;
            rt->owned_frames[i].file_name = fl_name;
        }
    }
    free(raw_frames);

    if (thunk_count > 0u) {
        rt->owned_thunks = (JamQjsThunkEntry *)calloc((size_t)thunk_count, sizeof(JamQjsThunkEntry));
        if (!rt->owned_thunks) {
            free(raw_thunks);
            jam_worker_rt_close(rt, -1);
            return NULL;
        }
        for (uint32_t i = 0; i < thunk_count; i++) {
            const uint8_t *tp = raw_thunks + (size_t)i * JAM_IMAGE_THUNK_SIZE;
            uint32_t name_ro = jam_rd_u32(tp + 0);
            uint32_t arity = jam_rd_u32(tp + 4);
            uint32_t fn_off = jam_rd_u32(tp + 8);
            const char *tname = ro_cstr_checked(ro_base, ro_len, ro_last_nul, name_ro);
            if (!tname || arity > 16u || fn_off >= code_size || (arch == 1u && (fn_off & 3u) != 0u)) {
                free(raw_thunks);
                jam_worker_rt_close(rt, -1);
                return NULL;
            }
            rt->owned_thunks[i].name = tname;
            rt->owned_thunks[i].arity = arity;
            rt->owned_thunks[i].reserved = 0u;
            JamQjsThunkFn tfn = NULL;
            void *tptr = image_base + fn_off;
            memcpy(&tfn, &tptr, sizeof(tfn));
            rt->owned_thunks[i].thunk_fn = tfn;
        }
    }
    free(raw_thunks);

    const char *entry_name = (entry_name_ro_off == JAM_IMAGE_NONE_U32)
        ? "fetch"
        : ro_cstr_checked(ro_base, ro_len, ro_last_nul, entry_name_ro_off);
    if (!entry_name) {
        jam_worker_rt_close(rt, -1);
        return NULL;
    }

    JamFetchStartFn fetch_fn = NULL;
    void *fetch_ptr = image_base + fetch_fn_off;
    memcpy(&fetch_fn, &fetch_ptr, sizeof(fetch_fn));

    JamWorkerInitFn init_fn = NULL;
    if (init_fn_off != JAM_IMAGE_NONE_U32) {
        void *init_ptr = image_base + init_fn_off;
        memcpy(&init_fn, &init_ptr, sizeof(init_fn));
    }

    rt->owned_desc.abi_version = abi_ver;
    rt->owned_desc.flags = flags;
    rt->owned_desc.entry_name = entry_name;
    rt->owned_desc.frames = rt->owned_frames;
    rt->owned_desc.frame_count = frame_count;
    rt->owned_desc.init_fn = init_fn;
    rt->owned_desc.fetch_fn = fetch_fn;
    rt->owned_desc.fallback_js = (fallback_len > 0u) ? (const char *)(ro_base + fallback_ro_off) : NULL;
    rt->owned_desc.fallback_js_len = (uint64_t)fallback_len;
    rt->owned_desc.qjs_thunks = rt->owned_thunks;
    rt->owned_desc.qjs_thunk_count = thunk_count;
    rt->owned_desc.ic_site_count = ic_site_count;
    rt->owned_desc.shape_table = NULL;
    rt->owned_desc.shape_count = shape_count;
    rt->owned_desc.reserved_v5 = 0u;
    rt->owned_desc.module_init_fn = NULL;
    if (shape_count > 0u) {
        if (!(rt->owned_shapes = (JamAotShapeDesc *)calloc(shape_count, sizeof(JamAotShapeDesc)))) { jam_worker_rt_close(rt, -1); return NULL; }
        size_t total_fields = 0u, name_cur = 0u;
        for (uint32_t i = 0; i < shape_count; i++) { uint32_t fc = jam_rd_u32(ro_base + shape_ro_off + (size_t)i * 40u + 4); if (fc > 4096u || total_fields > (size_t)65536u - fc) { jam_worker_rt_close(rt, -1); return NULL; } total_fields += fc; }
        if (total_fields > 0u && !(rt->owned_shape_names = (const char **)calloc(total_fields, sizeof(const char *)))) { jam_worker_rt_close(rt, -1); return NULL; }
        for (uint32_t i = 0; i < shape_count; i++) {
            const uint8_t *sp = ro_base + shape_ro_off + (size_t)i * 40u;
            uint32_t fc = jam_rd_u32(sp + 4); uint64_t fn_off = jam_rd_u64(sp + 16), fk_off = jam_rd_u64(sp + 24), fo_off = jam_rd_u64(sp + 32);
            const char *const *fnames = NULL; const uint8_t *fkinds = NULL; const uint32_t *foffs = NULL;
            if (fc > 0u) {
                if (fn_off > rodata_size || (uint64_t)fc * 8u > rodata_size - fn_off || (fn_off & 7u) != 0u || fk_off > rodata_size || (uint64_t)fc > rodata_size - fk_off || fo_off > rodata_size || (uint64_t)fc * 4u > rodata_size - fo_off || (fo_off & 3u) != 0u) { jam_worker_rt_close(rt, -1); return NULL; }
                for (uint32_t j = 0; j < fc; j++) { uint64_t so = jam_rd_u64(ro_base + fn_off + (size_t)j * 8u); const char *s = (so <= 0xFFFFFFFFull) ? ro_cstr_checked(ro_base, ro_len, ro_last_nul, (uint32_t)so) : NULL; if (!s) { jam_worker_rt_close(rt, -1); return NULL; } rt->owned_shape_names[name_cur + j] = s; }
                fnames = &rt->owned_shape_names[name_cur]; name_cur += fc; fkinds = ro_base + fk_off; foffs = (const uint32_t *)(const void *)(ro_base + fo_off);
            } else if (fn_off || fk_off || fo_off) { jam_worker_rt_close(rt, -1); return NULL; }
            rt->owned_shapes[i] = (JamAotShapeDesc){ jam_rd_u32(sp), fc, jam_rd_u32(sp + 8), jam_rd_u32(sp + 12), fnames, fkinds, foffs };
        }
        rt->owned_desc.shape_table = rt->owned_shapes;
    }
    if (mod_init_off != JAM_IMAGE_NONE_U32) { void *mp = image_base + mod_init_off; memcpy(&rt->owned_desc.module_init_fn, &mp, sizeof(JamModuleInitFn)); }
    if (ic_site_count > 0u) { rt->ic_table = (JamIcSlot *)calloc(ic_site_count, sizeof(JamIcSlot)); if (!rt->ic_table) { jam_worker_rt_close(rt, -1); return NULL; } }

    rt->desc = &rt->owned_desc;
    rt->api = jam_host_api_default();
    rt->arena_max_bytes = 8u * 1024u * 1024u;
    rt->max_response_bytes = JAM_IPC_DEFAULT_MAX_BODY_BYTES;
    rt->sched_outbox = jam_sched_outbox_new();
    if (!rt->sched_outbox) {
        jam_worker_rt_close(rt, -1);
        return NULL;
    }

    rt->arena = jam_arena_create(4096u, rt->arena_max_bytes);
    if (!rt->arena) {
        jam_worker_rt_close(rt, -1);
        return NULL;
    }

    if (rt->desc->init_fn) {
        call_jam_worker_init(rt->desc->init_fn, rt->api);
    }

    int pure_aot = (rt->desc->flags & JAM_WORKER_FLAG_PURE_AOT) != 0
        && rt->desc->fallback_js_len == 0
        && rt->desc->qjs_thunk_count == 0;
    if (!pure_aot) {
        if (g_zygote_qjs_rt && g_zygote_qjs_ctx) {
            rt->qjs_rt = g_zygote_qjs_rt;
            rt->qjs_ctx = g_zygote_qjs_ctx;
            g_zygote_qjs_rt = NULL;
            g_zygote_qjs_ctx = NULL;
        } else {
            rt->qjs_rt = jam_qjs_runtime_new(16u * 1024u * 1024u);
            rt->qjs_ctx = rt->qjs_rt ? jam_qjs_context_new(rt->qjs_rt) : NULL;
            if (rt->qjs_ctx) {
                jam_qjs_run_gc(rt->qjs_ctx);
                jam_qjs_snapshot_baseline(rt->qjs_rt);
            }
        }
        if (!rt->qjs_ctx) {
            jam_worker_rt_close(rt, -1);
            return NULL;
        }
        jam_web_ops_post_fork_reset();
        jam_qjs_set_sched_outbox(rt->qjs_ctx, rt->sched_outbox);
        if (rt->desc->fallback_js && rt->desc->fallback_js_len > 0) {
            int is_bc = (rt->desc->flags & JAM_WORKER_FLAG_HAS_BYTECODE) != 0;
            int is_esm = (rt->desc->flags & JAM_WORKER_FLAG_ESM_BUNDLE) != 0;
            int32_t lrc = 0;
            if (is_esm) {
                lrc = is_bc
                    ? jam_qjs_load_module_bytecode(rt->qjs_ctx, (const uint8_t *)rt->desc->fallback_js, (size_t)rt->desc->fallback_js_len)
                    : jam_qjs_load_module_script(rt->qjs_ctx, rt->desc->fallback_js, (size_t)rt->desc->fallback_js_len, "<jam:bundle>");
            } else {
                lrc = is_bc
                    ? jam_qjs_load_bytecode(rt->qjs_ctx, (const uint8_t *)rt->desc->fallback_js, (size_t)rt->desc->fallback_js_len)
                    : jam_qjs_load_script(rt->qjs_ctx, rt->desc->fallback_js, (size_t)rt->desc->fallback_js_len, "<jam:bundle>");
            }
            if (lrc != 0) {
                jam_worker_rt_close(rt, -1);
                return NULL;
            }
        }
        if (rt->desc->module_init_fn) {
            jam_qjs_set_active_req(rt->qjs_ctx, &rt->ctx);
            rt->ctx.qjs_ctx = rt->qjs_ctx; rt->ctx.api = rt->api; rt->ctx.arena = rt->arena;
            rt->ctx.ic_table = rt->ic_table; rt->ctx.ic_site_count = rt->desc->ic_site_count;
            rt->ctx.shape_table = rt->desc->shape_table; rt->ctx.shape_count = rt->desc->shape_count;
            rt->ctx.interrupt_flag = &g_worker_interrupt_flag; rt->ctx.sched_outbox = rt->sched_outbox;
            rt->ctx.in_module_init = 1u;
            int32_t irc = rt->desc->module_init_fn(&rt->ctx);
            if (irc == 0 && !rt->ctx.has_exception) {
                (void)jam_qjs_pump_pending_jobs(rt->qjs_ctx, &rt->ctx);
            }
            if (irc == 0 && !rt->ctx.has_exception) {
                if (jam_qjs_snapshot_post_init(rt->qjs_ctx) != 0) irc = -1;
            }
            rt->ctx.in_module_init = 0u;
            jam_qjs_release_request_handles(rt->qjs_ctx);
            jam_qjs_set_active_req(rt->qjs_ctx, NULL);
            if (irc != 0 || rt->ctx.has_exception) {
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
        if (rt->arena) {
            jam_arena_destroy(rt->arena);
            rt->arena = NULL;
        }
        if (rt->qjs_ctx) {
            if (rt->ic_table && rt->desc) jam_qjs_clear_ic_table(rt->qjs_ctx, rt->ic_table, rt->desc->ic_site_count);
            jam_qjs_set_sched_outbox(rt->qjs_ctx, NULL);
            jam_qjs_context_free(rt->qjs_ctx);
        }
        if (rt->qjs_rt) jam_qjs_runtime_free(rt->qjs_rt);
        jam_sched_outbox_free(rt->sched_outbox);
        free(rt->owned_thunks);
        free(rt->owned_frames);
        free(rt->ic_table);
        free(rt->owned_shapes);
        free(rt->owned_shape_names);
        free(rt->pgo_sites);
        if (rt->image_base && rt->image_map_len > 0u) {
            munmap(rt->image_base, rt->image_map_len);
        }
        free(rt);
    }
#if defined(JAM_HAS_ASAN)
    release_zygote_qjs();
#endif
    if (ipc_fd >= 0) {
        close(ipc_fd);
    }
}

int32_t jam_worker_rt_has_qjs(const JamWorkerRt *rt) {
    return (rt && rt->qjs_ctx) ? 1 : 0;
}

int32_t jam_worker_has_pending_logs(const JamWorkerRt *rt) {
    return (rt && rt->qjs_ctx) ? jam_qjs_has_pending_logs(rt->qjs_ctx) : 0;
}

void jam_worker_rt_set_limits(JamWorkerRt *rt, uint32_t qjs_kb, uint32_t arena_kb, uint32_t max_response_bytes) {
    if (!rt) return;
    if (qjs_kb > 0 && rt->qjs_rt) {
        jam_qjs_set_memory_limit(rt->qjs_rt, (uint64_t)qjs_kb * 1024ull);
    }
    if (arena_kb > 0) {
        rt->arena_max_bytes = (size_t)arena_kb * 1024u;
        if (rt->arena) {
            jam_arena_set_max_bytes(rt->arena, rt->arena_max_bytes);
        }
    }
    if (max_response_bytes > 0) {
        rt->max_response_bytes = (max_response_bytes > JAM_IPC_HARD_MAX_BODY_BYTES)
            ? JAM_IPC_HARD_MAX_BODY_BYTES
            : max_response_bytes;
    }
}

void jam_worker_rt_trim_after_first_req(JamWorkerRt *rt) {
    (void)rt;
    trim_heap_pages();
}

int32_t jam_worker_rt_enable_pgo(JamWorkerRt *rt, uint32_t site_count) {
    if (!rt || site_count == 0u || site_count > 65536u) return -1;
    if (rt->req_active) return -3;
    if (rt->qjs_ctx) {
        if (jam_qjs_pgo_site_count(rt->qjs_ctx) >= site_count) return 0;
        return jam_qjs_init_pgo_sites(rt->qjs_ctx, site_count);
    }
    if (rt->pgo_sites && rt->pgo_site_count >= site_count) return 0;
    JamPgoSite *sites = (JamPgoSite *)calloc((size_t)site_count, sizeof(JamPgoSite));
    if (!sites) return -2;
    free(rt->pgo_sites);
    rt->pgo_sites = sites;
    rt->pgo_site_count = site_count;
    return 0;
}

uint64_t jam_worker_rt_export_pgo(
    const JamWorkerRt *rt,
    uint32_t start_idx,
    uint8_t *out_buf, size_t out_cap,
    uint32_t *out_next_idx, size_t out_next_cap
) {
    if (!out_next_idx || out_next_cap < 1u) return 0u;
    *out_next_idx = 0xFFFFFFFFu;
    if (!rt || !out_buf || out_cap < 36u) return 0u;
    uint32_t total = rt->qjs_ctx ? jam_qjs_pgo_site_count(rt->qjs_ctx) : rt->pgo_site_count;
    if (start_idx >= total) return 0u;
    size_t written = 0u;
    uint32_t idx = start_idx;
    while (idx < total) {
        JamPgoSite site;
        memset(&site, 0, sizeof(site));
        if (rt->qjs_ctx) {
            if (jam_qjs_pgo_get_site(rt->qjs_ctx, idx, &site) != 0) break;
        } else if (rt->pgo_sites) {
            site = rt->pgo_sites[idx];
        } else {
            break;
        }
        if (site.hit_count != 0u || site.alt_hits != 0u) {
            if (out_cap - written < 36u) {
                *out_next_idx = idx;
                return (uint64_t)written;
            }
            uint8_t *p = out_buf + written;
            jam_wr_u64(p + 0, site.target_id);
            jam_wr_u64(p + 8, site.hit_count);
            jam_wr_u32(p + 16, idx);
            jam_wr_u32(p + 20, site.kind);
            jam_wr_u32(p + 24, site.flags);
            jam_wr_u32(p + 28, site.alt_target);
            jam_wr_u32(p + 32, site.alt_hits);
            written += 36u;
        }
        idx++;
    }
    *out_next_idx = 0xFFFFFFFFu;
    return (uint64_t)written;
}

int32_t jam_worker_slot_init(
    JamWorkerRt *rt,
    uint32_t stream_id,
    const uint8_t *method, size_t method_len,
    const uint8_t *url, size_t url_len
) {
    if (!rt || !rt->arena || stream_id == 0u) {
        return -1;
    }
    jam_arena_reset(rt->arena);
    jam_arena_set_max_bytes(rt->arena, rt->arena_max_bytes);
    if (rt->qjs_ctx) {
        jam_qjs_clear_oom_hit(rt->qjs_ctx);
    }
    if (!method) method_len = 0;
    if (!url) url_len = 0;
    uint8_t *mcopy = method_len > 0 ? (uint8_t *)jam_arena_alloc(rt->arena, method_len, 1) : (uint8_t *)"";
    uint8_t *ucopy = url_len > 0 ? (uint8_t *)jam_arena_alloc(rt->arena, url_len, 1) : (uint8_t *)"";
    if ((method_len > 0 && !mcopy) || (url_len > 0 && !ucopy)) {
        jam_arena_reset(rt->arena);
        return -3;
    }
    if (method_len > 0) memcpy(mcopy, method, method_len);
    if (url_len > 0) memcpy(ucopy, url, url_len);

    memset(&rt->ctx, 0, sizeof(rt->ctx));
    rt->ctx.arena = rt->arena;
    rt->ctx.api = rt->api;
    rt->ctx.method_ptr = mcopy;
    rt->ctx.method_len = method_len;
    rt->ctx.url_ptr = ucopy;
    rt->ctx.url_len = url_len;
    rt->ctx.body_ptr = (const uint8_t *)"";
    rt->ctx.body_len = 0;
    rt->ctx.res_status = 200;
    rt->ctx.qjs_ctx = rt->qjs_ctx;
    rt->ctx.frames = rt->desc->frames;
    rt->ctx.frame_count = rt->desc->frame_count;
    rt->ctx.interrupt_flag = &g_worker_interrupt_flag;
    rt->ctx.stream_id = stream_id;
    rt->ctx.sched_outbox = rt->sched_outbox;
    rt->ctx.ic_table = rt->ic_table;
    rt->ctx.shape_table = rt->desc->shape_table;
    rt->ctx.ic_site_count = rt->desc->ic_site_count;
    rt->ctx.shape_count = rt->desc->shape_count;
    if (rt->pgo_sites && rt->pgo_site_count > 0u) {
        rt->ctx.pgo_sites = rt->pgo_sites;
        rt->ctx.pgo_site_count = rt->pgo_site_count;
        rt->ctx.abi_v7_flags |= JAM_ABI_V7_FLAG_PGO_CAPTURE;
    }
    rt->ctx.req_headers_ptr = (const uint8_t *)"";
    rt->req_active = 1;
    rt->req_handle_peak = 0u;
    if (jam_aot_profile_is_enabled()) jam_aot_profile_reset();
    return 0;
}

static void drain_aot_sync_steps(JamWorkerRt *rt) {
    int steps = 0;
    while (rt->ctx.has_pending && !rt->ctx.has_exception && !rt->ctx.is_timeout
           && g_worker_interrupt_flag == 0 && steps < 100000) {
        void *frame = rt->ctx.pending_frame;
        JamAsyncResumeFn fn = rt->ctx.pending_fn;
        uint32_t tag = rt->ctx.pending_tag;
        uint64_t lo = rt->ctx.pending_lo;
        uint64_t hi = rt->ctx.pending_hi;
        rt->ctx.has_pending = 0;
        rt->ctx.pending_frame = NULL;
        rt->ctx.pending_fn = NULL;
        if (fn) call_jam_worker_resume(fn, frame, tag, lo, hi);
        steps++;
    }
    if (rt->ctx.has_pending && !rt->ctx.has_exception && !rt->ctx.is_timeout
        && g_worker_interrupt_flag == 0) {
        static const char kStepCap[] = "JamRuntimeError: async coroutine exceeded synchronous resume step limit";
        rt->ctx.has_pending = 0;
        rt->ctx.pending_frame = NULL;
        rt->ctx.pending_fn = NULL;
        rt->api->throw_error(&rt->ctx, (const uint8_t *)kStepCap, sizeof(kStepCap) - 1u);
    }
}

int32_t jam_worker_slot_exec_sync(
    JamWorkerRt *rt,
    const uint8_t *body, size_t body_len,
    uint32_t cpu_budget_ms,
    uint64_t cpu_used_ns,
    uint64_t wall_deadline_ns,
    uint64_t *out_cpu_used_ns, size_t out_cpu_cap
) {
    if (!rt || !rt->req_active || !out_cpu_used_ns || out_cpu_cap < 1u) {
        return -1;
    }
    rt->ctx.body_ptr = (body && body_len > 0) ? body : (const uint8_t *)"";
    rt->ctx.body_len = (body && body_len > 0) ? body_len : 0u;
    if (rt->qjs_ctx) {
        jam_qjs_set_active_req(rt->qjs_ctx, &rt->ctx);
    }

    JamTimerState tstate;
    if (arm_stream_timers(cpu_budget_ms, cpu_used_ns, wall_deadline_ns, &tstate) != 0) {
        *out_cpu_used_ns = cpu_used_ns;
        if (rt->qjs_ctx) jam_qjs_set_active_req(rt->qjs_ctx, NULL);
        rt->api->throw_timeout(&rt->ctx);
        return 2;
    }

    (void)call_jam_worker_fetch(rt->desc->fetch_fn, &rt->ctx);
    drain_aot_sync_steps(rt);

    *out_cpu_used_ns = disarm_stream_timers(cpu_budget_ms, cpu_used_ns, wall_deadline_ns, &tstate);
    if (rt->qjs_ctx) {
        jam_qjs_set_active_req(rt->qjs_ctx, NULL);
    }
    if (g_worker_interrupt_flag != 0 || rt->ctx.is_timeout) {
        if (rt->qjs_ctx) jam_qjs_cancel_stream(rt->qjs_ctx, rt->ctx.stream_id);
        rt->api->throw_timeout(&rt->ctx);
        return 2;
    }
    if (rt->ctx.async_pending && !rt->ctx.res_ready && !rt->ctx.has_exception) {
        return 1;
    }
    return 0;
}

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
) {
    if (!rt || !rt->req_active || !out_cpu_used_ns || out_cpu_cap < 1u) {
        return -1;
    }
    if (!rt->image_base || resume_fn == 0) {
        return -2;
    }
    uintptr_t base = (uintptr_t)rt->image_base;
    uintptr_t target = (uintptr_t)resume_fn;
    if (target < base || target - base >= rt->image_code_size) {
        return -2;
    }
#if defined(__aarch64__)
    if ((target & 3u) != 0u) {
        return -2;
    }
#endif
    if (!rt->arena || rt->ctx.has_exception || rt->ctx.is_timeout || rt->ctx.res_ready) {
        return -3;
    }
    if (rt->qjs_ctx) {
        jam_qjs_set_active_req(rt->qjs_ctx, &rt->ctx);
    }

    JamTimerState tstate;
    if (arm_stream_timers(cpu_budget_ms, cpu_used_ns, wall_deadline_ns, &tstate) != 0) {
        *out_cpu_used_ns = cpu_used_ns;
        if (rt->qjs_ctx) jam_qjs_set_active_req(rt->qjs_ctx, NULL);
        rt->api->throw_timeout(&rt->ctx);
        return 2;
    }

    rt->ctx.async_pending = 0;
    JamAsyncResumeFn fn = NULL;
    void *fn_ptr = (void *)target;
    memcpy(&fn, &fn_ptr, sizeof(fn));
    call_jam_worker_resume(fn, (void *)(uintptr_t)frame_ptr, tag, lo, hi);
    drain_aot_sync_steps(rt);

    *out_cpu_used_ns = disarm_stream_timers(cpu_budget_ms, cpu_used_ns, wall_deadline_ns, &tstate);
    if (rt->qjs_ctx) {
        jam_qjs_set_active_req(rt->qjs_ctx, NULL);
    }
    if (g_worker_interrupt_flag != 0 || rt->ctx.is_timeout) {
        if (rt->qjs_ctx) jam_qjs_cancel_stream(rt->qjs_ctx, rt->ctx.stream_id);
        rt->api->throw_timeout(&rt->ctx);
        return 2;
    }
    if (rt->ctx.res_ready || rt->ctx.has_exception) {
        return 3;
    }
    if (rt->ctx.async_pending) {
        return 1;
    }
    return 0;
}

void jam_worker_slot_force_timeout(JamWorkerRt *rt, uint32_t stream_id) {
    if (!rt) return;
    if (rt->qjs_ctx) {
        jam_qjs_cancel_stream(rt->qjs_ctx, stream_id);
    }
    if (rt->req_active) {
        rt->api->throw_timeout(&rt->ctx);
    }
}

int32_t jam_worker_slot_prepare_response(
    JamWorkerRt *rt, uint32_t stream_id,
    uint16_t *out_status, size_t out_status_cap, uint8_t *out_ct, size_t out_ct_cap,
    uint16_t *out_ct_len, size_t out_ct_len_cap, uint64_t *out_body_len, size_t out_body_len_cap,
    int32_t *out_poisoned, size_t out_poisoned_cap, int32_t *out_is_streaming, size_t out_is_streaming_cap
) {
    if (!rt || !rt->req_active || !out_status || out_status_cap < 1u || !out_ct || out_ct_cap < 500u
        || !out_ct_len || out_ct_len_cap < 1u || !out_body_len || out_body_len_cap < 1u
        || !out_poisoned || out_poisoned_cap < 1u || !out_is_streaming || out_is_streaming_cap < 1u) return -1;
    *out_is_streaming = 0;
    int32_t poisoned = 0;
    if (rt->qjs_ctx && jam_qjs_oom_hit(rt->qjs_ctx)) {
        poisoned = 1;
    }
    if ((g_worker_interrupt_flag != 0 || rt->ctx.is_timeout) && rt->ctx.res_status != 408) {
        rt->api->throw_timeout(&rt->ctx);
        poisoned = 1;
    } else if (g_worker_interrupt_flag != 0 || rt->ctx.is_timeout) {
        poisoned = 1;
    } else if (rt->arena && jam_arena_oom(rt->arena) && !rt->ctx.is_timeout) {
        poisoned = 1;
        if (rt->ctx.res_status != 507) {
            static const char kArenaOom[] = "JamMemoryLimitError: per-request arena limit exceeded";
            rt->ctx.res_status = 507;
            rt->ctx.res_body_ptr = (const uint8_t *)kArenaOom;
            rt->ctx.res_body_len = sizeof(kArenaOom) - 1u;
            rt->ctx.res_ct_ptr = (const uint8_t *)"text/plain; charset=utf-8";
            rt->ctx.res_ct_len = 25u;
            rt->ctx.res_headers_ptr = NULL;
            rt->ctx.res_headers_len = 0u;
            rt->ctx.res_ready = 1;
        }
    }
    int is_stream = (!poisoned && !rt->ctx.is_timeout && !rt->ctx.has_exception
        && rt->qjs_ctx && jam_qjs_has_active_res_stream(rt->qjs_ctx, stream_id) != 0);
    uint64_t eff_body_len = 0ull;
    if (is_stream) {
        *out_poisoned = 0;
        *out_is_streaming = 1;
        g_worker_interrupt_flag = 0;
    } else {
    if (rt->qjs_ctx && (poisoned || rt->ctx.has_exception || !jam_qjs_has_wait_until(rt->qjs_ctx, stream_id))) {
        size_t pk = jam_qjs_req_handle_peak(rt->qjs_ctx);
        if (pk > rt->req_handle_peak) rt->req_handle_peak = pk;
        jam_qjs_cancel_stream(rt->qjs_ctx, stream_id);
        if (jam_qjs_has_pending_jobs(rt->qjs_ctx)) poisoned = 1;
    }
        *out_poisoned = poisoned;
        g_worker_interrupt_flag = 0;

        eff_body_len = (rt->ctx.res_body_ptr != NULL && rt->ctx.res_body_len > 0)
            ? rt->ctx.res_body_len
            : 0ull;
        uint64_t max_resp = rt->max_response_bytes > 0 ? (uint64_t)rt->max_response_bytes : (uint64_t)JAM_IPC_DEFAULT_MAX_BODY_BYTES;
        if (eff_body_len > max_resp) {
            static const char kBodyTooBig[] = "JamMemoryLimitError: response body exceeds IPC limit";
            rt->ctx.res_status = 507;
            rt->ctx.res_body_ptr = (const uint8_t *)kBodyTooBig;
            rt->ctx.res_body_len = sizeof(kBodyTooBig) - 1u;
            rt->ctx.res_ct_ptr = (const uint8_t *)"text/plain; charset=utf-8";
            rt->ctx.res_ct_len = 25u;
            rt->ctx.res_headers_ptr = NULL;
            rt->ctx.res_headers_len = 0u;
            eff_body_len = rt->ctx.res_body_len;
        }
        rt->ctx.res_body_len = eff_body_len;
    }

    int32_t st_val = rt->ctx.res_status;
    if (st_val < 100 || st_val > 599) {
        st_val = 200;
    }
    *out_status = (uint16_t)st_val;
    uint16_t ct_len = rt->ctx.res_ct_len < 500u ? (uint16_t)rt->ctx.res_ct_len : 500u;
    if (ct_len > 0 && rt->ctx.res_ct_ptr) {
        memcpy(out_ct, rt->ctx.res_ct_ptr, ct_len);
    } else {
        ct_len = 0u;
    }
    *out_ct_len = ct_len;
    *out_body_len = eff_body_len;
    return 0;
}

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
) {
    if (!rt || !rt->req_active || !rt->qjs_ctx
        || !out_cpu_used_ns || out_cpu_cap < 1u
        || !out_len || out_len_cap < 1u
        || !out_flags || out_flags_cap < 1u) {
        return -1;
    }
    *out_len = 0u;
    *out_flags = 0u;
    if (invoke_pull == 0 || !jam_qjs_res_stream_needs_pull(rt->qjs_ctx)) {
        *out_cpu_used_ns = cpu_used_ns;
        return jam_qjs_step_res_stream(rt->qjs_ctx, &rt->ctx, 0, out_buf, out_cap, out_len, out_flags);
    }
    uint32_t eff_cpu = cpu_budget_ms > 0u ? cpu_budget_ms : default_cpu_ms;
    JamTimerState tstate;
    if (arm_stream_timers(eff_cpu, cpu_used_ns, wall_deadline_ns, &tstate) != 0) {
        *out_cpu_used_ns = cpu_used_ns;
        *out_len = 0u;
        *out_flags = 0u;
        g_worker_interrupt_flag = 0;
        return 1;
    }
    int32_t rc = jam_qjs_step_res_stream(rt->qjs_ctx, &rt->ctx, 1, out_buf, out_cap, out_len, out_flags);
    *out_cpu_used_ns = disarm_stream_timers(eff_cpu, cpu_used_ns, wall_deadline_ns, &tstate);
    if (rc == 1 || g_worker_interrupt_flag != 0 || rt->ctx.is_timeout) {
        *out_len = 0u;
        *out_flags = 0u;
        g_worker_interrupt_flag = 0;
        return 1;
    }
    return rc;
}

uint64_t jam_worker_slot_copy_body(
    const JamWorkerRt *rt,
    uint64_t offset,
    uint8_t *out_buf, size_t out_cap
) {
    if (!rt || !rt->req_active || !out_buf || out_cap == 0) {
        return 0;
    }
    const JamRequestCtx *ctx = &rt->ctx;
    if (!ctx->res_body_ptr || offset >= ctx->res_body_len) {
        return 0;
    }
    uint64_t rem = ctx->res_body_len - offset;
    size_t take = rem < (uint64_t)out_cap ? (size_t)rem : out_cap;
    memcpy(out_buf, ctx->res_body_ptr + offset, take);
    return (uint64_t)take;
}
int32_t jam_worker_slot_set_req_headers(JamWorkerRt *rt, const uint8_t *hdrs, size_t len) {
    if (!rt || !rt->arena || !rt->req_active) return -1;
    if (!hdrs || len == 0u) { rt->ctx.req_headers_ptr = (const uint8_t *)""; rt->ctx.req_headers_len = 0u; return 0; }
    uint8_t *copy = (uint8_t *)jam_arena_alloc(rt->arena, len, 1u);
    if (!copy) return -3;
    memcpy(copy, hdrs, len); rt->ctx.req_headers_ptr = copy; rt->ctx.req_headers_len = len; return 0;
}
uint64_t jam_worker_slot_copy_res_headers(const JamWorkerRt *rt, uint64_t off, uint8_t *out, size_t cap) {
    if (!rt || !rt->req_active || !out || cap == 0u || !rt->ctx.res_headers_ptr || off >= rt->ctx.res_headers_len) return 0u;
    uint64_t rem = rt->ctx.res_headers_len - off; size_t take = rem < (uint64_t)cap ? (size_t)rem : cap;
    memcpy(out, rt->ctx.res_headers_ptr + off, take); return (uint64_t)take;
}
uint64_t jam_worker_arena_stage_bytes(JamWorkerRt *rt, const uint8_t *data, size_t len) {
    if (!rt || !rt->arena || !rt->req_active || !data || len == 0u) return 0u;
    uint8_t *dst = (uint8_t *)jam_arena_alloc(rt->arena, len, 8u);
    if (!dst) return 0u;
    memcpy(dst, data, len); return (uint64_t)(uintptr_t)dst;
}

void jam_worker_slot_finish(JamWorkerRt *rt, uint32_t stream_id) {
    if (!rt) return;
    if (rt->req_active && jam_aot_profile_is_enabled()) {
        size_t pk = rt->req_handle_peak;
        if (rt->qjs_ctx) {
            size_t pk2 = jam_qjs_req_handle_peak(rt->qjs_ctx);
            if (pk2 > pk) pk = pk2;
        }
        jam_aot_profile_dump_stderr(rt->arena ? jam_arena_used(rt->arena) : 0u, pk);
    }
    rt->req_handle_peak = 0u;
    if (rt->qjs_ctx) {
        jam_qjs_detach_awaits(rt->qjs_ctx);
        jam_qjs_cancel_stream(rt->qjs_ctx, stream_id);
        jam_qjs_set_active_req(rt->qjs_ctx, NULL);
        jam_qjs_clear_oom_hit(rt->qjs_ctx);
    }
    if (rt->sched_outbox) jam_sched_outbox_clear(rt->sched_outbox);
    if (rt->arena) {
        jam_arena_reset(rt->arena);
    }
    g_worker_interrupt_flag = 0;
    rt->req_active = 0;
    memset(&rt->ctx, 0, sizeof(rt->ctx));
}

static void shm_wake_host(JamShmSlot *s, int32_t done_efd) {
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    if (__atomic_load_n(&s->host_sleeping, __ATOMIC_ACQUIRE) != 0u && done_efd >= 0) {
        uint64_t one = 1ull;
        ssize_t n = write((int)done_efd, &one, sizeof(one));
        (void)n;
    }
}

int32_t jam_worker_shm_exec_fast(
    JamWorkerRt *rt, void *shm_ptr, int32_t done_efd, uint32_t default_cpu_ms,
    uint64_t *out_fallback_meta, size_t out_meta_cap
) {
    if (!rt || !shm_ptr || !out_fallback_meta || out_meta_cap < 5u) return -1;
    JamShmSlot *s = (JamShmSlot *)shm_ptr;
    uint32_t stream_id = s->stream_id;
    uint32_t cpu_budget_ms = s->cpu_budget_ms;
    uint32_t wall_timeout_ms = s->wall_timeout_ms;
    uint16_t method_len = s->method_len;
    uint16_t target_len = s->target_len;
    uint32_t body_len = s->body_len;
    uint32_t req_hdrs_len = s->req_hdrs_len;
    if (stream_id == 0u || method_len > 64u || target_len > 4096u ||
        req_hdrs_len > (size_t)JAM_SHM_MAX_HDRS || body_len > (size_t)JAM_SHM_REQ_CAP ||
        (size_t)method_len + (size_t)target_len + (size_t)req_hdrs_len + (size_t)body_len > (size_t)JAM_SHM_REQ_CAP) {
        __atomic_store_n(&s->state, JAM_SHM_STATE_CLOSED, __ATOMIC_RELEASE);
        shm_wake_host(s, done_efd);
        return -1;
    }
    uint32_t eff_cpu = (cpu_budget_ms > 0u) ? cpu_budget_ms : default_cpu_ms;
    uint64_t wall_deadline_ns = (wall_timeout_ms > 0u)
        ? jam_now_ns() + (uint64_t)wall_timeout_ms * 1000000ull
        : 0ull;
    const uint8_t *method = s->req_buf;
    const uint8_t *target = s->req_buf + method_len;
    const uint8_t *req_hdrs = target + target_len;
    const uint8_t *req_body = req_hdrs + req_hdrs_len;
    if (jam_worker_slot_init(rt, stream_id, method, (size_t)method_len, target, (size_t)target_len) != 0 ||
        (req_hdrs_len > 0u && jam_worker_slot_set_req_headers(rt, req_hdrs, (size_t)req_hdrs_len) != 0)) {
        __atomic_store_n(&s->state, JAM_SHM_STATE_CLOSED, __ATOMIC_RELEASE);
        shm_wake_host(s, done_efd);
        return -1;
    }
    uint64_t cpu_used_ns = 0ull;
    int32_t exec_rc = jam_worker_slot_exec_sync(rt, req_body, (size_t)body_len, eff_cpu, 0ull, wall_deadline_ns, &cpu_used_ns, 1u);
    int has_sched = (rt->sched_outbox && jam_sched_outbox_len(rt->sched_outbox) > 0u);
    int has_logs = (rt->qjs_ctx && jam_qjs_has_pending_logs(rt->qjs_ctx) != 0);
    int has_wu = (rt->qjs_ctx && jam_qjs_has_wait_until(rt->qjs_ctx, stream_id) != 0);
    size_t hdrs_len = rt->ctx.res_headers_len;
    int too_large = (!rt->ctx.is_timeout && !rt->ctx.has_exception && rt->ctx.res_ready
        && (rt->ctx.res_body_len <= (size_t)rt->max_response_bytes)
        && (hdrs_len > (size_t)JAM_SHM_MAX_HDRS || rt->ctx.res_body_len > (size_t)JAM_SHM_RES_CAP
            || (size_t)rt->ctx.res_ct_len + hdrs_len + rt->ctx.res_body_len > (size_t)JAM_SHM_RES_CAP));
    int is_streaming = (!rt->ctx.is_timeout && !rt->ctx.has_exception
        && rt->qjs_ctx && jam_qjs_has_active_res_stream(rt->qjs_ctx, stream_id) != 0);
    if (exec_rc != 1 && !has_sched && !has_logs && !has_wu && !too_large && !is_streaming) {
        uint16_t status = 200u, ct_len = 0u;
        uint8_t ct_tmp[512];
        uint64_t res_body_len = 0ull;
        int32_t poisoned = 0, is_stream_out = 0;
        int32_t prc = jam_worker_slot_prepare_response(
            rt, stream_id, &status, 1u, ct_tmp, sizeof(ct_tmp), &ct_len, 1u,
            &res_body_len, 1u, &poisoned, 1u, &is_stream_out, 1u);
        size_t res_hdrs_len = (rt->ctx.res_ready && !rt->ctx.is_timeout && !rt->ctx.has_exception && !poisoned && rt->ctx.res_headers_ptr)
            ? (size_t)rt->ctx.res_headers_len : 0u;
        if (prc == 0 && res_hdrs_len <= (size_t)JAM_SHM_MAX_HDRS && res_body_len <= (size_t)JAM_SHM_RES_CAP
            && (size_t)ct_len + res_hdrs_len + res_body_len <= (size_t)JAM_SHM_RES_CAP) {
            if (ct_len > 0u) memcpy(s->res_buf, ct_tmp, (size_t)ct_len);
            if (res_hdrs_len > 0u) memcpy(s->res_buf + ct_len, rt->ctx.res_headers_ptr, res_hdrs_len);
            if (res_body_len > 0ull) {
                uint64_t copied = jam_worker_slot_copy_body(rt, 0ull, s->res_buf + ct_len + res_hdrs_len, (size_t)res_body_len);
                if (copied != res_body_len) res_body_len = copied;
            }
            __atomic_store_n(&s->res_stream_id, stream_id, __ATOMIC_RELAXED);
            __atomic_store_n(&s->res_status, status, __ATOMIC_RELAXED);
            __atomic_store_n(&s->res_ct_len, ct_len, __ATOMIC_RELAXED);
            __atomic_store_n(&s->res_hdrs_len, (uint32_t)res_hdrs_len, __ATOMIC_RELAXED);
            __atomic_store_n(&s->res_body_len, (uint32_t)res_body_len, __ATOMIC_RELAXED);
            __atomic_store_n(&s->res_poisoned, (uint32_t)(poisoned != 0 ? 1u : 0u), __ATOMIC_RELAXED);
            jam_worker_slot_finish(rt, stream_id);
            __atomic_store_n(&s->state, JAM_SHM_STATE_RES_READY, __ATOMIC_RELEASE);
            shm_wake_host(s, done_efd);
            return (poisoned != 0) ? 3 : 0;
        }
    }
    /* Fallback to AF_UNIX for async timers/fetches, console logs, or large responses. */
    out_fallback_meta[0] = (uint64_t)stream_id;
    out_fallback_meta[1] = ((uint64_t)wall_timeout_ms << 32) | (uint64_t)eff_cpu;
    out_fallback_meta[2] = wall_deadline_ns;
    out_fallback_meta[3] = cpu_used_ns;
    out_fallback_meta[4] = (uint64_t)(exec_rc < 0 ? 0 : exec_rc);
    __atomic_store_n(&s->state, JAM_SHM_STATE_WORKER_FALLBACK, __ATOMIC_RELEASE);
    shm_wake_host(s, done_efd);
    return 2;
}

int32_t jam_worker_qjs_has_pending_jobs(const JamWorkerRt *rt) {
    return (rt && rt->qjs_ctx) ? jam_qjs_has_pending_jobs(rt->qjs_ctx) : 0;
}

uint64_t jam_worker_drain_sched_events(JamWorkerRt *rt, JamSchedEvent *out, size_t out_cap) {
    return (!rt || !rt->sched_outbox) ? 0 : jam_sched_outbox_drain(rt->sched_outbox, out, out_cap);
}
uint64_t jam_worker_drain_logs(
    JamWorkerRt *rt, uint8_t *out_buf, size_t out_cap, uint32_t *out_dropped, size_t out_dropped_cap
) {
    if (!rt || !rt->qjs_ctx) {
        if (out_dropped && out_dropped_cap > 0) out_dropped[0] = 0u;
        return 0;
    }
    return jam_qjs_drain_logs(rt->qjs_ctx, out_buf, out_cap, out_dropped, out_dropped_cap);
}
uint64_t jam_worker_qjs_take_settled_fetches(JamWorkerRt *rt, uint32_t *out_gens, size_t out_gens_cap) {
    return (!rt || !rt->qjs_ctx) ? 0 : jam_qjs_take_settled_fetches(rt->qjs_ctx, out_gens, out_gens_cap);
}

static int32_t run_qjs_step(
    JamWorkerRt *rt, int32_t is_req, int is_timer, uint32_t timer_id,
    uint32_t cpu_budget_ms, uint64_t cpu_used_ns, uint64_t wall_deadline_ns,
    uint32_t default_cpu_ms, uint64_t *out_cpu_used_ns, size_t out_cpu_cap
) {
    if (!rt || !rt->qjs_ctx || !out_cpu_used_ns || out_cpu_cap < 1u) return 0;
    if (is_req && rt->req_active) {
        JamTimerState tstate;
        if (arm_stream_timers(cpu_budget_ms, cpu_used_ns, wall_deadline_ns, &tstate) != 0) {
            *out_cpu_used_ns = cpu_used_ns;
            return 1;
        }
        if (is_timer) jam_qjs_invoke_timer(rt->qjs_ctx, timer_id, &rt->ctx);
        else jam_qjs_pump_pending_jobs(rt->qjs_ctx, &rt->ctx);
        *out_cpu_used_ns = disarm_stream_timers(cpu_budget_ms, cpu_used_ns, wall_deadline_ns, &tstate);
        if (g_worker_interrupt_flag != 0 || rt->ctx.is_timeout) return 1;
        return rt->ctx.has_exception ? 2 : 0;
    }
    JamRequestCtx orphan_ctx;
    memset(&orphan_ctx, 0, sizeof(orphan_ctx));
    orphan_ctx.api = rt->api;
    orphan_ctx.interrupt_flag = &g_worker_interrupt_flag;
    orphan_ctx.sched_outbox = rt->sched_outbox;
    g_worker_interrupt_flag = 0;
    g_vtimer_armed = 0;
    g_worker_in_exec = 1;
    arm_itimer_ms(1, default_cpu_ms > 0 ? default_cpu_ms : (is_timer ? 250u : 100u));
    if (is_timer) jam_qjs_invoke_timer(rt->qjs_ctx, timer_id, &orphan_ctx);
    else jam_qjs_pump_pending_jobs(rt->qjs_ctx, &orphan_ctx);
    g_worker_in_exec = 0;
    arm_itimer_ms(1, 0);
    int32_t rc = (g_worker_interrupt_flag != 0 || (!is_timer && jam_qjs_has_pending_jobs(rt->qjs_ctx))) ? 4 : 0;
    g_worker_interrupt_flag = 0;
    *out_cpu_used_ns = cpu_used_ns;
    return rc;
}

int32_t jam_worker_qjs_invoke_timer(
    JamWorkerRt *rt, int32_t is_req, uint32_t timer_id,
    uint32_t cpu_budget_ms, uint64_t cpu_used_ns, uint64_t wall_deadline_ns,
    uint32_t default_cpu_ms, uint64_t *out_cpu_used_ns, size_t out_cpu_cap
) {
    return run_qjs_step(rt, is_req, 1, timer_id, cpu_budget_ms, cpu_used_ns,
                        wall_deadline_ns, default_cpu_ms, out_cpu_used_ns, out_cpu_cap);
}

int32_t jam_worker_qjs_pump_jobs(
    JamWorkerRt *rt, int32_t is_req,
    uint32_t cpu_budget_ms, uint64_t cpu_used_ns, uint64_t wall_deadline_ns,
    uint32_t default_cpu_ms, uint64_t *out_cpu_used_ns, size_t out_cpu_cap
) {
    return run_qjs_step(rt, is_req, 0, 0, cpu_budget_ms, cpu_used_ns,
                        wall_deadline_ns, default_cpu_ms, out_cpu_used_ns, out_cpu_cap);
}

int32_t jam_worker_qjs_finalize_fetch(
    JamWorkerRt *rt, uint32_t fetch_slot, uint32_t gen,
    uint32_t cpu_budget_ms, uint64_t cpu_used_ns, uint64_t wall_deadline_ns,
    uint64_t *out_cpu_used_ns, size_t out_cpu_cap
) {
    if (!rt || !rt->qjs_ctx || !rt->req_active || !out_cpu_used_ns || out_cpu_cap < 1u) return 0;
    JamTimerState tstate;
    if (arm_stream_timers(cpu_budget_ms, cpu_used_ns, wall_deadline_ns, &tstate) != 0) {
        *out_cpu_used_ns = cpu_used_ns;
        jam_qjs_cancel_stream(rt->qjs_ctx, rt->ctx.stream_id);
        rt->api->throw_timeout(&rt->ctx);
        return 2;
    }
    int32_t frc = jam_qjs_finalize_fetch(rt->qjs_ctx, fetch_slot, gen, &rt->ctx);
    *out_cpu_used_ns = disarm_stream_timers(cpu_budget_ms, cpu_used_ns, wall_deadline_ns, &tstate);
    if (g_worker_interrupt_flag != 0 || rt->ctx.is_timeout) {
        jam_qjs_cancel_stream(rt->qjs_ctx, rt->ctx.stream_id);
        rt->api->throw_timeout(&rt->ctx);
        return 2;
    }
    return frc;
}

uint64_t jam_worker_drain_fetch_cmds(JamWorkerRt *rt, uint8_t *out_buf, size_t out_cap) {
    return (rt && rt->qjs_ctx) ? jam_qjs_drain_fetch_cmds(rt->qjs_ctx, out_buf, out_cap) : 0;
}
int32_t jam_worker_has_pending_fetch_cmds(const JamWorkerRt *rt) {
    return (rt && rt->qjs_ctx) ? jam_qjs_has_pending_fetch_cmds(rt->qjs_ctx) : 0;
}

int32_t jam_worker_deliver_fetch_event(
    JamWorkerRt *rt, uint32_t kind, uint32_t subfetch_id, uint32_t flags, uint32_t code,
    const uint8_t *data, size_t len,
    uint32_t cpu_budget_ms, uint64_t cpu_used_ns, uint64_t wall_deadline_ns,
    uint64_t *out_cpu_used_ns, size_t out_cpu_cap
) {
    if (!rt || !rt->qjs_ctx || !rt->req_active || !out_cpu_used_ns || out_cpu_cap < 1u) return 0;
    JamTimerState tstate;
    if (arm_stream_timers(cpu_budget_ms, cpu_used_ns, wall_deadline_ns, &tstate) != 0) {
        *out_cpu_used_ns = cpu_used_ns;
        jam_qjs_cancel_stream(rt->qjs_ctx, rt->ctx.stream_id);
        rt->api->throw_timeout(&rt->ctx);
        return 2;
    }
    int32_t drc = jam_qjs_deliver_fetch_event(rt->qjs_ctx, &rt->ctx, kind, subfetch_id, flags, code, data, len);
    *out_cpu_used_ns = disarm_stream_timers(cpu_budget_ms, cpu_used_ns, wall_deadline_ns, &tstate);
    if (g_worker_interrupt_flag != 0 || rt->ctx.is_timeout) {
        jam_qjs_cancel_stream(rt->qjs_ctx, rt->ctx.stream_id);
        rt->api->throw_timeout(&rt->ctx);
        return 2;
    }
    return drc;
}

uint64_t jam_worker_drain_ws_cmds(JamWorkerRt *rt, uint8_t *out_buf, size_t out_cap) {
    return (rt && rt->qjs_ctx) ? jam_qjs_drain_ws_cmds(rt->qjs_ctx, out_buf, out_cap) : 0;
}
int32_t jam_worker_has_pending_ws_cmds(const JamWorkerRt *rt) {
    return (rt && rt->qjs_ctx) ? jam_qjs_has_pending_ws_cmds(rt->qjs_ctx) : 0;
}

int32_t jam_worker_deliver_ws_event(
    JamWorkerRt *rt, uint32_t kind, uint32_t ws_id, uint32_t flags, uint32_t code, uint32_t error_code,
    const uint8_t *proto, size_t proto_len,
    const uint8_t *data, size_t len,
    uint32_t cpu_budget_ms, uint64_t cpu_used_ns, uint64_t wall_deadline_ns,
    uint64_t *out_cpu_used_ns, size_t out_cpu_cap
) {
    if (!rt || !rt->qjs_ctx || !rt->req_active || !out_cpu_used_ns || out_cpu_cap < 1u) return 0;
    JamTimerState tstate;
    if (arm_stream_timers(cpu_budget_ms, cpu_used_ns, wall_deadline_ns, &tstate) != 0) {
        *out_cpu_used_ns = cpu_used_ns;
        jam_qjs_cancel_stream(rt->qjs_ctx, rt->ctx.stream_id);
        rt->api->throw_timeout(&rt->ctx);
        return 2;
    }
    int32_t drc = jam_qjs_deliver_ws_event(rt->qjs_ctx, &rt->ctx, kind, ws_id, flags, code, error_code, proto, proto_len, data, len);
    *out_cpu_used_ns = disarm_stream_timers(cpu_budget_ms, cpu_used_ns, wall_deadline_ns, &tstate);
    if (g_worker_interrupt_flag != 0 || rt->ctx.is_timeout) {
        jam_qjs_cancel_stream(rt->qjs_ctx, rt->ctx.stream_id);
        rt->api->throw_timeout(&rt->ctx);
        return 2;
    }
    return drc;
}

uint64_t jam_worker_drain_cache_cmds(JamWorkerRt *rt, uint8_t *out_buf, size_t out_cap) {
    return (rt && rt->qjs_ctx) ? jam_qjs_drain_cache_cmds(rt->qjs_ctx, out_buf, out_cap) : 0;
}
int32_t jam_worker_has_pending_cache_cmds(const JamWorkerRt *rt) {
    return (rt && rt->qjs_ctx) ? jam_qjs_has_pending_cache_cmds(rt->qjs_ctx) : 0;
}

int32_t jam_worker_deliver_cache_res(
    JamWorkerRt *rt, uint32_t req_id, uint32_t op, int32_t status, uint32_t flags, int32_t bucket_index,
    const uint8_t *data, size_t len,
    uint32_t cpu_budget_ms, uint64_t cpu_used_ns, uint64_t wall_deadline_ns,
    uint64_t *out_cpu_used_ns, size_t out_cpu_cap
) {
    if (!rt || !rt->qjs_ctx || !rt->req_active || !out_cpu_used_ns || out_cpu_cap < 1u) return 0;
    JamTimerState tstate;
    if (arm_stream_timers(cpu_budget_ms, cpu_used_ns, wall_deadline_ns, &tstate) != 0) {
        *out_cpu_used_ns = cpu_used_ns;
        jam_qjs_cancel_stream(rt->qjs_ctx, rt->ctx.stream_id);
        rt->api->throw_timeout(&rt->ctx);
        return 2;
    }
    int32_t drc = jam_qjs_deliver_cache_res(rt->qjs_ctx, &rt->ctx, req_id, op, status, flags, bucket_index, data, len);
    *out_cpu_used_ns = disarm_stream_timers(cpu_budget_ms, cpu_used_ns, wall_deadline_ns, &tstate);
    if (g_worker_interrupt_flag != 0 || rt->ctx.is_timeout) {
        jam_qjs_cancel_stream(rt->qjs_ctx, rt->ctx.stream_id);
        rt->api->throw_timeout(&rt->ctx);
        return 2;
    }
    return drc;
}
