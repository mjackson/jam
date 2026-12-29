#include "web_qjs_internal.h"

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* ---- Minimal Node Buffer (native Blood codecs, inherits Uint8Array) ---- */

static int parse_buf_enc(JSContext *ctx, JSValueConst v) {
    if (JS_IsUndefined(v) || JS_IsNull(v)) return 0;
    uint8_t *lbl = NULL;
    size_t lbl_len = 0;
    if (!jam_web_str_to_usv(ctx, v, &lbl, &lbl_len, NULL, NULL)) return -1;
    int32_t id = jam_web_buf_resolve_encoding(safe_cp(lbl, lbl_len), lbl_len);
    if (id < 0) {
        JSValue sv = JS_NewStringLen(ctx, lbl_len > 0 ? (const char *)lbl : "", lbl_len);
        const char *cs = JS_IsException(sv) ? NULL : JS_ToCString(ctx, sv);
        JS_ThrowTypeError(ctx, "Unknown encoding: %s", cs ? cs : "");
        if (cs) JS_FreeCString(ctx, cs);
        JS_FreeValue(ctx, sv);
        js_free(ctx, lbl);
        return -1;
    }
    js_free(ctx, lbl);
    return id;
}

static bool check_buf_size(JSContext *ctx, JSValueConst v, size_t *out_sz) {
    if (!JS_IsNumber(v)) {
        JS_ThrowTypeError(ctx, "The \"size\" argument must be of type number");
        return false;
    }
    double n = 0.0;
    if (JS_ToFloat64(ctx, &n, v) != 0) return false;
    if (!(n >= 0.0 && n <= 2147483647.0)) {
        JS_ThrowRangeError(ctx, "The value of \"size\" is out of range");
        return false;
    }
    *out_sz = (size_t)n;
    return true;
}

static bool clamp_buf_idx(JSContext *ctx, JSValueConst v, size_t def_val, size_t max_len, size_t *out) {
    if (JS_IsUndefined(v)) { *out = def_val; return true; }
    double n = 0.0;
    if (JS_ToFloat64(ctx, &n, v) != 0) return false;
    if (isnan(n)) { *out = def_val; return true; }
    if (n <= 0.0) { *out = 0; return true; }
    if (n >= (double)max_len) { *out = max_len; return true; }
    *out = (size_t)n;
    return true;
}

static size_t buf_subarray_idx(double sr, size_t len) {
    double lf = (double)len;
    if (isnan(sr) || sr <= -lf) return 0;
    if (sr >= lf) return len;
    if (sr <= -1.0) {
        size_t t = (size_t)(-sr);
        return t >= len ? 0 : len - t;
    }
    if (sr < 1.0) return 0;
    return (size_t)sr;
}

static JSValue new_u8_with_proto(JSContext *ctx, const uint8_t *data, size_t len, JSValueConst proto) {
    JSValue u = JS_NewUint8ArrayCopy(ctx, len > 0 && data ? data : (const uint8_t *)"", len);
    if (JS_IsException(u)) return JS_EXCEPTION;
    if (JS_SetPrototype(ctx, u, proto) < 0) {
        JS_FreeValue(ctx, u);
        return JS_EXCEPTION;
    }
    return u;
}

static JSValue new_u8_zero_with_proto(JSContext *ctx, size_t len, JSValueConst proto) {
    JSValue lv = JS_NewInt64(ctx, (int64_t)len);
    JSValue u = JS_NewTypedArray(ctx, 1, &lv, JS_TYPED_ARRAY_UINT8);
    if (JS_IsException(u)) return JS_EXCEPTION;
    if (JS_SetPrototype(ctx, u, proto) < 0) {
        JS_FreeValue(ctx, u);
        return JS_EXCEPTION;
    }
    return u;
}

