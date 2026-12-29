#include "web_qjs_internal.h"

#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* ---- Event, CustomEvent, ErrorEvent, MessageEvent & EventTarget (DOM Standard §2) ---- */

enum {
    EV_KIND_BASE = 0,
    EV_KIND_CUSTOM,
    EV_KIND_ERROR,
    EV_KIND_MESSAGE,
};

typedef struct JSEvent {
    JSValue type;
    JSValue target;
    JSValue current_target;
    JSValue detail;        /* CustomEvent */
    JSValue message;       /* ErrorEvent */
    JSValue filename;      /* ErrorEvent */
    JSValue error;         /* ErrorEvent */
    JSValue data;          /* MessageEvent */
    JSValue origin;        /* MessageEvent */
    JSValue last_event_id; /* MessageEvent */
    JSValue source;        /* MessageEvent */
    JSValue ports;         /* MessageEvent */
    double time_stamp;
    uint32_t lineno;
    uint32_t colno;
    uint8_t subkind;
    uint8_t event_phase;
    uint8_t bubbles;
    uint8_t cancelable;
    uint8_t composed;
    uint8_t is_trusted;
    uint8_t stop_prop;
    uint8_t stop_imm;
    uint8_t canceled;
    uint8_t in_passive;
    uint8_t dispatch_flag;
    uint8_t initialized;
} JSEvent;

typedef struct JSEvListener {
    uint64_t id;
    JSAtom type;
    JSValue callback;
    JSValue signal;
    uint8_t capture;
    uint8_t once;
    uint8_t passive;
    uint8_t removed;
    uint8_t is_onhandler;
} JSEvListener;

typedef struct JSEventTarget {
    JSEvListener *listeners;
    size_t len;
    size_t cap;
    uint32_t dispatch_depth;
    uint64_t next_listener_id;
} JSEventTarget;

static void event_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JSEvent *e = (JSEvent *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!e) return;
    JS_MarkValue(rt, e->type, mf);
    JS_MarkValue(rt, e->target, mf);
    JS_MarkValue(rt, e->current_target, mf);
    JS_MarkValue(rt, e->detail, mf);
    JS_MarkValue(rt, e->message, mf);
    JS_MarkValue(rt, e->filename, mf);
    JS_MarkValue(rt, e->error, mf);
    JS_MarkValue(rt, e->data, mf);
    JS_MarkValue(rt, e->origin, mf);
    JS_MarkValue(rt, e->last_event_id, mf);
    JS_MarkValue(rt, e->source, mf);
    JS_MarkValue(rt, e->ports, mf);
}

static void event_fin(JSRuntime *rt, JSValue val) {
    JSEvent *e = (JSEvent *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!e) return;
    JS_FreeValueRT(rt, e->type);
    JS_FreeValueRT(rt, e->target);
    JS_FreeValueRT(rt, e->current_target);
    JS_FreeValueRT(rt, e->detail);
    JS_FreeValueRT(rt, e->message);
    JS_FreeValueRT(rt, e->filename);
    JS_FreeValueRT(rt, e->error);
    JS_FreeValueRT(rt, e->data);
    JS_FreeValueRT(rt, e->origin);
    JS_FreeValueRT(rt, e->last_event_id);
    JS_FreeValueRT(rt, e->source);
    JS_FreeValueRT(rt, e->ports);
    js_free_rt(rt, e);
}

static void et_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JSEventTarget *et = (JSEventTarget *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!et) return;
    for (size_t i = 0; i < et->len; i++) {
        JS_MarkValue(rt, et->listeners[i].callback, mf);
        JS_MarkValue(rt, et->listeners[i].signal, mf);
    }
}

static void et_fin(JSRuntime *rt, JSValue val) {
    JSEventTarget *et = (JSEventTarget *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!et) return;
    for (size_t i = 0; i < et->len; i++) {
        JS_FreeAtomRT(rt, et->listeners[i].type);
        JS_FreeValueRT(rt, et->listeners[i].callback);
        JS_FreeValueRT(rt, et->listeners[i].signal);
    }
    js_free_rt(rt, et->listeners);
    js_free_rt(rt, et);
}

int jam_web_events_init_runtime(JSRuntime *rt, JamWebClasses *cls) {
    static const JSClassDef kEvent = { .class_name = "Event", .finalizer = event_fin, .gc_mark = event_mark };
    static const JSClassDef kEt    = { .class_name = "EventTarget", .finalizer = et_fin, .gc_mark = et_mark };
    JS_NewClassID(rt, &cls->event);
    JS_NewClassID(rt, &cls->event_target);
    if (JS_NewClass(rt, cls->event, &kEvent) < 0 ||
        JS_NewClass(rt, cls->event_target, &kEt) < 0) {
        return -1;
    }
    return 0;
}

static JSEvent *unwrap_event(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls) {
        JS_ThrowInternalError(ctx, "web context missing");
        return NULL;
    }
    JSEvent *e = (JSEvent *)JS_GetOpaque2(ctx, this_val, cls->event);
    if (!e && !JS_HasException(ctx)) {
        JS_ThrowTypeError(ctx, "Illegal invocation");
    }
    return e;
}

static JSValue ev_get_is_trusted(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls) return JS_ThrowInternalError(ctx, "web context missing");
    JSEvent *e = (JSEvent *)JS_GetOpaque(this_val, cls->event);
    if (!e) return JS_ThrowTypeError(ctx, "Illegal invocation");
    return JS_NewBool(ctx, e->is_trusted != 0);
}

static JSEvent *alloc_event_struct(JSContext *ctx, uint8_t subkind) {
    JSEvent *e = (JSEvent *)js_mallocz(ctx, sizeof(*e));
    if (!e) {
        JS_ThrowOutOfMemory(ctx);
        return NULL;
    }
    e->subkind = subkind;
    e->type = JS_NewString(ctx, "");
    e->target = JS_NULL;
    e->current_target = JS_NULL;
    e->detail = JS_NULL;
    e->message = JS_NewString(ctx, "");
    e->filename = JS_NewString(ctx, "");
    e->error = JS_NULL;
    e->data = JS_NULL;
    e->origin = JS_NewString(ctx, "");
    e->last_event_id = JS_NewString(ctx, "");
    e->source = JS_NULL;
    e->ports = JS_UNDEFINED;
    e->time_stamp = jam_web_perf_now_ms(ctx);
    e->initialized = 1u;
    return e;
}

static void free_event_struct(JSContext *ctx, JSEvent *e) {
    if (!e) return;
    JS_FreeValue(ctx, e->type);
    JS_FreeValue(ctx, e->target);
    JS_FreeValue(ctx, e->current_target);
    JS_FreeValue(ctx, e->detail);
    JS_FreeValue(ctx, e->message);
    JS_FreeValue(ctx, e->filename);
    JS_FreeValue(ctx, e->error);
    JS_FreeValue(ctx, e->data);
    JS_FreeValue(ctx, e->origin);
    JS_FreeValue(ctx, e->last_event_id);
    JS_FreeValue(ctx, e->source);
    JS_FreeValue(ctx, e->ports);
    js_free(ctx, e);
}

