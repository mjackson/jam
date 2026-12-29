#include "node_qjs_internal.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ============================================================================
 * node:test
 * ============================================================================ */

static JSValue nt_make_error(JSContext *ctx, const char *name, const char *code, JSValue msg_val) {
    JSValue err = JS_NewError(ctx);
    if (JS_IsException(err)) {
        JS_FreeValue(ctx, msg_val);
        return JS_EXCEPTION;
    }
    if (name) {
        (void)JS_DefinePropertyValueStr(ctx, err, "name", JS_NewString(ctx, name), JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
    }
    if (code) {
        (void)JS_DefinePropertyValueStr(ctx, err, "code", JS_NewString(ctx, code), JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
    }
    (void)JS_DefinePropertyValueStr(ctx, err, "message", msg_val, JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
    return err;
}

static JSValue nt_throw_assertion(JSContext *ctx, JSValueConst actual, JSValueConst expected, JSValueConst msg, const char *op) {
    if (JS_IsObject(msg) && JS_IsError(msg)) {
        return JS_Throw(ctx, JS_DupValue(ctx, msg));
    }
    JSValue msg_str = JS_UNDEFINED;
    if (!JS_IsUndefined(msg)) {
        msg_str = JS_ToString(ctx, msg);
        if (JS_IsException(msg_str)) return JS_EXCEPTION;
    } else {
        const char *op_s = op ? op : "assertion";
        char buf[192];
        int n = snprintf(buf, sizeof(buf), "Assertion failed (%s)", op_s);
        msg_str = JS_NewStringLen(ctx, buf, n > 0 ? (size_t)n : 0u);
    }
    JSValue err = nt_make_error(ctx, "AssertionError", "ERR_ASSERTION", msg_str);
    if (JS_IsException(err)) return JS_EXCEPTION;
    (void)JS_DefinePropertyValueStr(ctx, err, "actual", JS_DupValue(ctx, actual), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, err, "expected", JS_DupValue(ctx, expected), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, err, "operator", JS_NewString(ctx, op ? op : ""), JS_PROP_C_W_E);
    return JS_Throw(ctx, err);
}

static JSValue nt_promise_resolve_val(JSContext *ctx, JSValueConst val) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !JS_IsFunction(ctx, wc->promise_resolve)) {
        return JS_ThrowInternalError(ctx, "Promise.resolve intrinsic unavailable");
    }
    JSValue p = JS_Call(ctx, wc->promise_resolve, wc->promise_ctor, 1, &val);
    return p;
}

static JSValue nt_promise_reject_val(JSContext *ctx, JSValueConst reason) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !JS_IsFunction(ctx, wc->promise_ctor)) {
        return JS_ThrowInternalError(ctx, "Promise intrinsic unavailable");
    }
    JSValue rej = JS_GetPropertyStr(ctx, wc->promise_ctor, "reject");
    if (JS_IsException(rej)) return JS_EXCEPTION;
    JSValue p = JS_Call(ctx, rej, wc->promise_ctor, 1, &reason);
    JS_FreeValue(ctx, rej);
    return p;
}

static JSValue nt_promise_then(JSContext *ctx, JSValueConst p, JSValueConst on_ful, JSValueConst on_rej) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !JS_IsFunction(ctx, wc->promise_then)) {
        return JS_ThrowInternalError(ctx, "Promise.prototype.then intrinsic unavailable");
    }
    JSValue args[2] = { on_ful, on_rej };
    return JS_Call(ctx, wc->promise_then, p, 2, args);
}

static uint32_t nt_arr_len(JSContext *ctx, JSValueConst arr) {
    if (!JS_IsObject(arr)) return 0u;
    JSValue lv = JS_GetPropertyStr(ctx, arr, "length");
    if (JS_IsException(lv)) {
        jam_node_clear_pending_exception(ctx);
        return 0u;
    }
    uint32_t len = 0u;
    if (JS_ToUint32(ctx, &len, lv) < 0) {
        jam_node_clear_pending_exception(ctx);
        len = 0u;
    }
    JS_FreeValue(ctx, lv);
    return len;
}

static int nt_arr_push(JSContext *ctx, JSValueConst arr, JSValueConst item) {
    uint32_t len = nt_arr_len(ctx, arr);
    return JS_DefinePropertyValueUint32(ctx, arr, len, JS_DupValue(ctx, item), JS_PROP_C_W_E);
}

static JSValue nt_arr_concat2(JSContext *ctx, JSValueConst a, JSValueConst b) {
    JSValue out = JS_NewArray(ctx);
    if (JS_IsException(out)) return JS_EXCEPTION;
    uint32_t la = nt_arr_len(ctx, a);
    uint32_t lb = nt_arr_len(ctx, b);
    uint32_t idx = 0u;
    for (uint32_t i = 0u; i < la; i++) {
        JSValue v = JS_GetPropertyUint32(ctx, a, i);
        if (JS_IsException(v)) { JS_FreeValue(ctx, out); return JS_EXCEPTION; }
        (void)JS_DefinePropertyValueUint32(ctx, out, idx++, v, JS_PROP_C_W_E);
    }
    for (uint32_t i = 0u; i < lb; i++) {
        JSValue v = JS_GetPropertyUint32(ctx, b, i);
        if (JS_IsException(v)) { JS_FreeValue(ctx, out); return JS_EXCEPTION; }
        (void)JS_DefinePropertyValueUint32(ctx, out, idx++, v, JS_PROP_C_W_E);
    }
    return out;
}

static bool nt_get_bool_prop(JSContext *ctx, JSValueConst obj, const char *name) {
    if (!JS_IsObject(obj)) return false;
    JSValue v = JS_GetPropertyStr(ctx, obj, name);
    if (JS_IsException(v)) { jam_node_clear_pending_exception(ctx); return false; }
    int b = JS_ToBool(ctx, v);
    JS_FreeValue(ctx, v);
    return b > 0;
}

static uint32_t nt_get_u32_prop(JSContext *ctx, JSValueConst obj, const char *name) {
    if (!JS_IsObject(obj)) return 0u;
    JSValue v = JS_GetPropertyStr(ctx, obj, name);
    if (JS_IsException(v)) { jam_node_clear_pending_exception(ctx); return 0u; }
    uint32_t n = 0u;
    if (JS_ToUint32(ctx, &n, v) < 0) { jam_node_clear_pending_exception(ctx); n = 0u; }
    JS_FreeValue(ctx, v);
    return n;
}

static bool nt_is_thenable(JSContext *ctx, JSValueConst v) {
    if (!is_obj_or_fn(ctx, v)) return false;
    JSValue then_fn = JS_GetPropertyStr(ctx, v, "then");
    if (JS_IsException(then_fn)) {
        jam_node_clear_pending_exception(ctx);
        return false;
    }
    bool ok = JS_IsFunction(ctx, then_fn);
    JS_FreeValue(ctx, then_fn);
    return ok;
}

static bool nt_has_tag(JSContext *ctx, JSValueConst v, const char *expected_tag) {
    if (!JS_IsObject(v)) return false;
    JSValue g = JS_GetGlobalObject(ctx);
    JSValue obj = JS_GetPropertyStr(ctx, g, "Object");
    JS_FreeValue(ctx, g);
    JSValue proto = JS_GetPropertyStr(ctx, obj, "prototype");
    JS_FreeValue(ctx, obj);
    JSValue to_str = JS_GetPropertyStr(ctx, proto, "toString");
    JS_FreeValue(ctx, proto);
    JSValue tag = JS_Call(ctx, to_str, v, 0, NULL);
    JS_FreeValue(ctx, to_str);
    if (JS_IsException(tag)) { jam_node_clear_pending_exception(ctx); return false; }
    const char *ts = JS_ToCString(ctx, tag);
    bool match = ts && strcmp(ts, expected_tag) == 0;
    if (ts) JS_FreeCString(ctx, ts);
    JS_FreeValue(ctx, tag);
    return match;
}

static bool nt_is_regexp(JSContext *ctx, JSValueConst v) {
    return JS_IsObject(v) && nt_has_tag(ctx, v, "[object RegExp]");
}

static bool nt_regexp_test(JSContext *ctx, JSValueConst re, JSValueConst str_val) {
    JSValue test_fn = JS_GetPropertyStr(ctx, re, "test");
    if (JS_IsException(test_fn) || !JS_IsFunction(ctx, test_fn)) {
        jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, test_fn);
        return false;
    }
    JSValue res = JS_Call(ctx, test_fn, re, 1, &str_val);
    JS_FreeValue(ctx, test_fn);
    if (JS_IsException(res)) {
        jam_node_clear_pending_exception(ctx);
        return false;
    }
    int ok = JS_ToBool(ctx, res);
    JS_FreeValue(ctx, res);
    return ok > 0;
}

static bool nt_strict_loose_eq(JSContext *ctx, JSValueConst a, JSValueConst b, bool strict) {
    if (strict) {
        return JS_IsSameValue(ctx, a, b);
    }
    if (JS_IsStrictEqual(ctx, a, b)) return true;
    int32_t ta = JS_VALUE_GET_TAG(a);
    int32_t tb = JS_VALUE_GET_TAG(b);
    if ((ta == JS_TAG_NULL && tb == JS_TAG_UNDEFINED) || (ta == JS_TAG_UNDEFINED && tb == JS_TAG_NULL)) {
        return true;
    }
    if (JS_IsNumber(a) && JS_IsNumber(b)) {
        double da = 0.0, db = 0.0;
        if (JS_ToFloat64(ctx, &da, a) == 0 && JS_ToFloat64(ctx, &db, b) == 0) {
            return da == db;
        }
        jam_node_clear_pending_exception(ctx);
        return false;
    }
    if ((JS_IsString(a) && JS_IsNumber(b)) || (JS_IsNumber(a) && JS_IsString(b))) {
        double da = 0.0, db = 0.0;
        if (JS_ToFloat64(ctx, &da, a) == 0 && JS_ToFloat64(ctx, &db, b) == 0) {
            return da == db;
        }
        jam_node_clear_pending_exception(ctx);
        return false;
    }
    if (JS_IsBool(a)) {
        double da = JS_ToBool(ctx, a) ? 1.0 : 0.0;
        JSValue na = JS_NewFloat64(ctx, da);
        bool eq = nt_strict_loose_eq(ctx, na, b, false);
        JS_FreeValue(ctx, na);
        return eq;
    }
    if (JS_IsBool(b)) {
        double db = JS_ToBool(ctx, b) ? 1.0 : 0.0;
        JSValue nb = JS_NewFloat64(ctx, db);
        bool eq = nt_strict_loose_eq(ctx, a, nb, false);
        JS_FreeValue(ctx, nb);
        return eq;
    }
    return false;
}

typedef struct NtSeenPair {
    JSValueConst a;
    JSValueConst b;
} NtSeenPair;