static JSValue u8_subarray_proto(JSContext *ctx, JSValueConst src, size_t start, size_t end, JSValueConst proto) {
    JSValue ab = JS_UNDEFINED;
    size_t bo = 0, bl = 0;
    if (JS_GetTypedArrayType(src) == JS_TYPED_ARRAY_UINT8) {
        ab = JS_GetTypedArrayBuffer(ctx, src, &bo, &bl, NULL);
        if (JS_IsException(ab)) return JS_EXCEPTION;
    } else if (JS_GetArrayBuffer(ctx, &bl, src)) {
        ab = JS_DupValue(ctx, src);
    } else {
        return JS_HasException(ctx) ? JS_EXCEPTION : JS_ThrowTypeError(ctx, "Illegal invocation");
    }
    if (start > bl) start = bl;
    if (end < start) end = start;
    if (end > bl) end = bl;
    JSValue av[3] = { ab, JS_NewInt64(ctx, (int64_t)(bo + start)), JS_NewInt64(ctx, (int64_t)(end - start)) };
    JSValue view = JS_NewTypedArray(ctx, 3, av, JS_TYPED_ARRAY_UINT8);
    JS_FreeValue(ctx, ab);
    if (JS_IsException(view)) return JS_EXCEPTION;
    if (JS_SetPrototype(ctx, view, proto) < 0) {
        JS_FreeValue(ctx, view);
        return JS_EXCEPTION;
    }
    return view;
}

static bool decode_buf_str(JSContext *ctx, JSValueConst str_v, JSValueConst enc_v, uint8_t **out_buf, size_t *out_len) {
    *out_buf = NULL;
    *out_len = 0;
    int enc_id = parse_buf_enc(ctx, enc_v);
    if (enc_id < 0) return false;
    uint32_t dec_id = (uint32_t)enc_id;
    uint8_t *inp = NULL;
    size_t inp_len = 0;
    if (enc_id == (int)BUF_ENC_LATIN1 || enc_id == (int)BUF_ENC_ASCII) {
        dec_id = BUF_ENC_LATIN1_UTF16;
        if (!jam_web_str_to_utf16le(ctx, str_v, &inp, &inp_len)) return false;
    } else {
        if (!jam_web_str_to_usv(ctx, str_v, &inp, &inp_len, NULL, NULL)) return false;
    }
    uint8_t stack[256];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t dlen = 0;
    int32_t rc = jam_web_buf_decode(dec_id, safe_cp(inp, inp_len), inp_len, buf, cap, &dlen, 1);
    if (rc == WEB_RC_BUF_TOO_SMALL) {
        cap = (size_t)dlen;
        buf = (uint8_t *)js_malloc(ctx, cap > 0 ? cap : 1);
        if (!buf) {
            js_free(ctx, inp);
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        rc = jam_web_buf_decode(dec_id, safe_cp(inp, inp_len), inp_len, safe_mp(buf, cap), cap, &dlen, 1);
    }
    js_free(ctx, inp);
    if (rc != WEB_RC_OK) {
        if (buf != stack) js_free(ctx, buf);
        JS_ThrowInternalError(ctx, "Buffer decode failed");
        return false;
    }
    if (dlen > 0) {
        if (buf != stack) {
            *out_buf = buf;
            *out_len = (size_t)dlen;
            return true;
        }
        uint8_t *res = (uint8_t *)js_malloc(ctx, (size_t)dlen);
        if (!res) {
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        memcpy(res, buf, (size_t)dlen);
        *out_buf = res;
        *out_len = (size_t)dlen;
    } else if (buf != stack) {
        js_free(ctx, buf);
    }
    return true;
}

static JSValue buf_new_over_ab(JSContext *ctx, JSValueConst ab, JSValueConst off_v, JSValueConst len_v, JSValueConst proto) {
    /* Coerce user offset/length BEFORE re-reading live backing length (RAB resize TOCTOU). */
    bool has_off = !JS_IsUndefined(off_v);
    double of = 0.0, lf = 0.0;
    if (has_off && JS_ToFloat64(ctx, &of, off_v) != 0) return JS_EXCEPTION;
    bool has_len = !JS_IsUndefined(len_v);
    if (has_len && JS_ToFloat64(ctx, &lf, len_v) != 0) return JS_EXCEPTION;

    uint8_t *ap = NULL;
    size_t cur_ab_len = 0;
    int rc = jam_web_extract_buf(ctx, ab, 2, &ap, &cur_ab_len);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc != 0) return JS_ThrowTypeError(ctx, "Cannot construct Buffer on detached ArrayBuffer");

    size_t off = 0;
    if (has_off && !isnan(of)) {
        if (!(of >= 0.0 && of <= (double)cur_ab_len)) {
            return JS_ThrowRangeError(ctx, "Start offset is outside the bounds of the buffer");
        }
        off = (size_t)of;
    }
    size_t len = cur_ab_len - off;
    if (has_len) {
        if (!(lf >= 0.0 && lf <= (double)(cur_ab_len - off))) {
            return JS_ThrowRangeError(ctx, "Invalid typed array length");
        }
        len = (size_t)lf;
    }
    return u8_subarray_proto(ctx, ab, off, off + len, proto);
}

static JSValue buf_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    JSValue proto = jam_web_resolve_subclass_proto(ctx, new_target, GID_BUFFER);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    if (argc == 0) {
        JSValue u = new_u8_zero_with_proto(ctx, 0, proto);
        JS_FreeValue(ctx, proto);
        return u;
    }
    if (JS_IsNumber(argv[0])) {
        size_t n = 0;
        if (!check_buf_size(ctx, argv[0], &n)) { JS_FreeValue(ctx, proto); return JS_EXCEPTION; }
        JSValue u = new_u8_zero_with_proto(ctx, n, proto);
        JS_FreeValue(ctx, proto);
        return u;
    }
    uint8_t *p = NULL;
    size_t l = 0;
    int ab_rc = jam_web_extract_buf(ctx, argv[0], 2, &p, &l);
    if (JS_HasException(ctx)) { JS_FreeValue(ctx, proto); return JS_EXCEPTION; }
    if (ab_rc == 0) {
        JSValue u = buf_new_over_ab(ctx, argv[0], argc >= 2 ? argv[1] : JS_UNDEFINED, argc >= 3 ? argv[2] : JS_UNDEFINED, proto);
        JS_FreeValue(ctx, proto);
        return u;
    }
    if (ab_rc == -4) {
        JS_FreeValue(ctx, proto);
        return JS_ThrowTypeError(ctx, "Cannot construct Buffer on detached ArrayBuffer");
    }
    int vw_rc = jam_web_extract_buf(ctx, argv[0], 3, &p, &l);
    if (JS_HasException(ctx)) { JS_FreeValue(ctx, proto); return JS_EXCEPTION; }
    if (vw_rc == 0) {
        JSValue u = new_u8_with_proto(ctx, p, l, proto);
        JS_FreeValue(ctx, proto);
        return u;
    }
    if (vw_rc == -4) {
        JSValue u = new_u8_zero_with_proto(ctx, 0, proto);
        JS_FreeValue(ctx, proto);
        return u;
    }
    size_t n = 0;
    if (!check_buf_size(ctx, argv[0], &n)) { JS_FreeValue(ctx, proto); return JS_EXCEPTION; }
    JSValue u = new_u8_zero_with_proto(ctx, n, proto);
    JS_FreeValue(ctx, proto);
    return u;
}