static JSValue wrap_event_obj(JSContext *ctx, JSValueConst new_target, int gid, JSEvent *e) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls) {
        free_event_struct(ctx, e);
        return JS_ThrowInternalError(ctx, "web context missing");
    }
    JSValue proto = jam_web_resolve_subclass_proto(ctx, new_target, gid);
    if (JS_IsException(proto)) {
        free_event_struct(ctx, e);
        return JS_EXCEPTION;
    }
    JSValue obj = JS_NewObjectProtoClass(ctx, proto, cls->event);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) {
        free_event_struct(ctx, e);
        return JS_EXCEPTION;
    }
    JS_SetOpaque(obj, e);
    /* Unforgeable own accessor `isTrusted` per DOM Standard §2.2 (same getter function per realm). */
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (wc && JS_IsUndefined(wc->ev_is_trusted_get)) {
        wc->ev_is_trusted_get = JS_NewCFunction2(
            ctx, ev_get_is_trusted, "get isTrusted", 0, JS_CFUNC_generic, 0);
    }
    JSAtom it_at = JS_NewAtom(ctx, "isTrusted");
    if (it_at != JS_ATOM_NULL && wc && !JS_IsUndefined(wc->ev_is_trusted_get)) {
        JSValue getter = JS_DupValue(ctx, wc->ev_is_trusted_get);
        int rc = JS_DefinePropertyGetSet(ctx, obj, it_at, getter, JS_UNDEFINED, JS_PROP_ENUMERABLE);
        JS_FreeAtom(ctx, it_at);
        if (rc < 0) {
            JS_FreeValue(ctx, obj);
            return JS_EXCEPTION;
        }
    } else if (it_at != JS_ATOM_NULL) {
        JS_FreeAtom(ctx, it_at);
    }
    return obj;
}

static int read_opt_bool(JSContext *ctx, JSValueConst dict, const char *name, uint8_t *out) {
    JSValue v = JS_GetPropertyStr(ctx, dict, name);
    if (JS_IsException(v)) return -1;
    if (!JS_IsUndefined(v)) {
        int b = JS_ToBool(ctx, v);
        JS_FreeValue(ctx, v);
        if (b < 0) return -1;
        *out = b ? 1u : 0u;
    }
    return 0;
}

static int read_event_init(JSContext *ctx, JSValueConst init, JSEvent *e) {
    int has = jam_web_check_dict(ctx, init, "eventInitDict");
    if (has < 0) return -1;
    if (has == 0) return 0;
    if (read_opt_bool(ctx, init, "bubbles", &e->bubbles) < 0 ||
        read_opt_bool(ctx, init, "cancelable", &e->cancelable) < 0 ||
        read_opt_bool(ctx, init, "composed", &e->composed) < 0) {
        return -1;
    }
    return 0;
}

static JSValue event_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    if (!jam_web_require_args(ctx, argc, 1, "Event constructor")) return JS_EXCEPTION;
    JSValue type = JS_ToString(ctx, argv[0]);
    if (JS_IsException(type)) return JS_EXCEPTION;
    JSEvent *e = alloc_event_struct(ctx, EV_KIND_BASE);
    if (!e) { JS_FreeValue(ctx, type); return JS_EXCEPTION; }
    JS_FreeValue(ctx, e->type);
    e->type = type;
    if (argc >= 2 && read_event_init(ctx, argv[1], e) < 0) {
        free_event_struct(ctx, e);
        return JS_EXCEPTION;
    }
    return wrap_event_obj(ctx, new_target, GID_EVENT, e);
}

static JSValue custom_event_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    if (!jam_web_require_args(ctx, argc, 1, "CustomEvent constructor")) return JS_EXCEPTION;
    JSValue type = JS_ToString(ctx, argv[0]);
    if (JS_IsException(type)) return JS_EXCEPTION;
    JSEvent *e = alloc_event_struct(ctx, EV_KIND_CUSTOM);
    if (!e) { JS_FreeValue(ctx, type); return JS_EXCEPTION; }
    JS_FreeValue(ctx, e->type);
    e->type = type;
    if (argc >= 2) {
        if (read_event_init(ctx, argv[1], e) < 0) {
            free_event_struct(ctx, e);
            return JS_EXCEPTION;
        }
        int has = jam_web_check_dict(ctx, argv[1], "eventInitDict");
        if (has > 0) {
            JSValue d = JS_GetPropertyStr(ctx, argv[1], "detail");
            if (JS_IsException(d)) { free_event_struct(ctx, e); return JS_EXCEPTION; }
            if (!JS_IsUndefined(d)) {
                JS_FreeValue(ctx, e->detail);
                e->detail = d;
            }
        }
    }
    return wrap_event_obj(ctx, new_target, GID_CUSTOM_EVENT, e);
}

static JSValue error_event_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    if (!jam_web_require_args(ctx, argc, 1, "ErrorEvent constructor")) return JS_EXCEPTION;
    JSValue type = JS_ToString(ctx, argv[0]);
    if (JS_IsException(type)) return JS_EXCEPTION;
    JSEvent *e = alloc_event_struct(ctx, EV_KIND_ERROR);
    if (!e) { JS_FreeValue(ctx, type); return JS_EXCEPTION; }
    JS_FreeValue(ctx, e->type);
    e->type = type;
    if (argc >= 2) {
        if (read_event_init(ctx, argv[1], e) < 0) {
            free_event_struct(ctx, e);
            return JS_EXCEPTION;
        }
        int has = jam_web_check_dict(ctx, argv[1], "eventInitDict");
        if (has > 0) {
            JSValue mv = JS_GetPropertyStr(ctx, argv[1], "message");
            if (JS_IsException(mv)) { free_event_struct(ctx, e); return JS_EXCEPTION; }
            if (!JS_IsUndefined(mv)) {
                JSValue ms = JS_ToString(ctx, mv);
                JS_FreeValue(ctx, mv);
                if (JS_IsException(ms)) { free_event_struct(ctx, e); return JS_EXCEPTION; }
                JS_FreeValue(ctx, e->message);
                e->message = ms;
            }
            JSValue fv = JS_GetPropertyStr(ctx, argv[1], "filename");
            if (JS_IsException(fv)) { free_event_struct(ctx, e); return JS_EXCEPTION; }
            if (!JS_IsUndefined(fv)) {
                uint8_t *ubuf = NULL;
                size_t ulen = 0;
                bool rep = false;
                JSValue sv = JS_UNDEFINED;
                if (!jam_web_str_to_usv(ctx, fv, &ubuf, &ulen, &rep, &sv)) {
                    JS_FreeValue(ctx, fv);
                    free_event_struct(ctx, e);
                    return JS_EXCEPTION;
                }
                JS_FreeValue(ctx, fv);
                JSValue fs = rep ? JS_NewStringLen(ctx, (const char *)ubuf, ulen) : sv;
                if (rep) JS_FreeValue(ctx, sv);
                js_free(ctx, ubuf);
                JS_FreeValue(ctx, e->filename);
                e->filename = fs;
            }
            JSValue lv = JS_GetPropertyStr(ctx, argv[1], "lineno");
            if (JS_IsException(lv)) { free_event_struct(ctx, e); return JS_EXCEPTION; }
            if (!JS_IsUndefined(lv)) {
                uint32_t ln = 0;
                int rc = JS_ToUint32(ctx, &ln, lv);
                JS_FreeValue(ctx, lv);
                if (rc < 0) { free_event_struct(ctx, e); return JS_EXCEPTION; }
                e->lineno = ln;
            }
            JSValue cv = JS_GetPropertyStr(ctx, argv[1], "colno");
            if (JS_IsException(cv)) { free_event_struct(ctx, e); return JS_EXCEPTION; }
            if (!JS_IsUndefined(cv)) {
                uint32_t cn = 0;
                int rc = JS_ToUint32(ctx, &cn, cv);
                JS_FreeValue(ctx, cv);
                if (rc < 0) { free_event_struct(ctx, e); return JS_EXCEPTION; }
                e->colno = cn;
            }
            JSValue ev = JS_GetPropertyStr(ctx, argv[1], "error");
            if (JS_IsException(ev)) { free_event_struct(ctx, e); return JS_EXCEPTION; }
            JS_FreeValue(ctx, e->error);
            e->error = ev;
        }
    }
    return wrap_event_obj(ctx, new_target, GID_ERROR_EVENT, e);
}

