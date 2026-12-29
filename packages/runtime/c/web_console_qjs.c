#include "web_qjs_internal.h"

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- WHATWG Console Standard (pull-drained via jam_qjs_push_log -> IPC OP_LOG) ---- */

#define CON_MAX_MSG    4096u
#define CON_MAX_DEPTH  4u
#define CON_MAX_KEYS   64u
#define CON_MAX_LABELS 128u

enum {
    CON_LVL_LOG = 0,
    CON_LVL_INFO = 1,
    CON_LVL_WARN = 2,
    CON_LVL_ERROR = 3,
    CON_LVL_DEBUG = 4,
};

typedef struct ConLabelCount {
    char *label;
    uint32_t count;
} ConLabelCount;

typedef struct ConLabelTimer {
    char *label;
    double start_ms;
} ConLabelTimer;

typedef struct ConsoleState {
    ConLabelCount *counts;
    size_t count_len;
    size_t count_cap;
    ConLabelTimer *timers;
    size_t timer_len;
    size_t timer_cap;
    uint32_t group_depth;
} ConsoleState;

void *jam_web_console_state_new(void) {
    return calloc(1, sizeof(ConsoleState));
}

void jam_web_console_state_free(void *ptr) {
    ConsoleState *st = (ConsoleState *)ptr;
    if (!st) return;
    for (size_t i = 0; i < st->count_len; i++) free(st->counts[i].label);
    free(st->counts);
    for (size_t i = 0; i < st->timer_len; i++) free(st->timers[i].label);
    free(st->timers);
    free(st);
}

typedef struct ConBuf {
    char data[CON_MAX_MSG + 1u];
    size_t len;
} ConBuf;

static void cb_append(ConBuf *b, const char *s, size_t n) {
    if (b->len >= CON_MAX_MSG || n == 0) return;
    size_t avail = CON_MAX_MSG - b->len;
    size_t take = n < avail ? n : avail;
    memcpy(b->data + b->len, s, take);
    b->len += take;
    b->data[b->len] = '\0';
}

static void cb_append_str(ConBuf *b, const char *s) {
    cb_append(b, s, strlen(s));
}

static void cb_append_ch(ConBuf *b, char c) {
    cb_append(b, &c, 1u);
}

