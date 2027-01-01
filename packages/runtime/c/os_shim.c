#include "os_shim.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <libproc.h>
#include <sys/event.h>
#include <sys/sysctl.h>
#elif defined(__linux__)
#include <linux/futex.h>
#include <linux/memfd.h>
#include <sched.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#endif

uint64_t jam_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

int64_t jam_os_wall_time_sec(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
        return 0;
    }
    return (int64_t)ts.tv_sec;
}

int64_t jam_os_wall_time_ms(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0) {
        return 0;
    }
    int64_t sec = (int64_t)ts.tv_sec;
    int64_t max_sec = (INT64_MAX - 999) / 1000;
    int64_t min_sec = (INT64_MIN + 999) / 1000;
    if (sec > max_sec) return INT64_MAX;
    if (sec < min_sec) return INT64_MIN;
    return sec * 1000 + (int64_t)(ts.tv_nsec / 1000000);
}

int32_t jam_os_fill_random(uint8_t *buf, size_t len) {
    if (!buf && len > 0) {
        return -1;
    }
    if (len == 0) {
        return 0;
    }
#if defined(__APPLE__)
    arc4random_buf(buf, len);
    return 0;
#elif defined(__linux__)
    size_t off = 0;
    while (off < len) {
        ssize_t n = syscall(SYS_getrandom, buf + off, len - off, 0u);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -2;
        }
        if (n == 0) {
            return -2;
        }
        off += (size_t)n;
    }
    return 0;
#else
    (void)buf;
    (void)len;
    return -3;
#endif
}

static void set_fd_cloexec(int fd) {
    if (fd >= 0) {
        (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
    }
}

static int set_fd_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    return flags < 0 ? -1 : fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

int32_t jam_os_fd_set_nonblocking(int32_t fd) {
    return (int32_t)set_fd_nonblocking((int)fd);
}

int32_t jam_os_ev_create(void) {
#if defined(__APPLE__)
    int fd = kqueue();
    if (fd < 0) {
        return -1;
    }
    set_fd_cloexec(fd);
    return (int32_t)fd;
#elif defined(__linux__)
    int fd = epoll_create1(EPOLL_CLOEXEC);
    return (fd < 0) ? -1 : (int32_t)fd;
#else
    return -1;
#endif
}

#if defined(__APPLE__)
static int kq_apply_changes(int kq, int fd, int op, uint32_t events, uint64_t token) {
    struct kevent kev[2];
    struct kevent out[2];
    int ignore_del[2] = { 0, 0 };
    int n = 0;

    if (op == JAM_EV_DEL) {
        EV_SET(&kev[0], (uintptr_t)fd, EVFILT_READ, (uint16_t)(EV_DELETE | EV_RECEIPT), 0, 0, NULL);
        EV_SET(&kev[1], (uintptr_t)fd, EVFILT_WRITE, (uint16_t)(EV_DELETE | EV_RECEIPT), 0, 0, NULL);
        ignore_del[0] = 1;
        ignore_del[1] = 1;
        n = 2;
    } else if (op == JAM_EV_ADD || op == JAM_EV_MOD) {
        int want_r = (events & JAM_EV_READ) != 0u;
        int want_w = (events & JAM_EV_WRITE) != 0u;
        if (want_r) {
            EV_SET(&kev[n], (uintptr_t)fd, EVFILT_READ, (uint16_t)(EV_ADD | EV_ENABLE | EV_RECEIPT), 0, 0, (void *)(uintptr_t)token);
            ignore_del[n] = 0;
            n++;
        } else if (op == JAM_EV_MOD) {
            EV_SET(&kev[n], (uintptr_t)fd, EVFILT_READ, (uint16_t)(EV_DELETE | EV_RECEIPT), 0, 0, NULL);
            ignore_del[n] = 1;
            n++;
        }
        if (want_w) {
            EV_SET(&kev[n], (uintptr_t)fd, EVFILT_WRITE, (uint16_t)(EV_ADD | EV_ENABLE | EV_RECEIPT), 0, 0, (void *)(uintptr_t)token);
            ignore_del[n] = 0;
            n++;
        } else if (op == JAM_EV_MOD) {
            EV_SET(&kev[n], (uintptr_t)fd, EVFILT_WRITE, (uint16_t)(EV_DELETE | EV_RECEIPT), 0, 0, NULL);
            ignore_del[n] = 1;
            n++;
        }
        if (n == 0) {
            return 0;
        }
    } else {
        return -1;
    }

    int rc = kevent(kq, kev, n, out, n, NULL);
    if (rc < 0) {
        return -1;
    }
    for (int i = 0; i < rc; i++) {
        if ((out[i].flags & EV_ERROR) != 0 && out[i].data != 0) {
            if (ignore_del[i] && (out[i].data == ENOENT || out[i].data == EBADF)) {
                continue;
            }
            return -1;
        }
    }
    return 0;
}
#endif

int32_t jam_os_ev_ctl(int32_t ev_fd, int32_t op, int32_t fd, uint32_t events, uint64_t token) {
    if (ev_fd < 0 || fd < 0) {
        return -1;
    }
#if defined(__APPLE__)
    return kq_apply_changes((int)ev_fd, (int)fd, op, events, token);
#elif defined(__linux__)
    int ep_op = 0;
    if (op == JAM_EV_ADD) {
        ep_op = EPOLL_CTL_ADD;
    } else if (op == JAM_EV_MOD) {
        ep_op = EPOLL_CTL_MOD;
    } else if (op == JAM_EV_DEL) {
        ep_op = EPOLL_CTL_DEL;
    } else {
        return -1;
    }
    struct epoll_event ev;
    memset(&ev, 0, sizeof(ev));
    ev.events = ((events & JAM_EV_READ) != 0u ? (uint32_t)(EPOLLIN | EPOLLRDHUP) : 0u)
        | ((events & JAM_EV_WRITE) != 0u ? (uint32_t)EPOLLOUT : 0u);
    ev.data.u64 = token;
    if (epoll_ctl((int)ev_fd, ep_op, (int)fd, (op == JAM_EV_DEL) ? NULL : &ev) != 0) {
        if (op == JAM_EV_DEL && (errno == ENOENT || errno == EBADF)) {
            return 0;
        }
        return -1;
    }
    return 0;
#else
    (void)op;
    (void)events;
    (void)token;
    return -1;
#endif
}

int32_t jam_os_ev_wait(
    int32_t ev_fd,
    uint64_t *out_tokens, size_t out_tokens_cap,
    uint32_t *out_events, size_t out_events_cap,
    int32_t timeout_ms
) {
    if (ev_fd < 0 || !out_tokens || !out_events || out_tokens_cap == 0 || out_events_cap == 0) {
        return -1;
    }
    size_t cap = out_tokens_cap < out_events_cap ? out_tokens_cap : out_events_cap;
    if (cap > 64u) {
        cap = 64u;
    }
#if defined(__APPLE__)
    struct kevent evs[64];
    struct timespec ts;
    struct timespec *pts = NULL;
    if (timeout_ms >= 0) {
        ts.tv_sec = (time_t)(timeout_ms / 1000);
        ts.tv_nsec = (long)(timeout_ms % 1000) * 1000000L;
        pts = &ts;
    }
    int n = kevent((int)ev_fd, NULL, 0, evs, (int)cap, pts);
    if (n < 0) {
        return (errno == EINTR) ? -2 : -1;
    }
    for (int i = 0; i < n; i++) {
        uint32_t mask = 0u;
        if (evs[i].filter == EVFILT_READ) {
            mask |= JAM_EV_READ;
        } else if (evs[i].filter == EVFILT_WRITE) {
            mask |= JAM_EV_WRITE;
        }
        if ((evs[i].flags & EV_EOF) != 0) {
            mask |= JAM_EV_HUP;
        }
        if ((evs[i].flags & EV_ERROR) != 0) {
            mask |= JAM_EV_ERR;
        }
        out_tokens[i] = (uint64_t)(uintptr_t)evs[i].udata;
        out_events[i] = mask;
    }
    return (int32_t)n;
#elif defined(__linux__)
    struct epoll_event evs[64];
    int n = epoll_wait((int)ev_fd, evs, (int)cap, timeout_ms);
    if (n < 0) {
        return (errno == EINTR) ? -2 : -1;
    }
    for (int i = 0; i < n; i++) {
        uint32_t evf = evs[i].events;
        uint32_t mask = 0u;
        if ((evf & EPOLLIN) != 0u) {
            mask |= JAM_EV_READ;
        }
        if ((evf & EPOLLOUT) != 0u) {
            mask |= JAM_EV_WRITE;
        }
        if ((evf & (EPOLLHUP | EPOLLRDHUP)) != 0u) {
            mask |= JAM_EV_HUP;
        }
        if ((evf & EPOLLERR) != 0u) {
            mask |= JAM_EV_ERR;
        }
        out_tokens[i] = evs[i].data.u64;
        out_events[i] = mask;
    }
    return (int32_t)n;
#else
    (void)timeout_ms;
    return -1;
#endif
}

int32_t jam_os_tcp_listen_host(const uint8_t *host, size_t host_len, uint16_t port, int32_t reuseport) {
    if (!host || host_len == 0 || host_len >= 128u || memchr(host, '\0', host_len) != NULL) {
        return -1;
    }
    char hbuf[128];
    memcpy(hbuf, host, host_len);
    hbuf[host_len] = '\0';

    /* Only strip brackets when the inner string parses strictly as an IPv6 literal. */
    const char *addr_str = hbuf;
    struct in_addr v4;
    struct in6_addr v6;
    int is_v6 = 0;
    if (host_len >= 2u && hbuf[0] == '[' && hbuf[host_len - 1u] == ']') {
        hbuf[host_len - 1u] = '\0';
        if (inet_pton(AF_INET6, hbuf + 1, &v6) != 1) {
            return -1;
        }
        addr_str = hbuf + 1;
        is_v6 = 1;
    } else {
        if (strcmp(addr_str, "localhost") == 0) {
            addr_str = "127.0.0.1";
        } else if (strcmp(addr_str, "*") == 0) {
            addr_str = "0.0.0.0";
        }
        if (inet_pton(AF_INET, addr_str, &v4) == 1) {
            is_v6 = 0;
        } else if (inet_pton(AF_INET6, addr_str, &v6) == 1) {
            is_v6 = 1;
        } else {
            return -1;
        }
    }

    (void)signal(SIGPIPE, SIG_IGN);

    int srv = socket(is_v6 ? AF_INET6 : AF_INET, SOCK_STREAM, 0);
    if (srv < 0) {
        return -2;
    }
    set_fd_cloexec(srv);
    int yes = 1;
    (void)setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
#if defined(SO_REUSEPORT)
    if (reuseport != 0) {
        (void)setsockopt(srv, SOL_SOCKET, SO_REUSEPORT, &yes, sizeof(yes));
    }
#else
    (void)reuseport;
#endif
    (void)setsockopt(srv, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));

    if (is_v6) {
        int v6only = (strcmp(addr_str, "::") == 0) ? 0 : 1;
        (void)setsockopt(srv, IPPROTO_IPV6, IPV6_V6ONLY, &v6only, sizeof(v6only));
        struct sockaddr_in6 addr6;
        memset(&addr6, 0, sizeof(addr6));
        addr6.sin6_family = AF_INET6;
        addr6.sin6_addr = v6;
        addr6.sin6_port = htons(port);
        if (bind(srv, (struct sockaddr *)&addr6, sizeof(addr6)) != 0) {
            close(srv);
            return -3;
        }
    } else {
        struct sockaddr_in addr4;
        memset(&addr4, 0, sizeof(addr4));
        addr4.sin_family = AF_INET;
        addr4.sin_addr = v4;
        addr4.sin_port = htons(port);
        if (bind(srv, (struct sockaddr *)&addr4, sizeof(addr4)) != 0) {
            close(srv);
            return -3;
        }
    }
    if (listen(srv, 512) != 0) {
        close(srv);
        return -4;
    }
    set_fd_nonblocking(srv);
    return (int32_t)srv;
}

