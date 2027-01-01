#include "web_ops.h"
#include "aot_abi.h"
#include "os_shim.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

#define WEB_OPS_STACK_CAP 4096u
#define WEB_OPS_MAX_BYTES (16u * 1024u * 1024u)
#define WEB_OPS_COARSEN_NS 100000ull

extern void jam_qjs_set_inbound_dispatch(JSContext *js_ctx, JSValueConst dispatch_fn, JSValueConst extract_fn, JSValueConst fast_cfg);
extern int32_t jam_qjs_is_active_ctx(JSContext *js_ctx, JSValueConst v);

static uint64_t g_math_rng_state = 0u;
static uint64_t g_clock_epoch = 0u;
static int64_t g_post_fork_wall_ms = 0;
static uint64_t g_post_fork_mono_ns = 0u;

static void seed_math_rng(void) {
    uint64_t s = 0u;
    if (jam_os_fill_random((uint8_t *)&s, sizeof(s)) != 0 || s == 0u) {
        s = jam_now_ns() ^ (uint64_t)(uintptr_t)&g_math_rng_state ^ 0x9e3779b97f4a7c15ull;
        if (s == 0u) {
            s = 1u;
        }
    }
    g_math_rng_state = s;
}

void jam_web_ops_post_fork_reset(void) {
    seed_math_rng();
    g_post_fork_wall_ms = jam_os_wall_time_ms();
    g_post_fork_mono_ns = (jam_now_ns() / WEB_OPS_COARSEN_NS) * WEB_OPS_COARSEN_NS;
    g_clock_epoch += 1u;
}

static JSValue op_math_random(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    if (g_math_rng_state == 0u) {
        seed_math_rng();
    }
    uint64_t x = g_math_rng_state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    g_math_rng_state = x;
    uint64_t v = x * 0x2545F4914F6CDD1Dull;
    uint64_t bits = (0x3ffull << 52) | (v >> 12);
    double d = 0.0;
    memcpy(&d, &bits, sizeof(d));
    return JS_NewFloat64(ctx, d - 1.0);
}

static JSValue op_clock_epoch(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    return JS_NewFloat64(ctx, (double)g_clock_epoch);
}

static JSValue op_clock_origin_wall_ms(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    return JS_NewFloat64(ctx, (double)g_post_fork_wall_ms);
}

static JSValue op_clock_origin_mono_ns(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    return JS_NewFloat64(ctx, (double)g_post_fork_mono_ns);
}

static inline const uint8_t *ops_safe_cp(const uint8_t *p, size_t n) {
    return n > 0u ? p : (const uint8_t *)"";
}

static inline uint8_t *ops_safe_mp(uint8_t *p, size_t n, uint8_t *dummy) {
    return n > 0u ? p : dummy;
}

static void drain_pending_exc(JSContext *ctx) {
    if (ctx && JS_HasException(ctx)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
    }
}

static JSValue ops_extract_bytes(
    JSContext *ctx, JSValueConst val, int writable,
    uint8_t **out_ptr, size_t *out_len, JSValue *out_keep
) {
    *out_ptr = NULL;
    *out_len = 0u;
    *out_keep = JS_UNDEFINED;
    if (JS_GetTypedArrayType(val) >= 0) {
        size_t boff = 0u, blen = 0u, bpe = 0u;
        JSValue backing = JS_GetTypedArrayBuffer(ctx, val, &boff, &blen, &bpe);
        if (JS_IsException(backing)) return JS_EXCEPTION;
        if (writable && JS_IsImmutableArrayBuffer(backing) > 0) {
            JS_FreeValue(ctx, backing);
            return JS_ThrowTypeError(ctx, "immutable ArrayBuffer");
        }
        size_t tlen = 0u;
        uint8_t *tptr = JS_GetArrayBuffer(ctx, &tlen, backing);
        if (JS_HasException(ctx) || (!tptr && tlen > 0u) || boff > tlen || blen > tlen - boff) {
            JS_FreeValue(ctx, backing);
            if (!JS_HasException(ctx)) {
                return JS_ThrowTypeError(ctx, "detached buffer view");
            }
            return JS_EXCEPTION;
        }
        *out_ptr = (blen > 0u && tptr) ? (tptr + boff) : NULL;
        *out_len = blen;
        *out_keep = backing;
        return JS_UNDEFINED;
    }
    if (JS_IsArrayBuffer(val)) {
        if (writable && JS_IsImmutableArrayBuffer(val) > 0) {
            return JS_ThrowTypeError(ctx, "immutable ArrayBuffer");
        }
        size_t raw_len = 0u;
        uint8_t *raw_ptr = JS_GetArrayBuffer(ctx, &raw_len, val);
        if (JS_HasException(ctx) || (!raw_ptr && raw_len > 0u)) {
            if (!JS_HasException(ctx)) {
                return JS_ThrowTypeError(ctx, "detached ArrayBuffer");
            }
            return JS_EXCEPTION;
        }
        *out_ptr = (raw_len > 0u && raw_ptr) ? raw_ptr : NULL;
        *out_len = raw_len;
        return JS_UNDEFINED;
    }
    return JS_ThrowTypeError(ctx, "expected Uint8Array or ArrayBuffer");
}

static JSValue ops_return_u8(JSContext *ctx, const uint8_t *src, size_t len) {
    return JS_NewUint8ArrayCopy(ctx, ops_safe_cp(src, len), len);
}

static JSValue op_clock_wall_ms(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    return JS_NewFloat64(ctx, (double)jam_os_wall_time_ms());
}

static JSValue op_clock_mono_ns(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    uint64_t ns = (jam_now_ns() / WEB_OPS_COARSEN_NS) * WEB_OPS_COARSEN_NS;
    return JS_NewFloat64(ctx, (double)ns);
}

static JSValue op_random_uuid(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    uint8_t r16[16];
    if (jam_os_fill_random(r16, sizeof(r16)) != 0) {
        return JS_ThrowInternalError(ctx, "CSPRNG failure");
    }
    uint8_t out[36];
    uint64_t olen = 0u;
    if (jam_web_crypto_random_uuid(r16, sizeof(r16), out, sizeof(out), &olen, 1u) != 0 || olen != 36u) {
        return JS_ThrowInternalError(ctx, "UUID generation failure");
    }
    return JS_NewStringLen(ctx, (const char *)out, 36u);
}

static int is_integer_typed_array(JSValueConst val) {
    int kind = (int)JS_GetTypedArrayType(val);
    return kind >= (int)JS_TYPED_ARRAY_UINT8C && kind <= (int)JS_TYPED_ARRAY_BIG_UINT64;
}

static JSValue op_fill_random(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_ThrowTypeError(ctx, "fillRandom requires buffer");
    if (!is_integer_typed_array(argv[0])) {
        return JS_NewInt32(ctx, -3);
    }
    uint8_t *ptr = NULL;
    size_t len = 0u;
    JSValue keep = JS_UNDEFINED;
    JSValue err = ops_extract_bytes(ctx, argv[0], 1, &ptr, &len, &keep);
    if (JS_IsException(err)) return JS_EXCEPTION;
    if (len > 65536u) {
        JS_FreeValue(ctx, keep);
        return JS_NewInt32(ctx, -2);
    }
    int32_t rc = (len > 0u) ? jam_os_fill_random(ptr, len) : 0;
    JS_FreeValue(ctx, keep);
    return JS_NewInt32(ctx, rc);
}

