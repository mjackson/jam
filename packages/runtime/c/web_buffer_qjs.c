#include "node_qjs_internal.h"

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define BUF_MAX_LEN  2147483647u
#define BUF_POOL_SZ  8192u

/* ============================================================================
 * Error & formatting helpers (exact Node.js ERR_* codes & messages)
 * ============================================================================ */

static void fmt_with_underscores(const char *s, size_t n, char *out, size_t cap) {
    size_t pos = 0;
    size_t start = 0;
    if (n > 0 && (s[0] == '-' || s[0] == '+') && pos + 1u < cap) {
        out[pos++] = s[0];
        start = 1;
    }
    size_t digits = 0;
    for (size_t i = start; i < n && s[i] >= '0' && s[i] <= '9'; i++) digits++;
    for (size_t i = start; i < start + digits && pos + 1u < cap; i++) {
        size_t rem = (start + digits) - i;
        if (i > start && digits > 4u && (rem % 3u) == 0u && pos + 1u < cap) {
            out[pos++] = '_';
        }
        out[pos++] = s[i];
    }
    for (size_t i = start + digits; i < n && pos + 1u < cap; i++) {
        out[pos++] = s[i];
    }
    out[pos] = '\0';
}

static void fmt_js_val_short(JSContext *ctx, JSValueConst v, char *out, size_t cap) {
    if (JS_IsUndefined(v)) { (void)snprintf(out, cap, "undefined"); return; }
    if (JS_IsNull(v)) { (void)snprintf(out, cap, "null"); return; }
    if (JS_IsBool(v)) { (void)snprintf(out, cap, "%s", JS_ToBool(ctx, v) ? "true" : "false"); return; }
    if (JS_IsBigInt(v)) {
        JSValue sv = JS_ToString(ctx, v);
        if (!JS_IsException(sv)) {
            size_t sl = 0;
            const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs) {
                char tmp[160];
                fmt_with_underscores(cs, sl, tmp, sizeof(tmp));
                (void)snprintf(out, cap, "%sn", tmp);
                JS_FreeCString(ctx, cs);
            } else {
                jam_node_clear_pending_exception(ctx);
                (void)snprintf(out, cap, "0n");
            }
            JS_FreeValue(ctx, sv);
        } else {
            jam_node_clear_pending_exception(ctx);
            (void)snprintf(out, cap, "0n");
        }
        return;
    }
    if (JS_IsNumber(v)) {
        double d = 0.0;
        if (JS_ToFloat64(ctx, &d, v) == 0 && d == 0.0 && signbit(d)) {
            (void)snprintf(out, cap, "-0");
            return;
        }
        JSValue sv = JS_ToString(ctx, v);
        if (!JS_IsException(sv)) {
            const char *cs = JS_ToCString(ctx, sv);
            if (cs) { (void)snprintf(out, cap, "%s", cs); JS_FreeCString(ctx, cs); }
            else { jam_node_clear_pending_exception(ctx); (void)snprintf(out, cap, "NaN"); }
            JS_FreeValue(ctx, sv);
        } else {
            jam_node_clear_pending_exception(ctx);
            (void)snprintf(out, cap, "NaN");
        }
        return;
    }
    if (JS_IsString(v)) {
        const char *cs = JS_ToCString(ctx, v);
        if (cs) { (void)snprintf(out, cap, "'%.64s'", cs); JS_FreeCString(ctx, cs); }
        else { jam_node_clear_pending_exception(ctx); (void)snprintf(out, cap, "''"); }
        return;
    }
    (void)snprintf(out, cap, "Object");
}

static JSValue throw_buf_oor_range(JSContext *ctx, const char *name, const char *bounds, JSValueConst received) {
    char rbuf[192];
    char msg[512];
    fmt_js_val_short(ctx, received, rbuf, sizeof(rbuf));
    (void)snprintf(msg, sizeof(msg), "The value of \"%s\" is out of range. It must be %s. Received %s", name, bounds, rbuf);
    return jam_node_throw_err(ctx, JAM_NODE_ERR_RANGE, "ERR_OUT_OF_RANGE", msg);
}

static JSValue throw_buf_oor_int(JSContext *ctx, const char *name, JSValueConst received) {
    char rbuf[192];
    char msg[512];
    fmt_js_val_short(ctx, received, rbuf, sizeof(rbuf));
    (void)snprintf(msg, sizeof(msg), "The value of \"%s\" is out of range. It must be an integer. Received %s", name, rbuf);
    return jam_node_throw_err(ctx, JAM_NODE_ERR_RANGE, "ERR_OUT_OF_RANGE", msg);
}

static JSValue throw_buf_oob(JSContext *ctx, const char *msg) {
    return jam_node_throw_err(ctx, JAM_NODE_ERR_RANGE, "ERR_BUFFER_OUT_OF_BOUNDS", msg);
}

static JSValue throw_buf_invalid_arg_buf(JSContext *ctx, const char *name, JSValueConst actual) {
    return jam_node_throw_invalid_arg_type(ctx, name, "an instance of Buffer or Uint8Array", actual);
}

static JSValue throw_unknown_enc(JSContext *ctx, const char *enc) {
    char msg[256];
    (void)snprintf(msg, sizeof(msg), "Unknown encoding: %.200s", enc ? enc : "");
    return jam_node_throw_err(ctx, JAM_NODE_ERR_TYPE, "ERR_UNKNOWN_ENCODING", msg);
}

static void get_obj_ctor_name(JSContext *ctx, JSValueConst v, char *out, size_t cap) {
    out[0] = '\0';
    if (!JS_IsObject(v)) return;
    JSValue ctor = JS_GetPropertyStr(ctx, v, "constructor");
    if (JS_IsException(ctor)) { jam_node_clear_pending_exception(ctx); return; }
    if (is_obj_or_fn(ctx, ctor)) {
        JSValue nm = JS_GetPropertyStr(ctx, ctor, "name");
        if (!JS_IsException(nm) && JS_IsString(nm)) {
            const char *cs = JS_ToCString(ctx, nm);
            if (cs) { (void)snprintf(out, cap, "%s", cs); JS_FreeCString(ctx, cs); }
            else jam_node_clear_pending_exception(ctx);
        } else {
            jam_node_clear_pending_exception(ctx);
        }
        JS_FreeValue(ctx, nm);
    }
    JS_FreeValue(ctx, ctor);
}

/* ============================================================================
 * Encoding & validation helpers (pure Blood codecs)
 * ============================================================================ */

static int parse_buf_enc(JSContext *ctx, JSValueConst v) {
    if (JS_IsUndefined(v)) return 0;
    uint8_t *lbl = NULL;
    size_t lbl_len = 0;
    if (!jam_web_str_to_usv(ctx, v, &lbl, &lbl_len, NULL, NULL)) return -1;
    int32_t id = jam_web_buf_resolve_encoding(safe_cp(lbl, lbl_len), lbl_len);
    if (id < 0) {
        JSValue sv = JS_NewStringLen(ctx, lbl_len > 0 ? (const char *)lbl : "", lbl_len);
        const char *cs = JS_IsException(sv) ? NULL : JS_ToCString(ctx, sv);
        (void)throw_unknown_enc(ctx, cs ? cs : "");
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
        (void)jam_node_throw_invalid_arg_type(ctx, "size", "of type number", v);
        return false;
    }
    double n = 0.0;
    if (JS_ToFloat64(ctx, &n, v) != 0) return false;
    if (isnan(n) || !(n >= 0.0 && n <= (double)BUF_MAX_LEN)) {
        (void)throw_buf_oor_range(ctx, "size", ">= 0 and <= 2147483647", v);
        return false;
    }
    *out_sz = (size_t)n;
    return true;
}

static bool check_int_range(JSContext *ctx, JSValueConst v, const char *name, int64_t lo, int64_t hi, int64_t *out) {
    if (!JS_IsNumber(v)) {
        (void)jam_node_throw_invalid_arg_type(ctx, name, "of type number", v);
        return false;
    }
    double d = 0.0;
    if (JS_ToFloat64(ctx, &d, v) != 0) return false;
    if (isnan(d) || (isfinite(d) && floor(d) != d)) {
        (void)throw_buf_oor_int(ctx, name, v);
        return false;
    }
    if (!isfinite(d) || d < (double)lo || d > (double)hi) {
        char bbuf[96];
        (void)snprintf(bbuf, sizeof(bbuf), ">= %lld and <= %lld", (long long)lo, (long long)hi);
        (void)throw_buf_oor_range(ctx, name, bbuf, v);
        return false;
    }
    *out = (int64_t)d;
    return true;
}

static bool check_uint_offset(JSContext *ctx, JSValueConst v, size_t len, size_t byte_len, size_t *out) {
    if (JS_IsUndefined(v)) {
        if (byte_len > len) {
            (void)throw_buf_oob(ctx, "Attempt to access memory outside buffer bounds");
            return false;
        }
        *out = 0;
        return true;
    }
    if (!JS_IsNumber(v)) {
        (void)jam_node_throw_invalid_arg_type(ctx, "offset", "of type number", v);
        return false;
    }
    double d = 0.0;
    if (JS_ToFloat64(ctx, &d, v) != 0) return false;
    if (isnan(d) || (isfinite(d) && floor(d) != d)) {
        (void)throw_buf_oor_int(ctx, "offset", v);
        return false;
    }
    if (byte_len > len) {
        if (!isfinite(d) || d < 0.0) {
            char bbuf[96];
            (void)snprintf(bbuf, sizeof(bbuf), ">= 0 and <= %lld", (long long)len - (long long)byte_len);
            (void)throw_buf_oor_range(ctx, "offset", bbuf, v);
            return false;
        }
        (void)throw_buf_oob(ctx, "Attempt to access memory outside buffer bounds");
        return false;
    }
    size_t max_off = len - byte_len;
    if (!isfinite(d) || d < 0.0 || d > (double)max_off) {
        char bbuf[96];
        (void)snprintf(bbuf, sizeof(bbuf), ">= 0 and <= %zu", max_off);
        (void)throw_buf_oor_range(ctx, "offset", bbuf, v);
        return false;
    }
    *out = (size_t)d;
    return true;
}

