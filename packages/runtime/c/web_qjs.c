#include "web_qjs.h"
#include "qjs_adapter.h"
#include "web_bridge.h"

#include <limits.h>
#include <string.h>

#define JAM_TEMP_BASE 0x40000000u
#define JAM_MAX_TEMPS (1u << 20)

typedef struct { uint32_t tag, aux; uint8_t *bytes; size_t len; JSValue slots[2]; } JamNativeObj;

struct JamJsFrame {
    JSContext *ctx; JSValueConst this_val; int argc; JSValueConst *argv; JSValue ret; int has_exc;
    JSValue *temps, inline_temps[16]; uint32_t t_cnt, t_cap;
};

static void web_obj_fin(JSRuntime *rt, JSValue val) {
    JamNativeObj *o = (JamNativeObj *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!o) return;
    JS_FreeValueRT(rt, o->slots[0]); JS_FreeValueRT(rt, o->slots[1]);
    js_free_rt(rt, o->bytes); js_free_rt(rt, o);
}

static void web_obj_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JamNativeObj *o = (JamNativeObj *)JS_GetOpaque(val, JS_GetClassID(val));
    if (o) { JS_MarkValue(rt, o->slots[0], mf); JS_MarkValue(rt, o->slots[1], mf); }
}

int jam_web_init_runtime(JSRuntime *rt, JSClassID *out_obj_cls, JSClassID *out_cache_cls) {
    static const JSClassDef kO = { .class_name = "JamWebObj", .finalizer = web_obj_fin, .gc_mark = web_obj_mark };
    static const JSClassDef kC = { .class_name = "JamWebCache" };
    *out_obj_cls = 0; *out_cache_cls = 0;
    JS_NewClassID(rt, out_obj_cls); JS_NewClassID(rt, out_cache_cls);
    return (JS_NewClass(rt, *out_obj_cls, &kO) < 0 || JS_NewClass(rt, *out_cache_cls, &kC) < 0) ? -1 : 0;
}

static JSValueConst f_get(const JamJsFrame *f, int32_t v) {
    if (v >= (int32_t)JAM_TEMP_BASE) { uint32_t i = (uint32_t)v - JAM_TEMP_BASE; return i < f->t_cnt ? f->temps[i] : JS_UNDEFINED; }
    if (v == 0) return f->this_val;
    if (v > 0 && v <= f->argc) return f->argv[v - 1];
    if (v == -2) return JS_NULL;
    return (v == -3 || v == -4) ? (v == -3 ? JS_FALSE : JS_TRUE) : JS_UNDEFINED;
}

static int32_t f_add(JamJsFrame *f, JSValue v) {
    if (JS_IsException(v)) { f->has_exc = 1; return -99; }
    if (f->t_cnt == f->t_cap) {
        if (f->t_cap >= JAM_MAX_TEMPS) { JS_FreeValue(f->ctx, v); JS_ThrowOutOfMemory(f->ctx); f->has_exc = 1; return -99; }
        uint32_t nc = f->t_cap * 2u;
        JSValue *arr = (JSValue *)js_malloc(f->ctx, (size_t)nc * sizeof(JSValue));
        if (!arr) { JS_FreeValue(f->ctx, v); JS_ThrowOutOfMemory(f->ctx); f->has_exc = 1; return -99; }
        memcpy(arr, f->temps, (size_t)f->t_cnt * sizeof(JSValue));
        if (f->temps != f->inline_temps) js_free(f->ctx, f->temps);
        f->temps = arr; f->t_cap = nc;
    }
    f->temps[f->t_cnt] = v;
    return (int32_t)(JAM_TEMP_BASE + f->t_cnt++);
}

static JSValue run_frame(JSContext *ctx, JSValueConst tv, int ac, JSValueConst *av, uint32_t kind, uint32_t id) {
    JamJsFrame f = { .ctx = ctx, .this_val = tv, .argc = ac, .argv = av, .ret = JS_UNDEFINED, .t_cap = 16u };
    f.temps = f.inline_temps;
    jam_web_native_cb(&f, kind, id);
    for (uint32_t i = f.t_cnt; i > 0; i--) JS_FreeValue(ctx, f.temps[i - 1u]);
    if (f.temps != f.inline_temps) js_free(ctx, f.temps);
    if (f.has_exc || JS_HasException(ctx)) {
        if (!JS_HasException(ctx)) JS_ThrowInternalError(ctx, "web binding error");
        JS_FreeValue(ctx, f.ret); return JS_EXCEPTION;
    }
    return f.ret;
}

