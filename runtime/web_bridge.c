#include "web_bridge.h"

#include <stdlib.h>
#include <string.h>

static JamWebDispatchFn g_web_dispatch = NULL;

void jam_web_register_dispatch(JamWebDispatchFn fn) {
    g_web_dispatch = fn;
}

int32_t jam_web_is_registered(void) {
    return g_web_dispatch != NULL ? 1 : 0;
}

int32_t jam_web_call(
    uint32_t op,
    const uint8_t *in_ptr,
    size_t in_len,
    uint8_t *out_ptr,
    size_t out_cap,
    size_t *out_len
) {
    if (!g_web_dispatch) {
        if (out_len) *out_len = 0;
        return JAM_WEB_ERR_UNREGISTERED;
    }
    static uint8_t kEmptyIn[1] = {0};
    static uint8_t kEmptyOut[1] = {0};
    const uint8_t *safe_in = (in_ptr != NULL && in_len > 0) ? in_ptr : kEmptyIn;
    size_t safe_in_len = (in_ptr != NULL) ? in_len : 0u;
    uint8_t *safe_out = (out_ptr != NULL && out_cap > 0) ? out_ptr : kEmptyOut;
    size_t safe_out_cap = (out_ptr != NULL) ? out_cap : 0u;
    uint64_t written = 0;
    int32_t rc = g_web_dispatch(op, safe_in, safe_in_len, safe_out, safe_out_cap, &written, 1u);
    if (out_len) {
        *out_len = (size_t)written;
    }
    return rc;
}

int32_t jam_web_call_alloc(
    uint32_t op,
    const uint8_t *in_ptr,
    size_t in_len,
    uint8_t **out_ptr,
    size_t *out_len
) {
    if (!out_ptr || !out_len) {
        return JAM_WEB_ERR_OPERATION;
    }
    *out_ptr = NULL;
    *out_len = 0;
    if (!g_web_dispatch) {
        return JAM_WEB_ERR_UNREGISTERED;
    }

    const size_t kMaxInitCap = 16u * 1024u * 1024u;
    size_t cap = kMaxInitCap;
    if (in_len < 512u) {
        cap = 1024u;
    } else if (in_len < (kMaxInitCap - 512u) / 2u) {
        cap = in_len * 2u + 512u;
    }
    uint8_t *buf = (uint8_t *)malloc(cap);
    if (!buf) {
        return JAM_WEB_ERR_OPERATION;
    }
    size_t needed = 0;
    int32_t rc = jam_web_call(op, in_ptr, in_len, buf, cap, &needed);
    if (rc == JAM_WEB_ERR_BUF_TOO_SMALL && needed > cap && needed <= 32u * 1024u * 1024u) {
        uint8_t *grown = (uint8_t *)realloc(buf, needed);
        if (!grown) {
            free(buf);
            return JAM_WEB_ERR_OPERATION;
        }
        buf = grown;
        cap = needed;
        needed = 0;
        rc = jam_web_call(op, in_ptr, in_len, buf, cap, &needed);
    }
    if (rc != JAM_WEB_OK) {
        free(buf);
        return rc;
    }
    *out_ptr = buf;
    *out_len = needed;
    return JAM_WEB_OK;
}

int32_t jam_web_call_arena(
    JamArena *arena,
    uint32_t op,
    const uint8_t *in_ptr,
    size_t in_len,
    const uint8_t **out_ptr,
    uint64_t *out_len
) {
    if (!out_ptr || !out_len) {
        return JAM_WEB_ERR_OPERATION;
    }
    *out_ptr = (const uint8_t *)"";
    *out_len = 0;
    if (!arena) {
        return JAM_WEB_ERR_OPERATION;
    }
    /* Fast path: avoid heap malloc/free for typical Web API outputs <= 1 KiB. */
    uint8_t stack_buf[1024];
    size_t len = 0;
    int32_t rc = jam_web_call(op, in_ptr, in_len, stack_buf, sizeof(stack_buf), &len);
    if (rc == JAM_WEB_OK) {
        if (len == 0) {
            return JAM_WEB_OK;
        }
        uint8_t *copy = (uint8_t *)jam_arena_alloc(arena, len, 1);
        if (!copy) {
            return JAM_WEB_ERR_OPERATION;
        }
        memcpy(copy, stack_buf, len);
        *out_ptr = copy;
        *out_len = (uint64_t)len;
        return JAM_WEB_OK;
    }
    if (rc != JAM_WEB_ERR_BUF_TOO_SMALL) {
        return rc;
    }
    uint8_t *tmp = NULL;
    len = 0;
    rc = jam_web_call_alloc(op, in_ptr, in_len, &tmp, &len);
    if (rc != JAM_WEB_OK) {
        return rc;
    }
    if (len == 0) {
        free(tmp);
        *out_ptr = (const uint8_t *)"";
        *out_len = 0;
        return JAM_WEB_OK;
    }
    uint8_t *copy = (uint8_t *)jam_arena_alloc(arena, len, 1);
    if (!copy) {
        free(tmp);
        return JAM_WEB_ERR_OPERATION;
    }
    memcpy(copy, tmp, len);
    free(tmp);
    *out_ptr = copy;
    *out_len = (uint64_t)len;
    return JAM_WEB_OK;
}