static JSValue op_set_timer(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 3) return JS_ThrowTypeError(ctx, "setTimer requires (cb, delayMs, isInterval, ...args)");
    double d = 0.0;
    if (JS_ToFloat64(ctx, &d, argv[1]) < 0) return JS_EXCEPTION;
    uint32_t delay_ms = 0u;
    if (isfinite(d) && d > 0.0) {
        delay_ms = (d > 86400000.0) ? 86400000u : (uint32_t)d;
    }
    int is_interval = JS_ToBool(ctx, argv[2]);
    if (is_interval < 0) return JS_EXCEPTION;
    int is_code = !JS_IsFunction(ctx, argv[0]);
    JSValue fn_or_code = JS_DupValue(ctx, argv[0]);
    if (is_code) {
        JSValue s = JS_ToString(ctx, argv[0]);
        JS_FreeValue(ctx, fn_or_code);
        if (JS_IsException(s)) return JS_EXCEPTION;
        fn_or_code = s;
    }
    uint32_t tid = 0u;
    int32_t rc = jam_qjs_arm_timer(
        ctx, fn_or_code, is_code, is_interval, delay_ms,
        argc > 3 ? argc - 3 : 0, argc > 3 ? &argv[3] : NULL, &tid
    );
    JS_FreeValue(ctx, fn_or_code);
    if (rc != 0) return JS_EXCEPTION;
    return JS_NewUint32(ctx, tid);
}

static JSValue op_clear_timer(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_UNDEFINED;
    uint32_t tid = 0u;
    if (JS_ToUint32(ctx, &tid, argv[0]) < 0) return JS_EXCEPTION;
    if (tid > 0u) jam_qjs_clear_timer(ctx, tid);
    return JS_UNDEFINED;
}

static JSValue microtask_job(JSContext *ctx, int argc, JSValueConst *argv) {
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) return JS_UNDEFINED;
    return JS_Call(ctx, argv[0], JS_UNDEFINED, 0, NULL);
}

static JSValue op_queue_microtask(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
        return JS_ThrowTypeError(ctx, "queueMicrotask requires a function");
    }
    JSValueConst fn = argv[0];
    if (JS_EnqueueJob(ctx, microtask_job, 1, &fn) < 0) {
        return JS_EXCEPTION;
    }
    return JS_UNDEFINED;
}

static JSValue op_queue_task(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
        return JS_ThrowTypeError(ctx, "queueTask requires a function");
    }
    if (jam_qjs_queue_task(ctx, argv[0]) != 0) {
        return JS_EXCEPTION;
    }
    return JS_UNDEFINED;
}

static JSValue op_set_promise_rejection_hook(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) return JS_NewInt32(ctx, 0);
    return JS_NewInt32(ctx, jam_qjs_set_promise_rejection_hook(ctx, argv[0]) == 0 ? 1 : 0);
}

static JSValue op_set_microtask_checkpoint_hook(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) return JS_NewInt32(ctx, 0);
    return JS_NewInt32(ctx, jam_qjs_set_microtask_checkpoint_hook(ctx, argv[0]) == 0 ? 1 : 0);
}

static JSValue op_set_error_report_hook(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) return JS_NewInt32(ctx, 0);
    return JS_NewInt32(ctx, jam_qjs_set_error_report_hook(ctx, argv[0]) == 0 ? 1 : 0);
}

static JSValue op_push_log(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) return JS_UNDEFINED;
    int32_t lvl = 0;
    if (JS_ToInt32(ctx, &lvl, argv[0]) < 0) return JS_EXCEPTION;
    size_t len = 0u;
    const char *cs = JS_ToCStringLen(ctx, &len, argv[1]);
    if (!cs) return JS_EXCEPTION;
    jam_qjs_push_log(ctx, (uint8_t)(lvl & 0xFF), (const uint8_t *)cs, len);
    JS_FreeCString(ctx, cs);
    return JS_UNDEFINED;
}

static JSValue op_dom_exception_code(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_NewUint32(ctx, 0u);
    size_t len = 0u;
    const char *cs = JS_ToCStringLen(ctx, &len, argv[0]);
    if (!cs) return JS_EXCEPTION;
    uint32_t code = jam_web_dom_exception_code((const uint8_t *)cs, len);
    JS_FreeCString(ctx, cs);
    return JS_NewUint32(ctx, code);
}

static JSValue op_utf8_decode_slice(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 3) return JS_NewStringLen(ctx, "", 0);
    uint32_t start = 0u, end = 0u;
    if (JS_ToUint32(ctx, &start, argv[1]) < 0 || JS_ToUint32(ctx, &end, argv[2]) < 0) return JS_EXCEPTION;
    uint8_t *ptr = NULL; size_t len = 0u; JSValue keep = JS_UNDEFINED;
    JSValue err = ops_extract_bytes(ctx, argv[0], 0, &ptr, &len, &keep);
    if (JS_IsException(err)) return err;
    JSValue res = (start <= end && (size_t)end <= len && (end == start || ptr != NULL))
        ? JS_NewStringLen(ctx, end > start ? (const char *)(ptr + start) : "", (size_t)(end - start))
        : JS_ThrowRangeError(ctx, "utf8DecodeSlice bounds");
    JS_FreeValue(ctx, keep);
    return res;
}

static JSValue op_url_parse(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_NULL;
    size_t in_len = 0u, base_len = 0u;
    const char *in_cs = JS_ToCStringLen(ctx, &in_len, argv[0]);
    if (!in_cs) return JS_EXCEPTION;
    uint32_t has_base = (argc >= 3 && JS_ToBool(ctx, argv[1]) > 0) ? 1u : 0u;
    const char *base_cs = has_base ? JS_ToCStringLen(ctx, &base_len, argv[2]) : NULL;
    if (has_base && !base_cs) { JS_FreeCString(ctx, in_cs); return JS_EXCEPTION; }
    uint8_t stack[WEB_OPS_STACK_CAP], *buf = stack; size_t cap = sizeof(stack); uint64_t olen = 0u;
    const uint8_t *bp = base_cs ? (const uint8_t *)base_cs : (const uint8_t *)"";
    int32_t rc = jam_web_url_parse((const uint8_t *)in_cs, in_len, has_base, bp, base_len, buf, cap, &olen, 1u);
    if (rc == -2 && olen > WEB_OPS_MAX_BYTES) { if (base_cs) JS_FreeCString(ctx, base_cs); JS_FreeCString(ctx, in_cs); return JS_ThrowRangeError(ctx, "web op output exceeds maximum size"); }
    if (rc == -2 && olen > cap) {
        buf = (uint8_t *)js_malloc(ctx, (size_t)olen);
        if (!buf) { if (base_cs) JS_FreeCString(ctx, base_cs); JS_FreeCString(ctx, in_cs); return JS_ThrowOutOfMemory(ctx); }
        cap = (size_t)olen;
        rc = jam_web_url_parse((const uint8_t *)in_cs, in_len, has_base, bp, base_len, buf, cap, &olen, 1u);
    }
    if (base_cs) JS_FreeCString(ctx, base_cs);
    JS_FreeCString(ctx, in_cs);
    JSValue res = (rc == 0 && olen <= cap) ? ops_return_u8(ctx, buf, (size_t)olen) : JS_NULL;
    if (buf != stack) js_free(ctx, buf);
    return res;
}