int32_t jam_os_tcp_listen(uint16_t port) {
    return jam_os_tcp_listen_host((const uint8_t *)"127.0.0.1", 9u, port, 1);
}

int32_t jam_os_tcp_local_port(int32_t listen_fd) {
    if (listen_fd < 0) {
        return -1;
    }
    struct sockaddr_storage ss;
    socklen_t slen = sizeof(ss);
    memset(&ss, 0, sizeof(ss));
    if (getsockname((int)listen_fd, (struct sockaddr *)&ss, &slen) != 0) {
        return -1;
    }
    if (ss.ss_family == AF_INET) {
        const struct sockaddr_in *s4 = (const struct sockaddr_in *)&ss;
        return (int32_t)ntohs(s4->sin_port);
    }
    if (ss.ss_family == AF_INET6) {
        const struct sockaddr_in6 *s6 = (const struct sockaddr_in6 *)&ss;
        return (int32_t)ntohs(s6->sin6_port);
    }
    return -1;
}

/* ---- Per-worker 64 KiB single-slot shared-memory IPC fast-path ---- */

#if defined(__linux__)
static void jam_shm_futex_wake(uint32_t *addr) {
    (void)syscall(SYS_futex, addr, FUTEX_WAKE, 1, NULL, NULL, 0);
}
#endif

static inline void jam_shm_cpu_pause(void) {
#if defined(__x86_64__)
    __builtin_ia32_pause();
#elif defined(__aarch64__)
    __asm__ volatile("yield" ::: "memory");
#endif
}

int32_t jam_os_eventfd_create(void) {
#if defined(__linux__)
    int fd = eventfd(0u, EFD_NONBLOCK | EFD_CLOEXEC);
    return (fd >= 0) ? (int32_t)fd : -1;
#else
    return -1;
#endif
}