static void format_js_val(JSContext *ctx, ConBuf *b, JSValueConst v, uint32_t depth, bool quote_str) {
    if (b->len >= CON_MAX_MSG) return;
    if (JS_IsUndefined(v)) { cb_append_str(b, "undefined"); return; }
    if (JS_IsNull(v))      { cb_append_str(b, "null"); return; }
    if (JS_IsBool(v))      { cb_append_str(b, JS_ToBool(ctx, v) ? "true" : "false"); return; }
    if (JS_IsNumber(v)) {
        double d = 0.0;
        if (JS_ToFloat64(ctx, &d, v) == 0 && d == 0.0 && signbit(d)) {
            cb_append_str(b, "-0");
            return;
        }
        JSValue sv = JS_ToString(ctx, v);
        if (!JS_IsException(sv)) {
            size_t sl = 0;
            const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs) { cb_append(b, cs, sl); JS_FreeCString(ctx, cs); }
            JS_FreeValue(ctx, sv);
        } else {
            JS_FreeValue(ctx, JS_GetException(ctx));
        }
        return;
    }
    if (JS_IsBigInt(v)) {
        JSValue sv = JS_ToString(ctx, v);
        if (!JS_IsException(sv)) {
            size_t sl = 0;
            const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs) { cb_append(b, cs, sl); cb_append_ch(b, 'n'); JS_FreeCString(ctx, cs); }
            JS_FreeValue(ctx, sv);
        } else {
            JS_FreeValue(ctx, JS_GetException(ctx));
        }
        return;
    }
    if (JS_IsString(v)) {
        size_t sl = 0;
        const char *cs = JS_ToCStringLen(ctx, &sl, v);
        if (cs) {
            if (quote_str) cb_append_ch(b, '\'');
            cb_append(b, cs, sl);
            if (quote_str) cb_append_ch(b, '\'');
            JS_FreeCString(ctx, cs);
        }
        return;
    }
    if (JS_IsSymbol(v)) {
        JSValue sv = JS_ToString(ctx, v);
        if (!JS_IsException(sv)) {
            size_t sl = 0;
            const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs) { cb_append(b, cs, sl); JS_FreeCString(ctx, cs); }
            JS_FreeValue(ctx, sv);
        } else {
            JS_FreeValue(ctx, JS_GetException(ctx));
            cb_append_str(b, "Symbol()");
        }
        return;
    }
    if (JS_IsFunction(ctx, v)) {
        JSValue nv = JS_GetPropertyStr(ctx, v, "name");
        cb_append_str(b, "[Function");
        if (!JS_IsException(nv) && JS_IsString(nv)) {
            size_t nl = 0;
            const char *ns = JS_ToCStringLen(ctx, &nl, nv);
            if (ns && nl > 0) { cb_append_str(b, ": "); cb_append(b, ns, nl); }
            if (ns) JS_FreeCString(ctx, ns);
        } else if (JS_HasException(ctx)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
        }
        JS_FreeValue(ctx, nv);
        cb_append_ch(b, ']');
        return;
    }
    if (JS_IsError(v) || JS_IsDate(v) || JS_IsRegExp(v)) {
        JSValue sv = JS_ToString(ctx, v);
        if (!JS_IsException(sv)) {
            size_t sl = 0;
            const char *cs = JS_ToCStringLen(ctx, &sl, sv);
            if (cs) { cb_append(b, cs, sl); JS_FreeCString(ctx, cs); }
            JS_FreeValue(ctx, sv);
        } else {
            JS_FreeValue(ctx, JS_GetException(ctx));
            cb_append_str(b, "[Object]");
        }
        return;
    }
    if (depth >= CON_MAX_DEPTH) {
        cb_append_str(b, JS_IsArray(v) ? "[Array]" : "[Object]");
        return;
    }
    if (JS_IsArray(v)) {
        int64_t len = 0;
        (void)JS_GetLength(ctx, v, &len);
        cb_append_str(b, "[ ");
        int64_t limit = len > (int64_t)CON_MAX_KEYS ? (int64_t)CON_MAX_KEYS : len;
        for (int64_t i = 0; i < limit && b->len < CON_MAX_MSG; i++) {
            if (i > 0) cb_append_str(b, ", ");
            JSValue elem = JS_GetPropertyUint32(ctx, v, (uint32_t)i);
            if (JS_IsException(elem)) {
                JS_FreeValue(ctx, JS_GetException(ctx));
                cb_append_str(b, "[Throws]");
            } else {
                format_js_val(ctx, b, elem, depth + 1u, true);
                JS_FreeValue(ctx, elem);
            }
        }
        if (len > limit) cb_append_str(b, ", ...");
        cb_append_str(b, " ]");
        return;
    }
    if (JS_IsObject(v)) {
        JSPropertyEnum *tab = NULL;
        uint32_t count = 0;
        if (JS_GetOwnPropertyNames(ctx, &tab, &count, v, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0) {
            if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
            cb_append_str(b, "[Object]");
            return;
        }
        if (count == 0) {
            JS_FreePropertyEnum(ctx, tab, count);
            cb_append_str(b, "{}");
            return;
        }
        cb_append_str(b, "{ ");
        uint32_t limit = count > CON_MAX_KEYS ? CON_MAX_KEYS : count;
        for (uint32_t i = 0; i < limit && b->len < CON_MAX_MSG; i++) {
            if (i > 0) cb_append_str(b, ", ");
            size_t kl = 0;
            const char *ks = JS_AtomToCStringLen(ctx, &kl, tab[i].atom);
            if (ks) { cb_append(b, ks, kl); JS_FreeCString(ctx, ks); }
            cb_append_str(b, ": ");
            JSValue pv = JS_GetProperty(ctx, v, tab[i].atom);
            if (JS_IsException(pv)) {
                JS_FreeValue(ctx, JS_GetException(ctx));
                cb_append_str(b, "[Throws]");
            } else {
                format_js_val(ctx, b, pv, depth + 1u, true);
                JS_FreeValue(ctx, pv);
            }
        }
        if (count > limit) cb_append_str(b, ", ...");
        JS_FreePropertyEnum(ctx, tab, count);
        cb_append_str(b, " }");
        return;
    }
    cb_append_str(b, "[unknown]");
}