static JSValue op_url_can_parse(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_FALSE;
    size_t in_len = 0u, base_len = 0u;
    const char *in_cs = JS_ToCStringLen(ctx, &in_len, argv[0]);
    if (!in_cs) return JS_EXCEPTION;
    uint32_t has_base = (argc >= 3 && JS_ToBool(ctx, argv[1]) > 0) ? 1u : 0u;
    const char *base_cs = has_base ? JS_ToCStringLen(ctx, &base_len, argv[2]) : NULL;
    if (has_base && !base_cs) { JS_FreeCString(ctx, in_cs); return JS_EXCEPTION; }
    int32_t ok = jam_web_url_can_parse((const uint8_t *)in_cs, in_len, has_base, base_cs ? (const uint8_t *)base_cs : (const uint8_t *)"", base_len);
    if (base_cs) JS_FreeCString(ctx, base_cs);
    JS_FreeCString(ctx, in_cs);
    return JS_NewBool(ctx, ok != 0);
}

static JSValue op_url_set(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 3) return JS_NULL;
    uint32_t field_id = 0u; if (JS_ToUint32(ctx, &field_id, argv[0]) < 0) return JS_EXCEPTION;
    size_t href_len = 0u, val_len = 0u;
    const char *href_cs = JS_ToCStringLen(ctx, &href_len, argv[1]);
    if (!href_cs) return JS_EXCEPTION;
    const char *val_cs = JS_ToCStringLen(ctx, &val_len, argv[2]);
    if (!val_cs) { JS_FreeCString(ctx, href_cs); return JS_EXCEPTION; }
    uint8_t stack[WEB_OPS_STACK_CAP], *buf = stack; size_t cap = sizeof(stack); uint64_t olen = 0u;
    const uint8_t *hp = ops_safe_cp((const uint8_t *)href_cs, href_len), *vp = ops_safe_cp((const uint8_t *)val_cs, val_len);
    int32_t rc = jam_web_url_set(field_id, hp, href_len, vp, val_len, buf, cap, &olen, 1u);
    if (rc == -2 && olen > WEB_OPS_MAX_BYTES) { JS_FreeCString(ctx, val_cs); JS_FreeCString(ctx, href_cs); return JS_ThrowRangeError(ctx, "web op output exceeds maximum size"); }
    if (rc == -2 && olen > cap) {
        buf = (uint8_t *)js_malloc(ctx, (size_t)olen);
        if (!buf) { JS_FreeCString(ctx, val_cs); JS_FreeCString(ctx, href_cs); return JS_ThrowOutOfMemory(ctx); }
        cap = (size_t)olen;
        rc = jam_web_url_set(field_id, hp, href_len, vp, val_len, buf, cap, &olen, 1u);
    }
    JS_FreeCString(ctx, val_cs); JS_FreeCString(ctx, href_cs);
    JSValue res = (rc == 0 && olen <= cap) ? ops_return_u8(ctx, buf, (size_t)olen) : JS_NULL;
    if (buf != stack) js_free(ctx, buf);
    return res;
}

static JSValue op_urlsp_parse(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return ops_return_u8(ctx, NULL, 0u);
    size_t in_len = 0u;
    const char *in_cs = JS_ToCStringLen(ctx, &in_len, argv[0]);
    if (!in_cs) return JS_EXCEPTION;
    uint8_t stack[WEB_OPS_STACK_CAP], *buf = stack; size_t cap = sizeof(stack); uint64_t olen = 0u;
    int32_t rc = jam_web_urlsp_parse((const uint8_t *)in_cs, in_len, buf, cap, &olen, 1u);
    if (rc == -2 && olen > WEB_OPS_MAX_BYTES) { JS_FreeCString(ctx, in_cs); return JS_ThrowRangeError(ctx, "web op output exceeds maximum size"); }
    if (rc == -2 && olen > cap) {
        buf = (uint8_t *)js_malloc(ctx, (size_t)olen);
        if (!buf) { JS_FreeCString(ctx, in_cs); return JS_ThrowOutOfMemory(ctx); }
        cap = (size_t)olen;
        rc = jam_web_urlsp_parse((const uint8_t *)in_cs, in_len, buf, cap, &olen, 1u);
    }
    JS_FreeCString(ctx, in_cs);
    JSValue res = (rc == 0 && olen <= cap) ? ops_return_u8(ctx, buf, (size_t)olen) : ops_return_u8(ctx, NULL, 0u);
    if (buf != stack) js_free(ctx, buf);
    return res;
}

typedef int32_t (*Utf16TransformFn)(
    const uint8_t *, size_t, uint8_t *, size_t, uint64_t *, size_t
);

#if defined(__BYTE_ORDER__) && (__BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__)
#error "web_ops.c requires little-endian UTF-16 host layout"
#endif

static int ops_get_utf16(JSContext *ctx, JSValueConst arg, const uint8_t **ptr, size_t *len, const uint16_t **u16, JSValue *keep) {
    *u16 = NULL; *keep = JS_UNDEFINED; uint8_t *bp = NULL;
    if (!JS_IsString(arg)) { if (JS_IsException(ops_extract_bytes(ctx, arg, 0, &bp, len, keep))) return 0; *ptr = bp; return 1; }
    size_t n = 0u; const uint16_t *p = JS_ToCStringLenUTF16(ctx, &n, arg);
    if (!p) return 0;
    if (n > SIZE_MAX / 2u) { JS_FreeCStringUTF16(ctx, p); JS_ThrowRangeError(ctx, "string too large"); return 0; }
    *u16 = p; *ptr = (const uint8_t *)p; *len = n * 2u; return 1;
}

static JSValue call_utf16_op(JSContext *ctx, JSValueConst arg, Utf16TransformFn fn, int as_str) {
    const uint8_t *ptr = NULL; size_t len = 0u; JSValue keep = JS_UNDEFINED; const uint16_t *u16 = NULL;
    if (!ops_get_utf16(ctx, arg, &ptr, &len, &u16, &keep)) return JS_EXCEPTION;
    uint8_t stack[WEB_OPS_STACK_CAP], *buf = stack; size_t cap = sizeof(stack); uint64_t olen = 0u;
    int32_t rc = fn(ops_safe_cp(ptr, len), len, buf, cap, &olen, 1u);
    if (rc == -2 && olen > WEB_OPS_MAX_BYTES) { if (u16) JS_FreeCStringUTF16(ctx, u16); else JS_FreeValue(ctx, keep); return JS_ThrowRangeError(ctx, "web op output exceeds maximum size"); }
    if (rc == -2 && olen > cap) {
        buf = (uint8_t *)js_malloc(ctx, (size_t)olen);
        if (!buf) { if (u16) JS_FreeCStringUTF16(ctx, u16); else JS_FreeValue(ctx, keep); return JS_ThrowOutOfMemory(ctx); }
        cap = (size_t)olen;
        rc = fn(ops_safe_cp(ptr, len), len, buf, cap, &olen, 1u);
    }
    if (u16) JS_FreeCStringUTF16(ctx, u16); else JS_FreeValue(ctx, keep);
    JSValue res = (rc == 0 && olen <= cap)
        ? (as_str ? JS_NewStringLen(ctx, (const char *)ops_safe_cp(buf, (size_t)olen), (size_t)olen) : ops_return_u8(ctx, buf, (size_t)olen))
        : JS_NULL;
    if (buf != stack) js_free(ctx, buf);
    return res;
}

