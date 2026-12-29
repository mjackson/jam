#include "node_qjs_internal.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct EeEntry {
    uint64_t id;
    JSValue key;     /* string or symbol */
    JSValue fn;      /* original listener */
    JSValue wrapper; /* once wrapper (JS_UNDEFINED if not once) */
    uint8_t once;
} EeEntry;

typedef struct JSEventEmitter {
    EeEntry *entries;
    size_t len;
    size_t cap;
    uint64_t next_entry_id;
    uint32_t max_listeners;
    uint8_t has_custom_max;
} JSEventEmitter;

static void ee_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf) {
    JSEventEmitter *ee = (JSEventEmitter *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!ee) return;
    for (size_t i = 0; i < ee->len; i++) {
        JS_MarkValue(rt, ee->entries[i].key, mf);
        JS_MarkValue(rt, ee->entries[i].fn, mf);
        JS_MarkValue(rt, ee->entries[i].wrapper, mf);
    }
}

static void ee_fin(JSRuntime *rt, JSValue val) {
    JSEventEmitter *ee = (JSEventEmitter *)JS_GetOpaque(val, JS_GetClassID(val));
    if (!ee) return;
    for (size_t i = 0; i < ee->len; i++) {
        JS_FreeValueRT(rt, ee->entries[i].key);
        JS_FreeValueRT(rt, ee->entries[i].fn);
        JS_FreeValueRT(rt, ee->entries[i].wrapper);
    }
    js_free_rt(rt, ee->entries);
    js_free_rt(rt, ee);
}

int jam_node_events_init_runtime(JSRuntime *rt, JamWebClasses *cls) {
    static const JSClassDef kEe = {
        .class_name = "JamEventEmitter",
        .finalizer = ee_fin,
        .gc_mark = ee_mark,
    };
    JS_NewClassID(rt, &cls->event_emitter);
    if (JS_NewClass(rt, cls->event_emitter, &kEe) < 0) {
        return -1;
    }
    return 0;
}

/* ============================================================================
 * node:events
 * ============================================================================ */

static JSEventEmitter *ee_get_existing(JSContext *ctx, JSValueConst target) {
    if (!is_obj_or_fn(ctx, target)) return NULL;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!cls || !wc || JS_IsUndefined(wc->ee_map)) return NULL;
    JSValue box = JS_Call(ctx, wc->wm_get, wc->ee_map, 1, &target);
    if (JS_IsException(box)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return NULL;
    }
    JSEventEmitter *ee = (JSEventEmitter *)JS_GetOpaque(box, cls->event_emitter);
    JS_FreeValue(ctx, box);
    return ee;
}

static JSValue ee_ensure_events_obj(JSContext *ctx, JSValueConst target) {
    JSValue ev = JS_GetPropertyStr(ctx, target, "_events");
    if (JS_IsException(ev)) {
        jam_node_clear_pending_exception(ctx);
        ev = JS_UNDEFINED;
    }
    if (!JS_IsObject(ev)) {
        JS_FreeValue(ctx, ev);
        ev = JS_NewObjectProto(ctx, JS_NULL);
        if (JS_IsException(ev)) return JS_EXCEPTION;
        if (JS_DefinePropertyValueStr(ctx, target, "_events", JS_DupValue(ctx, ev), JS_PROP_C_W_E) < 0) {
            JS_FreeValue(ctx, ev);
            return JS_EXCEPTION;
        }
    }
    return ev;
}

static bool ee_keys_equal(JSContext *ctx, JSValueConst a, JSValueConst b);
static size_t ee_count_for_key(JSContext *ctx, const JSEventEmitter *ee, JSValueConst key);

static void ee_sync_events_prop(JSContext *ctx, JSValueConst target, const JSEventEmitter *ee, JSValueConst key) {
    if (!ee || !is_obj_or_fn(ctx, target)) return;
    JSValue ev_obj = ee_ensure_events_obj(ctx, target);
    if (JS_IsException(ev_obj)) {
        jam_node_clear_pending_exception(ctx);
        return;
    }
    JSAtom key_at = JS_ValueToAtom(ctx, key);
    if (key_at == JS_ATOM_NULL) {
        jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, ev_obj);
        return;
    }
    size_t count = ee_count_for_key(ctx, ee, key);
    if (count == 0) {
        if (JS_DeleteProperty(ctx, ev_obj, key_at, 0) < 0) {
            jam_node_clear_pending_exception(ctx);
        }
        JS_FreeAtom(ctx, key_at);
        JS_FreeValue(ctx, ev_obj);
        return;
    }
    if (count == 1) {
        for (size_t i = 0; i < ee->len; i++) {
            if (ee_keys_equal(ctx, ee->entries[i].key, key)) {
                if (JS_DefinePropertyValue(ctx, ev_obj, key_at, JS_DupValue(ctx, ee->entries[i].fn), JS_PROP_C_W_E) < 0) {
                    jam_node_clear_pending_exception(ctx);
                }
                break;
            }
        }
        JS_FreeAtom(ctx, key_at);
        JS_FreeValue(ctx, ev_obj);
        return;
    }
    /* count >= 2: reuse existing Array if present to preserve any `.warned` flag. */
    JSValue arr = JS_UNDEFINED;
    bool reused = false;
    JSPropertyDescriptor desc;
    int has = JS_GetOwnProperty(ctx, &desc, ev_obj, key_at);
    if (has > 0) {
        if (JS_IsArray(desc.value)) {
            arr = desc.value;
            reused = true;
        } else {
            JS_FreeValue(ctx, desc.value);
        }
        JS_FreeValue(ctx, desc.getter);
        JS_FreeValue(ctx, desc.setter);
    } else if (has < 0) {
        jam_node_clear_pending_exception(ctx);
    }
    if (!reused) {
        arr = JS_NewArray(ctx);
        if (JS_IsException(arr)) {
            jam_node_clear_pending_exception(ctx);
            JS_FreeAtom(ctx, key_at);
            JS_FreeValue(ctx, ev_obj);
            return;
        }
    }
    uint32_t out_idx = 0;
    for (size_t i = 0; i < ee->len; i++) {
        if (ee_keys_equal(ctx, ee->entries[i].key, key)) {
            if (JS_DefinePropertyValueUint32(ctx, arr, out_idx++, JS_DupValue(ctx, ee->entries[i].fn), JS_PROP_C_W_E) < 0) {
                jam_node_clear_pending_exception(ctx);
            }
        }
    }
    if (reused) {
        if (JS_SetPropertyStr(ctx, arr, "length", JS_NewUint32(ctx, out_idx)) < 0) {
            jam_node_clear_pending_exception(ctx);
        }
        JS_FreeValue(ctx, arr);
    } else {
        if (JS_DefinePropertyValue(ctx, ev_obj, key_at, arr, JS_PROP_C_W_E) < 0) {
            jam_node_clear_pending_exception(ctx);
        }
    }
    JS_FreeAtom(ctx, key_at);
    JS_FreeValue(ctx, ev_obj);
}

static void ee_check_listener_leak(JSContext *ctx, JSValueConst target, const JSEventEmitter *ee, JSValueConst key, JSValueConst raw_type) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    uint32_t max = ee->has_custom_max ? ee->max_listeners : (wc ? wc->ee_default_max_listeners : 10u);
    if (max == 0) return;
    size_t count = ee_count_for_key(ctx, ee, key);
    if (count <= (size_t)max) return;

    JSValue ev_obj = JS_GetPropertyStr(ctx, target, "_events");
    if (JS_IsException(ev_obj) || !JS_IsObject(ev_obj)) {
        jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, ev_obj);
        return;
    }
    JSAtom key_at = JS_ValueToAtom(ctx, key);
    if (key_at == JS_ATOM_NULL) {
        jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, ev_obj);
        return;
    }
    JSValue slot = JS_GetProperty(ctx, ev_obj, key_at);
    JS_FreeAtom(ctx, key_at);
    JS_FreeValue(ctx, ev_obj);
    if (JS_IsException(slot) || !is_obj_or_fn(ctx, slot)) {
        jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, slot);
        return;
    }
    JSAtom w_at = JS_NewAtom(ctx, "warned");
    if (w_at != JS_ATOM_NULL) {
        JSPropertyDescriptor desc;
        int has = JS_GetOwnProperty(ctx, &desc, slot, w_at);
        if (has > 0) {
            JS_FreeValue(ctx, desc.value);
            JS_FreeValue(ctx, desc.getter);
            JS_FreeValue(ctx, desc.setter);
        } else if (has == 0) {
            if (JS_DefinePropertyValue(ctx, slot, w_at, JS_NewBool(ctx, 1), JS_PROP_C_W_E) < 0) {
                jam_node_clear_pending_exception(ctx);
            }
            w_at = JS_ATOM_NULL;
            /* Emit MaxListenersExceededWarning via process.emitWarning on nextTick. */
            char kbuf[128] = "event";
            if (JS_IsSymbol(key)) {
                JSValue sv = jam_node_sym_to_desc_string(ctx, key);
                const char *ks = JS_ToCString(ctx, sv);
                if (ks) { (void)snprintf(kbuf, sizeof(kbuf), "%.120s", ks); JS_FreeCString(ctx, ks); }
                else jam_node_clear_pending_exception(ctx);
                JS_FreeValue(ctx, sv);
            } else {
                JSValue sv = JS_ToString(ctx, key);
                if (!JS_IsException(sv)) {
                    const char *ks = JS_ToCString(ctx, sv);
                    if (ks) { (void)snprintf(kbuf, sizeof(kbuf), "%.120s", ks); JS_FreeCString(ctx, ks); }
                    else jam_node_clear_pending_exception(ctx);
                    JS_FreeValue(ctx, sv);
                } else jam_node_clear_pending_exception(ctx);
            }
            char cbuf[96] = "Object";
            JSValue ctor = JS_GetPropertyStr(ctx, target, "constructor");
            if (!JS_IsException(ctor) && is_obj_or_fn(ctx, ctor)) {
                JSValue nm = JS_GetPropertyStr(ctx, ctor, "name");
                if (!JS_IsException(nm) && JS_IsString(nm)) {
                    const char *ns = JS_ToCString(ctx, nm);
                    if (ns && ns[0] != '\0') (void)snprintf(cbuf, sizeof(cbuf), "%.90s", ns);
                    if (ns) JS_FreeCString(ctx, ns);
                    else jam_node_clear_pending_exception(ctx);
                } else jam_node_clear_pending_exception(ctx);
                JS_FreeValue(ctx, nm);
            } else jam_node_clear_pending_exception(ctx);
            JS_FreeValue(ctx, ctor);

            char wmsg[384];
            (void)snprintf(
                wmsg, sizeof(wmsg),
                "Possible EventEmitter memory leak detected. %zu %s listeners added to [%s]. "
                "MaxListeners is %u. Use emitter.setMaxListeners() to increase limit",
                count, kbuf, cbuf, (unsigned int)max
            );
            JSValue werr = jam_node_make_err(ctx, JAM_NODE_ERR_ERROR, NULL, wmsg);
            if (!JS_IsException(werr)) {
                (void)JS_DefinePropertyValueStr(ctx, werr, "name", JS_NewString(ctx, "MaxListenersExceededWarning"), JS_PROP_C_W_E);
                (void)JS_DefinePropertyValueStr(ctx, werr, "emitter", JS_DupValue(ctx, target), JS_PROP_C_W_E);
                (void)JS_DefinePropertyValueStr(ctx, werr, "type", JS_DupValue(ctx, raw_type), JS_PROP_C_W_E);
                (void)JS_DefinePropertyValueStr(ctx, werr, "count", JS_NewUint32(ctx, (uint32_t)count), JS_PROP_C_W_E);
                jam_node_process_emit_warning(ctx, werr);
                JS_FreeValue(ctx, werr);
            } else {
                jam_node_clear_pending_exception(ctx);
            }
        } else {
            jam_node_clear_pending_exception(ctx);
        }
        if (w_at != JS_ATOM_NULL) JS_FreeAtom(ctx, w_at);
    }
    JS_FreeValue(ctx, slot);
}

