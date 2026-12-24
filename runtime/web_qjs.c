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

/* Thin WebIDL class wrappers over the native Blood Web Standards dispatcher.
 * All parsing, encoding, decoding, base64, hex, URL resolution/setters, and
 * form-urlencoded algorithms execute in native Blood (`__jamWebCall`). */
static const char *WEB_GLOBALS_4B_JS =
"(function(webCall, strToUtf16, utf8ToStr, latin1ToStr, bufSrcFast) {\n"
"  'use strict';\n"
"\n"
"  const OP_URL_PARSE = 1;\n"
"  const OP_URL_SET = 2;\n"
"  const OP_URL_CAN_PARSE = 3;\n"
"  const OP_URLSP_PARSE = 4;\n"
"  const OP_URLSP_SERIALIZE = 5;\n"
"  const OP_URLSP_SORT = 6;\n"
"  const OP_TEXT_ENCODE = 10;\n"
"  const OP_TEXT_ENCODE_INTO = 11;\n"
"  const OP_TEXT_DECODER_INIT = 12;\n"
"  const OP_TEXT_DECODE = 13;\n"
"  const OP_BTOA = 14;\n"
"  const OP_ATOB = 15;\n"
"  const OP_BUF_ENCODE = 21;\n"
"  const OP_BUF_DECODE = 22;\n"
"\n"
"  const DOM_CODES = {\n"
"    IndexSizeError: 1, HierarchyRequestError: 3, WrongDocumentError: 4,\n"
"    InvalidCharacterError: 5, NoModificationAllowedError: 7, NotFoundError: 8,\n"
"    NotSupportedError: 9, InUseAttributeError: 10, InvalidStateError: 11,\n"
"    SyntaxError: 12, InvalidModificationError: 13, NamespaceError: 14,\n"
"    InvalidAccessError: 15, TypeMismatchError: 17, SecurityError: 18,\n"
"    NetworkError: 19, AbortError: 20, URLMismatchError: 21, QuotaExceededError: 22,\n"
"    TimeoutError: 23, InvalidNodeTypeError: 24, DataCloneError: 25,\n"
"    EncodingError: 0, DataError: 0, OperationError: 0, UnknownError: 0\n"
"  };\n"
"\n"
"  const DOM_BRAND = Symbol('DOMException');\n"
"  class DOMException extends Error {\n"
"    constructor(message = '', name = 'Error') {\n"
"      super();\n"
"      const msg = String(message);\n"
"      const nm = String(name);\n"
"      Object.defineProperty(this, DOM_BRAND, { value: { message: msg, name: nm, code: DOM_CODES[nm] || 0 }, enumerable: false });\n"
"    }\n"
"  }\n"
"  function domBrand(self) {\n"
"    if (!self || typeof self !== 'object' || !Object.prototype.hasOwnProperty.call(self, DOM_BRAND)) {\n"
"      throw new TypeError('Illegal invocation');\n"
"    }\n"
"    return self[DOM_BRAND];\n"
"  }\n"
"  Object.defineProperties(DOMException.prototype, {\n"
"    name: { get() { return domBrand(this).name; }, enumerable: true, configurable: true },\n"
"    message: { get() { return domBrand(this).message; }, enumerable: true, configurable: true },\n"
"    code: { get() { return domBrand(this).code; }, enumerable: true, configurable: true },\n"
"  });\n"
  "  const DOM_LEGACY = [\n"