static bool nt_deep_eq_inner(
    JSContext *ctx,
    JSValueConst a,
    JSValueConst b,
    bool strict,
    NtSeenPair *seen,
    size_t seen_len,
    uint32_t depth
) {
    if (depth > 64u) return false;
    if (strict ? JS_IsSameValue(ctx, a, b) : JS_IsStrictEqual(ctx, a, b)) return true;
    if (!JS_IsObject(a) || !JS_IsObject(b)) {
        return !strict && nt_strict_loose_eq(ctx, a, b, false);
    }
    for (size_t i = 0; i < seen_len; i++) {
        if (JS_VALUE_GET_PTR(seen[i].a) == JS_VALUE_GET_PTR(a) &&
            JS_VALUE_GET_PTR(seen[i].b) == JS_VALUE_GET_PTR(b)) {
            return true;
        }
    }
    if (seen_len >= 128u) return false;
    seen[seen_len].a = a;
    seen[seen_len].b = b;
    seen_len++;

    if (strict) {
        JSValue pa = JS_GetPrototype(ctx, a);
        JSValue pb = JS_GetPrototype(ctx, b);
        bool same_proto = JS_IsSameValue(ctx, pa, pb);
        JS_FreeValue(ctx, pa);
        JS_FreeValue(ctx, pb);
        if (!same_proto) return false;
    }

    if (nt_has_tag(ctx, a, "[object Date]") && nt_has_tag(ctx, b, "[object Date]")) {
        JSValue gt_a = JS_GetPropertyStr(ctx, a, "getTime");
        JSValue gt_b = JS_GetPropertyStr(ctx, b, "getTime");
        JSValue ta = JS_Call(ctx, gt_a, a, 0, NULL);
        JSValue tb = JS_Call(ctx, gt_b, b, 0, NULL);
        JS_FreeValue(ctx, gt_a);
        JS_FreeValue(ctx, gt_b);
        bool eq = !JS_IsException(ta) && !JS_IsException(tb) && JS_IsSameValue(ctx, ta, tb);
        jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, ta);
        JS_FreeValue(ctx, tb);
        return eq;
    }
    if (nt_is_regexp(ctx, a) && nt_is_regexp(ctx, b)) {
        JSValue sa = JS_GetPropertyStr(ctx, a, "source");
        JSValue sb = JS_GetPropertyStr(ctx, b, "source");
        JSValue fa = JS_GetPropertyStr(ctx, a, "flags");
        JSValue fb = JS_GetPropertyStr(ctx, b, "flags");
        bool eq = JS_IsSameValue(ctx, sa, sb) && JS_IsSameValue(ctx, fa, fb);
        JS_FreeValue(ctx, sa); JS_FreeValue(ctx, sb);
        JS_FreeValue(ctx, fa); JS_FreeValue(ctx, fb);
        return eq;
    }
    {
        size_t la = 0u, lb = 0u;
        uint8_t *ba = JS_GetArrayBuffer(ctx, &la, a);
        uint8_t *bb = JS_GetArrayBuffer(ctx, &lb, b);
        if (ba || bb) {
            if (!ba || !bb || la != lb) {
                jam_node_clear_pending_exception(ctx);
                return false;
            }
            return la == 0u || memcmp(ba, bb, la) == 0;
        }
        jam_node_clear_pending_exception(ctx);
    }
    {
        int taa = JS_GetTypedArrayType(a);
        int tab = JS_GetTypedArrayType(b);
        if (taa >= 0 || tab >= 0) {
            if (taa < 0 || tab < 0) return false;
            if (strict && taa != tab) return false;
            size_t oa = 0u, la = 0u, ob = 0u, lb = 0u, asa = 0u, asb = 0u;
            JSValue aba = JS_GetTypedArrayBuffer(ctx, a, &oa, &la, NULL);
            JSValue abb = JS_GetTypedArrayBuffer(ctx, b, &ob, &lb, NULL);
            if (JS_IsException(aba) || JS_IsException(abb)) {
                jam_node_clear_pending_exception(ctx);
                JS_FreeValue(ctx, aba);
                JS_FreeValue(ctx, abb);
                return false;
            }
            uint8_t *pa = JS_GetArrayBuffer(ctx, &asa, aba);
            uint8_t *pb = JS_GetArrayBuffer(ctx, &asb, abb);
            bool eq = pa && pb && la == lb && oa <= asa && la <= asa - oa && ob <= asb && lb <= asb - ob &&
                      (la == 0u || memcmp(pa + oa, pb + ob, la) == 0);
            JS_FreeValue(ctx, aba);
            JS_FreeValue(ctx, abb);
            return eq;
        }
    }
    if (JS_IsDataView(a) || JS_IsDataView(b)) {
        if (!JS_IsDataView(a) || !JS_IsDataView(b)) return false;
        uint32_t la = nt_get_u32_prop(ctx, a, "byteLength");
        uint32_t lb = nt_get_u32_prop(ctx, b, "byteLength");
        if (la != lb) return false;
        JSValue ga = JS_GetPropertyStr(ctx, a, "getUint8");
        JSValue gb = JS_GetPropertyStr(ctx, b, "getUint8");
        bool eq = true;
        for (uint32_t i = 0u; i < la; i++) {
            JSValue iv = JS_NewUint32(ctx, i);
            JSValue va = JS_Call(ctx, ga, a, 1, &iv);
            JSValue vb = JS_Call(ctx, gb, b, 1, &iv);
            JS_FreeValue(ctx, iv);
            bool same = !JS_IsException(va) && !JS_IsException(vb) && JS_IsSameValue(ctx, va, vb);
            jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, va);
            JS_FreeValue(ctx, vb);
            if (!same) { eq = false; break; }
        }
        JS_FreeValue(ctx, ga);
        JS_FreeValue(ctx, gb);
        return eq;
    }
    if (JS_IsArray(a) || JS_IsArray(b)) {
        if (!JS_IsArray(a) || !JS_IsArray(b)) return false;
        uint32_t la = nt_arr_len(ctx, a);
        uint32_t lb = nt_arr_len(ctx, b);
        if (la != lb) return false;
        for (uint32_t i = 0u; i < la; i++) {
            JSValue va = JS_GetPropertyUint32(ctx, a, i);
            JSValue vb = JS_GetPropertyUint32(ctx, b, i);
            bool ok = !JS_IsException(va) && !JS_IsException(vb) &&
                      nt_deep_eq_inner(ctx, va, vb, strict, seen, seen_len, depth + 1u);
            jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, va);
            JS_FreeValue(ctx, vb);
            if (!ok) return false;
        }
        return true;
    }
    if (JS_IsError(a) || JS_IsError(b)) {
        if (!JS_IsError(a) || !JS_IsError(b)) return false;
        static const char *const kEF[3] = { "name", "message", "code" };
        for (int i = 0; i < 3; i++) {
            JSValue va = JS_GetPropertyStr(ctx, a, kEF[i]);
            JSValue vb = JS_GetPropertyStr(ctx, b, kEF[i]);
            bool ok = nt_deep_eq_inner(ctx, va, vb, strict, seen, seen_len, depth + 1u);
            JS_FreeValue(ctx, va);
            JS_FreeValue(ctx, vb);
            if (!ok) return false;
        }
    }
    if (nt_has_tag(ctx, a, "[object Map]") && nt_has_tag(ctx, b, "[object Map]")) {
        uint32_t sa = nt_get_u32_prop(ctx, a, "size");
        uint32_t sb = nt_get_u32_prop(ctx, b, "size");
        if (sa != sb) return false;
        JSValue g = JS_GetGlobalObject(ctx);
        JSValue arr_c = JS_GetPropertyStr(ctx, g, "Array");
        JS_FreeValue(ctx, g);
        JSValue from_fn = JS_GetPropertyStr(ctx, arr_c, "from");
        JS_FreeValue(ctx, arr_c);
        JSValue ent_a_fn = JS_GetPropertyStr(ctx, a, "entries");
        JSValue ent_b_fn = JS_GetPropertyStr(ctx, b, "entries");
        JSValue it_a = JS_Call(ctx, ent_a_fn, a, 0, NULL);
        JSValue it_b = JS_Call(ctx, ent_b_fn, b, 0, NULL);
        JS_FreeValue(ctx, ent_a_fn); JS_FreeValue(ctx, ent_b_fn);
        JSValue list_a = JS_Call(ctx, from_fn, JS_UNDEFINED, 1, &it_a);
        JSValue list_b = JS_Call(ctx, from_fn, JS_UNDEFINED, 1, &it_b);
        JS_FreeValue(ctx, from_fn);
        JS_FreeValue(ctx, it_a); JS_FreeValue(ctx, it_b);
        bool eq = true;
        bool *used = sb > 0u ? (bool *)calloc(sb, sizeof(bool)) : NULL;
        for (uint32_t i = 0u; i < sa && eq; i++) {
            JSValue pa = JS_GetPropertyUint32(ctx, list_a, i);
            JSValue ka = JS_GetPropertyUint32(ctx, pa, 0u);
            JSValue va = JS_GetPropertyUint32(ctx, pa, 1u);
            JS_FreeValue(ctx, pa);
            bool found = false;
            for (uint32_t j = 0u; j < sb; j++) {
                if (used && used[j]) continue;
                JSValue pb = JS_GetPropertyUint32(ctx, list_b, j);
                JSValue kb = JS_GetPropertyUint32(ctx, pb, 0u);
                JSValue vb = JS_GetPropertyUint32(ctx, pb, 1u);
                JS_FreeValue(ctx, pb);
                bool ok = nt_deep_eq_inner(ctx, ka, kb, strict, seen, seen_len, depth + 1u) &&
                          nt_deep_eq_inner(ctx, va, vb, strict, seen, seen_len, depth + 1u);
                JS_FreeValue(ctx, kb); JS_FreeValue(ctx, vb);
                if (ok) {
                    if (used) used[j] = true;
                    found = true;
                    break;
                }
            }
            JS_FreeValue(ctx, ka); JS_FreeValue(ctx, va);
            if (!found) eq = false;
        }
        free(used);
        JS_FreeValue(ctx, list_a); JS_FreeValue(ctx, list_b);
        return eq;
    }
    if (nt_has_tag(ctx, a, "[object Set]") && nt_has_tag(ctx, b, "[object Set]")) {
        uint32_t sa = nt_get_u32_prop(ctx, a, "size");
        uint32_t sb = nt_get_u32_prop(ctx, b, "size");
        if (sa != sb) return false;
        JSValue g = JS_GetGlobalObject(ctx);
        JSValue arr_c = JS_GetPropertyStr(ctx, g, "Array");
        JS_FreeValue(ctx, g);
        JSValue from_fn = JS_GetPropertyStr(ctx, arr_c, "from");
        JS_FreeValue(ctx, arr_c);
        JSValue val_a_fn = JS_GetPropertyStr(ctx, a, "values");
        JSValue val_b_fn = JS_GetPropertyStr(ctx, b, "values");
        JSValue it_a = JS_Call(ctx, val_a_fn, a, 0, NULL);
        JSValue it_b = JS_Call(ctx, val_b_fn, b, 0, NULL);
        JS_FreeValue(ctx, val_a_fn); JS_FreeValue(ctx, val_b_fn);
        JSValue list_a = JS_Call(ctx, from_fn, JS_UNDEFINED, 1, &it_a);
        JSValue list_b = JS_Call(ctx, from_fn, JS_UNDEFINED, 1, &it_b);
        JS_FreeValue(ctx, from_fn);
        JS_FreeValue(ctx, it_a); JS_FreeValue(ctx, it_b);
        bool eq = true;
        bool *used = sb > 0u ? (bool *)calloc(sb, sizeof(bool)) : NULL;
        for (uint32_t i = 0u; i < sa && eq; i++) {
            JSValue va = JS_GetPropertyUint32(ctx, list_a, i);
            bool found = false;
            for (uint32_t j = 0u; j < sb; j++) {
                if (used && used[j]) continue;
                JSValue vb = JS_GetPropertyUint32(ctx, list_b, j);
                bool ok = nt_deep_eq_inner(ctx, va, vb, strict, seen, seen_len, depth + 1u);
                JS_FreeValue(ctx, vb);
                if (ok) {
                    if (used) used[j] = true;
                    found = true;
                    break;
                }
            }
            JS_FreeValue(ctx, va);
            if (!found) eq = false;
        }
        free(used);
        JS_FreeValue(ctx, list_a); JS_FreeValue(ctx, list_b);
        return eq;
    }

    int flags = JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY | (strict ? JS_GPN_SYMBOL_MASK : 0);
    JSPropertyEnum *pa = NULL, *pb = NULL;
    uint32_t ca = 0u, cb = 0u;
    if (JS_GetOwnPropertyNames(ctx, &pa, &ca, a, flags) < 0 ||
        JS_GetOwnPropertyNames(ctx, &pb, &cb, b, flags) < 0) {
        jam_node_clear_pending_exception(ctx);
        JS_FreePropertyEnum(ctx, pa, ca);
        JS_FreePropertyEnum(ctx, pb, cb);
        return false;
    }
    JS_FreePropertyEnum(ctx, pb, cb);
    if (ca != cb) {
        JS_FreePropertyEnum(ctx, pa, ca);
        return false;
    }
    bool eq = true;
    for (uint32_t i = 0u; i < ca; i++) {
        JSAtom at = pa[i].atom;
        int has = JS_HasProperty(ctx, b, at);
        if (has <= 0) { eq = false; break; }
        JSPropertyDescriptor desc;
        int hd = JS_GetOwnProperty(ctx, &desc, b, at);
        if (hd <= 0) { eq = false; break; }
        JS_FreeValue(ctx, desc.value);
        JS_FreeValue(ctx, desc.getter);
        JS_FreeValue(ctx, desc.setter);
        if ((desc.flags & JS_PROP_ENUMERABLE) == 0) { eq = false; break; }
        JSValue va = JS_GetProperty(ctx, a, at);
        JSValue vb = JS_GetProperty(ctx, b, at);
        bool ok = !JS_IsException(va) && !JS_IsException(vb) &&
                  nt_deep_eq_inner(ctx, va, vb, strict, seen, seen_len, depth + 1u);
        jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, va);
        JS_FreeValue(ctx, vb);
        if (!ok) { eq = false; break; }
    }
    JS_FreePropertyEnum(ctx, pa, ca);
    return eq;
}

static bool nt_deep_eq(JSContext *ctx, JSValueConst a, JSValueConst b, bool strict) {
    NtSeenPair seen[128];
    return nt_deep_eq_inner(ctx, a, b, strict, seen, 0u, 0u);
}

static int nt_check_expected_error(
    JSContext *ctx,
    JSValueConst actual,
    JSValueConst expected,
    JSValueConst msg,
    const char *op
) {
    if (JS_IsUndefined(expected) || JS_IsNull(expected)) return 0;
    if (nt_is_regexp(ctx, expected)) {
        JSValue s = JS_ToString(ctx, actual);
        bool ok = !JS_IsException(s) && nt_regexp_test(ctx, expected, s);
        jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, s);
        if (!ok) {
            (void)nt_throw_assertion(ctx, actual, expected, msg, op);
            return -1;
        }
        return 0;
    }
    if (JS_IsFunction(ctx, expected)) {
        JSValue proto = JS_GetPropertyStr(ctx, expected, "prototype");
        bool is_inst = !JS_IsException(proto) && JS_IsObject(proto) && JS_IsInstanceOf(ctx, actual, expected) > 0;
        jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, proto);
        if (is_inst) return 0;
        JSValue res = JS_Call(ctx, expected, JS_UNDEFINED, 1, &actual);
        if (JS_IsException(res)) return -1;
        bool ok = JS_IsStrictEqual(ctx, res, JS_TRUE);
        JS_FreeValue(ctx, res);
        if (!ok) {
            (void)nt_throw_assertion(ctx, actual, expected, msg, op);
            return -1;
        }
        return 0;
    }
    if (JS_IsObject(expected)) {
        if (!JS_IsObject(actual)) {
            (void)nt_throw_assertion(ctx, actual, expected, msg, op);
            return -1;
        }
        JSPropertyEnum *tab = NULL;
        uint32_t count = 0u;
        if (JS_GetOwnPropertyNames(ctx, &tab, &count, expected, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0) {
            return -1;
        }
        int rc = 0;
        for (uint32_t i = 0u; i < count; i++) {
            JSValue ev = JS_GetProperty(ctx, expected, tab[i].atom);
            JSValue av = JS_GetProperty(ctx, actual, tab[i].atom);
            bool ok = false;
            if (nt_is_regexp(ctx, ev)) {
                ok = JS_IsString(av) && nt_regexp_test(ctx, ev, av);
            } else {
                ok = nt_deep_eq(ctx, av, ev, true);
            }
            JS_FreeValue(ctx, ev);
            JS_FreeValue(ctx, av);
            if (!ok) {
                (void)nt_throw_assertion(ctx, actual, expected, msg, op);
                rc = -1;
                break;
            }
        }
        JS_FreePropertyEnum(ctx, tab, count);
        return rc;
    }
    if (JS_IsString(expected)) {
        (void)nt_throw_assertion(ctx, actual, expected, expected, op);
        return -1;
    }
    return 0;
}

static void nt_bump_plan_assert(JSContext *ctx, JSValueConst ctx_state) {
    if (!JS_IsObject(ctx_state)) return;
    uint32_t cur = nt_get_u32_prop(ctx, ctx_state, "assertCount");
    (void)JS_SetPropertyStr(ctx, ctx_state, "assertCount", JS_NewUint32(ctx, cur + 1u));
}

enum {
    NT_A_OK = 0,
    NT_A_STRICT_EQ,
    NT_A_NOT_STRICT_EQ,
    NT_A_EQ,
    NT_A_NOT_EQ,
    NT_A_DEEP_STRICT_EQ,
    NT_A_NOT_DEEP_STRICT_EQ,
    NT_A_DEEP_EQ,
    NT_A_NOT_DEEP_EQ,
    NT_A_THROWS,
    NT_A_DOES_NOT_THROW,
    NT_A_MATCH,
    NT_A_DOES_NOT_MATCH,
    NT_A_IF_ERROR,
    NT_A_FAIL,
};