static JSEventEmitter *ee_ensure(JSContext *ctx, JSValueConst target) {
    if (!is_obj_or_fn(ctx, target)) {
        JS_ThrowTypeError(ctx, "EventEmitter receiver must be an object");
        return NULL;
    }
    JSEventEmitter *existing = ee_get_existing(ctx, target);
    if (existing) return existing;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!cls || !wc || JS_IsUndefined(wc->ee_map)) {
        JS_ThrowInternalError(ctx, "web context missing");
        return NULL;
    }
    JSValue ev_obj = ee_ensure_events_obj(ctx, target);
    if (JS_IsException(ev_obj)) return NULL;
    JS_FreeValue(ctx, ev_obj);
    JSEventEmitter *ee = (JSEventEmitter *)js_mallocz(ctx, sizeof(*ee));
    if (!ee) { JS_ThrowOutOfMemory(ctx); return NULL; }
    JSValue box = JS_NewObjectProtoClass(ctx, JS_NULL, cls->event_emitter);
    if (JS_IsException(box)) { js_free(ctx, ee); return NULL; }
    JS_SetOpaque(box, ee);
    JSValue args[2] = { target, box };
    JSValue r = JS_Call(ctx, wc->wm_set, wc->ee_map, 2, args);
    JS_FreeValue(ctx, box);
    if (JS_IsException(r)) return NULL;
    JS_FreeValue(ctx, r);
    return ee;
}

static bool ee_keys_equal(JSContext *ctx, JSValueConst a, JSValueConst b) {
    return JS_IsSameValue(ctx, a, b) == 1;
}

static bool ee_key_is_cstr(JSContext *ctx, JSValueConst key, const char *s) {
    if (!JS_IsString(key)) return false;
    size_t kl = 0;
    const char *ks = JS_ToCStringLen(ctx, &kl, key);
    if (!ks) {
        if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
        return false;
    }
    size_t sl = strlen(s);
    bool eq = (kl == sl && memcmp(ks, s, sl) == 0);
    JS_FreeCString(ctx, ks);
    return eq;
}

static JSValue ee_normalize_key(JSContext *ctx, JSValueConst raw) {
    if (JS_IsSymbol(raw) || JS_IsString(raw)) {
        return JS_DupValue(ctx, raw);
    }
    return JS_ToString(ctx, raw);
}

static bool ee_fns_equal(JSValueConst a, JSValueConst b) {
    if (JS_VALUE_GET_TAG(a) != JS_VALUE_GET_TAG(b)) return false;
    return JS_VALUE_GET_PTR(a) == JS_VALUE_GET_PTR(b);
}

static size_t ee_count_for_key(JSContext *ctx, const JSEventEmitter *ee, JSValueConst key) {
    if (!ee) return 0;
    size_t n = 0;
    for (size_t i = 0; i < ee->len; i++) {
        if (ee_keys_equal(ctx, ee->entries[i].key, key)) n++;
    }
    return n;
}

static bool ee_emit_internal(JSContext *ctx, JSValueConst this_val, JSValueConst key, int argc, JSValueConst *argv) {
    JSEventEmitter *ee = ee_get_existing(ctx, this_val);
    bool is_error = ee_key_is_cstr(ctx, key, "error");
    JamWebCtx *wc = jam_web_get_ctx(ctx);

    if (is_error && ee && wc && !JS_IsUndefined(wc->sym_error_monitor)) {
        (void)ee_emit_internal(ctx, this_val, wc->sym_error_monitor, argc, argv);
        if (JS_HasException(ctx)) return true;
        ee = ee_get_existing(ctx, this_val);
    }

    if (!ee || ee_count_for_key(ctx, ee, key) == 0) {
        if (is_error) {
            if (argc > 0 && !JS_IsUndefined(argv[0]) && !JS_IsNull(argv[0])) {
                if (JS_IsError(argv[0])) {
                    (void)JS_Throw(ctx, JS_DupValue(ctx, argv[0]));
                } else {
                    JSValue msg = JS_UNDEFINED;
                    if (JS_IsSymbol(argv[0])) {
                        msg = jam_node_sym_to_desc_string(ctx, argv[0]);
                    } else {
                        msg = jam_node_inspect_val(ctx, argv[0]);
                        if (JS_IsException(msg)) {
                            jam_node_clear_pending_exception(ctx);
                            msg = JS_NewString(ctx, "[object Object]");
                        }
                    }
                    char buf[1088];
                    if (!JS_IsException(msg)) {
                        size_t ml = 0;
                        const char *cs = JS_ToCStringLen(ctx, &ml, msg);
                        if (cs) {
                            (void)snprintf(buf, sizeof(buf), "Unhandled error. (%.*s)", (int)(ml < 1024u ? ml : 1024u), cs);
                            JS_FreeCString(ctx, cs);
                        } else {
                            jam_node_clear_pending_exception(ctx);
                            (void)snprintf(buf, sizeof(buf), "Unhandled error.");
                        }
                        JS_FreeValue(ctx, msg);
                    } else {
                        jam_node_clear_pending_exception(ctx);
                        (void)snprintf(buf, sizeof(buf), "Unhandled error.");
                    }
                    JSValue err = jam_node_make_err(ctx, JAM_NODE_ERR_ERROR, "ERR_UNHANDLED_ERROR", buf);
                    if (!JS_IsException(err)) {
                        (void)JS_DefinePropertyValueStr(ctx, err, "context", JS_DupValue(ctx, argv[0]), JS_PROP_C_W_E);
                        (void)JS_Throw(ctx, err);
                    }
                }
            } else {
                JSValue err = jam_node_make_err(ctx, JAM_NODE_ERR_ERROR, "ERR_UNHANDLED_ERROR", "Unhandled error.");
                if (!JS_IsException(err)) {
                    (void)JS_DefinePropertyValueStr(ctx, err, "context", argc > 0 ? JS_DupValue(ctx, argv[0]) : JS_UNDEFINED, JS_PROP_C_W_E);
                    (void)JS_Throw(ctx, err);
                }
            }
            return true;
        }
        return false;
    }

    /* Snapshot matching callbacks before invoking JS (safe against re-entrant mutation). */
    size_t cap = ee_count_for_key(ctx, ee, key);
    JSValue *snap = (JSValue *)malloc(cap * sizeof(JSValue));
    if (!snap) { JS_ThrowOutOfMemory(ctx); return true; }
    size_t n = 0;
    for (size_t i = 0; i < ee->len && n < cap; i++) {
        if (ee_keys_equal(ctx, ee->entries[i].key, key)) {
            snap[n++] = JS_DupValue(ctx, ee->entries[i].fn);
        }
    }
    /* Remove `once` listeners BEFORE calling any listener. */
    JSValue *removed_fns = NULL;
    size_t nremoved = 0;
    bool has_rl = false;
    JSValue rl_key = JS_NewString(ctx, "removeListener");
    if (JS_IsException(rl_key)) {
        for (size_t j = 0; j < n; j++) JS_FreeValue(ctx, snap[j]);
        free(snap);
        return true;
    }
    has_rl = ee_count_for_key(ctx, ee, rl_key) > 0;
    if (has_rl && n > 0) {
        removed_fns = (JSValue *)malloc(n * sizeof(JSValue));
    }
    size_t dst = 0;
    for (size_t i = 0; i < ee->len; i++) {
        if (ee->entries[i].once && ee_keys_equal(ctx, ee->entries[i].key, key)) {
            if (removed_fns && nremoved < n) {
                removed_fns[nremoved++] = JS_DupValue(ctx, ee->entries[i].fn);
            }
            JS_FreeValue(ctx, ee->entries[i].key);
            JS_FreeValue(ctx, ee->entries[i].fn);
            JS_FreeValue(ctx, ee->entries[i].wrapper);
        } else {
            if (dst != i) ee->entries[dst] = ee->entries[i];
            dst++;
        }
    }
    ee->len = dst;
    ee_sync_events_prop(ctx, this_val, ee, key);
    if (removed_fns) {
        for (size_t i = 0; i < nremoved; i++) {
            JSValue rl_args[2] = { key, removed_fns[i] };
            (void)ee_emit_internal(ctx, this_val, rl_key, 2, rl_args);
            JS_FreeValue(ctx, removed_fns[i]);
            if (JS_HasException(ctx)) {
                for (size_t j = i + 1u; j < nremoved; j++) JS_FreeValue(ctx, removed_fns[j]);
                free(removed_fns);
                JS_FreeValue(ctx, rl_key);
                for (size_t j = 0; j < n; j++) JS_FreeValue(ctx, snap[j]);
                free(snap);
                return true;
            }
        }
        free(removed_fns);
    }
    if (!JS_IsException(rl_key)) JS_FreeValue(ctx, rl_key);

    for (size_t i = 0; i < n; i++) {
        JSValue rv = JS_Call(ctx, snap[i], this_val, argc, argv);
        JS_FreeValue(ctx, snap[i]);
        if (JS_IsException(rv)) {
            for (size_t j = i + 1u; j < n; j++) JS_FreeValue(ctx, snap[j]);
            free(snap);
            return true;
        }
        JS_FreeValue(ctx, rv);
    }
    free(snap);
    return true;
}

