#include "web_qjs.h"
#include "web_bridge.h"

#include <stdlib.h>
#include <string.h>

/* Decode QuickJS CESU-8 string into exact UTF-16LE bytes (preserving lone surrogates). */
static uint8_t *qjs_val_to_utf16le(JSContext *ctx, JSValueConst val, size_t *out_bytes) {
    size_t slen = 0;
    const char *s = JS_ToCStringLen2(ctx, &slen, val, 1 /* cesu8=true */);
    if (!s) {
        return NULL;
    }
    /* Worst case: every byte becomes 2 UTF-16 bytes. */
    if (slen > (SIZE_MAX - 2u) / 2u) {
        JS_FreeCString(ctx, s);
        JS_ThrowRangeError(ctx, "String too large");
        return NULL;
    }
    size_t cap = slen * 2u + 2u;
    uint8_t *buf = (uint8_t *)malloc(cap);
    if (!buf) {
        JS_FreeCString(ctx, s);
        JS_ThrowOutOfMemory(ctx);
        return NULL;
    }
    size_t pos = 0;
    size_t i = 0;
    const uint8_t *p = (const uint8_t *)s;
    while (i < slen) {
        uint32_t cp = 0;
        uint8_t b0 = p[i];
        if (b0 < 0x80u) {
            cp = b0;
            i += 1;
        } else if ((b0 & 0xE0u) == 0xC0u && i + 1 < slen) {
            cp = ((uint32_t)(b0 & 0x1Fu) << 6) | (uint32_t)(p[i + 1] & 0x3Fu);
            i += 2;
        } else if ((b0 & 0xF0u) == 0xE0u && i + 2 < slen) {
            cp = ((uint32_t)(b0 & 0x0Fu) << 12)
               | ((uint32_t)(p[i + 1] & 0x3Fu) << 6)
               | (uint32_t)(p[i + 2] & 0x3Fu);
            i += 3;
        } else if ((b0 & 0xF8u) == 0xF0u && i + 3 < slen) {
            cp = ((uint32_t)(b0 & 0x07u) << 18)
               | ((uint32_t)(p[i + 1] & 0x3Fu) << 12)
               | ((uint32_t)(p[i + 2] & 0x3Fu) << 6)
               | (uint32_t)(p[i + 3] & 0x3Fu);
            i += 4;
        } else {
            cp = 0xFFFDu;
            i += 1;
        }
        if (cp <= 0xFFFFu) {
            buf[pos++] = (uint8_t)(cp & 0xFFu);
            buf[pos++] = (uint8_t)((cp >> 8) & 0xFFu);
        } else {
            uint32_t rem = cp - 0x10000u;
            uint16_t hi = (uint16_t)(0xD800u + (rem >> 10));
            uint16_t lo = (uint16_t)(0xDC00u + (rem & 0x3FFu));
            buf[pos++] = (uint8_t)(hi & 0xFFu);
            buf[pos++] = (uint8_t)((hi >> 8) & 0xFFu);
            buf[pos++] = (uint8_t)(lo & 0xFFu);
            buf[pos++] = (uint8_t)((lo >> 8) & 0xFFu);
        }
    }
    JS_FreeCString(ctx, s);
    *out_bytes = pos;
    return buf;
}

static JSValue qjs_new_uint8array_copy(JSContext *ctx, const uint8_t *data, size_t len) {
    return JS_NewUint8ArrayCopy(ctx, data ? data : (const uint8_t *)"", len);
}