static JSValue op_btoa_utf16(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return argc < 1 ? JS_NULL : call_utf16_op(ctx, argv[0], jam_web_btoa_utf16, 1);
}
static JSValue op_atob_utf16(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return argc < 1 ? JS_NULL : call_utf16_op(ctx, argv[0], jam_web_atob_utf16, 1);
}
static JSValue op_text_encode_utf16(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return argc < 1 ? ops_return_u8(ctx, NULL, 0u) : call_utf16_op(ctx, argv[0], jam_web_text_encode_utf16, 0);
}

static JSValue op_text_encode_into_utf16(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) return JS_ThrowTypeError(ctx, "textEncodeIntoUtf16 requires (utf16le, dst)");
    const uint8_t *in_ptr = NULL; uint8_t *dst_ptr = NULL; size_t in_len = 0u, dst_len = 0u;
    JSValue in_keep = JS_UNDEFINED, dst_keep = JS_UNDEFINED; const uint16_t *u16 = NULL;
    if (!ops_get_utf16(ctx, argv[0], &in_ptr, &in_len, &u16, &in_keep)) return JS_EXCEPTION;
    if (JS_IsException(ops_extract_bytes(ctx, argv[1], 1, &dst_ptr, &dst_len, &dst_keep))) {
        if (u16) JS_FreeCStringUTF16(ctx, u16); else JS_FreeValue(ctx, in_keep);
        return JS_EXCEPTION;
    }
    uint8_t dummy = 0u; uint32_t counts[2] = {0u, 0u};
    int32_t rc = jam_web_text_encode_into_utf16(ops_safe_cp(in_ptr, in_len), in_len, ops_safe_mp(dst_ptr, dst_len, &dummy), dst_len, counts, 2u);
    JS_FreeValue(ctx, dst_keep);
    if (u16) JS_FreeCStringUTF16(ctx, u16); else JS_FreeValue(ctx, in_keep);
    if (rc != 0) return JS_ThrowTypeError(ctx, "textEncodeIntoUtf16 failed");
    JSValue out = JS_NewArray(ctx);
    if (JS_IsException(out)) return JS_EXCEPTION;
    if (JS_DefinePropertyValueUint32(ctx, out, 0u, JS_NewUint32(ctx, counts[0]), JS_PROP_C_W_E) < 0 ||
        JS_DefinePropertyValueUint32(ctx, out, 1u, JS_NewUint32(ctx, counts[1]), JS_PROP_C_W_E) < 0) {
        JS_FreeValue(ctx, out); return JS_EXCEPTION;
    }
    return out;
}

static JSValue op_text_decoder_init(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 4) return JS_ThrowTypeError(ctx, "textDecoderInit requires (label, fatal, ignoreBOM, state)");
    size_t lbl_len = 0u;
    const char *lbl = JS_ToCStringLen(ctx, &lbl_len, argv[0]);
    if (!lbl) return JS_EXCEPTION;
    int fatal = JS_ToBool(ctx, argv[1]);
    if (fatal < 0) {
        JS_FreeCString(ctx, lbl);
        return JS_EXCEPTION;
    }
    int ignore_bom = JS_ToBool(ctx, argv[2]);
    if (ignore_bom < 0) {
        JS_FreeCString(ctx, lbl);
        return JS_EXCEPTION;
    }
    uint8_t *state_ptr = NULL;
    size_t state_len = 0u;
    JSValue state_keep = JS_UNDEFINED;
    JSValue err = ops_extract_bytes(ctx, argv[3], 1, &state_ptr, &state_len, &state_keep);
    if (JS_IsException(err)) {
        JS_FreeCString(ctx, lbl);
        return JS_EXCEPTION;
    }
    if (state_len < 16u || !state_ptr) {
        JS_FreeValue(ctx, state_keep);
        JS_FreeCString(ctx, lbl);
        return JS_ThrowTypeError(ctx, "textDecoderInit requires 16-byte state buffer");
    }
    uint8_t name_buf[64];
    uint64_t name_len = 0u;
    int32_t rc = jam_web_text_decoder_init(
        ops_safe_cp((const uint8_t *)lbl, lbl_len), lbl_len,
        fatal ? 1u : 0u, ignore_bom ? 1u : 0u,
        state_ptr, state_len,
        name_buf, sizeof(name_buf),
        &name_len, 1u
    );
    JS_FreeValue(ctx, state_keep);
    JS_FreeCString(ctx, lbl);
    if (rc != 0 || name_len > sizeof(name_buf)) return JS_NULL;
    return JS_NewStringLen(ctx, (const char *)name_buf, (size_t)name_len);
}

static JSValue op_text_decode(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 3) return JS_ThrowTypeError(ctx, "textDecode requires (state, input, stream)");
    uint8_t *state_ptr = NULL;
    size_t state_len = 0u;
    JSValue state_keep = JS_UNDEFINED;
    JSValue err = ops_extract_bytes(ctx, argv[0], 1, &state_ptr, &state_len, &state_keep);
    if (JS_IsException(err)) return JS_EXCEPTION;
    if (state_len < 16u || !state_ptr) {
        JS_FreeValue(ctx, state_keep);
        return JS_ThrowTypeError(ctx, "textDecode requires 16-byte state buffer");
    }
    uint8_t *in_ptr = NULL;
    size_t in_len = 0u;
    JSValue in_keep = JS_UNDEFINED;
    err = ops_extract_bytes(ctx, argv[1], 0, &in_ptr, &in_len, &in_keep);
    if (JS_IsException(err)) {
        JS_FreeValue(ctx, state_keep);
        return JS_EXCEPTION;
    }
    int stream = JS_ToBool(ctx, argv[2]);
    if (stream < 0) {
        JS_FreeValue(ctx, in_keep);
        JS_FreeValue(ctx, state_keep);
        return JS_EXCEPTION;
    }
    uint8_t stack[WEB_OPS_STACK_CAP];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t olen = 0u;
    int32_t rc = jam_web_text_decode(
        state_ptr, state_len,
        ops_safe_cp(in_ptr, in_len), in_len,
        stream ? 1u : 0u,
        buf, cap, &olen, 1u
    );
    if (rc == -2 && olen > WEB_OPS_MAX_BYTES) {
        JS_FreeValue(ctx, in_keep);
        JS_FreeValue(ctx, state_keep);
        return JS_ThrowRangeError(ctx, "web op output exceeds maximum size");
    }
    if (rc == -2 && olen > cap) {
        buf = (uint8_t *)js_malloc(ctx, (size_t)olen);
        if (!buf) {
            JS_FreeValue(ctx, in_keep);
            JS_FreeValue(ctx, state_keep);
            return JS_ThrowOutOfMemory(ctx);
        }
        cap = (size_t)olen;
        rc = jam_web_text_decode(
            state_ptr, state_len,
            ops_safe_cp(in_ptr, in_len), in_len,
            stream ? 1u : 0u,
            buf, cap, &olen, 1u
        );
    }
    JS_FreeValue(ctx, in_keep);
    JS_FreeValue(ctx, state_keep);
    JSValue res = (rc == 0 && olen <= cap)
        ? JS_NewStringLen(ctx, (const char *)ops_safe_cp(buf, (size_t)olen), (size_t)olen)
        : JS_NULL;
    if (buf != stack) js_free(ctx, buf);
    return res;
}