static JSValue ee_once_wrapper_fn(
    JSContext *ctx,
    JSValueConst this_val,
    int argc,
    JSValueConst *argv,
    int magic,
    JSValue *func_data
) {
    (void)magic;
    JSValue emitter = func_data[0];
    JSValue key = func_data[1];
    JSValue orig = func_data[2];
    int64_t target_id = 0;
    if (JS_ToInt64(ctx, &target_id, func_data[3]) != 0) {
        jam_node_clear_pending_exception(ctx);
        target_id = 0;
    }
    JSEventEmitter *ee = ee_get_existing(ctx, emitter);
    if (ee) {
        for (size_t i = 0; i < ee->len; i++) {
            if (ee->entries[i].once &&
                ((target_id > 0 && ee->entries[i].id == (uint64_t)target_id) ||
                 (target_id <= 0 && ee_keys_equal(ctx, ee->entries[i].key, key) &&
                  ee_fns_equal(ee->entries[i].fn, orig)))) {
                JSValue rem_key = ee->entries[i].key;
                JSValue rem_fn = ee->entries[i].fn;
                JS_FreeValue(ctx, ee->entries[i].wrapper);
                for (size_t j = i + 1u; j < ee->len; j++) ee->entries[j - 1u] = ee->entries[j];
                ee->len--;
                ee_sync_events_prop(ctx, emitter, ee, rem_key);

                JSValue rl_key = JS_NewString(ctx, "removeListener");
                if (JS_IsException(rl_key)) {
                    JS_FreeValue(ctx, rem_key);
                    JS_FreeValue(ctx, rem_fn);
                    return JS_EXCEPTION;
                }
                if (ee_count_for_key(ctx, ee, rl_key) > 0) {
                    JSValue rl_args[2] = { rem_key, rem_fn };
                    (void)ee_emit_internal(ctx, emitter, rl_key, 2, rl_args);
                }
                JS_FreeValue(ctx, rl_key);
                JS_FreeValue(ctx, rem_key);
                JS_FreeValue(ctx, rem_fn);
                if (JS_HasException(ctx)) return JS_EXCEPTION;
                break;
            }
        }
    }
    return JS_Call(ctx, orig, this_val, argc, argv);
}

static JSValue ee_add_common(
    JSContext *ctx,
    JSValueConst this_val,
    int argc,
    JSValueConst *argv,
    bool once,
    bool prepend
) {
    if (argc < 2 || !JS_IsFunction(ctx, argv[1])) {
        return jam_node_throw_invalid_arg_type(ctx, "listener", "of type function", argc >= 2 ? argv[1] : JS_UNDEFINED);
    }
    JSEventEmitter *ee = ee_ensure(ctx, this_val);
    if (!ee) return JS_EXCEPTION;

    JSValue key = ee_normalize_key(ctx, argv[0]);
    if (JS_IsException(key)) return JS_EXCEPTION;

    /* Emit 'newListener' BEFORE inserting the listener (Node.js spec). */
    JSValue nl_key = JS_NewString(ctx, "newListener");
    if (JS_IsException(nl_key)) {
        JS_FreeValue(ctx, key);
        return JS_EXCEPTION;
    }
    if (ee_count_for_key(ctx, ee, nl_key) > 0) {
        JSValue nl_args[2] = { key, argv[1] };
        (void)ee_emit_internal(ctx, this_val, nl_key, 2, nl_args);
        JS_FreeValue(ctx, nl_key);
        if (JS_HasException(ctx)) {
            JS_FreeValue(ctx, key);
            return JS_EXCEPTION;
        }
        ee = ee_ensure(ctx, this_val);
        if (!ee) { JS_FreeValue(ctx, key); return JS_EXCEPTION; }
    } else {
        JS_FreeValue(ctx, nl_key);
    }

    uint64_t entry_id = ++ee->next_entry_id;
    JSValue wrapper = JS_UNDEFINED;
    if (once) {
        JSValue id_val = JS_NewInt64(ctx, (int64_t)entry_id);
        JSValue fd[4] = { this_val, key, argv[1], id_val };
        wrapper = JS_NewCFunctionData(ctx, ee_once_wrapper_fn, 0, 0, 4, fd);
        JS_FreeValue(ctx, id_val);
        if (JS_IsException(wrapper)) { JS_FreeValue(ctx, key); return JS_EXCEPTION; }
        if (JS_DefinePropertyValueStr(ctx, wrapper, "listener", JS_DupValue(ctx, argv[1]), JS_PROP_C_W_E) < 0) {
            JS_FreeValue(ctx, wrapper);
            JS_FreeValue(ctx, key);
            return JS_EXCEPTION;
        }
    }

    if (ee->len == ee->cap) {
        size_t ncap = ee->cap == 0 ? 8u : ee->cap * 2u;
        EeEntry *ne = (EeEntry *)js_realloc(ctx, ee->entries, ncap * sizeof(EeEntry));
        if (!ne) {
            JS_FreeValue(ctx, wrapper);
            JS_FreeValue(ctx, key);
            return JS_ThrowOutOfMemory(ctx);
        }
        ee->entries = ne;
        ee->cap = ncap;
    }

    size_t idx = ee->len;
    if (prepend && ee->len > 0) {
        /* Insert before the first existing listener for `key` (preserving `eventNames()` order). */
        for (size_t i = 0; i < ee->len; i++) {
            if (ee_keys_equal(ctx, ee->entries[i].key, key)) {
                idx = i;
                break;
            }
        }
    }
    if (idx < ee->len) {
        memmove(ee->entries + idx + 1u, ee->entries + idx, (ee->len - idx) * sizeof(EeEntry));
    }
    ee->entries[idx].id = entry_id;
    ee->entries[idx].key = key;
    ee->entries[idx].fn = JS_DupValue(ctx, argv[1]);
    ee->entries[idx].wrapper = wrapper;
    ee->entries[idx].once = once ? 1u : 0u;
    ee->len++;
    ee_sync_events_prop(ctx, this_val, ee, key);
    ee_check_listener_leak(ctx, this_val, ee, key, argv[0]);
    return JS_DupValue(ctx, this_val);
}

static JSValue ee_on(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    return ee_add_common(ctx, this_val, argc, argv, false, false);
}
static JSValue ee_once(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    return ee_add_common(ctx, this_val, argc, argv, true, false);
}
static JSValue ee_prepend(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    return ee_add_common(ctx, this_val, argc, argv, false, true);
}
static JSValue ee_prepend_once(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    return ee_add_common(ctx, this_val, argc, argv, true, true);
}

static JSValue ee_remove_listener(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (argc < 2 || !JS_IsFunction(ctx, argv[1])) {
        return jam_node_throw_invalid_arg_type(ctx, "listener", "of type function", argc >= 2 ? argv[1] : JS_UNDEFINED);
    }
    JSEventEmitter *ee = ee_get_existing(ctx, this_val);
    if (!ee) return JS_DupValue(ctx, this_val);

    JSValue key = ee_normalize_key(ctx, argv[0]);
    if (JS_IsException(key)) return JS_EXCEPTION;

    size_t found = ee->len;
    for (size_t i = ee->len; i > 0; i--) {
        size_t idx = i - 1u;
        if (ee_keys_equal(ctx, ee->entries[idx].key, key) &&
            (ee_fns_equal(ee->entries[idx].fn, argv[1]) ||
             (!JS_IsUndefined(ee->entries[idx].wrapper) && ee_fns_equal(ee->entries[idx].wrapper, argv[1])))) {
            found = idx;
            break;
        }
    }
    if (found < ee->len) {
        JSValue removed_fn = ee->entries[found].fn;
        JS_FreeValue(ctx, ee->entries[found].key);
        JS_FreeValue(ctx, ee->entries[found].wrapper);
        for (size_t j = found + 1u; j < ee->len; j++) ee->entries[j - 1u] = ee->entries[j];
        ee->len--;
        ee_sync_events_prop(ctx, this_val, ee, key);

        JSValue rl_key = JS_NewString(ctx, "removeListener");
        if (JS_IsException(rl_key)) {
            JS_FreeValue(ctx, removed_fn);
            JS_FreeValue(ctx, key);
            return JS_EXCEPTION;
        }
        if (ee_count_for_key(ctx, ee, rl_key) > 0) {
            JSValue rl_args[2] = { key, removed_fn };
            (void)ee_emit_internal(ctx, this_val, rl_key, 2, rl_args);
        }
        JS_FreeValue(ctx, rl_key);
        JS_FreeValue(ctx, removed_fn);
        if (JS_HasException(ctx)) {
            JS_FreeValue(ctx, key);
            return JS_EXCEPTION;
        }
    }
    JS_FreeValue(ctx, key);
    return JS_DupValue(ctx, this_val);
}

