#include "web_qjs_internal.h"

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* ---- AbortController & AbortSignal (DOM Standard §3) ---- */

typedef struct AbortStep {
    JSValue target;
    uint64_t listener_id;
} AbortStep;

typedef struct AbortCbStep {
    uint64_t id;
    JSValue fn;
} AbortCbStep;

typedef struct JSAbortSignal {
    uint32_t signal_id;
    uint32_t stream_id;
    uint32_t timeout_timer_id;
    uint8_t aborted;
    uint8_t is_dependent;
    uint8_t registered_sched;
    JSValue reason;
    JSValue *sources;
    size_t source_len;
    size_t source_cap;
    JSValue *dependents;
    size_t dep_len;
    size_t dep_cap;
    AbortStep *steps;
    size_t step_len;
    size_t step_cap;
    AbortCbStep *cbs;
    size_t cb_len;
    size_t cb_cap;
    uint64_t next_cb_id;
} JSAbortSignal;

typedef struct JSAbortController {
    JSValue signal;
} JSAbortController;

static void push_abort_sched_ev(JSContext *ctx, uint32_t kind, uint32_t stream_id, uint32_t signal_id) {
    JamSchedOutbox *box = jam_qjs_get_outbox(ctx);
    if (!box || signal_id == 0) return;
    JamSchedEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = kind;
    ev.stream_id = stream_id;
    ev.op_id = signal_id;
    (void)jam_sched_outbox_push(box, &ev);
}

static void abort_sig_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JSAbortSignal *s = (JSAbortSignal *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!s) return;
    JS_MarkValue(rt, s->reason, mf);
    for (size_t i = 0; i < s->source_len; i++) JS_MarkValue(rt, s->sources[i], mf);
    for (size_t i = 0; i < s->dep_len; i++) JS_MarkValue(rt, s->dependents[i], mf);
    for (size_t i = 0; i < s->step_len; i++) JS_MarkValue(rt, s->steps[i].target, mf);
    for (size_t i = 0; i < s->cb_len; i++) JS_MarkValue(rt, s->cbs[i].fn, mf);
}

static void abort_sig_fin(JSRuntime *rt, JSValue val) {
    JSAbortSignal *s = (JSAbortSignal *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!s) return;
    JS_FreeValueRT(rt, s->reason);
    for (size_t i = 0; i < s->source_len; i++) JS_FreeValueRT(rt, s->sources[i]);
    js_free_rt(rt, s->sources);
    for (size_t i = 0; i < s->dep_len; i++) JS_FreeValueRT(rt, s->dependents[i]);
    js_free_rt(rt, s->dependents);
    for (size_t i = 0; i < s->step_len; i++) JS_FreeValueRT(rt, s->steps[i].target);
    js_free_rt(rt, s->steps);
    for (size_t i = 0; i < s->cb_len; i++) JS_FreeValueRT(rt, s->cbs[i].fn);
    js_free_rt(rt, s->cbs);
    js_free_rt(rt, s);
}

static void abort_ctrl_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JSAbortController *c = (JSAbortController *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!c) return;
    JS_MarkValue(rt, c->signal, mf);
}

static void abort_ctrl_fin(JSRuntime *rt, JSValue val) {
    JSAbortController *c = (JSAbortController *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!c) return;
    JS_FreeValueRT(rt, c->signal);
    js_free_rt(rt, c);
}

int jam_web_abort_init_runtime(JSRuntime *rt, JamWebClasses *cls) {
    static const JSClassDef kSig  = { .class_name = "AbortSignal", .finalizer = abort_sig_fin, .gc_mark = abort_sig_mark };
    static const JSClassDef kCtrl = { .class_name = "AbortController", .finalizer = abort_ctrl_fin, .gc_mark = abort_ctrl_mark };
    JS_NewClassID(rt, &cls->abort_signal);
    JS_NewClassID(rt, &cls->abort_controller);
    if (JS_NewClass(rt, cls->abort_signal, &kSig) < 0 ||
        JS_NewClass(rt, cls->abort_controller, &kCtrl) < 0) {
        return -1;
    }
    return 0;
}