static JSValue tramp_fn(JSContext *c, JSValueConst t, int a, JSValueConst *v, int m) { return run_frame(c, t, a, v, 1u, (uint32_t)m); }
static JSValue tramp_ctor(JSContext *c, JSValueConst t, int a, JSValueConst *v, int m) { return run_frame(c, t, a, v, 2u, (uint32_t)m); }

int jam_qjs_install_web_globals(JSContext *ctx) {
    if (!ctx || !jam_web_is_registered()) return 0;
    JSValue c = JS_NewObjectProto(ctx, JS_NULL);
    if (JS_IsException(c)) { JS_FreeValue(ctx, JS_GetException(ctx)); return -2; }
    JS_SetClassProto(ctx, jam_qjs_web_cache_class(ctx), c);
    JSValue r = run_frame(ctx, JS_UNDEFINED, 0, NULL, 0u, 0u);
    if (JS_IsException(r)) { JS_FreeValue(ctx, JS_GetException(ctx)); return -3; }
    JS_FreeValue(ctx, r);
    return 0;
}

static JamNativeObj *get_nat(const JamJsFrame *f, int32_t v, uint32_t tag) {
    JamNativeObj *o = (JamNativeObj *)JS_GetOpaque(f_get(f, v), jam_qjs_web_obj_class(f->ctx));
    return (o && o->tag == tag) ? o : NULL;
}