void jam_os_eventfd_drain(int32_t efd) {
#if defined(__linux__)
    if (efd < 0) return;
    uint64_t val = 0;
    for (;;) {
        ssize_t n = read((int)efd, &val, sizeof(val));
        if (n < 0 && errno == EINTR) continue;
        break;
    }
#else
    (void)efd;
#endif
}

void *jam_os_shm_create(int32_t *out_fd, size_t out_fd_cap) {
    if (out_fd && out_fd_cap > 0u) out_fd[0] = -1;
#if defined(__linux__)
    if (!out_fd || out_fd_cap < 1u) return NULL;
    int fd = (int)syscall(SYS_memfd_create, "jam-shm", (unsigned int)MFD_CLOEXEC);
    if (fd < 0) return NULL;
    if (ftruncate(fd, (off_t)JAM_SHM_SIZE) != 0) {
        close(fd);
        return NULL;
    }
    void *ptr = mmap(NULL, (size_t)JAM_SHM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (ptr == MAP_FAILED) {
        close(fd);
        return NULL;
    }
    memset(ptr, 0, 192u);
    out_fd[0] = (int32_t)fd;
    return ptr;
#else
    return NULL;
#endif
}

void *jam_os_shm_map(int32_t fd) {
#if defined(__linux__)
    if (fd < 0) return NULL;
    struct stat st;
    if (fstat((int)fd, &st) != 0 || st.st_size != (off_t)JAM_SHM_SIZE) {
        return NULL;
    }
    void *ptr = mmap(NULL, (size_t)JAM_SHM_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, (int)fd, 0);
    return (ptr == MAP_FAILED) ? NULL : ptr;
#else
    (void)fd;
    return NULL;
#endif
}

void jam_os_shm_unmap(void *ptr) {
#if defined(__linux__)
    if (ptr) {
        (void)munmap(ptr, (size_t)JAM_SHM_SIZE);
    }
#else
    (void)ptr;
#endif
}

void jam_os_shm_signal_state(void *ptr, uint32_t new_state) {
    if (!ptr) return;
    JamShmSlot *s = (JamShmSlot *)ptr;
    if (new_state == JAM_SHM_STATE_HOST_WAKE) {
        uint32_t expected = JAM_SHM_STATE_IDLE;
        (void)__atomic_compare_exchange_n(&s->state, &expected, JAM_SHM_STATE_HOST_WAKE, 0, __ATOMIC_RELEASE, __ATOMIC_RELAXED);
    } else {
        __atomic_store_n(&s->state, new_state, __ATOMIC_RELEASE);
    }
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#if defined(__linux__)
    if (__atomic_load_n(&s->worker_sleeping, __ATOMIC_ACQUIRE) != 0u) {
        jam_shm_futex_wake(&s->state);
    }
#endif
}

int32_t jam_os_shm_submit_req(
    void *ptr,
    uint32_t stream_id,
    uint32_t cpu_budget_ms,
    uint32_t wall_timeout_ms,
    uint32_t spin_iters,
    const uint8_t *method, size_t method_len,
    const uint8_t *target, size_t target_len,
    const uint8_t *req_hdrs, size_t req_hdrs_len,
    const uint8_t *body, size_t body_len
) {
    if (!ptr || stream_id == 0u || (!method && method_len > 0u) ||
        (!target && target_len > 0u) || (!req_hdrs && req_hdrs_len > 0u) || (!body && body_len > 0u)) {
        return -1;
    }
    if (method_len > 64u || target_len > 4096u ||
        req_hdrs_len > (size_t)JAM_SHM_MAX_HDRS || body_len > (size_t)JAM_SHM_REQ_CAP ||
        method_len + target_len + req_hdrs_len + body_len > (size_t)JAM_SHM_REQ_CAP) {
        return -1;
    }
    JamShmSlot *s = (JamShmSlot *)ptr;
    if (__atomic_load_n(&s->state, __ATOMIC_ACQUIRE) != JAM_SHM_STATE_IDLE) {
        return -1;
    }
    s->stream_id = stream_id;
    s->cpu_budget_ms = cpu_budget_ms;
    s->wall_timeout_ms = wall_timeout_ms;
    s->method_len = (uint16_t)method_len;
    s->target_len = (uint16_t)target_len;
    s->body_len = (uint32_t)body_len;
    s->req_hdrs_len = (uint32_t)req_hdrs_len;
    if (method_len > 0u) memcpy(s->req_buf, method, method_len);
    if (target_len > 0u) memcpy(s->req_buf + method_len, target, target_len);
    if (req_hdrs_len > 0u) memcpy(s->req_buf + method_len + target_len, req_hdrs, req_hdrs_len);
    if (body_len > 0u) memcpy(s->req_buf + method_len + target_len + req_hdrs_len, body, body_len);
    __atomic_store_n(&s->spin_iters, spin_iters, __ATOMIC_RELAXED);
    __atomic_store_n(&s->host_sleeping, 0u, __ATOMIC_RELAXED);
    __atomic_store_n(&s->state, JAM_SHM_STATE_REQ_READY, __ATOMIC_RELEASE);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
#if defined(__linux__)
    if (__atomic_load_n(&s->worker_sleeping, __ATOMIC_ACQUIRE) != 0u) {
        jam_shm_futex_wake(&s->state);
    }
#endif
    return 0;
}

void jam_os_shm_set_host_sleeping(void *ptr, int32_t sleeping) {
    if (!ptr) return;
    JamShmSlot *s = (JamShmSlot *)ptr;
    __atomic_store_n(&s->host_sleeping, sleeping ? 1u : 0u, __ATOMIC_RELEASE);
    if (sleeping) {
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
    }
}

int32_t jam_os_shm_host_spin_one(void *ptr, uint32_t spin_iters) {
    if (!ptr) return 0;
    JamShmSlot *s = (JamShmSlot *)ptr;
    if (spin_iters > 8192u) spin_iters = 8192u;
    for (uint32_t i = 0u; i < spin_iters; i++) {
        if (__atomic_load_n(&s->state, __ATOMIC_ACQUIRE) != JAM_SHM_STATE_REQ_READY) {
            return 1;
        }
        jam_shm_cpu_pause();
    }
    return 0;
}

int32_t jam_os_shm_try_take_res(
    void *ptr,
    uint32_t expected_stream_id,
    uint32_t max_resp_bytes,
    uint32_t *out_meta, size_t out_meta_cap,
    uint8_t *out_buf, size_t out_buf_cap
) {
    if (!ptr || !out_meta || out_meta_cap < 5u || !out_buf) {
        return -1;
    }
    JamShmSlot *s = (JamShmSlot *)ptr;
    uint32_t st = __atomic_load_n(&s->state, __ATOMIC_ACQUIRE);
    if (st == JAM_SHM_STATE_REQ_READY) {
        return 0;
    }
    if (st == JAM_SHM_STATE_WORKER_FALLBACK) {
        __atomic_store_n(&s->state, JAM_SHM_STATE_IDLE, __ATOMIC_RELEASE);
        return 2;
    }
    if (st != JAM_SHM_STATE_RES_READY) {
        return -1;
    }
    /* Single fetch of untrusted worker-written header fields to prevent TOCTOU. */
    uint32_t rsid = __atomic_load_n(&s->res_stream_id, __ATOMIC_RELAXED);
    uint16_t status = __atomic_load_n(&s->res_status, __ATOMIC_RELAXED);
    uint16_t ct_len = __atomic_load_n(&s->res_ct_len, __ATOMIC_RELAXED);
    uint32_t hdrs_len = __atomic_load_n(&s->res_hdrs_len, __ATOMIC_RELAXED);
    uint32_t body_len = __atomic_load_n(&s->res_body_len, __ATOMIC_RELAXED);
    uint32_t poisoned = __atomic_load_n(&s->res_poisoned, __ATOMIC_RELAXED);
    uint32_t eff_max_resp = (status == 507u && max_resp_bytes < 256u) ? 256u : max_resp_bytes;
    if (rsid != expected_stream_id || ct_len > 1024u || hdrs_len > JAM_SHM_MAX_HDRS || body_len > eff_max_resp || body_len > JAM_SHM_RES_CAP) {
        return -2;
    }
    size_t total = (size_t)ct_len + (size_t)hdrs_len + (size_t)body_len;
    if (total > (size_t)JAM_SHM_RES_CAP || total > out_buf_cap) {
        return -2;
    }
    if (total > 0u) {
        memcpy(out_buf, s->res_buf, total);
    }
    __atomic_store_n(&s->state, JAM_SHM_STATE_IDLE, __ATOMIC_RELEASE);
    out_meta[0] = (uint32_t)status;
    out_meta[1] = (uint32_t)ct_len;
    out_meta[2] = body_len;
    out_meta[3] = poisoned;
    out_meta[4] = hdrs_len;
    return 1;
}

int32_t jam_os_shm_worker_wait(void *ptr, int32_t ipc_fd) {
    if (!ptr) return -1;
    JamShmSlot *s = (JamShmSlot *)ptr;
    uint32_t spin = __atomic_load_n(&s->spin_iters, __ATOMIC_RELAXED);
    if (spin > 8192u) spin = 8192u;
    for (uint32_t i = 0u; i < spin; i++) {
        uint32_t st = __atomic_load_n(&s->state, __ATOMIC_ACQUIRE);
        if (st == JAM_SHM_STATE_REQ_READY) return 1;
        if (st == JAM_SHM_STATE_HOST_WAKE) {
            if (__atomic_compare_exchange_n(&s->state, &st, JAM_SHM_STATE_IDLE, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                return 2;
            }
            if (st == JAM_SHM_STATE_CLOSED) return -1;
            if (st == JAM_SHM_STATE_REQ_READY) return 1;
            return 2;
        }
        if (st == JAM_SHM_STATE_CLOSED) return -1;
        jam_shm_cpu_pause();
    }
#if defined(__linux__)
    struct pollfd pfd;
    pfd.fd = (int)ipc_fd;
    pfd.events = POLLIN;
    struct timespec ts;
    ts.tv_sec = 0;
    ts.tv_nsec = 250000000L;
    for (;;) {
        uint32_t st = __atomic_load_n(&s->state, __ATOMIC_ACQUIRE);
        if (st == JAM_SHM_STATE_REQ_READY) return 1;
        if (st == JAM_SHM_STATE_HOST_WAKE) {
            if (__atomic_compare_exchange_n(&s->state, &st, JAM_SHM_STATE_IDLE, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
                return 2;
            }
            if (st == JAM_SHM_STATE_CLOSED) return -1;
            if (st == JAM_SHM_STATE_REQ_READY) return 1;
            return 2;
        }
        if (st == JAM_SHM_STATE_CLOSED) return -1;
        if (st != JAM_SHM_STATE_IDLE && st != JAM_SHM_STATE_RES_READY && st != JAM_SHM_STATE_WORKER_FALLBACK) return -1;
        __atomic_store_n(&s->worker_sleeping, 1u, __ATOMIC_RELEASE);
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        st = __atomic_load_n(&s->state, __ATOMIC_ACQUIRE);
        if (st == JAM_SHM_STATE_IDLE || st == JAM_SHM_STATE_RES_READY || st == JAM_SHM_STATE_WORKER_FALLBACK) {
            long frc = syscall(SYS_futex, &s->state, FUTEX_WAIT, st, &ts, NULL, 0);
            __atomic_store_n(&s->worker_sleeping, 0u, __ATOMIC_RELEASE);
            if (frc < 0 && errno == ETIMEDOUT) {
                pfd.revents = 0;
                int prc = poll(&pfd, 1, 0);
                if (prc > 0 && (pfd.revents & POLLIN) != 0) {
                    return 2;
                }
                if (prc > 0 && (pfd.revents & (POLLHUP | POLLERR | POLLNVAL)) != 0) {
                    return -1;
                }
            }
        } else {
            __atomic_store_n(&s->worker_sleeping, 0u, __ATOMIC_RELEASE);
        }
    }
#else
    (void)ipc_fd;
    return 2;
#endif
}

static int setup_tcp_fd(int fd) {
    set_fd_cloexec(fd);
    int yes = 1;
    (void)setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
#if defined(SO_NOSIGPIPE)
    (void)setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
#endif
    return set_fd_nonblocking(fd);
}

int32_t jam_os_tcp_accept(int32_t listen_fd) {
    if (listen_fd < 0) return -1;
    int cfd = accept(listen_fd, NULL, NULL);
    if (cfd < 0) return (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) ? -2 : -1;
    (void)setup_tcp_fd(cfd);
    return (int32_t)cfd;
}

int32_t jam_os_resolve_host_ips(const uint8_t *host, size_t host_len, uint8_t *out_buf, size_t out_cap, size_t *out_len) {
    if (!out_len) return -1;
    *out_len = 0u;
    if (!host || host_len == 0u || host_len > 253u || memchr(host, '\0', host_len) != NULL || (!out_buf && out_cap > 0u)) return -1;
    char host_z[254];
    memcpy(host_z, host, host_len);
    host_z[host_len] = '\0';
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host_z, NULL, &hints, &res) != 0 || !res) return -1;
    size_t pos = 0u; int32_t count = 0;
    for (const struct addrinfo *p = res; p && count < 32; p = p->ai_next) {
        uint8_t fam = 0u; size_t alen = 0u; const uint8_t *ab = NULL;
        if (p->ai_family == AF_INET && p->ai_addr && p->ai_addrlen >= sizeof(struct sockaddr_in)) {
            fam = 4u; alen = 4u; ab = (const uint8_t *)&((const struct sockaddr_in *)p->ai_addr)->sin_addr;
        } else if (p->ai_family == AF_INET6 && p->ai_addr && p->ai_addrlen >= sizeof(struct sockaddr_in6)) {
            fam = 6u; alen = 16u; ab = (const uint8_t *)&((const struct sockaddr_in6 *)p->ai_addr)->sin6_addr;
        } else continue;
        int dup = 0;
        for (size_t off = 0u; off < pos; off += (out_buf[off] == 4u) ? 5u : 17u) {
            if (out_buf[off] == fam && memcmp(out_buf + off + 1u, ab, alen) == 0) { dup = 1; break; }
        }
        if (dup) continue;
        if (pos + 1u + alen > out_cap) { freeaddrinfo(res); return -2; }
        out_buf[pos] = fam; memcpy(out_buf + pos + 1u, ab, alen); pos += 1u + alen; count++;
    }
    freeaddrinfo(res); *out_len = pos; return count;
}

int32_t jam_os_tcp_connect_ip_nb(int32_t is_v6, const uint8_t *ip_bytes, size_t ip_len, uint16_t port, int32_t *out_connected) {
    if (!out_connected) return -1;
    *out_connected = 0;
    if (!ip_bytes || port == 0u || ip_len != (is_v6 ? 16u : 4u)) return -1;
    (void)signal(SIGPIPE, SIG_IGN);
    struct sockaddr_storage ss;
    memset(&ss, 0, sizeof(ss));
    socklen_t slen = is_v6 ? (socklen_t)sizeof(struct sockaddr_in6) : (socklen_t)sizeof(struct sockaddr_in);
    if (is_v6) {
        struct sockaddr_in6 *s6 = (struct sockaddr_in6 *)&ss;
        s6->sin6_family = AF_INET6; s6->sin6_port = htons(port); memcpy(&s6->sin6_addr, ip_bytes, 16u);
    } else {
        struct sockaddr_in *s4 = (struct sockaddr_in *)&ss;
        s4->sin_family = AF_INET; s4->sin_port = htons(port); memcpy(&s4->sin_addr, ip_bytes, 4u);
    }
    int fd = socket(is_v6 ? AF_INET6 : AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    if (setup_tcp_fd(fd) != 0) { close(fd); return -1; }
    if (connect(fd, (const struct sockaddr *)&ss, slen) == 0) { *out_connected = 1; return (int32_t)fd; }
    if (errno == EINPROGRESS || errno == EINTR) return (int32_t)fd;
    close(fd);
    return -1;
}

int32_t jam_os_fd_so_error(int32_t fd) {
    if (fd < 0) return -1;
    int err = 0;
    socklen_t len = (socklen_t)sizeof(err);
    return (getsockopt((int)fd, SOL_SOCKET, SO_ERROR, &err, &len) == 0 && err >= 0) ? (int32_t)err : -1;
}

int32_t jam_os_fd_read(int32_t fd, uint8_t *buf, size_t cap) {
    if (fd < 0 || !buf || cap == 0) {
        return -1;
    }
    if (cap > (size_t)INT32_MAX) {
        cap = (size_t)INT32_MAX;
    }
    ssize_t n = read(fd, buf, cap);
    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
            return -2;
        }
        return -1;
    }
    return (int32_t)n;
}