static JSAbortSignal *get_sig_no_throw(JSContext *ctx, JSValueConst v) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls || !JS_IsObject(v)) return NULL;
    return (JSAbortSignal *)JS_GetOpaque(v, cls->abort_signal);
}

static JSAbortSignal *unwrap_sig(JSContext *ctx, JSValueConst this_val) {
    JSAbortSignal *s = get_sig_no_throw(ctx, this_val);
    if (!s) JS_ThrowTypeError(ctx, "Illegal invocation");
    return s;
}

static JSAbortController *unwrap_ctrl(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls) { JS_ThrowInternalError(ctx, "web context missing"); return NULL; }
    JSAbortController *c = (JSAbortController *)JS_GetOpaque2(ctx, this_val, cls->abort_controller);
    if (!c && !JS_HasException(ctx)) JS_ThrowTypeError(ctx, "Illegal invocation");
    return c;
}

bool jam_web_is_abort_signal(JSContext *ctx, JSValueConst v) {
    return get_sig_no_throw(ctx, v) != NULL;
}

bool jam_web_abort_signal_is_aborted(JSContext *ctx, JSValueConst v) {
    JSAbortSignal *s = get_sig_no_throw(ctx, v);
    return s ? (s->aborted != 0u) : false;
}

static JSValue new_abort_signal_obj(JSContext *ctx) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!cls || !wc) return JS_ThrowInternalError(ctx, "web context missing");
    JSValue proto = jam_web_get_cached_proto(ctx, GID_ABORT_SIGNAL);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    JSAbortSignal *s = (JSAbortSignal *)js_mallocz(ctx, sizeof(*s));
    if (!s) { JS_FreeValue(ctx, proto); return JS_ThrowOutOfMemory(ctx); }
    s->reason = JS_UNDEFINED;
    uint32_t sid = ++wc->next_abort_signal_id;
    if (sid == 0) sid = ++wc->next_abort_signal_id;
    s->signal_id = sid;
    s->stream_id = jam_qjs_active_stream_id(ctx);
    JSValue obj = JS_NewObjectProtoClass(ctx, proto, cls->abort_signal);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) {
        js_free(ctx, s);
        return JS_EXCEPTION;
    }
    JS_SetOpaque(obj, s);
    if (jam_web_et_register(ctx, obj) != 0) {
        JS_FreeValue(ctx, obj);
        return JS_EXCEPTION;
    }
    push_abort_sched_ev(ctx, JAM_SCHED_EV_REG_ABORT_SIGNAL, s->stream_id, s->signal_id);
    s->registered_sched = 1u;
    return obj;
}

static bool sig_push_dep(JSContext *ctx, JSAbortSignal *s, JSValueConst dep) {
    if (s->dep_len == s->dep_cap) {
        size_t ncap = s->dep_cap == 0 ? 4u : s->dep_cap * 2u;
        JSValue *nd = (JSValue *)js_realloc(ctx, s->dependents, ncap * sizeof(JSValue));
        if (!nd) return false;
        s->dependents = nd;
        s->dep_cap = ncap;
    }
    s->dependents[s->dep_len++] = JS_DupValue(ctx, dep);
    return true;
}

static bool sig_push_src(JSContext *ctx, JSAbortSignal *s, JSValueConst src) {
    if (s->source_len == s->source_cap) {
        size_t ncap = s->source_cap == 0 ? 4u : s->source_cap * 2u;
        JSValue *ns = (JSValue *)js_realloc(ctx, s->sources, ncap * sizeof(JSValue));
        if (!ns) return false;
        s->sources = ns;
        s->source_cap = ncap;
    }
    s->sources[s->source_len++] = JS_DupValue(ctx, src);
    return true;
}

