#include "os_shim.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#if defined(__APPLE__)
#include <libproc.h>
#endif

uint64_t jam_now_ns(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
}

static void set_fd_cloexec(int fd) {
    if (fd >= 0) {
        (void)fcntl(fd, F_SETFD, FD_CLOEXEC);
    }
}

static void set_fd_nonblocking(int fd) {
    if (fd < 0) {
        return;
    }
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        (void)fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
}

void jam_os_fd_set_nonblocking(int32_t fd) {
    set_fd_nonblocking((int)fd);
}

int32_t jam_os_tcp_listen(uint16_t port) {
    int srv = socket(AF_INET, SOCK_STREAM, 0);
    if (srv < 0) {
        return -2;
    }
    set_fd_cloexec(srv);
    int yes = 1;
    (void)setsockopt(srv, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);

    if (bind(srv, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        close(srv);
        return -3;
    }
    if (listen(srv, 128) != 0) {
        close(srv);
        return -4;
    }
    set_fd_nonblocking(srv);
    return (int32_t)srv;
}

int32_t jam_os_tcp_accept(int32_t listen_fd) {
    if (listen_fd < 0) {
        return -1;
    }
    int cfd = accept(listen_fd, NULL, NULL);
    if (cfd < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
            return -2;
        }
        return -1;
    }
    set_fd_cloexec(cfd);
    int yes = 1;
    (void)setsockopt(cfd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
    set_fd_nonblocking(cfd);
    return (int32_t)cfd;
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

int32_t jam_os_fd_write_all(int32_t fd, const uint8_t *buf, size_t len, int32_t timeout_ms) {
    if (fd < 0 || (!buf && len > 0)) {
        return -1;
    }
    uint64_t deadline_ns = (timeout_ms > 0)
        ? (jam_now_ns() + (uint64_t)timeout_ms * 1000000ull)
        : 0ull;
    size_t sent = 0;
    while (sent < len) {
        ssize_t n = write(fd, buf + sent, len - sent);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                int32_t wait_ms = timeout_ms;
                if (deadline_ns > 0) {
                    uint64_t now = jam_now_ns();
                    if (now >= deadline_ns) {
                        return -1;
                    }
                    uint64_t rem_ms = (deadline_ns - now + 999999ull) / 1000000ull;
                    wait_ms = rem_ms > (uint64_t)INT32_MAX ? INT32_MAX : (int32_t)rem_ms;
                }
                struct pollfd pfd;
                pfd.fd = fd;
                pfd.events = POLLOUT;
                pfd.revents = 0;
                int prc = poll(&pfd, 1, wait_ms);
                if (prc < 0 && errno == EINTR) {
                    continue;
                }
                if (prc <= 0) {
                    return -1;
                }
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
    int fds[2];
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) {
        return -1;
    }
    set_fd_cloexec(fds[0]);
    set_fd_cloexec(fds[1]);
    out_fds[0] = (int32_t)fds[0];
    out_fds[1] = (int32_t)fds[1];
    return 0;
}

int32_t jam_os_send_fd(int32_t sock_fd, int32_t fd_to_send, const uint8_t *data, size_t data_len) {
    if (sock_fd < 0 || fd_to_send < 0 || (!data && data_len > 0)) {
        return -1;
    }
    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));
    struct iovec iov;
    iov.iov_base = (void *)data;
    iov.iov_len = data_len;
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;

    union {
        char buf[CMSG_SPACE(sizeof(int))];
        struct cmsghdr align;
    } u;
    memset(&u, 0, sizeof(u));
    msg.msg_control = u.buf;
    msg.msg_controllen = sizeof(u.buf);

    struct cmsghdr *cmsg = CMSG_FIRSTHDR(&msg);
    cmsg->cmsg_level = SOL_SOCKET;
    cmsg->cmsg_type = SCM_RIGHTS;
    cmsg->cmsg_len = CMSG_LEN(sizeof(int));
    int fd_int = (int)fd_to_send;
    memcpy(CMSG_DATA(cmsg), &fd_int, sizeof(int));

    for (;;) {
        ssize_t n = sendmsg(sock_fd, &msg, 0);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        return (n == (ssize_t)data_len) ? 0 : -1;
    }
}