int32_t jam_os_fd_write_some(int32_t fd, const uint8_t *buf, size_t len) {
    if (fd < 0 || (!buf && len > 0)) {
        return -1;
    }
    if (len == 0) {
        return 0;
    }
    if (len > (size_t)INT32_MAX) {
        len = (size_t)INT32_MAX;
    }
    ssize_t n = write(fd, buf, len);
    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
            return -2;
        }
        return -1;
    }
    return (int32_t)n;
}

static int32_t writev_append_iov(
    struct iovec *iov,
    int *iov_cnt,
    size_t *total_len,
    const uint8_t *buf,
    size_t len
) {
    if (len == 0u) {
        return 0;
    }
    if (!buf) {
        return -1;
    }
    size_t max_total = (size_t)INT32_MAX;
    if (*total_len >= max_total) {
        return 0;
    }
    size_t rem = max_total - *total_len;
    size_t take = len < rem ? len : rem;
    iov[*iov_cnt].iov_base = (void *)(uintptr_t)buf;
    iov[*iov_cnt].iov_len = take;
    (*iov_cnt)++;
    *total_len += take;
    return 0;
}

int32_t jam_os_fd_writev3(
    int32_t fd,
    const uint8_t *buf1, size_t len1,
    const uint8_t *buf2, size_t len2,
    const uint8_t *buf3, size_t len3
) {
    if (fd < 0) {
        return -1;
    }
    struct iovec iov[3];
    int iov_cnt = 0;
    size_t total_len = 0u;
    if (writev_append_iov(iov, &iov_cnt, &total_len, buf1, len1) != 0 ||
        writev_append_iov(iov, &iov_cnt, &total_len, buf2, len2) != 0 ||
        writev_append_iov(iov, &iov_cnt, &total_len, buf3, len3) != 0) {
        return -1;
    }
    if (iov_cnt == 0) {
        return 0;
    }
    ssize_t n;
    do {
        n = writev(fd, iov, iov_cnt);
    } while (n < 0 && errno == EINTR);
    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return -2;
        }
        return -1;
    }
    return (int32_t)n;
}

