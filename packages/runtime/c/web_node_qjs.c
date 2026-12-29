#include "web_qjs_internal.h"
#include "web_crypto_qjs.h"

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Native QuickJS-NG built-in modules: node:events, node:util, node:buffer ---- */

#define NODE_INSPECT_MAX_OUT   65536u
#define NODE_INSPECT_MAX_DEPTH 32u
#define NODE_BUFFER_MAX_LEN    2147483647u
#define NODE_BUFFER_MAX_STRLEN 536870888u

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

int jam_web_node_init_runtime(JSRuntime *rt, JamWebClasses *cls) {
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

static bool is_supported_builtin_name(const char *name) {
    if (!name) return false;
    return strcmp(name, "node:events") == 0 ||
           strcmp(name, "node:util") == 0 ||
           strcmp(name, "node:buffer") == 0;
}

char *jam_web_node_module_normalize(JSContext *ctx, const char *base_name, const char *name, void *opaque) {
    (void)base_name;
    (void)opaque;
    if (!is_supported_builtin_name(name)) {
        JS_ThrowReferenceError(ctx, "Cannot find module '%s'", name ? name : "");
        return NULL;
    }
    return js_strdup(ctx, name);
}

int jam_web_node_check_import_attrs(JSContext *ctx, void *opaque, JSValueConst attributes) {
    (void)opaque;
    if (JS_IsUndefined(attributes) || JS_IsNull(attributes)) return 0;
    if (!JS_IsObject(attributes)) {
        JS_ThrowTypeError(ctx, "Import attributes must be an object");
        return -1;
    }
    JSPropertyEnum *tab = NULL;
    uint32_t count = 0;
    if (JS_GetOwnPropertyNames(ctx, &tab, &count, attributes, JS_GPN_STRING_MASK | JS_GPN_SYMBOL_MASK) < 0) {
        return -1;
    }
    JS_FreePropertyEnum(ctx, tab, count);
    if (count > 0) {
        JS_ThrowTypeError(ctx, "Import attributes are not supported for built-in modules");
        return -1;
    }
    return 0;
}

static JSValue sym_to_desc_string(JSContext *ctx, JSValueConst v) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (wc && JS_IsFunction(ctx, wc->sym_to_string)) {
        JSValue sv = JS_Call(ctx, wc->sym_to_string, v, 0, NULL);
        if (!JS_IsException(sv)) return sv;
        JS_FreeValue(ctx, JS_GetException(ctx));
    }
    return JS_NewString(ctx, "Symbol()");
}

static int set_export_checked(JSContext *ctx, JSModuleDef *m, const char *name, JSValue val) {
    if (JS_IsException(val)) return -1;
    if (JS_SetModuleExport(ctx, m, name, val) < 0) {
        JS_FreeValue(ctx, val);
        return -1;
    }
    return 0;
}