static JSValue nt_assert_sync_fn(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val;
    nt_bump_plan_assert(ctx, fd[0]);
    JSValueConst a = argc > 0 ? argv[0] : JS_UNDEFINED;
    JSValueConst b = argc > 1 ? argv[1] : JS_UNDEFINED;
    JSValueConst m = argc > 2 ? argv[2] : JS_UNDEFINED;
    switch (magic) {
        case NT_A_OK:
            if (JS_ToBool(ctx, a) <= 0) return nt_throw_assertion(ctx, a, JS_TRUE, argc > 1 ? argv[1] : JS_UNDEFINED, "ok");
            return JS_UNDEFINED;
        case NT_A_STRICT_EQ:
            if (!JS_IsSameValue(ctx, a, b)) return nt_throw_assertion(ctx, a, b, m, "strictEqual");
            return JS_UNDEFINED;
        case NT_A_NOT_STRICT_EQ:
            if (JS_IsSameValue(ctx, a, b)) return nt_throw_assertion(ctx, a, b, m, "notStrictEqual");
            return JS_UNDEFINED;
        case NT_A_EQ:
            if (!nt_strict_loose_eq(ctx, a, b, false)) return nt_throw_assertion(ctx, a, b, m, "==");
            return JS_UNDEFINED;
        case NT_A_NOT_EQ:
            if (nt_strict_loose_eq(ctx, a, b, false)) return nt_throw_assertion(ctx, a, b, m, "!=");
            return JS_UNDEFINED;
        case NT_A_DEEP_STRICT_EQ:
            if (!nt_deep_eq(ctx, a, b, true)) return nt_throw_assertion(ctx, a, b, m, "deepStrictEqual");
            return JS_UNDEFINED;
        case NT_A_NOT_DEEP_STRICT_EQ:
            if (nt_deep_eq(ctx, a, b, true)) return nt_throw_assertion(ctx, a, b, m, "notDeepStrictEqual");
            return JS_UNDEFINED;
        case NT_A_DEEP_EQ:
            if (!nt_deep_eq(ctx, a, b, false)) return nt_throw_assertion(ctx, a, b, m, "deepEqual");
            return JS_UNDEFINED;
        case NT_A_NOT_DEEP_EQ:
            if (nt_deep_eq(ctx, a, b, false)) return nt_throw_assertion(ctx, a, b, m, "notDeepEqual");
            return JS_UNDEFINED;
        case NT_A_THROWS: {
            if (!JS_IsFunction(ctx, a)) return JS_ThrowTypeError(ctx, "The \"fn\" argument must be of type function");
            JSValue rv = JS_Call(ctx, a, JS_UNDEFINED, 0, NULL);
            if (!JS_IsException(rv)) {
                JS_FreeValue(ctx, rv);
                return nt_throw_assertion(ctx, JS_UNDEFINED, b, m, "throws");
            }
            JSValue exc = JS_GetException(ctx);
            int rc = nt_check_expected_error(ctx, exc, b, m, "throws");
            JS_FreeValue(ctx, exc);
            return rc < 0 ? JS_EXCEPTION : JS_UNDEFINED;
        }
        case NT_A_DOES_NOT_THROW: {
            if (!JS_IsFunction(ctx, a)) return JS_ThrowTypeError(ctx, "The \"fn\" argument must be of type function");
            JSValue rv = JS_Call(ctx, a, JS_UNDEFINED, 0, NULL);
            if (!JS_IsException(rv)) { JS_FreeValue(ctx, rv); return JS_UNDEFINED; }
            JSValue exc = JS_GetException(ctx);
            JSValue res = nt_throw_assertion(ctx, exc, JS_UNDEFINED, argc > 1 ? argv[1] : JS_UNDEFINED, "doesNotThrow");
            JS_FreeValue(ctx, exc);
            return res;
        }
        case NT_A_MATCH:
            if (!nt_is_regexp(ctx, b)) return JS_ThrowTypeError(ctx, "The \"regexp\" argument must be an instance of RegExp");
            if (!JS_IsString(a) || !nt_regexp_test(ctx, b, a)) return nt_throw_assertion(ctx, a, b, m, "match");
            return JS_UNDEFINED;
        case NT_A_DOES_NOT_MATCH:
            if (!nt_is_regexp(ctx, b)) return JS_ThrowTypeError(ctx, "The \"regexp\" argument must be an instance of RegExp");
            if (JS_IsString(a) && nt_regexp_test(ctx, b, a)) return nt_throw_assertion(ctx, a, b, m, "doesNotMatch");
            return JS_UNDEFINED;
        case NT_A_IF_ERROR:
            if (!JS_IsNull(a) && !JS_IsUndefined(a)) {
                if (JS_IsObject(a) && JS_IsError(a)) return JS_Throw(ctx, JS_DupValue(ctx, a));
                return nt_throw_assertion(ctx, a, JS_NULL, JS_UNDEFINED, "ifError");
            }
            return JS_UNDEFINED;
        case NT_A_FAIL:
            return nt_throw_assertion(ctx, a, b, argc == 1 ? a : m, "fail");
        default:
            return JS_UNDEFINED;
    }
}

static JSValue nt_rejects_ok_cb(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv;
    if (magic == 0) {
        return nt_throw_assertion(ctx, JS_UNDEFINED, fd[0], fd[1], "rejects");
    }
    return JS_UNDEFINED;
}

static JSValue nt_rejects_err_cb(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val;
    JSValueConst exc = argc > 0 ? argv[0] : JS_UNDEFINED;
    if (magic == 0) {
        int rc = nt_check_expected_error(ctx, exc, fd[0], fd[1], "rejects");
        return rc < 0 ? JS_EXCEPTION : JS_UNDEFINED;
    }
    return nt_throw_assertion(ctx, exc, JS_UNDEFINED, fd[1], "doesNotReject");
}

static JSValue nt_assert_async_fn(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val;
    nt_bump_plan_assert(ctx, fd[0]);
    JSValueConst fn_or_p = argc > 0 ? argv[0] : JS_UNDEFINED;
    JSValueConst expected = argc > 1 ? argv[1] : JS_UNDEFINED;
    JSValueConst msg = argc > 2 ? argv[2] : JS_UNDEFINED;
    JSValue p = JS_UNDEFINED;
    if (JS_IsFunction(ctx, fn_or_p)) {
        JSValue rv = JS_Call(ctx, fn_or_p, JS_UNDEFINED, 0, NULL);
        if (JS_IsException(rv)) {
            JSValue exc = JS_GetException(ctx);
            p = nt_promise_reject_val(ctx, exc);
            JS_FreeValue(ctx, exc);
        } else {
            p = nt_promise_resolve_val(ctx, rv);
            JS_FreeValue(ctx, rv);
        }
    } else {
        p = nt_promise_resolve_val(ctx, fn_or_p);
    }
    if (JS_IsException(p)) return JS_EXCEPTION;
    JSValue cfd[2] = { expected, msg };
    JSValue on_ok = JS_NewCFunctionData(ctx, nt_rejects_ok_cb, 1, magic, 2, cfd);
    JSValue on_err = JS_NewCFunctionData(ctx, nt_rejects_err_cb, 1, magic, 2, cfd);
    if (JS_IsException(on_ok) || JS_IsException(on_err)) {
        JS_FreeValue(ctx, on_ok);
        JS_FreeValue(ctx, on_err);
        JS_FreeValue(ctx, p);
        return JS_EXCEPTION;
    }
    JSValue out = nt_promise_then(ctx, p, on_ok, on_err);
    JS_FreeValue(ctx, on_ok);
    JS_FreeValue(ctx, on_err);
    JS_FreeValue(ctx, p);
    return out;
}

static JSValue nt_build_assert(JSContext *ctx, JSValueConst ctx_state) {
    JSValue obj = JS_NewObject(ctx);
    if (JS_IsException(obj)) return JS_EXCEPTION;
    JSValue fd[1] = { ctx_state };
    static const struct { const char *name; int arity; int magic; } kSync[] = {
        { "ok", 1, NT_A_OK },
        { "strictEqual", 2, NT_A_STRICT_EQ },
        { "notStrictEqual", 2, NT_A_NOT_STRICT_EQ },
        { "equal", 2, NT_A_EQ },
        { "notEqual", 2, NT_A_NOT_EQ },
        { "deepStrictEqual", 2, NT_A_DEEP_STRICT_EQ },
        { "notDeepStrictEqual", 2, NT_A_NOT_DEEP_STRICT_EQ },
        { "deepEqual", 2, NT_A_DEEP_EQ },
        { "notDeepEqual", 2, NT_A_NOT_DEEP_EQ },
        { "throws", 2, NT_A_THROWS },
        { "doesNotThrow", 1, NT_A_DOES_NOT_THROW },
        { "match", 2, NT_A_MATCH },
        { "doesNotMatch", 2, NT_A_DOES_NOT_MATCH },
        { "ifError", 1, NT_A_IF_ERROR },
        { "fail", 1, NT_A_FAIL },
    };
    for (size_t i = 0; i < sizeof(kSync) / sizeof(kSync[0]); i++) {
        JSValue fn = JS_NewCFunctionData(ctx, nt_assert_sync_fn, kSync[i].arity, kSync[i].magic, 1, fd);
        if (JS_IsException(fn)) { JS_FreeValue(ctx, obj); return JS_EXCEPTION; }
        (void)JS_DefinePropertyValueStr(ctx, obj, kSync[i].name, fn, JS_PROP_C_W_E);
    }
    JSValue rej = JS_NewCFunctionData(ctx, nt_assert_async_fn, 2, 0, 1, fd);
    JSValue dnr = JS_NewCFunctionData(ctx, nt_assert_async_fn, 1, 1, 1, fd);
    if (JS_IsException(rej) || JS_IsException(dnr)) {
        JS_FreeValue(ctx, rej); JS_FreeValue(ctx, dnr); JS_FreeValue(ctx, obj);
        return JS_EXCEPTION;
    }
    (void)JS_DefinePropertyValueStr(ctx, obj, "rejects", rej, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, obj, "doesNotReject", dnr, JS_PROP_C_W_E);
    return obj;
}

/* ---- MockTracker ---- */

static JSValue nt_mock_call_count(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JSValue calls = JS_GetPropertyStr(ctx, fd[0], "calls");
    uint32_t len = nt_arr_len(ctx, calls);
    JS_FreeValue(ctx, calls);
    return JS_NewUint32(ctx, len);
}

static JSValue nt_mock_set_impl(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
        return JS_ThrowTypeError(ctx, "implementation must be a function");
    }
    if (magic == 0) {
        (void)JS_SetPropertyStr(ctx, fd[0], "impl", JS_DupValue(ctx, argv[0]));
    } else {
        JSValue once_q = JS_GetPropertyStr(ctx, fd[0], "onceQueue");
        if (JS_IsObject(once_q)) (void)nt_arr_push(ctx, once_q, argv[0]);
        JS_FreeValue(ctx, once_q);
    }
    return JS_UNDEFINED;
}

static JSValue nt_mock_reset_calls(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    (void)JS_SetPropertyStr(ctx, fd[0], "calls", JS_NewArray(ctx));
    return JS_UNDEFINED;
}

static JSValue nt_mock_restore_one(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JSValue orig = JS_GetPropertyStr(ctx, fd[0], "orig");
    (void)JS_SetPropertyStr(ctx, fd[0], "impl", orig);
    (void)JS_SetPropertyStr(ctx, fd[0], "onceQueue", JS_NewArray(ctx));
    return JS_UNDEFINED;
}

static JSValue nt_mock_wrapper(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)magic;
    JSValue meta = fd[0];
    JSValue active = JS_UNDEFINED;
    JSValue once_q = JS_GetPropertyStr(ctx, meta, "onceQueue");
    uint32_t oq_len = nt_arr_len(ctx, once_q);
    if (oq_len > 0u) {
        active = JS_GetPropertyUint32(ctx, once_q, 0u);
        JSValue next_q = JS_NewArray(ctx);
        for (uint32_t i = 1u; i < oq_len; i++) {
            JSValue item = JS_GetPropertyUint32(ctx, once_q, i);
            (void)JS_DefinePropertyValueUint32(ctx, next_q, i - 1u, item, JS_PROP_C_W_E);
        }
        (void)JS_SetPropertyStr(ctx, meta, "onceQueue", next_q);
    } else {
        active = JS_GetPropertyStr(ctx, meta, "impl");
    }
    JS_FreeValue(ctx, once_q);

    JSValue call_args = JS_NewArray(ctx);
    for (int i = 0; i < argc; i++) {
        (void)JS_DefinePropertyValueUint32(ctx, call_args, (uint32_t)i, JS_DupValue(ctx, argv[i]), JS_PROP_C_W_E);
    }
    JSValue rec = JS_NewObject(ctx);
    (void)JS_DefinePropertyValueStr(ctx, rec, "arguments", call_args, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, rec, "this", JS_DupValue(ctx, this_val), JS_PROP_C_W_E);

    JSValue rv = JS_UNDEFINED;
    bool threw = false;
    JSValue exc = JS_UNDEFINED;
    if (JS_IsFunction(ctx, active)) {
        rv = JS_Call(ctx, active, this_val, argc, argv);
        if (JS_IsException(rv)) {
            threw = true;
            exc = JS_GetException(ctx);
            rv = JS_UNDEFINED;
        }
    }
    JS_FreeValue(ctx, active);

    (void)JS_DefinePropertyValueStr(ctx, rec, "result", threw ? JS_UNDEFINED : JS_DupValue(ctx, rv), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, rec, "error", threw ? JS_DupValue(ctx, exc) : JS_UNDEFINED, JS_PROP_C_W_E);
    JSValue calls = JS_GetPropertyStr(ctx, meta, "calls");
    if (JS_IsObject(calls)) (void)nt_arr_push(ctx, calls, rec);
    JS_FreeValue(ctx, calls);
    JS_FreeValue(ctx, rec);
    if (threw) return JS_Throw(ctx, exc);
    return rv;
}

static JSValue nt_noop_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)ctx; (void)this_val; (void)argc; (void)argv;
    return JS_UNDEFINED;
}