int32_t jam_web_js_op(JamJsFrame *f, uint32_t op, int32_t a, int32_t b, int32_t c) {
    JSValueConst x = f_get(f, a);
    switch (op) {
    case 0: return f->argc;
    case 1: return f->has_exc;
    case 2:
        if (JS_IsUndefined(x) || JS_IsNull(x)) return JS_IsUndefined(x) ? 0 : 1;
        if (JS_IsBool(x) || JS_IsNumber(x) || JS_IsString(x)) return JS_IsBool(x) ? 2 : (JS_IsNumber(x) ? 3 : 4);
        return JS_IsFunction(f->ctx, x) ? 6 : (JS_IsObject(x) ? 5 : (JS_IsSymbol(x) ? 7 : 8));
    case 3: { int r = JS_ToBool(f->ctx, x); if (r < 0) f->has_exc = 1; return r; }
    case 4: { JSValue old = f->ret; f->ret = JS_DupValue(f->ctx, x); JS_FreeValue(f->ctx, old); return 0; }
    case 5: JS_Throw(f->ctx, JS_DupValue(f->ctx, x)); f->has_exc = 1; return 0;
    case 6: return a == -1 ? f_add(f, JS_NewObject(f->ctx)) : f_add(f, JS_NewObjectProto(f->ctx, a == -2 ? JS_NULL : x));
    case 7: return f_add(f, JS_NewArray(f->ctx));
    case 8: return f_add(f, JS_GetPropertyUint32(f->ctx, x, (uint32_t)b));
    case 9: { int r = JS_DefinePropertyValueUint32(f->ctx, x, (uint32_t)b, JS_DupValue(f->ctx, f_get(f, c)), JS_PROP_C_W_E | JS_PROP_THROW); if (r < 0) f->has_exc = 1; return r; }
    case 10: { int r = JS_SetConstructor(f->ctx, x, f_get(f, b)); if (r < 0) f->has_exc = 1; return r; }
    case 11: { int r = JS_SetPrototype(f->ctx, x, f_get(f, b)); if (r < 0) f->has_exc = 1; return r; }
    case 12: return f_add(f, JS_GetPrototype(f->ctx, x));
    case 13: return f_add(f, a == 0 ? JS_GetGlobalObject(f->ctx) : (a == 1 ? JS_GetClassProto(f->ctx, jam_qjs_web_cache_class(f->ctx)) : JS_NewError(f->ctx)));
    case 14: { JSAtom at = JS_ValueToAtom(f->ctx, f_get(f, b)); if (at == JS_ATOM_NULL) { f->has_exc = 1; return -99; } JSValue v = JS_GetProperty(f->ctx, x, at); JS_FreeAtom(f->ctx, at); return f_add(f, v); }
    case 15: {
        JSPropertyEnum *tab = NULL; uint32_t len = 0;
        if (JS_GetOwnPropertyNames(f->ctx, &tab, &len, x, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0) { f->has_exc = 1; return -99; }
        JSValue arr = JS_NewArray(f->ctx);
        for (uint32_t i = 0; i < len && !JS_IsException(arr); i++) {
            JSValue s = JS_AtomToString(f->ctx, tab[i].atom);
            if (JS_IsException(s) || JS_DefinePropertyValueUint32(f->ctx, arr, i, s, JS_PROP_C_W_E) < 0) { JS_FreeValue(f->ctx, arr); arr = JS_EXCEPTION; }
        }
        JS_FreePropertyEnum(f->ctx, tab, len); return f_add(f, arr);
    }
    case 16: return JS_IsArray(x) ? 1 : 0;
    case 17: { int r = JS_IsInstanceOf(f->ctx, x, f_get(f, b)); if (r < 0) f->has_exc = 1; return r; }
    case 18: { JSValueConst y = f_get(f, b); return (JS_VALUE_GET_TAG(x) == JS_VALUE_GET_TAG(y) && JS_VALUE_GET_PTR(x) == JS_VALUE_GET_PTR(y)) ? 1 : 0; }
    case 19: return JS_IsDataView(x) ? 1 : 0;
    case 20: return get_nat(f, a, (uint32_t)b) ? 1 : 0;
    case 21: { JamNativeObj *o = get_nat(f, a, (uint32_t)b); return o ? (int32_t)o->aux : 0; }
    case 22: { JamNativeObj *o = get_nat(f, a, (uint32_t)b); if (!o) return -3; o->aux = (uint32_t)c; return 0; }
    case 23: { JamNativeObj *o = get_nat(f, a, (uint32_t)b); return (o && (uint32_t)c < 2u) ? f_add(f, JS_DupValue(f->ctx, o->slots[c])) : -1; }
    case 24: {
        uint32_t tag = (uint32_t)b & 0xFFFFu, sl = ((uint32_t)b >> 16) & 1u;
        JamNativeObj *o = get_nat(f, a, tag);
        if (!o) return -3;
        JSValue old = o->slots[sl]; o->slots[sl] = JS_DupValue(f->ctx, f_get(f, c)); JS_FreeValue(f->ctx, old); return 0;
    }
    case 25: return (int32_t)f->t_cnt;
    case 26: { uint32_t m = a >= 0 ? (uint32_t)a : 0u; while (f->t_cnt > m) JS_FreeValue(f->ctx, f->temps[--f->t_cnt]); return 0; }
    case 27: return f_add(f, JS_ToString(f->ctx, x));
    default: return -1;
    }
}

int32_t jam_web_js_num(JamJsFrame *f, uint32_t op, int32_t v, double *val) {
    if (op == 0) { if (JS_ToFloat64(f->ctx, val, f_get(f, v)) != 0) { f->has_exc = 1; return -1; } return 0; }
    return f_add(f, JS_NewFloat64(f->ctx, *val));
}

static int extract_buf(JSContext *ctx, JSValueConst x, int32_t mode, uint8_t **ptr, size_t *len) {
    *ptr = NULL; *len = 0;
    if (JS_HasException(ctx)) return -4;
    int ta = JS_GetTypedArrayType(x);
    if (mode == 1 && ta != JS_TYPED_ARRAY_UINT8) return -3;
    if (ta >= 0) {
        if (mode == 2) return -3;
        size_t bo = 0, bl = 0, asz = 0;
        JSValue ab = JS_GetTypedArrayBuffer(ctx, x, &bo, &bl, NULL);
        if (JS_IsException(ab)) { JS_FreeValue(ctx, JS_GetException(ctx)); return -4; }
        uint8_t *ap = JS_GetArrayBuffer(ctx, &asz, ab); JS_FreeValue(ctx, ab);
        if (!ap) { if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx)); return -4; }
        if (bo > asz || bl > asz - bo) return -4;
        *ptr = ap + bo; *len = bl; return 0;
    }
    if (mode == 3) return -3;
    size_t asz = 0; uint8_t *ap = JS_GetArrayBuffer(ctx, &asz, x);
    if (ap) { *ptr = ap; *len = asz; return 0; }
    if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
    return JS_IsArrayBuffer(x) ? -4 : -3;
}