static JSValue ee_remove_all(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    JSEventEmitter *ee = ee_get_existing(ctx, this_val);
    if (!ee) return JS_DupValue(ctx, this_val);
    JSValue rl_key = JS_NewString(ctx, "removeListener");
    if (JS_IsException(rl_key)) return JS_EXCEPTION;

    if (argc < 1 || JS_IsUndefined(argv[0])) {
        bool has_rl = ee_count_for_key(ctx, ee, rl_key) > 0;
        if (!has_rl) {
            for (size_t i = 0; i < ee->len; i++) {
                JS_FreeValue(ctx, ee->entries[i].key);
                JS_FreeValue(ctx, ee->entries[i].fn);
                JS_FreeValue(ctx, ee->entries[i].wrapper);
            }
            ee->len = 0;
            JSValue empty_ev = JS_NewObjectProto(ctx, JS_NULL);
            if (!JS_IsException(empty_ev)) {
                if (JS_DefinePropertyValueStr(ctx, this_val, "_events", empty_ev, JS_PROP_C_W_E) < 0) {
                    jam_node_clear_pending_exception(ctx);
                }
            } else {
                jam_node_clear_pending_exception(ctx);
            }
            JS_FreeValue(ctx, rl_key);
            return JS_DupValue(ctx, this_val);
        }
        /* Snapshot non-'removeListener' entries LIFO, keep 'removeListener' until last. */
        size_t total = ee->len;
        JSValue *rkeys = (JSValue *)malloc(total * sizeof(JSValue));
        JSValue *rfns = (JSValue *)malloc(total * sizeof(JSValue));
        size_t rcount = 0;
        if (!rkeys || !rfns) {
            free(rkeys);
            free(rfns);
            JS_FreeValue(ctx, rl_key);
            return JS_ThrowOutOfMemory(ctx);
        }
        size_t dst = 0;
        for (size_t i = 0; i < ee->len; i++) {
            if (!ee_key_is_cstr(ctx, ee->entries[i].key, "removeListener")) {
                rkeys[rcount] = ee->entries[i].key;
                rfns[rcount] = ee->entries[i].fn;
                rcount++;
                JS_FreeValue(ctx, ee->entries[i].wrapper);
            } else {
                if (dst != i) ee->entries[dst] = ee->entries[i];
                dst++;
            }
        }
        ee->len = dst;
        for (size_t i = rcount; i > 0; i--) {
            size_t idx = i - 1u;
            JSValue rl_args[2] = { rkeys[idx], rfns[idx] };
            (void)ee_emit_internal(ctx, this_val, rl_key, 2, rl_args);
            JS_FreeValue(ctx, rkeys[idx]);
            JS_FreeValue(ctx, rfns[idx]);
            if (JS_HasException(ctx)) {
                for (size_t j = idx; j > 0; j--) {
                    JS_FreeValue(ctx, rkeys[j - 1u]);
                    JS_FreeValue(ctx, rfns[j - 1u]);
                }
                free(rkeys);
                free(rfns);
                JS_FreeValue(ctx, rl_key);
                return JS_EXCEPTION;
            }
        }
        free(rkeys);
        free(rfns);
        /* Remove remaining 'removeListener' entries last, LIFO, notifying earlier ones. */
        while ((ee = ee_get_existing(ctx, this_val)) != NULL) {
            size_t found_idx = ee->len;
            for (size_t i = ee->len; i > 0; i--) {
                if (ee_key_is_cstr(ctx, ee->entries[i - 1u].key, "removeListener")) {
                    found_idx = i - 1u;
                    break;
                }
            }
            if (found_idx == ee->len) break;
            JSValue rfn = ee->entries[found_idx].fn;
            JSValue rkey = ee->entries[found_idx].key;
            JS_FreeValue(ctx, ee->entries[found_idx].wrapper);
            if (found_idx + 1u < ee->len) {
                memmove(ee->entries + found_idx, ee->entries + found_idx + 1u, (ee->len - found_idx - 1u) * sizeof(EeEntry));
            }
            ee->len--;
            ee_sync_events_prop(ctx, this_val, ee, rl_key);
            if (ee_count_for_key(ctx, ee, rl_key) > 0) {
                JSValue rl_args[2] = { rkey, rfn };
                (void)ee_emit_internal(ctx, this_val, rl_key, 2, rl_args);
            }
            JS_FreeValue(ctx, rkey);
            JS_FreeValue(ctx, rfn);
            if (JS_HasException(ctx)) {
                JS_FreeValue(ctx, rl_key);
                return JS_EXCEPTION;
            }
        }
        JSValue empty_ev = JS_NewObjectProto(ctx, JS_NULL);
        if (!JS_IsException(empty_ev)) {
            if (JS_DefinePropertyValueStr(ctx, this_val, "_events", empty_ev, JS_PROP_C_W_E) < 0) {
                jam_node_clear_pending_exception(ctx);
            }
        } else {
            jam_node_clear_pending_exception(ctx);
        }
        JS_FreeValue(ctx, rl_key);
        return JS_DupValue(ctx, this_val);
    }

    JSValue key = ee_normalize_key(ctx, argv[0]);
    if (JS_IsException(key)) { JS_FreeValue(ctx, rl_key); return JS_EXCEPTION; }
    bool has_rl = ee_count_for_key(ctx, ee, rl_key) > 0;
    if (!has_rl) {
        size_t dst = 0;
        for (size_t i = 0; i < ee->len; i++) {
            if (ee_keys_equal(ctx, ee->entries[i].key, key)) {
                JS_FreeValue(ctx, ee->entries[i].fn);
                JS_FreeValue(ctx, ee->entries[i].key);
                JS_FreeValue(ctx, ee->entries[i].wrapper);
            } else {
                if (dst != i) ee->entries[dst] = ee->entries[i];
                dst++;
            }
        }
        ee->len = dst;
        ee_sync_events_prop(ctx, this_val, ee, key);
        JS_FreeValue(ctx, key);
        JS_FreeValue(ctx, rl_key);
        return JS_DupValue(ctx, this_val);
    }
    /* Remove one listener at a time in LIFO order so 'removeListener' sees live length. */
    for (;;) {
        ee = ee_get_existing(ctx, this_val);
        if (!ee) break;
        size_t found_idx = ee->len;
        for (size_t i = ee->len; i > 0; i--) {
            if (ee_keys_equal(ctx, ee->entries[i - 1u].key, key)) {
                found_idx = i - 1u;
                break;
            }
        }
        if (found_idx == ee->len) break;
        JSValue rfn = ee->entries[found_idx].fn;
        JS_FreeValue(ctx, ee->entries[found_idx].key);
        JS_FreeValue(ctx, ee->entries[found_idx].wrapper);
        if (found_idx + 1u < ee->len) {
            memmove(ee->entries + found_idx, ee->entries + found_idx + 1u, (ee->len - found_idx - 1u) * sizeof(EeEntry));
        }
        ee->len--;
        ee_sync_events_prop(ctx, this_val, ee, key);
        JSValue rl_args[2] = { key, rfn };
        (void)ee_emit_internal(ctx, this_val, rl_key, 2, rl_args);
        JS_FreeValue(ctx, rfn);
        if (JS_HasException(ctx)) {
            JS_FreeValue(ctx, key);
            JS_FreeValue(ctx, rl_key);
            return JS_EXCEPTION;
        }
    }
    JS_FreeValue(ctx, key);
    JS_FreeValue(ctx, rl_key);
    return JS_DupValue(ctx, this_val);
}

static JSValue ee_emit(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (argc < 1) {
        return JS_NewBool(ctx, 0);
    }
    JSValue key = ee_normalize_key(ctx, argv[0]);
    if (JS_IsException(key)) return JS_EXCEPTION;
    bool had = ee_emit_internal(ctx, this_val, key, argc > 1 ? argc - 1 : 0, argc > 1 ? argv + 1 : NULL);
    JS_FreeValue(ctx, key);
    if (JS_HasException(ctx)) return JS_EXCEPTION;
    return JS_NewBool(ctx, had ? 1 : 0);
}

static JSValue ee_event_names(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    JSValue arr = JS_NewArray(ctx);
    if (JS_IsException(arr)) return JS_EXCEPTION;
    JSEventEmitter *ee = ee_get_existing(ctx, this_val);
    if (!ee) return arr;
    uint32_t out_n = 0;
    for (size_t i = 0; i < ee->len; i++) {
        bool dup = false;
        for (size_t j = 0; j < i; j++) {
            if (ee_keys_equal(ctx, ee->entries[j].key, ee->entries[i].key)) {
                dup = true;
                break;
            }
        }
        if (!dup) {
            (void)JS_DefinePropertyValueUint32(ctx, arr, out_n++, JS_DupValue(ctx, ee->entries[i].key), JS_PROP_C_W_E);
        }
    }
    return arr;
}

static JSValue ee_get_listeners_impl(JSContext *ctx, JSValueConst target, JSValueConst raw_key, bool raw) {
    JSValue arr = JS_NewArray(ctx);
    if (JS_IsException(arr)) return JS_EXCEPTION;
    JSEventEmitter *ee = ee_get_existing(ctx, target);
    if (!ee) return arr;
    JSValue key = ee_normalize_key(ctx, raw_key);
    if (JS_IsException(key)) { JS_FreeValue(ctx, arr); return JS_EXCEPTION; }
    uint32_t out_n = 0;
    for (size_t i = 0; i < ee->len; i++) {
        if (ee_keys_equal(ctx, ee->entries[i].key, key)) {
            JSValue val = (raw && !JS_IsUndefined(ee->entries[i].wrapper))
                ? ee->entries[i].wrapper
                : ee->entries[i].fn;
            (void)JS_DefinePropertyValueUint32(ctx, arr, out_n++, JS_DupValue(ctx, val), JS_PROP_C_W_E);
        }
    }
    JS_FreeValue(ctx, key);
    return arr;
}

static JSValue ee_listeners(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (argc < 1) return JS_NewArray(ctx);
    return ee_get_listeners_impl(ctx, this_val, argv[0], false);
}
static JSValue ee_raw_listeners(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (argc < 1) return JS_NewArray(ctx);
    return ee_get_listeners_impl(ctx, this_val, argv[0], true);
}