static void clear_pending_exception(JSContext *ctx) {
    if (JS_HasException(ctx)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
    }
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
                    JSValue msg = JS_IsSymbol(argv[0]) ? sym_to_desc_string(ctx, argv[0]) : JS_ToString(ctx, argv[0]);
                    if (!JS_IsException(msg)) {
                        size_t ml = 0;
                        const char *cs = JS_ToCStringLen(ctx, &ml, msg);
                        if (cs) {
                            JS_ThrowTypeError(ctx, "Unhandled error. (%.*s)", (int)(ml < 1024u ? ml : 1024u), cs);
                            JS_FreeCString(ctx, cs);
                        } else {
                            clear_pending_exception(ctx);
                            JS_ThrowTypeError(ctx, "Unhandled error.");
                        }
                        JS_FreeValue(ctx, msg);
                    }
                }
            } else {
                JSValue err = JS_NewError(ctx);
                if (!JS_IsException(err)) {
                    (void)JS_SetPropertyStr(ctx, err, "message", JS_NewString(ctx, "Unhandled error."));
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
        clear_pending_exception(ctx);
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
    if (!jam_web_require_args(ctx, argc, 2, "EventEmitter")) return JS_EXCEPTION;
    if (!JS_IsFunction(ctx, argv[1])) {
        return JS_ThrowTypeError(ctx, "The \"listener\" argument must be of type function");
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
    if (!jam_web_require_args(ctx, argc, 2, "EventEmitter.prototype.removeListener")) return JS_EXCEPTION;
    if (!JS_IsFunction(ctx, argv[1])) {
        return JS_ThrowTypeError(ctx, "The \"listener\" argument must be of type function");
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
        /* Remove remaining 'removeListener' entries last. */
        ee = ee_get_existing(ctx, this_val);
        if (ee) {
            dst = 0;
            for (size_t i = 0; i < ee->len; i++) {
                if (ee_key_is_cstr(ctx, ee->entries[i].key, "removeListener")) {
                    JS_FreeValue(ctx, ee->entries[i].key);
                    JS_FreeValue(ctx, ee->entries[i].fn);
                    JS_FreeValue(ctx, ee->entries[i].wrapper);
                } else {
                    if (dst != i) ee->entries[dst] = ee->entries[i];
                    dst++;
                }
            }
            ee->len = dst;
        }
        JS_FreeValue(ctx, rl_key);
        return JS_DupValue(ctx, this_val);
    }

    JSValue key = ee_normalize_key(ctx, argv[0]);
    if (JS_IsException(key)) { JS_FreeValue(ctx, rl_key); return JS_EXCEPTION; }
    bool has_rl = ee_count_for_key(ctx, ee, rl_key) > 0;
    size_t cap = ee_count_for_key(ctx, ee, key);
    JSValue *rfns = (has_rl && cap > 0) ? (JSValue *)malloc(cap * sizeof(JSValue)) : NULL;
    size_t rcount = 0;
    size_t dst = 0;
    for (size_t i = 0; i < ee->len; i++) {
        if (ee_keys_equal(ctx, ee->entries[i].key, key)) {
            if (rfns && rcount < cap) {
                rfns[rcount++] = ee->entries[i].fn;
            } else {
                JS_FreeValue(ctx, ee->entries[i].fn);
            }
            JS_FreeValue(ctx, ee->entries[i].key);
            JS_FreeValue(ctx, ee->entries[i].wrapper);
        } else {
            if (dst != i) ee->entries[dst] = ee->entries[i];
            dst++;
        }
    }
    ee->len = dst;
    if (rfns) {
        for (size_t i = rcount; i > 0; i--) {
            size_t idx = i - 1u;
            JSValue rl_args[2] = { key, rfns[idx] };
            (void)ee_emit_internal(ctx, this_val, rl_key, 2, rl_args);
            JS_FreeValue(ctx, rfns[idx]);
            if (JS_HasException(ctx)) {
                for (size_t j = idx; j > 0; j--) JS_FreeValue(ctx, rfns[j - 1u]);
                free(rfns);
                JS_FreeValue(ctx, key);
                JS_FreeValue(ctx, rl_key);
                return JS_EXCEPTION;
            }
        }
        free(rfns);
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
    size_t n = ee_count_for_key(ctx, ee, key);
    JS_FreeValue(ctx, key);
    return JS_NewUint32(ctx, (uint32_t)n);
}

static int parse_max_listeners(JSContext *ctx, JSValueConst v, uint32_t *out) {
    double d = 0.0;
    if (JS_ToFloat64(ctx, &d, v) != 0) return -1;
    if (isnan(d) || d < 0.0) {
        JS_ThrowRangeError(ctx, "The value of \"n\" is out of range. It must be a non-negative number.");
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
        if (JS_IsException(cr)) clear_pending_exception(ctx);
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
        if (JS_IsException(cr)) clear_pending_exception(ctx);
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
        if (JS_IsException(cr)) clear_pending_exception(ctx);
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
        clear_pending_exception(ctx);
    } else {
        bool already_cleared = JS_IsUndefined(existing);
        JS_FreeValue(ctx, existing);
        if (already_cleared) return JS_UNDEFINED;
    }
    if (JS_SetPropertyUint32(ctx, state, 1, JS_UNDEFINED) < 0) {
        clear_pending_exception(ctx);
    }

    if (is_et) {
        JSValue rem = JS_GetPropertyStr(ctx, emitter, "removeEventListener");
        if (JS_IsException(rem)) {
            clear_pending_exception(ctx);
        } else if (JS_IsFunction(ctx, rem)) {
            JSValue a[2] = { name, on_ev };
            JSValue cr = JS_Call(ctx, rem, emitter, 2, a);
            if (JS_IsException(cr)) clear_pending_exception(ctx);
            else JS_FreeValue(ctx, cr);
        }
        JS_FreeValue(ctx, rem);
    } else {
        JSValue rem = JS_GetPropertyStr(ctx, emitter, "removeListener");
        if (JS_IsException(rem)) {
            clear_pending_exception(ctx);
        } else if (JS_IsFunction(ctx, rem)) {
            JSValue a1[2] = { name, on_ev };
            JSValue cr1 = JS_Call(ctx, rem, emitter, 2, a1);
            if (JS_IsException(cr1)) clear_pending_exception(ctx);
            else JS_FreeValue(ctx, cr1);
            if (JS_IsFunction(ctx, on_err)) {
                JSValue err_name = JS_NewString(ctx, "error");
                if (!JS_IsException(err_name)) {
                    JSValue a2[2] = { err_name, on_err };
                    JSValue cr2 = JS_Call(ctx, rem, emitter, 2, a2);
                    if (JS_IsException(cr2)) clear_pending_exception(ctx);
                    else JS_FreeValue(ctx, cr2);
                    JS_FreeValue(ctx, err_name);
                } else {
                    clear_pending_exception(ctx);
                }
            }
        }
        JS_FreeValue(ctx, rem);
    }
    if (!JS_IsUndefined(sig) && JS_IsFunction(ctx, on_ab)) {
        JSValue rem = JS_GetPropertyStr(ctx, sig, "removeEventListener");
        if (JS_IsException(rem)) {
            clear_pending_exception(ctx);
        } else if (JS_IsFunction(ctx, rem)) {
            JSValue ab_s = JS_NewString(ctx, "abort");
            if (!JS_IsException(ab_s)) {
                JSValue a[2] = { ab_s, on_ab };
                JSValue cr = JS_Call(ctx, rem, sig, 2, a);
                if (JS_IsException(cr)) clear_pending_exception(ctx);
                else JS_FreeValue(ctx, cr);
                JS_FreeValue(ctx, ab_s);
            } else {
                clear_pending_exception(ctx);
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
        JSValue err = JS_NewError(ctx);
        if (!JS_IsException(err)) {
            (void)JS_SetPropertyStr(ctx, err, "message", JS_NewString(ctx, "The \"emitter\" argument must be an EventEmitter or EventTarget"));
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
    bool is_et = !JS_IsFunction(ctx, on_fn) && JS_IsFunction(ctx, add_el);
    JS_FreeValue(ctx, on_fn);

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

    if (failed) {
        JSValue cr = JS_Call(ctx, cleanup, JS_UNDEFINED, 0, NULL);
        if (JS_IsException(cr)) clear_pending_exception(ctx);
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
    JSValue err = JS_NewError(ctx);
    if (JS_IsException(err)) return JS_EXCEPTION;
    (void)JS_SetPropertyStr(ctx, err, "name", JS_NewString(ctx, "TypeError"));
    (void)JS_SetPropertyStr(ctx, err, "message", JS_NewString(ctx, msg));
    if (wc && JS_IsFunction(ctx, wc->promise_ctor)) {
        JSValue rej = JS_GetPropertyStr(ctx, wc->promise_ctor, "reject");
        if (JS_IsFunction(ctx, rej)) {
            JSValue p = JS_Call(ctx, rej, wc->promise_ctor, 1, &err);
            JS_FreeValue(ctx, rej);
            JS_FreeValue(ctx, err);
            return p;
        }
        if (JS_IsException(rej)) clear_pending_exception(ctx);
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
    if (argc >= 3 && !JS_IsUndefined(argv[2]) && !JS_IsNull(argv[2])) {
        if (!is_obj_or_fn(ctx, argv[2])) {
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
        clear_pending_exception(ctx);
    }
    JSValue rem = JS_GetPropertyStr(ctx, sig, "removeEventListener");
    if (JS_IsException(rem)) {
        clear_pending_exception(ctx);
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
        clear_pending_exception(ctx);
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

    JSValue ev_ctor = jam_web_get_cached_global(ctx, GID_EVENT);
    JSValue ev = JS_UNDEFINED;
    if (!JS_IsException(ev_ctor) && JS_IsFunction(ctx, ev_ctor)) {
        JSValue ab_s = JS_NewString(ctx, "abort");
        if (!JS_IsException(ab_s)) {
            ev = JS_CallConstructor(ctx, ev_ctor, 1, &ab_s);
            JS_FreeValue(ctx, ab_s);
        }
    }
    JS_FreeValue(ctx, ev_ctor);
    if (JS_IsException(ev)) {
        clear_pending_exception(ctx);
        ev = JS_NewObject(ctx);
        if (!JS_IsException(ev)) (void)JS_SetPropertyStr(ctx, ev, "type", JS_NewString(ctx, "abort"));
    } else if (JS_IsUndefined(ev)) {
        ev = JS_NewObject(ctx);
        if (!JS_IsException(ev)) (void)JS_SetPropertyStr(ctx, ev, "type", JS_NewString(ctx, "abort"));
    }
    if (JS_IsException(ev)) return JS_EXCEPTION;
    JSValue r = JS_Call(ctx, listener, sig, 1, &ev);
    JS_FreeValue(ctx, ev);
    return r;
}

static JSValue events_add_abort_listener(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!jam_web_require_args(ctx, argc, 2, "events.addAbortListener")) return JS_EXCEPTION;
    if (!jam_web_is_abort_signal(ctx, argv[0])) {
        return JS_ThrowTypeError(ctx, "addAbortListener: signal must be an AbortSignal");
    }
    if (!JS_IsFunction(ctx, argv[1])) {
        return JS_ThrowTypeError(ctx, "addAbortListener: listener must be a function");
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
        JSValue add = JS_GetPropertyStr(ctx, argv[0], "addEventListener");
        if (JS_IsException(add)) { JS_FreeValue(ctx, state); return JS_EXCEPTION; }
        if (JS_IsFunction(ctx, add)) {
            JSValue opts = JS_NewObject(ctx);
            JSValue ak = JS_NewString(ctx, "abort");
            if (JS_IsException(opts) || JS_IsException(ak)) {
                JS_FreeValue(ctx, opts); JS_FreeValue(ctx, ak);
                JS_FreeValue(ctx, add); JS_FreeValue(ctx, state);
                return JS_EXCEPTION;
            }
            (void)JS_SetPropertyStr(ctx, opts, "once", JS_NewBool(ctx, 1));
            JSValue a[3] = { ak, argv[1], opts };
            JSValue r = JS_Call(ctx, add, argv[0], 3, a);
            JS_FreeValue(ctx, ak);
            JS_FreeValue(ctx, opts);
            JS_FreeValue(ctx, add);
            if (JS_IsException(r)) { JS_FreeValue(ctx, state); return JS_EXCEPTION; }
            JS_FreeValue(ctx, r);
        } else {
            JS_FreeValue(ctx, add);
        }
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

static JSValue ee_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    JSValue proto = JS_UNDEFINED;
    if (is_obj_or_fn(ctx, new_target)) {
        proto = JS_GetPropertyStr(ctx, new_target, "prototype");
        if (JS_IsException(proto)) return JS_EXCEPTION;
    }
    JSValue obj = is_obj_or_fn(ctx, proto) ? JS_NewObjectProto(ctx, proto) : JS_NewObject(ctx);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) return JS_EXCEPTION;
    if (!ee_ensure(ctx, obj)) {
        JS_FreeValue(ctx, obj);
        return JS_EXCEPTION;
    }
    return obj;
}

static JSValue build_event_emitter_ctor(JSContext *ctx) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) return JS_ThrowInternalError(ctx, "web context missing");
    static const JSCFunctionListEntry kEeProto[] = {
        JS_CFUNC_DEF("addListener", 2, ee_on),
        JS_CFUNC_DEF("on", 2, ee_on),
        JS_CFUNC_DEF("once", 2, ee_once),
        JS_CFUNC_DEF("prependListener", 2, ee_prepend),
        JS_CFUNC_DEF("prependOnceListener", 2, ee_prepend_once),
        JS_CFUNC_DEF("removeListener", 2, ee_remove_listener),
        JS_CFUNC_DEF("off", 2, ee_remove_listener),
        JS_CFUNC_DEF("removeAllListeners", 0, ee_remove_all),
        JS_CFUNC_DEF("emit", 1, ee_emit),
        JS_CFUNC_DEF("eventNames", 0, ee_event_names),
        JS_CFUNC_DEF("listeners", 1, ee_listeners),
        JS_CFUNC_DEF("rawListeners", 1, ee_raw_listeners),
        JS_CFUNC_DEF("listenerCount", 1, ee_listener_count),
        JS_CFUNC_DEF("setMaxListeners", 1, ee_set_max_listeners),
        JS_CFUNC_DEF("getMaxListeners", 0, ee_get_max_listeners),
    };
    JSValue ctor = jam_web_build_class_ctor(
        ctx, "EventEmitter", 0, ee_ctor, JS_UNDEFINED, JS_UNDEFINED,
        kEeProto, sizeof(kEeProto) / sizeof(kEeProto[0]), NULL, 0);
    if (JS_IsException(ctor)) return JS_EXCEPTION;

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
    (void)JS_DefinePropertyValueStr(ctx, ctor, "addAbortListener",
        JS_NewCFunction(ctx, events_add_abort_listener, "addAbortListener", 2), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, ctor, "errorMonitor",
        JS_DupValue(ctx, wc->sym_error_monitor), JS_PROP_ENUMERABLE);
    (void)JS_DefinePropertyValueStr(ctx, ctor, "captureRejectionSymbol",
        JS_DupValue(ctx, wc->sym_capture_rej), JS_PROP_ENUMERABLE);
    return ctor;
}

static int init_node_events_module(JSContext *ctx, JSModuleDef *m) {
    JSValue ctor = build_event_emitter_ctor(ctx);
    if (JS_IsException(ctor)) return -1;
    int rc = 0;
    if (set_export_checked(ctx, m, "default", JS_DupValue(ctx, ctor)) < 0 ||
        set_export_checked(ctx, m, "EventEmitter", JS_DupValue(ctx, ctor)) < 0 ||
        set_export_checked(ctx, m, "once", JS_GetPropertyStr(ctx, ctor, "once")) < 0 ||
        set_export_checked(ctx, m, "listenerCount", JS_GetPropertyStr(ctx, ctor, "listenerCount")) < 0 ||
        set_export_checked(ctx, m, "getEventListeners", JS_GetPropertyStr(ctx, ctor, "getEventListeners")) < 0 ||
        set_export_checked(ctx, m, "setMaxListeners", JS_GetPropertyStr(ctx, ctor, "setMaxListeners")) < 0 ||
        set_export_checked(ctx, m, "addAbortListener", JS_GetPropertyStr(ctx, ctor, "addAbortListener")) < 0 ||
        set_export_checked(ctx, m, "errorMonitor", JS_GetPropertyStr(ctx, ctor, "errorMonitor")) < 0 ||
        set_export_checked(ctx, m, "captureRejectionSymbol", JS_GetPropertyStr(ctx, ctor, "captureRejectionSymbol")) < 0 ||
        set_export_checked(ctx, m, "defaultMaxListeners", JS_GetPropertyStr(ctx, ctor, "defaultMaxListeners")) < 0) {
        rc = -1;
    }
    JS_FreeValue(ctx, ctor);
    return rc;
}

/* ============================================================================
 * node:buffer
 * ============================================================================ */

static int init_node_buffer_module(JSContext *ctx, JSModuleDef *m) {
    JSValue buf = jam_web_get_cached_global(ctx, GID_BUFFER);
    JSValue atob_fn = jam_web_get_cached_global(ctx, GID_ATOB);
    JSValue btoa_fn = jam_web_get_cached_global(ctx, GID_BTOA);
    if (JS_IsException(buf) || JS_IsException(atob_fn) || JS_IsException(btoa_fn)) {
        JS_FreeValue(ctx, buf);
        JS_FreeValue(ctx, atob_fn);
        JS_FreeValue(ctx, btoa_fn);
        return -1;
    }
    JSValue constants = JS_NewObject(ctx);
    JSValue def = JS_NewObject(ctx);
    if (JS_IsException(constants) || JS_IsException(def)) {
        JS_FreeValue(ctx, constants);
        JS_FreeValue(ctx, def);
        JS_FreeValue(ctx, buf);
        JS_FreeValue(ctx, atob_fn);
        JS_FreeValue(ctx, btoa_fn);
        return -1;
    }
    (void)JS_DefinePropertyValueStr(ctx, constants, "MAX_LENGTH", JS_NewUint32(ctx, NODE_BUFFER_MAX_LEN), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, constants, "MAX_STRING_LENGTH", JS_NewUint32(ctx, NODE_BUFFER_MAX_STRLEN), JS_PROP_C_W_E);

    (void)JS_DefinePropertyValueStr(ctx, def, "Buffer", JS_DupValue(ctx, buf), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "SlowBuffer", JS_DupValue(ctx, buf), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "INSPECT_MAX_BYTES", JS_NewUint32(ctx, 50u), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "kMaxLength", JS_NewUint32(ctx, NODE_BUFFER_MAX_LEN), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "kStringMaxLength", JS_NewUint32(ctx, NODE_BUFFER_MAX_STRLEN), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "constants", JS_DupValue(ctx, constants), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "atob", JS_DupValue(ctx, atob_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "btoa", JS_DupValue(ctx, btoa_fn), JS_PROP_C_W_E);

    if (set_export_checked(ctx, m, "default", def) < 0 ||
        set_export_checked(ctx, m, "Buffer", JS_DupValue(ctx, buf)) < 0 ||
        set_export_checked(ctx, m, "SlowBuffer", buf) < 0 ||
        set_export_checked(ctx, m, "INSPECT_MAX_BYTES", JS_NewUint32(ctx, 50u)) < 0 ||
        set_export_checked(ctx, m, "kMaxLength", JS_NewUint32(ctx, NODE_BUFFER_MAX_LEN)) < 0 ||
        set_export_checked(ctx, m, "kStringMaxLength", JS_NewUint32(ctx, NODE_BUFFER_MAX_STRLEN)) < 0 ||
        set_export_checked(ctx, m, "constants", constants) < 0 ||
        set_export_checked(ctx, m, "atob", atob_fn) < 0 ||
        set_export_checked(ctx, m, "btoa", btoa_fn) < 0) {
        return -1;
    }
    return 0;
}

/* ============================================================================
 * node:util
 * ============================================================================ */

static JSValue promisify_cb(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    JSValue resolve = fd[0];
    JSValue reject = fd[1];
    if (argc >= 1 && JS_ToBool(ctx, argv[0]) > 0) {
        return JS_Call(ctx, reject, JS_UNDEFINED, 1, &argv[0]);
    }
    JSValue val = argc >= 2 ? argv[1] : JS_UNDEFINED;
    return JS_Call(ctx, resolve, JS_UNDEFINED, 1, &val);
}

static JSValue promisify_exec(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    if (argc < 2) return JS_UNDEFINED;
    JSValue orig = fd[0];
    JSValue call_this = fd[1];
    int call_argc = (int)JS_VALUE_GET_INT(fd[2]);
    JSValue cb_fd[2] = { argv[0], argv[1] };
    JSValue cb = JS_NewCFunctionData(ctx, promisify_cb, 2, 0, 2, cb_fd);
    if (JS_IsException(cb)) return JS_EXCEPTION;

    JSValue *args = (JSValue *)malloc((size_t)(call_argc + 1) * sizeof(JSValue));
    if (!args) { JS_FreeValue(ctx, cb); return JS_ThrowOutOfMemory(ctx); }
    for (int i = 0; i < call_argc; i++) {
        args[i] = JS_GetPropertyUint32(ctx, fd[3], (uint32_t)i);
    }
    args[call_argc] = cb;
    JSValue rv = JS_Call(ctx, orig, call_this, call_argc + 1, args);
    for (int i = 0; i < call_argc + 1; i++) JS_FreeValue(ctx, args[i]);
    free(args);
    if (JS_IsException(rv)) {
        JSValue exc = JS_GetException(ctx);
        JSValue rr = JS_Call(ctx, argv[1], JS_UNDEFINED, 1, &exc);
        JS_FreeValue(ctx, exc);
        return rr;
    }
    JS_FreeValue(ctx, rv);
    return JS_UNDEFINED;
}

static JSValue promisify_wrapper(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)magic;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !JS_IsFunction(ctx, wc->promise_ctor)) {
        return JS_ThrowInternalError(ctx, "Promise intrinsic unavailable");
    }
    JSValue saved = JS_NewArray(ctx);
    if (JS_IsException(saved)) return JS_EXCEPTION;
    for (int i = 0; i < argc; i++) {
        if (JS_DefinePropertyValueUint32(ctx, saved, (uint32_t)i, JS_DupValue(ctx, argv[i]), JS_PROP_C_W_E) < 0) {
            JS_FreeValue(ctx, saved);
            return JS_EXCEPTION;
        }
    }
    JSValue argc_v = JS_NewInt32(ctx, argc);
    JSValue efd[4] = { fd[0], this_val, argc_v, saved };
    JSValue exec = JS_NewCFunctionData(ctx, promisify_exec, 2, 0, 4, efd);
    JS_FreeValue(ctx, argc_v);
    JS_FreeValue(ctx, saved);
    if (JS_IsException(exec)) return JS_EXCEPTION;
    JSValue p = JS_CallConstructor(ctx, wc->promise_ctor, 1, &exec);
    JS_FreeValue(ctx, exec);
    return p;
}

static JSValue util_promisify(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!jam_web_require_args(ctx, argc, 1, "util.promisify")) return JS_EXCEPTION;
    if (!JS_IsFunction(ctx, argv[0])) {
        return JS_ThrowTypeError(ctx, "The \"original\" argument must be of type function");
    }
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (wc && !JS_IsUndefined(wc->sym_promisify_custom)) {
        JSAtom custom_at = JS_ValueToAtom(ctx, wc->sym_promisify_custom);
        if (custom_at != JS_ATOM_NULL) {
            JSValue custom = JS_GetProperty(ctx, argv[0], custom_at);
            JS_FreeAtom(ctx, custom_at);
            if (JS_IsException(custom)) return JS_EXCEPTION;
            if (!JS_IsUndefined(custom)) {
                if (!JS_IsFunction(ctx, custom)) {
                    JS_FreeValue(ctx, custom);
                    return JS_ThrowTypeError(ctx, "The \"util.promisify.custom\" property must be a function");
                }
                return custom;
            }
            JS_FreeValue(ctx, custom);
        }
    }
    JSValue fd[1] = { argv[0] };
    JSValue fn = JS_NewCFunctionData(ctx, promisify_wrapper, 0, 0, 1, fd);
    if (JS_IsException(fn)) return JS_EXCEPTION;
    if (wc && !JS_IsUndefined(wc->sym_promisify_custom)) {
        JSAtom custom_at = JS_ValueToAtom(ctx, wc->sym_promisify_custom);
        if (custom_at != JS_ATOM_NULL) {
            (void)JS_DefinePropertyValue(ctx, fn, custom_at, JS_DupValue(ctx, fn), JS_PROP_CONFIGURABLE);
            JS_FreeAtom(ctx, custom_at);
        }
    }
    return fn;
}

static JSValue callbackify_ok(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    JSValue a[2] = { JS_NULL, argc > 0 ? argv[0] : JS_UNDEFINED };
    return JS_Call(ctx, fd[0], JS_UNDEFINED, 2, a);
}

static JSValue callbackify_err(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    JSValue reason = argc > 0 ? JS_DupValue(ctx, argv[0]) : JS_UNDEFINED;
    if (!JS_ToBool(ctx, reason)) {
        JSValue err = JS_NewError(ctx);
        (void)JS_SetPropertyStr(ctx, err, "message", JS_NewString(ctx, "Promise was rejected with a falsy value"));
        (void)JS_SetPropertyStr(ctx, err, "reason", reason);
        reason = err;
    }
    JSValue rv = JS_Call(ctx, fd[0], JS_UNDEFINED, 1, &reason);
    JS_FreeValue(ctx, reason);
    return rv;
}

static JSValue callbackify_wrapper(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)magic;
    if (argc < 1 || !JS_IsFunction(ctx, argv[argc - 1])) {
        return JS_ThrowTypeError(ctx, "The last argument must be of type function");
    }
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !JS_IsFunction(ctx, wc->promise_ctor) ||
        !JS_IsFunction(ctx, wc->promise_resolve) || !JS_IsFunction(ctx, wc->promise_then)) {
        return JS_ThrowInternalError(ctx, "Promise intrinsic unavailable");
    }
    JSValue cb = argv[argc - 1];
    JSValue res = JS_Call(ctx, fd[0], this_val, argc - 1, argv);
    if (JS_IsException(res)) return JS_EXCEPTION;
    JSValue p = JS_Call(ctx, wc->promise_resolve, wc->promise_ctor, 1, &res);
    JS_FreeValue(ctx, res);
    if (JS_IsException(p)) return JS_EXCEPTION;
    JSValue ok_fn = JS_NewCFunctionData(ctx, callbackify_ok, 1, 0, 1, &cb);
    JSValue err_fn = JS_NewCFunctionData(ctx, callbackify_err, 1, 0, 1, &cb);
    if (JS_IsException(ok_fn) || JS_IsException(err_fn)) {
        JS_FreeValue(ctx, ok_fn);
        JS_FreeValue(ctx, err_fn);
        JS_FreeValue(ctx, p);
        return JS_EXCEPTION;
    }
    JSValue args[2] = { ok_fn, err_fn };
    JSValue chained = JS_Call(ctx, wc->promise_then, p, 2, args);
    JS_FreeValue(ctx, ok_fn);
    JS_FreeValue(ctx, err_fn);
    JS_FreeValue(ctx, p);
    if (JS_IsException(chained)) return JS_EXCEPTION;
    JS_FreeValue(ctx, chained);
    return JS_UNDEFINED;
}

static JSValue util_callbackify(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!jam_web_require_args(ctx, argc, 1, "util.callbackify")) return JS_EXCEPTION;
    if (!JS_IsFunction(ctx, argv[0])) {
        return JS_ThrowTypeError(ctx, "The \"original\" argument must be of type function");
    }
    JSValue fd[1] = { argv[0] };
    return JS_NewCFunctionData(ctx, callbackify_wrapper, 0, 0, 1, fd);
}

static JSValue util_inherits(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!jam_web_require_args(ctx, argc, 2, "util.inherits")) return JS_EXCEPTION;
    if (!is_obj_or_fn(ctx, argv[0]) || !is_obj_or_fn(ctx, argv[1])) {
        return JS_ThrowTypeError(ctx, "util.inherits arguments must be constructors");
    }
    JSValue sp = JS_GetPropertyStr(ctx, argv[1], "prototype");
    JSValue cp = JS_GetPropertyStr(ctx, argv[0], "prototype");
    if (JS_IsException(sp) || JS_IsException(cp)) {
        JS_FreeValue(ctx, sp);
        JS_FreeValue(ctx, cp);
        return JS_EXCEPTION;
    }
    if (!is_obj_or_fn(ctx, sp)) {
        JS_FreeValue(ctx, sp);
        JS_FreeValue(ctx, cp);
        return JS_ThrowTypeError(ctx, "superCtor.prototype must be an object");
    }
    if (JS_DefinePropertyValueStr(ctx, argv[0], "super_", JS_DupValue(ctx, argv[1]), JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE) < 0) {
        JS_FreeValue(ctx, sp);
        JS_FreeValue(ctx, cp);
        return JS_EXCEPTION;
    }
    int proto_rc = 0;
    if (is_obj_or_fn(ctx, cp)) {
        proto_rc = JS_SetPrototype(ctx, cp, sp);
    }
    JS_FreeValue(ctx, sp);
    JS_FreeValue(ctx, cp);
    return proto_rc < 0 ? JS_EXCEPTION : JS_UNDEFINED;
}

static void deprecate_warn_once(JSContext *ctx, JSValueConst msg, JSValueConst state) {
    JSValue warned = JS_GetPropertyUint32(ctx, state, 0);
    if (JS_IsException(warned)) { clear_pending_exception(ctx); return; }
    bool did = JS_ToBool(ctx, warned) != 0;
    JS_FreeValue(ctx, warned);
    if (!did) {
        if (JS_SetPropertyUint32(ctx, state, 0, JS_NewBool(ctx, 1)) < 0) {
            clear_pending_exception(ctx);
        }
        size_t ml = 0;
        const char *ms = JS_ToCStringLen(ctx, &ml, msg);
        if (ms) {
            jam_qjs_push_log(ctx, 2u /* WARN */, (const uint8_t *)ms, ml);
            JS_FreeCString(ctx, ms);
        } else {
            clear_pending_exception(ctx);
        }
    }
}

static JSValue deprecate_apply_trap(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    deprecate_warn_once(ctx, fd[0], fd[1]);
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !JS_IsFunction(ctx, wc->reflect_apply)) {
        return JS_ThrowInternalError(ctx, "Reflect.apply intrinsic unavailable");
    }
    if (argc < 3) return JS_ThrowTypeError(ctx, "Invalid Proxy apply trap arguments");
    return JS_Call(ctx, wc->reflect_apply, JS_UNDEFINED, 3, argv);
}

static JSValue deprecate_construct_trap(
    JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, JSValue *fd
) {
    (void)this_val; (void)magic;
    deprecate_warn_once(ctx, fd[0], fd[1]);
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !JS_IsFunction(ctx, wc->reflect_construct)) {
        return JS_ThrowInternalError(ctx, "Reflect.construct intrinsic unavailable");
    }
    if (argc < 3) return JS_ThrowTypeError(ctx, "Invalid Proxy construct trap arguments");
    return JS_Call(ctx, wc->reflect_construct, JS_UNDEFINED, 3, argv);
}

