#include "ipc.h"

#include <errno.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

static void encode_u32_le(uint8_t *dst, uint32_t v) {
    dst[0] = (uint8_t)(v & 0xffu);
    dst[1] = (uint8_t)((v >> 8) & 0xffu);
    dst[2] = (uint8_t)((v >> 16) & 0xffu);
    dst[3] = (uint8_t)((v >> 24) & 0xffu);
}

static void encode_u16_le(uint8_t *dst, uint16_t v) {
    dst[0] = (uint8_t)(v & 0xffu);
    dst[1] = (uint8_t)((v >> 8) & 0xffu);
}

static uint32_t decode_u32_le(const uint8_t *src) {
    return ((uint32_t)src[0])
        | ((uint32_t)src[1] << 8)
        | ((uint32_t)src[2] << 16)
        | ((uint32_t)src[3] << 24);
}

static uint16_t decode_u16_le(const uint8_t *src) {
    return (uint16_t)(((uint16_t)src[0]) | ((uint16_t)src[1] << 8));
}

int jam_ipc_write_all(int fd, const void *buf, size_t len) {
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

int jam_ipc_read_all(int fd, void *buf, size_t len) {
    uint8_t *p = (uint8_t *)buf;
    size_t got = 0;
    while (got < len) {
        ssize_t n = read(fd, p + got, len - got);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        got += (size_t)n;
    }
    return 0;
}

int jam_ipc_send_frame(int fd, uint32_t stream_id, uint16_t opcode, uint16_t flags, const void *payload, uint32_t len) {
    uint8_t hdr[JAM_IPC_HEADER_SIZE];
    encode_u32_le(hdr + 0, stream_id);
    encode_u16_le(hdr + 4, opcode);
    encode_u16_le(hdr + 6, flags);
    encode_u32_le(hdr + 8, len);
    if (len == 0 || payload == NULL) {
        return jam_ipc_write_all(fd, hdr, JAM_IPC_HEADER_SIZE);
    }
    struct iovec iov[2];
    iov[0].iov_base = hdr;
    iov[0].iov_len = JAM_IPC_HEADER_SIZE;
    iov[1].iov_base = (void *)payload;
    iov[1].iov_len = len;
    size_t total = JAM_IPC_HEADER_SIZE + (size_t)len;
    size_t sent = 0;
    while (sent < total) {
        struct iovec cur[2];
        int cnt = 0;
        if (sent < JAM_IPC_HEADER_SIZE) {
            cur[cnt].iov_base = hdr + sent;
            cur[cnt].iov_len = JAM_IPC_HEADER_SIZE - sent;
            cnt++;
            cur[cnt].iov_base = (void *)payload;
            cur[cnt].iov_len = len;
            cnt++;
        } else {
            size_t off = sent - JAM_IPC_HEADER_SIZE;
            cur[cnt].iov_base = (uint8_t *)payload + off;
            cur[cnt].iov_len = len - off;
            cnt++;
        }
        ssize_t n = writev(fd, cur, cnt);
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

int jam_ipc_recv_header(int fd, JamIpcHeader *out_hdr) {
    uint8_t hdr[JAM_IPC_HEADER_SIZE];
    if (jam_ipc_read_all(fd, hdr, JAM_IPC_HEADER_SIZE) != 0) {
        return -1;
    }
    out_hdr->stream_id = decode_u32_le(hdr + 0);
    out_hdr->opcode = decode_u16_le(hdr + 4);
    out_hdr->flags = decode_u16_le(hdr + 6);
    out_hdr->length = decode_u32_le(hdr + 8);
    if (out_hdr->length > JAM_IPC_MAX_PAYLOAD) {
        return -1;
    }
    return 0;
}

int jam_ipc_send_fd(int sock_fd, int fd_to_send, const void *data, size_t data_len) {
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
    memcpy(CMSG_DATA(cmsg), &fd_to_send, sizeof(int));

    for (;;) {
        ssize_t n = sendmsg(sock_fd, &msg, 0);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        return (n == (ssize_t)data_len) ? 0 : -1;
    }
}

int jam_ipc_recv_fd(int sock_fd, int *out_fd, void *data, size_t data_len) {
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

    for (;;) {
        ssize_t n = recvmsg(sock_fd, &msg, 0);
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n <= 0) {
            return -1;
        }
        struct cmsghdr *cmsg = CMSG_FIRSTHDR(&msg);
        if (!cmsg || cmsg->cmsg_level != SOL_SOCKET || cmsg->cmsg_type != SCM_RIGHTS) {
            return -1;
        }
        int fd = -1;
        memcpy(&fd, CMSG_DATA(cmsg), sizeof(int));
        *out_fd = fd;
        return 0;
    }
}