static void emit_formatted_args(JSContext *ctx, uint8_t level, const char *prefix, int argc, JSValueConst *argv) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    ConsoleState *st = wc ? (ConsoleState *)wc->console_state : NULL;
    ConBuf b;
    b.len = 0;
    b.data[0] = '\0';

    if (st && st->group_depth > 0) {
        uint32_t g = st->group_depth > 16u ? 16u : st->group_depth;
        for (uint32_t i = 0; i < g; i++) cb_append_str(&b, "  ");
    }
    if (prefix) {
        cb_append_str(&b, prefix);
        if (argc > 0) cb_append_str(&b, ": ");
    }

    int start_idx = 0;
    if (argc > 1 && JS_IsString(argv[0])) {
        size_t flen = 0;
        const char *fmt = JS_ToCStringLen(ctx, &flen, argv[0]);
        if (fmt) {
            int arg_i = 1;
            for (size_t i = 0; i < flen && b.len < CON_MAX_MSG; i++) {
                if (fmt[i] == '%' && i + 1u < flen) {
                    char spec = fmt[i + 1u];
                    if (spec == '%') {
                        cb_append_ch(&b, '%');
                        i++;
                        continue;
                    }
                    if (arg_i < argc && (spec == 's' || spec == 'd' || spec == 'i' ||
                                         spec == 'f' || spec == 'o' || spec == 'O' || spec == 'c')) {
                        i++;
                        JSValueConst a = argv[arg_i++];
                        if (spec == 'c') {
                            continue;
                        } else if (spec == 's') {
                            JSValue sv = JS_IsSymbol(a) ? JS_NewString(ctx, "Symbol()") : JS_ToString(ctx, a);
                            if (!JS_IsException(sv)) {
                                size_t sl = 0;
                                const char *cs = JS_ToCStringLen(ctx, &sl, sv);
                                if (cs) { cb_append(&b, cs, sl); JS_FreeCString(ctx, cs); }
                                JS_FreeValue(ctx, sv);
                            } else {
                                JS_FreeValue(ctx, JS_GetException(ctx));
                            }
                        } else if (spec == 'd' || spec == 'i') {
                            if (JS_IsSymbol(a)) {
                                cb_append_str(&b, "NaN");
                            } else {
                                double d = 0.0;
                                if (JS_ToFloat64(ctx, &d, a) == 0 && isfinite(d)) {
                                    char num[32];
                                    int nw = snprintf(num, sizeof(num), "%.0f", trunc(d));
                                    if (nw > 0) cb_append(&b, num, (size_t)nw);
                                } else {
                                    if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
                                    cb_append_str(&b, "NaN");
                                }
                            }
                        } else if (spec == 'f') {
                            if (JS_IsSymbol(a)) {
                                cb_append_str(&b, "NaN");
                            } else {
                                double d = 0.0;
                                if (JS_ToFloat64(ctx, &d, a) == 0) {
                                    char num[64];
                                    int nw = snprintf(num, sizeof(num), "%g", d);
                                    if (nw > 0) cb_append(&b, num, (size_t)nw);
                                } else {
                                    if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
                                    cb_append_str(&b, "NaN");
                                }
                            }
                        } else {
                            format_js_val(ctx, &b, a, 0u, false);
                        }
                        continue;
                    }
                }
                cb_append_ch(&b, fmt[i]);
            }
            JS_FreeCString(ctx, fmt);
            start_idx = arg_i;
        }
    }

    for (int i = start_idx; i < argc && b.len < CON_MAX_MSG; i++) {
        if (i > start_idx || start_idx > 0) cb_append_ch(&b, ' ');
        format_js_val(ctx, &b, argv[i], 0u, false);
    }

    jam_qjs_push_log(ctx, level, (const uint8_t *)b.data, b.len);
}

static int arg_to_label(JSContext *ctx, int argc, JSValueConst *argv, char **out_label) {
    *out_label = NULL;
    if (argc < 1 || JS_IsUndefined(argv[0])) {
        char *d = (char *)malloc(8u);
        if (d) memcpy(d, "default", 8u);
        *out_label = d;
        return 0;
    }
    JSValue sv = JS_ToString(ctx, argv[0]);
    if (JS_IsException(sv)) {
        return -1;
    }
    size_t len = 0;
    const char *cs = JS_ToCStringLen(ctx, &len, sv);
    char *out = NULL;
    if (cs) {
        size_t take = len > 256u ? 256u : len;
        out = (char *)malloc(take + 1u);
        if (out) { memcpy(out, cs, take); out[take] = '\0'; }
        JS_FreeCString(ctx, cs);
    }
    JS_FreeValue(ctx, sv);
    *out_label = out;
    return 0;
}