static JSValue util_deprecate(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!jam_web_require_args(ctx, argc, 2, "util.deprecate")) return JS_EXCEPTION;
    if (!JS_IsFunction(ctx, argv[0])) {
        return JS_ThrowTypeError(ctx, "util.deprecate: fn must be a function");
    }
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc || !JS_IsFunction(ctx, wc->proxy_ctor)) {
        return JS_ThrowInternalError(ctx, "Proxy intrinsic unavailable");
    }
    JSValue state = JS_NewArray(ctx);
    if (JS_IsException(state)) return JS_EXCEPTION;
    if (JS_SetPropertyUint32(ctx, state, 0, JS_NewBool(ctx, 0)) < 0) {
        JS_FreeValue(ctx, state);
        return JS_EXCEPTION;
    }
    JSValue msg = JS_ToString(ctx, argv[1]);
    if (JS_IsException(msg)) { JS_FreeValue(ctx, state); return JS_EXCEPTION; }
    JSValue handler = JS_NewObject(ctx);
    if (JS_IsException(handler)) {
        JS_FreeValue(ctx, msg);
        JS_FreeValue(ctx, state);
        return JS_EXCEPTION;
    }
    JSValue tfd[2] = { msg, state };
    JSValue apply_fn = JS_NewCFunctionData(ctx, deprecate_apply_trap, 3, 0, 2, tfd);
    JSValue ctor_fn = JS_NewCFunctionData(ctx, deprecate_construct_trap, 3, 0, 2, tfd);
    JS_FreeValue(ctx, msg);
    JS_FreeValue(ctx, state);
    if (JS_IsException(apply_fn) || JS_IsException(ctor_fn)) {
        JS_FreeValue(ctx, apply_fn);
        JS_FreeValue(ctx, ctor_fn);
        JS_FreeValue(ctx, handler);
        return JS_EXCEPTION;
    }
    (void)JS_DefinePropertyValueStr(ctx, handler, "apply", apply_fn, JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, handler, "construct", ctor_fn, JS_PROP_C_W_E);
    JSValue pargs[2] = { argv[0], handler };
    JSValue proxy = JS_CallConstructor(ctx, wc->proxy_ctor, 2, pargs);
    JS_FreeValue(ctx, handler);
    return proxy;
}

