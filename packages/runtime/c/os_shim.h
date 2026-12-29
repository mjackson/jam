#ifndef JAM_OS_SHIM_H
#define JAM_OS_SHIM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Stateless POSIX/OS syscall wrappers for Blood host & runtime modules. */
uint64_t jam_now_ns(void);
int64_t jam_os_wall_time_sec(void);
int64_t jam_os_wall_time_ms(void);
int32_t jam_os_fill_random(uint8_t *buf, size_t len);

#define JAM_EV_ADD   1
#define JAM_EV_MOD   2
#define JAM_EV_DEL   3

#define JAM_EV_READ  1u
#define JAM_EV_WRITE 2u
#define JAM_EV_HUP   4u
#define JAM_EV_ERR   8u

int32_t jam_os_ev_create(void);
int32_t jam_os_ev_ctl(int32_t ev_fd, int32_t op, int32_t fd, uint32_t events, uint64_t token);
int32_t jam_os_ev_wait(
    int32_t ev_fd,
    uint64_t *out_tokens, size_t out_tokens_cap,
    uint32_t *out_events, size_t out_events_cap,
    int32_t timeout_ms
);

int32_t jam_os_tcp_listen(uint16_t port);
int32_t jam_os_tcp_listen_host(const uint8_t *host, size_t host_len, uint16_t port, int32_t reuseport);
int32_t jam_os_tcp_local_port(int32_t listen_fd);
int32_t jam_os_tcp_accept(int32_t listen_fd);
int32_t jam_os_fd_read(int32_t fd, uint8_t *buf, size_t cap);
int32_t jam_os_fd_write_some(int32_t fd, const uint8_t *buf, size_t len);
int32_t jam_os_fd_set_nonblocking(int32_t fd);
void jam_os_fd_close(int32_t fd);
int32_t jam_os_poll(
    const int32_t *fds, size_t nfds,
    const int16_t *events, size_t events_len,
    int16_t *revents, size_t revents_len,
    int32_t timeout_ms
);

int32_t jam_os_socketpair(int32_t *out_fds, size_t out_len);
int32_t jam_os_supports_reuseport_lb(void);
int32_t jam_os_send_fd2(
    int32_t sock_fd,
    int32_t fd1,
    int32_t fd2,
    const uint8_t *data,
    size_t data_len
);
int32_t jam_os_recv_fd2(
    int32_t sock_fd,
    int32_t *out_fds,
    size_t out_fds_cap,
    uint8_t *out_data,
    size_t out_data_cap
);
int jam_os_recv_fds(int sock_fd, int *out_fd1, int *out_fd2, void *data, size_t data_len);
int jam_os_write_all_blocking(int fd, const void *buf, size_t len);

int32_t jam_os_pid_is_alive(int32_t pid);
void jam_os_kill_pgrp_sigkill(int32_t pid);
void jam_os_waitpid(int32_t pid);
uint64_t jam_os_pid_rss_bytes(int32_t pid);
uint64_t jam_os_pid_footprint_bytes(int32_t pid);

int64_t jam_os_file_size(const uint8_t *path, size_t path_len);
int32_t jam_os_open_counter(const uint8_t *path, size_t path_len);
int32_t jam_os_read_counter(int32_t fd, uint8_t *buf, size_t cap);
int32_t jam_os_watch_changes(int32_t fd, const uint8_t *path, size_t path_len);
int64_t jam_os_read_file(const uint8_t *path, size_t path_len, uint8_t *out_buf, size_t out_cap);
int32_t jam_os_write_file(const uint8_t *path, size_t path_len, const uint8_t *data, size_t len);
void jam_os_unlink(const uint8_t *path, size_t path_len);
uint64_t jam_os_raise_nofile(uint64_t target);
int32_t jam_os_prewarm_fdtable(uint32_t target_fd);
uint64_t jam_os_rlimit_nproc(void);
uint64_t jam_os_host_memory_bytes(void);
uint32_t jam_os_available_cpus(void);
int32_t jam_os_is_linux(void);
int32_t jam_os_compile_ll_rlimit(
    const uint8_t *ll_bytes, size_t ll_len,
    const uint8_t *out_path, size_t out_path_len
);

#ifdef __cplusplus
}
#endif

#endif /* JAM_OS_SHIM_H */