static JSValue make_frozen_ports(JSContext *ctx, JSValueConst maybe_ports) {
    JSValue arr = JS_NewArray(ctx);
    if (JS_IsException(arr)) return JS_EXCEPTION;
    if (!JS_IsUndefined(maybe_ports)) {
        JamWebCtx *wc = jam_web_get_ctx(ctx);
        if (!wc) { JS_FreeValue(ctx, arr); return JS_ThrowInternalError(ctx, "web context missing"); }
        if (!is_obj_or_fn(ctx, maybe_ports)) {
            JS_FreeValue(ctx, arr);
            return JS_ThrowTypeError(ctx, "MessageEvent ports must be iterable");
        }
        JSAtom iter_at = JS_ValueToAtom(ctx, wc->sym_iter);
        if (iter_at == JS_ATOM_NULL) { JS_FreeValue(ctx, arr); return JS_EXCEPTION; }
        JSValue iter_fn = JS_GetProperty(ctx, maybe_ports, iter_at);
        JS_FreeAtom(ctx, iter_at);
        if (JS_IsException(iter_fn)) { JS_FreeValue(ctx, arr); return JS_EXCEPTION; }
        if (!JS_IsFunction(ctx, iter_fn)) {
            JS_FreeValue(ctx, iter_fn);
            JS_FreeValue(ctx, arr);
            return JS_ThrowTypeError(ctx, "MessageEvent ports must be iterable");
        }
        JSValue it = JS_Call(ctx, iter_fn, maybe_ports, 0, NULL);
        JS_FreeValue(ctx, iter_fn);
        if (JS_IsException(it)) { JS_FreeValue(ctx, arr); return JS_EXCEPTION; }
        JSValue next_fn = JS_GetPropertyStr(ctx, it, "next");
        if (JS_IsException(next_fn)) { JS_FreeValue(ctx, it); JS_FreeValue(ctx, arr); return JS_EXCEPTION; }
        uint32_t idx = 0;
        while (true) {
            JSValue step = JS_Call(ctx, next_fn, it, 0, NULL);
            if (JS_IsException(step)) { JS_FreeValue(ctx, next_fn); JS_FreeValue(ctx, it); JS_FreeValue(ctx, arr); return JS_EXCEPTION; }
            JSValue dv = JS_GetPropertyStr(ctx, step, "done");
            int done = JS_IsException(dv) ? -1 : JS_ToBool(ctx, dv);
            JS_FreeValue(ctx, dv);
            if (done < 0) { JS_FreeValue(ctx, step); JS_FreeValue(ctx, next_fn); JS_FreeValue(ctx, it); JS_FreeValue(ctx, arr); return JS_EXCEPTION; }
            if (done) { JS_FreeValue(ctx, step); break; }
            JSValue item = JS_GetPropertyStr(ctx, step, "value");
            JS_FreeValue(ctx, step);
            if (JS_IsException(item)) { JS_FreeValue(ctx, next_fn); JS_FreeValue(ctx, it); JS_FreeValue(ctx, arr); return JS_EXCEPTION; }
            if (!is_obj_or_fn(ctx, item)) {
                JS_FreeValue(ctx, item);
                JS_FreeValue(ctx, next_fn);
                JS_FreeValue(ctx, it);
                JS_FreeValue(ctx, arr);
                return JS_ThrowTypeError(ctx, "MessageEvent ports items must be objects");
            }
            if (JS_DefinePropertyValueUint32(ctx, arr, idx++, item, JS_PROP_C_W_E) < 0) {
                JS_FreeValue(ctx, next_fn);
                JS_FreeValue(ctx, it);
                JS_FreeValue(ctx, arr);
                return JS_EXCEPTION;
            }
        }
        JS_FreeValue(ctx, next_fn);
        JS_FreeValue(ctx, it);
    }
    JSValue g = JS_GetGlobalObject(ctx);
    JSValue obj_c = JS_GetPropertyStr(ctx, g, "Object");
    JSValue freeze_fn = JS_GetPropertyStr(ctx, obj_c, "freeze");
    JS_FreeValue(ctx, obj_c);
    JS_FreeValue(ctx, g);
    if (JS_IsFunction(ctx, freeze_fn)) {
        JSValue r = JS_Call(ctx, freeze_fn, JS_UNDEFINED, 1, &arr);
        JS_FreeValue(ctx, r);
    }
    JS_FreeValue(ctx, freeze_fn);
    return arr;
}

static JSValue message_event_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    if (!jam_web_require_args(ctx, argc, 1, "MessageEvent constructor")) return JS_EXCEPTION;
    JSValue type = JS_ToString(ctx, argv[0]);
    if (JS_IsException(type)) return JS_EXCEPTION;
    JSEvent *e = alloc_event_struct(ctx, EV_KIND_MESSAGE);
    if (!e) { JS_FreeValue(ctx, type); return JS_EXCEPTION; }
    JS_FreeValue(ctx, e->type);
    e->type = type;
    JSValue ports_in = JS_UNDEFINED;
    if (argc >= 2) {
        if (read_event_init(ctx, argv[1], e) < 0) {
            free_event_struct(ctx, e);
            return JS_EXCEPTION;
        }
        int has = jam_web_check_dict(ctx, argv[1], "eventInitDict");
        if (has > 0) {
            JSValue dv = JS_GetPropertyStr(ctx, argv[1], "data");
            if (JS_IsException(dv)) { free_event_struct(ctx, e); return JS_EXCEPTION; }
            if (!JS_IsUndefined(dv)) { JS_FreeValue(ctx, e->data); e->data = dv; }

            JSValue ov = JS_GetPropertyStr(ctx, argv[1], "origin");
            if (JS_IsException(ov)) { free_event_struct(ctx, e); return JS_EXCEPTION; }
            if (!JS_IsUndefined(ov)) {
                uint8_t *ubuf = NULL;
                size_t ulen = 0;
                bool rep = false;
                JSValue sv = JS_UNDEFINED;
                if (!jam_web_str_to_usv(ctx, ov, &ubuf, &ulen, &rep, &sv)) {
                    JS_FreeValue(ctx, ov);
                    free_event_struct(ctx, e);
                    return JS_EXCEPTION;
                }
                JS_FreeValue(ctx, ov);
                JSValue os = rep ? JS_NewStringLen(ctx, (const char *)ubuf, ulen) : sv;
                if (rep) JS_FreeValue(ctx, sv);
                js_free(ctx, ubuf);
                JS_FreeValue(ctx, e->origin);
                e->origin = os;
            }

            JSValue lv = JS_GetPropertyStr(ctx, argv[1], "lastEventId");
            if (JS_IsException(lv)) { free_event_struct(ctx, e); return JS_EXCEPTION; }
            if (!JS_IsUndefined(lv)) {
                JSValue ls = JS_ToString(ctx, lv);
                JS_FreeValue(ctx, lv);
                if (JS_IsException(ls)) { free_event_struct(ctx, e); return JS_EXCEPTION; }
                JS_FreeValue(ctx, e->last_event_id);
                e->last_event_id = ls;
            }

            JSValue sv = JS_GetPropertyStr(ctx, argv[1], "source");
            if (JS_IsException(sv)) { free_event_struct(ctx, e); return JS_EXCEPTION; }
            if (!JS_IsUndefined(sv)) { JS_FreeValue(ctx, e->source); e->source = sv; }

            ports_in = JS_GetPropertyStr(ctx, argv[1], "ports");
            if (JS_IsException(ports_in)) { free_event_struct(ctx, e); return JS_EXCEPTION; }
        }
    }
    JSValue ports = make_frozen_ports(ctx, ports_in);
    JS_FreeValue(ctx, ports_in);
    if (JS_IsException(ports)) { free_event_struct(ctx, e); return JS_EXCEPTION; }
    e->ports = ports;
    return wrap_event_obj(ctx, new_target, GID_MESSAGE_EVENT, e);
}