static JSValue nt_mock_fn(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic; (void)fd;
    JSValue orig = JS_UNDEFINED;
    JSValue impl = JS_UNDEFINED;
    if (argc >= 2 && JS_IsFunction(ctx, argv[1])) {
        orig = JS_IsFunction(ctx, argv[0]) ? JS_DupValue(ctx, argv[0]) : JS_NewCFunction(ctx, nt_noop_fn, "", 0);
        impl = JS_DupValue(ctx, argv[1]);
    } else if (argc >= 1 && JS_IsFunction(ctx, argv[0])) {
        orig = JS_DupValue(ctx, argv[0]);
        impl = JS_DupValue(ctx, argv[0]);
    } else {
        orig = JS_NewCFunction(ctx, nt_noop_fn, "", 0);
        impl = JS_DupValue(ctx, orig);
    }
    JSValue meta = JS_NewObject(ctx);
    JSValue calls = JS_NewArray(ctx);
    JSValue once_q = JS_NewArray(ctx);
    if (JS_IsException(meta) || JS_IsException(calls) || JS_IsException(once_q)) {
        JS_FreeValue(ctx, orig); JS_FreeValue(ctx, impl);
        JS_FreeValue(ctx, meta); JS_FreeValue(ctx, calls); JS_FreeValue(ctx, once_q);
        return JS_EXCEPTION;
    }
    (void)JS_DefinePropertyValueStr(ctx, meta, "orig", orig, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, meta, "impl", impl, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, meta, "calls", calls, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, meta, "onceQueue", once_q, JS_PROP_C_W_E);
    JSValue mfd[1] = { meta };
    (void)JS_DefinePropertyValueStr(ctx, meta, "callCount", JS_NewCFunctionData(ctx, nt_mock_call_count, 0, 0, 1, mfd), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, meta, "mockImplementation", JS_NewCFunctionData(ctx, nt_mock_set_impl, 1, 0, 1, mfd), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, meta, "mockImplementationOnce", JS_NewCFunctionData(ctx, nt_mock_set_impl, 1, 1, 1, mfd), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, meta, "resetCalls", JS_NewCFunctionData(ctx, nt_mock_reset_calls, 0, 0, 1, mfd), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, meta, "restore", JS_NewCFunctionData(ctx, nt_mock_restore_one, 0, 0, 1, mfd), JS_PROP_C_W_E);

    JSValue wrapper = JS_NewCFunctionData(ctx, nt_mock_wrapper, 0, 0, 1, mfd);
    if (JS_IsException(wrapper)) { JS_FreeValue(ctx, meta); return JS_EXCEPTION; }
    (void)JS_DefinePropertyValueStr(ctx, wrapper, "mock", meta, JS_PROP_C_W_E);
    return wrapper;
}

static JSValue nt_mock_method(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    if (argc < 2 || !JS_IsObject(argv[0])) {
        return JS_ThrowTypeError(ctx, "mock.method requires an object and method name");
    }
    JSAtom key = JS_ValueToAtom(ctx, argv[1]);
    if (key == JS_ATOM_NULL) return JS_EXCEPTION;
    JSPropertyDescriptor desc;
    int has_own = JS_GetOwnProperty(ctx, &desc, argv[0], key);
    JSValue orig_val = JS_GetProperty(ctx, argv[0], key);
    if (JS_IsException(orig_val)) {
        if (has_own > 0) { JS_FreeValue(ctx, desc.value); JS_FreeValue(ctx, desc.getter); JS_FreeValue(ctx, desc.setter); }
        JS_FreeAtom(ctx, key);
        return JS_EXCEPTION;
    }
    JSValueConst impl = (argc >= 3 && JS_IsFunction(ctx, argv[2])) ? argv[2] : orig_val;
    JSValue fn_args[2] = { orig_val, impl };
    JSValue wrapped = nt_mock_fn(ctx, JS_UNDEFINED, 2, fn_args, 0, fd);
    JS_FreeValue(ctx, orig_val);
    if (JS_IsException(wrapped)) {
        if (has_own > 0) { JS_FreeValue(ctx, desc.value); JS_FreeValue(ctx, desc.getter); JS_FreeValue(ctx, desc.setter); }
        JS_FreeAtom(ctx, key);
        return JS_EXCEPTION;
    }
    JSValue rec = JS_NewObject(ctx);
    (void)JS_DefinePropertyValueStr(ctx, rec, "obj", JS_DupValue(ctx, argv[0]), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, rec, "key", JS_DupValue(ctx, argv[1]), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, rec, "hasOwn", JS_NewBool(ctx, has_own > 0), JS_PROP_C_W_E);
    if (has_own > 0) {
        (void)JS_DefinePropertyValueStr(ctx, rec, "value", desc.value, JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, rec, "flags", JS_NewInt32(ctx, desc.flags), JS_PROP_C_W_E);
        JS_FreeValue(ctx, desc.getter);
        JS_FreeValue(ctx, desc.setter);
    }
    JSValue restores = JS_GetPropertyStr(ctx, fd[0], "restores");
    if (JS_IsObject(restores)) (void)nt_arr_push(ctx, restores, rec);
    JS_FreeValue(ctx, restores);
    JS_FreeValue(ctx, rec);

    int rc = JS_DefinePropertyValue(ctx, argv[0], key, JS_DupValue(ctx, wrapped), JS_PROP_C_W_E);
    JS_FreeAtom(ctx, key);
    if (rc < 0) { JS_FreeValue(ctx, wrapped); return JS_EXCEPTION; }
    return wrapped;
}

static JSValue nt_mock_restore_all(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JSValue restores = JS_GetPropertyStr(ctx, fd[0], "restores");
    uint32_t len = nt_arr_len(ctx, restores);
    for (uint32_t i = len; i > 0u; i--) {
        JSValue rec = JS_GetPropertyUint32(ctx, restores, i - 1u);
        JSValue obj = JS_GetPropertyStr(ctx, rec, "obj");
        JSValue key_v = JS_GetPropertyStr(ctx, rec, "key");
        bool has_own = nt_get_bool_prop(ctx, rec, "hasOwn");
        JSAtom key = JS_ValueToAtom(ctx, key_v);
        if (JS_IsObject(obj) && key != JS_ATOM_NULL) {
            if (has_own) {
                JSValue orig_v = JS_GetPropertyStr(ctx, rec, "value");
                int32_t flags = (int32_t)nt_get_u32_prop(ctx, rec, "flags");
                if (flags == 0) flags = JS_PROP_C_W_E;
                (void)JS_DefinePropertyValue(ctx, obj, key, orig_v, flags);
            } else {
                (void)JS_DeleteProperty(ctx, obj, key, 0);
            }
        }
        if (key != JS_ATOM_NULL) JS_FreeAtom(ctx, key);
        JS_FreeValue(ctx, key_v);
        JS_FreeValue(ctx, obj);
        JS_FreeValue(ctx, rec);
    }
    JS_FreeValue(ctx, restores);
    (void)JS_SetPropertyStr(ctx, fd[0], "restores", JS_NewArray(ctx));
    return JS_UNDEFINED;
}

static JSValue nt_build_mock_tracker(JSContext *ctx) {
    JSValue tracker = JS_NewObject(ctx);
    JSValue restores = JS_NewArray(ctx);
    if (JS_IsException(tracker) || JS_IsException(restores)) {
        JS_FreeValue(ctx, tracker); JS_FreeValue(ctx, restores);
        return JS_EXCEPTION;
    }
    (void)JS_DefinePropertyValueStr(ctx, tracker, "restores", restores, JS_PROP_CONFIGURABLE | JS_PROP_WRITABLE);
    JSValue fd[1] = { tracker };
    (void)JS_DefinePropertyValueStr(ctx, tracker, "fn", JS_NewCFunctionData(ctx, nt_mock_fn, 2, 0, 1, fd), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, tracker, "method", JS_NewCFunctionData(ctx, nt_mock_method, 3, 0, 1, fd), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, tracker, "reset", JS_NewCFunctionData(ctx, nt_mock_restore_all, 0, 0, 1, fd), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, tracker, "restoreAll", JS_NewCFunctionData(ctx, nt_mock_restore_all, 0, 0, 1, fd), JS_PROP_C_W_E);
    return tracker;
}

/* ---- State, Queue, Runner & TestContext ---- */

static JSValue nt_get_state(JSContext *ctx) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) return JS_ThrowInternalError(ctx, "web context missing");
    if (JS_IsObject(wc->node_test_state)) {
        return JS_DupValue(ctx, wc->node_test_state);
    }
    JSValue st = JS_NewObject(ctx);
    if (JS_IsException(st)) return JS_EXCEPTION;
    JSValue mock_obj = nt_build_mock_tracker(ctx);
    if (JS_IsException(mock_obj)) { JS_FreeValue(ctx, st); return JS_EXCEPTION; }
    (void)JS_DefinePropertyValueStr(ctx, st, "queue", JS_NewArray(ctx), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, st, "suiteStack", JS_NewArray(ctx), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, st, "rootBefore", JS_NewArray(ctx), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, st, "rootAfter", JS_NewArray(ctx), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, st, "rootBeforeEach", JS_NewArray(ctx), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, st, "rootAfterEach", JS_NewArray(ctx), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, st, "mock", mock_obj, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, st, "activePromise", JS_UNDEFINED, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, st, "drainScheduled", JS_FALSE, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, st, "accPassed", JS_NewUint32(ctx, 0u), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, st, "accFailed", JS_NewUint32(ctx, 0u), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, st, "accSkipped", JS_NewUint32(ctx, 0u), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, st, "accTodo", JS_NewUint32(ctx, 0u), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, st, "accTotal", JS_NewUint32(ctx, 0u), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, st, "accFailures", JS_NewArray(ctx), JS_PROP_C_W_E);
    JS_FreeValue(ctx, wc->node_test_state);
    wc->node_test_state = JS_DupValue(ctx, st);
    return st;
}

static void nt_record_result(JSContext *ctx, JSValueConst state, const char *counter, JSValueConst fail_name, JSValueConst fail_err) {
    uint32_t cur = nt_get_u32_prop(ctx, state, counter);
    (void)JS_SetPropertyStr(ctx, state, counter, JS_NewUint32(ctx, cur + 1u));
    uint32_t tot = nt_get_u32_prop(ctx, state, "accTotal");
    (void)JS_SetPropertyStr(ctx, state, "accTotal", JS_NewUint32(ctx, tot + 1u));
    if (strcmp(counter, "accFailed") == 0) {
        JSValue fails = JS_GetPropertyStr(ctx, state, "accFailures");
        JSValue item = JS_NewObject(ctx);
        (void)JS_DefinePropertyValueStr(ctx, item, "name", JS_DupValue(ctx, fail_name), JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, item, "error", JS_DupValue(ctx, fail_err), JS_PROP_C_W_E);
        if (JS_IsObject(fails)) (void)nt_arr_push(ctx, fails, item);
        JS_FreeValue(ctx, item);
        JS_FreeValue(ctx, fails);
    }
}

static int nt_parse_args(
    JSContext *ctx,
    int argc,
    JSValueConst *argv,
    int variant_mode, /* 0=normal, 1=skip, 2=todo, 3=only */
    JSValue *out_name,
    JSValue *out_opts,
    JSValue *out_fn
) {
    *out_name = JS_UNDEFINED;
    *out_opts = JS_UNDEFINED;
    *out_fn = JS_UNDEFINED;
    if (argc >= 1 && JS_IsFunction(ctx, argv[0])) {
        *out_fn = JS_DupValue(ctx, argv[0]);
        *out_name = JS_GetPropertyStr(ctx, argv[0], "name");
        if (JS_IsException(*out_name)) { jam_node_clear_pending_exception(ctx); *out_name = JS_NewString(ctx, "<anonymous>"); }
    } else if (argc >= 1 && JS_IsObject(argv[0])) {
        *out_opts = JS_DupValue(ctx, argv[0]);
        if (argc >= 2 && JS_IsFunction(ctx, argv[1])) {
            *out_fn = JS_DupValue(ctx, argv[1]);
            *out_name = JS_GetPropertyStr(ctx, argv[1], "name");
            if (JS_IsException(*out_name)) { jam_node_clear_pending_exception(ctx); *out_name = JS_NewString(ctx, "<anonymous>"); }
        } else {
            *out_name = JS_NewString(ctx, "<anonymous>");
        }
    } else {
        *out_name = argc >= 1 ? JS_ToString(ctx, argv[0]) : JS_NewString(ctx, "<anonymous>");
        if (JS_IsException(*out_name)) return -1;
        if (argc >= 2 && JS_IsFunction(ctx, argv[1])) {
            *out_fn = JS_DupValue(ctx, argv[1]);
        } else if (argc >= 2 && JS_IsObject(argv[1])) {
            *out_opts = JS_DupValue(ctx, argv[1]);
            if (argc >= 3 && JS_IsFunction(ctx, argv[2])) {
                *out_fn = JS_DupValue(ctx, argv[2]);
            }
        }
    }
    if (!JS_IsObject(*out_opts)) {
        JS_FreeValue(ctx, *out_opts);
        *out_opts = JS_NewObject(ctx);
        if (JS_IsException(*out_opts)) {
            JS_FreeValue(ctx, *out_name);
            JS_FreeValue(ctx, *out_fn);
            return -1;
        }
    }
    if (variant_mode == 1) (void)JS_SetPropertyStr(ctx, *out_opts, "skip", JS_TRUE);
    if (variant_mode == 2) (void)JS_SetPropertyStr(ctx, *out_opts, "todo", JS_TRUE);
    if (variant_mode == 3) (void)JS_SetPropertyStr(ctx, *out_opts, "only", JS_TRUE);
    return 0;
}