static JSValue buf_from(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JSValue proto = jam_web_get_cached_proto(ctx, GID_BUFFER);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    JSValueConst v1 = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JSValueConst v2 = argc >= 2 ? argv[1] : JS_UNDEFINED;
    JSValueConst v3 = argc >= 3 ? argv[2] : JS_UNDEFINED;

    if (JS_IsString(v1)) {
        uint8_t *dec = NULL;
        size_t dlen = 0;
        if (!decode_buf_str(ctx, v1, v2, &dec, &dlen)) { JS_FreeValue(ctx, proto); return JS_EXCEPTION; }
        JSValue u = new_u8_with_proto(ctx, dec, dlen, proto);
        js_free(ctx, dec);
        JS_FreeValue(ctx, proto);
        return u;
    }
    uint8_t *p = NULL;
    size_t l = 0;
    int ab_rc = jam_web_extract_buf(ctx, v1, 2, &p, &l);
    if (JS_HasException(ctx)) { JS_FreeValue(ctx, proto); return JS_EXCEPTION; }
    if (ab_rc == 0) {
        JSValue u = buf_new_over_ab(ctx, v1, v2, v3, proto);
        JS_FreeValue(ctx, proto);
        return u;
    }
    if (ab_rc == -4) {
        JS_FreeValue(ctx, proto);
        return JS_ThrowTypeError(ctx, "Cannot construct Buffer on detached ArrayBuffer");
    }
    int vw_rc = jam_web_extract_buf(ctx, v1, 3, &p, &l);
    if (JS_HasException(ctx)) { JS_FreeValue(ctx, proto); return JS_EXCEPTION; }
    if (vw_rc == 0) {
        JSValue u = new_u8_with_proto(ctx, p, l, proto);
        JS_FreeValue(ctx, proto);
        return u;
    }
    if (vw_rc == -4) {
        JS_FreeValue(ctx, proto);
        return JS_ThrowTypeError(ctx, "Cannot construct Buffer on detached ArrayBuffer");
    }
    if (JS_IsArray(v1) || (JS_IsObject(v1) && !JS_IsFunction(ctx, v1))) {
        JSValue lv = JS_GetPropertyStr(ctx, v1, "length");
        if (JS_IsException(lv)) { JS_FreeValue(ctx, proto); return JS_EXCEPTION; }
        if (JS_IsNumber(lv)) {
            size_t n = 0;
            bool ok_sz = check_buf_size(ctx, lv, &n);
            JS_FreeValue(ctx, lv);
            if (!ok_sz) { JS_FreeValue(ctx, proto); return JS_EXCEPTION; }
            JSValue out = new_u8_zero_with_proto(ctx, n, proto);
            JS_FreeValue(ctx, proto);
            if (JS_IsException(out)) return JS_EXCEPTION;
            uint8_t *dst = NULL;
            size_t dlen = 0;
            if (jam_web_extract_buf(ctx, out, 1, &dst, &dlen) != 0) return out;
            for (size_t i = 0; i < n; i++) {
                JSValue ev = JS_GetPropertyUint32(ctx, v1, (uint32_t)i);
                if (JS_IsException(ev)) { JS_FreeValue(ctx, out); return JS_EXCEPTION; }
                double ef = 0.0;
                int rf = JS_ToFloat64(ctx, &ef, ev);
                JS_FreeValue(ctx, ev);
                if (rf != 0) { JS_FreeValue(ctx, out); return JS_EXCEPTION; }
                dst[i] = f64_to_u8(ef);
            }
            return out;
        }
        JS_FreeValue(ctx, lv);
    }
    JS_FreeValue(ctx, proto);
    return JS_ThrowTypeError(ctx, "The first argument must be a string, Buffer, ArrayBuffer, or Array");
}