bool jam_web_abort_signal_add_listener_step(JSContext *ctx, JSValueConst sig_val, JSValueConst target, uint64_t listener_id) {
    JSAbortSignal *s = get_sig_no_throw(ctx, sig_val);
    if (!s || s->aborted) return false;
    if (s->step_len == s->step_cap) {
        size_t ncap = s->step_cap == 0 ? 4u : s->step_cap * 2u;
        AbortStep *ns = (AbortStep *)js_realloc(ctx, s->steps, ncap * sizeof(AbortStep));
        if (!ns) return false;
        s->steps = ns;
        s->step_cap = ncap;
    }
    s->steps[s->step_len].target = JS_DupValue(ctx, target);
    s->steps[s->step_len].listener_id = listener_id;
    s->step_len++;
    return true;
}

static void run_abort_steps(JSContext *ctx, JSAbortSignal *s) {
    AbortStep *steps = s->steps;
    size_t len = s->step_len;
    s->steps = NULL;
    s->step_len = 0;
    s->step_cap = 0;
    for (size_t i = 0; i < len; i++) {
        (void)jam_web_et_remove_listener_by_id(ctx, steps[i].target, steps[i].listener_id);
        JS_FreeValue(ctx, steps[i].target);
    }
    js_free(ctx, steps);

    AbortCbStep *cbs = s->cbs;
    size_t clen = s->cb_len;
    s->cbs = NULL;
    s->cb_len = 0;
    s->cb_cap = 0;
    for (size_t i = 0; i < clen; i++) {
        JSValue rv = JS_Call(ctx, cbs[i].fn, JS_UNDEFINED, 0, NULL);
        if (JS_IsException(rv)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
        } else {
            JS_FreeValue(ctx, rv);
        }
        JS_FreeValue(ctx, cbs[i].fn);
    }
    js_free(ctx, cbs);
}

static void clear_sig_links(JSContext *ctx, JSAbortSignal *s) {
    for (size_t i = 0; i < s->source_len; i++) JS_FreeValue(ctx, s->sources[i]);
    js_free(ctx, s->sources);
    s->sources = NULL;
    s->source_len = 0;
    s->source_cap = 0;
}

/* DOM Standard §3.2 "signal abort": mark signal + dependents aborted first, run steps, then fire events. */
static void signal_abort(JSContext *ctx, JSValueConst sig_val, JSValueConst reason_in) {
    JSAbortSignal *s = get_sig_no_throw(ctx, sig_val);
    if (!s || s->aborted) return;

    JSValue reason = JS_UNDEFINED;
    if (JS_IsUndefined(reason_in)) {
        reason = jam_web_make_dom_exception(ctx, "signal is aborted without reason", "AbortError");
        if (JS_IsException(reason)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
            reason = JS_NewString(ctx, "AbortError");
        }
    } else {
        reason = JS_DupValue(ctx, reason_in);
    }

    s->aborted = 1u;
    JS_FreeValue(ctx, s->reason);
    s->reason = reason;
    if (s->registered_sched) {
        push_abort_sched_ev(ctx, JAM_SCHED_EV_RELEASE_ABORT_SIGNAL, s->stream_id, s->signal_id);
        s->registered_sched = 0u;
    }

    JSValue *deps = s->dependents;
    size_t dlen = s->dep_len;
    s->dependents = NULL;
    s->dep_len = 0;
    s->dep_cap = 0;

    /* First mark all newly-aborted dependent signals before firing any events. */
    uint8_t *newly_aborted = dlen > 0 ? (uint8_t *)calloc(dlen, sizeof(uint8_t)) : NULL;
    for (size_t i = 0; i < dlen; i++) {
        JSAbortSignal *ds = get_sig_no_throw(ctx, deps[i]);
        if (ds && !ds->aborted) {
            ds->aborted = 1u;
            if (newly_aborted) newly_aborted[i] = 1u;
            JS_FreeValue(ctx, ds->reason);
            ds->reason = JS_DupValue(ctx, s->reason);
            if (ds->registered_sched) {
                push_abort_sched_ev(ctx, JAM_SCHED_EV_RELEASE_ABORT_SIGNAL, ds->stream_id, ds->signal_id);
                ds->registered_sched = 0u;
            }
            clear_sig_links(ctx, ds);
        }
    }

    run_abort_steps(ctx, s);
    (void)jam_web_dispatch_trusted_event(ctx, sig_val, "abort");

    for (size_t i = 0; i < dlen; i++) {
        if (!newly_aborted || newly_aborted[i]) {
            JSAbortSignal *ds = get_sig_no_throw(ctx, deps[i]);
            if (ds) {
                run_abort_steps(ctx, ds);
                (void)jam_web_dispatch_trusted_event(ctx, deps[i], "abort");
            }
        }
        JS_FreeValue(ctx, deps[i]);
    }
    free(newly_aborted);
    js_free(ctx, deps);
}