static JSValue nt_make_node(
    JSContext *ctx,
    const char *kind,
    JSValue name,
    JSValue opts,
    JSValue fn,
    JSValueConst parent_full
) {
    JSValue node = JS_NewObject(ctx);
    if (JS_IsException(node)) {
        JS_FreeValue(ctx, name); JS_FreeValue(ctx, opts); JS_FreeValue(ctx, fn);
        return JS_EXCEPTION;
    }
    JSValue full = JS_DupValue(ctx, name);
    if (JS_IsString(parent_full)) {
        const char *ps = JS_ToCString(ctx, parent_full);
        const char *ns = JS_ToCString(ctx, name);
        if (ps && ps[0] && ns) {
            size_t pl = strlen(ps), nl = strlen(ns);
            char *buf = (char *)malloc(pl + 3u + nl + 1u);
            if (buf) {
                memcpy(buf, ps, pl);
                memcpy(buf + pl, " > ", 3u);
                memcpy(buf + pl + 3u, ns, nl);
                buf[pl + 3u + nl] = '\0';
                JS_FreeValue(ctx, full);
                full = JS_NewStringLen(ctx, buf, pl + 3u + nl);
                free(buf);
            }
        }
        if (ps) JS_FreeCString(ctx, ps);
        if (ns) JS_FreeCString(ctx, ns);
    }
    bool skip = nt_get_bool_prop(ctx, opts, "skip");
    bool todo = nt_get_bool_prop(ctx, opts, "todo");
    bool only = nt_get_bool_prop(ctx, opts, "only");
    JSValue plan_v = JS_GetPropertyStr(ctx, opts, "plan");
    bool has_plan = !JS_IsException(plan_v) && JS_IsNumber(plan_v);
    uint32_t plan_cnt = 0u;
    if (has_plan && JS_ToUint32(ctx, &plan_cnt, plan_v) < 0) {
        jam_node_clear_pending_exception(ctx);
        has_plan = false;
    }
    jam_node_clear_pending_exception(ctx);
    JS_FreeValue(ctx, plan_v);
    JS_FreeValue(ctx, opts);

    (void)JS_DefinePropertyValueStr(ctx, node, "kind", JS_NewString(ctx, kind), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, node, "name", name, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, node, "fullName", full, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, node, "fn", fn, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, node, "skip", JS_NewBool(ctx, skip), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, node, "todo", JS_NewBool(ctx, todo), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, node, "only", JS_NewBool(ctx, only), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, node, "hasPlan", JS_NewBool(ctx, has_plan), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, node, "planCount", JS_NewUint32(ctx, plan_cnt), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, node, "children", JS_NewArray(ctx), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, node, "before", JS_NewArray(ctx), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, node, "after", JS_NewArray(ctx), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, node, "beforeEach", JS_NewArray(ctx), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, node, "afterEach", JS_NewArray(ctx), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, node, "hasSyncErr", JS_FALSE, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, node, "syncErr", JS_UNDEFINED, JS_PROP_C_W_E);
    return node;
}

static JSValue nt_run_node(
    JSContext *ctx,
    JSValueConst state,
    JSValueConst node,
    JSValueConst parent_be,
    JSValueConst parent_ae
);

static JSValue nt_settle_node_resolve(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JSValue sr = JS_GetPropertyStr(ctx, fd[0], "settleResolve");
    if (JS_IsFunction(ctx, sr)) {
        JSValue r = JS_Call(ctx, sr, JS_UNDEFINED, 0, NULL);
        JS_FreeValue(ctx, r);
        jam_node_clear_pending_exception(ctx);
        (void)JS_SetPropertyStr(ctx, fd[0], "settleResolve", JS_UNDEFINED);
    }
    JS_FreeValue(ctx, sr);
    return nt_promise_resolve_val(ctx, JS_UNDEFINED);
}

static JSValue nt_run_hooks_seq_step(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    /* fd: [hooks, idx, reverse, ctx_arg, first_err_box, ignore_errors] */
    uint32_t len = nt_arr_len(ctx, fd[0]);
    uint32_t idx = 0u;
    (void)JS_ToUint32(ctx, &idx, fd[1]);
    bool reverse = JS_ToBool(ctx, fd[2]) > 0;
    bool ignore_err = JS_ToBool(ctx, fd[5]) > 0;
    if (idx >= len) {
        JSValue has_e = JS_GetPropertyStr(ctx, fd[4], "has");
        bool h = JS_ToBool(ctx, has_e) > 0;
        JS_FreeValue(ctx, has_e);
        if (h) {
            JSValue err = JS_GetPropertyStr(ctx, fd[4], "err");
            JSValue rej = nt_promise_reject_val(ctx, err);
            JS_FreeValue(ctx, err);
            return rej;
        }
        return nt_promise_resolve_val(ctx, JS_UNDEFINED);
    }
    uint32_t pos = reverse ? (len - 1u - idx) : idx;
    JSValue fn = JS_GetPropertyUint32(ctx, fd[0], pos);
    JSValue next_idx = JS_NewUint32(ctx, idx + 1u);
    JSValue p = JS_UNDEFINED;
    if (JS_IsFunction(ctx, fn)) {
        JSValue rv = JS_IsUndefined(fd[3])
            ? JS_Call(ctx, fn, JS_UNDEFINED, 0, NULL)
            : JS_Call(ctx, fn, JS_UNDEFINED, 1, &fd[3]);
        if (JS_IsException(rv)) {
            JSValue exc = JS_GetException(ctx);
            p = nt_promise_reject_val(ctx, exc);
            JS_FreeValue(ctx, exc);
        } else {
            p = nt_promise_resolve_val(ctx, rv);
            JS_FreeValue(ctx, rv);
        }
    } else {
        p = nt_promise_resolve_val(ctx, JS_UNDEFINED);
    }
    JS_FreeValue(ctx, fn);

    JSValue nfd[6] = { fd[0], next_idx, fd[2], fd[3], fd[4], fd[5] };
    JSValue next_cb = JS_NewCFunctionData(ctx, nt_run_hooks_seq_step, 0, 0, 6, nfd);
    JS_FreeValue(ctx, next_idx);
    /* Inline error capture when ignore_err is true */
    if (!ignore_err) {
        JSValue out = nt_promise_then(ctx, p, next_cb, JS_UNDEFINED);
        JS_FreeValue(ctx, next_cb);
        JS_FreeValue(ctx, p);
        return out;
    }
    JSValue out = nt_promise_then(ctx, p, next_cb, next_cb);
    JS_FreeValue(ctx, next_cb);
    JS_FreeValue(ctx, p);
    return out;
}

static JSValue nt_run_hooks_catch_step(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    /* fd: [hooks, idx, reverse, ctx_arg, first_err_box] */
    JSValue has_e = JS_GetPropertyStr(ctx, fd[4], "has");
    bool h = JS_ToBool(ctx, has_e) > 0;
    JS_FreeValue(ctx, has_e);
    if (!h) {
        (void)JS_SetPropertyStr(ctx, fd[4], "has", JS_TRUE);
        (void)JS_SetPropertyStr(ctx, fd[4], "err", argc > 0 ? JS_DupValue(ctx, argv[0]) : JS_UNDEFINED);
    }
    JSValue nfd[6] = { fd[0], fd[1], fd[2], fd[3], fd[4], JS_TRUE };
    return nt_run_hooks_seq_step(ctx, JS_UNDEFINED, 0, NULL, 0, nfd);
}

static JSValue nt_run_hooks_ignore_err(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    uint32_t len = nt_arr_len(ctx, fd[0]);
    uint32_t idx = 0u;
    (void)JS_ToUint32(ctx, &idx, fd[1]);
    bool reverse = JS_ToBool(ctx, fd[2]) > 0;
    if (idx >= len) {
        JSValue has_e = JS_GetPropertyStr(ctx, fd[4], "has");
        bool h = JS_ToBool(ctx, has_e) > 0;
        JS_FreeValue(ctx, has_e);
        if (h) {
            JSValue err = JS_GetPropertyStr(ctx, fd[4], "err");
            JSValue rej = nt_promise_reject_val(ctx, err);
            JS_FreeValue(ctx, err);
            return rej;
        }
        return nt_promise_resolve_val(ctx, JS_UNDEFINED);
    }
    uint32_t pos = reverse ? (len - 1u - idx) : idx;
    JSValue fn = JS_GetPropertyUint32(ctx, fd[0], pos);
    JSValue p = JS_UNDEFINED;
    if (JS_IsFunction(ctx, fn)) {
        JSValue rv = JS_IsUndefined(fd[3])
            ? JS_Call(ctx, fn, JS_UNDEFINED, 0, NULL)
            : JS_Call(ctx, fn, JS_UNDEFINED, 1, &fd[3]);
        if (JS_IsException(rv)) {
            JSValue exc = JS_GetException(ctx);
            p = nt_promise_reject_val(ctx, exc);
            JS_FreeValue(ctx, exc);
        } else {
            p = nt_promise_resolve_val(ctx, rv);
            JS_FreeValue(ctx, rv);
        }
    } else {
        p = nt_promise_resolve_val(ctx, JS_UNDEFINED);
    }
    JS_FreeValue(ctx, fn);
    JSValue next_idx = JS_NewUint32(ctx, idx + 1u);
    JSValue nfd[5] = { fd[0], next_idx, fd[2], fd[3], fd[4] };
    JSValue on_ok = JS_NewCFunctionData(ctx, nt_run_hooks_ignore_err, 0, 0, 5, nfd);
    JSValue on_err = JS_NewCFunctionData(ctx, nt_run_hooks_catch_step, 1, 0, 5, nfd);
    JS_FreeValue(ctx, next_idx);
    JSValue out = nt_promise_then(ctx, p, on_ok, on_err);
    JS_FreeValue(ctx, on_ok);
    JS_FreeValue(ctx, on_err);
    JS_FreeValue(ctx, p);
    return out;
}

static JSValue nt_run_hooks(
    JSContext *ctx,
    JSValueConst hooks,
    bool reverse,
    JSValueConst ctx_arg,
    bool teardown
) {
    if (nt_arr_len(ctx, hooks) == 0u) return nt_promise_resolve_val(ctx, JS_UNDEFINED);
    JSValue box = JS_NewObject(ctx);
    (void)JS_DefinePropertyValueStr(ctx, box, "has", JS_FALSE, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, box, "err", JS_UNDEFINED, JS_PROP_C_W_E);
    JSValue zero = JS_NewUint32(ctx, 0u);
    JSValue rev_v = JS_NewBool(ctx, reverse);
    if (teardown) {
        JSValue fd[5] = { hooks, zero, rev_v, ctx_arg, box };
        JSValue res = nt_run_hooks_ignore_err(ctx, JS_UNDEFINED, 0, NULL, 0, fd);
        JS_FreeValue(ctx, zero); JS_FreeValue(ctx, rev_v); JS_FreeValue(ctx, box);
        return res;
    }
    JSValue fd[6] = { hooks, zero, rev_v, ctx_arg, box, JS_FALSE };
    JSValue res = nt_run_hooks_seq_step(ctx, JS_UNDEFINED, 0, NULL, 0, fd);
    JS_FreeValue(ctx, zero); JS_FreeValue(ctx, rev_v); JS_FreeValue(ctx, box);
    return res;
}

static JSValue nt_ctx_prop_fn(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val;
    JSValueConst cs = fd[0];
    if (magic == 0) { /* t.skip(msg) */
        JSValue msg = argc > 0 ? JS_ToString(ctx, argv[0]) : JS_NewString(ctx, "skipped");
        if (JS_IsException(msg)) return JS_EXCEPTION;
        (void)JS_SetPropertyStr(ctx, cs, "skipped", JS_TRUE);
        (void)JS_SetPropertyStr(ctx, cs, "skipMsg", JS_DupValue(ctx, msg));
        JSValue err = nt_make_error(ctx, "TestSkip", NULL, msg);
        if (JS_IsException(err)) return JS_EXCEPTION;
        (void)JS_DefinePropertyValueStr(ctx, err, "__jamNodeTestSkip", JS_TRUE, JS_PROP_C_W_E);
        return JS_Throw(ctx, err);
    }
    if (magic == 1) { /* t.todo(msg) */
        (void)JS_SetPropertyStr(ctx, cs, "todo", JS_TRUE);
        return JS_UNDEFINED;
    }
    if (magic == 2) { /* t.diagnostic(msg) */
        return JS_UNDEFINED;
    }
    if (magic == 3) { /* t.plan(count) */
        uint32_t cnt = 0u;
        if (argc < 1 || JS_ToUint32(ctx, &cnt, argv[0]) < 0) {
            return JS_ThrowTypeError(ctx, "t.plan count must be a non-negative integer");
        }
        (void)JS_SetPropertyStr(ctx, cs, "hasPlan", JS_TRUE);
        (void)JS_SetPropertyStr(ctx, cs, "planCount", JS_NewUint32(ctx, cnt));
        return JS_UNDEFINED;
    }
    /* Hook registration on TestContext: 4=before, 5=after, 6=beforeEach, 7=afterEach */
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
        return JS_ThrowTypeError(ctx, "hook callback must be a function");
    }
    const char *key = magic == 4 ? "before" : magic == 5 ? "after" : magic == 6 ? "beforeEach" : "afterEach";
    JSValue arr = JS_GetPropertyStr(ctx, cs, key);
    if (JS_IsObject(arr)) (void)nt_arr_push(ctx, arr, argv[0]);
    JS_FreeValue(ctx, arr);
    return JS_UNDEFINED;
}

static JSValue nt_build_subtest_fn(JSContext *ctx, JSValueConst ctx_state, JSValueConst parent_full, int variant_mode);

static JSValue nt_subtest_fn(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val;
    /* fd: [ctx_state, parent_full] */
    JSValue name = JS_UNDEFINED, opts = JS_UNDEFINED, fn = JS_UNDEFINED;
    if (nt_parse_args(ctx, argc, argv, magic, &name, &opts, &fn) < 0) return JS_EXCEPTION;
    JSValue child = nt_make_node(ctx, "test", name, opts, fn, fd[1]);
    if (JS_IsException(child)) return JS_EXCEPTION;
    JSValue children = JS_GetPropertyStr(ctx, fd[0], "children");
    if (JS_IsObject(children)) (void)nt_arr_push(ctx, children, child);
    JS_FreeValue(ctx, children);
    JSValue p = nt_promise_resolve_val(ctx, JS_UNDEFINED);
    JS_FreeValue(ctx, child);
    return p;
}

static JSValue nt_build_subtest_fn(JSContext *ctx, JSValueConst ctx_state, JSValueConst parent_full, int variant_mode) {
    JSValue fd[2] = { ctx_state, parent_full };
    JSValue fn = JS_NewCFunctionData(ctx, nt_subtest_fn, 3, variant_mode, 2, fd);
    if (JS_IsException(fn)) return JS_EXCEPTION;
    if (variant_mode == 0) {
        (void)JS_DefinePropertyValueStr(ctx, fn, "skip", nt_build_subtest_fn(ctx, ctx_state, parent_full, 1), JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, fn, "todo", nt_build_subtest_fn(ctx, ctx_state, parent_full, 2), JS_PROP_C_W_E);
        (void)JS_DefinePropertyValueStr(ctx, fn, "only", nt_build_subtest_fn(ctx, ctx_state, parent_full, 3), JS_PROP_C_W_E);
    }
    return fn;
}