static bool coerce_range_idx(JSContext *ctx, JSValueConst v, size_t def_val, size_t max_len, size_t *out) {
    if (JS_IsUndefined(v)) { *out = def_val; return true; }
    double n = 0.0;
    if (JS_ToFloat64(ctx, &n, v) != 0) return false;
    if (isnan(n)) { *out = 0; return true; }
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

static bool decode_buf_str_id(JSContext *ctx, JSValueConst str_v, int enc_id, uint8_t **out_buf, size_t *out_len) {
    *out_buf = NULL;
    *out_len = 0;
    uint32_t dec_id = (uint32_t)enc_id;
    uint8_t *inp = NULL;
    size_t inp_len = 0;
    if (enc_id == (int)BUF_ENC_LATIN1 || enc_id == (int)BUF_ENC_ASCII) {
        dec_id = BUF_ENC_LATIN1_UTF16;
        if (!jam_web_str_to_utf16le(ctx, str_v, &inp, &inp_len)) return false;
    } else if (enc_id == (int)BUF_ENC_UTF16LE) {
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
        if (!res) { JS_ThrowOutOfMemory(ctx); return false; }
        memcpy(res, buf, (size_t)dlen);
        *out_buf = res;
        *out_len = (size_t)dlen;
    } else if (buf != stack) {
        js_free(ctx, buf);
    }
    return true;
}

static bool decode_buf_str(JSContext *ctx, JSValueConst str_v, JSValueConst enc_v, uint8_t **out_buf, size_t *out_len) {
    int enc_id = parse_buf_enc(ctx, enc_v);
    if (enc_id < 0) return false;
    return decode_buf_str_id(ctx, str_v, enc_id, out_buf, out_len);
}

static JSValue encode_slice_to_js(JSContext *ctx, const uint8_t *sub, size_t sub_len, int enc_id) {
    if (sub_len == 0) return JS_NewString(ctx, "");
    if (enc_id == (int)BUF_ENC_UTF16LE) {
        size_t units = sub_len / 2u;
        if (units == 0) return JS_NewString(ctx, "");
        uint16_t stack[128];
        uint16_t *ubuf = units <= 128u ? stack : (uint16_t *)js_malloc(ctx, units * sizeof(uint16_t));
        if (!ubuf) return JS_ThrowOutOfMemory(ctx);
        for (size_t i = 0; i < units; i++) {
            ubuf[i] = (uint16_t)((uint16_t)sub[i * 2u] | ((uint16_t)sub[i * 2u + 1u] << 8));
        }
        JSValue ret = JS_NewStringUTF16(ctx, ubuf, units);
        if (ubuf != stack) js_free(ctx, ubuf);
        return ret;
    }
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

/* ============================================================================
 * Constructors & static methods
 * ============================================================================ */

static JSValue buf_new_over_ab(JSContext *ctx, JSValueConst ab, JSValueConst off_v, JSValueConst len_v, JSValueConst proto) {
    bool has_off = !JS_IsUndefined(off_v);
    double of = 0.0;
    if (has_off && JS_ToFloat64(ctx, &of, off_v) != 0) return JS_EXCEPTION;
    bool has_len = !JS_IsUndefined(len_v);
    double lf = 0.0;
    if (has_len && JS_ToFloat64(ctx, &lf, len_v) != 0) return JS_EXCEPTION;

    uint8_t *ap = NULL;
    size_t cur_ab_len = 0;
    int rc = jam_web_extract_buf(ctx, ab, 2, &ap, &cur_ab_len);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc != 0) return JS_ThrowTypeError(ctx, "Cannot construct Buffer on detached ArrayBuffer");

    size_t off = 0;
    if (has_off && !isnan(of)) {
        if (isinf(of) || of < 0.0 || of > (double)cur_ab_len) {
            return throw_buf_oob(ctx, "\"offset\" is outside of buffer bounds");
        }
        off = (size_t)of;
    }
    size_t len = cur_ab_len - off;
    if (has_len) {
        if (isnan(lf)) {
            len = 0;
        } else if (isinf(lf) || lf < 0.0 || lf > (double)(cur_ab_len - off)) {
            return throw_buf_oob(ctx, "\"length\" is outside of buffer bounds");
        } else {
            len = (size_t)lf;
        }
    }
    if (!has_len) {
        JSValue av[2] = { JS_DupValue(ctx, ab), JS_NewInt64(ctx, (int64_t)off) };
        JSValue view = JS_NewTypedArray(ctx, 2, av, JS_TYPED_ARRAY_UINT8);
        JS_FreeValue(ctx, av[0]);
        JS_FreeValue(ctx, av[1]);
        if (JS_IsException(view)) return JS_EXCEPTION;
        if (JS_SetPrototype(ctx, view, proto) < 0) {
            JS_FreeValue(ctx, view);
            return JS_EXCEPTION;
        }
        return view;
    }
    return u8_subarray_proto(ctx, ab, off, off + len, proto);
}

static JSValue buf_from_array_like(JSContext *ctx, JSValueConst v1, JSValueConst proto) {
    JSValue data_src = v1;
    JSValue type_v = JS_GetPropertyStr(ctx, v1, "type");
    if (JS_IsException(type_v)) return JS_EXCEPTION;
    bool is_buf_json = false;
    if (JS_IsString(type_v)) {
        const char *ts = JS_ToCString(ctx, type_v);
        if (ts && strcmp(ts, "Buffer") == 0) is_buf_json = true;
        if (ts) JS_FreeCString(ctx, ts);
        else jam_node_clear_pending_exception(ctx);
    }
    JS_FreeValue(ctx, type_v);

    JSValue data_v = JS_UNDEFINED;
    if (is_buf_json) {
        data_v = JS_GetPropertyStr(ctx, v1, "data");
        if (JS_IsException(data_v)) return JS_EXCEPTION;
        if (JS_IsArray(data_v)) data_src = data_v;
    }

    JSValue lv = JS_GetPropertyStr(ctx, data_src, "length");
    if (JS_IsException(lv)) { JS_FreeValue(ctx, data_v); return JS_EXCEPTION; }
    if (JS_IsUndefined(lv)) {
        JS_FreeValue(ctx, lv);
        JS_FreeValue(ctx, data_v);
        /* Buffer.from({ buffer: sab }) / non-array-like plain object -> empty Buffer if `buffer` or `type==='Buffer'`. */
        JSValue has_b = JS_GetPropertyStr(ctx, v1, "buffer");
        bool ok_empty = !JS_IsException(has_b) && !JS_IsUndefined(has_b);
        jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, has_b);
        if (ok_empty) {
            return new_u8_zero_with_proto(ctx, 0, proto);
        }
        char cname[128];
        get_obj_ctor_name(ctx, v1, cname, sizeof(cname));
        char msg[256];
        (void)snprintf(
            msg, sizeof(msg),
            "The first argument must be of type string or an instance of Buffer, ArrayBuffer, or Array or an Array-like Object. Received an instance of %s",
            cname[0] ? cname : "Object"
        );
        return jam_node_throw_err(ctx, JAM_NODE_ERR_TYPE, "ERR_INVALID_ARG_TYPE", msg);
    }
    double lf = 0.0;
    if (JS_ToFloat64(ctx, &lf, lv) != 0) {
        JS_FreeValue(ctx, lv);
        JS_FreeValue(ctx, data_v);
        return JS_EXCEPTION;
    }
    JS_FreeValue(ctx, lv);
    if (isnan(lf) || lf <= 0.0) {
        JS_FreeValue(ctx, data_v);
        return new_u8_zero_with_proto(ctx, 0, proto);
    }
    if (!isfinite(lf) || lf > (double)BUF_MAX_LEN) {
        JS_FreeValue(ctx, data_v);
        return jam_node_throw_err(ctx, JAM_NODE_ERR_RANGE, "ERR_OUT_OF_RANGE", "The value of \"size\" is out of range.");
    }
    size_t n = (size_t)lf;
    JSValue out = new_u8_zero_with_proto(ctx, n, proto);
    if (JS_IsException(out)) { JS_FreeValue(ctx, data_v); return JS_EXCEPTION; }
    uint8_t *dst = NULL;
    size_t dlen = 0;
    if (jam_web_extract_buf(ctx, out, 1, &dst, &dlen) != 0) {
        JS_FreeValue(ctx, data_v);
        return out;
    }
    for (size_t i = 0; i < n; i++) {
        JSValue ev = JS_GetPropertyUint32(ctx, data_src, (uint32_t)i);
        if (JS_IsException(ev)) { JS_FreeValue(ctx, out); JS_FreeValue(ctx, data_v); return JS_EXCEPTION; }
        double ef = 0.0;
        int rf = JS_ToFloat64(ctx, &ef, ev);
        JS_FreeValue(ctx, ev);
        if (rf != 0) { JS_FreeValue(ctx, out); JS_FreeValue(ctx, data_v); return JS_EXCEPTION; }
        dst[i] = f64_to_u8(ef);
    }
    JS_FreeValue(ctx, data_v);
    return out;
}

static JSValue buf_from_impl(JSContext *ctx, int argc, JSValueConst *argv, JSValueConst proto) {
    JSValueConst v1 = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JSValueConst v2 = argc >= 2 ? argv[1] : JS_UNDEFINED;
    JSValueConst v3 = argc >= 3 ? argv[2] : JS_UNDEFINED;

    if (JS_IsString(v1)) {
        uint8_t *dec = NULL;
        size_t dlen = 0;
        if (!decode_buf_str(ctx, v1, v2, &dec, &dlen)) return JS_EXCEPTION;
        JSValue u = new_u8_with_proto(ctx, dec, dlen, proto);
        js_free(ctx, dec);
        return u;
    }
    uint8_t *p = NULL;
    size_t l = 0;
    int ab_rc = jam_web_extract_buf(ctx, v1, 2, &p, &l);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (ab_rc == 0) {
        return buf_new_over_ab(ctx, v1, v2, v3, proto);
    }
    if (ab_rc == -4) {
        return JS_ThrowTypeError(ctx, "Cannot construct Buffer on detached ArrayBuffer");
    }
    int vw_rc = jam_web_extract_buf(ctx, v1, 3, &p, &l);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (vw_rc == 0) {
        return new_u8_with_proto(ctx, p, l, proto);
    }
    if (vw_rc == -4) {
        return JS_ThrowTypeError(ctx, "Cannot construct Buffer on detached ArrayBuffer");
    }
    if (JS_IsArray(v1) || (JS_IsObject(v1) && !JS_IsFunction(ctx, v1))) {
        return buf_from_array_like(ctx, v1, proto);
    }
    return jam_node_throw_invalid_arg_type(
        ctx, "string",
        "of type string",
        v1
    );
}

static JSValue buf_ctor_or_call(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    JSValue proto = JS_IsUndefined(new_target)
        ? jam_web_get_cached_proto(ctx, GID_BUFFER)
        : jam_web_resolve_subclass_proto(ctx, new_target, GID_BUFFER);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    if (argc == 0) {
        JSValue u = new_u8_zero_with_proto(ctx, 0, proto);
        JS_FreeValue(ctx, proto);
        return u;
    }
    if (argc >= 2 && JS_IsString(argv[1]) && !JS_IsString(argv[0])) {
        JS_FreeValue(ctx, proto);
        return jam_node_throw_invalid_arg_type(ctx, "string", "of type string", argv[0]);
    }
    if (JS_IsNumber(argv[0])) {
        size_t n = 0;
        if (!check_buf_size(ctx, argv[0], &n)) { JS_FreeValue(ctx, proto); return JS_EXCEPTION; }
        JSValue u = new_u8_zero_with_proto(ctx, n, proto);
        JS_FreeValue(ctx, proto);
        return u;
    }
    JSValue u = buf_from_impl(ctx, argc, argv, proto);
    JS_FreeValue(ctx, proto);
    return u;
}

static JSValue buf_from(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JSValue proto = jam_web_get_cached_proto(ctx, GID_BUFFER);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    JSValue u = buf_from_impl(ctx, argc, argv, proto);
    JS_FreeValue(ctx, proto);
    return u;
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

static JSValue buf_is_encoding(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !JS_IsString(argv[0])) return JS_FALSE;
    uint8_t *lbl = NULL;
    size_t lbl_len = 0;
    if (!jam_web_str_to_usv(ctx, argv[0], &lbl, &lbl_len, NULL, NULL)) {
        jam_node_clear_pending_exception(ctx);
        return JS_FALSE;
    }
    int32_t id = jam_web_buf_resolve_encoding(safe_cp(lbl, lbl_len), lbl_len);
    js_free(ctx, lbl);
    return JS_NewBool(ctx, id >= 0);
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
        if (JS_IsException(next)) { JS_FreeValue(ctx, want_proto); return JS_EXCEPTION; }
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
    if (!JS_IsString(v1)) {
        return jam_node_throw_invalid_arg_type(ctx, "string", "of type string or an instance of Buffer or ArrayBuffer", v1);
    }
    uint8_t *dec = NULL;
    size_t dlen = 0;
    if (!decode_buf_str(ctx, v1, v2, &dec, &dlen)) return JS_EXCEPTION;
    js_free(ctx, dec);
    return JS_NewInt64(ctx, (int64_t)dlen);
}