int32_t jam_web_js_bytes_out(JamJsFrame *f, uint32_t op, int32_t v, int32_t arg, uint8_t *buf, size_t cap, size_t *out_len) {
    const uint8_t *p = NULL; size_t l = 0; const char *cs = NULL;
    if (op == 0) {
        cs = JS_ToCStringLen2(f->ctx, &l, f_get(f, v), arg ? 1 : 0);
        if (!cs) { f->has_exc = 1; *out_len = 0; return -1; }
        p = (const uint8_t *)cs;
    } else if (op == 1) {
        uint8_t *bp = NULL; int rc = extract_buf(f->ctx, f_get(f, v), arg, &bp, &l);
        *out_len = l; if (rc != 0) return rc; p = bp;
    } else {
        JamNativeObj *o = get_nat(f, v, (uint32_t)arg);
        if (!o) { *out_len = 0; return -3; }
        p = o->bytes; l = o->len;
    }
    *out_len = l;
    int32_t ret = l > cap ? -2 : 0;
    if (ret == 0 && l > 0 && buf && p) memcpy(buf, p, l);
    if (cs) JS_FreeCString(f->ctx, cs);
    return ret;
}

int32_t jam_web_js_bytes_in(JamJsFrame *f, uint32_t op, int32_t a, int32_t b, const uint8_t *data, size_t len) {
    if (op == 0) return f_add(f, JS_NewStringLen(f->ctx, data ? (const char *)data : "", len));
    if (op == 1 || op == 6) {
        JSValue lv = JS_NewInt32(f->ctx, b);
        JSValue u = (op == 6) ? JS_NewTypedArray(f->ctx, 1, &lv, JS_TYPED_ARRAY_UINT8)
                              : JS_NewUint8ArrayCopy(f->ctx, data ? data : (const uint8_t *)"", len);
        if (!JS_IsException(u) && a >= 0 && JS_SetPrototype(f->ctx, u, f_get(f, a)) < 0) { JS_FreeValue(f->ctx, u); f->has_exc = 1; return -99; }
        return f_add(f, u);
    }
    if (op == 2) {
        char m[256]; size_t n = len < 255u ? len : 255u;
        if (n > 0 && data) memcpy(m, data, n); m[n] = '\0';
        if (a == 1) JS_ThrowRangeError(f->ctx, "%s", m); else JS_ThrowTypeError(f->ctx, "%s", m);
        f->has_exc = 1; return 0;
    }
    if (op == 3) {
        if (b < 0 || (len > 0 && !data)) return -2;
        uint8_t *p = NULL; size_t dl = 0; JSValueConst tv = f_get(f, a);
        if (extract_buf(f->ctx, tv, 1, &p, &dl) != 0) return -1;
        JSValue ab = JS_GetTypedArrayBuffer(f->ctx, tv, NULL, NULL, NULL);
        if (JS_IsException(ab)) { f->has_exc = 1; return -1; }
        int imm = JS_IsImmutableArrayBuffer(ab); JS_FreeValue(f->ctx, ab);
        if (imm == 1) { JS_ThrowTypeError(f->ctx, "ArrayBuffer is immutable"); f->has_exc = 1; return -1; }
        size_t off = (size_t)b;
        if (off > dl || len > dl - off) return -2;
        if (len > 0 && p) memcpy(p + off, data, len);
        return 0;
    }
    if (op == 4) {
        if (len > 0 && !data) return -2;
        JamNativeObj *o = get_nat(f, a, (uint32_t)b);
        if (!o) return -3;
        if (len == 0) { js_free(f->ctx, o->bytes); o->bytes = NULL; o->len = 0; return 0; }
        uint8_t *nb = (uint8_t *)js_realloc(f->ctx, o->bytes, len);
        if (!nb) { JS_ThrowOutOfMemory(f->ctx); f->has_exc = 1; return -1; }
        memcpy(nb, data, len); o->bytes = nb; o->len = len; return 0;
    }
    JSAtom at = JS_NewAtomLen(f->ctx, data ? (const char *)data : "", len);
    if (at == JS_ATOM_NULL) { f->has_exc = 1; return -99; }
    JSValue v = JS_GetProperty(f->ctx, f_get(f, a), at);
    JS_FreeAtom(f->ctx, at); return f_add(f, v);
}

