#include "web_qjs.h"
#include "qjs_adapter.h"
#include "web_bridge.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

/* Decode QuickJS CESU-8 string into exact UTF-16LE bytes (preserving lone surrogates). */
static uint8_t *qjs_val_to_utf16le(JSContext *ctx, JSValueConst val, size_t *out_bytes) {
    size_t slen = 0;
    const char *s = JS_ToCStringLen2(ctx, &slen, val, 1 /* cesu8=true */);
    if (!s) return NULL;
    if (slen > (SIZE_MAX - 2u) / 2u) {
        JS_FreeCString(ctx, s);
        JS_ThrowRangeError(ctx, "String too large");
        return NULL;
    }
    uint8_t *buf = (uint8_t *)malloc(slen * 2u + 2u);
    if (!buf) {
        JS_FreeCString(ctx, s);
        JS_ThrowOutOfMemory(ctx);
        return NULL;
    }
    size_t pos = 0, i = 0;
    const uint8_t *p = (const uint8_t *)s;
    while (i < slen) {
        uint32_t cp = 0xFFFDu;
        uint8_t b0 = p[i];
        if (b0 < 0x80u) {
            cp = b0; i += 1;
        } else if ((b0 & 0xE0u) == 0xC0u && i + 1 < slen) {
            cp = ((uint32_t)(b0 & 0x1Fu) << 6) | (uint32_t)(p[i + 1] & 0x3Fu); i += 2;
        } else if ((b0 & 0xF0u) == 0xE0u && i + 2 < slen) {
            cp = ((uint32_t)(b0 & 0x0Fu) << 12) | ((uint32_t)(p[i + 1] & 0x3Fu) << 6) | (uint32_t)(p[i + 2] & 0x3Fu); i += 3;
        } else if ((b0 & 0xF8u) == 0xF0u && i + 3 < slen) {
            cp = ((uint32_t)(b0 & 0x07u) << 18) | ((uint32_t)(p[i + 1] & 0x3Fu) << 12) | ((uint32_t)(p[i + 2] & 0x3Fu) << 6) | (uint32_t)(p[i + 3] & 0x3Fu); i += 4;
        } else {
            i += 1;
        }
        if (cp <= 0xFFFFu) {
            buf[pos++] = (uint8_t)(cp & 0xFFu);
            buf[pos++] = (uint8_t)((cp >> 8) & 0xFFu);
        } else {
            uint32_t rem = cp - 0x10000u;
            uint16_t hi = (uint16_t)(0xD800u + (rem >> 10));
            uint16_t lo = (uint16_t)(0xDC00u + (rem & 0x3FFu));
            buf[pos++] = (uint8_t)(hi & 0xFFu); buf[pos++] = (uint8_t)((hi >> 8) & 0xFFu);
            buf[pos++] = (uint8_t)(lo & 0xFFu); buf[pos++] = (uint8_t)((lo >> 8) & 0xFFu);
        }
    }
    JS_FreeCString(ctx, s);
    *out_bytes = pos;
    return buf;
}

static JSValue qjs_new_uint8array_copy(JSContext *ctx, const uint8_t *data, size_t len) {
    return JS_NewUint8ArrayCopy(ctx, data ? data : (const uint8_t *)"", len);
}

/* Extract raw slice from a TypedArray. Returns 1 on valid slice, 0 on detached, -1 on exception. */
static int qjs_extract_typed_array(JSContext *ctx, JSValueConst val, const uint8_t **out_ptr, size_t *out_len) {
    size_t boff = 0, blen = 0, bpe = 0;
    JSValue ab = JS_GetTypedArrayBuffer(ctx, val, &boff, &blen, &bpe);
    if (JS_IsException(ab)) return -1;
    size_t ab_sz = 0;
    uint8_t *ab_ptr = JS_GetArrayBuffer(ctx, &ab_sz, ab);
    JS_FreeValue(ctx, ab);
    if (!ab_ptr) {
        if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
        *out_ptr = NULL; *out_len = 0;
        return 0;
    }
    if (boff > ab_sz || blen > ab_sz - boff) {
        JS_ThrowRangeError(ctx, "TypedArray bounds out of range");
        return -1;
    }
    *out_ptr = ab_ptr + boff;
    *out_len = blen;
    return 1;
}

static void *qjs_js_ab_realloc(JSRuntime *rt, void *opaque, void *ptr, size_t size) {
    (void)opaque;
    if (size == 0) {
        js_free_rt(rt, ptr);
        return NULL;
    }
    return js_realloc_rt(rt, ptr, size);
}

/* Native C bridge: webCall(op, inputBufferSource) -> { rc, data: Uint8Array | null }
 * Uses a 1 KiB stack fast-path (zero malloc) and exact-sized js_malloc zero-copy ownership
 * transfer for larger payloads (enforced against QuickJS per-worker memory limits). */