static JSValue buf_string_length(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) {
        return jam_node_throw_invalid_arg_type(ctx, "buf", "an instance of Buffer, TypedArray, or ArrayBuffer", JS_UNDEFINED);
    }
    if (JS_IsDataView(argv[0])) {
        return jam_node_throw_invalid_arg_type(ctx, "buf", "an instance of Buffer, TypedArray, or ArrayBuffer", argv[0]);
    }
    uint8_t *p = NULL;
    size_t len = 0;
    int rc = jam_web_extract_buf(ctx, argv[0], 0, &p, &len);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc == -3) {
        return jam_node_throw_invalid_arg_type(ctx, "buf", "an instance of Buffer, TypedArray, or ArrayBuffer", argv[0]);
    }
    int enc_id = 0;
    if (argc >= 2 && !JS_IsUndefined(argv[1])) {
        if (!JS_IsString(argv[1])) {
            return jam_node_throw_invalid_arg_type(ctx, "encoding", "of type string", argv[1]);
        }
        enc_id = parse_buf_enc(ctx, argv[1]);
        if (enc_id < 0) return JS_EXCEPTION;
    }
    if (rc == -4 || len == 0) return JS_NewInt32(ctx, 0);

    if (enc_id == 1 /* hex */) return JS_NewInt64(ctx, (int64_t)(len * 2u));
    if (enc_id == 2 /* base64 */) return JS_NewInt64(ctx, (int64_t)(((len + 2u) / 3u) * 4u));
    if (enc_id == 3 /* base64url */) {
        size_t full = (len / 3u) * 4u;
        size_t rem = len % 3u;
        return JS_NewInt64(ctx, (int64_t)(full + (rem == 0 ? 0u : rem + 1u)));
    }
    if (enc_id == 4 /* latin1 */ || enc_id == 5 /* ascii */) return JS_NewInt64(ctx, (int64_t)len);
    if (enc_id == 7 /* utf16le */) return JS_NewInt64(ctx, (int64_t)(len / 2u));

    /* UTF-8: count JS UTF-16 code units matching Buffer#toString('utf8').length */
    size_t cu = 0;
    size_t i = 0;
    while (i < len) {
        uint8_t b0 = p[i];
        if (b0 < 0x80u) { cu++; i++; continue; }
        if (b0 >= 0xC2u && b0 <= 0xDFu && i + 1u < len && (p[i + 1u] & 0xC0u) == 0x80u) {
            cu++; i += 2u; continue;
        }
        if (b0 >= 0xE0u && b0 <= 0xEFu) {
            if (i + 1u < len && (p[i + 1u] & 0xC0u) == 0x80u &&
                !(b0 == 0xE0u && p[i + 1u] < 0xA0u) &&
                !(b0 == 0xEDu && p[i + 1u] >= 0xA0u)) {
                if (i + 2u < len && (p[i + 2u] & 0xC0u) == 0x80u) {
                    cu++; i += 3u; continue;
                }
                cu++; i += 2u; continue; /* maximal subpart = 2 bytes -> 1 U+FFFD */
            }
            cu++; i++; continue;
        }
        if (b0 >= 0xF0u && b0 <= 0xF4u) {
            if (i + 1u < len && (p[i + 1u] & 0xC0u) == 0x80u &&
                !(b0 == 0xF0u && p[i + 1u] < 0x90u) &&
                !(b0 == 0xF4u && p[i + 1u] >= 0x90u)) {
                if (i + 2u < len && (p[i + 2u] & 0xC0u) == 0x80u) {
                    if (i + 3u < len && (p[i + 3u] & 0xC0u) == 0x80u) {
                        cu += 2u; i += 4u; continue; /* surrogate pair */
                    }
                    cu++; i += 3u; continue; /* maximal subpart = 3 bytes -> 1 U+FFFD */
                }
                cu++; i += 2u; continue; /* maximal subpart = 2 bytes -> 1 U+FFFD */
            }
            cu++; i++; continue;
        }
        cu++; i++;
    }
    return JS_NewInt64(ctx, (int64_t)cu);
}

static JSValue buf_concat(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JSValueConst list = argc >= 1 ? argv[0] : JS_UNDEFINED;
    if (!JS_IsArray(list)) return jam_node_throw_invalid_arg_type(ctx, "list", "an instance of Array", list);
    JSValue lv = JS_GetPropertyStr(ctx, list, "length");
    if (JS_IsException(lv)) return JS_EXCEPTION;
    double lf = 0.0;
    if (JS_ToFloat64(ctx, &lf, lv) != 0) { JS_FreeValue(ctx, lv); return JS_EXCEPTION; }
    JS_FreeValue(ctx, lv);
    if (lf > (double)BUF_MAX_LEN) return jam_node_throw_err(ctx, JAM_NODE_ERR_RANGE, "ERR_OUT_OF_RANGE", "The value of \"length\" is out of range.");
    size_t count = lf >= 0.0 ? (size_t)lf : 0;

    bool has_total = argc >= 2 && !JS_IsUndefined(argv[1]);
    size_t target_total = 0;
    if (has_total && !check_buf_size(ctx, argv[1], &target_total)) return JS_EXCEPTION;

    typedef struct { uint8_t *ptr; size_t len; } Chunk;
    Chunk *chunks = NULL;
    size_t n_chunks = 0, c_cap = 0, sum = 0;
    if (has_total && target_total == 0) count = 0;
    for (size_t i = 0; i < count; i++) {
        if (has_total && sum >= target_total) break;
        JSValue item = JS_GetPropertyUint32(ctx, list, (uint32_t)i);
        if (JS_IsException(item)) goto fail;
        uint8_t *ip = NULL;
        size_t il = 0;
        int rc = jam_web_extract_buf(ctx, item, 1, &ip, &il);
        if (JS_HasException(ctx)) { JS_FreeValue(ctx, item); goto fail; }
        if (rc == -3) { JS_FreeValue(ctx, item); (void)throw_buf_invalid_arg_buf(ctx, "list", item); goto fail; }
        size_t take = il;
        if (has_total && take > target_total - sum) take = target_total - sum;
        if (!has_total && take > BUF_MAX_LEN - sum) {
            JS_FreeValue(ctx, item);
            (void)jam_node_throw_err(ctx, JAM_NODE_ERR_RANGE, "ERR_OUT_OF_RANGE", "The value of \"size\" is out of range.");
            goto fail;
        }
        if (take > 0) {
            if (n_chunks == c_cap) {
                size_t next_cap = c_cap == 0 ? 8 : c_cap * 2;
                Chunk *grown = (Chunk *)js_realloc(ctx, chunks, next_cap * sizeof(Chunk));
                if (!grown) { JS_FreeValue(ctx, item); JS_ThrowOutOfMemory(ctx); goto fail; }
                chunks = grown; c_cap = next_cap;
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

static JSValue buf_compare_static(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JSValueConst a = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JSValueConst b = argc >= 2 ? argv[1] : JS_UNDEFINED;
    uint8_t *pa = NULL, *pb = NULL;
    size_t la = 0, lb = 0;
    int ra = jam_web_extract_buf(ctx, a, 1, &pa, &la);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (ra == -3) return throw_buf_invalid_arg_buf(ctx, "buf1", a);
    int rb = jam_web_extract_buf(ctx, b, 1, &pb, &lb);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rb == -3) return throw_buf_invalid_arg_buf(ctx, "buf2", b);
    size_t n = la < lb ? la : lb;
    if (n > 0) {
        int c = memcmp(pa, pb, n);
        if (c != 0) return JS_NewInt32(ctx, c < 0 ? -1 : 1);
    }
    return JS_NewInt32(ctx, la < lb ? -1 : (la > lb ? 1 : 0));
}

/* ============================================================================
 * Prototype methods (all generic on Uint8Array!)
 * ============================================================================ */

static JSValue buf_parent_get(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    if (JS_GetTypedArrayType(this_val) != JS_TYPED_ARRAY_UINT8) return JS_UNDEFINED;
    return JS_GetTypedArrayBuffer(ctx, this_val, NULL, NULL, NULL);
}

static JSValue buf_offset_get(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    if (JS_GetTypedArrayType(this_val) != JS_TYPED_ARRAY_UINT8) return JS_UNDEFINED;
    size_t bo = 0;
    JSValue ab = JS_GetTypedArrayBuffer(ctx, this_val, &bo, NULL, NULL);
    if (JS_IsException(ab)) return JS_EXCEPTION;
    JS_FreeValue(ctx, ab);
    return JS_NewInt64(ctx, (int64_t)bo);
}

static JSValue buf_to_string(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    uint8_t *p0 = NULL;
    size_t len0 = 0;
    int rc0 = jam_web_extract_buf(ctx, this_val, 1, &p0, &len0);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc0 == -3) return throw_buf_invalid_arg_buf(ctx, "this", this_val);

    int enc_id = 0;
    if (argc >= 1 && !JS_IsUndefined(argv[0])) {
        enc_id = parse_buf_enc(ctx, argv[0]);
        if (enc_id < 0) return JS_EXCEPTION;
    }
    size_t s = 0, e = len0;
    if (!coerce_range_idx(ctx, argc >= 2 ? argv[1] : JS_UNDEFINED, 0, len0, &s) ||
        !coerce_range_idx(ctx, argc >= 3 ? argv[2] : JS_UNDEFINED, len0, len0, &e)) {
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
    return encode_slice_to_js(ctx, raw + s, e - s, enc_id);
}

static JSValue buf_enc_slice(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    uint8_t *raw = NULL;
    size_t len = 0;
    int rc = jam_web_extract_buf(ctx, this_val, 1, &raw, &len);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc == -3) return jam_node_throw_invalid_arg_type(ctx, "buffer", "an instance of Buffer, TypedArray, or DataView", this_val);
    size_t s = 0, e = len;
    if (!coerce_range_idx(ctx, argc >= 1 ? argv[0] : JS_UNDEFINED, 0, len, &s) ||
        !coerce_range_idx(ctx, argc >= 2 ? argv[1] : JS_UNDEFINED, len, len, &e)) {
        return JS_EXCEPTION;
    }
    if (e <= s) return JS_NewString(ctx, "");
    return encode_slice_to_js(ctx, raw + s, e - s, magic);
}

static JSValue buf_to_json(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    uint8_t *p = NULL;
    size_t len = 0;
    int rc = jam_web_extract_buf(ctx, this_val, 1, &p, &len);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc == -3) return jam_node_throw_invalid_arg_type(ctx, "buffer", "an instance of Buffer, TypedArray, or DataView", this_val);
    JSValue obj = JS_NewObject(ctx);
    JSValue arr = JS_NewArray(ctx);
    if (JS_IsException(obj) || JS_IsException(arr)) {
        JS_FreeValue(ctx, obj); JS_FreeValue(ctx, arr); return JS_EXCEPTION;
    }
    for (size_t i = 0; i < len; i++) {
        if (JS_DefinePropertyValueUint32(ctx, arr, (uint32_t)i, JS_NewUint32(ctx, p[i]), JS_PROP_C_W_E) < 0) {
            JS_FreeValue(ctx, obj); JS_FreeValue(ctx, arr); return JS_EXCEPTION;
        }
    }
    (void)JS_DefinePropertyValueStr(ctx, obj, "type", JS_NewString(ctx, "Buffer"), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "data", arr, JS_PROP_C_W_E);
    return obj;
}

static JSValue buf_inspect_custom(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    uint8_t *p = NULL;
    size_t len = 0;
    int rc = jam_web_extract_buf(ctx, this_val, 1, &p, &len);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc == -3) return jam_node_throw_invalid_arg_type(ctx, "buffer", "an instance of Buffer, TypedArray, or DataView", this_val);

    JamWebCtx *wc = jam_web_get_ctx(ctx);
    size_t max_b = wc ? (size_t)wc->inspect_max_bytes : 50u;
    size_t lim = len < max_b ? len : max_b;

    char cname[64];
    get_obj_ctor_name(ctx, this_val, cname, sizeof(cname));
    const char *tag = cname[0] != '\0' ? cname : "Buffer";
    size_t tag_len = strlen(tag);
    static const char kHex[] = "0123456789abcdef";
    size_t cap = 64u + tag_len + lim * 3u;
    char *out = (char *)malloc(cap);
    if (!out) return JS_ThrowOutOfMemory(ctx);
    size_t pos = 0;
    out[pos++] = '<';
    memcpy(out + pos, tag, tag_len); pos += tag_len;
    bool has_bytes = (lim > 0);
    for (size_t i = 0; i < lim; i++) {
        out[pos++] = ' ';
        out[pos++] = kHex[p[i] >> 4];
        out[pos++] = kHex[p[i] & 0x0Fu];
    }
    if (len > lim) {
        size_t rem = len - lim;
        int w = snprintf(out + pos, cap - pos, "%s... %zu more byte%s",
                         lim > 0 ? " " : " ", rem, rem == 1u ? "" : "s");
        if (w > 0) pos += (size_t)w;
        has_bytes = true;
    }

    /* Check extra non-index own enumerable properties. */
    JSPropertyEnum *tab = NULL;
    uint32_t pcnt = 0;
    bool has_extra = false;
    if (JS_GetOwnPropertyNames(ctx, &tab, &pcnt, this_val, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) == 0) {
        for (uint32_t i = 0; i < pcnt; i++) {
            size_t kl = 0;
            const char *ks = JS_AtomToCStringLen(ctx, &kl, tab[i].atom);
            if (!ks) { jam_node_clear_pending_exception(ctx); continue; }
            bool is_idx = (kl > 0);
            for (size_t k = 0; k < kl; k++) {
                if (ks[k] < '0' || ks[k] > '9') { is_idx = false; break; }
            }
            if (is_idx) { JS_FreeCString(ctx, ks); continue; }
            JSValue pv = JS_GetProperty(ctx, this_val, tab[i].atom);
            JSValue iv = JS_IsException(pv) ? JS_NewString(ctx, "[Throws]") : jam_node_inspect_val(ctx, pv);
            if (JS_IsException(pv)) jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, pv);
            size_t vl = 0;
            const char *vs = JS_IsException(iv) ? NULL : JS_ToCStringLen(ctx, &vl, iv);
            if (JS_IsException(iv)) jam_node_clear_pending_exception(ctx);
            size_t need = pos + kl + vl + 16u;
            if (need > cap) {
                size_t ncap = need * 2u;
                char *no = (char *)realloc(out, ncap);
                if (!no) {
                    if (vs) JS_FreeCString(ctx, vs);
                    JS_FreeValue(ctx, iv);
                    JS_FreeCString(ctx, ks);
                    break;
                }
                out = no; cap = ncap;
            }
            if (has_bytes || has_extra) { out[pos++] = ','; out[pos++] = ' '; }
            else { out[pos++] = ' '; }
            memcpy(out + pos, ks, kl); pos += kl;
            out[pos++] = ':'; out[pos++] = ' ';
            if (vs) { memcpy(out + pos, vs, vl); pos += vl; JS_FreeCString(ctx, vs); }
            JS_FreeValue(ctx, iv);
            JS_FreeCString(ctx, ks);
            has_extra = true;
        }
        JS_FreePropertyEnum(ctx, tab, pcnt);
    } else {
        jam_node_clear_pending_exception(ctx);
    }

    if (!has_bytes && !has_extra) out[pos++] = ' ';
    out[pos++] = '>';
    JSValue res = JS_NewStringLen(ctx, out, pos);
    free(out);
    return res;
}