/* ---- Event getters & methods ---- */

static JSValue ev_get_type(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    return e ? JS_DupValue(ctx, e->type) : JS_EXCEPTION;
}
static JSValue ev_get_target(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    return e ? JS_DupValue(ctx, e->target) : JS_EXCEPTION;
}
static JSValue ev_get_current_target(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    return e ? JS_DupValue(ctx, e->current_target) : JS_EXCEPTION;
}
static JSValue ev_get_phase(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    return e ? JS_NewUint32(ctx, e->event_phase) : JS_EXCEPTION;
}
static JSValue ev_get_bubbles(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    return e ? JS_NewBool(ctx, e->bubbles != 0) : JS_EXCEPTION;
}
static JSValue ev_get_cancelable(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    return e ? JS_NewBool(ctx, e->cancelable != 0) : JS_EXCEPTION;
}
static JSValue ev_get_default_prevented(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    return e ? JS_NewBool(ctx, e->canceled != 0) : JS_EXCEPTION;
}
static JSValue ev_get_composed(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    return e ? JS_NewBool(ctx, e->composed != 0) : JS_EXCEPTION;
}
static JSValue ev_get_timestamp(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    return e ? JS_NewFloat64(ctx, e->time_stamp) : JS_EXCEPTION;
}
static JSValue ev_get_return_value(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    return e ? JS_NewBool(ctx, e->canceled == 0) : JS_EXCEPTION;
}
static JSValue ev_set_return_value(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    if (!e) return JS_EXCEPTION;
    int b = JS_ToBool(ctx, val);
    if (b < 0) return JS_EXCEPTION;
    if (!b && e->cancelable && !e->in_passive) e->canceled = 1u;
    return JS_UNDEFINED;
}
static JSValue ev_get_cancel_bubble(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    return e ? JS_NewBool(ctx, e->stop_prop != 0) : JS_EXCEPTION;
}
static JSValue ev_set_cancel_bubble(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    if (!e) return JS_EXCEPTION;
    int b = JS_ToBool(ctx, val);
    if (b < 0) return JS_EXCEPTION;
    if (b) e->stop_prop = 1u;
    return JS_UNDEFINED;
}
static JSValue ev_composed_path(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    JSEvent *e = unwrap_event(ctx, this_val);
    if (!e) return JS_EXCEPTION;
    JSValue arr = JS_NewArray(ctx);
    if (JS_IsException(arr)) return JS_EXCEPTION;
    if (e->dispatch_flag && !JS_IsNull(e->target)) {
        (void)JS_DefinePropertyValueUint32(ctx, arr, 0u, JS_DupValue(ctx, e->target), JS_PROP_C_W_E);
    }
    return arr;
}
static JSValue ev_stop_prop(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    JSEvent *e = unwrap_event(ctx, this_val);
    if (!e) return JS_EXCEPTION;
    e->stop_prop = 1u;
    return JS_UNDEFINED;
}
static JSValue ev_stop_imm(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    JSEvent *e = unwrap_event(ctx, this_val);
    if (!e) return JS_EXCEPTION;
    e->stop_prop = 1u;
    e->stop_imm = 1u;
    return JS_UNDEFINED;
}
static JSValue ev_prevent_default(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    JSEvent *e = unwrap_event(ctx, this_val);
    if (!e) return JS_EXCEPTION;
    if (e->cancelable && !e->in_passive) e->canceled = 1u;
    return JS_UNDEFINED;
}
static JSValue ev_init_event(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    JSEvent *e = unwrap_event(ctx, this_val);
    if (!e) return JS_EXCEPTION;
    if (!jam_web_require_args(ctx, argc, 1, "Event.prototype.initEvent")) return JS_EXCEPTION;
    if (e->dispatch_flag) return JS_UNDEFINED;
    JSValue type = JS_ToString(ctx, argv[0]);
    if (JS_IsException(type)) return JS_EXCEPTION;
    uint8_t b = 0, c = 0;
    if (argc >= 2) { int r = JS_ToBool(ctx, argv[1]); if (r < 0) { JS_FreeValue(ctx, type); return JS_EXCEPTION; } b = r ? 1u : 0u; }
    if (argc >= 3) { int r = JS_ToBool(ctx, argv[2]); if (r < 0) { JS_FreeValue(ctx, type); return JS_EXCEPTION; } c = r ? 1u : 0u; }
    e->initialized = 1u;
    e->stop_prop = 0u;
    e->stop_imm = 0u;
    e->canceled = 0u;
    e->is_trusted = 0u;
    JS_FreeValue(ctx, e->target);
    e->target = JS_NULL;
    JS_FreeValue(ctx, e->type);
    e->type = type;
    e->bubbles = b;
    e->cancelable = c;
    return JS_UNDEFINED;
}

static JSValue ce_get_detail(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    if (!e) return JS_EXCEPTION;
    if (e->subkind != EV_KIND_CUSTOM) return JS_ThrowTypeError(ctx, "Illegal invocation");
    return JS_DupValue(ctx, e->detail);
}
static JSValue ce_init_custom(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    JSEvent *e = unwrap_event(ctx, this_val);
    if (!e) return JS_EXCEPTION;
    if (e->subkind != EV_KIND_CUSTOM) return JS_ThrowTypeError(ctx, "Illegal invocation");
    if (!jam_web_require_args(ctx, argc, 1, "CustomEvent.prototype.initCustomEvent")) return JS_EXCEPTION;
    if (e->dispatch_flag) return JS_UNDEFINED;
    JSValue rv = ev_init_event(ctx, this_val, argc > 3 ? 3 : argc, argv);
    if (JS_IsException(rv)) return JS_EXCEPTION;
    JS_FreeValue(ctx, e->detail);
    e->detail = argc >= 4 ? JS_DupValue(ctx, argv[3]) : JS_NULL;
    return JS_UNDEFINED;
}

static JSValue ee_get_msg(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    if (!e || e->subkind != EV_KIND_ERROR) return e ? JS_ThrowTypeError(ctx, "Illegal invocation") : JS_EXCEPTION;
    return JS_DupValue(ctx, e->message);
}
static JSValue ee_get_file(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    if (!e || e->subkind != EV_KIND_ERROR) return e ? JS_ThrowTypeError(ctx, "Illegal invocation") : JS_EXCEPTION;
    return JS_DupValue(ctx, e->filename);
}
static JSValue ee_get_lineno(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    if (!e || e->subkind != EV_KIND_ERROR) return e ? JS_ThrowTypeError(ctx, "Illegal invocation") : JS_EXCEPTION;
    return JS_NewUint32(ctx, e->lineno);
}
static JSValue ee_get_colno(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    if (!e || e->subkind != EV_KIND_ERROR) return e ? JS_ThrowTypeError(ctx, "Illegal invocation") : JS_EXCEPTION;
    return JS_NewUint32(ctx, e->colno);
}
static JSValue ee_get_error(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    if (!e || e->subkind != EV_KIND_ERROR) return e ? JS_ThrowTypeError(ctx, "Illegal invocation") : JS_EXCEPTION;
    return JS_DupValue(ctx, e->error);
}