static JSValue qjs_web_call_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *func_data) {
    (void)this_val; (void)magic; (void)func_data;
    if (argc < 1) return JS_ThrowTypeError(ctx, "__jamWebCall requires op");
    uint32_t op = 0;
    if (JS_ToUint32(ctx, &op, argv[0]) != 0) return JS_EXCEPTION;
    const uint8_t *in_ptr = NULL;
    size_t in_len = 0;
    if (argc >= 2 && !JS_IsUndefined(argv[1]) && !JS_IsNull(argv[1])) {
        int ta_rc = qjs_extract_typed_array(ctx, argv[1], &in_ptr, &in_len);
        if (ta_rc == 0) return JS_ThrowTypeError(ctx, "Detached buffer");
        if (ta_rc < 0) {
            JS_FreeValue(ctx, JS_GetException(ctx));
            size_t ab_sz = 0;
            uint8_t *ab_ptr = JS_GetArrayBuffer(ctx, &ab_sz, argv[1]);
            if (!ab_ptr) {
                if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
                return JS_ThrowTypeError(ctx, "Expected BufferSource");
            }
            in_ptr = ab_ptr;
            in_len = ab_sz;
        }
    }

    uint32_t sid = jam_qjs_get_active_stream_id(ctx);
    uint8_t stack_buf[1024];
    size_t out_len = 0;
    int32_t rc = jam_web_call(sid, op, in_ptr, in_len, stack_buf, sizeof(stack_buf), &out_len);
    JSValue data_val = JS_NULL;
    if (rc == JAM_WEB_OK) {
        data_val = qjs_new_uint8array_copy(ctx, stack_buf, out_len);
        if (JS_IsException(data_val)) return JS_EXCEPTION;
    } else if (rc == JAM_WEB_ERR_BUF_TOO_SMALL && out_len > 0 && out_len <= 32u * 1024u * 1024u) {
        uint8_t *buf = (uint8_t *)js_malloc(ctx, out_len);
        if (!buf) return JS_ThrowOutOfMemory(ctx);
        size_t written = 0;
        rc = jam_web_call(sid, op, in_ptr, in_len, buf, out_len, &written);
        if (rc == JAM_WEB_OK) {
            JSValue ab = JS_NewArrayBuffer(ctx, buf, written, 0, qjs_js_ab_realloc, NULL, false);
            if (JS_IsException(ab)) {
                js_free(ctx, buf);
                return JS_EXCEPTION;
            }
            data_val = JS_NewTypedArray(ctx, 1, &ab, JS_TYPED_ARRAY_UINT8);
            JS_FreeValue(ctx, ab);
            if (JS_IsException(data_val)) return JS_EXCEPTION;
        } else {
            js_free(ctx, buf);
        }
    }

    JSValue ret = JS_NewObjectProto(ctx, JS_NULL);
    if (JS_IsException(ret)) { JS_FreeValue(ctx, data_val); return JS_EXCEPTION; }
    if (JS_SetPropertyStr(ctx, ret, "rc", JS_NewInt32(ctx, rc)) < 0) {
        JS_FreeValue(ctx, data_val); JS_FreeValue(ctx, ret); return JS_EXCEPTION;
    }
    if (JS_SetPropertyStr(ctx, ret, "data", data_val) < 0) { JS_FreeValue(ctx, ret); return JS_EXCEPTION; }
    return ret;
}

/* Native C helper: strToUtf16(str) -> Uint8Array (exact UTF-16LE bytes, preserving lone surrogates) */
static JSValue qjs_str_to_utf16_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *func_data) {
    (void)this_val; (void)magic; (void)func_data;
    if (argc < 1) return qjs_new_uint8array_copy(ctx, NULL, 0);
    size_t nbytes = 0;
    uint8_t *buf = qjs_val_to_utf16le(ctx, argv[0], &nbytes);
    if (!buf) return JS_EXCEPTION;
    JSValue arr = qjs_new_uint8array_copy(ctx, buf, nbytes);
    free(buf);
    return arr;
}