static JSValue buf_equals(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    uint8_t *pa = NULL, *pb = NULL;
    size_t la = 0, lb = 0;
    int ra = jam_web_extract_buf(ctx, this_val, 1, &pa, &la);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (ra == -3) return throw_buf_invalid_arg_buf(ctx, "this", this_val);
    JSValueConst other = argc >= 1 ? argv[0] : JS_UNDEFINED;
    int rb = jam_web_extract_buf(ctx, other, 1, &pb, &lb);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rb == -3) return throw_buf_invalid_arg_buf(ctx, "otherBuffer", other);
    if (la != lb) return JS_FALSE;
    return JS_NewBool(ctx, la == 0 || memcmp(pa, pb, la) == 0);
}

static JSValue buf_compare(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    uint8_t *src = NULL, *dst = NULL;
    size_t slen = 0, dlen = 0;
    int rs = jam_web_extract_buf(ctx, this_val, 1, &src, &slen);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rs == -3) return throw_buf_invalid_arg_buf(ctx, "this", this_val);
    JSValueConst target = argc >= 1 ? argv[0] : JS_UNDEFINED;
    int rd = jam_web_extract_buf(ctx, target, 1, &dst, &dlen);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rd == -3) return throw_buf_invalid_arg_buf(ctx, "target", target);

    int64_t t_start = 0, t_end = (int64_t)dlen, s_start = 0, s_end = (int64_t)slen;
    if (argc >= 2 && !JS_IsUndefined(argv[1])) {
        if (!check_int_range(ctx, argv[1], "targetStart", 0, (int64_t)BUF_MAX_LEN, &t_start)) return JS_EXCEPTION;
    }
    if (argc >= 3 && !JS_IsUndefined(argv[2])) {
        if (!check_int_range(ctx, argv[2], "targetEnd", 0, (int64_t)dlen, &t_end)) return JS_EXCEPTION;
    }
    if (argc >= 4 && !JS_IsUndefined(argv[3])) {
        if (!check_int_range(ctx, argv[3], "sourceStart", 0, (int64_t)BUF_MAX_LEN, &s_start)) return JS_EXCEPTION;
    }
    if (argc >= 5 && !JS_IsUndefined(argv[4])) {
        if (!check_int_range(ctx, argv[4], "sourceEnd", 0, (int64_t)slen, &s_end)) return JS_EXCEPTION;
    }
    size_t ts = (size_t)t_start > dlen ? dlen : (size_t)t_start;
    size_t te = (size_t)t_end > dlen ? dlen : (size_t)t_end;
    size_t ss = (size_t)s_start > slen ? slen : (size_t)s_start;
    size_t se = (size_t)s_end > slen ? slen : (size_t)s_end;
    size_t tlen = te > ts ? te - ts : 0;
    size_t sub_slen = se > ss ? se - ss : 0;
    size_t n = sub_slen < tlen ? sub_slen : tlen;
    if (n > 0) {
        int c = memcmp(src + ss, dst + ts, n);
        if (c != 0) return JS_NewInt32(ctx, c < 0 ? -1 : 1);
    }
    return JS_NewInt32(ctx, sub_slen < tlen ? -1 : (sub_slen > tlen ? 1 : 0));
}

static JSValue buf_copy(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    uint8_t *src = NULL, *dst = NULL;
    size_t slen = 0, dlen = 0;
    int rs = jam_web_extract_buf(ctx, this_val, 1, &src, &slen);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rs == -3) return throw_buf_invalid_arg_buf(ctx, "this", this_val);
    JSValueConst target = argc >= 1 ? argv[0] : JS_UNDEFINED;
    int rd = jam_web_extract_buf(ctx, target, 3, &dst, &dlen);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rd == -3) return throw_buf_invalid_arg_buf(ctx, "target", target);

    size_t t_start = 0, s_start = 0, s_end = slen;
    if (argc >= 2 && !JS_IsUndefined(argv[1])) {
        double d = 0.0;
        if (JS_ToFloat64(ctx, &d, argv[1]) != 0) return JS_EXCEPTION;
        if (isnan(d)) t_start = 0;
        else if (d < 0.0) return throw_buf_oor_range(ctx, "targetStart", ">= 0", argv[1]);
        else t_start = (d >= (double)dlen) ? dlen : (size_t)d;
    }
    if (argc >= 3 && !JS_IsUndefined(argv[2])) {
        double d = 0.0;
        if (JS_ToFloat64(ctx, &d, argv[2]) != 0) return JS_EXCEPTION;
        if (isnan(d)) s_start = 0;
        else if (d < 0.0 || d > (double)slen) {
            char bbuf[96];
            (void)snprintf(bbuf, sizeof(bbuf), ">= 0 and <= %zu", slen);
            return throw_buf_oor_range(ctx, "sourceStart", bbuf, argv[2]);
        } else s_start = (size_t)d;
    }
    if (argc >= 4 && !JS_IsUndefined(argv[3])) {
        double d = 0.0;
        if (JS_ToFloat64(ctx, &d, argv[3]) != 0) return JS_EXCEPTION;
        if (isnan(d)) s_end = 0;
        else if (d < 0.0) return throw_buf_oor_range(ctx, "sourceEnd", ">= 0", argv[3]);
        else s_end = (d >= (double)slen) ? slen : (size_t)d;
    }
    if (s_end <= s_start || t_start >= dlen) return JS_NewUint32(ctx, 0u);
    size_t n = s_end - s_start;
    if (n > dlen - t_start) n = dlen - t_start;
    /* Re-acquire live pointers before memmove. */
    if (jam_web_extract_buf(ctx, this_val, 1, &src, &slen) != 0 ||
        jam_web_extract_buf(ctx, target, 3, &dst, &dlen) != 0) {
        return JS_NewUint32(ctx, 0u);
    }
    if (s_start > slen || t_start > dlen) return JS_NewUint32(ctx, 0u);
    if (n > slen - s_start) n = slen - s_start;
    if (n > dlen - t_start) n = dlen - t_start;
    if (n > 0) memmove(dst + t_start, src + s_start, n);
    return JS_NewInt64(ctx, (int64_t)n);
}

static JSValue buf_fill(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    uint8_t *dst = NULL;
    size_t len = 0;
    int rc = jam_web_extract_buf(ctx, this_val, 1, &dst, &len);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc == -3) return jam_node_throw_invalid_arg_type(ctx, "buffer", "an instance of Buffer, TypedArray, or DataView", this_val);

    JSValueConst val = argc >= 1 ? argv[0] : JS_UNDEFINED;
    JSValueConst off_v = argc >= 2 ? argv[1] : JS_UNDEFINED;
    JSValueConst end_v = argc >= 3 ? argv[2] : JS_UNDEFINED;
    JSValueConst enc_v = argc >= 4 ? argv[3] : JS_UNDEFINED;

    if (JS_IsString(off_v) && JS_IsUndefined(end_v) && JS_IsUndefined(enc_v)) {
        enc_v = off_v; off_v = JS_UNDEFINED;
    } else if (JS_IsString(end_v) && JS_IsUndefined(enc_v)) {
        enc_v = end_v; end_v = JS_UNDEFINED;
    }
    size_t start = 0, end = len;
    if (!coerce_range_idx(ctx, off_v, 0, len, &start) ||
        !coerce_range_idx(ctx, end_v, len, len, &end)) {
        return JS_EXCEPTION;
    }
    if (end <= start) return JS_DupValue(ctx, this_val);
    size_t span = end - start;

    if (JS_IsUndefined(val) || JS_IsNumber(val)) {
        double nf = 0.0;
        if (JS_IsNumber(val) && JS_ToFloat64(ctx, &nf, val) != 0) return JS_EXCEPTION;
        if (jam_web_extract_buf(ctx, this_val, 1, &dst, &len) == 0 && start + span <= len) {
            memset(dst + start, JS_IsNumber(val) ? f64_to_u8(nf) : 0u, span);
        }
        return JS_DupValue(ctx, this_val);
    }
    uint8_t *vp = NULL;
    size_t vlen = 0;
    int vrc = jam_web_extract_buf(ctx, val, 3, &vp, &vlen);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (vrc == 0) {
        if (vlen == 0) return jam_node_throw_err(ctx, JAM_NODE_ERR_TYPE, "ERR_INVALID_ARG_VALUE", "The argument 'value' is invalid. Received empty buffer");
        fill_bytes_pattern(dst + start, span, vp, vlen);
        return JS_DupValue(ctx, this_val);
    }
    uint8_t *pat = NULL;
    size_t plen = 0;
    if (!decode_buf_str(ctx, val, enc_v, &pat, &plen)) return JS_EXCEPTION;
    if (plen > 0 && jam_web_extract_buf(ctx, this_val, 1, &dst, &len) == 0 && start + span <= len) {
        fill_bytes_pattern(dst + start, span, pat, plen);
    }
    js_free(ctx, pat);
    return JS_DupValue(ctx, this_val);
}

/* Compute max UTF-8 prefix length <= max_bytes that does not split a multi-byte sequence. */
static size_t utf8_safe_prefix_len(const uint8_t *data, size_t dlen, size_t max_bytes) {
    if (dlen <= max_bytes) return dlen;
    size_t n = max_bytes;
    while (n > 0 && (data[n] & 0xC0u) == 0x80u) n--;
    return n;
}

static JSValue buf_write_impl(JSContext *ctx, JSValueConst this_val, JSValueConst str_v,
                              size_t offset, size_t length, int enc_id) {
    uint8_t *dst = NULL;
    size_t dlen = 0;
    if (jam_web_extract_buf(ctx, this_val, 1, &dst, &dlen) != 0) return JS_NewUint32(ctx, 0u);
    if (offset > dlen) return JS_NewUint32(ctx, 0u);
    if (length > dlen - offset) length = dlen - offset;
    if (length == 0) return JS_NewUint32(ctx, 0u);

    uint8_t *src = NULL;
    size_t slen = 0;
    if (!decode_buf_str_id(ctx, str_v, enc_id, &src, &slen)) return JS_EXCEPTION;
    if (slen == 0) { js_free(ctx, src); return JS_NewUint32(ctx, 0u); }

    size_t n = slen;
    if (enc_id == 0 /* utf8 */) {
        n = utf8_safe_prefix_len(src, slen, length);
    } else if (enc_id == (int)BUF_ENC_UTF16LE) {
        size_t max_even = length & ~((size_t)1u);
        n = (slen < max_even ? slen : max_even) & ~((size_t)1u);
    } else if (n > length) {
        n = length;
    }

    if (n > 0 && jam_web_extract_buf(ctx, this_val, 1, &dst, &dlen) == 0 && offset + n <= dlen) {
        memcpy(dst + offset, src, n);
    }
    js_free(ctx, src);
    return JS_NewInt64(ctx, (int64_t)n);
}