static JSValue ee_listener_count(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (argc < 1) return JS_NewUint32(ctx, 0u);
    JSEventEmitter *ee = ee_get_existing(ctx, this_val);
    if (!ee) return JS_NewUint32(ctx, 0u);
    JSValue key = ee_normalize_key(ctx, argv[0]);
    if (JS_IsException(key)) return JS_EXCEPTION;
    size_t n = 0;
    if (argc >= 2 && !JS_IsUndefined(argv[1])) {
        if (!JS_IsFunction(ctx, argv[1])) {
            JS_FreeValue(ctx, key);
            return jam_node_throw_err(ctx, JAM_NODE_ERR_TYPE, "ERR_INVALID_ARG_TYPE", "The \"listener\" argument must be of type function.");
        }
        for (size_t i = 0; i < ee->len; i++) {
            if (ee_keys_equal(ctx, ee->entries[i].key, key) &&
                (ee_fns_equal(ee->entries[i].fn, argv[1]) ||
                 (!JS_IsUndefined(ee->entries[i].wrapper) && ee_fns_equal(ee->entries[i].wrapper, argv[1])))) {
                n++;
            }
        }
    } else {
        n = ee_count_for_key(ctx, ee, key);
    }
    JS_FreeValue(ctx, key);
    return JS_NewUint32(ctx, (uint32_t)n);
}

static int parse_max_listeners(JSContext *ctx, JSValueConst v, uint32_t *out) {
    if (!JS_IsNumber(v)) {
        (void)jam_node_throw_invalid_arg_type(ctx, "n", "of type number", v);
        return -1;
    }
    double d = 0.0;
    if (JS_ToFloat64(ctx, &d, v) != 0) return -1;
    if (isnan(d) || d < 0.0) {
        (void)jam_node_throw_err(ctx, JAM_NODE_ERR_RANGE, "ERR_OUT_OF_RANGE", "The value of \"n\" is out of range. It must be a non-negative number.");
        return -1;
    }
    *out = isinf(d) ? 0u : (d > (double)UINT32_MAX ? UINT32_MAX : (uint32_t)d);
    return 0;
}

static JSValue ee_set_max_listeners(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    if (!jam_web_require_args(ctx, argc, 1, "EventEmitter.prototype.setMaxListeners")) return JS_EXCEPTION;
    uint32_t n = 0;
    if (parse_max_listeners(ctx, argv[0], &n) < 0) return JS_EXCEPTION;
    JSEventEmitter *ee = ee_ensure(ctx, this_val);
    if (!ee) return JS_EXCEPTION;
    ee->max_listeners = n;
    ee->has_custom_max = 1u;
    return JS_DupValue(ctx, this_val);
}

static JSValue ee_get_max_listeners(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    uint32_t def = wc ? wc->ee_default_max_listeners : 10u;
    JSEventEmitter *ee = ee_get_existing(ctx, this_val);
    return JS_NewUint32(ctx, (ee && ee->has_custom_max) ? ee->max_listeners : def);
}

static JSValue ee_default_max_get(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    return JS_NewUint32(ctx, wc ? wc->ee_default_max_listeners : 10u);
}

static JSValue ee_default_max_set(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_ThrowRangeError(ctx, "The value of \"defaultMaxListeners\" is out of range.");
    uint32_t n = 0;
    if (parse_max_listeners(ctx, argv[0], &n) < 0) return JS_EXCEPTION;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (wc) wc->ee_default_max_listeners = n;
    return JS_UNDEFINED;
}

static JSValue ee_static_listener_count(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!jam_web_require_args(ctx, argc, 2, "events.listenerCount")) return JS_EXCEPTION;
    JSValue et_res = jam_web_et_get_listeners(ctx, argv[0], argv[1]);
    if (JS_IsException(et_res)) return JS_EXCEPTION;
    if (!JS_IsUndefined(et_res)) {
        uint32_t len = 0u;
        JSValue lv = JS_GetPropertyStr(ctx, et_res, "length");
        if (!JS_IsException(lv)) (void)JS_ToUint32(ctx, &len, lv);
        else jam_node_clear_pending_exception(ctx);
        JS_FreeValue(ctx, lv);
        JS_FreeValue(ctx, et_res);
        return JS_NewUint32(ctx, len);
    }
    return ee_listener_count(ctx, argv[0], argc - 1, argv + 1);
}

static JSValue ee_static_get_event_listeners(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!jam_web_require_args(ctx, argc, 2, "events.getEventListeners")) return JS_EXCEPTION;
    JSValue et_res = jam_web_et_get_listeners(ctx, argv[0], argv[1]);
    if (JS_IsException(et_res)) return JS_EXCEPTION;
    if (!JS_IsUndefined(et_res)) return et_res;
    return ee_get_listeners_impl(ctx, argv[0], argv[1], false);
}

static JSValue ee_static_get_max_listeners(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) {
        return jam_node_throw_err(ctx, JAM_NODE_ERR_TYPE, "ERR_INVALID_ARG_TYPE", "The \"emitter\" argument must be an EventEmitter or EventTarget.");
    }
    JSEventEmitter *ee = ee_get_existing(ctx, argv[0]);
    if (ee && ee->has_custom_max) {
        return JS_NewUint32(ctx, ee->max_listeners);
    }
    if (jam_web_is_abort_signal(ctx, argv[0])) {
        return JS_NewUint32(ctx, 0u);
    }
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    return JS_NewUint32(ctx, wc ? wc->ee_default_max_listeners : 10u);
}

static JSValue ee_static_set_max_listeners(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    uint32_t n = 10u;
    if (argc >= 1 && !JS_IsUndefined(argv[0])) {
        if (parse_max_listeners(ctx, argv[0], &n) < 0) return JS_EXCEPTION;
    }
    if (argc <= 1) {
        JamWebCtx *wc = jam_web_get_ctx(ctx);
        if (wc) wc->ee_default_max_listeners = n;
        return JS_UNDEFINED;
    }
    for (int i = 1; i < argc; i++) {
        if (!is_obj_or_fn(ctx, argv[i])) {
            return jam_node_throw_invalid_arg_type(ctx, "eventTarget", "an instance of EventEmitter or EventTarget", argv[i]);
        }
        JSEventEmitter *ee = ee_ensure(ctx, argv[i]);
        if (!ee) return JS_EXCEPTION;
        ee->max_listeners = n;
        ee->has_custom_max = 1u;
    }
    return JS_UNDEFINED;
}

static JSValue events_once_on_event(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    JSValue resolve = fd[0];
    JSValue state = fd[1];
    JSValue s0 = JS_GetPropertyUint32(ctx, state, 0);
    if (JS_IsException(s0)) return JS_EXCEPTION;
    bool settled = JS_ToBool(ctx, s0) != 0;
    JS_FreeValue(ctx, s0);
    if (settled) return JS_UNDEFINED;
    if (JS_SetPropertyUint32(ctx, state, 0, JS_NewBool(ctx, 1)) < 0) return JS_EXCEPTION;
    JSValue cleanup = JS_GetPropertyUint32(ctx, state, 1);
    if (JS_IsException(cleanup)) return JS_EXCEPTION;
    if (JS_IsFunction(ctx, cleanup)) {
        JSValue cr = JS_Call(ctx, cleanup, JS_UNDEFINED, 0, NULL);
        if (JS_IsException(cr)) jam_node_clear_pending_exception(ctx);
        else JS_FreeValue(ctx, cr);
    }
    JS_FreeValue(ctx, cleanup);
    JSValue arr = JS_NewArray(ctx);
    if (JS_IsException(arr)) return JS_EXCEPTION;
    for (int i = 0; i < argc; i++) {
        if (JS_DefinePropertyValueUint32(ctx, arr, (uint32_t)i, JS_DupValue(ctx, argv[i]), JS_PROP_C_W_E) < 0) {
            JS_FreeValue(ctx, arr);
            return JS_EXCEPTION;
        }
    }
    JSValue rv = JS_Call(ctx, resolve, JS_UNDEFINED, 1, &arr);
    JS_FreeValue(ctx, arr);
    return rv;
}

static JSValue events_once_on_err(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    JSValue reject = fd[0];
    JSValue state = fd[1];
    JSValue s0 = JS_GetPropertyUint32(ctx, state, 0);
    if (JS_IsException(s0)) return JS_EXCEPTION;
    bool settled = JS_ToBool(ctx, s0) != 0;
    JS_FreeValue(ctx, s0);
    if (settled) return JS_UNDEFINED;
    if (JS_SetPropertyUint32(ctx, state, 0, JS_NewBool(ctx, 1)) < 0) return JS_EXCEPTION;
    JSValue cleanup = JS_GetPropertyUint32(ctx, state, 1);
    if (JS_IsException(cleanup)) return JS_EXCEPTION;
    if (JS_IsFunction(ctx, cleanup)) {
        JSValue cr = JS_Call(ctx, cleanup, JS_UNDEFINED, 0, NULL);
        if (JS_IsException(cr)) jam_node_clear_pending_exception(ctx);
        else JS_FreeValue(ctx, cr);
    }
    JS_FreeValue(ctx, cleanup);
    JSValue reason = argc > 0 ? argv[0] : JS_UNDEFINED;
    return JS_Call(ctx, reject, JS_UNDEFINED, 1, &reason);
}

static JSValue events_once_on_abort(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JSValue reject = fd[0];
    JSValue sig = fd[1];
    JSValue state = fd[2];
    JSValue s0 = JS_GetPropertyUint32(ctx, state, 0);
    if (JS_IsException(s0)) return JS_EXCEPTION;
    bool settled = JS_ToBool(ctx, s0) != 0;
    JS_FreeValue(ctx, s0);
    if (settled) return JS_UNDEFINED;
    if (JS_SetPropertyUint32(ctx, state, 0, JS_NewBool(ctx, 1)) < 0) return JS_EXCEPTION;
    JSValue cleanup = JS_GetPropertyUint32(ctx, state, 1);
    if (JS_IsException(cleanup)) return JS_EXCEPTION;
    if (JS_IsFunction(ctx, cleanup)) {
        JSValue cr = JS_Call(ctx, cleanup, JS_UNDEFINED, 0, NULL);
        if (JS_IsException(cr)) jam_node_clear_pending_exception(ctx);
        else JS_FreeValue(ctx, cr);
    }
    JS_FreeValue(ctx, cleanup);
    JSValue reason = JS_GetPropertyStr(ctx, sig, "reason");
    if (JS_IsException(reason)) return JS_EXCEPTION;
    JSValue rv = JS_Call(ctx, reject, JS_UNDEFINED, 1, &reason);
    JS_FreeValue(ctx, reason);
    return rv;
}