static JSValue op_urlsp_serialize(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_NewStringLen(ctx, "", 0u);
    uint8_t *ptr = NULL;
    size_t len = 0u;
    JSValue keep = JS_UNDEFINED;
    JSValue err = ops_extract_bytes(ctx, argv[0], 0, &ptr, &len, &keep);
    if (JS_IsException(err)) return JS_EXCEPTION;
    uint8_t stack[WEB_OPS_STACK_CAP];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t olen = 0u;
    int32_t rc = jam_web_urlsp_serialize(ops_safe_cp(ptr, len), len, buf, cap, &olen, 1u);
    if (rc == -2 && olen > WEB_OPS_MAX_BYTES) {
        JS_FreeValue(ctx, keep);
        return JS_ThrowRangeError(ctx, "web op output exceeds maximum size");
    }
    if (rc == -2 && olen > cap) {
        buf = (uint8_t *)js_malloc(ctx, (size_t)olen);
        if (!buf) {
            JS_FreeValue(ctx, keep);
            return JS_ThrowOutOfMemory(ctx);
        }
        cap = (size_t)olen;
        rc = jam_web_urlsp_serialize(ops_safe_cp(ptr, len), len, buf, cap, &olen, 1u);
    }
    JS_FreeValue(ctx, keep);
    JSValue res = (rc == 0 && olen <= cap)
        ? JS_NewStringLen(ctx, (const char *)ops_safe_cp(buf, (size_t)olen), (size_t)olen)
        : JS_NULL;
    if (buf != stack) js_free(ctx, buf);
    return res;
}

static JSValue op_urlsp_get(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) return JS_NULL;
    size_t slen = 0u, klen = 0u; const char *scs = JS_ToCStringLen(ctx, &slen, argv[0]);
    if (!scs) return JS_EXCEPTION;
    const char *kcs = JS_ToCStringLen(ctx, &klen, argv[1]);
    if (!kcs) { JS_FreeCString(ctx, scs); return JS_EXCEPTION; }
    uint8_t stack[WEB_OPS_STACK_CAP], *buf = stack; size_t cap = sizeof(stack); uint64_t olen = 0u;
    const uint8_t *sp = ops_safe_cp((const uint8_t *)scs, slen), *kp = ops_safe_cp((const uint8_t *)kcs, klen);
    int32_t rc = jam_web_aot_urlsp_get(sp, slen, kp, klen, buf, cap, &olen, 1u);
    if (rc == -2 && olen > WEB_OPS_MAX_BYTES) { JS_FreeCString(ctx, kcs); JS_FreeCString(ctx, scs); return JS_ThrowRangeError(ctx, "web op output exceeds maximum size"); }
    if (rc == -2 && olen > cap) {
        buf = (uint8_t *)js_malloc(ctx, (size_t)olen);
        if (!buf) { JS_FreeCString(ctx, kcs); JS_FreeCString(ctx, scs); return JS_ThrowOutOfMemory(ctx); }
        cap = (size_t)olen;
        rc = jam_web_aot_urlsp_get(sp, slen, kp, klen, buf, cap, &olen, 1u);
    }
    JS_FreeCString(ctx, kcs); JS_FreeCString(ctx, scs);
    JSValue res = (rc == 1 && olen <= cap)
        ? JS_NewStringLen(ctx, (const char *)ops_safe_cp(buf, (size_t)olen), (size_t)olen)
        : (rc == 0 ? JS_NULL : JS_ThrowRangeError(ctx, "URLSearchParams.get failed"));
    if (buf != stack) js_free(ctx, buf);
    return res;
}

static JSValue op_urlsp_sort(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return ops_return_u8(ctx, NULL, 0u);
    return call_utf16_op(ctx, argv[0], jam_web_urlsp_sort, 0);
}

typedef int32_t (*web_dispatch_fn)(
    uint32_t op, const uint8_t *req, size_t req_len,
    uint8_t *out, size_t out_cap, uint64_t *out_len, size_t out_len_cap
);

static JSValue call_dispatch_op(JSContext *ctx, int argc, JSValueConst *argv, web_dispatch_fn fn) {
    if (argc < 2) return JS_ThrowTypeError(ctx, "dispatch requires (op, req)");
    uint32_t op = 0u;
    if (JS_ToUint32(ctx, &op, argv[0]) < 0) return JS_EXCEPTION;
    uint8_t *ptr = NULL;
    size_t len = 0u;
    JSValue keep = JS_UNDEFINED;
    JSValue err = ops_extract_bytes(ctx, argv[1], 0, &ptr, &len, &keep);
    if (JS_IsException(err)) return JS_EXCEPTION;
    uint8_t stack[WEB_OPS_STACK_CAP];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    /* Pre-size RSA keygen (op 30) output buffer from mod_bits so large keys (>= 6144-bit)
     * fit on the first call and never trigger a non-idempotent second key generation. */
    if (fn == jam_rt_crypto_dispatch && op == 30u && len >= 4u) {
        uint32_t mod_bits = ((uint32_t)ptr[0]) | ((uint32_t)ptr[1] << 8)
                          | ((uint32_t)ptr[2] << 16) | ((uint32_t)ptr[3] << 24);
        if (mod_bits >= 256u && mod_bits <= 16384u) {
            size_t want = ((size_t)(mod_bits + 7u) / 8u) * 7u + 1024u;
            if (want > cap && want <= WEB_OPS_MAX_BYTES) {
                buf = (uint8_t *)js_malloc(ctx, want);
                if (!buf) {
                    JS_FreeValue(ctx, keep);
                    return JS_ThrowOutOfMemory(ctx);
                }
                cap = want;
            }
        }
    }
    uint64_t olen = 0u;
    int32_t rc = fn(op, ops_safe_cp(ptr, len), len, buf, cap, &olen, 1u);
    if (rc == -2 && olen > WEB_OPS_MAX_BYTES) {
        if (buf != stack) js_free(ctx, buf);
        JS_FreeValue(ctx, keep);
        return JS_NewInt32(ctx, -7);
    }
    if (rc == -2 && olen > cap) {
        uint8_t *bigger = (uint8_t *)js_malloc(ctx, (size_t)olen);
        if (!bigger) {
            if (buf != stack) js_free(ctx, buf);
            JS_FreeValue(ctx, keep);
            return JS_ThrowOutOfMemory(ctx);
        }
        if (buf != stack) js_free(ctx, buf);
        buf = bigger;
        cap = (size_t)olen;
        rc = fn(op, ops_safe_cp(ptr, len), len, buf, cap, &olen, 1u);
    }
    JS_FreeValue(ctx, keep);
    JSValue res = (rc == 0 && olen <= cap) ? ops_return_u8(ctx, buf, (size_t)olen) : JS_NewInt32(ctx, rc);
    if (buf != stack) js_free(ctx, buf);
    return res;
}

static JSValue op_crypto_dispatch(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    return call_dispatch_op(ctx, argc, argv, jam_rt_crypto_dispatch);
}

static JSValue op_compress_dispatch(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    return call_dispatch_op(ctx, argc, argv, jam_web_compress_dispatch);
}

static JSValue op_tz_dispatch(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    return call_dispatch_op(ctx, argc, argv, jam_web_tz_dispatch);
}

static JSValue op_temporal_dispatch(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    return call_dispatch_op(ctx, argc, argv, jam_web_temporal_dispatch);
}

static JSValue op_intl_dispatch(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    return call_dispatch_op(ctx, argc, argv, jam_web_intl_dispatch);
}