static JSValue buf_write(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    uint8_t *dst = NULL;
    size_t dlen = 0;
    int rc = jam_web_extract_buf(ctx, this_val, 1, &dst, &dlen);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc == -3) return jam_node_throw_invalid_arg_type(ctx, "buffer", "an instance of Buffer, TypedArray, or DataView", this_val);
    if (argc < 1 || !JS_IsString(argv[0])) {
        return jam_node_throw_invalid_arg_type(ctx, "string", "of type string", argc >= 1 ? argv[0] : JS_UNDEFINED);
    }
    int64_t offset = 0;
    int64_t length = (int64_t)dlen;
    int enc_id = 0;
    if (argc == 2) {
        if (JS_IsString(argv[1])) {
            enc_id = parse_buf_enc(ctx, argv[1]);
            if (enc_id < 0) return JS_EXCEPTION;
        } else if (!JS_IsUndefined(argv[1])) {
            double d = 0.0;
            if (!JS_IsNumber(argv[1])) return jam_node_throw_invalid_arg_type(ctx, "offset", "of type number", argv[1]);
            if (JS_ToFloat64(ctx, &d, argv[1]) != 0) return JS_EXCEPTION;
            if (isnan(d) || (isfinite(d) && floor(d) != d)) return throw_buf_oor_int(ctx, "offset", argv[1]);
            if (!isfinite(d) || d < 0.0 || d > (double)dlen) {
                char bbuf[96]; char rbuf[192]; char msg[512];
                (void)snprintf(bbuf, sizeof(bbuf), ">= 0 && <= %zu", dlen);
                fmt_js_val_short(ctx, argv[1], rbuf, sizeof(rbuf));
                (void)snprintf(msg, sizeof(msg), "The value of \"offset\" is out of range. It must be %s. Received %s", bbuf, rbuf);
                return jam_node_throw_err(ctx, JAM_NODE_ERR_RANGE, "ERR_OUT_OF_RANGE", msg);
            }
            offset = (int64_t)d;
            length = (int64_t)dlen - offset;
        }
    } else if (argc == 3) {
        if (JS_IsString(argv[1]) && JS_IsUndefined(argv[2])) {
            enc_id = parse_buf_enc(ctx, argv[1]);
            if (enc_id < 0) return JS_EXCEPTION;
        } else {
            if (!JS_IsUndefined(argv[1])) {
                double d = 0.0;
                if (!JS_IsNumber(argv[1])) return jam_node_throw_invalid_arg_type(ctx, "offset", "of type number", argv[1]);
                if (JS_ToFloat64(ctx, &d, argv[1]) != 0) return JS_EXCEPTION;
                if (isnan(d) || (isfinite(d) && floor(d) != d)) return throw_buf_oor_int(ctx, "offset", argv[1]);
                if (!isfinite(d) || d < 0.0 || d > (double)dlen) {
                    char bbuf[96]; char rbuf[192]; char msg[512];
                    (void)snprintf(bbuf, sizeof(bbuf), ">= 0 && <= %zu", dlen);
                    fmt_js_val_short(ctx, argv[1], rbuf, sizeof(rbuf));
                    (void)snprintf(msg, sizeof(msg), "The value of \"offset\" is out of range. It must be %s. Received %s", bbuf, rbuf);
                    return jam_node_throw_err(ctx, JAM_NODE_ERR_RANGE, "ERR_OUT_OF_RANGE", msg);
                }
                offset = (int64_t)d;
            }
            length = (int64_t)dlen - offset;
            if (JS_IsString(argv[2])) {
                enc_id = parse_buf_enc(ctx, argv[2]);
                if (enc_id < 0) return JS_EXCEPTION;
            } else if (!JS_IsUndefined(argv[2])) {
                if (!check_int_range(ctx, argv[2], "length", 0, (int64_t)dlen, &length)) return JS_EXCEPTION;
            }
        }
    } else if (argc >= 4) {
        if (!JS_IsUndefined(argv[1])) {
            if (!check_int_range(ctx, argv[1], "offset", 0, (int64_t)dlen, &offset)) return JS_EXCEPTION;
        }
        length = (int64_t)dlen - offset;
        if (!JS_IsUndefined(argv[2])) {
            if (!check_int_range(ctx, argv[2], "length", 0, (int64_t)dlen, &length)) return JS_EXCEPTION;
        }
        if (!JS_IsUndefined(argv[3])) {
            enc_id = parse_buf_enc(ctx, argv[3]);
            if (enc_id < 0) return JS_EXCEPTION;
        }
    }
    return buf_write_impl(ctx, this_val, argv[0], (size_t)offset, (size_t)length, enc_id);
}

static JSValue buf_enc_write(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    uint8_t *dst = NULL;
    size_t dlen = 0;
    int rc = jam_web_extract_buf(ctx, this_val, 1, &dst, &dlen);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc == -3) return jam_node_throw_invalid_arg_type(ctx, "buffer", "an instance of Buffer, TypedArray, or DataView", this_val);
    if (argc < 1 || !JS_IsString(argv[0])) {
        return jam_node_throw_invalid_arg_type(ctx, "string", "of type string", argc >= 1 ? argv[0] : JS_UNDEFINED);
    }
    int64_t offset = 0;
    int64_t length = (int64_t)dlen;
    if (argc >= 2 && !JS_IsUndefined(argv[1])) {
        double d = 0.0;
        if (JS_ToFloat64(ctx, &d, argv[1]) != 0) return JS_EXCEPTION;
        if (d < 0.0 || d > (double)dlen || isnan(d)) {
            return throw_buf_oob(ctx, "Attempt to access memory outside buffer bounds");
        }
        offset = (int64_t)d;
        length = (int64_t)dlen - offset;
    }
    if (argc >= 3 && !JS_IsUndefined(argv[2])) {
        double d = 0.0;
        if (JS_ToFloat64(ctx, &d, argv[2]) != 0) return JS_EXCEPTION;
        if (d < 0.0 || d > (double)(dlen - (size_t)offset) || isnan(d)) {
            return throw_buf_oob(ctx, "Attempt to access memory outside buffer bounds");
        }
        length = (int64_t)d;
    }
    return buf_write_impl(ctx, this_val, argv[0], (size_t)offset, (size_t)length, magic);
}

static JSValue buf_subarray_or_slice(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    uint8_t *p = NULL;
    size_t len = 0;
    int rc = jam_web_extract_buf(ctx, this_val, 1, &p, &len);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc == -3) return jam_node_throw_invalid_arg_type(ctx, "buffer", "an instance of Buffer, TypedArray, or DataView", this_val);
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
    JSValue proto = (magic == 0) ? jam_web_get_cached_proto(ctx, GID_BUFFER) : JS_GetPrototype(ctx, this_val);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    JSValue view = u8_subarray_proto(ctx, this_val, s, e > s ? e : s, proto);
    JS_FreeValue(ctx, proto);
    return view;
}

static JSValue buf_index_of_common(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, bool last, bool ret_bool) {
    uint8_t *hay = NULL;
    size_t hlen = 0;
    int rc = jam_web_extract_buf(ctx, this_val, 1, &hay, &hlen);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc == -3) return jam_node_throw_invalid_arg_type(ctx, "buffer", "an instance of Buffer, TypedArray, or DataView", this_val);
    if (argc < 1) return ret_bool ? JS_FALSE : JS_NewInt32(ctx, -1);

    JSValueConst needle_v = argv[0];
    JSValueConst off_v = argc >= 2 ? argv[1] : JS_UNDEFINED;
    JSValueConst end_v = argc >= 3 ? argv[2] : JS_UNDEFINED;
    JSValueConst enc_v = argc >= 4 ? argv[3] : JS_UNDEFINED;
    if (JS_IsString(off_v)) {
        enc_v = off_v;
        off_v = JS_UNDEFINED;
        end_v = JS_UNDEFINED;
    } else if (JS_IsString(end_v)) {
        enc_v = end_v;
        end_v = JS_UNDEFINED;
    }
    int enc_id = 0;
    if (!JS_IsUndefined(enc_v)) {
        enc_id = parse_buf_enc(ctx, enc_v);
        if (enc_id < 0) return JS_EXCEPTION;
    }
    bool is_u16 = (enc_id == (int)BUF_ENC_UTF16LE);

    size_t search_end = hlen;
    if (!JS_IsUndefined(end_v)) {
        double ed = 0.0;
        if (JS_ToFloat64(ctx, &ed, end_v) != 0) return JS_EXCEPTION;
        if (isnan(ed) || ed <= 0.0) search_end = 0;
        else if (ed >= (double)hlen) search_end = hlen;
        else search_end = (size_t)ed;
    }

    uint8_t nb_single = 0;
    uint8_t *needle_alloc = NULL;
    const uint8_t *needle = NULL;
    size_t nlen = 0;

    if (JS_IsNumber(needle_v)) {
        double nf = 0.0;
        if (JS_ToFloat64(ctx, &nf, needle_v) != 0) return JS_EXCEPTION;
        nb_single = f64_to_u8(nf);
        needle = &nb_single;
        nlen = 1;
        is_u16 = false;
    } else {
        uint8_t *vp = NULL;
        size_t vl = 0;
        int vrc = jam_web_extract_buf(ctx, needle_v, 1, &vp, &vl);
        if (JS_HasException(ctx)) return JS_EXCEPTION;
        if (vrc == 0) {
            needle = vp;
            nlen = vl;
        } else if (JS_IsString(needle_v)) {
            if (!decode_buf_str_id(ctx, needle_v, enc_id, &needle_alloc, &nlen)) return JS_EXCEPTION;
            needle = needle_alloc;
        } else {
            return jam_node_throw_invalid_arg_type(ctx, "value", "one of type number or string or an instance of Buffer or Uint8Array", needle_v);
        }
    }

    int64_t off = last ? (int64_t)hlen : 0;
    if (!JS_IsUndefined(off_v)) {
        double od = 0.0;
        if (JS_ToFloat64(ctx, &od, off_v) != 0) { js_free(ctx, needle_alloc); return JS_EXCEPTION; }
        if (isnan(od)) {
            off = last ? (int64_t)hlen : 0;
        } else if (od < 0.0) {
            double adj = (double)hlen + od;
            if (adj < 0.0) {
                if (last) {
                    js_free(ctx, needle_alloc);
                    return ret_bool ? JS_FALSE : JS_NewInt32(ctx, -1);
                }
                off = 0;
            } else {
                off = (int64_t)adj;
            }
        } else if (od >= (double)hlen) {
            off = (int64_t)hlen;
        } else {
            off = (int64_t)od;
        }
    }

    if (nlen == 0) {
        js_free(ctx, needle_alloc);
        if (ret_bool) return JS_TRUE;
        int64_t clamped = off > (int64_t)search_end ? (int64_t)search_end : (off < 0 ? 0 : off);
        return JS_NewInt64(ctx, clamped);
    }
    if (nlen > search_end) {
        js_free(ctx, needle_alloc);
        return ret_bool ? JS_FALSE : JS_NewInt32(ctx, -1);
    }

    size_t step = is_u16 ? 2u : 1u;
    int64_t found = -1;
    if (last) {
        size_t max_pos = search_end - nlen;
        size_t start_pos = (off < 0) ? 0 : ((size_t)off > max_pos ? max_pos : (size_t)off);
        if (is_u16) start_pos &= ~((size_t)1u);
        for (size_t pos = start_pos; ; ) {
            if (memcmp(hay + pos, needle, nlen) == 0) { found = (int64_t)pos; break; }
            if (pos < step) break;
            pos -= step;
        }
    } else {
        size_t start_pos = (off < 0) ? 0 : (size_t)off;
        if (is_u16 && (start_pos & 1u)) start_pos++;
        for (size_t pos = start_pos; pos + nlen <= search_end; pos += step) {
            if (memcmp(hay + pos, needle, nlen) == 0) { found = (int64_t)pos; break; }
        }
    }
    js_free(ctx, needle_alloc);
    if (ret_bool) return JS_NewBool(ctx, found >= 0);
    return JS_NewInt64(ctx, found);
}

static JSValue buf_index_of(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    return buf_index_of_common(ctx, this_val, argc, argv, false, false);
}
static JSValue buf_last_index_of(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    return buf_index_of_common(ctx, this_val, argc, argv, true, false);
}
static JSValue buf_includes(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    return buf_index_of_common(ctx, this_val, argc, argv, false, true);
}