static JSValue util_strip_vt(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!jam_web_require_args(ctx, argc, 1, "util.stripVTControlCharacters")) return JS_EXCEPTION;
    if (!JS_IsString(argv[0])) {
        return JS_ThrowTypeError(ctx, "The \"str\" argument must be of type string");
    }
    size_t len = 0;
    const char *cs = JS_ToCStringLen(ctx, &len, argv[0]);
    if (!cs) return JS_EXCEPTION;
    if (len == 0) { JS_FreeCString(ctx, cs); return JS_NewString(ctx, ""); }
    uint8_t *out = (uint8_t *)malloc(len);
    if (!out) { JS_FreeCString(ctx, cs); return JS_ThrowOutOfMemory(ctx); }
    uint64_t olen = 0;
    int32_t rc = jam_web_util_strip_vt((const uint8_t *)cs, len, out, len, &olen, 1u);
    JS_FreeCString(ctx, cs);
    if (rc != 0) {
        free(out);
        return JS_ThrowInternalError(ctx, "stripVTControlCharacters failed");
    }
    JSValue res = JS_NewStringLen(ctx, (const char *)out, (size_t)olen);
    free(out);
    return res;
}

/* ---- Cycle-safe inspect() ---- */

typedef struct InspBuf {
    char *data;
    size_t len;
    size_t cap;
    uintptr_t stack[NODE_INSPECT_MAX_DEPTH + 2u];
    size_t stack_len;
    int64_t max_depth;
    int64_t max_array;
    uint8_t sorted;
    uint8_t custom_inspect;
    uint8_t oom;
} InspBuf;

static void ib_append(InspBuf *b, const char *s, size_t n) {
    if (b->oom || b->len >= NODE_INSPECT_MAX_OUT || n == 0) return;
    size_t take = n < (NODE_INSPECT_MAX_OUT - b->len) ? n : (NODE_INSPECT_MAX_OUT - b->len);
    if (b->len + take + 1u > b->cap) {
        size_t ncap = b->cap == 0 ? 256u : b->cap * 2u;
        while (ncap < b->len + take + 1u) ncap *= 2u;
        if (ncap > NODE_INSPECT_MAX_OUT + 1u) ncap = NODE_INSPECT_MAX_OUT + 1u;
        char *nd = (char *)realloc(b->data, ncap);
        if (!nd) { b->oom = 1u; return; }
        b->data = nd;
        b->cap = ncap;
    }
    memcpy(b->data + b->len, s, take);
    b->len += take;
    b->data[b->len] = '\0';
}
static void ib_str(InspBuf *b, const char *s) { ib_append(b, s, strlen(s)); }
static void ib_ch(InspBuf *b, char c) { ib_append(b, &c, 1u); }
static void ib_append_snprintf_clamped(InspBuf *b, const char *buf, size_t buf_sz, int nw) {
    if (nw <= 0 || buf_sz == 0) return;
    size_t n = (size_t)nw < buf_sz ? (size_t)nw : (buf_sz - 1u);
    ib_append(b, buf, n);
}

static void ib_quoted_str(InspBuf *b, const char *s, size_t n) {
    ib_ch(b, '\'');
    for (size_t i = 0; i < n && !b->oom && b->len < NODE_INSPECT_MAX_OUT; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\\') ib_str(b, "\\\\");
        else if (c == '\'') ib_str(b, "\\'");
        else if (c == '\n') ib_str(b, "\\n");
        else if (c == '\r') ib_str(b, "\\r");
        else if (c == '\t') ib_str(b, "\\t");
        else if (c < 0x20u) {
            char hex[8];
            int w = snprintf(hex, sizeof(hex), "\\x%02x", (unsigned int)c);
            ib_append_snprintf_clamped(b, hex, sizeof(hex), w);
        } else {
            ib_ch(b, (char)c);
        }
    }
    ib_ch(b, '\'');
}

static JSValue util_inspect_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);