void jam_web_abort_signal_timeout_fire(JSContext *ctx, JSValueConst sig_val) {
    JSAbortSignal *s = get_sig_no_throw(ctx, sig_val);
    if (!s || s->aborted) return;
    s->timeout_timer_id = 0u;
    JSValue exc = jam_web_make_dom_exception(ctx, "signal timed out", "TimeoutError");
    if (JS_IsException(exc)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return;
    }
    signal_abort(ctx, sig_val, exc);
    JS_FreeValue(ctx, exc);
}

JSValue jam_web_abort_signal_new_internal(JSContext *ctx) {
    return new_abort_signal_obj(ctx);
}

void jam_web_abort_signal_abort_internal(JSContext *ctx, JSValueConst sig, JSValueConst reason) {
    signal_abort(ctx, sig, reason);
}

JSValue jam_web_abort_signal_reason(JSContext *ctx, JSValueConst sig) {
    JSAbortSignal *s = get_sig_no_throw(ctx, sig);
    return s ? JS_DupValue(ctx, s->reason) : JS_UNDEFINED;
}

uint64_t jam_web_abort_signal_add_cb(JSContext *ctx, JSValueConst sig, JSValueConst fn) {
    JSAbortSignal *s = get_sig_no_throw(ctx, sig);
    if (!s || s->aborted || !JS_IsFunction(ctx, fn)) return 0u;
    if (s->cb_len == s->cb_cap) {
        size_t ncap = s->cb_cap == 0u ? 4u : s->cb_cap * 2u;
        AbortCbStep *nc = (AbortCbStep *)js_realloc(ctx, s->cbs, ncap * sizeof(AbortCbStep));
        if (!nc) return 0u;
        s->cbs = nc;
        s->cb_cap = ncap;
    }
    uint64_t id = ++s->next_cb_id;
    if (id == 0u) id = ++s->next_cb_id;
    s->cbs[s->cb_len].id = id;
    s->cbs[s->cb_len].fn = JS_DupValue(ctx, fn);
    s->cb_len++;
    return id;
}

void jam_web_abort_signal_remove_cb(JSContext *ctx, JSValueConst sig, uint64_t id) {
    JSAbortSignal *s = get_sig_no_throw(ctx, sig);
    if (!s || id == 0u) return;
    for (size_t i = 0; i < s->cb_len; i++) {
        if (s->cbs[i].id == id) {
            JS_FreeValue(ctx, s->cbs[i].fn);
            for (size_t j = i + 1; j < s->cb_len; j++) {
                s->cbs[j - 1] = s->cbs[j];
            }
            s->cb_len--;
            return;
        }
    }
}

/* ---- AbortSignal methods & statics ---- */

static JSValue sig_ctor_illegal(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    (void)new_target; (void)argc; (void)argv;
    return JS_ThrowTypeError(ctx, "Illegal constructor");
}

static JSValue sig_get_aborted(JSContext *ctx, JSValueConst this_val) {
    JSAbortSignal *s = unwrap_sig(ctx, this_val);
    return s ? JS_NewBool(ctx, s->aborted != 0u) : JS_EXCEPTION;
}

static JSValue sig_get_reason(JSContext *ctx, JSValueConst this_val) {
    JSAbortSignal *s = unwrap_sig(ctx, this_val);
    return s ? JS_DupValue(ctx, s->reason) : JS_EXCEPTION;
}