static JSValue buf_swap(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    (void)argc; (void)argv;
    uint8_t *p = NULL;
    size_t len = 0;
    int rc = jam_web_extract_buf(ctx, this_val, 1, &p, &len);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    if (rc == -3) return jam_node_throw_invalid_arg_type(ctx, "buffer", "an instance of Buffer, TypedArray, or DataView", this_val);
    size_t sz = (size_t)magic;
    if (len % sz != 0) {
        char msg[80];
        (void)snprintf(msg, sizeof(msg), "Buffer size must be a multiple of %zu-bits", sz * 8u);
        return jam_node_throw_err(ctx, JAM_NODE_ERR_RANGE, "ERR_INVALID_BUFFER_SIZE", msg);
    }
    for (size_t i = 0; i < len; i += sz) {
        for (size_t j = 0; j < sz / 2u; j++) {
            uint8_t t = p[i + j];
            p[i + j] = p[i + sz - 1u - j];
            p[i + sz - 1u - j] = t;
        }
    }
    return JS_DupValue(ctx, this_val);
}

/* ============================================================================
 * Numeric read* / write* accessors (generic on Uint8Array)
 * ============================================================================ */

static JSValue buf_read_int8(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    uint8_t *p = NULL; size_t len = 0;
    if (jam_web_extract_buf(ctx, this_val, 1, &p, &len) == -3) return throw_buf_invalid_arg_buf(ctx, "this", this_val);
    size_t off = 0;
    if (!check_uint_offset(ctx, argc >= 1 ? argv[0] : JS_UNDEFINED, len, 1u, &off)) return JS_EXCEPTION;
    return JS_NewInt32(ctx, (int32_t)(int8_t)p[off]);
}
static JSValue buf_read_uint8(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    uint8_t *p = NULL; size_t len = 0;
    if (jam_web_extract_buf(ctx, this_val, 1, &p, &len) == -3) return throw_buf_invalid_arg_buf(ctx, "this", this_val);
    size_t off = 0;
    if (!check_uint_offset(ctx, argc >= 1 ? argv[0] : JS_UNDEFINED, len, 1u, &off)) return JS_EXCEPTION;
    return JS_NewUint32(ctx, (uint32_t)p[off]);
}

static JSValue buf_read_16(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    /* magic bit0: is_be, bit1: is_signed */
    uint8_t *p = NULL; size_t len = 0;
    if (jam_web_extract_buf(ctx, this_val, 1, &p, &len) == -3) return throw_buf_invalid_arg_buf(ctx, "this", this_val);
    size_t off = 0;
    if (!check_uint_offset(ctx, argc >= 1 ? argv[0] : JS_UNDEFINED, len, 2u, &off)) return JS_EXCEPTION;
    uint16_t u = (magic & 1)
        ? (uint16_t)(((uint16_t)p[off] << 8) | (uint16_t)p[off + 1u])
        : (uint16_t)((uint16_t)p[off] | ((uint16_t)p[off + 1u] << 8));
    if (magic & 2) return JS_NewInt32(ctx, (int32_t)(int16_t)u);
    return JS_NewUint32(ctx, (uint32_t)u);
}

static JSValue buf_read_32(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    uint8_t *p = NULL; size_t len = 0;
    if (jam_web_extract_buf(ctx, this_val, 1, &p, &len) == -3) return throw_buf_invalid_arg_buf(ctx, "this", this_val);
    size_t off = 0;
    if (!check_uint_offset(ctx, argc >= 1 ? argv[0] : JS_UNDEFINED, len, 4u, &off)) return JS_EXCEPTION;
    uint32_t u = (magic & 1)
        ? (((uint32_t)p[off] << 24) | ((uint32_t)p[off + 1u] << 16) | ((uint32_t)p[off + 2u] << 8) | (uint32_t)p[off + 3u])
        : ((uint32_t)p[off] | ((uint32_t)p[off + 1u] << 8) | ((uint32_t)p[off + 2u] << 16) | ((uint32_t)p[off + 3u] << 24));
    if (magic & 2) return JS_NewInt32(ctx, (int32_t)u);
    return JS_NewUint32(ctx, u);
}

static JSValue buf_read_var(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    uint8_t *p = NULL; size_t len = 0;
    if (jam_web_extract_buf(ctx, this_val, 1, &p, &len) == -3) return throw_buf_invalid_arg_buf(ctx, "this", this_val);
    int64_t bl = 0;
    if (!check_int_range(ctx, argc >= 2 ? argv[1] : JS_UNDEFINED, "byteLength", 1, 6, &bl)) return JS_EXCEPTION;
    if (bl < 1 || bl > 6) return JS_EXCEPTION;
    if (argc < 1 || !JS_IsNumber(argv[0])) {
        return jam_node_throw_invalid_arg_type(ctx, "offset", "of type number", argc >= 1 ? argv[0] : JS_UNDEFINED);
    }
    size_t off = 0;
    if (!check_uint_offset(ctx, argv[0], len, (size_t)bl, &off)) return JS_EXCEPTION;
    uint64_t u = 0;
    if (magic & 1) { /* BE */
        for (size_t i = 0; i < (size_t)bl; i++) u = (u << 8) | (uint64_t)p[off + i];
    } else { /* LE */
        for (size_t i = (size_t)bl; i > 0; i--) u = (u << 8) | (uint64_t)p[off + i - 1u];
    }
    if (magic & 2) {
        uint64_t sign_bit = (uint64_t)1u << ((uint64_t)bl * 8u - 1u);
        if (u & sign_bit) {
            int64_t s = (int64_t)(u - (sign_bit << 1u));
            return JS_NewInt64(ctx, s);
        }
    }
    return JS_NewInt64(ctx, (int64_t)u);
}

static JSValue buf_read_float(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    uint8_t *p = NULL; size_t len = 0;
    if (jam_web_extract_buf(ctx, this_val, 1, &p, &len) == -3) return throw_buf_invalid_arg_buf(ctx, "this", this_val);
    size_t off = 0;
    if (!check_uint_offset(ctx, argc >= 1 ? argv[0] : JS_UNDEFINED, len, 4u, &off)) return JS_EXCEPTION;
    uint32_t u = (magic & 1)
        ? (((uint32_t)p[off] << 24) | ((uint32_t)p[off + 1u] << 16) | ((uint32_t)p[off + 2u] << 8) | (uint32_t)p[off + 3u])
        : ((uint32_t)p[off] | ((uint32_t)p[off + 1u] << 8) | ((uint32_t)p[off + 2u] << 16) | ((uint32_t)p[off + 3u] << 24));
    float f = 0.0f;
    memcpy(&f, &u, sizeof(f));
    return JS_NewFloat64(ctx, (double)f);
}

static JSValue buf_read_double(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    uint8_t *p = NULL; size_t len = 0;
    if (jam_web_extract_buf(ctx, this_val, 1, &p, &len) == -3) return throw_buf_invalid_arg_buf(ctx, "this", this_val);
    size_t off = 0;
    if (!check_uint_offset(ctx, argc >= 1 ? argv[0] : JS_UNDEFINED, len, 8u, &off)) return JS_EXCEPTION;
    uint64_t u = 0;
    if (magic & 1) {
        for (size_t i = 0; i < 8u; i++) u = (u << 8) | (uint64_t)p[off + i];
    } else {
        for (size_t i = 8u; i > 0; i--) u = (u << 8) | (uint64_t)p[off + i - 1u];
    }
    double d = 0.0;
    memcpy(&d, &u, sizeof(d));
    return JS_NewFloat64(ctx, d);
}

static JSValue buf_read_big64(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    uint8_t *p = NULL; size_t len = 0;
    if (jam_web_extract_buf(ctx, this_val, 1, &p, &len) == -3) return throw_buf_invalid_arg_buf(ctx, "this", this_val);
    size_t off = 0;
    if (!check_uint_offset(ctx, argc >= 1 ? argv[0] : JS_UNDEFINED, len, 8u, &off)) return JS_EXCEPTION;
    uint64_t u = 0;
    if (magic & 1) {
        for (size_t i = 0; i < 8u; i++) u = (u << 8) | (uint64_t)p[off + i];
    } else {
        for (size_t i = 8u; i > 0; i--) u = (u << 8) | (uint64_t)p[off + i - 1u];
    }
    if (magic & 2) return JS_NewBigInt64(ctx, (int64_t)u);
    return JS_NewBigUint64(ctx, u);
}

static JSValue buf_write_int8(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    uint8_t *p = NULL; size_t len = 0;
    if (jam_web_extract_buf(ctx, this_val, 1, &p, &len) == -3) return throw_buf_invalid_arg_buf(ctx, "this", this_val);
    int64_t val = 0;
    if (!check_int_range(ctx, argc >= 1 ? argv[0] : JS_UNDEFINED, "value", -128, 127, &val)) return JS_EXCEPTION;
    size_t off = 0;
    if (!check_uint_offset(ctx, argc >= 2 ? argv[1] : JS_UNDEFINED, len, 1u, &off)) return JS_EXCEPTION;
    p[off] = (uint8_t)(int8_t)val;
    return JS_NewInt64(ctx, (int64_t)(off + 1u));
}
static JSValue buf_write_uint8(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    uint8_t *p = NULL; size_t len = 0;
    if (jam_web_extract_buf(ctx, this_val, 1, &p, &len) == -3) return throw_buf_invalid_arg_buf(ctx, "this", this_val);
    int64_t val = 0;
    if (!check_int_range(ctx, argc >= 1 ? argv[0] : JS_UNDEFINED, "value", 0, 255, &val)) return JS_EXCEPTION;
    size_t off = 0;
    if (!check_uint_offset(ctx, argc >= 2 ? argv[1] : JS_UNDEFINED, len, 1u, &off)) return JS_EXCEPTION;
    p[off] = (uint8_t)val;
    return JS_NewInt64(ctx, (int64_t)(off + 1u));
}

static JSValue buf_write_16(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    uint8_t *p = NULL; size_t len = 0;
    if (jam_web_extract_buf(ctx, this_val, 1, &p, &len) == -3) return throw_buf_invalid_arg_buf(ctx, "this", this_val);
    int64_t val = 0;
    int64_t lo = (magic & 2) ? -32768 : 0;
    int64_t hi = (magic & 2) ? 32767 : 65535;
    if (!check_int_range(ctx, argc >= 1 ? argv[0] : JS_UNDEFINED, "value", lo, hi, &val)) return JS_EXCEPTION;
    size_t off = 0;
    if (!check_uint_offset(ctx, argc >= 2 ? argv[1] : JS_UNDEFINED, len, 2u, &off)) return JS_EXCEPTION;
    uint16_t u = (uint16_t)(int16_t)val;
    if (magic & 1) { p[off] = (uint8_t)(u >> 8); p[off + 1u] = (uint8_t)(u & 0xFFu); }
    else           { p[off] = (uint8_t)(u & 0xFFu); p[off + 1u] = (uint8_t)(u >> 8); }
    return JS_NewInt64(ctx, (int64_t)(off + 2u));
}

static JSValue buf_write_32(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    uint8_t *p = NULL; size_t len = 0;
    if (jam_web_extract_buf(ctx, this_val, 1, &p, &len) == -3) return throw_buf_invalid_arg_buf(ctx, "this", this_val);
    int64_t val = 0;
    int64_t lo = (magic & 2) ? -2147483648LL : 0LL;
    int64_t hi = (magic & 2) ? 2147483647LL : 4294967295LL;
    if (!check_int_range(ctx, argc >= 1 ? argv[0] : JS_UNDEFINED, "value", lo, hi, &val)) return JS_EXCEPTION;
    size_t off = 0;
    if (!check_uint_offset(ctx, argc >= 2 ? argv[1] : JS_UNDEFINED, len, 4u, &off)) return JS_EXCEPTION;
    uint32_t u = (uint32_t)(int64_t)val;
    if (magic & 1) {
        p[off] = (uint8_t)(u >> 24); p[off + 1u] = (uint8_t)((u >> 16) & 0xFFu);
        p[off + 2u] = (uint8_t)((u >> 8) & 0xFFu); p[off + 3u] = (uint8_t)(u & 0xFFu);
    } else {
        p[off] = (uint8_t)(u & 0xFFu); p[off + 1u] = (uint8_t)((u >> 8) & 0xFFu);
        p[off + 2u] = (uint8_t)((u >> 16) & 0xFFu); p[off + 3u] = (uint8_t)(u >> 24);
    }
    return JS_NewInt64(ctx, (int64_t)(off + 4u));
}