/* req wire format: [state_len:u32 LE][state_bytes][chunk_bytes]. */
static JSValue op_sse_dispatch(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) return JS_ThrowTypeError(ctx, "sseDispatch requires (op, req)");
    uint32_t op = 0u;
    if (JS_ToUint32(ctx, &op, argv[0]) < 0) return JS_EXCEPTION;
    uint8_t *ptr = NULL;
    size_t len = 0u;
    JSValue keep = JS_UNDEFINED;
    JSValue err = ops_extract_bytes(ctx, argv[1], 0, &ptr, &len, &keep);
    if (JS_IsException(err)) return JS_EXCEPTION;
    if (len < 4u || !ptr) {
        JS_FreeValue(ctx, keep);
        return JS_NewInt32(ctx, -3);
    }
    uint32_t st_len = ((uint32_t)ptr[0]) | ((uint32_t)ptr[1] << 8)
                    | ((uint32_t)ptr[2] << 16) | ((uint32_t)ptr[3] << 24);
    if ((size_t)st_len > len - 4u) {
        JS_FreeValue(ctx, keep);
        return JS_NewInt32(ctx, -3);
    }
    const uint8_t *st_ptr = ops_safe_cp(ptr + 4u, (size_t)st_len);
    size_t ch_len = (len - 4u) - (size_t)st_len;
    const uint8_t *ch_ptr = ops_safe_cp(ptr + 4u + (size_t)st_len, ch_len);
    uint8_t stack[WEB_OPS_STACK_CAP];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t olen = 0u;
    int32_t rc = jam_web_sse_dispatch(op, st_ptr, (size_t)st_len, ch_ptr, ch_len, buf, cap, &olen, 1u);
    if (rc == -2 && olen > WEB_OPS_MAX_BYTES) {
        JS_FreeValue(ctx, keep);
        return JS_NewInt32(ctx, -7);
    }
    if (rc == -2 && olen > cap) {
        uint8_t *bigger = (uint8_t *)js_malloc(ctx, (size_t)olen);
        if (!bigger) {
            JS_FreeValue(ctx, keep);
            return JS_ThrowOutOfMemory(ctx);
        }
        buf = bigger;
        cap = (size_t)olen;
        rc = jam_web_sse_dispatch(op, st_ptr, (size_t)st_len, ch_ptr, ch_len, buf, cap, &olen, 1u);
    }
    JS_FreeValue(ctx, keep);
    JSValue res = (rc == 0 && olen <= cap) ? ops_return_u8(ctx, buf, (size_t)olen) : JS_NewInt32(ctx, rc);
    if (buf != stack) js_free(ctx, buf);
    return res;
}

static uint32_t rd_u32_le_buf(const uint8_t *p) {
    return (uint32_t)p[0]
        | ((uint32_t)p[1] << 8)
        | ((uint32_t)p[2] << 16)
        | ((uint32_t)p[3] << 24);
}

static int eval_global_bytecode_slice(
    JSContext *ctx,
    const uint8_t *bc,
    size_t bc_len,
    JSValueConst ops
) {
    JSValue obj = JS_ReadObject(ctx, bc, bc_len, JS_READ_OBJ_BYTECODE);
    if (JS_IsException(obj) || JS_IsUndefined(obj)) {
        return -1;
    }
    JSValue factory = JS_EvalFunction(ctx, obj);
    if (JS_IsException(factory) || !JS_IsFunction(ctx, factory)) {
        JS_FreeValue(ctx, factory);
        return -1;
    }
    JSValueConst arg = ops;
    JSValue res = JS_Call(ctx, factory, JS_UNDEFINED, 1, &arg);
    JS_FreeValue(ctx, factory);
    if (JS_IsException(res)) {
        return -1;
    }
    JS_FreeValue(ctx, res);
    return 0;
}

static int eval_all_global_bytecodes(JSContext *ctx, JSValueConst ops) {
    uint32_t expected_count = jam_web_global_count();
    uint64_t total_u64 = jam_web_globals_uncompressed_size();
    if (total_u64 < 4u || total_u64 > WEB_OPS_MAX_BYTES) {
        return -1;
    }
    size_t total = (size_t)total_u64;
    uint8_t *buf = (uint8_t *)js_malloc(ctx, total);
    if (!buf) {
        return -1;
    }
    int status = -1;
    uint64_t olen = 0u;
    int32_t rc = jam_web_globals_bundle(buf, total, &olen, 1u);
    if (rc != 0 || olen != total_u64) {
        goto cleanup;
    }
    uint32_t count = rd_u32_le_buf(buf);
    if (count != expected_count) {
        goto cleanup;
    }
    if ((size_t)count > (total - 4u) / 4u) {
        goto cleanup;
    }
    size_t header_end = 4u + (size_t)count * 4u;
    size_t offset = header_end;
    for (uint32_t i = 0u; i < count; i++) {
        uint32_t blen = rd_u32_le_buf(buf + 4u + (size_t)i * 4u);
        if (blen == 0u || (size_t)blen > total - offset) {
            goto cleanup;
        }
        if (eval_global_bytecode_slice(ctx, buf + offset, (size_t)blen, ops) != 0) {
            goto cleanup;
        }
        offset += (size_t)blen;
    }
    if (offset != total) {
        goto cleanup;
    }
    status = 0;

cleanup:
    js_free(ctx, buf);
    return status;
}

static JSValue op_is_ctx(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    return JS_NewBool(ctx, argc >= 1 && jam_qjs_is_active_ctx(ctx, argv[0]));
}

static JSValue op_set_inbound_dispatch(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc >= 1 && JS_IsFunction(ctx, argv[0])) {
        jam_qjs_set_inbound_dispatch(ctx, argv[0], (argc >= 2 && JS_IsFunction(ctx, argv[1])) ? argv[1] : JS_UNDEFINED, argc >= 3 ? argv[2] : JS_UNDEFINED);
    }
    return JS_UNDEFINED;
}

static JSValue op_set_fetch_deliver(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) return JS_NewInt32(ctx, 0);
    return JS_NewInt32(ctx, jam_qjs_set_fetch_deliver(ctx, argv[0]) == 0 ? 1 : 0);
}

/* payload follows OP_FETCH_START wire format from host_ipc.blood (bytes [0..4] patched with assigned subfetch_id). */
static JSValue op_fetch_start(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_NewUint32(ctx, 0u);
    uint8_t *ptr = NULL;
    size_t len = 0u;
    JSValue keep = JS_UNDEFINED;
    if (JS_IsException(ops_extract_bytes(ctx, argv[0], 0, &ptr, &len, &keep))) return JS_EXCEPTION;
    uint32_t timeout_ms = 0u;
    if (argc >= 2 && !JS_IsUndefined(argv[1]) && JS_ToUint32(ctx, &timeout_ms, argv[1]) < 0) {
        JS_FreeValue(ctx, keep);
        return JS_EXCEPTION;
    }
    uint32_t id = jam_qjs_push_fetch_cmd(ctx, (uint16_t)JAM_SCHED_EV_FETCH_START, 0u, timeout_ms, ops_safe_cp(ptr, len), len);
    JS_FreeValue(ctx, keep);
    return JS_NewUint32(ctx, id);
}