static void fill_bytes_pattern(uint8_t *dst, size_t total, const uint8_t *pat, size_t plen) {
    if (total == 0 || plen == 0) return;
    if (plen == 1) {
        memset(dst, pat[0], total);
        return;
    }
    size_t off = 0;
    while (off < total) {
        size_t take = total - off < plen ? total - off : plen;
        memcpy(dst + off, pat, take);
        off += take;
    }
}

static JSValue buf_alloc(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    (void)this_val;
    size_t n = 0;
    if (!check_buf_size(ctx, argc >= 1 ? argv[0] : JS_UNDEFINED, &n)) return JS_EXCEPTION;
    JSValue proto = jam_web_get_cached_proto(ctx, GID_BUFFER);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    JSValue b = new_u8_zero_with_proto(ctx, n, proto);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(b)) return JS_EXCEPTION;
    if (magic == 0 && argc >= 2 && !JS_IsUndefined(argv[1]) && n > 0) {
        uint8_t *dst = NULL;
        size_t dlen = 0;
        if (jam_web_extract_buf(ctx, b, 1, &dst, &dlen) != 0) return b;
        if (JS_IsNumber(argv[1])) {
            double nf = 0.0;
            if (JS_ToFloat64(ctx, &nf, argv[1]) != 0) { JS_FreeValue(ctx, b); return JS_EXCEPTION; }
            memset(dst, f64_to_u8(nf), n);
        } else {
            uint8_t *vp = NULL;
            size_t vlen = 0;
            int vrc = jam_web_extract_buf(ctx, argv[1], 3, &vp, &vlen);
            if (JS_HasException(ctx)) { JS_FreeValue(ctx, b); return JS_EXCEPTION; }
            if (vrc == 0) {
                fill_bytes_pattern(dst, n, vp, vlen);
            } else if (vrc != -4) {
                uint8_t *pat = NULL;
                size_t plen = 0;
                if (!decode_buf_str(ctx, argv[1], argc >= 3 ? argv[2] : JS_UNDEFINED, &pat, &plen)) {
                    JS_FreeValue(ctx, b);
                    return JS_EXCEPTION;
                }
                fill_bytes_pattern(dst, n, pat, plen);
                js_free(ctx, pat);
            }
        }
    }
    return b;
}