static JSValue buf_write_var(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    uint8_t *p = NULL; size_t len = 0;
    if (jam_web_extract_buf(ctx, this_val, 1, &p, &len) == -3) return throw_buf_invalid_arg_buf(ctx, "this", this_val);
    int64_t bl = 0;
    if (!check_int_range(ctx, argc >= 3 ? argv[2] : JS_UNDEFINED, "byteLength", 1, 6, &bl)) return JS_EXCEPTION;
    bool is_signed = (magic & 2) != 0;
    int64_t limit = ((int64_t)1 << (bl * 8 - (is_signed ? 1 : 0)));
    int64_t lo = is_signed ? -limit : 0;
    int64_t hi = limit - 1;
    JSValueConst val_v = argc >= 1 ? argv[0] : JS_UNDEFINED;
    if (!JS_IsNumber(val_v)) {
        return jam_node_throw_invalid_arg_type(ctx, "value", "of type number", val_v);
    }
    double vd = 0.0;
    if (JS_ToFloat64(ctx, &vd, val_v) != 0) return JS_EXCEPTION;
    if (isnan(vd) || (isfinite(vd) && floor(vd) != vd)) return throw_buf_oor_int(ctx, "value", val_v);
    if (!isfinite(vd) || vd < (double)lo || vd > (double)hi) {
        char bbuf[96];
        char rbuf[192];
        char msg[512];
        if (bl > 4) {
            if (is_signed) (void)snprintf(bbuf, sizeof(bbuf), ">= -(2 ** %lld) and < 2 ** %lld", (long long)(bl * 8 - 1), (long long)(bl * 8 - 1));
            else           (void)snprintf(bbuf, sizeof(bbuf), ">= 0 and < 2 ** %lld", (long long)(bl * 8));
            JSValue sv = JS_ToString(ctx, val_v);
            const char *cs = JS_IsException(sv) ? NULL : JS_ToCString(ctx, sv);
            if (cs) { fmt_with_underscores(cs, strlen(cs), rbuf, sizeof(rbuf)); JS_FreeCString(ctx, cs); }
            else { jam_node_clear_pending_exception(ctx); (void)snprintf(rbuf, sizeof(rbuf), "NaN"); }
            JS_FreeValue(ctx, sv);
        } else {
            (void)snprintf(bbuf, sizeof(bbuf), ">= %lld and <= %lld", (long long)lo, (long long)hi);
            fmt_js_val_short(ctx, val_v, rbuf, sizeof(rbuf));
        }
        (void)snprintf(msg, sizeof(msg), "The value of \"value\" is out of range. It must be %s. Received %s", bbuf, rbuf);
        return jam_node_throw_err(ctx, JAM_NODE_ERR_RANGE, "ERR_OUT_OF_RANGE", msg);
    }
    int64_t val = (int64_t)vd;
    if (argc < 2 || (!JS_IsNumber(argv[1]) && (is_signed || !JS_IsUndefined(argv[1])))) {
        return jam_node_throw_invalid_arg_type(ctx, "offset", "of type number", argc >= 2 ? argv[1] : JS_UNDEFINED);
    }
    size_t off = 0;
    if (!check_uint_offset(ctx, argc >= 2 ? argv[1] : JS_UNDEFINED, len, (size_t)bl, &off)) return JS_EXCEPTION;
    uint64_t u = (uint64_t)val;
    if (magic & 1) {
        for (size_t i = (size_t)bl; i > 0; i--) { p[off + i - 1u] = (uint8_t)(u & 0xFFu); u >>= 8; }
    } else {
        for (size_t i = 0; i < (size_t)bl; i++) { p[off + i] = (uint8_t)(u & 0xFFu); u >>= 8; }
    }
    return JS_NewInt64(ctx, (int64_t)(off + (size_t)bl));
}

static JSValue buf_write_float(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    uint8_t *p = NULL; size_t len = 0;
    if (jam_web_extract_buf(ctx, this_val, 1, &p, &len) == -3) return throw_buf_invalid_arg_buf(ctx, "this", this_val);
    if (argc < 1 || !JS_IsNumber(argv[0])) {
        return jam_node_throw_invalid_arg_type(ctx, "value", "of type number", argc >= 1 ? argv[0] : JS_UNDEFINED);
    }
    double d = 0.0;
    if (JS_ToFloat64(ctx, &d, argv[0]) != 0) return JS_EXCEPTION;
    size_t off = 0;
    if (!check_uint_offset(ctx, argc >= 2 ? argv[1] : JS_UNDEFINED, len, 4u, &off)) return JS_EXCEPTION;
    float f = (float)d;
    uint32_t u = 0;
    memcpy(&u, &f, sizeof(u));
    if (magic & 1) {
        p[off] = (uint8_t)(u >> 24); p[off + 1u] = (uint8_t)((u >> 16) & 0xFFu);
        p[off + 2u] = (uint8_t)((u >> 8) & 0xFFu); p[off + 3u] = (uint8_t)(u & 0xFFu);
    } else {
        p[off] = (uint8_t)(u & 0xFFu); p[off + 1u] = (uint8_t)((u >> 8) & 0xFFu);
        p[off + 2u] = (uint8_t)((u >> 16) & 0xFFu); p[off + 3u] = (uint8_t)(u >> 24);
    }
    return JS_NewInt64(ctx, (int64_t)(off + 4u));
}

static JSValue buf_write_double(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    uint8_t *p = NULL; size_t len = 0;
    if (jam_web_extract_buf(ctx, this_val, 1, &p, &len) == -3) return throw_buf_invalid_arg_buf(ctx, "this", this_val);
    if (argc < 1 || !JS_IsNumber(argv[0])) {
        return jam_node_throw_invalid_arg_type(ctx, "value", "of type number", argc >= 1 ? argv[0] : JS_UNDEFINED);
    }
    double d = 0.0;
    if (JS_ToFloat64(ctx, &d, argv[0]) != 0) return JS_EXCEPTION;
    size_t off = 0;
    if (!check_uint_offset(ctx, argc >= 2 ? argv[1] : JS_UNDEFINED, len, 8u, &off)) return JS_EXCEPTION;
    uint64_t u = 0;
    memcpy(&u, &d, sizeof(u));
    if (magic & 1) {
        for (size_t i = 8u; i > 0; i--) { p[off + i - 1u] = (uint8_t)(u & 0xFFu); u >>= 8; }
    } else {
        for (size_t i = 0; i < 8u; i++) { p[off + i] = (uint8_t)(u & 0xFFu); u >>= 8; }
    }
    return JS_NewInt64(ctx, (int64_t)(off + 8u));
}

static bool parse_strict_bigint_u64(JSContext *ctx, JSValueConst v, bool is_signed, uint64_t *out_u) {
    JSValue sv = JS_ToString(ctx, v);
    if (JS_IsException(sv)) return false;
    const char *s = JS_ToCString(ctx, sv);
    JS_FreeValue(ctx, sv);
    if (!s) return false;
    bool neg = (s[0] == '-');
    const char *p = neg ? s + 1 : s;
    if (!is_signed && neg) {
        JS_FreeCString(ctx, s);
        return false;
    }
    uint64_t acc = 0;
    bool overflow = false;
    uint64_t max_mag = is_signed ? (neg ? ((uint64_t)INT64_MAX + 1u) : (uint64_t)INT64_MAX) : UINT64_MAX;
    for (; *p; p++) {
        if (*p < '0' || *p > '9') { overflow = true; break; }
        uint64_t d = (uint64_t)(*p - '0');
        if (acc > (max_mag - d) / 10u) { overflow = true; break; }
        acc = acc * 10u + d;
    }
    JS_FreeCString(ctx, s);
    if (overflow) return false;
    *out_u = (is_signed && neg) ? (uint64_t)(0u - acc) : acc;
    return true;
}

static JSValue buf_write_big64(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    uint8_t *p = NULL; size_t len = 0;
    if (jam_web_extract_buf(ctx, this_val, 1, &p, &len) == -3) return throw_buf_invalid_arg_buf(ctx, "this", this_val);
    if (argc < 1 || !JS_IsBigInt(argv[0])) {
        return jam_node_throw_invalid_arg_type(ctx, "value", "of type bigint", argc >= 1 ? argv[0] : JS_UNDEFINED);
    }
    bool is_signed = (magic & 2) != 0;
    uint64_t u = 0;
    if (!parse_strict_bigint_u64(ctx, argv[0], is_signed, &u)) {
        return throw_buf_oor_range(
            ctx, "value",
            is_signed ? ">= -(2n ** 63n) and < 2n ** 63n" : ">= 0n and < 2n ** 64n",
            argv[0]
        );
    }
    size_t off = 0;
    if (!check_uint_offset(ctx, argc >= 2 ? argv[1] : JS_UNDEFINED, len, 8u, &off)) return JS_EXCEPTION;
    if (magic & 1) {
        for (size_t i = 8u; i > 0; i--) { p[off + i - 1u] = (uint8_t)(u & 0xFFu); u >>= 8; }
    } else {
        for (size_t i = 0; i < 8u; i++) { p[off + i] = (uint8_t)(u & 0xFFu); u >>= 8; }
    }
    return JS_NewInt64(ctx, (int64_t)(off + 8u));
}

static const JSCFunctionListEntry kBufCtor[] = {
    JS_CFUNC_DEF("from", 1, buf_from),
    JS_CFUNC_MAGIC_DEF("alloc", 1, buf_alloc, 0),
    JS_CFUNC_MAGIC_DEF("allocUnsafe", 1, buf_alloc, 1),
    JS_CFUNC_MAGIC_DEF("allocUnsafeSlow", 1, buf_alloc, 2),
    JS_CFUNC_DEF("isBuffer", 1, buf_is_buffer),
    JS_CFUNC_DEF("isEncoding", 1, buf_is_encoding),
    JS_CFUNC_DEF("byteLength", 1, buf_byte_length),
    JS_CFUNC_DEF("stringLength", 1, buf_string_length),
    JS_CFUNC_DEF("concat", 1, buf_concat),
    JS_CFUNC_DEF("compare", 2, buf_compare_static),
};