static JSValue con_log(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; emit_formatted_args(ctx, CON_LVL_LOG, NULL, argc, argv); return JS_UNDEFINED;
}
static JSValue con_info(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; emit_formatted_args(ctx, CON_LVL_INFO, NULL, argc, argv); return JS_UNDEFINED;
}
static JSValue con_warn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; emit_formatted_args(ctx, CON_LVL_WARN, NULL, argc, argv); return JS_UNDEFINED;
}
static JSValue con_error(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; emit_formatted_args(ctx, CON_LVL_ERROR, NULL, argc, argv); return JS_UNDEFINED;
}
static JSValue con_debug(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; emit_formatted_args(ctx, CON_LVL_DEBUG, NULL, argc, argv); return JS_UNDEFINED;
}
static JSValue con_assert(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    int cond = (argc >= 1) ? JS_ToBool(ctx, argv[0]) : 0;
    if (cond < 0) return JS_EXCEPTION;
    if (!cond) {
        emit_formatted_args(ctx, CON_LVL_ERROR, "Assertion failed", argc > 1 ? argc - 1 : 0, argc > 1 ? argv + 1 : argv);
    }
    return JS_UNDEFINED;
}
static JSValue con_count(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    ConsoleState *st = wc ? (ConsoleState *)wc->console_state : NULL;
    char *label = NULL;
    if (arg_to_label(ctx, argc, argv, &label) < 0) return JS_EXCEPTION;
    if (!st || !label) { free(label); return JS_UNDEFINED; }
    uint32_t val = 1u;
    bool found = false;
    const char *lbl = label;
    for (size_t i = 0; i < st->count_len; i++) {
        if (strcmp(st->counts[i].label, label) == 0) {
            st->counts[i].count += 1u;
            val = st->counts[i].count;
            lbl = st->counts[i].label;
            found = true;
            break;
        }
    }
    if (!found && st->count_len < CON_MAX_LABELS) {
        if (st->count_len == st->count_cap) {
            size_t ncap = st->count_cap == 0 ? 8u : st->count_cap * 2u;
            ConLabelCount *nc = (ConLabelCount *)realloc(st->counts, ncap * sizeof(ConLabelCount));
            if (nc) { st->counts = nc; st->count_cap = ncap; }
        }
        if (st->count_len < st->count_cap) {
            st->counts[st->count_len].label = label;
            st->counts[st->count_len].count = 1u;
            lbl = st->counts[st->count_len].label;
            st->count_len++;
            label = NULL;
        }
    }
    char msg[320];
    int n = snprintf(msg, sizeof(msg), "%s: %u", lbl, val);
    if (n > 0) jam_qjs_push_log(ctx, CON_LVL_LOG, (const uint8_t *)msg, (size_t)n < sizeof(msg) ? (size_t)n : sizeof(msg) - 1u);
    free(label);
    return JS_UNDEFINED;
}
static JSValue con_count_reset(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    ConsoleState *st = wc ? (ConsoleState *)wc->console_state : NULL;
    char *label = NULL;
    if (arg_to_label(ctx, argc, argv, &label) < 0) return JS_EXCEPTION;
    if (!st || !label) { free(label); return JS_UNDEFINED; }
    for (size_t i = 0; i < st->count_len; i++) {
        if (strcmp(st->counts[i].label, label) == 0) {
            free(st->counts[i].label);
            st->counts[i] = st->counts[--st->count_len];
            free(label);
            return JS_UNDEFINED;
        }
    }
    free(label);
    return JS_UNDEFINED;
}
static JSValue con_time(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    ConsoleState *st = wc ? (ConsoleState *)wc->console_state : NULL;
    char *label = NULL;
    if (arg_to_label(ctx, argc, argv, &label) < 0) return JS_EXCEPTION;
    if (!st || !label) { free(label); return JS_UNDEFINED; }
    for (size_t i = 0; i < st->timer_len; i++) {
        if (strcmp(st->timers[i].label, label) == 0) { free(label); return JS_UNDEFINED; }
    }
    if (st->timer_len < CON_MAX_LABELS) {
        if (st->timer_len == st->timer_cap) {
            size_t ncap = st->timer_cap == 0 ? 8u : st->timer_cap * 2u;
            ConLabelTimer *nt = (ConLabelTimer *)realloc(st->timers, ncap * sizeof(ConLabelTimer));
            if (nt) { st->timers = nt; st->timer_cap = ncap; }
        }
        if (st->timer_len < st->timer_cap) {
            st->timers[st->timer_len].label = label;
            st->timers[st->timer_len].start_ms = jam_web_perf_now_ms(ctx);
            st->timer_len++;
            label = NULL;
        }
    }
    free(label);
    return JS_UNDEFINED;
}
static JSValue con_time_emit(JSContext *ctx, int argc, JSValueConst *argv, bool remove) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    ConsoleState *st = wc ? (ConsoleState *)wc->console_state : NULL;
    char *label = NULL;
    if (arg_to_label(ctx, argc, argv, &label) < 0) return JS_EXCEPTION;
    if (!st || !label) { free(label); return JS_UNDEFINED; }
    for (size_t i = 0; i < st->timer_len; i++) {
        if (strcmp(st->timers[i].label, label) == 0) {
            double dur = jam_web_perf_now_ms(ctx) - st->timers[i].start_ms;
            if (dur < 0.0) dur = 0.0;
            char msg[320];
            int n = snprintf(msg, sizeof(msg), "%s: %.3f ms", label, dur);
            if (n > 0) jam_qjs_push_log(ctx, CON_LVL_LOG, (const uint8_t *)msg, (size_t)n < sizeof(msg) ? (size_t)n : sizeof(msg) - 1u);
            if (remove) {
                free(st->timers[i].label);
                st->timers[i] = st->timers[--st->timer_len];
            }
            free(label);
            return JS_UNDEFINED;
        }
    }
    free(label);
    return JS_UNDEFINED;
}
static JSValue con_time_log(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return con_time_emit(ctx, argc, argv, false);
}
static JSValue con_time_end(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; return con_time_emit(ctx, argc, argv, true);
}
static JSValue con_group(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    ConsoleState *st = wc ? (ConsoleState *)wc->console_state : NULL;
    if (argc > 0) emit_formatted_args(ctx, CON_LVL_LOG, NULL, argc, argv);
    if (st && st->group_depth < 64u) st->group_depth++;
    return JS_UNDEFINED;
}
static JSValue con_group_end(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val; (void)argc; (void)argv;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    ConsoleState *st = wc ? (ConsoleState *)wc->console_state : NULL;
    if (st && st->group_depth > 0u) st->group_depth--;
    return JS_UNDEFINED;
}
static JSValue con_trace(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    emit_formatted_args(ctx, CON_LVL_LOG, argc > 0 ? "Trace" : NULL, argc, argv);
    return JS_UNDEFINED;
}
static JSValue con_clear(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)ctx; (void)this_val; (void)argc; (void)argv;
    return JS_UNDEFINED;
}