void jam_os_fd_close(int32_t fd) {
    if (fd >= 0) {
        close(fd);
    }
}

int32_t jam_os_poll(
    const int32_t *fds, size_t nfds,
    const int16_t *events, size_t events_len,
    int16_t *revents, size_t revents_len,
    int32_t timeout_ms
) {
    if (!fds || !events || !revents || nfds == 0 || nfds > 128u ||
        events_len < nfds || revents_len < nfds) {
        return -1;
    }
    struct pollfd pfds[128];
    for (size_t i = 0; i < nfds; i++) {
        pfds[i].fd = fds[i];
        pfds[i].events = events[i];
        pfds[i].revents = 0;
    }
    int rc = poll(pfds, (nfds_t)nfds, timeout_ms);
    if (rc < 0) {
        if (errno == EINTR) {
            return -2;
        }
        return -1;
    }
    for (size_t i = 0; i < nfds; i++) {
        revents[i] = pfds[i].revents;
    }
    return (int32_t)rc;
}

int32_t jam_os_socketpair(int32_t *out_fds, size_t out_len) {
    if (!out_fds || out_len < 2u) {
        return -1;
    }
    (void)signal(SIGPIPE, SIG_IGN);
    int fds[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) {
        return -1;
    }
    set_fd_cloexec(fds[0]);
    set_fd_cloexec(fds[1]);
#if defined(SO_NOSIGPIPE)
    int yes = 1;
    (void)setsockopt(fds[0], SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
    (void)setsockopt(fds[1], SOL_SOCKET, SO_NOSIGPIPE, &yes, sizeof(yes));
#endif
    out_fds[0] = (int32_t)fds[0];
    out_fds[1] = (int32_t)fds[1];
    return 0;
}

int32_t jam_os_supports_reuseport_lb(void) {
#if defined(__linux__) && defined(SO_REUSEPORT)
    return 1;
#else
    return 0;
#endif
}

int32_t jam_os_recv_fd2(
    int32_t sock_fd,
    int32_t *out_fds,
    size_t out_fds_cap,
    uint8_t *out_data,
    size_t out_data_cap
) {
    if (!out_fds || out_fds_cap < 2u || !out_data || out_data_cap == 0u) {
        return -1;
    }
    int fd1 = -1;
    int fd2 = -1;
    if (jam_os_recv_fds((int)sock_fd, &fd1, &fd2, out_data, out_data_cap) != 0) {
        return -1;
    }
    out_fds[0] = (int32_t)fd1;
    out_fds[1] = (int32_t)fd2;
    return 0;
}

int32_t jam_os_send_fd2(
    int32_t sock_fd,
    int32_t fd1,
    int32_t fd2,
    const uint8_t *data,
    size_t data_len
) {
    if (sock_fd < 0 || fd1 < 0 || (!data && data_len > 0)) {
        return -1;
    }
    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));
    struct iovec iov;
    iov.iov_base = (void *)data;
    iov.iov_len = data_len;
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;

    int send_fds[2] = { (int)fd1, (int)fd2 };
    size_t payload_sz = (fd2 >= 0) ? sizeof(send_fds) : sizeof(int);
    union {
        char buf[CMSG_SPACE(sizeof(int) * 2u)];
        struct cmsghdr align;
    } u;
    memset(&u, 0, sizeof(u));
    msg.msg_control = u.buf;
    msg.msg_controllen = (socklen_t)CMSG_SPACE(payload_sz);

    struct cmsghdr *cmsg = CMSG_FIRSTHDR(&msg);
    cmsg->cmsg_level = SOL_SOCKET;
    cmsg->cmsg_type = SCM_RIGHTS;
    cmsg->cmsg_len = (socklen_t)CMSG_LEN(payload_sz);
    memcpy(CMSG_DATA(cmsg), send_fds, payload_sz);

    for (;;) {
        ssize_t n = sendmsg(sock_fd, &msg, 0);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            return -2;
        }
        return (n == (ssize_t)data_len) ? 0 : -1;
    }
}