int32_t jam_web_js_new_native(JamJsFrame *f, int32_t proto, int32_t nt, uint32_t tag, uint32_t aux, const uint8_t *bytes, size_t len) {
    JSValue p = JS_UNDEFINED;
    if (nt >= 0 && JS_IsObject(f_get(f, nt))) {
        JSValue ntp = JS_GetPropertyStr(f->ctx, f_get(f, nt), "prototype");
        if (JS_IsException(ntp)) { f->has_exc = 1; return -99; }
        if (JS_IsObject(ntp)) p = ntp; else JS_FreeValue(f->ctx, ntp);
    }
    if (JS_IsUndefined(p)) p = JS_DupValue(f->ctx, f_get(f, proto));
    JSValue obj = JS_NewObjectProtoClass(f->ctx, p, jam_qjs_web_obj_class(f->ctx));
    JS_FreeValue(f->ctx, p);
    if (JS_IsException(obj)) { f->has_exc = 1; return -99; }
    JamNativeObj *o = (JamNativeObj *)js_mallocz(f->ctx, sizeof(JamNativeObj));
    if (!o) { JS_FreeValue(f->ctx, obj); JS_ThrowOutOfMemory(f->ctx); f->has_exc = 1; return -99; }
    o->tag = tag; o->aux = aux; o->slots[0] = JS_UNDEFINED; o->slots[1] = JS_UNDEFINED;
    if (len > 0 && bytes) {
        o->bytes = (uint8_t *)js_malloc(f->ctx, len);
        if (!o->bytes) { js_free(f->ctx, o); JS_FreeValue(f->ctx, obj); JS_ThrowOutOfMemory(f->ctx); f->has_exc = 1; return -99; }
        memcpy(o->bytes, bytes, len); o->len = len;
    }
    JS_SetOpaque(obj, o); return f_add(f, obj);
}