static void inspect_val(JSContext *ctx, InspBuf *b, JSValueConst v, int64_t depth) {
    if (b->oom || b->len >= NODE_INSPECT_MAX_OUT) return;
    if (JS_IsUndefined(v)) { ib_str(b, "undefined"); return; }
    if (JS_IsNull(v))      { ib_str(b, "null"); return; }
    if (JS_IsBool(v))      { ib_str(b, JS_ToBool(ctx, v) ? "true" : "false"); return; }
    if (JS_IsNumber(v)) {
        double d = 0.0;
        if (JS_ToFloat64(ctx, &d, v) == 0 && d == 0.0 && signbit(d)) { ib_str(b, "-0"); return; }
        JSValue sv = JS_ToString(ctx, v);
        if (!JS_IsException(sv)) {
            size_t sl = 0;
            const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs) { ib_append(b, cs, sl); JS_FreeCString(ctx, cs); }
            else clear_pending_exception(ctx);
            JS_FreeValue(ctx, sv);
        } else clear_pending_exception(ctx);
        return;
    }
    if (JS_IsBigInt(v)) {
        JSValue sv = JS_ToString(ctx, v);
        if (!JS_IsException(sv)) {
            size_t sl = 0;
            const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs) { ib_append(b, cs, sl); ib_ch(b, 'n'); JS_FreeCString(ctx, cs); }
            else clear_pending_exception(ctx);
            JS_FreeValue(ctx, sv);
        } else clear_pending_exception(ctx);
        return;
    }
    if (JS_IsString(v)) {
        size_t sl = 0;
        const char *cs = JS_ToCStringLen(ctx, &sl, v);
        if (cs) { ib_quoted_str(b, cs, sl); JS_FreeCString(ctx, cs); }
        else clear_pending_exception(ctx);
        return;
    }
    if (JS_IsSymbol(v)) {
        JSValue sv = sym_to_desc_string(ctx, v);
        if (!JS_IsException(sv)) {
            size_t sl = 0;
            const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs) { ib_append(b, cs, sl); JS_FreeCString(ctx, cs); }
            else { clear_pending_exception(ctx); ib_str(b, "Symbol()"); }
            JS_FreeValue(ctx, sv);
        } else {
            clear_pending_exception(ctx);
            ib_str(b, "Symbol()");
        }
        return;
    }
    if (JS_IsFunction(ctx, v)) {
        JSValue nv = JS_GetPropertyStr(ctx, v, "name");
        ib_str(b, "[Function");
        if (!JS_IsException(nv) && JS_IsString(nv)) {
            size_t nl = 0;
            const char *ns = JS_ToCStringLen(ctx, &nl, nv);
            if (ns && nl > 0) { ib_str(b, ": "); ib_append(b, ns, nl); }
            else if (!ns) { clear_pending_exception(ctx); ib_str(b, " (anonymous)"); }
            else ib_str(b, " (anonymous)");
            if (ns) JS_FreeCString(ctx, ns);
        } else {
            clear_pending_exception(ctx);
        }
        JS_FreeValue(ctx, nv);
        ib_ch(b, ']');
        return;
    }
    if (!JS_IsObject(v)) { ib_str(b, "[unknown]"); return; }

    uintptr_t ptr = (uintptr_t)JS_VALUE_GET_PTR(v);
    for (size_t i = 0; i < b->stack_len; i++) {
        if (b->stack[i] == ptr) {
            char cyc[32];
            int w = snprintf(cyc, sizeof(cyc), "[Circular *%zu]", i + 1u);
            ib_append_snprintf_clamped(b, cyc, sizeof(cyc), w);
            return;
        }
    }

    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (b->custom_inspect && wc && !JS_IsUndefined(wc->sym_inspect_custom) && b->stack_len < NODE_INSPECT_MAX_DEPTH) {
        JSAtom custom_at = JS_ValueToAtom(ctx, wc->sym_inspect_custom);
        if (custom_at != JS_ATOM_NULL) {
            JSValue cfn = JS_GetProperty(ctx, v, custom_at);
            JS_FreeAtom(ctx, custom_at);
            if (JS_IsException(cfn)) {
                clear_pending_exception(ctx);
            } else if (JS_IsFunction(ctx, cfn)) {
                JSValue d_arg = JS_NewInt64(ctx, b->max_depth - depth);
                JSValue opts = JS_NewObject(ctx);
                (void)JS_SetPropertyStr(ctx, opts, "depth", JS_NewInt64(ctx, b->max_depth - depth));
                JSValue self_fn = JS_NewCFunction(ctx, util_inspect_fn, "inspect", 1);
                JSValue args[3] = { d_arg, opts, self_fn };
                b->stack[b->stack_len++] = ptr;
                JSValue rv = JS_Call(ctx, cfn, v, 3, args);
                b->stack_len--;
                JS_FreeValue(ctx, d_arg);
                JS_FreeValue(ctx, opts);
                JS_FreeValue(ctx, self_fn);
                JS_FreeValue(ctx, cfn);
                if (!JS_IsException(rv)) {
                    if (JS_IsString(rv)) {
                        size_t sl = 0;
                        const char *cs = JS_ToCStringLen(ctx, &sl, rv);
                        if (cs) { ib_append(b, cs, sl); JS_FreeCString(ctx, cs); }
                        else clear_pending_exception(ctx);
                    } else {
                        inspect_val(ctx, b, rv, depth + 1);
                    }
                    JS_FreeValue(ctx, rv);
                    return;
                }
                clear_pending_exception(ctx);
            } else {
                JS_FreeValue(ctx, cfn);
            }
        } else {
            clear_pending_exception(ctx);
        }
    }

    if (JS_IsDate(v) || JS_IsRegExp(v) || JS_IsError(v)) {
        JSValue sv = JS_ToString(ctx, v);
        if (!JS_IsException(sv)) {
            size_t sl = 0;
            const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs) { ib_append(b, cs, sl); JS_FreeCString(ctx, cs); }
            else clear_pending_exception(ctx);
            JS_FreeValue(ctx, sv);
        } else {
            clear_pending_exception(ctx);
            ib_str(b, "[Object]");
        }
        return;
    }

    int ta_type = JS_GetTypedArrayType(v);
    if (ta_type >= 0) {
        /* Resolve constructor.name BEFORE acquiring the raw ArrayBuffer pointer (avoids UAF). */
        JSValue ctor = JS_GetPropertyStr(ctx, v, "constructor");
        if (JS_IsException(ctor)) {
            clear_pending_exception(ctx);
            ib_str(b, "TypedArray");
        } else if (is_obj_or_fn(ctx, ctor)) {
            JSValue name = JS_GetPropertyStr(ctx, ctor, "name");
            JS_FreeValue(ctx, ctor);
            if (JS_IsException(name)) {
                clear_pending_exception(ctx);
                ib_str(b, "TypedArray");
            } else {
                size_t nl = 0;
                const char *ns = JS_IsString(name) ? JS_ToCStringLen(ctx, &nl, name) : NULL;
                if (ns) {
                    ib_append(b, ns, nl);
                    JS_FreeCString(ctx, ns);
                } else {
                    clear_pending_exception(ctx);
                    ib_str(b, "TypedArray");
                }
                JS_FreeValue(ctx, name);
            }
        } else {
            JS_FreeValue(ctx, ctor);
            ib_str(b, "TypedArray");
        }

        size_t bo = 0, bl = 0, bpe = 1;
        JSValue ab = JS_GetTypedArrayBuffer(ctx, v, &bo, &bl, &bpe);
        if (JS_IsException(ab)) {
            clear_pending_exception(ctx);
            return;
        }
        size_t asz = 0;
        uint8_t *ap = JS_GetArrayBuffer(ctx, &asz, ab);
        if (!ap || bpe == 0 || bo > asz) {
            clear_pending_exception(ctx);
            JS_FreeValue(ctx, ab);
            return;
        }
        /* No JS calls below this point while reading `ap`. */
        size_t avail = asz - bo;
        size_t byte_len = bl < avail ? bl : avail;
        size_t count = byte_len / bpe;
        char hdr[48];
        int w = snprintf(hdr, sizeof(hdr), "(%zu) [", count);
        ib_append_snprintf_clamped(b, hdr, sizeof(hdr), w);
        size_t max_items = b->max_array > 0 ? (size_t)b->max_array : 0u;
        size_t lim = count < max_items ? count : max_items;
        const uint8_t *base = ap + bo;
        for (size_t i = 0; i < lim && !b->oom && b->len < NODE_INSPECT_MAX_OUT; i++) {
            const uint8_t *ep = base + (i * bpe);
            char eb[64];
            int ew = 0;
            ib_str(b, i == 0 ? " " : ", ");
            switch (ta_type) {
                case JS_TYPED_ARRAY_UINT8:
                case JS_TYPED_ARRAY_UINT8C:
                    ew = snprintf(eb, sizeof(eb), "%u", (unsigned int)ep[0]);
                    break;
                case JS_TYPED_ARRAY_INT8: {
                    int8_t x = 0; memcpy(&x, ep, sizeof(x));
                    ew = snprintf(eb, sizeof(eb), "%d", (int)x);
                    break;
                }
                case JS_TYPED_ARRAY_UINT16: {
                    uint16_t x = 0; memcpy(&x, ep, sizeof(x));
                    ew = snprintf(eb, sizeof(eb), "%u", (unsigned int)x);
                    break;
                }
                case JS_TYPED_ARRAY_INT16: {
                    int16_t x = 0; memcpy(&x, ep, sizeof(x));
                    ew = snprintf(eb, sizeof(eb), "%d", (int)x);
                    break;
                }
                case JS_TYPED_ARRAY_UINT32: {
                    uint32_t x = 0; memcpy(&x, ep, sizeof(x));
                    ew = snprintf(eb, sizeof(eb), "%u", (unsigned int)x);
                    break;
                }
                case JS_TYPED_ARRAY_INT32: {
                    int32_t x = 0; memcpy(&x, ep, sizeof(x));
                    ew = snprintf(eb, sizeof(eb), "%d", (int)x);
                    break;
                }
                case JS_TYPED_ARRAY_FLOAT32: {
                    float x = 0.0f; memcpy(&x, ep, sizeof(x));
                    if (isnan(x)) { ib_str(b, "NaN"); break; }
                    if (isinf(x)) { ib_str(b, signbit(x) ? "-Infinity" : "Infinity"); break; }
                    ew = snprintf(eb, sizeof(eb), "%g", (double)x);
                    break;
                }
                case JS_TYPED_ARRAY_FLOAT64: {
                    double x = 0.0; memcpy(&x, ep, sizeof(x));
                    if (isnan(x)) { ib_str(b, "NaN"); break; }
                    if (isinf(x)) { ib_str(b, signbit(x) ? "-Infinity" : "Infinity"); break; }
                    ew = snprintf(eb, sizeof(eb), "%g", x);
                    break;
                }
                case JS_TYPED_ARRAY_BIG_INT64: {
                    int64_t x = 0; memcpy(&x, ep, sizeof(x));
                    ew = snprintf(eb, sizeof(eb), "%lldn", (long long)x);
                    break;
                }
                case JS_TYPED_ARRAY_BIG_UINT64: {
                    uint64_t x = 0; memcpy(&x, ep, sizeof(x));
                    ew = snprintf(eb, sizeof(eb), "%llun", (unsigned long long)x);
                    break;
                }
                default:
                    ew = snprintf(eb, sizeof(eb), "%u", (unsigned int)ep[0]);
                    break;
            }
            if (ew > 0) ib_append_snprintf_clamped(b, eb, sizeof(eb), ew);
        }
        if (count > lim) {
            char more[48];
            int mw = snprintf(more, sizeof(more), "%s... %zu more items", lim > 0 ? ", " : " ", count - lim);
            ib_append_snprintf_clamped(b, more, sizeof(more), mw);
        }
        if (count > 0) ib_str(b, " ]");
        else ib_ch(b, ']');
        JS_FreeValue(ctx, ab);
        return;
    }

    if (depth > b->max_depth || b->stack_len >= NODE_INSPECT_MAX_DEPTH) {
        ib_str(b, JS_IsArray(v) ? "[Array]" : "[Object]");
        return;
    }

    b->stack[b->stack_len++] = ptr;
    if (JS_IsArray(v)) {
        int64_t len = 0;
        if (JS_GetLength(ctx, v, &len) < 0) {
            clear_pending_exception(ctx);
            ib_str(b, "[Array]");
            b->stack_len--;
            return;
        }
        if (len <= 0) { ib_str(b, "[]"); b->stack_len--; return; }
        ib_str(b, "[ ");
        int64_t lim = len < b->max_array ? len : b->max_array;
        for (int64_t i = 0; i < lim && !b->oom && b->len < NODE_INSPECT_MAX_OUT; i++) {
            if (i > 0) ib_str(b, ", ");
            JSValue elem = JS_GetPropertyUint32(ctx, v, (uint32_t)i);
            if (JS_IsException(elem)) { clear_pending_exception(ctx); ib_str(b, "[Throws]"); }
            else { inspect_val(ctx, b, elem, depth + 1); JS_FreeValue(ctx, elem); }
        }
        if (len > lim && !b->oom) {
            char more[48];
            int w = snprintf(more, sizeof(more), ", ... %lld more items", (long long)(len - lim));
            ib_append_snprintf_clamped(b, more, sizeof(more), w);
        }
        ib_str(b, " ]");
    } else if (JS_IsMap(v) && wc && JS_IsFunction(ctx, wc->map_entries)) {
        JSValue sz_v = JS_GetPropertyStr(ctx, v, "size");
        uint32_t sz = 0;
        if (!JS_IsException(sz_v)) {
            if (JS_ToUint32(ctx, &sz, sz_v) != 0) clear_pending_exception(ctx);
            JS_FreeValue(ctx, sz_v);
        } else {
            clear_pending_exception(ctx);
        }
        char hdr[32]; int w = snprintf(hdr, sizeof(hdr), "Map(%u) {", (unsigned int)sz);
        ib_append_snprintf_clamped(b, hdr, sizeof(hdr), w);
        JSValue it = JS_Call(ctx, wc->map_entries, v, 0, NULL);
        if (!JS_IsException(it)) {
            JSValue next_fn = JS_GetPropertyStr(ctx, it, "next");
            if (!JS_IsException(next_fn) && JS_IsFunction(ctx, next_fn)) {
                int64_t cnt = 0;
                while (cnt < b->max_array && !b->oom && b->len < NODE_INSPECT_MAX_OUT) {
                    JSValue step = JS_Call(ctx, next_fn, it, 0, NULL);
                    if (JS_IsException(step)) { clear_pending_exception(ctx); break; }
                    JSValue dv = JS_GetPropertyStr(ctx, step, "done");
                    if (JS_IsException(dv)) { clear_pending_exception(ctx); JS_FreeValue(ctx, step); break; }
                    int done = JS_ToBool(ctx, dv); JS_FreeValue(ctx, dv);
                    if (done) { JS_FreeValue(ctx, step); break; }
                    JSValue pair = JS_GetPropertyStr(ctx, step, "value");
                    JS_FreeValue(ctx, step);
                    if (JS_IsException(pair)) { clear_pending_exception(ctx); break; }
                    JSValue mk = JS_GetPropertyUint32(ctx, pair, 0);
                    JSValue mv = JS_GetPropertyUint32(ctx, pair, 1);
                    JS_FreeValue(ctx, pair);
                    if (JS_IsException(mk) || JS_IsException(mv)) {
                        clear_pending_exception(ctx);
                        JS_FreeValue(ctx, mk); JS_FreeValue(ctx, mv);
                        break;
                    }
                    ib_str(b, cnt == 0 ? " " : ", ");
                    inspect_val(ctx, b, mk, depth + 1);
                    ib_str(b, " => ");
                    inspect_val(ctx, b, mv, depth + 1);
                    JS_FreeValue(ctx, mk); JS_FreeValue(ctx, mv);
                    cnt++;
                }
                if (cnt > 0) ib_ch(b, ' ');
            } else {
                clear_pending_exception(ctx);
            }
            JS_FreeValue(ctx, next_fn);
            JS_FreeValue(ctx, it);
        } else clear_pending_exception(ctx);
        ib_ch(b, '}');
    } else if (JS_IsSet(v) && wc && JS_IsFunction(ctx, wc->set_values)) {
        JSValue sz_v = JS_GetPropertyStr(ctx, v, "size");
        uint32_t sz = 0;
        if (!JS_IsException(sz_v)) {
            if (JS_ToUint32(ctx, &sz, sz_v) != 0) clear_pending_exception(ctx);
            JS_FreeValue(ctx, sz_v);
        } else {
            clear_pending_exception(ctx);
        }
        char hdr[32]; int w = snprintf(hdr, sizeof(hdr), "Set(%u) {", (unsigned int)sz);
        ib_append_snprintf_clamped(b, hdr, sizeof(hdr), w);
        JSValue it = JS_Call(ctx, wc->set_values, v, 0, NULL);
        if (!JS_IsException(it)) {
            JSValue next_fn = JS_GetPropertyStr(ctx, it, "next");
            if (!JS_IsException(next_fn) && JS_IsFunction(ctx, next_fn)) {
                int64_t cnt = 0;
                while (cnt < b->max_array && !b->oom && b->len < NODE_INSPECT_MAX_OUT) {
                    JSValue step = JS_Call(ctx, next_fn, it, 0, NULL);
                    if (JS_IsException(step)) { clear_pending_exception(ctx); break; }
                    JSValue dv = JS_GetPropertyStr(ctx, step, "done");
                    if (JS_IsException(dv)) { clear_pending_exception(ctx); JS_FreeValue(ctx, step); break; }
                    int done = JS_ToBool(ctx, dv); JS_FreeValue(ctx, dv);
                    if (done) { JS_FreeValue(ctx, step); break; }
                    JSValue item = JS_GetPropertyStr(ctx, step, "value");
                    JS_FreeValue(ctx, step);
                    if (JS_IsException(item)) { clear_pending_exception(ctx); break; }
                    ib_str(b, cnt == 0 ? " " : ", ");
                    inspect_val(ctx, b, item, depth + 1);
                    JS_FreeValue(ctx, item);
                    cnt++;
                }
                if (cnt > 0) ib_ch(b, ' ');
            } else {
                clear_pending_exception(ctx);
            }
            JS_FreeValue(ctx, next_fn);
            JS_FreeValue(ctx, it);
        } else clear_pending_exception(ctx);
        ib_ch(b, '}');
    } else {
        JSPropertyEnum *tab = NULL;
        uint32_t count = 0;
        if (JS_GetOwnPropertyNames(ctx, &tab, &count, v, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0) {
            clear_pending_exception(ctx);
            ib_str(b, "[Object]");
            b->stack_len--;
            return;
        }
        if (count == 0) { JS_FreePropertyEnum(ctx, tab, count); ib_str(b, "{}"); b->stack_len--; return; }
        ib_str(b, "{ ");
        for (uint32_t i = 0; i < count && !b->oom && b->len < NODE_INSPECT_MAX_OUT; i++) {
            if (i > 0) ib_str(b, ", ");
            size_t kl = 0;
            const char *ks = JS_AtomToCStringLen(ctx, &kl, tab[i].atom);
            if (ks) { ib_append(b, ks, kl); JS_FreeCString(ctx, ks); }
            else clear_pending_exception(ctx);
            ib_str(b, ": ");
            JSValue pv = JS_GetProperty(ctx, v, tab[i].atom);
            if (JS_IsException(pv)) { clear_pending_exception(ctx); ib_str(b, "[Throws]"); }
            else { inspect_val(ctx, b, pv, depth + 1); JS_FreeValue(ctx, pv); }
        }
        JS_FreePropertyEnum(ctx, tab, count);
        ib_str(b, " }");
    }
    b->stack_len--;
}