int jam_os_recv_fds(int sock_fd, int *out_fd1, int *out_fd2, void *data, size_t data_len) {
    if (sock_fd < 0 || !out_fd1 || !data || data_len == 0) {
        return -1;
    }
    *out_fd1 = -1;
    if (out_fd2) {
        *out_fd2 = -1;
    }
    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));
    struct iovec iov;
    iov.iov_base = data;
    iov.iov_len = data_len;
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;

    union {
        char buf[CMSG_SPACE(sizeof(int) * 2u)];
        struct cmsghdr align;
    } u;
    memset(&u, 0, sizeof(u));
    msg.msg_control = u.buf;
    msg.msg_controllen = sizeof(u.buf);

    int recv_flags = 0;
#if defined(MSG_CMSG_CLOEXEC)
    recv_flags = MSG_CMSG_CLOEXEC;
#endif
    for (;;) {
        ssize_t n = recvmsg(sock_fd, &msg, recv_flags);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0 || (msg.msg_flags & MSG_CTRUNC) != 0) {
            return -1;
        }
        struct cmsghdr *cmsg = CMSG_FIRSTHDR(&msg);
        if (!cmsg || cmsg->cmsg_level != SOL_SOCKET || cmsg->cmsg_type != SCM_RIGHTS ||
            cmsg->cmsg_len < CMSG_LEN(sizeof(int))) {
            return -1;
        }
        int fd1 = -1;
        int fd2 = -1;
        memcpy(&fd1, CMSG_DATA(cmsg), sizeof(int));
        if (fd1 < 0) {
            return -1;
        }
        set_fd_cloexec(fd1);
        if (cmsg->cmsg_len >= CMSG_LEN(sizeof(int) * 2u)) {
            memcpy(&fd2, CMSG_DATA(cmsg) + sizeof(int), sizeof(int));
            if (fd2 >= 0) {
                set_fd_cloexec(fd2);
            }
        }
        size_t got = (size_t)n;
        uint8_t *p = (uint8_t *)data;
        while (got < data_len) {
            ssize_t r = read(sock_fd, p + got, data_len - got);
            if (r < 0 && errno == EINTR) {
                continue;
            }
            if (r <= 0) {
                close(fd1);
                if (fd2 >= 0) close(fd2);
                return -1;
            }
            got += (size_t)r;
        }
        *out_fd1 = fd1;
        if (out_fd2) {
            *out_fd2 = fd2;
        } else if (fd2 >= 0) {
            close(fd2);
        }
        return 0;
    }
}

int jam_os_write_all_blocking(int fd, const void *buf, size_t len) {
    const uint8_t *p = (const uint8_t *)buf;
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = write(fd, p + sent, len - sent);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        sent += (size_t)n;
    }
    return 0;
}

int32_t jam_os_pid_is_alive(int32_t pid) {
    if (pid <= 0) {
        return 0;
    }
    return (kill((pid_t)pid, 0) == 0) ? 1 : 0;
}

void jam_os_kill_pgrp_sigkill(int32_t pid) {
    if (pid > 1) {
        (void)kill(-(pid_t)pid, SIGKILL);
        (void)kill((pid_t)pid, SIGKILL);
    }
}

void jam_os_waitpid(int32_t pid) {
    if (pid > 0) {
        int status = 0;
        while (waitpid((pid_t)pid, &status, 0) < 0) {
            if (errno != EINTR) {
                break;
            }
        }
    }
}

uint64_t jam_os_pid_rss_bytes(int32_t pid) {
    if (pid <= 0) {
        return 0;
    }
#if defined(__APPLE__)
    struct proc_taskinfo ti;
    memset(&ti, 0, sizeof(ti));
    int ret = proc_pidinfo((int)pid, PROC_PIDTASKINFO, 0, &ti, (int)sizeof(ti));
    if (ret == (int)sizeof(ti)) {
        return (uint64_t)ti.pti_resident_size;
    }
    return 0;
#elif defined(__linux__)
    char path[64];
    snprintf(path, sizeof(path), "/proc/%d/statm", (int)pid);
    FILE *f = fopen(path, "r");
    if (!f) {
        return 0;
    }
    char line[128];
    uint64_t rss_pages = 0;
    if (fgets(line, sizeof(line), f)) {
        char *end1 = NULL;
        (void)strtoull(line, &end1, 10);
        if (end1 && *end1 != '\0') {
            rss_pages = (uint64_t)strtoull(end1, NULL, 10);
        }
    }
    fclose(f);
    if (rss_pages > 0) {
        long page_size = sysconf(_SC_PAGESIZE);
        return rss_pages * (uint64_t)(page_size > 0 ? page_size : 4096);
    }
    return 0;
#else
    return 0;
#endif
}