static JSValue events_once_cleanup(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JSValue emitter = fd[0];
    JSValue name = fd[1];
    JSValue on_ev = fd[2];
    JSValue on_err = fd[3];
    JSValue sig = fd[4];
    JSValue on_ab = fd[5];
    int is_et = JS_ToBool(ctx, fd[6]);
    JSValue state = fd[7];

    /* Guard against re-entrancy and eagerly break the cleanup reference cycle. */
    JSValue existing = JS_GetPropertyUint32(ctx, state, 1);
    if (JS_IsException(existing)) {
        jam_node_clear_pending_exception(ctx);
    } else {
        bool already_cleared = JS_IsUndefined(existing);
        JS_FreeValue(ctx, existing);
        if (already_cleared) return JS_UNDEFINED;
    }
    if (JS_SetPropertyUint32(ctx, state, 1, JS_UNDEFINED) < 0) {
        jam_node_clear_pending_exception(ctx);
    }

    if (is_et) {
        JSValue rem = JS_GetPropertyStr(ctx, emitter, "removeEventListener");
        if (JS_IsException(rem)) {
            jam_node_clear_pending_exception(ctx);
        } else if (JS_IsFunction(ctx, rem)) {
            JSValue a[2] = { name, on_ev };
            JSValue cr = JS_Call(ctx, rem, emitter, 2, a);
            if (JS_IsException(cr)) jam_node_clear_pending_exception(ctx);
            else JS_FreeValue(ctx, cr);
        }
        JS_FreeValue(ctx, rem);
    } else {
        JSValue rem = JS_GetPropertyStr(ctx, emitter, "removeListener");
        if (JS_IsException(rem)) {
            jam_node_clear_pending_exception(ctx);
        } else if (JS_IsFunction(ctx, rem)) {
            JSValue a1[2] = { name, on_ev };
            JSValue cr1 = JS_Call(ctx, rem, emitter, 2, a1);
            if (JS_IsException(cr1)) jam_node_clear_pending_exception(ctx);
            else JS_FreeValue(ctx, cr1);
            if (JS_IsFunction(ctx, on_err)) {
                JSValue err_name = JS_NewString(ctx, "error");
                if (!JS_IsException(err_name)) {
                    JSValue a2[2] = { err_name, on_err };
                    JSValue cr2 = JS_Call(ctx, rem, emitter, 2, a2);
                    if (JS_IsException(cr2)) jam_node_clear_pending_exception(ctx);
                    else JS_FreeValue(ctx, cr2);
                    JS_FreeValue(ctx, err_name);
                } else {
                    jam_node_clear_pending_exception(ctx);
                }
            }
        }
        JS_FreeValue(ctx, rem);
    }
    if (!JS_IsUndefined(sig) && JS_IsFunction(ctx, on_ab)) {
        JSValue rem = JS_GetPropertyStr(ctx, sig, "removeEventListener");
        if (JS_IsException(rem)) {
            jam_node_clear_pending_exception(ctx);
        } else if (JS_IsFunction(ctx, rem)) {
            JSValue ab_s = JS_NewString(ctx, "abort");
            if (!JS_IsException(ab_s)) {
                JSValue a[2] = { ab_s, on_ab };
                JSValue cr = JS_Call(ctx, rem, sig, 2, a);
                if (JS_IsException(cr)) jam_node_clear_pending_exception(ctx);
                else JS_FreeValue(ctx, cr);
                JS_FreeValue(ctx, ab_s);
            } else {
                jam_node_clear_pending_exception(ctx);
            }
        }
        JS_FreeValue(ctx, rem);
    }
    return JS_UNDEFINED;
}

static JSValue events_once_executor(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    if (argc < 2) return JS_UNDEFINED;
    JSValue resolve = argv[0];
    JSValue reject = argv[1];
    JSValue emitter = fd[0];
    JSValue name = fd[1];
    JSValue sig = fd[2];

    if (!is_obj_or_fn(ctx, emitter)) {
        JSValue err = jam_node_make_err(
            ctx, JAM_NODE_ERR_TYPE, "ERR_INVALID_ARG_TYPE",
            "The \"emitter\" argument must be an instance of EventEmitter or EventTarget"
        );
        if (!JS_IsException(err)) {
            JSValue rv = JS_Call(ctx, reject, JS_UNDEFINED, 1, &err);
            JS_FreeValue(ctx, err);
            return rv;
        }
        return JS_EXCEPTION;
    }

    if (!JS_IsUndefined(sig) && jam_web_abort_signal_is_aborted(ctx, sig)) {
        JSValue reason = JS_GetPropertyStr(ctx, sig, "reason");
        if (JS_IsException(reason)) return JS_EXCEPTION;
        JSValue rv = JS_Call(ctx, reject, JS_UNDEFINED, 1, &reason);
        JS_FreeValue(ctx, reason);
        return rv;
    }

    JSValue add_el = JS_GetPropertyStr(ctx, emitter, "addEventListener");
    if (JS_IsException(add_el)) return JS_EXCEPTION;
    JSValue on_fn = JS_GetPropertyStr(ctx, emitter, "on");
    if (JS_IsException(on_fn)) { JS_FreeValue(ctx, add_el); return JS_EXCEPTION; }
    bool is_ee_like = JS_IsFunction(ctx, on_fn);
    bool is_et = !is_ee_like && JS_IsFunction(ctx, add_el);
    JS_FreeValue(ctx, on_fn);
    if (!is_ee_like && !is_et) {
        JS_FreeValue(ctx, add_el);
        JSValue err = jam_node_make_err(
            ctx, JAM_NODE_ERR_TYPE, "ERR_INVALID_ARG_TYPE",
            "The \"emitter\" argument must be an instance of EventEmitter or EventTarget"
        );
        if (!JS_IsException(err)) {
            JSValue rv = JS_Call(ctx, reject, JS_UNDEFINED, 1, &err);
            JS_FreeValue(ctx, err);
            return rv;
        }
        return JS_EXCEPTION;
    }

    JSValue state = JS_NewArray(ctx);
    if (JS_IsException(state)) { JS_FreeValue(ctx, add_el); return JS_EXCEPTION; }
    if (JS_SetPropertyUint32(ctx, state, 0, JS_NewBool(ctx, 0)) < 0) {
        JS_FreeValue(ctx, state); JS_FreeValue(ctx, add_el); return JS_EXCEPTION;
    }
    JSValue ev_fd[2] = { resolve, state };
    JSValue err_fd[2] = { reject, state };
    JSValue ab_fd[3] = { reject, sig, state };

    JSValue on_ev = JS_NewCFunctionData(ctx, events_once_on_event, 0, 0, 2, ev_fd);
    JSValue on_err = JS_UNDEFINED;
    JSValue on_ab = JS_UNDEFINED;
    if (JS_IsException(on_ev)) {
        JS_FreeValue(ctx, state); JS_FreeValue(ctx, add_el); return JS_EXCEPTION;
    }
    if (!is_et && !ee_key_is_cstr(ctx, name, "error")) {
        on_err = JS_NewCFunctionData(ctx, events_once_on_err, 1, 0, 2, err_fd);
        if (JS_IsException(on_err)) {
            JS_FreeValue(ctx, on_ev); JS_FreeValue(ctx, state); JS_FreeValue(ctx, add_el); return JS_EXCEPTION;
        }
    }
    if (!JS_IsUndefined(sig)) {
        on_ab = JS_NewCFunctionData(ctx, events_once_on_abort, 0, 0, 3, ab_fd);
        if (JS_IsException(on_ab)) {
            JS_FreeValue(ctx, on_err); JS_FreeValue(ctx, on_ev); JS_FreeValue(ctx, state); JS_FreeValue(ctx, add_el); return JS_EXCEPTION;
        }
    }

    JSValue c_fd[8] = { emitter, name, on_ev, on_err, sig, on_ab, JS_NewBool(ctx, is_et ? 1 : 0), state };
    JSValue cleanup = JS_NewCFunctionData(ctx, events_once_cleanup, 0, 0, 8, c_fd);
    JS_FreeValue(ctx, c_fd[6]);
    if (JS_IsException(cleanup)) {
        JS_FreeValue(ctx, on_ab); JS_FreeValue(ctx, on_err); JS_FreeValue(ctx, on_ev);
        JS_FreeValue(ctx, state); JS_FreeValue(ctx, add_el); return JS_EXCEPTION;
    }
    if (JS_SetPropertyUint32(ctx, state, 1, JS_DupValue(ctx, cleanup)) < 0) {
        JS_FreeValue(ctx, cleanup);
        JS_FreeValue(ctx, on_ab); JS_FreeValue(ctx, on_err); JS_FreeValue(ctx, on_ev);
        JS_FreeValue(ctx, state); JS_FreeValue(ctx, add_el); return JS_EXCEPTION;
    }

    JSValue call_err = JS_UNDEFINED;
    bool failed = false;
    if (is_et) {
        JSValue opts = JS_NewObject(ctx);
        if (JS_IsException(opts)) {
            failed = true; call_err = JS_GetException(ctx);
        } else {
            (void)JS_SetPropertyStr(ctx, opts, "once", JS_NewBool(ctx, 1));
            if (!JS_IsUndefined(sig)) (void)JS_SetPropertyStr(ctx, opts, "signal", JS_DupValue(ctx, sig));
            JSValue a[3] = { name, on_ev, opts };
            JSValue r = JS_Call(ctx, add_el, emitter, 3, a);
            JS_FreeValue(ctx, opts);
            if (JS_IsException(r)) { failed = true; call_err = JS_GetException(ctx); }
            else JS_FreeValue(ctx, r);
        }
    } else {
        JSValue once_m = JS_GetPropertyStr(ctx, emitter, "once");
        if (JS_IsException(once_m)) {
            failed = true; call_err = JS_GetException(ctx);
        } else if (JS_IsFunction(ctx, once_m)) {
            JSValue a1[2] = { name, on_ev };
            JSValue r1 = JS_Call(ctx, once_m, emitter, 2, a1);
            if (JS_IsException(r1)) {
                failed = true; call_err = JS_GetException(ctx);
            } else {
                JS_FreeValue(ctx, r1);
                if (JS_IsFunction(ctx, on_err)) {
                    JSValue ek = JS_NewString(ctx, "error");
                    if (JS_IsException(ek)) {
                        failed = true; call_err = JS_GetException(ctx);
                    } else {
                        JSValue a2[2] = { ek, on_err };
                        JSValue r2 = JS_Call(ctx, once_m, emitter, 2, a2);
                        JS_FreeValue(ctx, ek);
                        if (JS_IsException(r2)) { failed = true; call_err = JS_GetException(ctx); }
                        else JS_FreeValue(ctx, r2);
                    }
                }
            }
        }
        JS_FreeValue(ctx, once_m);
    }
    JS_FreeValue(ctx, add_el);

    if (!failed && !JS_IsUndefined(sig) && JS_IsFunction(ctx, on_ab)) {
        if (is_et && jam_web_is_abort_signal(ctx, sig)) {
            (void)jam_web_abort_signal_add_cb(ctx, sig, on_ab);
        } else {
            JSValue add_ab = JS_GetPropertyStr(ctx, sig, "addEventListener");
            if (JS_IsException(add_ab)) {
                failed = true; call_err = JS_GetException(ctx);
            } else if (JS_IsFunction(ctx, add_ab)) {
                JSValue opts = JS_NewObject(ctx);
                JSValue ak = JS_NewString(ctx, "abort");
                if (JS_IsException(opts) || JS_IsException(ak)) {
                    JS_FreeValue(ctx, opts); JS_FreeValue(ctx, ak);
                    failed = true; call_err = JS_GetException(ctx);
                } else {
                    (void)JS_SetPropertyStr(ctx, opts, "once", JS_NewBool(ctx, 1));
                    JSValue a[3] = { ak, on_ab, opts };
                    JSValue r = JS_Call(ctx, add_ab, sig, 3, a);
                    JS_FreeValue(ctx, ak);
                    JS_FreeValue(ctx, opts);
                    if (JS_IsException(r)) { failed = true; call_err = JS_GetException(ctx); }
                    else JS_FreeValue(ctx, r);
                }
            }
            JS_FreeValue(ctx, add_ab);
        }
    }

    if (failed) {
        JSValue cr = JS_Call(ctx, cleanup, JS_UNDEFINED, 0, NULL);
        if (JS_IsException(cr)) jam_node_clear_pending_exception(ctx);
        else JS_FreeValue(ctx, cr);
        JS_FreeValue(ctx, cleanup);
        JS_FreeValue(ctx, state);
        JS_FreeValue(ctx, on_ab);
        JS_FreeValue(ctx, on_err);
        JS_FreeValue(ctx, on_ev);
        JSValue rj = JS_Call(ctx, reject, JS_UNDEFINED, 1, &call_err);
        JS_FreeValue(ctx, call_err);
        return rj;
    }

    JS_FreeValue(ctx, cleanup);
    JS_FreeValue(ctx, state);
    JS_FreeValue(ctx, on_ab);
    JS_FreeValue(ctx, on_err);
    JS_FreeValue(ctx, on_ev);
    return JS_UNDEFINED;
}