/* Native C helper: strToUtf8(str) -> Uint8Array (WebIDL USVString UTF-8; lone surrogates -> U+FFFD) */
static JSValue qjs_str_to_utf8_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *func_data) {
    (void)this_val; (void)magic; (void)func_data;
    if (argc < 1) return qjs_new_uint8array_copy(ctx, NULL, 0);
    size_t slen = 0;
    const char *s = JS_ToCStringLen2(ctx, &slen, argv[0], 0 /* cesu8=false -> WTF-8 */);
    if (!s) return JS_EXCEPTION;
    const uint8_t *p = (const uint8_t *)s;
    if (slen < 3u || memchr(p, 0xED, slen) == NULL) {
        JSValue arr = qjs_new_uint8array_copy(ctx, p, slen);
        JS_FreeCString(ctx, s);
        return arr;
    }
    uint8_t *tmp = (uint8_t *)malloc(slen);
    if (!tmp) {
        JS_FreeCString(ctx, s);
        return JS_ThrowOutOfMemory(ctx);
    }
    memcpy(tmp, p, slen);
    JS_FreeCString(ctx, s);
    for (size_t i = 0; i <= slen - 3u; i++) {
        if (tmp[i] == 0xEDu && (tmp[i + 1u] & 0xE0u) == 0xA0u) {
            tmp[i] = 0xEFu; tmp[i + 1u] = 0xBFu; tmp[i + 2u] = 0xBDu;
            i += 2u;
        }
    }
    JSValue arr = qjs_new_uint8array_copy(ctx, tmp, slen);
    free(tmp);
    return arr;
}

/* Native C helper: utf8ToStr(Uint8Array) -> string */
static JSValue qjs_utf8_to_str_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *func_data) {
    (void)this_val; (void)magic; (void)func_data;
    if (argc < 1) return JS_NewStringLen(ctx, "", 0);
    const uint8_t *src = NULL;
    size_t blen = 0;
    int rc = qjs_extract_typed_array(ctx, argv[0], &src, &blen);
    if (rc < 0) return JS_EXCEPTION;
    return (rc == 0 || blen == 0) ? JS_NewStringLen(ctx, "", 0) : JS_NewStringLen(ctx, (const char *)src, blen);
}

/* Native C helper: latin1ToStr(Uint8Array) -> string (each byte 0..255 -> U+0000..U+00FF) */
static JSValue qjs_latin1_to_str_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *func_data) {
    (void)this_val; (void)magic; (void)func_data;
    if (argc < 1) return JS_NewStringLen(ctx, "", 0);
    const uint8_t *src = NULL;
    size_t blen = 0;
    int rc = qjs_extract_typed_array(ctx, argv[0], &src, &blen);
    if (rc < 0) return JS_EXCEPTION;
    if (rc == 0 || blen == 0) return JS_NewStringLen(ctx, "", 0);
    if (blen > (SIZE_MAX - 1u) / 2u) return JS_ThrowRangeError(ctx, "Buffer too large");
    uint8_t *utf8 = (uint8_t *)malloc(blen * 2u + 1u);
    if (!utf8) return JS_ThrowOutOfMemory(ctx);
    size_t out = 0;
    for (size_t i = 0; i < blen; i++) {
        uint8_t b = src[i];
        if (b < 0x80u) {
            utf8[out++] = b;
        } else {
            utf8[out++] = (uint8_t)(0xC0u | (b >> 6));
            utf8[out++] = (uint8_t)(0x80u | (b & 0x3Fu));
        }
    }
    JSValue s = JS_NewStringLen(ctx, (const char *)utf8, out);
    free(utf8);
    return s;
}

/* Native C helper: bufSrcFast(val) -> Uint8Array (fast copy for TypedArray/ArrayBuffer/SharedArrayBuffer) */
static JSValue qjs_buffer_source_bytes_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *func_data) {
    (void)this_val; (void)magic; (void)func_data;
    if (argc < 1 || JS_IsUndefined(argv[0])) return qjs_new_uint8array_copy(ctx, NULL, 0);
    const uint8_t *src = NULL;
    size_t blen = 0;
    int rc = qjs_extract_typed_array(ctx, argv[0], &src, &blen);
    if (rc > 0) return qjs_new_uint8array_copy(ctx, src, blen);
    if (rc == 0) return qjs_new_uint8array_copy(ctx, NULL, 0); /* Detached ArrayBuffer -> empty bytes. */
    JS_FreeValue(ctx, JS_GetException(ctx));
    size_t ab_sz = 0;
    uint8_t *ab_ptr = JS_GetArrayBuffer(ctx, &ab_sz, argv[0]);
    if (ab_ptr) return qjs_new_uint8array_copy(ctx, ab_ptr, ab_sz);
    if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
    return JS_UNDEFINED; /* JS wrapper handles DataView & detached/zero-length ArrayBuffer & TypeError. */
}

/* Precompiled QuickJS bytecode per lazy Web Standards module (write-once, CoW/thread-safe). */
typedef struct { size_t len; uint8_t bc[]; } JamWebMod;
static _Atomic(JamWebMod *) g_web_mods[JAM_WEB_MAX_MODULES];