#if defined(__linux__)
static uint64_t read_proc_kb(int32_t pid, const char *file, const char *prefix) {
    char path[64], line[256];
    snprintf(path, sizeof(path), "/proc/%d/%s", (int)pid, file);
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    size_t plen = strlen(prefix);
    uint64_t kb = 0;
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, prefix, plen) == 0) {
            char *endp = NULL;
            unsigned long long v = strtoull(line + plen, &endp, 10);
            if (endp && endp != line + plen) {
                kb = (uint64_t)v;
                break;
            }
        }
    }
    fclose(f);
    return kb * 1024ull;
}
#endif

uint64_t jam_os_pid_footprint_bytes(int32_t pid) {
    if (pid <= 0) return 0;
#if defined(__APPLE__)
    struct rusage_info_v4 ri;
    memset(&ri, 0, sizeof(ri));
    if (proc_pid_rusage((int)pid, RUSAGE_INFO_V4, (rusage_info_t *)&ri) == 0) {
        return (uint64_t)ri.ri_phys_footprint;
    }
    return jam_os_pid_rss_bytes(pid);
#elif defined(__linux__)
    uint64_t pss = read_proc_kb(pid, "smaps_rollup", "Pss:");
    if (pss > 0) return pss;
    uint64_t anon = read_proc_kb(pid, "status", "RssAnon:");
    return anon > 0 ? anon : jam_os_pid_rss_bytes(pid);
#else
    return jam_os_pid_rss_bytes(pid);
#endif
}

static int copy_cpath(const uint8_t *path, size_t path_len, char out[512]) {
    if (!path || path_len == 0 || path_len >= 512u || memchr(path, '\0', path_len) != NULL) {
        return -1;
    }
    memcpy(out, path, path_len);
    out[path_len] = '\0';
    return 0;
}

/* Add a file to a shared nonblocking change notification descriptor.
 * The host treats every notification as a hint to resample its counters. */
int32_t jam_os_watch_changes(int32_t fd, const uint8_t *path, size_t path_len) {
#if defined(__linux__)
    char cpath[512];
    if (copy_cpath(path, path_len, cpath) != 0) return -1;
    int watch = fd;
    if (watch < 0) watch = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
    if (watch < 0) return -1;
    if (inotify_add_watch(watch, cpath, IN_MODIFY | IN_ATTRIB | IN_DELETE_SELF | IN_MOVE_SELF) < 0) {
        if (fd < 0) close(watch);
        return -1;
    }
    return (int32_t)watch;
#else
    (void)fd;
    (void)path;
    (void)path_len;
    return -1;
#endif
}

/* Keep the kernfs file and its read buffer across samples. Policy, paths,
 * value parsing and ownership of the returned descriptor stay in Blood. */
int32_t jam_os_open_counter(const uint8_t *path, size_t path_len) {
    char cpath[512];
    if (copy_cpath(path, path_len, cpath) != 0) return -1;
    int fd = open(cpath, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        close(fd);
        return -1;
    }
    return (int32_t)fd;
}

int32_t jam_os_read_counter(int32_t fd, uint8_t *buf, size_t cap) {
    if (fd < 0 || !buf || cap == 0 || cap > (size_t)INT32_MAX) return -1;
    ssize_t n;
    do {
        n = pread(fd, buf, cap, 0);
    } while (n < 0 && errno == EINTR);
    return n < 0 ? -1 : (int32_t)n;
}