static JSValue sig_get_onabort(JSContext *ctx, JSValueConst this_val) {
    if (!unwrap_sig(ctx, this_val)) return JS_EXCEPTION;
    return jam_web_et_get_onhandler(ctx, this_val, "abort");
}

static JSValue sig_set_onabort(JSContext *ctx, JSValueConst this_val, JSValueConst val) {
    if (!unwrap_sig(ctx, this_val)) return JS_EXCEPTION;
    (void)jam_web_et_set_onhandler(ctx, this_val, "abort", val);
    return JS_UNDEFINED;
}

static JSValue sig_throw_if_aborted(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    JSAbortSignal *s = unwrap_sig(ctx, this_val);
    if (!s) return JS_EXCEPTION;
    if (s->aborted) return JS_Throw(ctx, JS_DupValue(ctx, s->reason));
    return JS_UNDEFINED;
}

static JSValue sig_static_abort(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JSValue sig = new_abort_signal_obj(ctx);
    if (JS_IsException(sig)) return JS_EXCEPTION;
    JSValue reason = argc >= 1 ? argv[0] : JS_UNDEFINED;
    signal_abort(ctx, sig, reason);
    return sig;
}

static JSValue sig_static_timeout(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!jam_web_require_args(ctx, argc, 1, "AbortSignal.timeout")) return JS_EXCEPTION;
    /* WebIDL [EnforceRange] unsigned long long. */
    double ms = 0.0;
    if (JS_ToFloat64(ctx, &ms, argv[0]) != 0) return JS_EXCEPTION;
    if (!isfinite(ms) || ms < 0.0 || ms > 9007199254740991.0) {
        return JS_ThrowTypeError(ctx, "AbortSignal.timeout: milliseconds out of range");
    }
    uint64_t ms_u = (uint64_t)trunc(ms);
    uint32_t delay_ms = ms_u > 2147483647ull ? 2147483647u : (uint32_t)ms_u;

    JSValue sig = new_abort_signal_obj(ctx);
    if (JS_IsException(sig)) return JS_EXCEPTION;
    uint32_t tid = 0;
    if (jam_qjs_arm_timer(ctx, sig, 0, 0, 1, delay_ms, 0, NULL, &tid) != 0) {
        JS_FreeValue(ctx, sig);
        return JS_EXCEPTION;
    }
    JSAbortSignal *s = get_sig_no_throw(ctx, sig);
    if (s) s->timeout_timer_id = tid;
    return sig;
}

static bool has_source_ptr(const JSAbortSignal *s, JSValueConst candidate) {
    for (size_t i = 0; i < s->source_len; i++) {
        if (JS_VALUE_GET_PTR(s->sources[i]) == JS_VALUE_GET_PTR(candidate)) return true;
    }
    return false;
}