int32_t jam_web_register_module_js(uint32_t mod_id, const uint8_t *js_ptr, size_t js_len) {
    if (mod_id >= JAM_WEB_MAX_MODULES || !js_ptr || js_len == 0 || js_len > 16u * 1024u * 1024u) return -1;
    if (atomic_load_explicit(&g_web_mods[mod_id], memory_order_acquire) != NULL) return 0;
    size_t cap = js_len * 2u + 8192u, bc_len = 0;
    uint8_t *bc = (uint8_t *)malloc(cap);
    if (!bc) return -2;
    int32_t rc = jam_qjs_compile_bytecode(js_ptr, js_len, bc, cap, &bc_len);
    if (rc == -7 && bc_len > cap && bc_len <= 16u * 1024u * 1024u) {
        uint8_t *grown = (uint8_t *)realloc(bc, bc_len);
        if (!grown) { free(bc); return -2; }
        bc = grown; cap = bc_len;
        rc = jam_qjs_compile_bytecode(js_ptr, js_len, bc, cap, &bc_len);
    }
    if (rc != 0 || bc_len == 0 || bc_len > 16u * 1024u * 1024u) { free(bc); return -3; }
    JamWebMod *m = (JamWebMod *)malloc(sizeof(JamWebMod) + bc_len);
    if (!m) { free(bc); return -2; }
    m->len = bc_len;
    memcpy(m->bc, bc, bc_len);
    free(bc);
    JamWebMod *expected = NULL;
    if (!atomic_compare_exchange_strong_explicit(&g_web_mods[mod_id], &expected, m, memory_order_release, memory_order_acquire)) free(m);
    return 0;
}

static JSValue eval_web_mod(JSContext *ctx, const JamWebMod *m) {
    JSValue obj = JS_ReadObject(ctx, m->bc, m->len, JS_READ_OBJ_BYTECODE);
    return JS_IsException(obj) ? JS_EXCEPTION : JS_EvalFunction(ctx, obj);
}

static JSValue qjs_web_load_mod_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *func_data) {
    (void)this_val; (void)magic; (void)func_data;
    uint32_t mod_id = 0;
    if (argc < 1) return JS_ThrowTypeError(ctx, "loadMod requires module id");
    if (JS_ToUint32(ctx, &mod_id, argv[0]) != 0) return JS_EXCEPTION;
    if (mod_id == 0u) {
        static const struct { const char *name; JSCFunctionData *fn; int arity; } kFns[6] = {
            { "webCall", qjs_web_call_fn, 2 }, { "strToUtf16", qjs_str_to_utf16_fn, 1 },
            { "strToUtf8", qjs_str_to_utf8_fn, 1 }, { "utf8ToStr", qjs_utf8_to_str_fn, 1 },
            { "latin1ToStr", qjs_latin1_to_str_fn, 1 }, { "bufSrcFast", qjs_buffer_source_bytes_fn, 1 },
        };
        JSValue bridge = JS_NewObjectProto(ctx, JS_NULL);
        if (JS_IsException(bridge)) return JS_EXCEPTION;
        for (int i = 0; i < 6; i++) {
            JSValue f = JS_NewCFunctionData2(ctx, kFns[i].fn, kFns[i].name, kFns[i].arity, 0, 0, NULL);
            if (JS_IsException(f) || JS_SetPropertyStr(ctx, bridge, kFns[i].name, f) < 0) { JS_FreeValue(ctx, bridge); return JS_EXCEPTION; }
        }
        return bridge;
    }
    const JamWebMod *m = mod_id < JAM_WEB_MAX_MODULES ? atomic_load_explicit(&g_web_mods[mod_id], memory_order_acquire) : NULL;
    return m ? eval_web_mod(ctx, m) : JS_ThrowRangeError(ctx, "Unknown web module");
}

int jam_qjs_install_web_globals(JSContext *ctx) {
    if (!ctx) return -1;
    const JamWebMod *m0 = jam_web_is_registered() ? atomic_load_explicit(&g_web_mods[0], memory_order_acquire) : NULL;
    if (!m0) return 0;
    JSValue factory = eval_web_mod(ctx, m0);
    if (JS_IsException(factory)) { JS_FreeValue(ctx, JS_GetException(ctx)); return -2; }
    JSValue loader = JS_NewCFunctionData2(ctx, qjs_web_load_mod_fn, "loadMod", 1, 0, 0, NULL);
    if (JS_IsException(loader)) { JS_FreeValue(ctx, factory); JS_FreeValue(ctx, JS_GetException(ctx)); return -3; }
    JSValue rv = JS_Call(ctx, factory, JS_UNDEFINED, 1, &loader);
    JS_FreeValue(ctx, loader);
    JS_FreeValue(ctx, factory);
    if (JS_IsException(rv)) { JS_FreeValue(ctx, JS_GetException(ctx)); return -3; }
    JS_FreeValue(ctx, rv);
    return 0;
}