/* Native C bridge: __jamWebCall(op, inputUint8Array) -> { rc, data: Uint8Array } */
static JSValue qjs_web_call_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) {
        return JS_ThrowTypeError(ctx, "__jamWebCall requires op");
    }
    uint32_t op = 0;
    if (JS_ToUint32(ctx, &op, argv[0]) != 0) {
        return JS_EXCEPTION;
    }
    const uint8_t *in_ptr = NULL;
    size_t in_len = 0;
    if (argc >= 2 && !JS_IsUndefined(argv[1]) && !JS_IsNull(argv[1])) {
        size_t boff = 0, blen = 0, bpe = 0;
        JSValue ab = JS_GetTypedArrayBuffer(ctx, argv[1], &boff, &blen, &bpe);
        if (!JS_IsException(ab)) {
            size_t ab_sz = 0;
            uint8_t *ab_ptr = JS_GetArrayBuffer(ctx, &ab_sz, ab);
            JS_FreeValue(ctx, ab);
            if (!ab_ptr) {
                if (JS_HasException(ctx)) {
                    JSValue exc = JS_GetException(ctx);
                    JS_FreeValue(ctx, exc);
                }
                return JS_ThrowTypeError(ctx, "Detached buffer");
            }
            if (boff > ab_sz || blen > ab_sz - boff) {
                return JS_ThrowRangeError(ctx, "TypedArray bounds out of range");
            }
            in_ptr = ab_ptr + boff;
            in_len = blen;
        } else {
            JSValue exc = JS_GetException(ctx);
            JS_FreeValue(ctx, exc);
            size_t ab_sz = 0;
            uint8_t *ab_ptr = JS_GetArrayBuffer(ctx, &ab_sz, argv[1]);
            if (!ab_ptr) {
                if (JS_HasException(ctx)) {
                    JSValue exc2 = JS_GetException(ctx);
                    JS_FreeValue(ctx, exc2);
                }
                return JS_ThrowTypeError(ctx, "Expected BufferSource");
            }
            in_ptr = ab_ptr;
            in_len = ab_sz;
        }
    }

    uint8_t *out_ptr = NULL;
    size_t out_len = 0;
    int32_t rc = jam_web_call_alloc(op, in_ptr, in_len, &out_ptr, &out_len);

    JSValue ret = JS_NewObject(ctx);
    if (JS_IsException(ret)) {
        free(out_ptr);
        return JS_EXCEPTION;
    }
    if (JS_SetPropertyStr(ctx, ret, "rc", JS_NewInt32(ctx, rc)) < 0) {
        free(out_ptr);
        JS_FreeValue(ctx, ret);
        return JS_EXCEPTION;
    }
    if (rc == JAM_WEB_OK) {
        JSValue arr = qjs_new_uint8array_copy(ctx, out_ptr, out_len);
        free(out_ptr);
        if (JS_IsException(arr)) {
            JS_FreeValue(ctx, ret);
            return JS_EXCEPTION;
        }
        if (JS_SetPropertyStr(ctx, ret, "data", arr) < 0) {
            JS_FreeValue(ctx, ret);
            return JS_EXCEPTION;
        }
    } else {
        free(out_ptr);
        if (JS_SetPropertyStr(ctx, ret, "data", JS_NULL) < 0) {
            JS_FreeValue(ctx, ret);
            return JS_EXCEPTION;
        }
    }
    return ret;
}

/* Native C helper: __jamStrToUtf16(str) -> Uint8Array (exact UTF-16LE bytes) */
static JSValue qjs_str_to_utf16_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) {
        return qjs_new_uint8array_copy(ctx, NULL, 0);
    }
    size_t nbytes = 0;
    uint8_t *buf = qjs_val_to_utf16le(ctx, argv[0], &nbytes);
    if (!buf) {
        return JS_EXCEPTION;
    }
    JSValue arr = qjs_new_uint8array_copy(ctx, buf, nbytes);
    free(buf);
    return arr;
}

/* Native C helper: __jamUtf8ToStr(Uint8Array) -> string */
static JSValue qjs_utf8_to_str_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) {
        return JS_NewStringLen(ctx, "", 0);
    }
    size_t boff = 0, blen = 0, bpe = 0;
    JSValue ab = JS_GetTypedArrayBuffer(ctx, argv[0], &boff, &blen, &bpe);
    if (JS_IsException(ab)) {
        return JS_EXCEPTION;
    }
    size_t ab_sz = 0;
    uint8_t *ab_ptr = JS_GetArrayBuffer(ctx, &ab_sz, ab);
    JS_FreeValue(ctx, ab);
    if (!ab_ptr) {
        if (JS_HasException(ctx)) {
            JSValue exc = JS_GetException(ctx);
            JS_FreeValue(ctx, exc);
        }
        return JS_NewStringLen(ctx, "", 0);
    }
    if (boff > ab_sz || blen > ab_sz - boff) {
        return JS_ThrowRangeError(ctx, "TypedArray bounds out of range");
    }
    if (blen == 0) {
        return JS_NewStringLen(ctx, "", 0);
    }
    return JS_NewStringLen(ctx, (const char *)(ab_ptr + boff), blen);
}

/* Native C helper: __jamLatin1ToStr(Uint8Array) -> string (each byte 0..255 -> U+0000..U+00FF) */
static JSValue qjs_latin1_to_str_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) {
        return JS_NewStringLen(ctx, "", 0);
    }
    size_t boff = 0, blen = 0, bpe = 0;
    JSValue ab = JS_GetTypedArrayBuffer(ctx, argv[0], &boff, &blen, &bpe);
    if (JS_IsException(ab)) {
        return JS_EXCEPTION;
    }
    size_t ab_sz = 0;
    uint8_t *ab_ptr = JS_GetArrayBuffer(ctx, &ab_sz, ab);
    JS_FreeValue(ctx, ab);
    if (!ab_ptr) {
        if (JS_HasException(ctx)) {
            JSValue exc = JS_GetException(ctx);
            JS_FreeValue(ctx, exc);
        }
        return JS_NewStringLen(ctx, "", 0);
    }
    if (boff > ab_sz || blen > ab_sz - boff) {
        return JS_ThrowRangeError(ctx, "TypedArray bounds out of range");
    }
    if (blen == 0) {
        return JS_NewStringLen(ctx, "", 0);
    }
    if (blen > (SIZE_MAX - 1u) / 2u) {
        return JS_ThrowRangeError(ctx, "Buffer too large");
    }
    const uint8_t *src = ab_ptr + boff;
    uint8_t *utf8 = (uint8_t *)malloc(blen * 2u + 1u);
    if (!utf8) {
        return JS_ThrowOutOfMemory(ctx);
    }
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

