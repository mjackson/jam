#include "web_bridge.h"

#include <stdatomic.h>
#include <string.h>

static _Atomic(JamWebDispatchFn) g_web_dispatch = NULL;

void jam_web_register_dispatch(JamWebDispatchFn fn) {
    atomic_store_explicit(&g_web_dispatch, fn, memory_order_release);
}

int32_t jam_web_is_registered(void) {
    return atomic_load_explicit(&g_web_dispatch, memory_order_acquire) != NULL ? 1 : 0;
}

int32_t jam_web_call(uint32_t stream_id, uint32_t op, const uint8_t *in_ptr, size_t in_len,
                     uint8_t *out_ptr, size_t out_cap, size_t *out_len) {
    JamWebDispatchFn dispatch = atomic_load_explicit(&g_web_dispatch, memory_order_acquire);
    if (!dispatch) {
        if (out_len) *out_len = 0;
        return JAM_WEB_ERR_UNREGISTERED;
    }
    uint8_t empty_in[1] = {0}, empty_out[1] = {0};
    const uint8_t *safe_in = (in_ptr && in_len > 0) ? in_ptr : empty_in;
    size_t safe_in_len = in_ptr ? in_len : 0u;
    uint8_t *safe_out = (out_ptr && out_cap > 0) ? out_ptr : empty_out;
    size_t safe_out_cap = out_ptr ? out_cap : 0u;
    uint64_t written = 0;
    int32_t rc = dispatch(stream_id, op, safe_in, safe_in_len, safe_out, safe_out_cap, &written, 1u);
    if (written > (uint64_t)SIZE_MAX || (rc == JAM_WEB_OK && written > (uint64_t)safe_out_cap)) {
        if (out_len) *out_len = 0;
        return JAM_WEB_ERR_OPERATION;
    }
    if (out_len) *out_len = (size_t)written;
    return rc;
}

int32_t jam_web_call_arena(uint32_t stream_id, JamArena *arena, uint32_t op, const uint8_t *in_ptr,
                           size_t in_len, const uint8_t **out_ptr, uint64_t *out_len) {
    if (!out_ptr || !out_len) return JAM_WEB_ERR_OPERATION;
    *out_ptr = (const uint8_t *)"";
    *out_len = 0;
    if (!arena) return JAM_WEB_ERR_OPERATION;
    /* Fast path: avoid heap malloc/free for typical Web API outputs <= 1 KiB. */
    uint8_t stack_buf[1024];
    size_t len = 0;
    int32_t rc = jam_web_call(stream_id, op, in_ptr, in_len, stack_buf, sizeof(stack_buf), &len);
    if (rc == JAM_WEB_OK) {
        if (len == 0) return JAM_WEB_OK;
        uint8_t *copy = (uint8_t *)jam_arena_alloc(arena, len, 1);
        if (!copy) return JAM_WEB_ERR_OPERATION;
        memcpy(copy, stack_buf, len);
        *out_ptr = copy;
        *out_len = (uint64_t)len;
        return JAM_WEB_OK;
    }
    if (rc != JAM_WEB_ERR_BUF_TOO_SMALL || len == 0 || len > 32u * 1024u * 1024u) return rc;
    /* Exact-sized direct arena allocation: zero intermediate malloc or double copy. */
    uint8_t *direct = (uint8_t *)jam_arena_alloc(arena, len, 1);
    if (!direct) return JAM_WEB_ERR_OPERATION;
    size_t written = 0;
    rc = jam_web_call(stream_id, op, in_ptr, in_len, direct, len, &written);
    if (rc != JAM_WEB_OK) return rc;
    *out_ptr = direct;
    *out_len = (uint64_t)written;
    return JAM_WEB_OK;
}