int32_t jam_web_js_prop(JamJsFrame *f, uint32_t op, int32_t obj, const uint8_t *name, size_t len, int32_t a, int32_t b, int32_t fl) {
    if (op == 2) {
        if (b < 0 || b > INT16_MAX) { JS_ThrowRangeError(f->ctx, "invalid handler id"); f->has_exc = 1; return -99; }
        char nm[64]; size_t n = len < 63u ? len : 63u;
        if (n > 0 && name) memcpy(nm, name, n); nm[n] = '\0';
        return f_add(f, JS_NewCFunctionMagic(f->ctx, fl ? tramp_ctor : tramp_fn, nm, a, fl ? JS_CFUNC_constructor_magic : JS_CFUNC_generic_magic, b));
    }
    JSAtom at = (op == 3) ? JS_ValueToAtom(f->ctx, f_get(f, a)) : JS_NewAtomLen(f->ctx, name ? (const char *)name : "", len);
    if (at == JS_ATOM_NULL) { f->has_exc = 1; return -1; }
    if (op == 4) {
        JSPropertyDescriptor d; int has = JS_GetOwnProperty(f->ctx, &d, f_get(f, obj), at); JS_FreeAtom(f->ctx, at);
        if (has <= 0) { if (has < 0) f->has_exc = 1; return has; }
        int out = (int)(1u | (((uint32_t)d.flags & 0xFFu) << 1));
        if (a >= 0) {
            JSValue ca = JS_GetClassProto(f->ctx, jam_qjs_web_cache_class(f->ctx));
            int sr = JS_SetPropertyUint32(f->ctx, ca, (uint32_t)a, d.getter); JS_FreeValue(f->ctx, ca);
            if (sr < 0) { JS_FreeValue(f->ctx, d.value); JS_FreeValue(f->ctx, d.setter); f->has_exc = 1; return -1; }
        } else JS_FreeValue(f->ctx, d.getter);
        JS_FreeValue(f->ctx, d.value); JS_FreeValue(f->ctx, d.setter); return out;
    }
    int pf = ((fl & 1) ? JS_PROP_WRITABLE : 0) | ((fl & 2) ? JS_PROP_ENUMERABLE : 0) | ((fl & 4) ? JS_PROP_CONFIGURABLE : 0) | ((fl & 8) ? JS_PROP_THROW : 0), rc;
    int32_t gh = 0;
    if (op == 0 || op == 3) {
        JSValueConst val = f_get(f, op == 3 ? b : a);
        rc = (fl & 128) ? JS_SetProperty(f->ctx, f_get(f, obj), at, JS_DupValue(f->ctx, val))
           : ((fl & 16) ? JS_DefineProperty(f->ctx, f_get(f, obj), at, val, JS_UNDEFINED, JS_UNDEFINED, JS_PROP_HAS_VALUE | JS_PROP_THROW)
                        : JS_DefinePropertyValue(f->ctx, f_get(f, obj), at, JS_DupValue(f->ctx, val), pf));
    } else {
        char gn[72] = "get ", sn[72] = "set "; size_t n = len < 60u ? len : 60u;
        if (n > 0 && name) { memcpy(gn + 4, name, n); memcpy(sn + 4, name, n); }
        gn[4 + n] = '\0'; sn[4 + n] = '\0';
        JSValue g = a >= 0 ? JS_NewCFunctionMagic(f->ctx, tramp_fn, (fl & 32) ? gn : "", 0, JS_CFUNC_generic_magic, a) : JS_UNDEFINED;
        JSValue s = b >= 0 ? JS_NewCFunctionMagic(f->ctx, tramp_fn, (fl & 32) ? sn : "", 1, JS_CFUNC_generic_magic, b) : JS_UNDEFINED;
        if (JS_IsException(g) || JS_IsException(s) || ((fl & 64) && (gh = f_add(f, JS_DupValue(f->ctx, g))) < 0)) {
            JS_FreeValue(f->ctx, g); JS_FreeValue(f->ctx, s); JS_FreeAtom(f->ctx, at); f->has_exc = 1; return -1;
        }
        rc = JS_DefinePropertyGetSet(f->ctx, f_get(f, obj), at, g, s, pf);
    }
    JS_FreeAtom(f->ctx, at);
    if (rc < 0) { f->has_exc = 1; return -1; }
    return (fl & 64) ? gh : 0;
}

int32_t jam_web_js_call(JamJsFrame *f, int32_t fn, int32_t tv, const int32_t *args, size_t ac) {
    JSValueConst av[4]; size_t n = (args && ac > 0) ? (ac < 4u ? ac : 4u) : 0u;
    for (size_t i = 0; i < n; i++) av[i] = f_get(f, args[i]);
    return f_add(f, JS_Call(f->ctx, f_get(f, fn), f_get(f, tv), (int)n, av));
}

int32_t jam_web_js_u8_subarray(JamJsFrame *f, int32_t src, size_t start, size_t end, int32_t proto) {
    JSValueConst x = f_get(f, src); JSValue ab = JS_UNDEFINED; size_t bo = 0, bl = 0;
    if (JS_GetTypedArrayType(x) == JS_TYPED_ARRAY_UINT8) {
        ab = JS_GetTypedArrayBuffer(f->ctx, x, &bo, &bl, NULL);
        if (JS_IsException(ab)) { f->has_exc = 1; return -99; }
    } else if (JS_GetArrayBuffer(f->ctx, &bl, x)) {
        ab = JS_DupValue(f->ctx, x);
    } else { f->has_exc = 1; return -99; }
    if (start > bl) start = bl; if (end < start) end = start; if (end > bl) end = bl;
    JSValueConst av[3] = { ab, JS_NewInt64(f->ctx, (int64_t)(bo + start)), JS_NewInt64(f->ctx, (int64_t)(end - start)) };
    JSValue view = JS_NewTypedArray(f->ctx, 3, av, JS_TYPED_ARRAY_UINT8);
    JS_FreeValue(f->ctx, ab);
    if (!JS_IsException(view) && proto >= 0 && JS_SetPrototype(f->ctx, view, f_get(f, proto)) < 0) { JS_FreeValue(f->ctx, view); f->has_exc = 1; return -99; }
    return f_add(f, view);
}