/* Native C helper: __jamGetBufferSourceBytes(val) -> Uint8Array (works for ArrayBuffer, SharedArrayBuffer, TypedArray, DataView) */
static JSValue qjs_buffer_source_bytes_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || JS_IsUndefined(argv[0])) {
        return qjs_new_uint8array_copy(ctx, NULL, 0);
    }
    /* First try TypedArray via JS_GetTypedArrayBuffer. */
    size_t boff = 0, blen = 0, bpe = 0;
    JSValue ab = JS_GetTypedArrayBuffer(ctx, argv[0], &boff, &blen, &bpe);
    if (!JS_IsException(ab)) {
        size_t ab_sz = 0;
        uint8_t *ab_ptr = JS_GetArrayBuffer(ctx, &ab_sz, ab);
        JS_FreeValue(ctx, ab);
        if (!ab_ptr) {
            /* Detached ArrayBuffer per WebIDL "get a copy of the buffer source" -> empty byte sequence. */
            if (JS_HasException(ctx)) {
                JSValue sec = JS_GetException(ctx);
                JS_FreeValue(ctx, sec);
            }
            return qjs_new_uint8array_copy(ctx, NULL, 0);
        }
        if (boff > ab_sz || blen > ab_sz - boff) {
            return qjs_new_uint8array_copy(ctx, NULL, 0);
        }
        return qjs_new_uint8array_copy(ctx, ab_ptr + boff, blen);
    }
    JSValue exc = JS_GetException(ctx);
    JS_FreeValue(ctx, exc);

    /* Try ArrayBuffer / SharedArrayBuffer directly. */
    size_t ab_sz = 0;
    uint8_t *ab_ptr = JS_GetArrayBuffer(ctx, &ab_sz, argv[0]);
    if (ab_ptr) {
        return qjs_new_uint8array_copy(ctx, ab_ptr, ab_sz);
    }
    if (JS_HasException(ctx)) {
        JSValue sec = JS_GetException(ctx);
        JS_FreeValue(ctx, sec);
    }
    return JS_UNDEFINED; /* JS wrapper handles DataView & detached/zero-length ArrayBuffer & TypeError. */
}

/* Thin WebIDL class wrapper JS registered once at startup from Blood (`src/web_globals_4b.blood`). */
static char *g_web_globals_js = NULL;
static size_t g_web_globals_js_len = 0;

void jam_web_register_globals_js(const uint8_t *js_ptr, size_t js_len) {
    if (!js_ptr || js_len == 0) {
        return;
    }
    if (g_web_globals_js != NULL && g_web_globals_js_len == js_len &&
        memcmp(g_web_globals_js, js_ptr, js_len) == 0) {
        return;
    }
    if (js_len == SIZE_MAX) {
        return;
    }
    char *copy = (char *)malloc(js_len + 1u);
    if (!copy) {
        return;
    }
    memcpy(copy, js_ptr, js_len);
    copy[js_len] = '\0';
    free(g_web_globals_js);
    g_web_globals_js = copy;
    g_web_globals_js_len = js_len;
}

int jam_qjs_install_web_globals(JSContext *ctx) {
    if (!ctx) {
        return -1;
    }
    if (!g_web_globals_js || g_web_globals_js_len == 0) {
        return 0;
    }
    JSValue factory = JS_Eval(ctx, g_web_globals_js, g_web_globals_js_len, "<jam:web_4b>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(factory)) {
        JSValue exc = JS_GetException(ctx);
        JS_FreeValue(ctx, exc);
        return -2;
    }
    JSValue args[5];
    args[0] = JS_NewCFunction(ctx, qjs_web_call_fn, "webCall", 2);
    args[1] = JS_NewCFunction(ctx, qjs_str_to_utf16_fn, "strToUtf16", 1);
    args[2] = JS_NewCFunction(ctx, qjs_utf8_to_str_fn, "utf8ToStr", 1);
    args[3] = JS_NewCFunction(ctx, qjs_latin1_to_str_fn, "latin1ToStr", 1);
    args[4] = JS_NewCFunction(ctx, qjs_buffer_source_bytes_fn, "bufSrcFast", 1);
    for (int i = 0; i < 5; i++) {
        if (JS_IsException(args[i])) {
            for (int j = 0; j < 5; j++) {
                if (!JS_IsException(args[j])) JS_FreeValue(ctx, args[j]);
            }
            JS_FreeValue(ctx, factory);
            JS_FreeValue(ctx, JS_GetException(ctx));
            return -3;
        }
    }
    JSValue rv = JS_Call(ctx, factory, JS_UNDEFINED, 5, args);
    for (int i = 0; i < 5; i++) {
        JS_FreeValue(ctx, args[i]);
    }
    JS_FreeValue(ctx, factory);
    if (JS_IsException(rv)) {
        JSValue exc = JS_GetException(ctx);
        JS_FreeValue(ctx, exc);
        return -3;
    }
    JS_FreeValue(ctx, rv);
    return 0;
}