static void apply_inspect_opts_obj(JSContext *ctx, InspBuf *b, JSValueConst opts) {
    if (JS_IsUndefined(opts) || JS_IsNull(opts) || !is_obj_or_fn(ctx, opts)) return;

    JSValue dv = JS_GetPropertyStr(ctx, opts, "depth");
    if (!JS_IsException(dv) && !JS_IsUndefined(dv)) {
        if (JS_IsNull(dv)) {
            b->max_depth = (int64_t)NODE_INSPECT_MAX_DEPTH;
        } else {
            double d = 0.0;
            if (JS_ToFloat64(ctx, &d, dv) == 0) {
                if (isnan(d)) {
                    b->max_depth = 2;
                } else if (isinf(d)) {
                    b->max_depth = d > 0.0 ? (int64_t)NODE_INSPECT_MAX_DEPTH : -1;
                } else if (d >= (double)NODE_INSPECT_MAX_DEPTH) {
                    b->max_depth = (int64_t)NODE_INSPECT_MAX_DEPTH;
                } else if (d < 0.0) {
                    b->max_depth = -1;
                } else {
                    b->max_depth = (int64_t)d;
                }
            } else {
                clear_pending_exception(ctx);
            }
        }
    } else {
        clear_pending_exception(ctx);
    }
    JS_FreeValue(ctx, dv);

    JSValue mv = JS_GetPropertyStr(ctx, opts, "maxArrayLength");
    if (!JS_IsException(mv) && !JS_IsUndefined(mv)) {
        if (JS_IsNull(mv)) {
            b->max_array = INT64_MAX;
        } else {
            int64_t ma = 100;
            if (JS_ToInt64(ctx, &ma, mv) == 0) {
                if (ma >= 0) b->max_array = ma;
            } else {
                clear_pending_exception(ctx);
            }
        }
    } else {
        clear_pending_exception(ctx);
    }
    JS_FreeValue(ctx, mv);

    JSValue ci = JS_GetPropertyStr(ctx, opts, "customInspect");
    if (!JS_IsException(ci) && !JS_IsUndefined(ci)) {
        b->custom_inspect = JS_ToBool(ctx, ci) ? 1u : 0u;
    } else {
        clear_pending_exception(ctx);
    }
    JS_FreeValue(ctx, ci);
}