static JSValue reject_promise_with_type_error(JSContext *ctx, JamWebCtx *wc, const char *msg) {
    JSValue err = jam_node_make_err(ctx, JAM_NODE_ERR_TYPE, "ERR_INVALID_ARG_TYPE", msg);
    if (JS_IsException(err)) return JS_EXCEPTION;
    if (wc && JS_IsFunction(ctx, wc->promise_ctor)) {
        JSValue rej = JS_GetPropertyStr(ctx, wc->promise_ctor, "reject");
        if (JS_IsFunction(ctx, rej)) {
            JSValue p = JS_Call(ctx, rej, wc->promise_ctor, 1, &err);
            JS_FreeValue(ctx, rej);
            JS_FreeValue(ctx, err);
            return p;
        }
        if (JS_IsException(rej)) jam_node_clear_pending_exception(ctx);
        else JS_FreeValue(ctx, rej);
    }
    JS_Throw(ctx, err);
    return JS_EXCEPTION;
}

static JSValue events_static_once(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !JS_IsFunction(ctx, wc->promise_ctor)) {
        return JS_ThrowInternalError(ctx, "Promise intrinsic unavailable");
    }
    if (argc < 2) {
        return reject_promise_with_type_error(ctx, wc, "events.once requires at least 2 arguments");
    }
    JSValue sig = JS_UNDEFINED;
    if (argc >= 3 && !JS_IsUndefined(argv[2])) {
        if (!JS_IsObject(argv[2]) || JS_IsFunction(ctx, argv[2])) {
            return reject_promise_with_type_error(ctx, wc, "events.once: options must be an object");
        }
        JSValue sv = JS_GetPropertyStr(ctx, argv[2], "signal");
        if (JS_IsException(sv)) {
            JSValue exc = JS_GetException(ctx);
            JSValue rej = JS_GetPropertyStr(ctx, wc->promise_ctor, "reject");
            JSValue p = JS_IsFunction(ctx, rej) ? JS_Call(ctx, rej, wc->promise_ctor, 1, &exc) : JS_EXCEPTION;
            JS_FreeValue(ctx, rej);
            JS_FreeValue(ctx, exc);
            return p;
        }
        if (!JS_IsUndefined(sv)) {
            if (!jam_web_is_abort_signal(ctx, sv)) {
                JS_FreeValue(ctx, sv);
                return reject_promise_with_type_error(ctx, wc, "events.once: signal must be an AbortSignal");
            }
            sig = sv;
        }
    }
    JSValue fd[3] = { argv[0], argv[1], sig };
    JSValue exec = JS_NewCFunctionData(ctx, events_once_executor, 2, 0, 3, fd);
    JS_FreeValue(ctx, sig);
    if (JS_IsException(exec)) return JS_EXCEPTION;
    JSValue p = JS_CallConstructor(ctx, wc->promise_ctor, 1, &exec);
    JS_FreeValue(ctx, exec);
    return p;
}

static JSValue abort_dispose_fn(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JSValue sig = fd[0];
    JSValue listener = fd[1];
    JSValue state = fd[2];
    if (JS_SetPropertyUint32(ctx, state, 0, JS_NewBool(ctx, 1)) < 0) {
        jam_node_clear_pending_exception(ctx);
    }
    JSValue rem = JS_GetPropertyStr(ctx, sig, "removeEventListener");
    if (JS_IsException(rem)) {
        jam_node_clear_pending_exception(ctx);
        return JS_UNDEFINED;
    }
    if (JS_IsFunction(ctx, rem)) {
        JSValue ak = JS_NewString(ctx, "abort");
        if (!JS_IsException(ak)) {
            JSValue a[2] = { ak, listener };
            JSValue r = JS_Call(ctx, rem, sig, 2, a);
            JS_FreeValue(ctx, ak);
            JS_FreeValue(ctx, rem);
            if (JS_IsException(r)) return JS_EXCEPTION;
            JS_FreeValue(ctx, r);
            return JS_UNDEFINED;
        }
        jam_node_clear_pending_exception(ctx);
    }
    JS_FreeValue(ctx, rem);
    return JS_UNDEFINED;
}

static JSValue abort_microtask_fire(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JSValue sig = fd[0];
    JSValue listener = fd[1];
    JSValue state = fd[2];
    JSValue d0 = JS_GetPropertyUint32(ctx, state, 0);
    if (JS_IsException(d0)) return JS_EXCEPTION;
    bool disposed = JS_ToBool(ctx, d0) != 0;
    JS_FreeValue(ctx, d0);
    if (disposed) return JS_UNDEFINED;

    JSValue ev = jam_web_new_trusted_event(ctx, sig, "abort");
    if (JS_IsException(ev)) {
        jam_node_clear_pending_exception(ctx);
        ev = JS_NewObject(ctx);
        if (!JS_IsException(ev)) {
            (void)JS_SetPropertyStr(ctx, ev, "type", JS_NewString(ctx, "abort"));
            (void)JS_SetPropertyStr(ctx, ev, "target", JS_DupValue(ctx, sig));
            (void)JS_SetPropertyStr(ctx, ev, "currentTarget", JS_DupValue(ctx, sig));
            (void)JS_SetPropertyStr(ctx, ev, "isTrusted", JS_TRUE);
        }
    }
    if (JS_IsException(ev)) return JS_EXCEPTION;
    JSValue r = JS_Call(ctx, listener, sig, 1, &ev);
    JS_FreeValue(ctx, ev);
    return r;
}