static JSValue nt_build_test_context(JSContext *ctx, JSValueConst node, JSValue *out_cs) {
    JSValue cs = JS_NewObject(ctx);
    JSValue t = JS_NewObject(ctx);
    if (JS_IsException(cs) || JS_IsException(t)) {
        JS_FreeValue(ctx, cs); JS_FreeValue(ctx, t);
        return JS_EXCEPTION;
    }
    JSValue ac = JS_UNDEFINED;
    JSValue sig = JS_UNDEFINED;
    JSValue ac_ctor = jam_web_get_cached_global(ctx, GID_ABORT_CONTROLLER);
    if (!JS_IsException(ac_ctor) && JS_IsFunction(ctx, ac_ctor)) {
        ac = JS_CallConstructor(ctx, ac_ctor, 0, NULL);
        if (!JS_IsException(ac)) {
            sig = JS_GetPropertyStr(ctx, ac, "signal");
        } else {
            jam_node_clear_pending_exception(ctx);
            ac = JS_UNDEFINED;
        }
    }
    jam_node_clear_pending_exception(ctx);
    JS_FreeValue(ctx, ac_ctor);

    JSValue mock_obj = nt_build_mock_tracker(ctx);
    JSValue assert_obj = nt_build_assert(ctx, cs);
    JSValue name = JS_GetPropertyStr(ctx, node, "name");
    JSValue full = JS_GetPropertyStr(ctx, node, "fullName");
    bool has_plan = nt_get_bool_prop(ctx, node, "hasPlan");
    uint32_t plan_cnt = nt_get_u32_prop(ctx, node, "planCount");

    (void)JS_DefinePropertyValueStr(ctx, cs, "skipped", JS_FALSE, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, cs, "skipMsg", JS_NewString(ctx, ""), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, cs, "todo", JS_FALSE, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, cs, "hasPlan", JS_NewBool(ctx, has_plan), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, cs, "planCount", JS_NewUint32(ctx, plan_cnt), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, cs, "assertCount", JS_NewUint32(ctx, 0u), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, cs, "children", JS_NewArray(ctx), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, cs, "before", JS_NewArray(ctx), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, cs, "after", JS_NewArray(ctx), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, cs, "beforeEach", JS_NewArray(ctx), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, cs, "afterEach", JS_NewArray(ctx), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, cs, "ac", ac, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, cs, "mock", JS_DupValue(ctx, mock_obj), JS_PROP_C_W_E);

    JSValue cfd[1] = { cs };
    (void)JS_DefinePropertyValueStr(ctx, t, "name", name, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, t, "fullName", JS_DupValue(ctx, full), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, t, "signal", sig, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, t, "assert", assert_obj, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, t, "mock", mock_obj, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, t, "skip", JS_NewCFunctionData(ctx, nt_ctx_prop_fn, 1, 0, 1, cfd), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, t, "todo", JS_NewCFunctionData(ctx, nt_ctx_prop_fn, 1, 1, 1, cfd), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, t, "diagnostic", JS_NewCFunctionData(ctx, nt_ctx_prop_fn, 1, 2, 1, cfd), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, t, "plan", JS_NewCFunctionData(ctx, nt_ctx_prop_fn, 1, 3, 1, cfd), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, t, "before", JS_NewCFunctionData(ctx, nt_ctx_prop_fn, 1, 4, 1, cfd), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, t, "after", JS_NewCFunctionData(ctx, nt_ctx_prop_fn, 1, 5, 1, cfd), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, t, "beforeEach", JS_NewCFunctionData(ctx, nt_ctx_prop_fn, 1, 6, 1, cfd), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, t, "afterEach", JS_NewCFunctionData(ctx, nt_ctx_prop_fn, 1, 7, 1, cfd), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, t, "test", nt_build_subtest_fn(ctx, cs, full, 0), JS_PROP_C_W_E);
    JS_FreeValue(ctx, full);

    *out_cs = cs;
    return t;
}

static JSValue nt_done_cb(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    /* fd: [resolve, reject, settled_box] */
    if (nt_get_bool_prop(ctx, fd[2], "done")) return JS_UNDEFINED;
    (void)JS_SetPropertyStr(ctx, fd[2], "done", JS_TRUE);
    if (argc > 0 && !JS_IsNull(argv[0]) && !JS_IsUndefined(argv[0])) {
        JSValue r = JS_Call(ctx, fd[1], JS_UNDEFINED, 1, &argv[0]);
        JS_FreeValue(ctx, r);
    } else {
        JSValue r = JS_Call(ctx, fd[0], JS_UNDEFINED, 0, NULL);
        JS_FreeValue(ctx, r);
    }
    return JS_UNDEFINED;
}

static JSValue nt_invoke_fn_exec(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    /* fd: [fn, t_obj] */
    if (argc < 2) return JS_UNDEFINED;
    JSValue box = JS_NewObject(ctx);
    (void)JS_DefinePropertyValueStr(ctx, box, "done", JS_FALSE, JS_PROP_C_W_E);
    JSValue dfd[3] = { argv[0], argv[1], box };
    JSValue done_fn = JS_NewCFunctionData(ctx, nt_done_cb, 1, 0, 3, dfd);
    JS_FreeValue(ctx, box);
    JSValue call_args[2] = { fd[1], done_fn };
    JSValue rv = JS_Call(ctx, fd[0], fd[1], 2, call_args);
    JS_FreeValue(ctx, done_fn);
    if (JS_IsException(rv)) {
        JSValue exc = JS_GetException(ctx);
        JSValue r = JS_Call(ctx, argv[1], JS_UNDEFINED, 1, &exc);
        JS_FreeValue(ctx, exc);
        return r;
    }
    if (nt_is_thenable(ctx, rv)) {
        JSValue r = nt_promise_then(ctx, rv, argv[0], argv[1]);
        JS_FreeValue(ctx, r);
    }
    JS_FreeValue(ctx, rv);
    return JS_UNDEFINED;
}

static JSValue nt_invoke_test_fn(JSContext *ctx, JSValueConst fn, JSValueConst t_obj) {
    if (!JS_IsFunction(ctx, fn)) return nt_promise_resolve_val(ctx, JS_UNDEFINED);
    uint32_t arity = nt_get_u32_prop(ctx, fn, "length");
    if (arity >= 2u) {
        JamWebCtx *wc = jam_web_get_ctx(ctx);
        if (!wc || !JS_IsFunction(ctx, wc->promise_ctor)) {
            return JS_ThrowInternalError(ctx, "Promise intrinsic unavailable");
        }
        JSValue fd[2] = { fn, t_obj };
        JSValue exec = JS_NewCFunctionData(ctx, nt_invoke_fn_exec, 2, 0, 2, fd);
        if (JS_IsException(exec)) return JS_EXCEPTION;
        JSValue p = JS_CallConstructor(ctx, wc->promise_ctor, 1, &exec);
        JS_FreeValue(ctx, exec);
        return p;
    }
    JSValue rv = JS_Call(ctx, fn, t_obj, 1, &t_obj);
    if (JS_IsException(rv)) {
        JSValue exc = JS_GetException(ctx);
        JSValue rej = nt_promise_reject_val(ctx, exc);
        JS_FreeValue(ctx, exc);
        return rej;
    }
    JSValue p = nt_promise_resolve_val(ctx, rv);
    JS_FreeValue(ctx, rv);
    return p;
}

static JSValue nt_run_list_step(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    /* fd: [state, list, idx, parent_be, parent_ae] */
    uint32_t len = nt_arr_len(ctx, fd[1]);
    uint32_t idx = 0u;
    (void)JS_ToUint32(ctx, &idx, fd[2]);
    if (idx >= len) return nt_promise_resolve_val(ctx, JS_UNDEFINED);
    JSValue node = JS_GetPropertyUint32(ctx, fd[1], idx);
    JSValue p = nt_run_node(ctx, fd[0], node, fd[3], fd[4]);
    JS_FreeValue(ctx, node);
    JSValue next_idx = JS_NewUint32(ctx, idx + 1u);
    JSValue nfd[5] = { fd[0], fd[1], next_idx, fd[3], fd[4] };
    JSValue cb = JS_NewCFunctionData(ctx, nt_run_list_step, 0, 0, 5, nfd);
    JS_FreeValue(ctx, next_idx);
    JSValue out = nt_promise_then(ctx, p, cb, cb);
    JS_FreeValue(ctx, cb);
    JS_FreeValue(ctx, p);
    return out;
}

static JSValue nt_run_list_seq(
    JSContext *ctx,
    JSValueConst state,
    JSValueConst list,
    JSValueConst parent_be,
    JSValueConst parent_ae
) {
    JSValue zero = JS_NewUint32(ctx, 0u);
    JSValue fd[5] = { state, list, zero, parent_be, parent_ae };
    JSValue out = nt_run_list_step(ctx, JS_UNDEFINED, 0, NULL, 0, fd);
    JS_FreeValue(ctx, zero);
    return out;
}

static JSValue nt_teardown_ctx(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    /* fd: [state, node, cs, t_obj, parent_ae, err_box] */
    JSValue mock_obj = JS_GetPropertyStr(ctx, fd[2], "mock");
    if (JS_IsObject(mock_obj)) {
        JSValue ra = JS_GetPropertyStr(ctx, mock_obj, "restoreAll");
        if (JS_IsFunction(ctx, ra)) {
            JSValue r = JS_Call(ctx, ra, mock_obj, 0, NULL);
            JS_FreeValue(ctx, r);
            jam_node_clear_pending_exception(ctx);
        }
        JS_FreeValue(ctx, ra);
    }
    JS_FreeValue(ctx, mock_obj);

    JSValue ac = JS_GetPropertyStr(ctx, fd[2], "ac");
    if (JS_IsObject(ac)) {
        JSValue ab = JS_GetPropertyStr(ctx, ac, "abort");
        if (JS_IsFunction(ctx, ab)) {
            JSValue r = JS_Call(ctx, ab, ac, 0, NULL);
            JS_FreeValue(ctx, r);
            jam_node_clear_pending_exception(ctx);
        }
        JS_FreeValue(ctx, ab);
    }
    JS_FreeValue(ctx, ac);

    /* `parent_ae` is already ordered inner-to-outer via prepending. */
    JSValue ae_res = nt_run_hooks(ctx, fd[4], false, fd[3], true);
    return ae_res;
}

static JSValue nt_finalize_test(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    /* fd: [state, node, cs, err_box] */
    JSValue full = JS_GetPropertyStr(ctx, fd[1], "fullName");
    bool has_err = nt_get_bool_prop(ctx, fd[3], "has");
    bool skipped = nt_get_bool_prop(ctx, fd[2], "skipped");
    bool todo = nt_get_bool_prop(ctx, fd[1], "todo") || nt_get_bool_prop(ctx, fd[2], "todo");

    if (!has_err && !skipped && nt_get_bool_prop(ctx, fd[2], "hasPlan")) {
        uint32_t expected = nt_get_u32_prop(ctx, fd[2], "planCount");
        uint32_t actual = nt_get_u32_prop(ctx, fd[2], "assertCount");
        if (actual != expected) {
            char buf[128];
            int n = snprintf(buf, sizeof(buf), "Plan mismatch: expected %u assertion(s), got %u", expected, actual);
            JSValue perr = nt_make_error(ctx, "AssertionError", "ERR_TEST_FAILURE", JS_NewStringLen(ctx, buf, n > 0 ? (size_t)n : 0u));
            (void)JS_SetPropertyStr(ctx, fd[3], "has", JS_TRUE);
            (void)JS_SetPropertyStr(ctx, fd[3], "err", perr);
            has_err = true;
        }
    }

    if (has_err) {
        JSValue err = JS_GetPropertyStr(ctx, fd[3], "err");
        if (todo) {
            nt_record_result(ctx, fd[0], "accTodo", full, JS_UNDEFINED);
        } else {
            nt_record_result(ctx, fd[0], "accFailed", full, err);
        }
        JS_FreeValue(ctx, err);
    } else if (skipped) {
        nt_record_result(ctx, fd[0], "accSkipped", full, JS_UNDEFINED);
    } else if (todo) {
        nt_record_result(ctx, fd[0], "accTodo", full, JS_UNDEFINED);
    } else {
        nt_record_result(ctx, fd[0], "accPassed", full, JS_UNDEFINED);
    }
    JS_FreeValue(ctx, full);
    return nt_settle_node_resolve(ctx, JS_UNDEFINED, 0, NULL, 0, &fd[1]);
}

static JSValue nt_capture_err_and_teardown(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val;
    /* fd: [state, node, cs, t_obj, parent_ae, err_box] */
    if (magic == 1 && argc > 0 && !nt_get_bool_prop(ctx, fd[5], "has")) {
        bool is_skip = JS_IsObject(argv[0]) && nt_get_bool_prop(ctx, argv[0], "__jamNodeTestSkip");
        if (is_skip) {
            (void)JS_SetPropertyStr(ctx, fd[2], "skipped", JS_TRUE);
        } else {
            (void)JS_SetPropertyStr(ctx, fd[5], "has", JS_TRUE);
            (void)JS_SetPropertyStr(ctx, fd[5], "err", JS_DupValue(ctx, argv[0]));
        }
    }
    JSValue t_after = JS_GetPropertyStr(ctx, fd[2], "after");
    JSValue p = nt_run_hooks(ctx, t_after, true, fd[3], true);
    JS_FreeValue(ctx, t_after);
    JSValue td_cb = JS_NewCFunctionData(ctx, nt_teardown_ctx, 0, 0, 6, fd);
    JSValue ffd[4] = { fd[0], fd[1], fd[2], fd[5] };
    JSValue fin_cb = JS_NewCFunctionData(ctx, nt_finalize_test, 0, 0, 4, ffd);
    JSValue p2 = nt_promise_then(ctx, p, td_cb, td_cb);
    JSValue p3 = nt_promise_then(ctx, p2, fin_cb, fin_cb);
    JS_FreeValue(ctx, p); JS_FreeValue(ctx, p2);
    JS_FreeValue(ctx, td_cb); JS_FreeValue(ctx, fin_cb);
    return p3;
}