static JSValue me_get_data(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    if (!e || e->subkind != EV_KIND_MESSAGE) return e ? JS_ThrowTypeError(ctx, "Illegal invocation") : JS_EXCEPTION;
    return JS_DupValue(ctx, e->data);
}
static JSValue me_get_origin(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    if (!e || e->subkind != EV_KIND_MESSAGE) return e ? JS_ThrowTypeError(ctx, "Illegal invocation") : JS_EXCEPTION;
    return JS_DupValue(ctx, e->origin);
}
static JSValue me_get_last_id(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    if (!e || e->subkind != EV_KIND_MESSAGE) return e ? JS_ThrowTypeError(ctx, "Illegal invocation") : JS_EXCEPTION;
    return JS_DupValue(ctx, e->last_event_id);
}
static JSValue me_get_source(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    if (!e || e->subkind != EV_KIND_MESSAGE) return e ? JS_ThrowTypeError(ctx, "Illegal invocation") : JS_EXCEPTION;
    return JS_DupValue(ctx, e->source);
}
static JSValue me_get_ports(JSContext *ctx, JSValueConst this_val) {
    JSEvent *e = unwrap_event(ctx, this_val);
    if (!e || e->subkind != EV_KIND_MESSAGE) return e ? JS_ThrowTypeError(ctx, "Illegal invocation") : JS_EXCEPTION;
    return JS_DupValue(ctx, e->ports);
}
static JSValue me_init_msg(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    JSEvent *e = unwrap_event(ctx, this_val);
    if (!e || e->subkind != EV_KIND_MESSAGE) return e ? JS_ThrowTypeError(ctx, "Illegal invocation") : JS_EXCEPTION;
    if (!jam_web_require_args(ctx, argc, 1, "MessageEvent.prototype.initMessageEvent")) return JS_EXCEPTION;
    if (e->dispatch_flag) return JS_UNDEFINED;
    JSValue rv = ev_init_event(ctx, this_val, argc > 3 ? 3 : argc, argv);
    if (JS_IsException(rv)) return JS_EXCEPTION;
    JSValue new_data = argc >= 4 ? JS_DupValue(ctx, argv[3]) : JS_NULL;
    JSValue new_origin = argc >= 5 ? JS_ToString(ctx, argv[4]) : JS_NewString(ctx, "");
    if (JS_IsException(new_origin)) { JS_FreeValue(ctx, new_data); return JS_EXCEPTION; }
    JSValue new_last = argc >= 6 ? JS_ToString(ctx, argv[5]) : JS_NewString(ctx, "");
    if (JS_IsException(new_last)) { JS_FreeValue(ctx, new_data); JS_FreeValue(ctx, new_origin); return JS_EXCEPTION; }
    JSValue new_src = argc >= 7 ? JS_DupValue(ctx, argv[6]) : JS_NULL;
    JSValue new_ports = make_frozen_ports(ctx, argc >= 8 ? argv[7] : JS_UNDEFINED);
    if (JS_IsException(new_ports)) {
        JS_FreeValue(ctx, new_data); JS_FreeValue(ctx, new_origin);
        JS_FreeValue(ctx, new_last); JS_FreeValue(ctx, new_src);
        return JS_EXCEPTION;
    }
    JS_FreeValue(ctx, e->data); e->data = new_data;
    JS_FreeValue(ctx, e->origin); e->origin = new_origin;
    JS_FreeValue(ctx, e->last_event_id); e->last_event_id = new_last;
    JS_FreeValue(ctx, e->source); e->source = new_src;
    JS_FreeValue(ctx, e->ports); e->ports = new_ports;
    return JS_UNDEFINED;
}