static JSValue buf_is_buffer(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JSValueConst v1 = argc >= 1 ? argv[0] : JS_UNDEFINED;
    if (JS_GetTypedArrayType(v1) != JS_TYPED_ARRAY_UINT8) return JS_FALSE;
    JSValue want_proto = jam_web_get_cached_proto(ctx, GID_BUFFER);
    if (JS_IsException(want_proto)) return JS_EXCEPTION;
    JSValue cur = JS_GetPrototype(ctx, v1);
    bool match = false;
    for (int depth = 0; depth < 64 && JS_IsObject(cur); depth++) {
        if (JS_VALUE_GET_TAG(cur) == JS_VALUE_GET_TAG(want_proto) &&
            JS_VALUE_GET_PTR(cur) == JS_VALUE_GET_PTR(want_proto)) {
            match = true;
            break;
        }
        JSValue next = JS_GetPrototype(ctx, cur);
        JS_FreeValue(ctx, cur);
        if (JS_IsException(next)) {
            JS_FreeValue(ctx, want_proto);
            return JS_EXCEPTION;
        }
        cur = next;
    }
    JS_FreeValue(ctx, cur);
    JS_FreeValue(ctx, want_proto);
    return JS_NewBool(ctx, match);
}

static JSValue buf_byte_length(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JSValueConst v1 = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JSValueConst v2 = argc >= 2 ? argv[1] : JS_UNDEFINED;
    uint8_t *p = NULL;
    size_t l = 0;
    int rc = jam_web_extract_buf(ctx, v1, 0, &p, &l);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc == 0) return JS_NewInt64(ctx, (int64_t)l);
    if (rc == -4) return JS_NewInt32(ctx, 0);
    uint8_t *dec = NULL;
    size_t dlen = 0;
    if (!decode_buf_str(ctx, v1, v2, &dec, &dlen)) return JS_EXCEPTION;
    js_free(ctx, dec);
    return JS_NewInt64(ctx, (int64_t)dlen);
}

static JSValue buf_concat(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JSValueConst list = argc >= 1 ? argv[0] : JS_UNDEFINED;
    if (!JS_IsArray(list)) return JS_ThrowTypeError(ctx, "The \"list\" argument must be an instance of Array");
    JSValue lv = JS_GetPropertyStr(ctx, list, "length");
    if (JS_IsException(lv)) return JS_EXCEPTION;
    double lf = 0.0;
    if (JS_ToFloat64(ctx, &lf, lv) != 0) { JS_FreeValue(ctx, lv); return JS_EXCEPTION; }
    JS_FreeValue(ctx, lv);
    if (lf > 2147483647.0) return JS_ThrowRangeError(ctx, "The value of \"length\" is out of range");
    size_t count = lf >= 0.0 ? (size_t)lf : 0;

    bool has_total = argc >= 2 && !JS_IsUndefined(argv[1]);
    size_t target_total = 0;
    if (has_total && !check_buf_size(ctx, argv[1], &target_total)) return JS_EXCEPTION;

    typedef struct { uint8_t *ptr; size_t len; } Chunk;
    Chunk *chunks = NULL;
    size_t n_chunks = 0;
    size_t c_cap = 0;
    size_t sum = 0;
    if (has_total && target_total == 0) count = 0;
    for (size_t i = 0; i < count; i++) {
        if (has_total && sum >= target_total) break;
        JSValue item = JS_GetPropertyUint32(ctx, list, (uint32_t)i);
        if (JS_IsException(item)) goto fail;
        uint8_t *ip = NULL;
        size_t il = 0;
        int rc = jam_web_extract_buf(ctx, item, 1, &ip, &il);
        if (JS_HasException(ctx)) { JS_FreeValue(ctx, item); goto fail; }
        if (rc == -3) {
            JS_FreeValue(ctx, item);
            JS_ThrowTypeError(ctx, "list elements must be Uint8Array");
            goto fail;
        }
        size_t take = il;
        if (has_total && take > target_total - sum) take = target_total - sum;
        if (!has_total && take > 2147483647u - sum) {
            JS_FreeValue(ctx, item);
            JS_ThrowRangeError(ctx, "The value of \"size\" is out of range");
            goto fail;
        }
        if (take > 0) {
            if (n_chunks == c_cap) {
                size_t next_cap = c_cap == 0 ? 8 : c_cap * 2;
                if (next_cap < c_cap || next_cap > SIZE_MAX / sizeof(Chunk)) {
                    JS_FreeValue(ctx, item);
                    JS_ThrowOutOfMemory(ctx);
                    goto fail;
                }
                Chunk *grown = (Chunk *)js_realloc(ctx, chunks, next_cap * sizeof(Chunk));
                if (!grown) {
                    JS_FreeValue(ctx, item);
                    JS_ThrowOutOfMemory(ctx);
                    goto fail;
                }
                chunks = grown;
                c_cap = next_cap;
            }
            uint8_t *cp = (uint8_t *)js_malloc(ctx, take);
            if (!cp) { JS_FreeValue(ctx, item); JS_ThrowOutOfMemory(ctx); goto fail; }
            memcpy(cp, ip, take);
            chunks[n_chunks].ptr = cp;
            chunks[n_chunks].len = take;
            n_chunks++;
            sum += take;
        }
        JS_FreeValue(ctx, item);
    }
    size_t final_len = has_total ? target_total : sum;
    JSValue proto = jam_web_get_cached_proto(ctx, GID_BUFFER);
    if (JS_IsException(proto)) goto fail;
    JSValue out = new_u8_zero_with_proto(ctx, final_len, proto);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(out)) goto fail;
    if (final_len > 0) {
        uint8_t *dst = NULL;
        size_t dlen = 0;
        if (jam_web_extract_buf(ctx, out, 1, &dst, &dlen) == 0) {
            size_t off = 0;
            for (size_t i = 0; i < n_chunks; i++) {
                memcpy(dst + off, chunks[i].ptr, chunks[i].len);
                off += chunks[i].len;
            }
        }
    }
    for (size_t i = 0; i < n_chunks; i++) js_free(ctx, chunks[i].ptr);
    js_free(ctx, chunks);
    return out;