static JSValue events_add_abort_listener(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1 || !jam_web_is_abort_signal(ctx, argv[0])) {
        return jam_node_throw_invalid_arg_type(ctx, "signal", "an instance of AbortSignal", argc >= 1 ? argv[0] : JS_UNDEFINED);
    }
    if (argc < 2 || !JS_IsFunction(ctx, argv[1])) {
        return jam_node_throw_invalid_arg_type(ctx, "resource", "of type function", argc >= 2 ? argv[1] : JS_UNDEFINED);
    }
    JSValue state = JS_NewArray(ctx);
    if (JS_IsException(state)) return JS_EXCEPTION;
    if (JS_SetPropertyUint32(ctx, state, 0, JS_NewBool(ctx, 0)) < 0) {
        JS_FreeValue(ctx, state);
        return JS_EXCEPTION;
    }
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (jam_web_abort_signal_is_aborted(ctx, argv[0])) {
        if (!wc || !JS_IsFunction(ctx, wc->promise_ctor) ||
            !JS_IsFunction(ctx, wc->promise_resolve) || !JS_IsFunction(ctx, wc->promise_then)) {
            JS_FreeValue(ctx, state);
            return JS_ThrowInternalError(ctx, "Promise intrinsic unavailable");
        }
        JSValue mfd[3] = { argv[0], argv[1], state };
        JSValue fire_fn = JS_NewCFunctionData(ctx, abort_microtask_fire, 0, 0, 3, mfd);
        if (JS_IsException(fire_fn)) { JS_FreeValue(ctx, state); return JS_EXCEPTION; }
        JSValue p = JS_Call(ctx, wc->promise_resolve, wc->promise_ctor, 0, NULL);
        if (JS_IsException(p)) { JS_FreeValue(ctx, fire_fn); JS_FreeValue(ctx, state); return JS_EXCEPTION; }
        JSValue ch = JS_Call(ctx, wc->promise_then, p, 1, &fire_fn);
        JS_FreeValue(ctx, p);
        JS_FreeValue(ctx, fire_fn);
        if (JS_IsException(ch)) { JS_FreeValue(ctx, state); return JS_EXCEPTION; }
        JS_FreeValue(ctx, ch);
    } else {
        JSValue mfd[3] = { argv[0], argv[1], state };
        JSValue fire_fn = JS_NewCFunctionData(ctx, abort_microtask_fire, 0, 0, 3, mfd);
        if (JS_IsException(fire_fn)) { JS_FreeValue(ctx, state); return JS_EXCEPTION; }
        (void)jam_web_abort_signal_add_cb(ctx, argv[0], fire_fn);
        JS_FreeValue(ctx, fire_fn);
    }
    JSValue disp = JS_NewObject(ctx);
    if (JS_IsException(disp)) { JS_FreeValue(ctx, state); return JS_EXCEPTION; }
    if (wc && !JS_IsUndefined(wc->sym_dispose)) {
        JSValue fd[3] = { argv[0], argv[1], state };
        JSValue fn = JS_NewCFunctionData(ctx, abort_dispose_fn, 0, 0, 3, fd);
        if (JS_IsException(fn)) { JS_FreeValue(ctx, disp); JS_FreeValue(ctx, state); return JS_EXCEPTION; }
        JSAtom at = JS_ValueToAtom(ctx, wc->sym_dispose);
        if (at != JS_ATOM_NULL) {
            if (JS_DefinePropertyValue(ctx, disp, at, fn, JS_PROP_C_W_E) < 0) {
                JS_FreeAtom(ctx, at);
                JS_FreeValue(ctx, disp);
                JS_FreeValue(ctx, state);
                return JS_EXCEPTION;
            }
            JS_FreeAtom(ctx, at);
        } else {
            JS_FreeValue(ctx, fn);
        }
    }
    JS_FreeValue(ctx, state);
    return disp;
}

static JSValue ee_init_this_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc >= 1 && is_obj_or_fn(ctx, argv[0])) {
        if (!ee_ensure(ctx, argv[0])) return JS_EXCEPTION;
    }
    return JS_UNDEFINED;
}

static JSValue build_event_emitter_ctor(JSContext *ctx) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) return JS_ThrowInternalError(ctx, "web context missing");
    static const JSCFunctionListEntry kEeProto[] = {
        JS_CFUNC_DEF("addListener", 2, ee_on),
        JS_CFUNC_DEF("once", 2, ee_once),
        JS_CFUNC_DEF("prependListener", 2, ee_prepend),
        JS_CFUNC_DEF("prependOnceListener", 2, ee_prepend_once),
        JS_CFUNC_DEF("removeListener", 2, ee_remove_listener),
        JS_CFUNC_DEF("removeAllListeners", 0, ee_remove_all),
        JS_CFUNC_DEF("emit", 1, ee_emit),
        JS_CFUNC_DEF("eventNames", 0, ee_event_names),
        JS_CFUNC_DEF("listeners", 1, ee_listeners),
        JS_CFUNC_DEF("rawListeners", 1, ee_raw_listeners),
        JS_CFUNC_DEF("listenerCount", 1, ee_listener_count),
        JS_CFUNC_DEF("setMaxListeners", 1, ee_set_max_listeners),
        JS_CFUNC_DEF("getMaxListeners", 0, ee_get_max_listeners),
    };
    const char *ee_src = "(function(init){return function EventEmitter(){if(this&&typeof this==='object')init(this);};})";
    JSValue factory = JS_Eval(ctx, ee_src, strlen(ee_src), "<node:events>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(factory)) return JS_EXCEPTION;
    JSValue init_fn = JS_NewCFunction(ctx, ee_init_this_fn, "", 1);
    JSValue ctor = JS_Call(ctx, factory, JS_UNDEFINED, 1, &init_fn);
    JS_FreeValue(ctx, init_fn);
    JS_FreeValue(ctx, factory);
    if (JS_IsException(ctor)) return JS_EXCEPTION;
    JSValue proto = JS_NewObject(ctx);
    if (JS_IsException(proto)) { JS_FreeValue(ctx, ctor); return JS_EXCEPTION; }
    if (JS_SetConstructor(ctx, ctor, proto) < 0 ||
        JS_SetPropertyFunctionList(ctx, proto, kEeProto, (int)(sizeof(kEeProto) / sizeof(kEeProto[0]))) < 0) {
        JS_FreeValue(ctx, proto);
        JS_FreeValue(ctx, ctor);
        return JS_EXCEPTION;
    }
    JS_FreeValue(ctx, proto);
    /* Match Node.js identity: proto.on === proto.addListener and proto.off === proto.removeListener. */
    {
        JSValue ep = JS_GetPropertyStr(ctx, ctor, "prototype");
        if (JS_IsObject(ep)) {
            JSValue add_fn = JS_GetPropertyStr(ctx, ep, "addListener");
            if (!JS_IsException(add_fn)) {
                (void)JS_DefinePropertyValueStr(ctx, ep, "on", add_fn, JS_PROP_C_W_E);
            }
            JSValue rem_fn = JS_GetPropertyStr(ctx, ep, "removeListener");
            if (!JS_IsException(rem_fn)) {
                (void)JS_DefinePropertyValueStr(ctx, ep, "off", rem_fn, JS_PROP_C_W_E);
            }
        }
        JS_FreeValue(ctx, ep);
    }

    JSAtom dml_at = JS_NewAtom(ctx, "defaultMaxListeners");
    if (dml_at != JS_ATOM_NULL) {
        JSValue g = JS_NewCFunction2(ctx, ee_default_max_get, "get defaultMaxListeners", 0, JS_CFUNC_generic, 0);
        JSValue s = JS_NewCFunction2(ctx, ee_default_max_set, "set defaultMaxListeners", 1, JS_CFUNC_generic, 0);
        (void)JS_DefinePropertyGetSet(ctx, ctor, dml_at, g, s, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE);
        JS_FreeAtom(ctx, dml_at);
    }
    (void)JS_DefinePropertyValueStr(ctx, ctor, "EventEmitter", JS_DupValue(ctx, ctor), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ctor, "once",
        JS_NewCFunction(ctx, events_static_once, "once", 2), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ctor, "listenerCount",
        JS_NewCFunction(ctx, ee_static_listener_count, "listenerCount", 2), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ctor, "getEventListeners",
        JS_NewCFunction(ctx, ee_static_get_event_listeners, "getEventListeners", 2), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ctor, "setMaxListeners",
        JS_NewCFunction(ctx, ee_static_set_max_listeners, "setMaxListeners", 1), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ctor, "getMaxListeners",
        JS_NewCFunction(ctx, ee_static_get_max_listeners, "getMaxListeners", 1), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ctor, "addAbortListener",
        JS_NewCFunction(ctx, events_add_abort_listener, "addAbortListener", 2), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ctor, "errorMonitor",
        JS_DupValue(ctx, wc->sym_error_monitor), JS_PROP_ENUMERABLE);
    (void)JS_DefinePropertyValueStr(ctx, ctor, "captureRejectionSymbol",
        JS_DupValue(ctx, wc->sym_capture_rej), JS_PROP_ENUMERABLE);
    return ctor;
}

JSValue jam_node_get_ee_ctor(JSContext *ctx) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) return JS_ThrowInternalError(ctx, "web context missing");
    if (!JS_IsUndefined(wc->ee_ctor)) {
        return JS_DupValue(ctx, wc->ee_ctor);
    }
    JSValue ctor = build_event_emitter_ctor(ctx);
    if (JS_IsException(ctor)) return JS_EXCEPTION;
    wc->ee_ctor = JS_DupValue(ctx, ctor);
    return ctor;
}

int jam_node_ee_init_obj(JSContext *ctx, JSValueConst target) {
    return ee_ensure(ctx, target) ? 0 : -1;
}

int jam_node_init_events_module(JSContext *ctx, JSModuleDef *m) {
    JSValue ctor = jam_node_get_ee_ctor(ctx);
    if (JS_IsException(ctor)) return -1;
    int rc = 0;
    if (jam_node_set_export_checked(ctx, m, "default", JS_DupValue(ctx, ctor)) < 0 ||
        jam_node_set_export_checked(ctx, m, "EventEmitter", JS_DupValue(ctx, ctor)) < 0 ||
        jam_node_set_export_checked(ctx, m, "once", JS_GetPropertyStr(ctx, ctor, "once")) < 0 ||
        jam_node_set_export_checked(ctx, m, "listenerCount", JS_GetPropertyStr(ctx, ctor, "listenerCount")) < 0 ||
        jam_node_set_export_checked(ctx, m, "getEventListeners", JS_GetPropertyStr(ctx, ctor, "getEventListeners")) < 0 ||
        jam_node_set_export_checked(ctx, m, "setMaxListeners", JS_GetPropertyStr(ctx, ctor, "setMaxListeners")) < 0 ||
        jam_node_set_export_checked(ctx, m, "getMaxListeners", JS_GetPropertyStr(ctx, ctor, "getMaxListeners")) < 0 ||
        jam_node_set_export_checked(ctx, m, "addAbortListener", JS_GetPropertyStr(ctx, ctor, "addAbortListener")) < 0 ||
        jam_node_set_export_checked(ctx, m, "errorMonitor", JS_GetPropertyStr(ctx, ctor, "errorMonitor")) < 0 ||
        jam_node_set_export_checked(ctx, m, "captureRejectionSymbol", JS_GetPropertyStr(ctx, ctor, "captureRejectionSymbol")) < 0 ||
        jam_node_set_export_checked(ctx, m, "defaultMaxListeners", JS_GetPropertyStr(ctx, ctor, "defaultMaxListeners")) < 0) {
        rc = -1;
    }
    JS_FreeValue(ctx, ctor);
    return rc;
}