static JSValue inspect_with_opts(JSContext *ctx, JSValueConst val, JSValueConst opts) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (wc && wc->inspect_active_depth >= NODE_INSPECT_MAX_DEPTH) {
        return JS_NewString(ctx, "[Object]");
    }
    InspBuf b;
    memset(&b, 0, sizeof(b));
    b.max_depth = 2;
    b.max_array = 100;
    b.custom_inspect = 1u;
    if (wc && !JS_IsUndefined(wc->util_inspect_default_opts)) {
        apply_inspect_opts_obj(ctx, &b, wc->util_inspect_default_opts);
    }
    apply_inspect_opts_obj(ctx, &b, opts);
    if (wc) wc->inspect_active_depth++;
    inspect_val(ctx, &b, val, 0);
    if (wc) wc->inspect_active_depth--;
    JSValue res = JS_NewStringLen(ctx, b.data ? b.data : "", b.len);
    free(b.data);
    return res;
}

static JSValue util_inspect_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_NewString(ctx, "undefined");
    return inspect_with_opts(ctx, argv[0], argc >= 2 ? argv[1] : JS_UNDEFINED);
}

static JSValue format_impl(JSContext *ctx, JSValueConst opts, int argc, JSValueConst *argv) {
    if (argc < 1) return JS_NewString(ctx, "");
    InspBuf b;
    memset(&b, 0, sizeof(b));
    b.max_depth = 2;
    b.max_array = 100;
    b.custom_inspect = 1u;

    int start_idx = 0;
    if (JS_IsString(argv[0]) && argc > 1) {
        size_t flen = 0;
        const char *fmt = JS_ToCStringLen(ctx, &flen, argv[0]);
        if (fmt) {
            int ai = 1;
            for (size_t i = 0; i < flen && !b.oom && b.len < NODE_INSPECT_MAX_OUT; i++) {
                if (fmt[i] == '%' && i + 1u < flen) {
                    char sp = fmt[i + 1u];
                    if (sp == '%') { ib_ch(&b, '%'); i++; continue; }
                    if (ai < argc && (sp == 's' || sp == 'd' || sp == 'i' || sp == 'f' ||
                                      sp == 'j' || sp == 'o' || sp == 'O' || sp == 'c')) {
                        i++;
                        JSValueConst a = argv[ai++];
                        if (sp == 'c') continue;
                        if (sp == 's') {
                            JSValue sv = JS_IsSymbol(a) ? sym_to_desc_string(ctx, a) : JS_ToString(ctx, a);
                            if (!JS_IsException(sv)) {
                                size_t sl = 0; const char *cs = JS_ToCStringLen(ctx, &sl, sv);
                                if (cs) { ib_append(&b, cs, sl); JS_FreeCString(ctx, cs); }
                                else clear_pending_exception(ctx);
                                JS_FreeValue(ctx, sv);
                            } else clear_pending_exception(ctx);
                        } else if (sp == 'd' || sp == 'i') {
                            if (JS_IsBigInt(a)) {
                                JSValue sv = JS_ToString(ctx, a);
                                if (!JS_IsException(sv)) {
                                    size_t sl = 0; const char *cs = JS_ToCStringLen(ctx, &sl, sv);
                                    if (cs) { ib_append(&b, cs, sl); ib_ch(&b, 'n'); JS_FreeCString(ctx, cs); }
                                    else clear_pending_exception(ctx);
                                    JS_FreeValue(ctx, sv);
                                } else clear_pending_exception(ctx);
                            } else {
                                double d = 0.0;
                                if (!JS_IsSymbol(a) && JS_ToFloat64(ctx, &d, a) == 0) {
                                    if (isnan(d)) {
                                        ib_str(&b, "NaN");
                                    } else if (isinf(d)) {
                                        if (sp == 'i') ib_str(&b, "NaN");
                                        else ib_str(&b, signbit(d) ? "-Infinity" : "Infinity");
                                    } else {
                                        char num[384];
                                        int nw = snprintf(num, sizeof(num), "%.0f", trunc(d));
                                        ib_append_snprintf_clamped(&b, num, sizeof(num), nw);
                                    }
                                } else {
                                    clear_pending_exception(ctx);
                                    ib_str(&b, "NaN");
                                }
                            }
                        } else if (sp == 'f') {
                            double d = 0.0;
                            if (!JS_IsSymbol(a) && JS_ToFloat64(ctx, &d, a) == 0) {
                                if (isnan(d)) {
                                    ib_str(&b, "NaN");
                                } else if (isinf(d)) {
                                    ib_str(&b, signbit(d) ? "-Infinity" : "Infinity");
                                } else {
                                    char num[64];
                                    int nw = snprintf(num, sizeof(num), "%g", d);
                                    ib_append_snprintf_clamped(&b, num, sizeof(num), nw);
                                }
                            } else {
                                clear_pending_exception(ctx);
                                ib_str(&b, "NaN");
                            }
                        } else if (sp == 'j') {
                            JSValue j = JS_JSONStringify(ctx, a, JS_UNDEFINED, JS_UNDEFINED);
                            if (JS_IsException(j)) {
                                clear_pending_exception(ctx);
                                ib_str(&b, "[Circular]");
                            } else if (JS_IsString(j)) {
                                size_t jl = 0; const char *js = JS_ToCStringLen(ctx, &jl, j);
                                if (js) { ib_append(&b, js, jl); JS_FreeCString(ctx, js); }
                                else clear_pending_exception(ctx);
                                JS_FreeValue(ctx, j);
                            } else {
                                JS_FreeValue(ctx, j);
                                ib_str(&b, "undefined");
                            }
                        } else {
                            JSValue iv = inspect_with_opts(ctx, a, opts);
                            if (!JS_IsException(iv)) {
                                size_t il = 0; const char *is = JS_ToCStringLen(ctx, &il, iv);
                                if (is) { ib_append(&b, is, il); JS_FreeCString(ctx, is); }
                                else clear_pending_exception(ctx);
                                JS_FreeValue(ctx, iv);
                            } else {
                                clear_pending_exception(ctx);
                            }
                        }
                        continue;
                    }
                }
                ib_ch(&b, fmt[i]);
            }
            JS_FreeCString(ctx, fmt);
            start_idx = ai;
        } else {
            clear_pending_exception(ctx);
        }
    }
    for (int i = start_idx; i < argc && !b.oom && b.len < NODE_INSPECT_MAX_OUT; i++) {
        if (i > start_idx || start_idx > 0) ib_ch(&b, ' ');
        if (JS_IsString(argv[i])) {
            size_t sl = 0; const char *cs = JS_ToCStringLen(ctx, &sl, argv[i]);
            if (cs) { ib_append(&b, cs, sl); JS_FreeCString(ctx, cs); }
            else clear_pending_exception(ctx);
        } else {
            JSValue iv = inspect_with_opts(ctx, argv[i], opts);
            if (!JS_IsException(iv)) {
                size_t il = 0; const char *is = JS_ToCStringLen(ctx, &il, iv);
                if (is) { ib_append(&b, is, il); JS_FreeCString(ctx, is); }
                else clear_pending_exception(ctx);
                JS_FreeValue(ctx, iv);
            } else {
                clear_pending_exception(ctx);
            }
        }
    }
    JSValue res = JS_NewStringLen(ctx, b.data ? b.data : "", b.len);
    free(b.data);
    return res;
}

static JSValue util_format(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    return format_impl(ctx, JS_UNDEFINED, argc, argv);
}
static JSValue util_format_with_opts(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (argc < 1) return JS_NewString(ctx, "");
    return format_impl(ctx, argv[0], argc - 1, argv + 1);
}

/* ---- util.types ---- */

static JSValue types_is_date(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_IsDate(argv[0]));
}
static JSValue types_is_regexp(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_IsRegExp(argv[0]));
}
static JSValue types_is_map(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_IsMap(argv[0]));
}
static JSValue types_is_set(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_IsSet(argv[0]));
}
static JSValue types_is_promise(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_IsPromise(argv[0]));
}
static JSValue types_is_ab(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_IsArrayBuffer(argv[0]));
}
static JSValue types_is_sab(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    return JS_NewBool(ctx, argc >= 1 && wc && wc->cid_sab != 0 && JS_IsObject(argv[0]) && JS_GetClassID(argv[0]) == wc->cid_sab);
}
static JSValue types_is_any_ab(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    bool ok = argc >= 1 && (JS_IsArrayBuffer(argv[0]) || (wc && wc->cid_sab != 0 && JS_IsObject(argv[0]) && JS_GetClassID(argv[0]) == wc->cid_sab));
    return JS_NewBool(ctx, ok);
}
static JSValue types_is_dv(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_IsDataView(argv[0]));
}
static JSValue types_is_ta(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_GetTypedArrayType(argv[0]) >= 0);
}
static JSValue types_is_abv(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && (JS_IsDataView(argv[0]) || JS_GetTypedArrayType(argv[0]) >= 0));
}
static JSValue types_is_ta_kind(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_GetTypedArrayType(argv[0]) == magic);
}
static JSValue types_is_err(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_IsError(argv[0]));
}
static JSValue types_is_proxy(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && JS_IsProxy(argv[0]));
}
static JSValue types_is_crypto_key(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return JS_NewBool(ctx, argc >= 1 && jam_web_crypto_is_key(ctx, argv[0]));
}
static JSValue types_is_boxed(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    (void)this_val;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (argc < 1 || !wc || !JS_IsObject(argv[0])) return JS_NewBool(ctx, 0);
    JSClassID cid = JS_GetClassID(argv[0]);
    bool b = (wc->cid_boolean && cid == wc->cid_boolean);
    bool n = (wc->cid_number && cid == wc->cid_number);
    bool s = (wc->cid_string && cid == wc->cid_string);
    bool bi = (wc->cid_bigint && cid == wc->cid_bigint);
    if (magic == 1) return JS_NewBool(ctx, b);
    if (magic == 2) return JS_NewBool(ctx, n);
    if (magic == 3) return JS_NewBool(ctx, s);
    if (magic == 4) return JS_NewBool(ctx, bi);
    return JS_NewBool(ctx, b || n || s || bi);
}