fail:
    for (size_t i = 0; i < n_chunks; i++) js_free(ctx, chunks[i].ptr);
    js_free(ctx, chunks);
    return JS_EXCEPTION;
}

static int buf_compare_impl(JSContext *ctx, JSValueConst a, JSValueConst b, int *out_cmp) {
    uint8_t *pa = NULL, *pb = NULL;
    size_t la = 0, lb = 0;
    int ra = jam_web_extract_buf(ctx, a, 1, &pa, &la);
    if (JS_HasException(ctx)) return -1;
    int rb = jam_web_extract_buf(ctx, b, 1, &pb, &lb);
    if (JS_HasException(ctx)) return -1;
    if (ra == -3 || rb == -3) {
        JS_ThrowTypeError(ctx, "The \"buf1\" and \"buf2\" arguments must be instances of Buffer or Uint8Array");
        return -1;
    }
    size_t n = la < lb ? la : lb;
    if (n > 0) {
        int c = memcmp(pa, pb, n);
        if (c != 0) { *out_cmp = c < 0 ? -1 : 1; return 0; }
    }
    *out_cmp = la < lb ? -1 : (la > lb ? 1 : 0);
    return 0;
}

static JSValue buf_compare_static(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    int c = 0;
    if (buf_compare_impl(ctx, argc >= 1 ? argv[0] : JS_UNDEFINED, argc >= 2 ? argv[1] : JS_UNDEFINED, &c) < 0) return JS_EXCEPTION;
    return JS_NewInt32(ctx, c);
}