int64_t jam_os_file_size(const uint8_t *path, size_t path_len) {
    char cpath[512];
    if (copy_cpath(path, path_len, cpath) != 0) return -1;
    int fd = open(cpath, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return -1;
    struct stat st;
    int ok = (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size >= 0);
    close(fd);
    return ok ? (int64_t)st.st_size : -1;
}

int64_t jam_os_read_file(const uint8_t *path, size_t path_len, uint8_t *out_buf, size_t out_cap) {
    char cpath[512];
    if (copy_cpath(path, path_len, cpath) != 0 || (!out_buf && out_cap > 0)) return -1;
    int fd = open(cpath, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (fd < 0) return -1;
    struct stat st;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        close(fd);
        return -1;
    }
    size_t got = 0;
    while (got < out_cap) {
        ssize_t n = read(fd, out_buf + got, out_cap - got);
        if (n < 0) {
            if (errno == EINTR) continue;
            close(fd);
            return -1;
        }
        if (n == 0) break;
        got += (size_t)n;
    }
    close(fd);
    return (int64_t)got;
}

int32_t jam_os_write_file(const uint8_t *path, size_t path_len, const uint8_t *data, size_t len) {
    char cpath[512];
    if (copy_cpath(path, path_len, cpath) != 0 || (!data && len > 0)) return -1;
    struct stat lst;
    if (lstat(cpath, &lst) == 0 && S_ISLNK(lst.st_mode)) {
        return -2;
    }
    static const char kHex[] = "0123456789abcdef";
    uint8_t rnd[8];
    if (jam_os_fill_random(rnd, sizeof(rnd)) != 0) {
        return -2;
    }
    char hex[17];
    for (size_t i = 0; i < sizeof(rnd); i++) {
        hex[i * 2] = kHex[(rnd[i] >> 4) & 0x0Fu];
        hex[i * 2 + 1] = kHex[rnd[i] & 0x0Fu];
    }
    hex[16] = '\0';
    char tmp_path[512];
    int tn = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp.%s", cpath, hex);
    if (tn <= 0 || (size_t)tn >= sizeof(tmp_path)) {
        return -1;
    }
    int fd = open(tmp_path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return -2;
    size_t written = 0;
    while (written < len) {
        ssize_t n = write(fd, data + written, len - written);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            close(fd);
            unlink(tmp_path);
            return -3;
        }
        written += (size_t)n;
    }
    if (close(fd) != 0) {
        unlink(tmp_path);
        return -4;
    }
    if (rename(tmp_path, cpath) != 0) {
        unlink(tmp_path);
        return -5;
    }
    return 0;
}

void jam_os_unlink(const uint8_t *path, size_t path_len) {
    char cstr[512];
    if (copy_cpath(path, path_len, cstr) == 0) {
        unlink(cstr);
    }
}

uint64_t jam_os_raise_nofile(uint64_t target) {
    struct rlimit rl;
    if (getrlimit(RLIMIT_NOFILE, &rl) != 0) {
        return 0u;
    }
    uint64_t cur = (uint64_t)rl.rlim_cur;
    uint64_t max_lim = (rl.rlim_max == RLIM_INFINITY) ? UINT64_MAX : (uint64_t)rl.rlim_max;
    uint64_t want = target;
#if defined(__APPLE__)
    if (rl.rlim_max == RLIM_INFINITY && want > 10240u) {
        want = 10240u;
    }
#endif
    if (want > max_lim) {
        want = max_lim;
    }
    if (want > cur) {
        rl.rlim_cur = (rlim_t)want;
        if (setrlimit(RLIMIT_NOFILE, &rl) == 0) {
            return want;
        }
        if (getrlimit(RLIMIT_NOFILE, &rl) == 0) {
            return (uint64_t)rl.rlim_cur;
        }
    }
    return cur;
}

int32_t jam_os_prewarm_fdtable(uint32_t target_fd) {
#if defined(__linux__)
    struct rlimit rl;
    if (getrlimit(RLIMIT_NOFILE, &rl) != 0 || rl.rlim_cur < 8u) {
        return -1;
    }
    uint64_t cap = (uint64_t)rl.rlim_cur - 1u;
    if (cap > 65535u) {
        cap = 65535u;
    }
    uint64_t clamped = (uint64_t)target_fd;
    if (clamped < 64u) {
        clamped = 64u;
    }
    if (clamped > cap) {
        clamped = cap;
    }
    int fd = fcntl(0, F_DUPFD_CLOEXEC, (int)clamped);
    if (fd >= 0) {
        close(fd);
        return 0;
    }
    return -1;
#else
    (void)target_fd;
    return 0;
#endif
}

uint64_t jam_os_rlimit_nproc(void) {
#if defined(RLIMIT_NPROC)
    struct rlimit rl;
    if (getrlimit(RLIMIT_NPROC, &rl) != 0) {
        return 0u;
    }
    if (rl.rlim_cur == RLIM_INFINITY) {
        return UINT64_MAX;
    }
    return (uint64_t)rl.rlim_cur;
#else
    return 0u;
#endif
}

uint64_t jam_os_host_memory_bytes(void) {
#if defined(__APPLE__)
    uint64_t mem = 0u;
    size_t len = sizeof(mem);
    if (sysctlbyname("hw.memsize", &mem, &len, NULL, 0) == 0 && len == sizeof(mem)) {
        return mem;
    }
    return 0u;
#elif defined(__linux__)
    long pages = sysconf(_SC_PHYS_PAGES);
    long page_sz = sysconf(_SC_PAGESIZE);
    if (pages > 0 && page_sz > 0) {
        uint64_t up = (uint64_t)pages;
        uint64_t us = (uint64_t)page_sz;
        if (up > UINT64_MAX / us) {
            return UINT64_MAX;
        }
        return up * us;
    }
    return 0u;
#else
    return 0u;
#endif
}

uint32_t jam_os_available_cpus(void) {
    long n = 0;
#if defined(__linux__)
    cpu_set_t set;
    CPU_ZERO(&set);
    if (sched_getaffinity(0, sizeof(set), &set) == 0) {
        n = (long)CPU_COUNT(&set);
    }
#endif
    if (n <= 0) {
        n = sysconf(_SC_NPROCESSORS_ONLN);
    }
    if (n < 1L) {
        return 1u;
    }
    if (n > 1024L) {
        return 1024u;
    }
    return (uint32_t)n;
}

int32_t jam_os_is_linux(void) {
#if defined(__linux__)
    return 1;
#else
    return 0;
#endif
}

static int32_t compile_ll_common(
    const uint8_t *ll_bytes, size_t ll_len,
    const uint8_t *out_path, size_t out_path_len,
    uint8_t opt_level, int32_t mode
) {
    char *opt_flag;
    switch (opt_level) {
        case 0u: opt_flag = "-O0"; break;
        case 1u: opt_flag = "-O1"; break;
        case 2u: opt_flag = "-O2"; break;
        case 3u: opt_flag = "-O3"; break;
        case 4u: opt_flag = "-Oz"; break;
        default: opt_flag = "-O3"; break;
    }
    if (!ll_bytes || !out_path || out_path_len == 0 || out_path_len >= 440u ||
        memchr(out_path, '\0', out_path_len) != NULL) {
        return -1;
    }
    char out_cstr[512];
    memcpy(out_cstr, out_path, out_path_len);
    out_cstr[out_path_len] = '\0';
    if (out_cstr[0] == '-' || out_cstr[0] == '@') {
        return -1;
    }
    static _Atomic uint32_t g_ll_seq = 0;
    uint32_t seq = atomic_fetch_add_explicit(&g_ll_seq, 1u, memory_order_relaxed) + 1u;
    char ll_cstr[512];
    int ln = snprintf(ll_cstr, sizeof(ll_cstr), "%s.%d.%u.ll", out_cstr, (int)getpid(), seq);
    if (ln <= 0 || (size_t)ln >= sizeof(ll_cstr)) {
        return -1;
    }

    int fd = open(ll_cstr, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) {
        return -2;
    }
    size_t written = 0;
    while (written < ll_len) {
        ssize_t n = write(fd, ll_bytes + written, ll_len - written);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            close(fd);
            unlink(ll_cstr);
            return -3;
        }
        written += (size_t)n;
    }
    if (close(fd) != 0) {
        unlink(ll_cstr);
        return -3;
    }

    pid_t pid = fork();
    if (pid < 0) {
        unlink(ll_cstr);
        return -4;
    }
    if (pid == 0) {
        struct rlimit lim;
        lim.rlim_cur = 90;
        lim.rlim_max = 90;
        (void)setrlimit(RLIMIT_CPU, &lim);
        lim.rlim_cur = 32u * 1024u * 1024u;
        lim.rlim_max = 32u * 1024u * 1024u;
        (void)setrlimit(RLIMIT_FSIZE, &lim);
        lim.rlim_cur = 0;
        lim.rlim_max = 0;
        (void)setrlimit(RLIMIT_CORE, &lim);
        char *argv[16];
        size_t ai = 0;
        argv[ai++] = "clang";
        argv[ai++] = opt_flag;
        if (mode == 0) {
            argv[ai++] = "-c";
        } else {
            argv[ai++] = "-S";
            if (mode == 1) argv[ai++] = "-emit-llvm";
        }
        argv[ai++] = "-fPIC";
        argv[ai++] = "-fno-builtin";
        argv[ai++] = "-fno-jump-tables";
        argv[ai++] = "-fno-asynchronous-unwind-tables";
        argv[ai++] = "-fno-unwind-tables";
        argv[ai++] = "-Wno-override-module";
        argv[ai++] = "-o";
        argv[ai++] = out_cstr;
        argv[ai++] = "--";
        argv[ai++] = ll_cstr;
        argv[ai] = NULL;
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
    return 0;
}

int32_t jam_os_compile_ll_rlimit_opt(
    const uint8_t *ll_bytes, size_t ll_len,
    const uint8_t *out_path, size_t out_path_len,
    uint8_t opt_level
) {
    return compile_ll_common(ll_bytes, ll_len, out_path, out_path_len, opt_level, 0);
}

int32_t jam_os_compile_ll_text(
    const uint8_t *ll_bytes, size_t ll_len,
    const uint8_t *out_path, size_t out_path_len,
    uint8_t opt_level, int32_t emit_asm
) {
    return compile_ll_common(ll_bytes, ll_len, out_path, out_path_len, opt_level, emit_asm ? 2 : 1);
}