static JSValue nt_after_body_cb(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    /* fd: [state, node, cs, t_obj, parent_be, parent_ae, err_box] */
    JSValue children = JS_GetPropertyStr(ctx, fd[2], "children");
    uint32_t clen = nt_arr_len(ctx, children);
    JSValue sub_p = JS_UNDEFINED;
    if (clen > 0u) {
        uint32_t ac = nt_get_u32_prop(ctx, fd[2], "assertCount");
        (void)JS_SetPropertyStr(ctx, fd[2], "assertCount", JS_NewUint32(ctx, ac + clen));
        JSValue c_be = JS_GetPropertyStr(ctx, fd[2], "beforeEach");
        JSValue c_ae = JS_GetPropertyStr(ctx, fd[2], "afterEach");
        JSValue all_be = nt_arr_concat2(ctx, fd[4], c_be);
        JSValue all_ae = nt_arr_concat2(ctx, c_ae, fd[5]);
        JS_FreeValue(ctx, c_be); JS_FreeValue(ctx, c_ae);
        sub_p = nt_run_list_seq(ctx, fd[0], children, all_be, all_ae);
        JS_FreeValue(ctx, all_be); JS_FreeValue(ctx, all_ae);
    } else {
        sub_p = nt_promise_resolve_val(ctx, JS_UNDEFINED);
    }
    JS_FreeValue(ctx, children);
    JSValue cfd[6] = { fd[0], fd[1], fd[2], fd[3], fd[5], fd[6] };
    JSValue ok_cb = JS_NewCFunctionData(ctx, nt_capture_err_and_teardown, 0, 0, 6, cfd);
    JSValue er_cb = JS_NewCFunctionData(ctx, nt_capture_err_and_teardown, 1, 1, 6, cfd);
    JSValue out = nt_promise_then(ctx, sub_p, ok_cb, er_cb);
    JS_FreeValue(ctx, ok_cb); JS_FreeValue(ctx, er_cb); JS_FreeValue(ctx, sub_p);
    return out;
}

static JSValue nt_body_step_cb(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    /* fd: [state, node, cs, t_obj, parent_be, parent_ae, err_box] */
    JSValue fn = JS_GetPropertyStr(ctx, fd[1], "fn");
    JSValue bp = nt_invoke_test_fn(ctx, fn, fd[3]);
    JS_FreeValue(ctx, fn);
    JSValue ok_cb = JS_NewCFunctionData(ctx, nt_after_body_cb, 0, 0, 7, fd);
    JSValue cfd[6] = { fd[0], fd[1], fd[2], fd[3], fd[5], fd[6] };
    JSValue er_cb = JS_NewCFunctionData(ctx, nt_capture_err_and_teardown, 1, 1, 6, cfd);
    JSValue out = nt_promise_then(ctx, bp, ok_cb, er_cb);
    JS_FreeValue(ctx, ok_cb); JS_FreeValue(ctx, er_cb); JS_FreeValue(ctx, bp);
    return out;
}

static JSValue nt_suite_after_cb(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    /* fd: [node] */
    JSValue s_after = JS_GetPropertyStr(ctx, fd[0], "after");
    JSValue p = nt_run_hooks(ctx, s_after, true, JS_UNDEFINED, true);
    JS_FreeValue(ctx, s_after);
    JSValue s_cb = JS_NewCFunctionData(ctx, nt_settle_node_resolve, 0, 0, 1, fd);
    JSValue out = nt_promise_then(ctx, p, s_cb, s_cb);
    JS_FreeValue(ctx, s_cb); JS_FreeValue(ctx, p);
    return out;
}

static JSValue nt_suite_children_cb(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    /* fd: [state, node, parent_be, parent_ae] */
    JSValue s_be = JS_GetPropertyStr(ctx, fd[1], "beforeEach");
    JSValue s_ae = JS_GetPropertyStr(ctx, fd[1], "afterEach");
    JSValue all_be = nt_arr_concat2(ctx, fd[2], s_be);
    JSValue all_ae = nt_arr_concat2(ctx, s_ae, fd[3]);
    JS_FreeValue(ctx, s_be); JS_FreeValue(ctx, s_ae);
    JSValue children = JS_GetPropertyStr(ctx, fd[1], "children");
    JSValue cp = nt_run_list_seq(ctx, fd[0], children, all_be, all_ae);
    JS_FreeValue(ctx, children); JS_FreeValue(ctx, all_be); JS_FreeValue(ctx, all_ae);
    JSValue afd[1] = { fd[1] };
    JSValue after_cb = JS_NewCFunctionData(ctx, nt_suite_after_cb, 0, 0, 1, afd);
    JSValue out = nt_promise_then(ctx, cp, after_cb, after_cb);
    JS_FreeValue(ctx, after_cb); JS_FreeValue(ctx, cp);
    return out;
}

static JSValue nt_suite_before_err_cb(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    /* fd: [state, node] */
    JSValue full = JS_GetPropertyStr(ctx, fd[1], "fullName");
    JSValueConst err = argc > 0 ? argv[0] : JS_UNDEFINED;
    nt_record_result(ctx, fd[0], "accFailed", full, err);
    JS_FreeValue(ctx, full);
    return nt_suite_after_cb(ctx, JS_UNDEFINED, 0, NULL, 0, &fd[1]);
}

static JSValue nt_run_node(
    JSContext *ctx,
    JSValueConst state,
    JSValueConst node,
    JSValueConst parent_be,
    JSValueConst parent_ae
) {
    JSValue kind_v = JS_GetPropertyStr(ctx, node, "kind");
    const char *kind = JS_ToCString(ctx, kind_v);
    bool is_suite = kind && strcmp(kind, "suite") == 0;
    if (kind) JS_FreeCString(ctx, kind);
    JS_FreeValue(ctx, kind_v);

    JSValue full = JS_GetPropertyStr(ctx, node, "fullName");
    if (nt_get_bool_prop(ctx, node, "skip")) {
        nt_record_result(ctx, state, "accSkipped", full, JS_UNDEFINED);
        JS_FreeValue(ctx, full);
        return nt_settle_node_resolve(ctx, JS_UNDEFINED, 0, NULL, 0, &node);
    }
    if (is_suite) {
        if (nt_get_bool_prop(ctx, node, "hasSyncErr")) {
            JSValue se = JS_GetPropertyStr(ctx, node, "syncErr");
            nt_record_result(ctx, state, "accFailed", full, se);
            JS_FreeValue(ctx, se);
            JS_FreeValue(ctx, full);
            return nt_settle_node_resolve(ctx, JS_UNDEFINED, 0, NULL, 0, &node);
        }
        JS_FreeValue(ctx, full);
        JSValue s_before = JS_GetPropertyStr(ctx, node, "before");
        JSValue bp = nt_run_hooks(ctx, s_before, false, JS_UNDEFINED, false);
        JS_FreeValue(ctx, s_before);
        JSValue cfd[4] = { state, node, parent_be, parent_ae };
        JSValue ok_cb = JS_NewCFunctionData(ctx, nt_suite_children_cb, 0, 0, 4, cfd);
        JSValue efd[2] = { state, node };
        JSValue er_cb = JS_NewCFunctionData(ctx, nt_suite_before_err_cb, 1, 0, 2, efd);
        JSValue out = nt_promise_then(ctx, bp, ok_cb, er_cb);
        JS_FreeValue(ctx, ok_cb); JS_FreeValue(ctx, er_cb); JS_FreeValue(ctx, bp);
        return out;
    }

    JSValue fn = JS_GetPropertyStr(ctx, node, "fn");
    bool has_fn = JS_IsFunction(ctx, fn);
    JS_FreeValue(ctx, fn);
    if (!has_fn) {
        const char *counter = nt_get_bool_prop(ctx, node, "todo") ? "accTodo" : "accPassed";
        nt_record_result(ctx, state, counter, full, JS_UNDEFINED);
        JS_FreeValue(ctx, full);
        return nt_settle_node_resolve(ctx, JS_UNDEFINED, 0, NULL, 0, &node);
    }
    JS_FreeValue(ctx, full);

    JSValue cs = JS_UNDEFINED;
    JSValue t_obj = nt_build_test_context(ctx, node, &cs);
    if (JS_IsException(t_obj)) return nt_promise_resolve_val(ctx, JS_UNDEFINED);

    JSValue err_box = JS_NewObject(ctx);
    (void)JS_DefinePropertyValueStr(ctx, err_box, "has", JS_FALSE, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, err_box, "err", JS_UNDEFINED, JS_PROP_C_W_E);

    JSValue be_p = nt_run_hooks(ctx, parent_be, false, t_obj, false);
    JSValue bfd[7] = { state, node, cs, t_obj, parent_be, parent_ae, err_box };
    JSValue cfd[6] = { state, node, cs, t_obj, parent_ae, err_box };
    JSValue ok_cb = JS_NewCFunctionData(ctx, nt_body_step_cb, 0, 0, 7, bfd);
    JSValue er_cb = JS_NewCFunctionData(ctx, nt_capture_err_and_teardown, 1, 1, 6, cfd);
    JSValue out = nt_promise_then(ctx, be_p, ok_cb, er_cb);
    JS_FreeValue(ctx, ok_cb); JS_FreeValue(ctx, er_cb); JS_FreeValue(ctx, be_p);
    JS_FreeValue(ctx, err_box); JS_FreeValue(ctx, t_obj); JS_FreeValue(ctx, cs);
    return out;
}

static JSValue nt_drain_queue(JSContext *ctx, JSValueConst state);

static JSValue nt_drain_after_root(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    /* fd: [state] */
    JSValue ra = JS_GetPropertyStr(ctx, fd[0], "rootAfter");
    JSValue q = JS_GetPropertyStr(ctx, fd[0], "queue");
    uint32_t qlen = nt_arr_len(ctx, q);
    JS_FreeValue(ctx, q);
    if (qlen > 0u) {
        JS_FreeValue(ctx, ra);
        return nt_drain_queue(ctx, fd[0]);
    }
    (void)JS_SetPropertyStr(ctx, fd[0], "rootAfter", JS_NewArray(ctx));
    JSValue p = nt_run_hooks(ctx, ra, true, JS_UNDEFINED, true);
    JS_FreeValue(ctx, ra);
    return p;
}

static JSValue nt_drain_clear_active(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    (void)JS_SetPropertyStr(ctx, fd[0], "activePromise", JS_UNDEFINED);
    (void)JS_SetPropertyStr(ctx, fd[0], "drainScheduled", JS_FALSE);
    return JS_UNDEFINED;
}

static JSValue nt_drain_children_cb(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    /* fd: [state, batch] */
    JSValue rbe = JS_GetPropertyStr(ctx, fd[0], "rootBeforeEach");
    JSValue rae = JS_GetPropertyStr(ctx, fd[0], "rootAfterEach");
    JSValue p = nt_run_list_seq(ctx, fd[0], fd[1], rbe, rae);
    JS_FreeValue(ctx, rbe); JS_FreeValue(ctx, rae);
    return p;
}

static JSValue nt_drain_queue(JSContext *ctx, JSValueConst state) {
    JSValue q = JS_GetPropertyStr(ctx, state, "queue");
    uint32_t qlen = nt_arr_len(ctx, q);
    if (qlen == 0u) {
        JS_FreeValue(ctx, q);
        (void)JS_SetPropertyStr(ctx, state, "drainScheduled", JS_FALSE);
        (void)JS_SetPropertyStr(ctx, state, "activePromise", JS_UNDEFINED);
        return nt_promise_resolve_val(ctx, JS_UNDEFINED);
    }
    (void)JS_SetPropertyStr(ctx, state, "queue", JS_NewArray(ctx));
    JSValue rb = JS_GetPropertyStr(ctx, state, "rootBefore");
    (void)JS_SetPropertyStr(ctx, state, "rootBefore", JS_NewArray(ctx));

    JSValue bp = nt_run_hooks(ctx, rb, false, JS_UNDEFINED, false);
    JS_FreeValue(ctx, rb);
    JSValue cfd[2] = { state, q };
    JSValue ch_cb = JS_NewCFunctionData(ctx, nt_drain_children_cb, 0, 0, 2, cfd);
    JSValue sfd[1] = { state };
    JSValue af_cb = JS_NewCFunctionData(ctx, nt_drain_after_root, 0, 0, 1, sfd);
    JSValue cl_cb = JS_NewCFunctionData(ctx, nt_drain_clear_active, 0, 0, 1, sfd);

    JSValue p1 = nt_promise_then(ctx, bp, ch_cb, ch_cb);
    JSValue p2 = nt_promise_then(ctx, p1, af_cb, af_cb);
    JSValue p3 = nt_promise_then(ctx, p2, cl_cb, cl_cb);
    (void)JS_SetPropertyStr(ctx, state, "activePromise", JS_DupValue(ctx, p3));

    JS_FreeValue(ctx, q);
    JS_FreeValue(ctx, bp); JS_FreeValue(ctx, p1); JS_FreeValue(ctx, p2);
    JS_FreeValue(ctx, ch_cb); JS_FreeValue(ctx, af_cb); JS_FreeValue(ctx, cl_cb);
    return p3;
}

static JSValue nt_drain_kick_cb(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    return nt_drain_queue(ctx, fd[0]);
}

static void nt_schedule_drain(JSContext *ctx, JSValueConst state) {
    if (nt_get_bool_prop(ctx, state, "drainScheduled")) return;
    (void)JS_SetPropertyStr(ctx, state, "drainScheduled", JS_TRUE);
    JSValue resolved = nt_promise_resolve_val(ctx, JS_UNDEFINED);
    if (JS_IsException(resolved)) { jam_node_clear_pending_exception(ctx); return; }
    JSValue fd[1] = { state };
    JSValue kick = JS_NewCFunctionData(ctx, nt_drain_kick_cb, 0, 0, 1, fd);
    JSValue p = nt_promise_then(ctx, resolved, kick, JS_UNDEFINED);
    (void)JS_SetPropertyStr(ctx, state, "activePromise", p);
    JS_FreeValue(ctx, kick);
    JS_FreeValue(ctx, resolved);
}

static JSValue nt_register_node_cb_exec(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    if (argc >= 1) {
        (void)JS_SetPropertyStr(ctx, fd[0], "settleResolve", JS_DupValue(ctx, argv[0]));
    }
    return JS_UNDEFINED;
}