static JSValue build_util_types(JSContext *ctx) {
    static const JSCFunctionListEntry kTypes[] = {
        JS_CFUNC_DEF("isDate", 1, types_is_date),
        JS_CFUNC_DEF("isRegExp", 1, types_is_regexp),
        JS_CFUNC_DEF("isMap", 1, types_is_map),
        JS_CFUNC_DEF("isSet", 1, types_is_set),
        JS_CFUNC_DEF("isPromise", 1, types_is_promise),
        JS_CFUNC_DEF("isArrayBuffer", 1, types_is_ab),
        JS_CFUNC_DEF("isSharedArrayBuffer", 1, types_is_sab),
        JS_CFUNC_DEF("isAnyArrayBuffer", 1, types_is_any_ab),
        JS_CFUNC_DEF("isDataView", 1, types_is_dv),
        JS_CFUNC_DEF("isTypedArray", 1, types_is_ta),
        JS_CFUNC_DEF("isArrayBufferView", 1, types_is_abv),
        JS_CFUNC_MAGIC_DEF("isUint8ClampedArray", 1, types_is_ta_kind, JS_TYPED_ARRAY_UINT8C),
        JS_CFUNC_MAGIC_DEF("isInt8Array", 1, types_is_ta_kind, JS_TYPED_ARRAY_INT8),
        JS_CFUNC_MAGIC_DEF("isUint8Array", 1, types_is_ta_kind, JS_TYPED_ARRAY_UINT8),
        JS_CFUNC_MAGIC_DEF("isInt16Array", 1, types_is_ta_kind, JS_TYPED_ARRAY_INT16),
        JS_CFUNC_MAGIC_DEF("isUint16Array", 1, types_is_ta_kind, JS_TYPED_ARRAY_UINT16),
        JS_CFUNC_MAGIC_DEF("isInt32Array", 1, types_is_ta_kind, JS_TYPED_ARRAY_INT32),
        JS_CFUNC_MAGIC_DEF("isUint32Array", 1, types_is_ta_kind, JS_TYPED_ARRAY_UINT32),
        JS_CFUNC_MAGIC_DEF("isBigInt64Array", 1, types_is_ta_kind, JS_TYPED_ARRAY_BIG_INT64),
        JS_CFUNC_MAGIC_DEF("isBigUint64Array", 1, types_is_ta_kind, JS_TYPED_ARRAY_BIG_UINT64),
        JS_CFUNC_MAGIC_DEF("isFloat32Array", 1, types_is_ta_kind, JS_TYPED_ARRAY_FLOAT32),
        JS_CFUNC_MAGIC_DEF("isFloat64Array", 1, types_is_ta_kind, JS_TYPED_ARRAY_FLOAT64),
        JS_CFUNC_DEF("isNativeError", 1, types_is_err),
        JS_CFUNC_DEF("isProxy", 1, types_is_proxy),
        JS_CFUNC_DEF("isCryptoKey", 1, types_is_crypto_key),
        JS_CFUNC_MAGIC_DEF("isBoxedPrimitive", 1, types_is_boxed, 0),
        JS_CFUNC_MAGIC_DEF("isBooleanObject", 1, types_is_boxed, 1),
        JS_CFUNC_MAGIC_DEF("isNumberObject", 1, types_is_boxed, 2),
        JS_CFUNC_MAGIC_DEF("isStringObject", 1, types_is_boxed, 3),
        JS_CFUNC_MAGIC_DEF("isBigIntObject", 1, types_is_boxed, 4),
    };
    JSValue obj = JS_NewObject(ctx);
    if (!JS_IsException(obj)) {
        (void)JS_SetPropertyFunctionList(ctx, obj, kTypes, (int)(sizeof(kTypes) / sizeof(kTypes[0])));
    }
    return obj;
}

static int init_node_util_module(JSContext *ctx, JSModuleDef *m) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) return -1;
    JSValue te = jam_web_get_cached_global(ctx, GID_TEXT_ENCODER);
    JSValue td = jam_web_get_cached_global(ctx, GID_TEXT_DECODER);
    JSValue promisify_fn = JS_NewCFunction(ctx, util_promisify, "promisify", 1);
    JSValue callbackify_fn = JS_NewCFunction(ctx, util_callbackify, "callbackify", 1);
    JSValue inspect_fn = JS_NewCFunction(ctx, util_inspect_fn, "inspect", 1);
    JSValue def_opts = JS_NewObject(ctx);
    JSValue format_fn = JS_NewCFunction(ctx, util_format, "format", 0);
    JSValue format_opts_fn = JS_NewCFunction(ctx, util_format_with_opts, "formatWithOptions", 1);
    JSValue inherits_fn = JS_NewCFunction(ctx, util_inherits, "inherits", 2);
    JSValue deprecate_fn = JS_NewCFunction(ctx, util_deprecate, "deprecate", 2);
    JSValue strip_vt_fn = JS_NewCFunction(ctx, util_strip_vt, "stripVTControlCharacters", 1);
    JSValue types_obj = build_util_types(ctx);
    JSValue def = JS_NewObject(ctx);

    if (JS_IsException(te) || JS_IsException(td) || JS_IsException(promisify_fn) ||
        JS_IsException(callbackify_fn) || JS_IsException(inspect_fn) || JS_IsException(def_opts) ||
        JS_IsException(format_fn) || JS_IsException(format_opts_fn) || JS_IsException(inherits_fn) ||
        JS_IsException(deprecate_fn) || JS_IsException(strip_vt_fn) || JS_IsException(types_obj) ||
        JS_IsException(def)) {
        JS_FreeValue(ctx, te);
        JS_FreeValue(ctx, td);
        JS_FreeValue(ctx, promisify_fn);
        JS_FreeValue(ctx, callbackify_fn);
        JS_FreeValue(ctx, inspect_fn);
        JS_FreeValue(ctx, def_opts);
        JS_FreeValue(ctx, format_fn);
        JS_FreeValue(ctx, format_opts_fn);
        JS_FreeValue(ctx, inherits_fn);
        JS_FreeValue(ctx, deprecate_fn);
        JS_FreeValue(ctx, strip_vt_fn);
        JS_FreeValue(ctx, types_obj);
        JS_FreeValue(ctx, def);
        return -1;
    }

    (void)JS_DefinePropertyValueStr(ctx, promisify_fn, "custom",
        JS_DupValue(ctx, wc->sym_promisify_custom), JS_PROP_ENUMERABLE);
    (void)JS_DefinePropertyValueStr(ctx, inspect_fn, "custom",
        JS_DupValue(ctx, wc->sym_inspect_custom), JS_PROP_ENUMERABLE);
    (void)JS_DefinePropertyValueStr(ctx, def_opts, "depth", JS_NewInt32(ctx, 2), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def_opts, "maxArrayLength", JS_NewInt32(ctx, 100), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def_opts, "customInspect", JS_NewBool(ctx, 1), JS_PROP_C_W_E);
    JS_FreeValue(ctx, wc->util_inspect_default_opts);
    wc->util_inspect_default_opts = JS_DupValue(ctx, def_opts);
    (void)JS_DefinePropertyValueStr(ctx, inspect_fn, "defaultOptions", def_opts, JS_PROP_C_W_E);

    (void)JS_DefinePropertyValueStr(ctx, def, "promisify", JS_DupValue(ctx, promisify_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "callbackify", JS_DupValue(ctx, callbackify_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "TextEncoder", JS_DupValue(ctx, te), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "TextDecoder", JS_DupValue(ctx, td), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "inspect", JS_DupValue(ctx, inspect_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "format", JS_DupValue(ctx, format_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "formatWithOptions", JS_DupValue(ctx, format_opts_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "inherits", JS_DupValue(ctx, inherits_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "deprecate", JS_DupValue(ctx, deprecate_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "stripVTControlCharacters", JS_DupValue(ctx, strip_vt_fn), JS_PROP_C_W_E);
    (void)JS_DefinePropertyValueStr(ctx, def, "types", JS_DupValue(ctx, types_obj), JS_PROP_C_W_E);

    if (set_export_checked(ctx, m, "default", def) < 0 ||
        set_export_checked(ctx, m, "promisify", promisify_fn) < 0 ||
        set_export_checked(ctx, m, "callbackify", callbackify_fn) < 0 ||
        set_export_checked(ctx, m, "TextEncoder", te) < 0 ||
        set_export_checked(ctx, m, "TextDecoder", td) < 0 ||
        set_export_checked(ctx, m, "inspect", inspect_fn) < 0 ||
        set_export_checked(ctx, m, "format", format_fn) < 0 ||
        set_export_checked(ctx, m, "formatWithOptions", format_opts_fn) < 0 ||
        set_export_checked(ctx, m, "inherits", inherits_fn) < 0 ||
        set_export_checked(ctx, m, "deprecate", deprecate_fn) < 0 ||
        set_export_checked(ctx, m, "stripVTControlCharacters", strip_vt_fn) < 0 ||
        set_export_checked(ctx, m, "types", types_obj) < 0) {
        return -1;
    }
    return 0;
}

static JSModuleDef *create_builtin_module(
    JSContext *ctx,
    const char *name,
    JSModuleInitFunc *init_fn,
    const char *const *exports,
    size_t export_count
) {
    JSModuleDef *m = JS_NewCModule(ctx, name, init_fn);
    if (!m) return NULL;
    for (size_t i = 0; i < export_count; i++) {
        if (JS_AddModuleExport(ctx, m, exports[i]) < 0) {
            return NULL;
        }
    }
    return m;
}

JSModuleDef *jam_web_node_module_loader(JSContext *ctx, const char *module_name, void *opaque) {
    (void)opaque;
    if (!module_name) return NULL;
    if (strcmp(module_name, "node:events") == 0) {
        static const char *const kExp[] = {
            "default", "EventEmitter", "once", "listenerCount", "getEventListeners",
            "setMaxListeners", "addAbortListener", "errorMonitor", "captureRejectionSymbol",
            "defaultMaxListeners",
        };
        return create_builtin_module(ctx, module_name, init_node_events_module, kExp, sizeof(kExp) / sizeof(kExp[0]));
    }
    if (strcmp(module_name, "node:buffer") == 0) {
        static const char *const kExp[] = {
            "default", "Buffer", "SlowBuffer", "INSPECT_MAX_BYTES",
            "kMaxLength", "kStringMaxLength", "constants", "atob", "btoa",
        };
        return create_builtin_module(ctx, module_name, init_node_buffer_module, kExp, sizeof(kExp) / sizeof(kExp[0]));
    }
    if (strcmp(module_name, "node:util") == 0) {
        static const char *const kExp[] = {
            "default", "promisify", "callbackify", "TextEncoder", "TextDecoder",
            "inspect", "format", "formatWithOptions", "inherits", "deprecate",
            "stripVTControlCharacters", "types",
        };
        return create_builtin_module(ctx, module_name, init_node_util_module, kExp, sizeof(kExp) / sizeof(kExp[0]));
    }
    JS_ThrowReferenceError(ctx, "Cannot find module '%s'", module_name);
    return NULL;
}

JSModuleDef *jam_web_node_module_loader2(
    JSContext *ctx,
    const char *module_name,
    void *opaque,
    JSValueConst attributes
) {
    if (jam_web_node_check_import_attrs(ctx, opaque, attributes) < 0) {
        return NULL;
    }
    return jam_web_node_module_loader(ctx, module_name, opaque);
}