#define EV_CONSTS \
    JS_PROP_INT32_DEF("NONE", 0, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("CAPTURING_PHASE", 1, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("AT_TARGET", 2, JS_PROP_ENUMERABLE), \
    JS_PROP_INT32_DEF("BUBBLING_PHASE", 3, JS_PROP_ENUMERABLE)

static const JSCFunctionListEntry kEventProto[] = {
    JS_CGETSET_DEF2("type", ev_get_type, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF2("target", ev_get_target, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF2("srcElement", ev_get_target, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF2("currentTarget", ev_get_current_target, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF2("eventPhase", ev_get_phase, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF2("bubbles", ev_get_bubbles, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF2("cancelable", ev_get_cancelable, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF2("defaultPrevented", ev_get_default_prevented, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF2("composed", ev_get_composed, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF2("timeStamp", ev_get_timestamp, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF2("returnValue", ev_get_return_value, ev_set_return_value, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF2("cancelBubble", ev_get_cancel_bubble, ev_set_cancel_bubble, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CFUNC_DEF("composedPath", 0, ev_composed_path),
    JS_CFUNC_DEF("stopPropagation", 0, ev_stop_prop),
    JS_CFUNC_DEF("stopImmediatePropagation", 0, ev_stop_imm),
    JS_CFUNC_DEF("preventDefault", 0, ev_prevent_default),
    JS_CFUNC_DEF("initEvent", 1, ev_init_event),
    JS_PROP_STRING_DEF("[Symbol.toStringTag]", "Event", JS_PROP_CONFIGURABLE),
    EV_CONSTS,
};
static const JSCFunctionListEntry kEventCtor[] = { EV_CONSTS };

JSValue jam_web_build_event(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    return jam_web_build_class_ctor(ctx, "Event", 1, event_ctor, JS_UNDEFINED, JS_UNDEFINED,
                                    kEventProto, sizeof(kEventProto) / sizeof(kEventProto[0]),
                                    kEventCtor, sizeof(kEventCtor) / sizeof(kEventCtor[0]));
}

JSValue jam_web_build_custom_event(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    JSValue ev_c = jam_web_get_cached_global(ctx, GID_EVENT);
    if (JS_IsException(ev_c)) return JS_EXCEPTION;
    JSValue ev_p = JS_GetPropertyStr(ctx, ev_c, "prototype");
    static const JSCFunctionListEntry kCeProto[] = {
        JS_CGETSET_DEF2("detail", ce_get_detail, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CFUNC_DEF("initCustomEvent", 1, ce_init_custom),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "CustomEvent", JS_PROP_CONFIGURABLE),
    };
    JSValue ctor = jam_web_build_class_ctor(ctx, "CustomEvent", 1, custom_event_ctor, ev_c, ev_p,
                                            kCeProto, sizeof(kCeProto) / sizeof(kCeProto[0]), NULL, 0);
    JS_FreeValue(ctx, ev_p);
    JS_FreeValue(ctx, ev_c);
    return ctor;
}

JSValue jam_web_build_error_event(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    JSValue ev_c = jam_web_get_cached_global(ctx, GID_EVENT);
    if (JS_IsException(ev_c)) return JS_EXCEPTION;
    JSValue ev_p = JS_GetPropertyStr(ctx, ev_c, "prototype");
    static const JSCFunctionListEntry kEeProto[] = {
        JS_CGETSET_DEF2("message", ee_get_msg, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CGETSET_DEF2("filename", ee_get_file, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CGETSET_DEF2("lineno", ee_get_lineno, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CGETSET_DEF2("colno", ee_get_colno, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CGETSET_DEF2("error", ee_get_error, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "ErrorEvent", JS_PROP_CONFIGURABLE),
    };
    JSValue ctor = jam_web_build_class_ctor(ctx, "ErrorEvent", 1, error_event_ctor, ev_c, ev_p,
                                            kEeProto, sizeof(kEeProto) / sizeof(kEeProto[0]), NULL, 0);
    JS_FreeValue(ctx, ev_p);
    JS_FreeValue(ctx, ev_c);
    return ctor;
}

JSValue jam_web_build_message_event(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    JSValue ev_c = jam_web_get_cached_global(ctx, GID_EVENT);
    if (JS_IsException(ev_c)) return JS_EXCEPTION;
    JSValue ev_p = JS_GetPropertyStr(ctx, ev_c, "prototype");
    static const JSCFunctionListEntry kMeProto[] = {
        JS_CGETSET_DEF2("data", me_get_data, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CGETSET_DEF2("origin", me_get_origin, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CGETSET_DEF2("lastEventId", me_get_last_id, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CGETSET_DEF2("source", me_get_source, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CGETSET_DEF2("ports", me_get_ports, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CFUNC_DEF("initMessageEvent", 1, me_init_msg),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "MessageEvent", JS_PROP_CONFIGURABLE),
    };
    JSValue ctor = jam_web_build_class_ctor(ctx, "MessageEvent", 1, message_event_ctor, ev_c, ev_p,
                                            kMeProto, sizeof(kMeProto) / sizeof(kMeProto[0]), NULL, 0);
    JS_FreeValue(ctx, ev_p);
    JS_FreeValue(ctx, ev_c);
    return ctor;
}

/* ---- EventTarget ---- */

int jam_web_et_register(JSContext *ctx, JSValueConst obj) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!cls || !wc) return -1;
    JSEventTarget *et = (JSEventTarget *)js_mallocz(ctx, sizeof(*et));
    if (!et) { JS_ThrowOutOfMemory(ctx); return -1; }
    JSValue box = JS_NewObjectProtoClass(ctx, JS_NULL, cls->event_target);
    if (JS_IsException(box)) {
        js_free(ctx, et);
        return -1;
    }
    JS_SetOpaque(box, et);
    JSValue args[2] = { obj, box };
    JSValue r = JS_Call(ctx, wc->wm_set, wc->et_map, 2, args);
    JS_FreeValue(ctx, box);
    if (JS_IsException(r)) return -1;
    JS_FreeValue(ctx, r);
    return 0;
}

static JSEventTarget *find_et(JSContext *ctx, JSValueConst target) {
    if (!JS_IsObject(target)) return NULL;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!cls || !wc) return NULL;
    JSValue box = JS_Call(ctx, wc->wm_get, wc->et_map, 1, &target);
    if (JS_IsException(box)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return NULL;
    }
    JSEventTarget *et = (JSEventTarget *)JS_GetOpaque(box, cls->event_target);
    JS_FreeValue(ctx, box);
    return et;
}

/* WebIDL global object implicit `this` value: null/undefined -> globalThis. */
static JSEventTarget *unwrap_et(JSContext *ctx, JSValueConst this_val, JSValue *out_target) {
    JSValue target = JS_UNDEFINED;
    if (JS_IsUndefined(this_val) || JS_IsNull(this_val)) {
        target = JS_GetGlobalObject(ctx);
    } else {
        target = JS_DupValue(ctx, this_val);
    }
    JSEventTarget *et = find_et(ctx, target);
    if (!et) {
        JS_FreeValue(ctx, target);
        JS_ThrowTypeError(ctx, "Illegal invocation");
        if (out_target) *out_target = JS_UNDEFINED;
        return NULL;
    }
    if (out_target) *out_target = target;
    else JS_FreeValue(ctx, target);
    return et;
}

static void et_compact(JSContext *ctx, JSEventTarget *et) {
    if (!et || et->dispatch_depth > 0) return;
    size_t dst = 0;
    for (size_t i = 0; i < et->len; i++) {
        if (et->listeners[i].removed) {
            JS_FreeAtom(ctx, et->listeners[i].type);
            JS_FreeValue(ctx, et->listeners[i].callback);
            JS_FreeValue(ctx, et->listeners[i].signal);
        } else {
            if (dst != i) et->listeners[dst] = et->listeners[i];
            dst++;
        }
    }
    et->len = dst;
}

static bool js_same_value_ptr(JSValueConst a, JSValueConst b) {
    if (JS_VALUE_GET_TAG(a) != JS_VALUE_GET_TAG(b)) return false;
    return JS_VALUE_GET_PTR(a) == JS_VALUE_GET_PTR(b);
}

static JSValue et_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    JSValue proto = jam_web_resolve_subclass_proto(ctx, new_target, GID_EVENT_TARGET);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    JSValue obj = JS_NewObjectProto(ctx, proto);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) return JS_EXCEPTION;
    if (jam_web_et_register(ctx, obj) != 0) {
        JS_FreeValue(ctx, obj);
        return JS_EXCEPTION;
    }
    return obj;
}

static int parse_listener_opts(
    JSContext *ctx,
    JSValueConst opts,
    bool is_add,
    uint8_t *capture,
    uint8_t *once,
    uint8_t *passive,
    JSValue *out_signal
) {
    *capture = 0u;
    if (once) *once = 0u;
    if (passive) *passive = 0u;
    if (out_signal) *out_signal = JS_UNDEFINED;
    if (JS_IsUndefined(opts) || JS_IsNull(opts)) return 0;
    if (!is_obj_or_fn(ctx, opts)) {
        int b = JS_ToBool(ctx, opts);
        if (b < 0) return -1;
        *capture = b ? 1u : 0u;
        return 0;
    }
    if (read_opt_bool(ctx, opts, "capture", capture) < 0) return -1;
    if (is_add) {
        if (read_opt_bool(ctx, opts, "once", once) < 0) return -1;
        if (read_opt_bool(ctx, opts, "passive", passive) < 0) return -1;
        JSValue sig = JS_GetPropertyStr(ctx, opts, "signal");
        if (JS_IsException(sig)) return -1;
        if (!JS_IsUndefined(sig)) {
            if (!jam_web_is_abort_signal(ctx, sig)) {
                JS_FreeValue(ctx, sig);
                JS_ThrowTypeError(ctx, "Failed to read 'signal': member signal is not of type AbortSignal.");
                return -1;
            }
            if (out_signal) *out_signal = sig;
            else JS_FreeValue(ctx, sig);
        }
    }
    return 0;
}

static JSValue et_add_listener(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    JSValue target = JS_UNDEFINED;
    JSEventTarget *et = unwrap_et(ctx, this_val, &target);
    if (!et) return JS_EXCEPTION;
    if (!jam_web_require_args(ctx, argc, 2, "EventTarget.prototype.addEventListener")) {
        JS_FreeValue(ctx, target);
        return JS_EXCEPTION;
    }
    JSValue type_v = JS_ToString(ctx, argv[0]);
    if (JS_IsException(type_v)) { JS_FreeValue(ctx, target); return JS_EXCEPTION; }
    JSAtom type_at = JS_ValueToAtom(ctx, type_v);
    JS_FreeValue(ctx, type_v);
    if (type_at == JS_ATOM_NULL) { JS_FreeValue(ctx, target); return JS_EXCEPTION; }

    uint8_t capture = 0, once = 0, passive = 0;
    JSValue signal = JS_UNDEFINED;
    if (argc >= 3 && parse_listener_opts(ctx, argv[2], true, &capture, &once, &passive, &signal) < 0) {
        JS_FreeAtom(ctx, type_at);
        JS_FreeValue(ctx, target);
        return JS_EXCEPTION;
    }
    if (JS_IsNull(argv[1]) || JS_IsUndefined(argv[1])) {
        JS_FreeValue(ctx, signal);
        JS_FreeAtom(ctx, type_at);
        JS_FreeValue(ctx, target);
        return JS_UNDEFINED;
    }
    if (!is_obj_or_fn(ctx, argv[1])) {
        JS_FreeValue(ctx, signal);
        JS_FreeAtom(ctx, type_at);
        JS_FreeValue(ctx, target);
        return JS_ThrowTypeError(ctx, "EventListener callback must be a function or object");
    }
    if (!JS_IsUndefined(signal) && jam_web_abort_signal_is_aborted(ctx, signal)) {
        JS_FreeValue(ctx, signal);
        JS_FreeAtom(ctx, type_at);
        JS_FreeValue(ctx, target);
        return JS_UNDEFINED;
    }

    for (size_t i = 0; i < et->len; i++) {
        JSEvListener *l = &et->listeners[i];
        if (!l->removed && !l->is_onhandler && l->type == type_at &&
            l->capture == capture && js_same_value_ptr(l->callback, argv[1])) {
            JS_FreeValue(ctx, signal);
            JS_FreeAtom(ctx, type_at);
            JS_FreeValue(ctx, target);
            return JS_UNDEFINED;
        }
    }
    if (et->len == et->cap) {
        size_t ncap = et->cap == 0 ? 4u : et->cap * 2u;
        JSEvListener *nl = (JSEvListener *)js_realloc(ctx, et->listeners, ncap * sizeof(JSEvListener));
        if (!nl) {
            JS_FreeValue(ctx, signal);
            JS_FreeAtom(ctx, type_at);
            JS_FreeValue(ctx, target);
            return JS_ThrowOutOfMemory(ctx);
        }
        et->listeners = nl;
        et->cap = ncap;
    }
    uint64_t lid = ++et->next_listener_id;
    JSEvListener *slot = &et->listeners[et->len++];
    slot->id = lid;
    slot->type = type_at;
    slot->callback = JS_DupValue(ctx, argv[1]);
    slot->signal = signal;
    slot->capture = capture;
    slot->once = once;
    slot->passive = passive;
    slot->removed = 0u;
    slot->is_onhandler = 0u;
    if (!JS_IsUndefined(signal)) {
        (void)jam_web_abort_signal_add_listener_step(ctx, signal, target, lid);
    }
    JS_FreeValue(ctx, target);
    return JS_UNDEFINED;
}

static JSValue et_remove_listener(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    JSEventTarget *et = unwrap_et(ctx, this_val, NULL);
    if (!et) return JS_EXCEPTION;
    if (!jam_web_require_args(ctx, argc, 2, "EventTarget.prototype.removeEventListener")) return JS_EXCEPTION;
    JSValue type_v = JS_ToString(ctx, argv[0]);
    if (JS_IsException(type_v)) return JS_EXCEPTION;
    JSAtom type_at = JS_ValueToAtom(ctx, type_v);
    JS_FreeValue(ctx, type_v);
    if (type_at == JS_ATOM_NULL) return JS_EXCEPTION;
    uint8_t capture = 0;
    if (argc >= 3 && parse_listener_opts(ctx, argv[2], false, &capture, NULL, NULL, NULL) < 0) {
        JS_FreeAtom(ctx, type_at);
        return JS_EXCEPTION;
    }
    if (!JS_IsNull(argv[1]) && !JS_IsUndefined(argv[1])) {
        for (size_t i = 0; i < et->len; i++) {
            JSEvListener *l = &et->listeners[i];
            if (!l->removed && !l->is_onhandler && l->type == type_at &&
                l->capture == capture && js_same_value_ptr(l->callback, argv[1])) {
                l->removed = 1u;
                break;
            }
        }
        et_compact(ctx, et);
    }
    JS_FreeAtom(ctx, type_at);
    return JS_UNDEFINED;
}

bool jam_web_et_remove_listener_by_id(JSContext *ctx, JSValueConst target, uint64_t listener_id) {
    JSEventTarget *et = find_et(ctx, target);
    if (!et || listener_id == 0) return false;
    bool found = false;
    for (size_t i = 0; i < et->len; i++) {
        if (!et->listeners[i].removed && et->listeners[i].id == listener_id) {
            et->listeners[i].removed = 1u;
            found = true;
            break;
        }
    }
    if (found) et_compact(ctx, et);
    return found;
}

bool jam_web_et_set_onhandler(JSContext *ctx, JSValueConst target, const char *type, JSValueConst fn) {
    JSEventTarget *et = find_et(ctx, target);
    if (!et) return false;
    JSAtom at = JS_NewAtom(ctx, type);
    if (at == JS_ATOM_NULL) return false;
    bool is_fn = is_obj_or_fn(ctx, fn);
    for (size_t i = 0; i < et->len; i++) {
        if (!et->listeners[i].removed && et->listeners[i].is_onhandler && et->listeners[i].type == at) {
            if (!is_fn) {
                et->listeners[i].removed = 1u;
                et_compact(ctx, et);
            } else {
                JS_FreeValue(ctx, et->listeners[i].callback);
                et->listeners[i].callback = JS_DupValue(ctx, fn);
            }
            JS_FreeAtom(ctx, at);
            return true;
        }
    }
    if (!is_fn) {
        JS_FreeAtom(ctx, at);
        return true;
    }
    if (et->len == et->cap) {
        size_t ncap = et->cap == 0 ? 4u : et->cap * 2u;
        JSEvListener *nl = (JSEvListener *)js_realloc(ctx, et->listeners, ncap * sizeof(JSEvListener));
        if (!nl) { JS_FreeAtom(ctx, at); return false; }
        et->listeners = nl;
        et->cap = ncap;
    }
    JSEvListener *slot = &et->listeners[et->len++];
    slot->id = ++et->next_listener_id;
    slot->type = at;
    slot->callback = JS_DupValue(ctx, fn);
    slot->signal = JS_UNDEFINED;
    slot->capture = 0u;
    slot->once = 0u;
    slot->passive = 0u;
    slot->removed = 0u;
    slot->is_onhandler = 1u;
    return true;
}

JSValue jam_web_et_get_onhandler(JSContext *ctx, JSValueConst target, const char *type) {
    JSEventTarget *et = find_et(ctx, target);
    if (!et) return JS_NULL;
    JSAtom at = JS_NewAtom(ctx, type);
    if (at == JS_ATOM_NULL) return JS_NULL;
    for (size_t i = 0; i < et->len; i++) {
        if (!et->listeners[i].removed && et->listeners[i].is_onhandler && et->listeners[i].type == at) {
            JS_FreeAtom(ctx, at);
            return JS_DupValue(ctx, et->listeners[i].callback);
        }
    }
    JS_FreeAtom(ctx, at);
    return JS_NULL;
}

JSValue jam_web_et_get_listeners(JSContext *ctx, JSValueConst target, JSValueConst type) {
    JSEventTarget *et = find_et(ctx, target);
    if (!et) return JS_UNDEFINED;
    JSAtom at = JS_ValueToAtom(ctx, type);
    if (at == JS_ATOM_NULL) return JS_EXCEPTION;
    JSValue arr = JS_NewArray(ctx);
    if (JS_IsException(arr)) {
        JS_FreeAtom(ctx, at);
        return JS_EXCEPTION;
    }
    uint32_t out_n = 0;
    for (size_t i = 0; i < et->len; i++) {
        if (!et->listeners[i].removed && et->listeners[i].type == at) {
            if (JS_DefinePropertyValueUint32(ctx, arr, out_n++, JS_DupValue(ctx, et->listeners[i].callback), JS_PROP_C_W_E) < 0) {
                JS_FreeAtom(ctx, at);
                JS_FreeValue(ctx, arr);
                return JS_EXCEPTION;
            }
        }
    }
    JS_FreeAtom(ctx, at);
    return arr;
}

static bool dispatch_event_internal(JSContext *ctx, JSValueConst target, JSEventTarget *et, JSValueConst ev_obj, JSEvent *e) {
    JSAtom type_at = JS_ValueToAtom(ctx, e->type);
    if (type_at == JS_ATOM_NULL) return true;

    e->dispatch_flag = 1u;
    e->stop_prop = 0u;
    e->stop_imm = 0u;
    e->event_phase = 2u; /* AT_TARGET */
    JS_FreeValue(ctx, e->target);
    e->target = JS_DupValue(ctx, target);
    JS_FreeValue(ctx, e->current_target);
    e->current_target = JS_DupValue(ctx, target);

    size_t snap_len = et->len;
    uint64_t *snap_ids = NULL;
    if (snap_len > 0) {
        snap_ids = (uint64_t *)malloc(snap_len * sizeof(uint64_t));
        if (snap_ids) {
            for (size_t i = 0; i < snap_len; i++) snap_ids[i] = et->listeners[i].id;
        }
    }

    et->dispatch_depth++;
    if (snap_ids) {
        for (size_t s = 0; s < snap_len; s++) {
            if (e->stop_imm) break;
            size_t found = et->len;
            for (size_t i = 0; i < et->len; i++) {
                if (!et->listeners[i].removed && et->listeners[i].id == snap_ids[s]) {
                    found = i;
                    break;
                }
            }
            if (found == et->len) continue;
            JSEvListener *l = &et->listeners[found];
            if (l->type != type_at) continue;
            JSValue cb = JS_DupValue(ctx, l->callback);
            uint8_t passive = l->passive;
            uint8_t is_onh = l->is_onhandler;
            if (l->once) l->removed = 1u;

            JSValue fn = JS_UNDEFINED;
            JSValue call_this = JS_DupValue(ctx, target);
            bool skip = false;
            if (JS_IsFunction(ctx, cb)) {
                fn = JS_DupValue(ctx, cb);
            } else {
                JSValue he = JS_GetPropertyStr(ctx, cb, "handleEvent");
                if (JS_IsException(he)) {
                    JSValue exc = JS_GetException(ctx);
                    (void)jam_web_report_error_val(ctx, exc);
                    JS_FreeValue(ctx, exc);
                    skip = true;
                } else if (JS_IsFunction(ctx, he)) {
                    fn = he;
                    JS_FreeValue(ctx, call_this);
                    call_this = JS_DupValue(ctx, cb);
                } else {
                    JS_FreeValue(ctx, he);
                    skip = true;
                }
            }
            if (!skip) {
                uint8_t prev_p = e->in_passive;
                e->in_passive = passive;
                JSValue arg = ev_obj;
                JSValue rv = JS_Call(ctx, fn, call_this, 1, &arg);
                e->in_passive = prev_p;
                if (JS_IsException(rv)) {
                    JSValue exc = JS_GetException(ctx);
                    (void)jam_web_report_error_val(ctx, exc);
                    JS_FreeValue(ctx, exc);
                } else {
                    if (is_onh && e->cancelable && !passive && JS_IsBool(rv) && !JS_ToBool(ctx, rv)) {
                        e->canceled = 1u;
                    }
                    JS_FreeValue(ctx, rv);
                }
            }
            JS_FreeValue(ctx, fn);
            JS_FreeValue(ctx, call_this);
            JS_FreeValue(ctx, cb);
        }
        free(snap_ids);
    }
    et->dispatch_depth--;
    et_compact(ctx, et);

    e->dispatch_flag = 0u;
    e->event_phase = 0u;
    e->stop_prop = 0u;
    e->stop_imm = 0u;
    e->in_passive = 0u;
    JS_FreeValue(ctx, e->current_target);
    e->current_target = JS_NULL;
    JS_FreeAtom(ctx, type_at);
    return e->canceled == 0u;
}

static JSValue et_dispatch_event(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    JSValue target = JS_UNDEFINED;
    JSEventTarget *et = unwrap_et(ctx, this_val, &target);
    if (!et) return JS_EXCEPTION;
    if (!jam_web_require_args(ctx, argc, 1, "EventTarget.prototype.dispatchEvent")) {
        JS_FreeValue(ctx, target);
        return JS_EXCEPTION;
    }
    JSEvent *e = unwrap_event(ctx, argv[0]);
    if (!e) { JS_FreeValue(ctx, target); return JS_EXCEPTION; }
    if (e->dispatch_flag || !e->initialized) {
        JS_FreeValue(ctx, target);
        return jam_web_throw_dom_exception(ctx, "The event is already being dispatched or not initialized", "InvalidStateError");
    }
    e->is_trusted = 0u;
    bool res = dispatch_event_internal(ctx, target, et, argv[0], e);
    JS_FreeValue(ctx, target);
    return JS_NewBool(ctx, res ? 1 : 0);
}

JSValue jam_web_new_trusted_event(JSContext *ctx, JSValueConst target, const char *type) {
    JSEvent *e = alloc_event_struct(ctx, EV_KIND_BASE);
    if (!e) return JS_EXCEPTION;
    JS_FreeValue(ctx, e->type);
    e->type = JS_NewString(ctx, type);
    e->target = JS_DupValue(ctx, target);
    e->current_target = JS_DupValue(ctx, target);
    e->is_trusted = 1u;
    return wrap_event_obj(ctx, JS_UNDEFINED, GID_EVENT, e);
}

int jam_web_dispatch_trusted_event(JSContext *ctx, JSValueConst target, const char *type) {
    JSEventTarget *et = find_et(ctx, target);
    if (!et) return 1;
    JSEvent *e = alloc_event_struct(ctx, EV_KIND_BASE);
    if (!e) return 0;
    JS_FreeValue(ctx, e->type);
    e->type = JS_NewString(ctx, type);
    e->is_trusted = 1u;
    JSValue ev_obj = wrap_event_obj(ctx, JS_UNDEFINED, GID_EVENT, e);
    if (JS_IsException(ev_obj)) return 0;
    bool ok = dispatch_event_internal(ctx, target, et, ev_obj, e);
    JS_FreeValue(ctx, ev_obj);
    return ok ? 1 : 0;
}

bool jam_web_has_error_listener(JSContext *ctx) {
    JSValue g = JS_GetGlobalObject(ctx);
    JSEventTarget *et = find_et(ctx, g);
    JS_FreeValue(ctx, g);
    if (!et) return false;
    JSAtom at = JS_NewAtom(ctx, "error");
    if (at == JS_ATOM_NULL) return false;
    bool found = false;
    for (size_t i = 0; i < et->len; i++) {
        if (!et->listeners[i].removed && et->listeners[i].type == at) {
            found = true;
            break;
        }
    }
    JS_FreeAtom(ctx, at);
    return found;
}

bool jam_web_report_error_val(JSContext *ctx, JSValueConst err) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || wc->in_error_report) return false;
    wc->in_error_report = 1u;
    JSValue g = JS_GetGlobalObject(ctx);
    JSEventTarget *et = find_et(ctx, g);
    bool prevented = false;
    if (et) {
        JSEvent *e = alloc_event_struct(ctx, EV_KIND_ERROR);
        if (e) {
            JS_FreeValue(ctx, e->type);
            e->type = JS_NewString(ctx, "error");
            e->cancelable = 1u;
            e->is_trusted = 1u;
            JS_FreeValue(ctx, e->error);
            e->error = JS_DupValue(ctx, err);
            JSValue ms = JS_ToString(ctx, err);
            if (!JS_IsException(ms)) {
                JS_FreeValue(ctx, e->message);
                e->message = ms;
            } else {
                JS_FreeValue(ctx, JS_GetException(ctx));
            }
            JSValue ev_obj = wrap_event_obj(ctx, JS_UNDEFINED, GID_ERROR_EVENT, e);
            if (!JS_IsException(ev_obj)) {
                prevented = !dispatch_event_internal(ctx, g, et, ev_obj, e);
                JS_FreeValue(ctx, ev_obj);
            } else if (JS_HasException(ctx)) {
                JS_FreeValue(ctx, JS_GetException(ctx));
            }
        }
    }
    JS_FreeValue(ctx, g);
    wc->in_error_report = 0u;
    return prevented;
}

JSValue jam_web_fn_report_error(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!jam_web_require_args(ctx, argc, 1, "reportError")) return JS_EXCEPTION;
    (void)jam_web_report_error_val(ctx, argv[0]);
    return JS_UNDEFINED;
}

JSValue jam_web_build_event_target(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    static const JSCFunctionListEntry kEtProto[] = {
        JS_CFUNC_DEF("addEventListener", 2, et_add_listener),
        JS_CFUNC_DEF("removeEventListener", 2, et_remove_listener),
        JS_CFUNC_DEF("dispatchEvent", 1, et_dispatch_event),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "EventTarget", JS_PROP_CONFIGURABLE),
    };
    return jam_web_build_class_ctor(ctx, "EventTarget", 0, et_ctor, JS_UNDEFINED, JS_UNDEFINED,
                                    kEtProto, sizeof(kEtProto) / sizeof(kEtProto[0]), NULL, 0);
}