JSValue jam_web_build_console(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    /* Console Standard §2: [[Prototype]] is an empty ordinary object inheriting from Object.prototype. */
    JSValue g = JS_GetGlobalObject(ctx);
    JSValue obj_c = JS_GetPropertyStr(ctx, g, "Object");
    JSValue obj_p = JS_GetPropertyStr(ctx, obj_c, "prototype");
    JS_FreeValue(ctx, obj_c);
    JS_FreeValue(ctx, g);
    JSValue empty_proto = JS_NewObjectProto(ctx, obj_p);
    JS_FreeValue(ctx, obj_p);
    if (JS_IsException(empty_proto)) return JS_EXCEPTION;

    JSValue obj = JS_NewObjectProto(ctx, empty_proto);
    JS_FreeValue(ctx, empty_proto);
    if (JS_IsException(obj)) return JS_EXCEPTION;

    static const struct { const char *name; JSCFunction *fn; } kOps[] = {
        { "assert", con_assert },
        { "clear", con_clear },
        { "count", con_count },
        { "countReset", con_count_reset },
        { "debug", con_debug },
        { "dir", con_log },
        { "dirxml", con_log },
        { "error", con_error },
        { "group", con_group },
        { "groupCollapsed", con_group },
        { "groupEnd", con_group_end },
        { "info", con_info },
        { "log", con_log },
        { "table", con_log },
        { "time", con_time },
        { "timeEnd", con_time_end },
        { "timeLog", con_time_log },
        { "trace", con_trace },
        { "warn", con_warn },
    };
    for (size_t i = 0; i < sizeof(kOps) / sizeof(kOps[0]); i++) {
        JSValue fn = JS_NewCFunction(ctx, kOps[i].fn, kOps[i].name, 0);
        if (JS_IsException(fn) || JS_DefinePropertyValueStr(ctx, obj, kOps[i].name, fn, JS_PROP_C_W_E) < 0) {
            JS_FreeValue(ctx, obj);
            return JS_EXCEPTION;
        }
    }
    JSAtom tag_at = JS_ValueToAtom(ctx, wc->sym_tag);
    if (tag_at != JS_ATOM_NULL) {
        (void)JS_DefinePropertyValue(ctx, obj, tag_at, JS_NewString(ctx, "console"), JS_PROP_CONFIGURABLE);
        JS_FreeAtom(ctx, tag_at);
    }
    return obj;
}