int jam_os_recv_fd(int sock_fd, int *out_fd, void *data, size_t data_len) {
    if (sock_fd < 0 || !out_fd || !data || data_len == 0) {
        return -1;
    }
    struct msghdr msg;
    memset(&msg, 0, sizeof(msg));
    struct iovec iov;
    iov.iov_base = data;
    iov.iov_len = data_len;
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;

    union {
        char buf[CMSG_SPACE(sizeof(int))];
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
        if (n <= 0) {
            return -1;
        }
        if ((msg.msg_flags & MSG_CTRUNC) != 0) {
            return -1;
        }
        struct cmsghdr *cmsg = CMSG_FIRSTHDR(&msg);
        if (!cmsg || cmsg->cmsg_level != SOL_SOCKET || cmsg->cmsg_type != SCM_RIGHTS ||
            cmsg->cmsg_len < CMSG_LEN(sizeof(int))) {
            return -1;
        }
        int fd = -1;
        memcpy(&fd, CMSG_DATA(cmsg), sizeof(int));
        if (fd < 0) {
            return -1;
        }
        set_fd_cloexec(fd);
        size_t got = (size_t)n;
        uint8_t *p = (uint8_t *)data;
        while (got < data_len) {
            ssize_t r = read(sock_fd, p + got, data_len - got);
            if (r < 0 && errno == EINTR) {
                continue;
            }
            if (r <= 0) {
                close(fd);
                return -1;
            }
            got += (size_t)r;
        }
        *out_fd = fd;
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

uint64_t jam_os_pid_footprint_bytes(int32_t pid) {
    if (pid <= 0) {
        return 0;
    }
#if defined(__APPLE__)
    struct rusage_info_v4 ri;
    memset(&ri, 0, sizeof(ri));
    if (proc_pid_rusage((int)pid, RUSAGE_INFO_V4, (rusage_info_t *)&ri) == 0) {
        return (uint64_t)ri.ri_phys_footprint;
    }
    return jam_os_pid_rss_bytes(pid);
#elif defined(__linux__)
    char path[64];
    char line[256];
    snprintf(path, sizeof(path), "/proc/%d/smaps_rollup", (int)pid);
    FILE *f = fopen(path, "r");
    if (f) {
        uint64_t pss_kb = 0;
        while (fgets(line, sizeof(line), f)) {
            if (strncmp(line, "Pss:", 4) == 0) {
                char *endp = NULL;
                unsigned long long kb = strtoull(line + 4, &endp, 10);
                if (endp && endp != line + 4) {
                    pss_kb = (uint64_t)kb;
                    break;
                }
            }
        }
        fclose(f);
        if (pss_kb > 0) {
            return pss_kb * 1024ull;
        }
    }
    snprintf(path, sizeof(path), "/proc/%d/status", (int)pid);
    f = fopen(path, "r");
    if (f) {
        uint64_t anon_kb = 0;
        while (fgets(line, sizeof(line), f)) {
            if (strncmp(line, "RssAnon:", 8) == 0) {
                char *endp = NULL;
                unsigned long long kb = strtoull(line + 8, &endp, 10);
                if (endp && endp != line + 8) {
                    anon_kb = (uint64_t)kb;
                    break;
                }
            }
        }
        fclose(f);
        if (anon_kb > 0) {
            return anon_kb * 1024ull;
        }
    }
    return jam_os_pid_rss_bytes(pid);
#else
    return jam_os_pid_rss_bytes(pid);
#endif
}

int64_t jam_os_file_size(const uint8_t *path, size_t path_len) {
    if (!path || path_len == 0 || path_len >= 512u || memchr(path, '\0', path_len) != NULL) {
        return -1;
    }
    char cpath[512];
    memcpy(cpath, path, path_len);
    cpath[path_len] = '\0';
    FILE *f = fopen(cpath, "rb");
    if (!f) {
        return -1;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return -1;
    }
    long sz = ftell(f);
    fclose(f);
    return sz >= 0 ? (int64_t)sz : -1;
}

int64_t jam_os_read_file(const uint8_t *path, size_t path_len, uint8_t *out_buf, size_t out_cap) {
    if (!path || path_len == 0 || path_len >= 512u ||
        memchr(path, '\0', path_len) != NULL || (!out_buf && out_cap > 0)) {
        return -1;
    }
    char cpath[512];
    memcpy(cpath, path, path_len);
    cpath[path_len] = '\0';
    FILE *f = fopen(cpath, "rb");
    if (!f) {
        return -1;
    }
    size_t got = out_cap > 0 ? fread(out_buf, 1, out_cap, f) : 0;
    int err = ferror(f);
    fclose(f);
    return err ? -1 : (int64_t)got;
}

void jam_os_unlink(const uint8_t *path, size_t path_len) {
    if (!path || path_len == 0 || path_len >= 512u || memchr(path, '\0', path_len) != NULL) {
        return;
    }
    char cstr[512];
    memcpy(cstr, path, path_len);
    cstr[path_len] = '\0';
    unlink(cstr);
}

int32_t jam_os_compile_ll_rlimit(
    const uint8_t *ll_bytes, size_t ll_len,
    const uint8_t *out_path, size_t out_path_len
) {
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
    static uint32_t g_ll_seq = 0;
    char ll_cstr[512];
    int ln = snprintf(ll_cstr, sizeof(ll_cstr), "%s.%d.%u.ll", out_cstr, (int)getpid(), ++g_ll_seq);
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
    close(fd);

    pid_t pid = fork();
    if (pid < 0) {
        unlink(ll_cstr);
        return -4;
    }
    if (pid == 0) {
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
#if defined(__linux__)
            "-nostartfiles", "-Wl,-z,noexecstack",
#endif
            "-o", out_cstr, "--", ll_cstr, NULL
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
    return 0;
}
