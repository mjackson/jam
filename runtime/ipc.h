#ifndef JAM_IPC_H
#define JAM_IPC_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Multiplexed binary framing header (12 bytes, little-endian). */
#define JAM_IPC_HEADER_SIZE 12u
#define JAM_IPC_MAX_PAYLOAD (16u * 1024u * 1024u)

enum JamIpcOpcode {
    JAM_OP_REQ_HEAD   = 1,
    JAM_OP_REQ_BODY   = 2,
    JAM_OP_RES_HEAD   = 3,
    JAM_OP_RES_BODY   = 4,
    JAM_OP_STREAM_END = 5,
    JAM_OP_PING       = 6,
    JAM_OP_PONG       = 7,
    JAM_OP_SHUTDOWN   = 8,
    JAM_OP_SET_LIMITS = 9,
};

#define JAM_REQ_FLAG_NO_BODY     1u
#define JAM_REQ_FLAG_HAS_TIMEOUT 2u

typedef struct JamIpcHeader {
    uint32_t stream_id;
    uint16_t opcode;
    uint16_t flags;
    uint32_t length;
} JamIpcHeader;

int jam_ipc_write_all(int fd, const void *buf, size_t len);
int jam_ipc_read_all(int fd, void *buf, size_t len);
int jam_ipc_send_frame(int fd, uint32_t stream_id, uint16_t opcode, uint16_t flags, const void *payload, uint32_t len);
int jam_ipc_recv_header(int fd, JamIpcHeader *out_hdr);

/* Pass a file descriptor + fixed payload over an AF_UNIX socket via SCM_RIGHTS. */
int jam_ipc_send_fd(int sock_fd, int fd_to_send, const void *data, size_t data_len);
int jam_ipc_recv_fd(int sock_fd, int *out_fd, void *data, size_t data_len);

#ifdef __cplusplus
}
#endif

#endif /* JAM_IPC_H */