"    ['INDEX_SIZE_ERR', 1], ['DOMSTRING_SIZE_ERR', 2], ['HIERARCHY_REQUEST_ERR', 3],\n"
"    ['WRONG_DOCUMENT_ERR', 4], ['INVALID_CHARACTER_ERR', 5], ['NO_DATA_ALLOWED_ERR', 6],\n"
"    ['NO_MODIFICATION_ALLOWED_ERR', 7], ['NOT_FOUND_ERR', 8], ['NOT_SUPPORTED_ERR', 9],\n"
"    ['INUSE_ATTRIBUTE_ERR', 10], ['INVALID_STATE_ERR', 11], ['SYNTAX_ERR', 12],\n"
"    ['INVALID_MODIFICATION_ERR', 13], ['NAMESPACE_ERR', 14], ['INVALID_ACCESS_ERR', 15],\n"
"    ['VALIDATION_ERR', 16], ['TYPE_MISMATCH_ERR', 17], ['SECURITY_ERR', 18],\n"
"    ['NETWORK_ERR', 19], ['ABORT_ERR', 20], ['URL_MISMATCH_ERR', 21],\n"
"    ['QUOTA_EXCEEDED_ERR', 22], ['TIMEOUT_ERR', 23], ['INVALID_NODE_TYPE_ERR', 24],\n"
"    ['DATA_CLONE_ERR', 25]\n"
"  ];\n"
"  for (const [k, v] of DOM_LEGACY) {\n"
"    Object.defineProperty(DOMException, k, { value: v, enumerable: true, writable: false, configurable: false });\n"
"    Object.defineProperty(DOMException.prototype, k, { value: v, enumerable: true, writable: false, configurable: false });\n"
"  }\n"
"  globalThis.DOMException = DOMException;\n"
"\n"
"  function writeU32(arr, off, v) {\n"
"    arr[off] = v & 0xff;\n"
"    arr[off + 1] = (v >>> 8) & 0xff;\n"
"    arr[off + 2] = (v >>> 16) & 0xff;\n"
"    arr[off + 3] = (v >>> 24) & 0xff;\n"
"  }\n"
"  function readU32(arr, off) {\n"
"    return (arr[off] | (arr[off + 1] << 8) | (arr[off + 2] << 16) | (arr[off + 3] << 24)) >>> 0;\n"
"  }\n"
"  function strToUtf8Bytes(s) {\n"
"    const u16 = strToUtf16(String(s));\n"
"    const r = webCall(OP_TEXT_ENCODE, u16);\n"
"    if (r.rc !== 0) throw new Error('native utf8 encode failed');\n"
"    return r.data;\n"
"  }\n"
"  function validateBufferSource(input) {\n"
"    if (input === undefined) return;\n"
"    if (input === null || typeof input !== 'object') {\n"
"      throw new TypeError('Failed to execute decode: parameter 1 is not of type BufferSource');\n"
"    }\n"
"    if (input instanceof ArrayBuffer || (typeof SharedArrayBuffer !== 'undefined' && input instanceof SharedArrayBuffer) || ArrayBuffer.isView(input)) {\n"
"      return;\n"
"    }\n"
"    throw new TypeError('Failed to execute decode: parameter 1 is not of type BufferSource');\n"
"  }\n"
"  function toBufferSourceBytes(input) {\n"
"    if (input === undefined) return new Uint8Array(0);\n"
"    validateBufferSource(input);\n"
"    if (input instanceof ArrayBuffer || (typeof SharedArrayBuffer !== 'undefined' && input instanceof SharedArrayBuffer)) {\n"
"      if (input.detached || input.byteLength === 0) return new Uint8Array(0);\n"
"      try { return new Uint8Array(input.slice ? input.slice(0) : new Uint8Array(input)); } catch (_) { return new Uint8Array(0); }\n"
"    }\n"
"    if (ArrayBuffer.isView(input)) {\n"
"      if (input.buffer && input.buffer.detached) return new Uint8Array(0);\n"
"      const fast = bufSrcFast(input);\n"
"      if (fast !== undefined) return fast;\n"
"      try { return new Uint8Array(input.buffer, input.byteOffset, input.byteLength).slice(); } catch (_) { return new Uint8Array(0); }\n"
"    }\n"
"    return new Uint8Array(0);\n"
"  }\n"
"\n"
"  // ---- atob / btoa (native Blood) ----\n"
"  globalThis.btoa = function btoa(data) {\n"
"    if (arguments.length < 1) throw new TypeError('1 argument required, but only 0 present.');\n"
"    const u16 = strToUtf16(String(data));\n"
"    const r = webCall(OP_BTOA, u16);\n"
"    if (r.rc !== 0) throw new DOMException('The string to be encoded contains characters outside of the Latin1 range.', 'InvalidCharacterError');\n"
"    return utf8ToStr(r.data);\n"
"  };\n"
"  globalThis.atob = function atob(data) {\n"
"    if (arguments.length < 1) throw new TypeError('1 argument required, but only 0 present.');\n"
"    const u16 = strToUtf16(String(data));\n"
"    const r = webCall(OP_ATOB, u16);\n"
"    if (r.rc !== 0) throw new DOMException('The string to be decoded is not correctly encoded.', 'InvalidCharacterError');\n"
"    return latin1ToStr(r.data);\n"
"  };\n"
"\n"
"  // ---- TextEncoder (native Blood) ----\n"
"  class TextEncoder {\n"
"    get encoding() { return 'utf-8'; }\n"
"    encode(input = '') {\n"
"      const s = input === undefined ? '' : String(input);\n"
"      const u16 = strToUtf16(s);\n"
"      const r = webCall(OP_TEXT_ENCODE, u16);\n"
"      if (r.rc !== 0) throw new TypeError('TextEncoder.encode failed');\n"
"      return r.data;\n"
"    }\n"
"    encodeInto(source, destination) {\n"
"      if (arguments.length < 2) throw new TypeError('2 arguments required');\n"
"      if (!(destination instanceof Uint8Array)) {\n"
"        throw new TypeError('destination must be a Uint8Array');\n"
"      }\n"
"      const s = String(source);\n"
"      if (destination.buffer && destination.buffer.detached) {\n"
"        return { read: 0, written: 0 };\n"
"      }\n"
"      const u16 = strToUtf16(s);\n"
"      let maxOut = 0;\n"
"      try { maxOut = destination.byteLength; } catch (_) { return { read: 0, written: 0 }; }\n"
"      if (maxOut === 0) return { read: 0, written: 0 };\n"
"      const req = new Uint8Array(4 + u16.length);\n"
"      writeU32(req, 0, maxOut);\n"
"      req.set(u16, 4);\n"
"      const r = webCall(OP_TEXT_ENCODE_INTO, req);\n"
"      if (r.rc !== 0) throw new TypeError('TextEncoder.encodeInto failed');\n"
"      const read = readU32(r.data, 0);\n"
"      const written = readU32(r.data, 4);\n"
"      if (written > 0) {\n"
"        destination.set(r.data.subarray(8, 8 + written), 0);\n"
"      }\n"
"      return { read, written };\n"
"    }\n"
"  }\n"
"  Object.defineProperty(TextEncoder.prototype, Symbol.toStringTag, { value: 'TextEncoder', configurable: true });\n"
"  globalThis.TextEncoder = TextEncoder;\n"
"\n"
"  // ---- TextDecoder (native Blood streaming state machine) ----\n"
"  const TD_SLOT = Symbol('TextDecoder');\n"
"  function tdSlot(self) {\n"
"    if (!self || typeof self !== 'object' || !Object.prototype.hasOwnProperty.call(self, TD_SLOT)) {\n"
"      throw new TypeError('Illegal invocation');\n"
"    }\n"
"    return self[TD_SLOT];\n"
"  }\n"
"  class TextDecoder {\n"
"    constructor(label = 'utf-8', options = undefined) {\n"
"      const lbl = label === undefined ? 'utf-8' : String(label);\n"
"      if (options !== undefined && options !== null && typeof options !== 'object') {\n"
"        throw new TypeError('options must be an object');\n"
"      }\n"
"      const fatal = Boolean(options && options.fatal);\n"
"      const ignoreBOM = Boolean(options && options.ignoreBOM);\n"
"      const lblBytes = strToUtf8Bytes(lbl);\n"
"      const req = new Uint8Array(2 + lblBytes.length);\n"
"      req[0] = fatal ? 1 : 0;\n"
"      req[1] = ignoreBOM ? 1 : 0;\n"
"      req.set(lblBytes, 2);\n"
"      const r = webCall(OP_TEXT_DECODER_INIT, req);\n"
"      if (r.rc !== 0) throw new RangeError('The encoding label provided (\"' + lbl + '\") is invalid.');\n"
"      const nameLen = readU32(r.data, 1);\n"
"      Object.defineProperty(this, TD_SLOT, {\n"
"        value: {\n"
"          encoding: utf8ToStr(r.data.subarray(5, 5 + nameLen)),\n"
"          fatal,\n"
"          ignoreBOM,\n"
"          state: r.data.subarray(5 + nameLen, 5 + nameLen + 16).slice(),\n"
"        },\n"
"        enumerable: false, writable: false, configurable: false,\n"
"      });\n"
"    }\n"
"    get encoding() { return tdSlot(this).encoding; }\n"
"    get fatal() { return tdSlot(this).fatal; }\n"
"    get ignoreBOM() { return tdSlot(this).ignoreBOM; }\n"
"    decode(input = undefined, options = undefined) {\n"
"      const slot = tdSlot(this);\n"
"      validateBufferSource(input);\n"
"      if (options !== undefined && options !== null && typeof options !== 'object') {\n"
"        throw new TypeError('options must be an object');\n"
"      }\n"
"      const stream = Boolean(options && options.stream);\n"
"      const bytes = toBufferSourceBytes(input);\n"
"      const req = new Uint8Array(17 + bytes.length);\n"
"      req.set(slot.state, 0);\n"
"      req[16] = stream ? 1 : 0;\n"
"      req.set(bytes, 17);\n"
"      const r = webCall(OP_TEXT_DECODE, req);\n"
"      if (r.rc !== 0) {\n"
"        // Reset streaming state on fatal error per WHATWG §7.1.1.\n"
"        const encBytes = strToUtf8Bytes(slot.encoding);\n"
"        const resetReq = new Uint8Array(2 + encBytes.length);\n"
"        resetReq[0] = slot.fatal ? 1 : 0;\n"
"        resetReq[1] = slot.ignoreBOM ? 1 : 0;\n"
"        resetReq.set(encBytes, 2);\n"
"        const rr = webCall(OP_TEXT_DECODER_INIT, resetReq);\n"
"        if (rr.rc === 0) {\n"
"          const nl = readU32(rr.data, 1);\n"
"          slot.state = rr.data.subarray(5 + nl, 5 + nl + 16).slice();\n"
"        }\n"
"        throw new TypeError('The encoded data was not valid for encoding ' + slot.encoding);\n"
"      }\n"
"      slot.state = r.data.subarray(0, 16).slice();\n"
"      return utf8ToStr(r.data.subarray(16));\n"
"    }\n"
"  }\n"
"  Object.defineProperty(TextDecoder.prototype, Symbol.toStringTag, { value: 'TextDecoder', configurable: true });\n"
"  globalThis.TextDecoder = TextDecoder;\n"
"\n"
"  // ---- URLSearchParams (native Blood) ----\n"
"  function unpackPairs(buf) {\n"
"    const count = readU32(buf, 0);\n"
"    const out = [];\n"
"    let off = 4;\n"
"    for (let i = 0; i < count; i++) {\n"
"      const kl = readU32(buf, off); off += 4;\n"
"      const k = utf8ToStr(buf.subarray(off, off + kl)); off += kl;\n"
"      const vl = readU32(buf, off); off += 4;\n"
"      const v = utf8ToStr(buf.subarray(off, off + vl)); off += vl;\n"
"      out.push([k, v]);\n"
"    }\n"
"    return out;\n"
"  }\n"
"  function packPairs(pairs) {\n"
"    const enc = [];\n"
"    let total = 4;\n"
"    for (let i = 0; i < pairs.length; i++) {\n"
"      const kb = strToUtf8Bytes(pairs[i][0]);\n"
"      const vb = strToUtf8Bytes(pairs[i][1]);\n"
"      enc.push(kb, vb);\n"
"      total += 8 + kb.length + vb.length;\n"
"    }\n"
"    const out = new Uint8Array(total);\n"
"    writeU32(out, 0, pairs.length);\n"
"    let off = 4;\n"
"    for (let i = 0; i < enc.length; i += 2) {\n"
"      const kb = enc[i], vb = enc[i + 1];\n"
"      writeU32(out, off, kb.length); off += 4;\n"
"      out.set(kb, off); off += kb.length;\n"
"      writeU32(out, off, vb.length); off += 4;\n"
"      out.set(vb, off); off += vb.length;\n"
"    }\n"
"    return out;\n"
"  }\n"
"\n"
"  function toUSVString(v) {\n"
"    return utf8ToStr(strToUtf8Bytes(String(v)));\n"
"  }\n"
"\n"
"  const USP_SLOT = Symbol('URLSearchParams');\n"
"  function uspSlot(self) {\n"
"    if (!self || typeof self !== 'object' || !Object.prototype.hasOwnProperty.call(self, USP_SLOT)) {\n"
"      throw new TypeError('Illegal invocation');\n"
"    }\n"
"    return self[USP_SLOT];\n"
"  }\n"
"  function syncUspToUrl(self) {\n"
"    const slot = uspSlot(self);\n"
"    if (slot.url) {\n"
"      const ser = self.toString();\n"
"      applyUrlSetter(slot.url, 8, ser.length > 0 ? '?' + ser : '', true);\n"
"    }\n"
"  }\n"
"\n"
"  class URLSearchParams {\n"
"    constructor(init = '') {\n"
"      const slot = { list: [], url: null };\n"
"      Object.defineProperty(this, USP_SLOT, { value: slot, enumerable: false, writable: false, configurable: false });\n"
"      if (init === undefined || init === '') return;\n"
"      if (typeof init === 'string') {\n"
"        const s = init.startsWith('?') ? init.slice(1) : init;\n"
"        const r = webCall(OP_URLSP_PARSE, strToUtf8Bytes(s));\n"
"        if (r.rc === 0) slot.list = unpackPairs(r.data);\n"
"        return;\n"
"      }\n"
"      if (init !== null && (typeof init === 'object' || typeof init === 'function')) {\n"
"        const iterMethod = init[Symbol.iterator];\n"
"        if (typeof iterMethod === 'function') {\n"
"          for (const item of init) {\n"
"            if (item === null || typeof item !== 'object' || typeof item[Symbol.iterator] !== 'function') {\n"
"              throw new TypeError('Failed to construct URLSearchParams: sequence element is not iterable');\n"
"            }\n"
"            const pair = Array.from(item);\n"
"            if (pair.length !== 2) {\n"
"              throw new TypeError('Failed to construct URLSearchParams: sequence tuple must have length 2');\n"
"            }\n"
"            slot.list.push([toUSVString(pair[0]), toUSVString(pair[1])]);\n"
"          }\n"
"          return;\n"
"        }\n"
"        const seen = new Map();\n"
"        for (const k of Object.keys(init)) {\n"
"          const uk = toUSVString(k);\n"
"          const uv = toUSVString(init[k]);\n"
"          if (seen.has(uk)) {\n"
"            slot.list[seen.get(uk)][1] = uv;\n"
"          } else {\n"
"            seen.set(uk, slot.list.length);\n"
"            slot.list.push([uk, uv]);\n"
"          }\n"
"        }\n"
"        return;\n"
"      }\n"
"      const s = String(init);\n"
"      const clean = s.startsWith('?') ? s.slice(1) : s;\n"
"      const r = webCall(OP_URLSP_PARSE, strToUtf8Bytes(clean));\n"
"      if (r.rc === 0) slot.list = unpackPairs(r.data);\n"
"    }\n"
"    get size() { return uspSlot(this).list.length; }\n"
"    append(name, value) {\n"
"      const slot = uspSlot(this);\n"
"      if (arguments.length < 2) throw new TypeError('2 arguments required');\n"
"      slot.list.push([toUSVString(name), toUSVString(value)]);\n"
"      syncUspToUrl(this);\n"
"    }\n"
"    delete(name, value = undefined) {\n"
"      const slot = uspSlot(this);\n"
"      if (arguments.length < 1) throw new TypeError('1 argument required');\n"
"      const k = toUSVString(name);\n"
"      const hasVal = value !== undefined;\n"
"      const v = hasVal ? toUSVString(value) : '';\n"
"      slot.list = slot.list.filter(([ek, ev]) => !(ek === k && (!hasVal || ev === v)));\n"
"      syncUspToUrl(this);\n"
"    }\n"
"    get(name) {\n"
"      const slot = uspSlot(this);\n"
"      if (arguments.length < 1) throw new TypeError('1 argument required');\n"
"      const k = toUSVString(name);\n"
"      for (let i = 0; i < slot.list.length; i++) {\n"
"        if (slot.list[i][0] === k) return slot.list[i][1];\n"
"      }\n"
"      return null;\n"
"    }\n"
"    getAll(name) {\n"
"      const slot = uspSlot(this);\n"
"      if (arguments.length < 1) throw new TypeError('1 argument required');\n"
"      const k = toUSVString(name);\n"
"      const out = [];\n"
"      for (let i = 0; i < slot.list.length; i++) {\n"
"        if (slot.list[i][0] === k) out.push(slot.list[i][1]);\n"
"      }\n"
"      return out;\n"
"    }\n"
"    has(name, value = undefined) {\n"
"      const slot = uspSlot(this);\n"
"      if (arguments.length < 1) throw new TypeError('1 argument required');\n"
"      const k = toUSVString(name);\n"
"      const hasVal = value !== undefined;\n"
"      const v = hasVal ? toUSVString(value) : '';\n"
"      for (let i = 0; i < slot.list.length; i++) {\n"
"        if (slot.list[i][0] === k && (!hasVal || slot.list[i][1] === v)) return true;\n"
"      }\n"
"      return false;\n"
"    }\n"
"    set(name, value) {\n"
"      const slot = uspSlot(this);\n"
"      if (arguments.length < 2) throw new TypeError('2 arguments required');\n"
"      const k = toUSVString(name);\n"
"      const v = toUSVString(value);\n"
"      let found = false;\n"
"      const next = [];\n"
"      for (let i = 0; i < slot.list.length; i++) {\n"
"        if (slot.list[i][0] === k) {\n"
"          if (!found) { next.push([k, v]); found = true; }\n"
"        } else {\n"
"          next.push(slot.list[i]);\n"
"        }\n"
"      }\n"
"      if (!found) next.push([k, v]);\n"
"      slot.list = next;\n"
"      syncUspToUrl(this);\n"
"    }\n"
"    sort() {\n"
"      const slot = uspSlot(this);\n"
"      const r = webCall(OP_URLSP_SORT, packPairs(slot.list));\n"
"      if (r.rc === 0) slot.list = unpackPairs(r.data);\n"
"      syncUspToUrl(this);\n"
"    }\n"
"    toString() {\n"
"      const slot = uspSlot(this);\n"
"      const r = webCall(OP_URLSP_SERIALIZE, packPairs(slot.list));\n"
"      return r.rc === 0 ? utf8ToStr(r.data) : '';\n"
"    }\n"
"    *entries() {\n"
"      const slot = uspSlot(this);\n"
"      for (let i = 0; i < slot.list.length; i++) yield [slot.list[i][0], slot.list[i][1]];\n"
"    }\n"
"    *keys() {\n"
"      const slot = uspSlot(this);\n"
"      for (let i = 0; i < slot.list.length; i++) yield slot.list[i][0];\n"
"    }\n"
"    *values() {\n"
"      const slot = uspSlot(this);\n"
"      for (let i = 0; i < slot.list.length; i++) yield slot.list[i][1];\n"
"    }\n"
"    forEach(cb, thisArg = undefined) {\n"
"      const slot = uspSlot(this);\n"
"      if (typeof cb !== 'function') throw new TypeError('callback must be a function');\n"
"      for (let i = 0; i < slot.list.length; i++) {\n"
"        cb.call(thisArg, slot.list[i][1], slot.list[i][0], this);\n"
"      }\n"
"    }\n"
"  }\n"
"  URLSearchParams.prototype[Symbol.iterator] = URLSearchParams.prototype.entries;\n"
"  Object.defineProperty(URLSearchParams.prototype, Symbol.toStringTag, { value: 'URLSearchParams', configurable: true });\n"
"  globalThis.URLSearchParams = URLSearchParams;\n"
"\n"
"  // ---- Minimal FormData (iterable [name, value] pairs; extended in 4F with Blob/File) ----\n"
"  const FD_SLOT = Symbol('FormData');\n"
"  function fdSlot(self) {\n"
"    if (!self || typeof self !== 'object' || !Object.prototype.hasOwnProperty.call(self, FD_SLOT)) {\n"
"      throw new TypeError('Illegal invocation');\n"
"    }\n"
"    return self[FD_SLOT];\n"
"  }\n"
"  class FormData {\n"
"    constructor() {\n"
"      Object.defineProperty(this, FD_SLOT, { value: { entries: [] }, enumerable: false, writable: false, configurable: false });\n"
"    }\n"
"    append(name, value) {\n"
"      const slot = fdSlot(this);\n"
"      if (arguments.length < 2) throw new TypeError('2 arguments required');\n"
"      slot.entries.push([String(name), String(value)]);\n"
"    }\n"
"    delete(name) {\n"
"      const slot = fdSlot(this);\n"
"      const k = String(name);\n"
"      slot.entries = slot.entries.filter(([ek]) => ek !== k);\n"
"    }\n"
"    get(name) {\n"
"      const slot = fdSlot(this);\n"
"      const k = String(name);\n"
"      for (let i = 0; i < slot.entries.length; i++) { if (slot.entries[i][0] === k) return slot.entries[i][1]; }\n"
"      return null;\n"
"    }\n"
"    getAll(name) {\n"
"      const slot = fdSlot(this);\n"
"      const k = String(name);\n"
"      const out = [];\n"
"      for (let i = 0; i < slot.entries.length; i++) { if (slot.entries[i][0] === k) out.push(slot.entries[i][1]); }\n"
"      return out;\n"
"    }\n"
"    has(name) {\n"
"      const slot = fdSlot(this);\n"
"      const k = String(name);\n"
"      for (let i = 0; i < slot.entries.length; i++) { if (slot.entries[i][0] === k) return true; }\n"
"      return false;\n"
"    }\n"
"    set(name, value) {\n"
"      const slot = fdSlot(this);\n"
"      if (arguments.length < 2) throw new TypeError('2 arguments required');\n"
"      const k = String(name), v = String(value);\n"
"      let found = false;\n"
"      const next = [];\n"
"      for (let i = 0; i < slot.entries.length; i++) {\n"
"        if (slot.entries[i][0] === k) {\n"
"          if (!found) { next.push([k, v]); found = true; }\n"
"        } else { next.push(slot.entries[i]); }\n"
"      }\n"
"      if (!found) next.push([k, v]);\n"
"      slot.entries = next;\n"
"    }\n"
"    forEach(cb, thisArg) {\n"
"      const slot = fdSlot(this);\n"
"      for (let i = 0; i < slot.entries.length; i++) cb.call(thisArg, slot.entries[i][1], slot.entries[i][0], this);\n"
"    }\n"
"    *entries() { const slot = fdSlot(this); for (let i = 0; i < slot.entries.length; i++) yield [slot.entries[i][0], slot.entries[i][1]]; }\n"
"    *keys() { const slot = fdSlot(this); for (let i = 0; i < slot.entries.length; i++) yield slot.entries[i][0]; }\n"
"    *values() { const slot = fdSlot(this); for (let i = 0; i < slot.entries.length; i++) yield slot.entries[i][1]; }\n"
"    [Symbol.iterator]() { return this.entries(); }\n"
"  }\n"
"  Object.defineProperty(FormData.prototype, Symbol.toStringTag, { value: 'FormData', configurable: true });\n"
"  globalThis.FormData = FormData;\n"
"\n"
"  // ---- URL (native Blood) ----\n"
"  function packUrlParseReq(url, base) {\n"
"    const ub = strToUtf8Bytes(String(url));\n"
"    const hasBase = base !== undefined;\n"
"    const bb = hasBase ? strToUtf8Bytes(String(base)) : null;\n"
"    const total = 5 + ub.length + (hasBase ? 4 + bb.length : 0);\n"
"    const req = new Uint8Array(total);\n"
"    req[0] = hasBase ? 1 : 0;\n"
"    writeU32(req, 1, ub.length);\n"
"    req.set(ub, 5);\n"
"    if (hasBase) {\n"
"      writeU32(req, 5 + ub.length, bb.length);\n"
"      req.set(bb, 9 + ub.length);\n"
"    }\n"
"    return req;\n"
"  }\n"
"  function unpackUrlParts(buf) {\n"
"    const fields = [];\n"
"    let off = 0;\n"
"    for (let i = 0; i < 11; i++) {\n"
"      const len = readU32(buf, off); off += 4;\n"
"      fields.push(utf8ToStr(buf.subarray(off, off + len))); off += len;\n"
"    }\n"
"    return {\n"
"      href: fields[0], origin: fields[1], protocol: fields[2],\n"
"      username: fields[3], password: fields[4], host: fields[5],\n"
"      hostname: fields[6], port: fields[7], pathname: fields[8],\n"
"      search: fields[9], hash: fields[10]\n"
"    };\n"
"  }\n"
"\n"
"  const URL_SLOT = Symbol('URL');\n"
"  function urlSlot(self) {\n"
"    if (!self || typeof self !== 'object' || !Object.prototype.hasOwnProperty.call(self, URL_SLOT)) {\n"
"      throw new TypeError('Illegal invocation');\n"
"    }\n"
"    return self[URL_SLOT];\n"
"  }\n"
"  function applyUrlSetter(self, fieldId, val, fromSp) {\n"
"    const slot = urlSlot(self);\n"
"    const hb = strToUtf8Bytes(slot.parts.href);\n"
"    const vb = strToUtf8Bytes(String(val));\n"
"    const req = new Uint8Array(9 + hb.length + vb.length);\n"
"    req[0] = fieldId;\n"
"    writeU32(req, 1, hb.length);\n"
"    req.set(hb, 5);\n"
"    writeU32(req, 5 + hb.length, vb.length);\n"
"    req.set(vb, 9 + hb.length);\n"
"    const r = webCall(OP_URL_SET, req);\n"
"    if (r.rc !== 0) {\n"
"      if (fieldId === 0) throw new TypeError('Invalid URL');\n"
"      return;\n"
"    }\n"
"    slot.parts = unpackUrlParts(r.data);\n"
"    if (!fromSp && (fieldId === 0 || fieldId === 8)) {\n"
"      const s = slot.parts.search.startsWith('?') ? slot.parts.search.slice(1) : slot.parts.search;\n"
"      const pr = webCall(OP_URLSP_PARSE, strToUtf8Bytes(s));\n"
"      uspSlot(slot.sp).list = pr.rc === 0 ? unpackPairs(pr.data) : [];\n"
"    }\n"
"  }\n"
"\n"
"  class URL {\n"
"    constructor(url, base = undefined) {\n"
"      if (arguments.length < 1) throw new TypeError('Failed to construct URL: 1 argument required');\n"
"      const r = webCall(OP_URL_PARSE, packUrlParseReq(url, base));\n"
"      if (r.rc !== 0) throw new TypeError('Invalid URL');\n"
"      const parts = unpackUrlParts(r.data);\n"
"      const sp = new URLSearchParams(parts.search);\n"
"      uspSlot(sp).url = this;\n"
"      Object.defineProperty(this, URL_SLOT, { value: { parts, sp }, enumerable: false, writable: false, configurable: false });\n"
"    }\n"
"    get href() { return urlSlot(this).parts.href; }\n"
"    set href(v) { applyUrlSetter(this, 0, v, false); }\n"
"    get origin() { return urlSlot(this).parts.origin; }\n"
"    get protocol() { return urlSlot(this).parts.protocol; }\n"
"    set protocol(v) { applyUrlSetter(this, 1, v, false); }\n"
"    get username() { return urlSlot(this).parts.username; }\n"
"    set username(v) { applyUrlSetter(this, 2, v, false); }\n"
"    get password() { return urlSlot(this).parts.password; }\n"
"    set password(v) { applyUrlSetter(this, 3, v, false); }\n"
"    get host() { return urlSlot(this).parts.host; }\n"
"    set host(v) { applyUrlSetter(this, 4, v, false); }\n"
"    get hostname() { return urlSlot(this).parts.hostname; }\n"
"    set hostname(v) { applyUrlSetter(this, 5, v, false); }\n"
"    get port() { return urlSlot(this).parts.port; }\n"
"    set port(v) { applyUrlSetter(this, 6, v, false); }\n"
"    get pathname() { return urlSlot(this).parts.pathname; }\n"
"    set pathname(v) { applyUrlSetter(this, 7, v, false); }\n"
"    get search() { return urlSlot(this).parts.search; }\n"
"    set search(v) { applyUrlSetter(this, 8, v, false); }\n"
"    get searchParams() { return urlSlot(this).sp; }\n"
"    get hash() { return urlSlot(this).parts.hash; }\n"
"    set hash(v) { applyUrlSetter(this, 9, v, false); }\n"
"    toString() { return urlSlot(this).parts.href; }\n"
"    toJSON() { return urlSlot(this).parts.href; }\n"
"    static canParse(url, base = undefined) {\n"
"      if (arguments.length < 1) throw new TypeError('1 argument required');\n"
"      const r = webCall(OP_URL_CAN_PARSE, packUrlParseReq(url, base));\n"
"      return r.rc === 0 && r.data.length > 0 && r.data[0] === 1;\n"
"    }\n"
"    static parse(url, base = undefined) {\n"
"      if (arguments.length < 1) throw new TypeError('1 argument required');\n"
"      try { return new URL(url, base); } catch (_) { return null; }\n"
"    }\n"
"  }\n"
"  Object.defineProperty(URL.prototype, Symbol.toStringTag, { value: 'URL', configurable: true });\n"
"  globalThis.URL = URL;\n"
"\n"
"  // ---- Minimal Node Buffer (native Blood codecs) ----\n"
"  function bufEncId(enc) {\n"
"    const e = (enc === undefined || enc === null ? 'utf8' : String(enc)).toLowerCase();\n"
"    if (e === 'utf8' || e === 'utf-8') return 0;\n"
"    if (e === 'hex') return 1;\n"
"    if (e === 'base64') return 2;\n"
"    if (e === 'base64url') return 3;\n"
"    if (e === 'latin1' || e === 'binary') return 4;\n"
"    if (e === 'ascii') return 5;\n"
"    throw new TypeError('Unknown encoding: ' + enc);\n"
"  }\n"
"  function checkBufSize(size) {\n"
"    if (typeof size !== 'number') throw new TypeError('The \"size\" argument must be of type number');\n"
"    if (!Number.isFinite(size) || size < 0 || size > 0x7fffffff) throw new RangeError('The value of \"size\" is out of range');\n"
"    return Math.trunc(size);\n"
"  }\n"
"  class Buffer extends Uint8Array {\n"
"    static from(value, encodingOrOffset, length) {\n"
"      if (typeof value === 'string') {\n"
"        const id = bufEncId(encodingOrOffset);\n"
"        const useUtf16 = (id === 4 || id === 5);\n"
"        const sb = useUtf16 ? strToUtf16(value) : strToUtf8Bytes(value);\n"
"        const req = new Uint8Array(1 + sb.length);\n"
"        req[0] = useUtf16 ? 6 : id;\n"
"        req.set(sb, 1);\n"
"        const r = webCall(OP_BUF_DECODE, req);\n"
"        if (r.rc !== 0) throw new TypeError('Buffer.from decode failed');\n"
"        const b = new Buffer(r.data.length);\n"
"        b.set(r.data);\n"
"        return b;\n"
"      }\n"
"      if (value instanceof ArrayBuffer) {\n"
"        const off = encodingOrOffset || 0;\n"
"        const len = length === undefined ? (value.byteLength - off) : length;\n"
"        return new Buffer(value, off, len);\n"
"      }\n"
"      if (ArrayBuffer.isView(value)) {\n"
"        const src = new Uint8Array(value.buffer, value.byteOffset, value.byteLength);\n"
"        const b = new Buffer(src.length);\n"
"        b.set(src);\n"
"        return b;\n"
"      }\n"
"      if (Array.isArray(value) || (value && typeof value.length === 'number')) {\n"
"        const b = new Buffer(value.length);\n"
"        for (let i = 0; i < value.length; i++) b[i] = value[i] & 0xff;\n"
"        return b;\n"
"      }\n"
"      throw new TypeError('The first argument must be a string, Buffer, ArrayBuffer, or Array');\n"
"    }\n"
"    static alloc(size, fill, encoding) {\n"
"      const n = checkBufSize(size);\n"
"      const b = new Buffer(n);\n"
"      if (fill !== undefined && n > 0) {\n"
"        if (typeof fill === 'number') { b.fill(fill & 0xff); }\n"
"        else {\n"
"          const f = Buffer.from(String(fill), encoding);\n"
"          if (f.length > 0) { for (let i = 0; i < n; i++) b[i] = f[i % f.length]; }\n"
"        }\n"
"      }\n"
"      return b;\n"
"    }\n"
"    static allocUnsafe(size) { return new Buffer(checkBufSize(size)); }\n"
"    static isBuffer(obj) { return obj instanceof Buffer; }\n"
"    static byteLength(str, encoding) {\n"
"      if (ArrayBuffer.isView(str)) return str.byteLength;\n"
"      if (str instanceof ArrayBuffer) return str.byteLength;\n"
"      return Buffer.from(String(str), encoding).byteLength;\n"
"    }\n"
"    static concat(list, totalLength) {\n"
"      let len = totalLength;\n"
"      if (len === undefined) {\n"
"        len = 0;\n"
"        for (let i = 0; i < list.length; i++) len += list[i].length;\n"
"      }\n"
"      const out = new Buffer(len);\n"
"      let off = 0;\n"
"      for (let i = 0; i < list.length && off < len; i++) {\n"
"        const item = list[i];\n"
"        const take = Math.min(item.length, len - off);\n"
"        out.set(item.subarray(0, take), off);\n"
"        off += take;\n"
"      }\n"
"      return out;\n"
"    }\n"
"    static compare(a, b) {\n"
"      const n = Math.min(a.length, b.length);\n"
"      for (let i = 0; i < n; i++) { if (a[i] !== b[i]) return a[i] < b[i] ? -1 : 1; }\n"
"      return a.length < b.length ? -1 : (a.length > b.length ? 1 : 0);\n"
"    }\n"
"    toString(encoding = 'utf8', start = 0, end = this.length) {\n"
"      const s = Math.max(0, start | 0);\n"
"      const e = Math.min(this.length, end === undefined ? this.length : (end | 0));\n"
"      if (e <= s) return '';\n"
"      const id = bufEncId(encoding);\n"
"      const sub = this.subarray(s, e);\n"
"      const req = new Uint8Array(1 + sub.length);\n"
"      req[0] = id;\n"
"      req.set(sub, 1);\n"
"      const r = webCall(OP_BUF_ENCODE, req);\n"
"      return r.rc === 0 ? utf8ToStr(r.data) : '';\n"
"    }\n"
"    equals(other) { return Buffer.compare(this, other) === 0; }\n"
"    compare(other) { return Buffer.compare(this, other); }\n"
"    subarray(start, end) {\n"
"      const v = super.subarray(start, end);\n"
"      Object.setPrototypeOf(v, Buffer.prototype);\n"
"      return v;\n"
"    }\n"
"    slice(start, end) { return this.subarray(start, end); }\n"
"  }\n"
"  globalThis.Buffer = Buffer;\n"
"})";

int jam_qjs_install_web_globals(JSContext *ctx) {
    if (!ctx) {
        return -1;
    }
    JSValue factory = JS_Eval(ctx, WEB_GLOBALS_4B_JS, strlen(WEB_GLOBALS_4B_JS), "<jam:web_4b>", JS_EVAL_TYPE_GLOBAL);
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