static JSValue nt_register_node_promise(JSContext *ctx, JSValueConst node) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !JS_IsFunction(ctx, wc->promise_ctor)) return nt_promise_resolve_val(ctx, JS_UNDEFINED);
    JSValue fd[1] = { node };
    JSValue exec = JS_NewCFunctionData(ctx, nt_register_node_cb_exec, 2, 0, 1, fd);
    if (JS_IsException(exec)) return JS_EXCEPTION;
    JSValue p = JS_CallConstructor(ctx, wc->promise_ctor, 1, &exec);
    JS_FreeValue(ctx, exec);
    return p;
}

static JSValue nt_top_test_fn(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)fd;
    JSValue state = nt_get_state(ctx);
    if (JS_IsException(state)) return JS_EXCEPTION;
    JSValue name = JS_UNDEFINED, opts = JS_UNDEFINED, fn = JS_UNDEFINED;
    if (nt_parse_args(ctx, argc, argv, magic, &name, &opts, &fn) < 0) {
        JS_FreeValue(ctx, state);
        return JS_EXCEPTION;
    }
    JSValue stack = JS_GetPropertyStr(ctx, state, "suiteStack");
    uint32_t slen = nt_arr_len(ctx, stack);
    JSValue parent_full = JS_UNDEFINED;
    JSValue parent_children = JS_UNDEFINED;
    if (slen > 0u) {
        JSValue top = JS_GetPropertyUint32(ctx, stack, slen - 1u);
        parent_full = JS_GetPropertyStr(ctx, top, "fullName");
        parent_children = JS_GetPropertyStr(ctx, top, "children");
        JS_FreeValue(ctx, top);
    }
    JS_FreeValue(ctx, stack);

    JSValue node = nt_make_node(ctx, "test", name, opts, fn, parent_full);
    JS_FreeValue(ctx, parent_full);
    if (JS_IsException(node)) {
        JS_FreeValue(ctx, parent_children);
        JS_FreeValue(ctx, state);
        return JS_EXCEPTION;
    }
    JSValue p = nt_register_node_promise(ctx, node);
    if (slen > 0u && JS_IsObject(parent_children)) {
        (void)nt_arr_push(ctx, parent_children, node);
    } else {
        JSValue q = JS_GetPropertyStr(ctx, state, "queue");
        if (JS_IsObject(q)) (void)nt_arr_push(ctx, q, node);
        JS_FreeValue(ctx, q);
        nt_schedule_drain(ctx, state);
    }
    JS_FreeValue(ctx, parent_children);
    JS_FreeValue(ctx, node);
    JS_FreeValue(ctx, state);
    return p;
}

static JSValue nt_top_suite_fn(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)fd;
    JSValue state = nt_get_state(ctx);
    if (JS_IsException(state)) return JS_EXCEPTION;
    JSValue name = JS_UNDEFINED, opts = JS_UNDEFINED, fn = JS_UNDEFINED;
    if (nt_parse_args(ctx, argc, argv, magic, &name, &opts, &fn) < 0) {
        JS_FreeValue(ctx, state);
        return JS_EXCEPTION;
    }
    JSValue stack = JS_GetPropertyStr(ctx, state, "suiteStack");
    uint32_t slen = nt_arr_len(ctx, stack);
    JSValue parent_full = JS_UNDEFINED;
    JSValue parent_children = JS_UNDEFINED;
    if (slen > 0u) {
        JSValue top = JS_GetPropertyUint32(ctx, stack, slen - 1u);
        parent_full = JS_GetPropertyStr(ctx, top, "fullName");
        parent_children = JS_GetPropertyStr(ctx, top, "children");
        JS_FreeValue(ctx, top);
    }

    JSValue node = nt_make_node(ctx, "suite", name, opts, fn, parent_full);
    JS_FreeValue(ctx, parent_full);
    if (JS_IsException(node)) {
        JS_FreeValue(ctx, parent_children);
        JS_FreeValue(ctx, stack);
        JS_FreeValue(ctx, state);
        return JS_EXCEPTION;
    }

    if (!nt_get_bool_prop(ctx, node, "skip")) {
        JSValue sfn = JS_GetPropertyStr(ctx, node, "fn");
        if (JS_IsFunction(ctx, sfn)) {
            (void)nt_arr_push(ctx, stack, node);
            JSValue rv = JS_Call(ctx, sfn, JS_UNDEFINED, 0, NULL);
            if (JS_IsException(rv)) {
                JSValue exc = JS_GetException(ctx);
                (void)JS_SetPropertyStr(ctx, node, "hasSyncErr", JS_TRUE);
                (void)JS_SetPropertyStr(ctx, node, "syncErr", exc);
            } else {
                JS_FreeValue(ctx, rv);
            }
            /* pop suite frame */
            JSValue new_len = JS_NewUint32(ctx, slen);
            (void)JS_SetPropertyStr(ctx, stack, "length", new_len);
        }
        JS_FreeValue(ctx, sfn);
    }
    JS_FreeValue(ctx, stack);

    JSValue p = nt_register_node_promise(ctx, node);
    if (slen > 0u && JS_IsObject(parent_children)) {
        (void)nt_arr_push(ctx, parent_children, node);
    } else {
        JSValue q = JS_GetPropertyStr(ctx, state, "queue");
        if (JS_IsObject(q)) (void)nt_arr_push(ctx, q, node);
        JS_FreeValue(ctx, q);
        nt_schedule_drain(ctx, state);
    }
    JS_FreeValue(ctx, parent_children);
    JS_FreeValue(ctx, node);
    JS_FreeValue(ctx, state);
    return p;
}

static JSValue nt_top_hook_fn(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)fd;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
        return JS_ThrowTypeError(ctx, "hook callback must be a function");
    }
    JSValue state = nt_get_state(ctx);
    if (JS_IsException(state)) return JS_EXCEPTION;
    JSValue stack = JS_GetPropertyStr(ctx, state, "suiteStack");
    uint32_t slen = nt_arr_len(ctx, stack);
    const char *key = magic == 0 ? "before" : magic == 1 ? "after" : magic == 2 ? "beforeEach" : "afterEach";
    const char *rkey = magic == 0 ? "rootBefore" : magic == 1 ? "rootAfter" : magic == 2 ? "rootBeforeEach" : "rootAfterEach";
    if (slen > 0u) {
        JSValue top = JS_GetPropertyUint32(ctx, stack, slen - 1u);
        JSValue arr = JS_GetPropertyStr(ctx, top, key);
        if (JS_IsObject(arr)) (void)nt_arr_push(ctx, arr, argv[0]);
        JS_FreeValue(ctx, arr);
        JS_FreeValue(ctx, top);
    } else {
        JSValue arr = JS_GetPropertyStr(ctx, state, rkey);
        if (JS_IsObject(arr)) (void)nt_arr_push(ctx, arr, argv[0]);
        JS_FreeValue(ctx, arr);
    }
    JS_FreeValue(ctx, stack);
    JS_FreeValue(ctx, state);
    return JS_UNDEFINED;
}

static JSValue nt_run_finish_cb(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JSValueConst state = fd[0];
    JSValue q = JS_GetPropertyStr(ctx, state, "queue");
    uint32_t qlen = nt_arr_len(ctx, q);
    JS_FreeValue(ctx, q);
    if (qlen > 0u) {
        JSValue p = nt_drain_queue(ctx, state);
        JSValue cb = JS_NewCFunctionData(ctx, nt_run_finish_cb, 0, 0, 1, fd);
        JSValue out = nt_promise_then(ctx, p, cb, cb);
        JS_FreeValue(ctx, cb); JS_FreeValue(ctx, p);
        return out;
    }
    JSValue summary = JS_NewObject(ctx);
    (void)JS_DefinePropertyValueStr(ctx, summary, "passed", JS_NewUint32(ctx, nt_get_u32_prop(ctx, state, "accPassed")), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, summary, "failed", JS_NewUint32(ctx, nt_get_u32_prop(ctx, state, "accFailed")), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, summary, "skipped", JS_NewUint32(ctx, nt_get_u32_prop(ctx, state, "accSkipped")), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, summary, "todo", JS_NewUint32(ctx, nt_get_u32_prop(ctx, state, "accTodo")), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, summary, "total", JS_NewUint32(ctx, nt_get_u32_prop(ctx, state, "accTotal")), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, summary, "failures", JS_GetPropertyStr(ctx, state, "accFailures"), JS_PROP_C_W_E);

    (void)JS_SetPropertyStr(ctx, state, "accPassed", JS_NewUint32(ctx, 0u));
    (void)JS_SetPropertyStr(ctx, state, "accFailed", JS_NewUint32(ctx, 0u));
    (void)JS_SetPropertyStr(ctx, state, "accSkipped", JS_NewUint32(ctx, 0u));
    (void)JS_SetPropertyStr(ctx, state, "accTodo", JS_NewUint32(ctx, 0u));
    (void)JS_SetPropertyStr(ctx, state, "accTotal", JS_NewUint32(ctx, 0u));
    (void)JS_SetPropertyStr(ctx, state, "accFailures", JS_NewArray(ctx));
    return summary;
}

static JSValue nt_top_run_fn(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv
) {
    (void)this_val; (void)argc; (void)argv;
    JSValue state = nt_get_state(ctx);
    if (JS_IsException(state)) return JS_EXCEPTION;
    JSValue active = JS_GetPropertyStr(ctx, state, "activePromise");
    JSValue p = JS_IsObject(active) ? active : nt_drain_queue(ctx, state);
    if (JS_IsObject(active)) {
        /* active already dup'd */
    } else {
        JS_FreeValue(ctx, active);
    }
    JSValue fd[1] = { state };
    JSValue fin = JS_NewCFunctionData(ctx, nt_run_finish_cb, 0, 0, 1, fd);
    JSValue out = nt_promise_then(ctx, p, fin, fin);
    JS_FreeValue(ctx, fin);
    JS_FreeValue(ctx, p);
    JS_FreeValue(ctx, state);
    return out;
}

static JSValue nt_make_test_with_variants(JSContext *ctx, bool is_suite) {
    JSValue dummy = JS_UNDEFINED;
    JSCFunctionData *target = is_suite ? nt_top_suite_fn : nt_top_test_fn;
    JSValue fn = JS_NewCFunctionData(ctx, target, 3, 0, 1, &dummy);
    if (JS_IsException(fn)) return JS_EXCEPTION;
    (void)JS_DefinePropertyValueStr(ctx, fn, "skip", JS_NewCFunctionData(ctx, target, 3, 1, 1, &dummy), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, fn, "todo", JS_NewCFunctionData(ctx, target, 3, 2, 1, &dummy), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, fn, "only", JS_NewCFunctionData(ctx, target, 3, 3, 1, &dummy), JS_PROP_C_W_E);
    return fn;
}

int jam_node_init_test_module(JSContext *ctx, JSModuleDef *m) {
    JSValue state = nt_get_state(ctx);
    if (JS_IsException(state)) return -1;
    JSValue mock_obj = JS_GetPropertyStr(ctx, state, "mock");
    JS_FreeValue(ctx, state);

    JSValue test_fn = nt_make_test_with_variants(ctx, false);
    JSValue describe_fn = nt_make_test_with_variants(ctx, true);
    JSValue suite_fn = nt_make_test_with_variants(ctx, true);
    JSValue it_fn = nt_make_test_with_variants(ctx, false);
    JSValue dummy = JS_UNDEFINED;
    JSValue before_fn = JS_NewCFunctionData(ctx, nt_top_hook_fn, 1, 0, 1, &dummy);
    JSValue after_fn = JS_NewCFunctionData(ctx, nt_top_hook_fn, 1, 1, 1, &dummy);
    JSValue before_each_fn = JS_NewCFunctionData(ctx, nt_top_hook_fn, 1, 2, 1, &dummy);
    JSValue after_each_fn = JS_NewCFunctionData(ctx, nt_top_hook_fn, 1, 3, 1, &dummy);
    JSValue run_fn = JS_NewCFunction(ctx, nt_top_run_fn, "run", 1);

    if (JS_IsException(test_fn) || JS_IsException(describe_fn) || JS_IsException(suite_fn) ||
        JS_IsException(it_fn) || JS_IsException(before_fn) || JS_IsException(after_fn) ||
        JS_IsException(before_each_fn) || JS_IsException(after_each_fn) ||
        JS_IsException(run_fn) || JS_IsException(mock_obj)) {
        JS_FreeValue(ctx, test_fn); JS_FreeValue(ctx, describe_fn); JS_FreeValue(ctx, suite_fn);
        JS_FreeValue(ctx, it_fn); JS_FreeValue(ctx, before_fn); JS_FreeValue(ctx, after_fn);
        JS_FreeValue(ctx, before_each_fn); JS_FreeValue(ctx, after_each_fn);
        JS_FreeValue(ctx, run_fn); JS_FreeValue(ctx, mock_obj);
        return -1;
    }

    /* Expose all APIs on default callable `test` function for CJS interop (`const test = require('node:test')`). */
    (void)JS_DefinePropertyValueStr(ctx, test_fn, "test", JS_DupValue(ctx, test_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, test_fn, "describe", JS_DupValue(ctx, describe_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, test_fn, "suite", JS_DupValue(ctx, suite_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, test_fn, "it", JS_DupValue(ctx, it_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, test_fn, "before", JS_DupValue(ctx, before_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, test_fn, "after", JS_DupValue(ctx, after_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, test_fn, "beforeEach", JS_DupValue(ctx, before_each_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, test_fn, "afterEach", JS_DupValue(ctx, after_each_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, test_fn, "mock", JS_DupValue(ctx, mock_obj), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, test_fn, "run", JS_DupValue(ctx, run_fn), JS_PROP_C_W_E);

    if (jam_node_set_export_checked(ctx, m, "default", JS_DupValue(ctx, test_fn)) < 0 ||
        jam_node_set_export_checked(ctx, m, "test", test_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "describe", describe_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "suite", suite_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "it", it_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "before", before_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "after", after_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "beforeEach", before_each_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "afterEach", after_each_fn) < 0 ||
        jam_node_set_export_checked(ctx, m, "mock", mock_obj) < 0 ||
        jam_node_set_export_checked(ctx, m, "run", run_fn) < 0) {
        return -1;
    }
    return 0;
}