static JSValue sig_static_any(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!jam_web_require_args(ctx, argc, 1, "AbortSignal.any")) return JS_EXCEPTION;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) return JS_ThrowInternalError(ctx, "web context missing");
    if (!is_obj_or_fn(ctx, argv[0])) {
        return JS_ThrowTypeError(ctx, "AbortSignal.any: argument must be iterable");
    }
    JSAtom iter_at = JS_ValueToAtom(ctx, wc->sym_iter);
    if (iter_at == JS_ATOM_NULL) return JS_EXCEPTION;
    JSValue iter_fn = JS_GetProperty(ctx, argv[0], iter_at);
    JS_FreeAtom(ctx, iter_at);
    if (JS_IsException(iter_fn)) return JS_EXCEPTION;
    if (!JS_IsFunction(ctx, iter_fn)) {
        JS_FreeValue(ctx, iter_fn);
        return JS_ThrowTypeError(ctx, "AbortSignal.any: argument must be iterable");
    }
    JSValue it = JS_Call(ctx, iter_fn, argv[0], 0, NULL);
    JS_FreeValue(ctx, iter_fn);
    if (JS_IsException(it)) return JS_EXCEPTION;
    JSValue next_fn = JS_GetPropertyStr(ctx, it, "next");
    if (JS_IsException(next_fn)) { JS_FreeValue(ctx, it); return JS_EXCEPTION; }

    JSValue *inputs = NULL;
    size_t in_len = 0, in_cap = 0;
    bool ok = true;
    while (true) {
        JSValue step = JS_Call(ctx, next_fn, it, 0, NULL);
        if (JS_IsException(step)) { ok = false; break; }
        JSValue dv = JS_GetPropertyStr(ctx, step, "done");
        int done = JS_IsException(dv) ? -1 : JS_ToBool(ctx, dv);
        JS_FreeValue(ctx, dv);
        if (done < 0) { JS_FreeValue(ctx, step); ok = false; break; }
        if (done) { JS_FreeValue(ctx, step); break; }
        JSValue item = JS_GetPropertyStr(ctx, step, "value");
        JS_FreeValue(ctx, step);
        if (JS_IsException(item)) { ok = false; break; }
        if (!jam_web_is_abort_signal(ctx, item)) {
            JS_FreeValue(ctx, item);
            JS_ThrowTypeError(ctx, "AbortSignal.any: sequence elements must be AbortSignal");
            ok = false;
            break;
        }
        if (in_len == in_cap) {
            size_t ncap = in_cap == 0 ? 4u : in_cap * 2u;
            JSValue *ni = (JSValue *)realloc(inputs, ncap * sizeof(JSValue));
            if (!ni) { JS_FreeValue(ctx, item); JS_ThrowOutOfMemory(ctx); ok = false; break; }
            inputs = ni;
            in_cap = ncap;
        }
        inputs[in_len++] = item;
    }
    JS_FreeValue(ctx, next_fn);
    JS_FreeValue(ctx, it);

    if (!ok) {
        for (size_t i = 0; i < in_len; i++) JS_FreeValue(ctx, inputs[i]);
        free(inputs);
        return JS_EXCEPTION;
    }

    JSValue res = new_abort_signal_obj(ctx);
    if (JS_IsException(res)) {
        for (size_t i = 0; i < in_len; i++) JS_FreeValue(ctx, inputs[i]);
        free(inputs);
        return JS_EXCEPTION;
    }
    JSAbortSignal *rs = get_sig_no_throw(ctx, res);
    if (!rs) {
        for (size_t i = 0; i < in_len; i++) JS_FreeValue(ctx, inputs[i]);
        free(inputs);
        return res;
    }

    for (size_t i = 0; i < in_len; i++) {
        JSAbortSignal *is = get_sig_no_throw(ctx, inputs[i]);
        if (is && is->aborted) {
            rs->aborted = 1u;
            JS_FreeValue(ctx, rs->reason);
            rs->reason = JS_DupValue(ctx, is->reason);
            if (rs->registered_sched) {
                push_abort_sched_ev(ctx, JAM_SCHED_EV_RELEASE_ABORT_SIGNAL, rs->stream_id, rs->signal_id);
                rs->registered_sched = 0u;
            }
            for (size_t j = 0; j < in_len; j++) JS_FreeValue(ctx, inputs[j]);
            free(inputs);
            return res;
        }
    }

    rs->is_dependent = 1u;
    for (size_t i = 0; i < in_len; i++) {
        JSAbortSignal *is = get_sig_no_throw(ctx, inputs[i]);
        if (!is) continue;
        if (!is->is_dependent) {
            if (!has_source_ptr(rs, inputs[i])) {
                (void)sig_push_src(ctx, rs, inputs[i]);
                (void)sig_push_dep(ctx, is, res);
            }
        } else {
            for (size_t j = 0; j < is->source_len; j++) {
                JSValueConst src_v = is->sources[j];
                if (!has_source_ptr(rs, src_v)) {
                    JSAbortSignal *src_s = get_sig_no_throw(ctx, src_v);
                    if (src_s && !src_s->aborted) {
                        (void)sig_push_src(ctx, rs, src_v);
                        (void)sig_push_dep(ctx, src_s, res);
                    }
                }
            }
        }
    }
    for (size_t i = 0; i < in_len; i++) JS_FreeValue(ctx, inputs[i]);
    free(inputs);
    return res;
}