static const JSCFunctionListEntry kBufProto[] = {
    JS_CFUNC_DEF2("toString", 0, buf_to_string, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("toLocaleString", 0, buf_to_string, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("toJSON", 0, buf_to_json, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("equals", 1, buf_equals, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("compare", 1, buf_compare, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("copy", 1, buf_copy, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("fill", 1, buf_fill, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("write", 1, buf_write, JS_PROP_C_W_E),
    JS_CFUNC_MAGIC_DEF("subarray", 0, buf_subarray_or_slice, 0),
    JS_CFUNC_MAGIC_DEF("slice", 0, buf_subarray_or_slice, 1),
    JS_CFUNC_DEF2("indexOf", 1, buf_index_of, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("lastIndexOf", 1, buf_last_index_of, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("includes", 1, buf_includes, JS_PROP_C_W_E),
    JS_CFUNC_MAGIC_DEF("swap16", 0, buf_swap, 2),
    JS_CFUNC_MAGIC_DEF("swap32", 0, buf_swap, 4),
    JS_CFUNC_MAGIC_DEF("swap64", 0, buf_swap, 8),
    JS_CFUNC_MAGIC_DEF("utf8Slice", 0, buf_enc_slice, 0),
    JS_CFUNC_MAGIC_DEF("hexSlice", 0, buf_enc_slice, 1),
    JS_CFUNC_MAGIC_DEF("base64Slice", 0, buf_enc_slice, 2),
    JS_CFUNC_MAGIC_DEF("base64urlSlice", 0, buf_enc_slice, 3),
    JS_CFUNC_MAGIC_DEF("latin1Slice", 0, buf_enc_slice, 4),
    JS_CFUNC_MAGIC_DEF("asciiSlice", 0, buf_enc_slice, 5),
    JS_CFUNC_MAGIC_DEF("ucs2Slice", 0, buf_enc_slice, 7),
    JS_CFUNC_MAGIC_DEF("utf8Write", 1, buf_enc_write, 0),
    JS_CFUNC_MAGIC_DEF("hexWrite", 1, buf_enc_write, 1),
    JS_CFUNC_MAGIC_DEF("base64Write", 1, buf_enc_write, 2),
    JS_CFUNC_MAGIC_DEF("base64urlWrite", 1, buf_enc_write, 3),
    JS_CFUNC_MAGIC_DEF("latin1Write", 1, buf_enc_write, 4),
    JS_CFUNC_MAGIC_DEF("asciiWrite", 1, buf_enc_write, 5),
    JS_CFUNC_MAGIC_DEF("ucs2Write", 1, buf_enc_write, 7),
    JS_CFUNC_DEF2("readInt8", 0, buf_read_int8, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("readUInt8", 0, buf_read_uint8, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("readUint8", 0, buf_read_uint8, JS_PROP_C_W_E),
    JS_CFUNC_MAGIC_DEF("readUInt16LE", 0, buf_read_16, 0),
    JS_CFUNC_MAGIC_DEF("readUint16LE", 0, buf_read_16, 0),
    JS_CFUNC_MAGIC_DEF("readUInt16BE", 0, buf_read_16, 1),
    JS_CFUNC_MAGIC_DEF("readUint16BE", 0, buf_read_16, 1),
    JS_CFUNC_MAGIC_DEF("readInt16LE", 0, buf_read_16, 2),
    JS_CFUNC_MAGIC_DEF("readInt16BE", 0, buf_read_16, 3),
    JS_CFUNC_MAGIC_DEF("readUInt32LE", 0, buf_read_32, 0),
    JS_CFUNC_MAGIC_DEF("readUint32LE", 0, buf_read_32, 0),
    JS_CFUNC_MAGIC_DEF("readUInt32BE", 0, buf_read_32, 1),
    JS_CFUNC_MAGIC_DEF("readUint32BE", 0, buf_read_32, 1),
    JS_CFUNC_MAGIC_DEF("readInt32LE", 0, buf_read_32, 2),
    JS_CFUNC_MAGIC_DEF("readInt32BE", 0, buf_read_32, 3),
    JS_CFUNC_MAGIC_DEF("readUIntLE", 2, buf_read_var, 0),
    JS_CFUNC_MAGIC_DEF("readUintLE", 2, buf_read_var, 0),
    JS_CFUNC_MAGIC_DEF("readUIntBE", 2, buf_read_var, 1),
    JS_CFUNC_MAGIC_DEF("readUintBE", 2, buf_read_var, 1),
    JS_CFUNC_MAGIC_DEF("readIntLE", 2, buf_read_var, 2),
    JS_CFUNC_MAGIC_DEF("readIntBE", 2, buf_read_var, 3),
    JS_CFUNC_MAGIC_DEF("readFloatLE", 0, buf_read_float, 0),
    JS_CFUNC_MAGIC_DEF("readFloatBE", 0, buf_read_float, 1),
    JS_CFUNC_MAGIC_DEF("readDoubleLE", 0, buf_read_double, 0),
    JS_CFUNC_MAGIC_DEF("readDoubleBE", 0, buf_read_double, 1),
    JS_CFUNC_MAGIC_DEF("readBigUInt64LE", 0, buf_read_big64, 0),
    JS_CFUNC_MAGIC_DEF("readBigUint64LE", 0, buf_read_big64, 0),
    JS_CFUNC_MAGIC_DEF("readBigUInt64BE", 0, buf_read_big64, 1),
    JS_CFUNC_MAGIC_DEF("readBigUint64BE", 0, buf_read_big64, 1),
    JS_CFUNC_MAGIC_DEF("readBigInt64LE", 0, buf_read_big64, 2),
    JS_CFUNC_MAGIC_DEF("readBigInt64BE", 0, buf_read_big64, 3),
    JS_CFUNC_DEF2("writeInt8", 1, buf_write_int8, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("writeUInt8", 1, buf_write_uint8, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("writeUint8", 1, buf_write_uint8, JS_PROP_C_W_E),
    JS_CFUNC_MAGIC_DEF("writeUInt16LE", 1, buf_write_16, 0),
    JS_CFUNC_MAGIC_DEF("writeUint16LE", 1, buf_write_16, 0),
    JS_CFUNC_MAGIC_DEF("writeUInt16BE", 1, buf_write_16, 1),
    JS_CFUNC_MAGIC_DEF("writeUint16BE", 1, buf_write_16, 1),
    JS_CFUNC_MAGIC_DEF("writeInt16LE", 1, buf_write_16, 2),
    JS_CFUNC_MAGIC_DEF("writeInt16BE", 1, buf_write_16, 3),
    JS_CFUNC_MAGIC_DEF("writeUInt32LE", 1, buf_write_32, 0),
    JS_CFUNC_MAGIC_DEF("writeUint32LE", 1, buf_write_32, 0),
    JS_CFUNC_MAGIC_DEF("writeUInt32BE", 1, buf_write_32, 1),
    JS_CFUNC_MAGIC_DEF("writeUint32BE", 1, buf_write_32, 1),
    JS_CFUNC_MAGIC_DEF("writeInt32LE", 1, buf_write_32, 2),
    JS_CFUNC_MAGIC_DEF("writeInt32BE", 1, buf_write_32, 3),
    JS_CFUNC_MAGIC_DEF("writeUIntLE", 3, buf_write_var, 0),
    JS_CFUNC_MAGIC_DEF("writeUintLE", 3, buf_write_var, 0),
    JS_CFUNC_MAGIC_DEF("writeUIntBE", 3, buf_write_var, 1),
    JS_CFUNC_MAGIC_DEF("writeUintBE", 3, buf_write_var, 1),
    JS_CFUNC_MAGIC_DEF("writeIntLE", 3, buf_write_var, 2),
    JS_CFUNC_MAGIC_DEF("writeIntBE", 3, buf_write_var, 3),
    JS_CFUNC_MAGIC_DEF("writeFloatLE", 1, buf_write_float, 0),
    JS_CFUNC_MAGIC_DEF("writeFloatBE", 1, buf_write_float, 1),
    JS_CFUNC_MAGIC_DEF("writeDoubleLE", 1, buf_write_double, 0),
    JS_CFUNC_MAGIC_DEF("writeDoubleBE", 1, buf_write_double, 1),
    JS_CFUNC_MAGIC_DEF("writeBigUInt64LE", 1, buf_write_big64, 0),
    JS_CFUNC_MAGIC_DEF("writeBigUint64LE", 1, buf_write_big64, 0),
    JS_CFUNC_MAGIC_DEF("writeBigUInt64BE", 1, buf_write_big64, 1),
    JS_CFUNC_MAGIC_DEF("writeBigUint64BE", 1, buf_write_big64, 1),
    JS_CFUNC_MAGIC_DEF("writeBigInt64LE", 1, buf_write_big64, 2),
    JS_CFUNC_MAGIC_DEF("writeBigInt64BE", 1, buf_write_big64, 3),
};

JSValue jam_web_build_buffer(JSContext *ctx, JamWebCtx *wc) {
    JSValue ctor = JS_NewCFunction2(ctx, buf_ctor_or_call, "Buffer", 1, JS_CFUNC_constructor_or_func, 0);
    JSValue proto = JS_NewObjectProto(ctx, wc->u8_proto);
    if (JS_IsException(ctor) || JS_IsException(proto)) {
        JS_FreeValue(ctx, ctor);
        JS_FreeValue(ctx, proto);
        return JS_EXCEPTION;
    }
    if (JS_SetPrototype(ctx, ctor, wc->u8_ctor) < 0 ||
        JS_SetConstructor(ctx, ctor, proto) < 0 ||
        JS_SetPropertyFunctionList(ctx, proto, kBufProto, (int)(sizeof(kBufProto) / sizeof(kBufProto[0]))) < 0 ||
        JS_SetPropertyFunctionList(ctx, ctor, kBufCtor, (int)(sizeof(kBufCtor) / sizeof(kBufCtor[0]))) < 0) {
        JS_FreeValue(ctx, ctor);
        JS_FreeValue(ctx, proto);
        return JS_EXCEPTION;
    }
    (void)JS_DefinePropertyValueStr(ctx, ctor, "poolSize", JS_NewUint32(ctx, BUF_POOL_SZ), JS_PROP_C_W_E);
    JSAtom p_at = JS_NewAtom(ctx, "parent");
    if (p_at != JS_ATOM_NULL) {
        JSValue g = JS_NewCFunction2(ctx, buf_parent_get, "get parent", 0, JS_CFUNC_generic, 0);
        (void)JS_DefinePropertyGetSet(ctx, proto, p_at, g, JS_UNDEFINED, JS_PROP_CONFIGURABLE);
        JS_FreeAtom(ctx, p_at);
    }
    JSAtom o_at = JS_NewAtom(ctx, "offset");
    if (o_at != JS_ATOM_NULL) {
        JSValue g = JS_NewCFunction2(ctx, buf_offset_get, "get offset", 0, JS_CFUNC_generic, 0);
        (void)JS_DefinePropertyGetSet(ctx, proto, o_at, g, JS_UNDEFINED, JS_PROP_CONFIGURABLE);
        JS_FreeAtom(ctx, o_at);
    }
    if (!JS_IsUndefined(wc->sym_inspect_custom)) {
        JSAtom ci_at = JS_ValueToAtom(ctx, wc->sym_inspect_custom);
        if (ci_at != JS_ATOM_NULL) {
            JSValue fn = JS_NewCFunction(ctx, buf_inspect_custom, "inspect", 2);
            (void)JS_DefinePropertyValueStr(ctx, proto, "inspect", JS_DupValue(ctx, fn), JS_PROP_C_W_E);
            (void)JS_DefinePropertyValue(ctx, proto, ci_at, fn, JS_PROP_C_W_E);
            JS_FreeAtom(ctx, ci_at);
        }
    }
    /* Match Node.js exact identity for *UInt* / *Uint* aliases. */
    static const char *const kUintPairs[][2] = {
        { "readUInt8", "readUint8" },
        { "readUInt16LE", "readUint16LE" },
        { "readUInt16BE", "readUint16BE" },
        { "readUInt32LE", "readUint32LE" },
        { "readUInt32BE", "readUint32BE" },
        { "readUIntLE", "readUintLE" },
        { "readUIntBE", "readUintBE" },
        { "readBigUInt64LE", "readBigUint64LE" },
        { "readBigUInt64BE", "readBigUint64BE" },
        { "writeUInt8", "writeUint8" },
        { "writeUInt16LE", "writeUint16LE" },
        { "writeUInt16BE", "writeUint16BE" },
        { "writeUInt32LE", "writeUint32LE" },
        { "writeUInt32BE", "writeUint32BE" },
        { "writeUIntLE", "writeUintLE" },
        { "writeUIntBE", "writeUintBE" },
        { "writeBigUInt64LE", "writeBigUint64LE" },
        { "writeBigUInt64BE", "writeBigUint64BE" },
    };
    for (size_t i = 0; i < sizeof(kUintPairs) / sizeof(kUintPairs[0]); i++) {
        JSValue fn = JS_GetPropertyStr(ctx, proto, kUintPairs[i][0]);
        if (!JS_IsException(fn)) {
            (void)JS_DefinePropertyValueStr(ctx, proto, kUintPairs[i][1], fn, JS_PROP_C_W_E);
        } else {
            jam_node_clear_pending_exception(ctx);
        }
    }
    /* Match Node.js exact identity: proto.toLocaleString === proto.toString. */
    {
        JSValue ts_fn = JS_GetPropertyStr(ctx, proto, "toString");
        if (!JS_IsException(ts_fn)) {
            (void)JS_DefinePropertyValueStr(ctx, proto, "toLocaleString", ts_fn, JS_PROP_C_W_E);
        } else {
            jam_node_clear_pending_exception(ctx);
        }
    }
    /* Make lastIndexOf callable with `new` so `this` is an instance of lastIndexOf (test-buffer-indexof.js). */
    {
        static const char kWrap[] =
            "(function(fn){return function lastIndexOf(val,byteOffset,encoding){return fn.apply(this,arguments);};})";
        JSValue factory = JS_Eval(ctx, kWrap, sizeof(kWrap) - 1u, "<jam:buffer>", JS_EVAL_TYPE_GLOBAL);
        if (!JS_IsException(factory) && JS_IsFunction(ctx, factory)) {
            JSValue native_lio = JS_NewCFunction(ctx, buf_last_index_of, "lastIndexOf", 1);
            if (!JS_IsException(native_lio)) {
                JSValue wrapped = JS_Call(ctx, factory, JS_UNDEFINED, 1, &native_lio);
                JS_FreeValue(ctx, native_lio);
                if (!JS_IsException(wrapped)) {
                    (void)JS_DefinePropertyValueStr(ctx, proto, "lastIndexOf", wrapped, JS_PROP_C_W_E);
                } else {
                    jam_node_clear_pending_exception(ctx);
                }
            } else {
                jam_node_clear_pending_exception(ctx);
            }
        } else {
            jam_node_clear_pending_exception(ctx);
        }
        JS_FreeValue(ctx, factory);
    }
    JS_FreeValue(ctx, proto);
    return ctor;
}