static JSValue op_fetch_req_body(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) return JS_NewInt32(ctx, 0);
    uint32_t sf_id = 0u, flags = 0u;
    if (JS_ToUint32(ctx, &sf_id, argv[0]) < 0 || JS_ToUint32(ctx, &flags, argv[1]) < 0) return JS_EXCEPTION;
    if ((flags & ~0x3u) != 0u) return JS_NewInt32(ctx, 0);
    uint8_t *ptr = NULL;
    size_t len = 0u;
    JSValue keep = JS_UNDEFINED;
    if (argc >= 3 && !JS_IsNull(argv[2]) && !JS_IsUndefined(argv[2])) {
        if (JS_IsException(ops_extract_bytes(ctx, argv[2], 0, &ptr, &len, &keep))) return JS_EXCEPTION;
    }
    uint32_t ok = jam_qjs_push_fetch_cmd(ctx, (uint16_t)JAM_SCHED_EV_FETCH_REQ_BODY, sf_id, flags, ptr, len);
    JS_FreeValue(ctx, keep);
    return JS_NewInt32(ctx, ok != 0u ? 1 : 0);
}

static JSValue op_fetch_pull_credit(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) return JS_NewInt32(ctx, 0);
    uint32_t sf_id = 0u, delta = 0u;
    if (JS_ToUint32(ctx, &sf_id, argv[0]) < 0 || JS_ToUint32(ctx, &delta, argv[1]) < 0) return JS_EXCEPTION;
    if (sf_id == 0u || delta == 0u || delta > 67108864u) return JS_NewInt32(ctx, 0);
    uint32_t ok = jam_qjs_push_fetch_cmd(ctx, (uint16_t)JAM_SCHED_EV_FETCH_WINDOW, sf_id, delta, NULL, 0u);
    return JS_NewInt32(ctx, ok != 0u ? 1 : 0);
}

static JSValue op_fetch_abort(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_NewInt32(ctx, 0);
    uint32_t sf_id = 0u, reason = 0u;
    if (JS_ToUint32(ctx, &sf_id, argv[0]) < 0) return JS_EXCEPTION;
    if (argc >= 2 && !JS_IsUndefined(argv[1]) && JS_ToUint32(ctx, &reason, argv[1]) < 0) return JS_EXCEPTION;
    if (sf_id == 0u) return JS_NewInt32(ctx, 0);
    uint32_t ok = jam_qjs_push_fetch_cmd(ctx, (uint16_t)JAM_SCHED_EV_FETCH_ABORT, sf_id, reason, NULL, 0u);
    return JS_NewInt32(ctx, ok != 0u ? 1 : 0);
}

static JSValue op_set_ws_deliver(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) return JS_NewInt32(ctx, 0);
    return JS_NewInt32(ctx, jam_qjs_set_ws_deliver(ctx, argv[0]) == 0 ? 1 : 0);
}

static JSValue op_ws_open(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_NewUint32(ctx, 0u);
    uint8_t *ptr = NULL;
    size_t len = 0u;
    JSValue keep = JS_UNDEFINED;
    if (JS_IsException(ops_extract_bytes(ctx, argv[0], 0, &ptr, &len, &keep))) return JS_EXCEPTION;
    uint32_t id = jam_qjs_push_ws_cmd(ctx, (uint16_t)JAM_SCHED_EV_WS_OPEN, 0u, 0u, ops_safe_cp(ptr, len), len);
    JS_FreeValue(ctx, keep);
    return JS_NewUint32(ctx, id);
}

static JSValue op_ws_send(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 3) return JS_NewInt32(ctx, 0);
    uint32_t ws_id = 0u, flags = 0u;
    if (JS_ToUint32(ctx, &ws_id, argv[0]) < 0 || JS_ToUint32(ctx, &flags, argv[1]) < 0) return JS_EXCEPTION;
    if (ws_id == 0u || (flags & ~0xFFu) != 0u || (flags != 1u && flags != 2u)) return JS_NewInt32(ctx, 0);
    uint8_t *ptr = NULL;
    size_t len = 0u;
    JSValue keep = JS_UNDEFINED;
    if (!JS_IsNull(argv[2]) && !JS_IsUndefined(argv[2])) {
        if (JS_IsException(ops_extract_bytes(ctx, argv[2], 0, &ptr, &len, &keep))) return JS_EXCEPTION;
    }
    uint32_t ok = jam_qjs_push_ws_cmd(ctx, (uint16_t)JAM_SCHED_EV_WS_SEND, ws_id, flags, ops_safe_cp(ptr, len), len);
    JS_FreeValue(ctx, keep);
    return JS_NewInt32(ctx, ok != 0u ? 1 : 0);
}

static JSValue op_ws_close(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_NewInt32(ctx, 0);
    uint32_t ws_id = 0u, code = 0u;
    if (JS_ToUint32(ctx, &ws_id, argv[0]) < 0) return JS_EXCEPTION;
    if (argc >= 2 && !JS_IsUndefined(argv[1]) && JS_ToUint32(ctx, &code, argv[1]) < 0) return JS_EXCEPTION;
    if (ws_id == 0u || code > 65535u) return JS_NewInt32(ctx, 0);
    uint8_t *ptr = NULL;
    size_t len = 0u;
    JSValue keep = JS_UNDEFINED;
    if (argc >= 3 && !JS_IsNull(argv[2]) && !JS_IsUndefined(argv[2])) {
        if (JS_IsException(ops_extract_bytes(ctx, argv[2], 0, &ptr, &len, &keep))) return JS_EXCEPTION;
    }
    if (len > 123u || (code == 0u && len > 0u)) {
        JS_FreeValue(ctx, keep);
        return JS_NewInt32(ctx, 0);
    }
    uint32_t aux = (code != 0u) ? ((1u << 16) | (code & 0xFFFFu)) : 0u;
    uint32_t ok = jam_qjs_push_ws_cmd(ctx, (uint16_t)JAM_SCHED_EV_WS_CLOSE, ws_id, aux, ops_safe_cp(ptr, len), len);
    JS_FreeValue(ctx, keep);
    return JS_NewInt32(ctx, ok != 0u ? 1 : 0);
}

static JSValue op_ws_pull_credit(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) return JS_NewInt32(ctx, 0);
    uint32_t ws_id = 0u, delta = 0u;
    if (JS_ToUint32(ctx, &ws_id, argv[0]) < 0 || JS_ToUint32(ctx, &delta, argv[1]) < 0) return JS_EXCEPTION;
    if (ws_id == 0u || delta == 0u || delta > 67108864u) return JS_NewInt32(ctx, 0);
    uint32_t ok = jam_qjs_push_ws_cmd(ctx, (uint16_t)JAM_SCHED_EV_WS_WINDOW, ws_id, delta, NULL, 0u);
    return JS_NewInt32(ctx, ok != 0u ? 1 : 0);
}

static JSValue op_set_cache_deliver(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) return JS_NewInt32(ctx, 0);
    return JS_NewInt32(ctx, jam_qjs_set_cache_deliver(ctx, argv[0]) == 0 ? 1 : 0);
}

static JSValue op_cache_op(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) return JS_NewUint32(ctx, 0u);
    uint32_t op = 0u;
    if (JS_ToUint32(ctx, &op, argv[0]) < 0) return JS_EXCEPTION;
    if (op < 1u || op > 9u) return JS_NewUint32(ctx, 0u);
    uint8_t *ptr = NULL;
    size_t len = 0u;
    JSValue keep = JS_UNDEFINED;
    if (JS_IsException(ops_extract_bytes(ctx, argv[1], 0, &ptr, &len, &keep))) return JS_EXCEPTION;
    uint32_t id = jam_qjs_push_cache_cmd(ctx, op, ops_safe_cp(ptr, len), len);
    JS_FreeValue(ctx, keep);
    return JS_NewUint32(ctx, id);
}