/* ---- AbortController ---- */

static JSValue ctrl_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls) return JS_ThrowInternalError(ctx, "web context missing");
    JSValue sig = new_abort_signal_obj(ctx);
    if (JS_IsException(sig)) return JS_EXCEPTION;
    JSAbortController *c = (JSAbortController *)js_mallocz(ctx, sizeof(*c));
    if (!c) { JS_FreeValue(ctx, sig); return JS_ThrowOutOfMemory(ctx); }
    c->signal = sig;
    JSValue proto = jam_web_resolve_subclass_proto(ctx, new_target, GID_ABORT_CONTROLLER);
    if (JS_IsException(proto)) {
        JS_FreeValue(ctx, c->signal);
        js_free(ctx, c);
        return JS_EXCEPTION;
    }
    JSValue obj = JS_NewObjectProtoClass(ctx, proto, cls->abort_controller);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) {
        JS_FreeValue(ctx, c->signal);
        js_free(ctx, c);
        return JS_EXCEPTION;
    }
    JS_SetOpaque(obj, c);
    return obj;
}

static JSValue ctrl_get_signal(JSContext *ctx, JSValueConst this_val) {
    JSAbortController *c = unwrap_ctrl(ctx, this_val);
    return c ? JS_DupValue(ctx, c->signal) : JS_EXCEPTION;
}

static JSValue ctrl_abort(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    JSAbortController *c = unwrap_ctrl(ctx, this_val);
    if (!c) return JS_EXCEPTION;
    signal_abort(ctx, c->signal, argc >= 1 ? argv[0] : JS_UNDEFINED);
    return JS_UNDEFINED;
}

JSValue jam_web_build_abort_signal(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    JSValue et_c = jam_web_get_cached_global(ctx, GID_EVENT_TARGET);
    if (JS_IsException(et_c)) return JS_EXCEPTION;
    JSValue et_p = JS_GetPropertyStr(ctx, et_c, "prototype");
    static const JSCFunctionListEntry kSigProto[] = {
        JS_CGETSET_DEF2("aborted", sig_get_aborted, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CGETSET_DEF2("reason", sig_get_reason, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CGETSET_DEF2("onabort", sig_get_onabort, sig_set_onabort, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CFUNC_DEF("throwIfAborted", 0, sig_throw_if_aborted),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "AbortSignal", JS_PROP_CONFIGURABLE),
    };
    static const JSCFunctionListEntry kSigCtor[] = {
        JS_CFUNC_DEF("abort", 0, sig_static_abort),
        JS_CFUNC_DEF("timeout", 1, sig_static_timeout),
        JS_CFUNC_DEF("any", 1, sig_static_any),
    };
    JSValue ctor = jam_web_build_class_ctor(
        ctx, "AbortSignal", 0, sig_ctor_illegal, et_c, et_p,
        kSigProto, sizeof(kSigProto) / sizeof(kSigProto[0]),
        kSigCtor, sizeof(kSigCtor) / sizeof(kSigCtor[0]));
    JS_FreeValue(ctx, et_p);
    JS_FreeValue(ctx, et_c);
    return ctor;
}

JSValue jam_web_build_abort_controller(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    static const JSCFunctionListEntry kCtrlProto[] = {
        JS_CGETSET_DEF2("signal", ctrl_get_signal, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
        JS_CFUNC_DEF("abort", 0, ctrl_abort),
        JS_PROP_STRING_DEF("[Symbol.toStringTag]", "AbortController", JS_PROP_CONFIGURABLE),
    };
    return jam_web_build_class_ctor(
        ctx, "AbortController", 0, ctrl_ctor, JS_UNDEFINED, JS_UNDEFINED,
        kCtrlProto, sizeof(kCtrlProto) / sizeof(kCtrlProto[0]), NULL, 0);
}
