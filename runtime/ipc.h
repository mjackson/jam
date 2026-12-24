#ifndef JAM_IPC_H
#define JAM_IPC_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Multiplexed binary framing constants shared between Blood host IPC and C worker loop. */
#define JAM_IPC_HEADER_SIZE            12u
#define JAM_IPC_MAX_PAYLOAD            (16u * 1024u * 1024u)
#define JAM_IPC_MAX_HEAD_BYTES         16384u
#define JAM_IPC_MAX_BODY_BYTES         (4u * 1024u * 1024u)
#define JAM_IPC_DEFAULT_WINDOW_BYTES   65536u
#define JAM_IPC_MAX_CONCURRENT_STREAMS 64u

enum JamIpcOpcode {
    JAM_OP_REQ_HEAD       = 1,
    JAM_OP_REQ_BODY       = 2,
    JAM_OP_RES_HEAD       = 3,
    JAM_OP_RES_BODY       = 4,
    JAM_OP_STREAM_END     = 5,
    JAM_OP_PING           = 6,
    JAM_OP_PONG           = 7,
    JAM_OP_SHUTDOWN       = 8,
    JAM_OP_SET_LIMITS     = 9,
    JAM_OP_WINDOW_UPDATE  = 10,
    JAM_OP_STREAM_RESET   = 11,
    JAM_OP_FETCH_START    = 12,
    JAM_OP_FETCH_BODY     = 13,
    JAM_OP_FETCH_RES_HEAD = 14,
    JAM_OP_FETCH_RES_BODY = 15,
    JAM_OP_FETCH_END      = 16,
    JAM_OP_WAIT_UNTIL_DONE = 17,
    JAM_OP_ENV_RPC_REQ    = 18,
    JAM_OP_ENV_RPC_RES    = 19,
};

#define JAM_REQ_FLAG_NO_BODY          1u
#define JAM_REQ_FLAG_HAS_TIMEOUT      2u
#define JAM_REQ_FLAG_HAS_WALL_TIMEOUT 4u
#define JAM_RES_FLAG_END_STREAM       1u

typedef struct JamIpcHeader {
    uint32_t stream_id;
    uint16_t opcode;
    uint16_t flags;
    uint32_t length;
} JamIpcHeader;

#ifdef __cplusplus
}
#endif

#endif /* JAM_IPC_H */