static JSValue buf_to_string(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    /* Brand check -> encoding -> start/end -> extract live bytes (re-entrancy safe). */
    uint8_t *p0 = NULL;
    size_t len0 = 0;
    int rc0 = jam_web_extract_buf(ctx, this_val, 1, &p0, &len0);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc0 == -3) return JS_ThrowTypeError(ctx, "Illegal invocation");

    int enc_id = parse_buf_enc(ctx, argc >= 1 ? argv[0] : JS_UNDEFINED);
    if (enc_id < 0) return JS_EXCEPTION;
    size_t s = 0, e = len0;
    if (!clamp_buf_idx(ctx, argc >= 2 ? argv[1] : JS_UNDEFINED, 0, len0, &s) ||
        !clamp_buf_idx(ctx, argc >= 3 ? argv[2] : JS_UNDEFINED, len0, len0, &e)) {
        return JS_EXCEPTION;
    }
    uint8_t *raw = NULL;
    size_t live_len = 0;
    int rc1 = jam_web_extract_buf(ctx, this_val, 1, &raw, &live_len);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc1 != 0) live_len = 0;
    if (s > live_len) s = live_len;
    if (e > live_len) e = live_len;
    if (e <= s) return JS_NewString(ctx, "");

    const uint8_t *sub = raw + s;
    size_t sub_len = e - s;
    uint8_t stack[256];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t out_len = 0;
    int32_t rc = jam_web_buf_encode((uint32_t)enc_id, sub, sub_len, buf, cap, &out_len, 1);
    if (rc == WEB_RC_BUF_TOO_SMALL) {
        cap = (size_t)out_len;
        buf = (uint8_t *)js_malloc(ctx, cap > 0 ? cap : 1);
        if (!buf) return JS_ThrowOutOfMemory(ctx);
        rc = jam_web_buf_encode((uint32_t)enc_id, sub, sub_len, safe_mp(buf, cap), cap, &out_len, 1);
    }
    JSValue ret = (rc == WEB_RC_OK)
        ? JS_NewStringLen(ctx, out_len > 0 ? (const char *)buf : "", (size_t)out_len)
        : JS_ThrowInternalError(ctx, "Buffer.toString failed");
    if (buf != stack) js_free(ctx, buf);
    return ret;
}

static JSValue buf_equals(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    int c = 0;
    if (buf_compare_impl(ctx, this_val, argc >= 1 ? argv[0] : JS_UNDEFINED, &c) < 0) return JS_EXCEPTION;
    return JS_NewBool(ctx, c == 0);
}

static JSValue buf_compare(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    int c = 0;
    if (buf_compare_impl(ctx, this_val, argc >= 1 ? argv[0] : JS_UNDEFINED, &c) < 0) return JS_EXCEPTION;
    return JS_NewInt32(ctx, c);
}

static JSValue buf_subarray(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    uint8_t *p = NULL;
    size_t len = 0;
    int rc = jam_web_extract_buf(ctx, this_val, 1, &p, &len);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc == -3) return JS_ThrowTypeError(ctx, "Illegal invocation");
    size_t s = 0, e = len;
    if (argc >= 1 && !JS_IsUndefined(argv[0])) {
        double sf = 0.0;
        if (JS_ToFloat64(ctx, &sf, argv[0]) != 0) return JS_EXCEPTION;
        s = buf_subarray_idx(sf, len);
    }
    if (argc >= 2 && !JS_IsUndefined(argv[1])) {
        double ef = 0.0;
        if (JS_ToFloat64(ctx, &ef, argv[1]) != 0) return JS_EXCEPTION;
        e = buf_subarray_idx(ef, len);
    }
    JSValue proto = jam_web_get_cached_proto(ctx, GID_BUFFER);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    JSValue view = u8_subarray_proto(ctx, this_val, s, e > s ? e : s, proto);
    JS_FreeValue(ctx, proto);
    return view;
}

static const JSCFunctionListEntry kBufCtor[] = {
    JS_CFUNC_DEF("from", 1, buf_from),
    { "alloc",       JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE, JS_DEF_CFUNC, 0, { .func = { 1, JS_CFUNC_generic_magic, { .generic_magic = buf_alloc } } } },
    { "allocUnsafe", JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE, JS_DEF_CFUNC, 1, { .func = { 1, JS_CFUNC_generic_magic, { .generic_magic = buf_alloc } } } },
    JS_CFUNC_DEF("isBuffer", 1, buf_is_buffer),
    JS_CFUNC_DEF("byteLength", 1, buf_byte_length),
    JS_CFUNC_DEF("concat", 1, buf_concat),
    JS_CFUNC_DEF("compare", 2, buf_compare_static),
};

static const JSCFunctionListEntry kBufProto[] = {
    JS_CFUNC_DEF2("toString", 0, buf_to_string, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("equals", 1, buf_equals, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("compare", 1, buf_compare, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("subarray", 0, buf_subarray, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("slice", 0, buf_subarray, JS_PROP_C_W_E),
};

JSValue jam_web_build_buffer(JSContext *ctx, JamWebCtx *wc) {
    return jam_web_build_class_ctor(ctx, "Buffer", 0, buf_ctor, wc->u8_ctor, wc->u8_proto,
                            kBufProto, sizeof(kBufProto) / sizeof(kBufProto[0]),
                            kBufCtor, sizeof(kBufCtor) / sizeof(kBufCtor[0]));
}