static JSValue op_is_promise(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    return JS_NewBool(ctx, argc >= 1 && JS_IsPromise(argv[0]));
}

static JSValue op_wait_until_track(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 2) return JS_NewInt32(ctx, 0);
    int is_reg = JS_ToBool(ctx, argv[0]);
    if (is_reg < 0) return JS_EXCEPTION;
    uint32_t token = 0u;
    if (JS_ToUint32(ctx, &token, argv[1]) < 0) return JS_EXCEPTION;
    return JS_NewInt32(ctx, jam_qjs_push_wait_until(ctx, is_reg > 0, token) == 0 ? 1 : 0);
}

static const JSCFunctionListEntry kOpsFuncs[] = {
    JS_CFUNC_DEF("setInboundDispatch", 2, op_set_inbound_dispatch),
    JS_CFUNC_DEF("isCtx", 1, op_is_ctx),
    JS_CFUNC_DEF("setFetchDeliver", 1, op_set_fetch_deliver),
    JS_CFUNC_DEF("fetchStart", 2, op_fetch_start),
    JS_CFUNC_DEF("fetchReqBody", 3, op_fetch_req_body),
    JS_CFUNC_DEF("fetchPullCredit", 2, op_fetch_pull_credit),
    JS_CFUNC_DEF("fetchAbort", 2, op_fetch_abort),
    JS_CFUNC_DEF("setWsDeliver", 1, op_set_ws_deliver),
    JS_CFUNC_DEF("wsOpen", 1, op_ws_open),
    JS_CFUNC_DEF("wsSend", 3, op_ws_send),
    JS_CFUNC_DEF("wsClose", 3, op_ws_close),
    JS_CFUNC_DEF("wsPullCredit", 2, op_ws_pull_credit),
    JS_CFUNC_DEF("setCacheDeliver", 1, op_set_cache_deliver),
    JS_CFUNC_DEF("cacheOp", 2, op_cache_op),
    JS_CFUNC_DEF("waitUntilTrack", 2, op_wait_until_track),
    JS_CFUNC_DEF("clockWallMs", 0, op_clock_wall_ms),
    JS_CFUNC_DEF("clockMonoNs", 0, op_clock_mono_ns),
    JS_CFUNC_DEF("clockEpoch", 0, op_clock_epoch),
    JS_CFUNC_DEF("clockOriginWallMs", 0, op_clock_origin_wall_ms),
    JS_CFUNC_DEF("clockOriginMonoNs", 0, op_clock_origin_mono_ns),
    JS_CFUNC_DEF("randomUuid", 0, op_random_uuid),
    JS_CFUNC_DEF("fillRandom", 1, op_fill_random),
    JS_CFUNC_DEF("setTimer", 3, op_set_timer),
    JS_CFUNC_DEF("clearTimer", 1, op_clear_timer),
    JS_CFUNC_DEF("queueMicrotask", 1, op_queue_microtask),
    JS_CFUNC_DEF("queueTask", 1, op_queue_task),
    JS_CFUNC_DEF("setPromiseRejectionHook", 1, op_set_promise_rejection_hook),
    JS_CFUNC_DEF("setMicrotaskCheckpointHook", 1, op_set_microtask_checkpoint_hook),
    JS_CFUNC_DEF("setErrorReportHook", 1, op_set_error_report_hook),
    JS_CFUNC_DEF("isPromise", 1, op_is_promise),
    JS_CFUNC_DEF("pushLog", 2, op_push_log),
    JS_CFUNC_DEF("domExceptionCode", 1, op_dom_exception_code),
    JS_CFUNC_DEF("urlParse", 3, op_url_parse),
    JS_CFUNC_DEF("utf8DecodeSlice", 3, op_utf8_decode_slice),
    JS_CFUNC_DEF("urlCanParse", 3, op_url_can_parse),
    JS_CFUNC_DEF("urlSet", 3, op_url_set),
    JS_CFUNC_DEF("urlspParse", 1, op_urlsp_parse),
    JS_CFUNC_DEF("urlspGet", 2, op_urlsp_get),
    JS_CFUNC_DEF("urlspSerialize", 1, op_urlsp_serialize),
    JS_CFUNC_DEF("urlspSort", 1, op_urlsp_sort),
    JS_CFUNC_DEF("btoaUtf16", 1, op_btoa_utf16),
    JS_CFUNC_DEF("atobUtf16", 1, op_atob_utf16),
    JS_CFUNC_DEF("textEncodeUtf16", 1, op_text_encode_utf16),
    JS_CFUNC_DEF("textEncodeIntoUtf16", 2, op_text_encode_into_utf16),
    JS_CFUNC_DEF("textDecoderInit", 4, op_text_decoder_init),
    JS_CFUNC_DEF("textDecode", 3, op_text_decode),
    JS_CFUNC_DEF("cryptoDispatch", 2, op_crypto_dispatch),
    JS_CFUNC_DEF("compressDispatch", 2, op_compress_dispatch),
    JS_CFUNC_DEF("sseDispatch", 2, op_sse_dispatch),
    JS_CFUNC_DEF("tzDispatch", 2, op_tz_dispatch),
    JS_CFUNC_DEF("temporalDispatch", 2, op_temporal_dispatch),
    JS_CFUNC_DEF("intlDispatch", 2, op_intl_dispatch),
};

JSValue jam_web_ops_new_object(JSContext *ctx) {
    JSValue ops = JS_NewObjectProto(ctx, JS_NULL);
    if (JS_IsException(ops)) {
        return JS_EXCEPTION;
    }
    if (JS_SetPropertyFunctionList(ctx, ops, kOpsFuncs, (int)(sizeof(kOpsFuncs) / sizeof(kOpsFuncs[0]))) < 0) {
        JS_FreeValue(ctx, ops);
        return JS_EXCEPTION;
    }
    return ops;
}

int jam_qjs_install_web_globals(JSContext *ctx) {
    JSValue ops = jam_web_ops_new_object(ctx);
    if (JS_IsException(ops)) {
        drain_pending_exc(ctx);
        return -1;
    }

    JSValue g_obj = JS_GetGlobalObject(ctx);
    JSValue math_obj = JS_GetPropertyStr(ctx, g_obj, "Math");
    JS_FreeValue(ctx, g_obj);
    if (!JS_IsObject(math_obj)) {
        drain_pending_exc(ctx);
        JS_FreeValue(ctx, math_obj);
        JS_FreeValue(ctx, ops);
        return -1;
    }
    JSValue rfn = JS_NewCFunction(ctx, op_math_random, "random", 0);
    if (JS_IsException(rfn) ||
        JS_DefinePropertyValueStr(
            ctx, math_obj, "random", rfn, JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE
        ) < 0) {
        drain_pending_exc(ctx);
        JS_FreeValue(ctx, math_obj);
        JS_FreeValue(ctx, ops);
        return -1;
    }
    JS_FreeValue(ctx, math_obj);

    if (eval_all_global_bytecodes(ctx, ops) != 0) {
        drain_pending_exc(ctx);
        JS_FreeValue(ctx, ops);
        return -1;
    }
    JS_FreeValue(ctx, ops);
    return 0;
}
