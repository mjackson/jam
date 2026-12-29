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
           strcmp(name, "node:buffer") == 0 ||
           strcmp(name, "node:test") == 0;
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
        clear_pending_exception(ctx);
        return 0u;
    }
    uint32_t len = 0u;
    if (JS_ToUint32(ctx, &len, lv) < 0) {
        clear_pending_exception(ctx);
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
    if (JS_IsException(v)) { clear_pending_exception(ctx); return false; }
    int b = JS_ToBool(ctx, v);
    JS_FreeValue(ctx, v);
    return b > 0;
}

static uint32_t nt_get_u32_prop(JSContext *ctx, JSValueConst obj, const char *name) {
    if (!JS_IsObject(obj)) return 0u;
    JSValue v = JS_GetPropertyStr(ctx, obj, name);
    if (JS_IsException(v)) { clear_pending_exception(ctx); return 0u; }
    uint32_t n = 0u;
    if (JS_ToUint32(ctx, &n, v) < 0) { clear_pending_exception(ctx); n = 0u; }
    JS_FreeValue(ctx, v);
    return n;
}

static bool nt_is_thenable(JSContext *ctx, JSValueConst v) {
    if (!is_obj_or_fn(ctx, v)) return false;
    JSValue then_fn = JS_GetPropertyStr(ctx, v, "then");
    if (JS_IsException(then_fn)) {
        clear_pending_exception(ctx);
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
    if (JS_IsException(tag)) { clear_pending_exception(ctx); return false; }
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
        clear_pending_exception(ctx);
        JS_FreeValue(ctx, test_fn);
        return false;
    }
    JSValue res = JS_Call(ctx, test_fn, re, 1, &str_val);
    JS_FreeValue(ctx, test_fn);
    if (JS_IsException(res)) {
        clear_pending_exception(ctx);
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
        clear_pending_exception(ctx);
        return false;
    }
    if ((JS_IsString(a) && JS_IsNumber(b)) || (JS_IsNumber(a) && JS_IsString(b))) {
        double da = 0.0, db = 0.0;
        if (JS_ToFloat64(ctx, &da, a) == 0 && JS_ToFloat64(ctx, &db, b) == 0) {
            return da == db;
        }
        clear_pending_exception(ctx);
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
        clear_pending_exception(ctx);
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
                clear_pending_exception(ctx);
                return false;
            }
            return la == 0u || memcmp(ba, bb, la) == 0;
        }
        clear_pending_exception(ctx);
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
                clear_pending_exception(ctx);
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
            clear_pending_exception(ctx);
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
            clear_pending_exception(ctx);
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
        clear_pending_exception(ctx);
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
        clear_pending_exception(ctx);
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
        clear_pending_exception(ctx);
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
        clear_pending_exception(ctx);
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
        if (JS_IsException(*out_name)) { clear_pending_exception(ctx); *out_name = JS_NewString(ctx, "<anonymous>"); }
    } else if (argc >= 1 && JS_IsObject(argv[0])) {
        *out_opts = JS_DupValue(ctx, argv[0]);
        if (argc >= 2 && JS_IsFunction(ctx, argv[1])) {
            *out_fn = JS_DupValue(ctx, argv[1]);
            *out_name = JS_GetPropertyStr(ctx, argv[1], "name");
            if (JS_IsException(*out_name)) { clear_pending_exception(ctx); *out_name = JS_NewString(ctx, "<anonymous>"); }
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
        clear_pending_exception(ctx);
        has_plan = false;
    }
    clear_pending_exception(ctx);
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
        clear_pending_exception(ctx);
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
            clear_pending_exception(ctx);
            ac = JS_UNDEFINED;
        }
    }
    clear_pending_exception(ctx);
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
            clear_pending_exception(ctx);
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
            clear_pending_exception(ctx);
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
    if (JS_IsException(resolved)) { clear_pending_exception(ctx); return; }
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

static int init_node_test_module(JSContext *ctx, JSModuleDef *m) {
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

    if (set_export_checked(ctx, m, "default", JS_DupValue(ctx, test_fn)) < 0 ||
        set_export_checked(ctx, m, "test", test_fn) < 0 ||
        set_export_checked(ctx, m, "describe", describe_fn) < 0 ||
        set_export_checked(ctx, m, "suite", suite_fn) < 0 ||
        set_export_checked(ctx, m, "it", it_fn) < 0 ||
        set_export_checked(ctx, m, "before", before_fn) < 0 ||
        set_export_checked(ctx, m, "after", after_fn) < 0 ||
        set_export_checked(ctx, m, "beforeEach", before_each_fn) < 0 ||
        set_export_checked(ctx, m, "afterEach", after_each_fn) < 0 ||
        set_export_checked(ctx, m, "mock", mock_obj) < 0 ||
        set_export_checked(ctx, m, "run", run_fn) < 0) {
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
    if (strcmp(module_name, "node:test") == 0) {
        static const char *const kExp[] = {
            "default", "test", "describe", "suite", "it",
            "before", "after", "beforeEach", "afterEach",
            "mock", "run",
        };
        return create_builtin_module(ctx, module_name, init_node_test_module, kExp, sizeof(kExp) / sizeof(kExp[0]));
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
