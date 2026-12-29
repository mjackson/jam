#include "web_qjs_internal.h"
#include "web_crypto_qjs.h"

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* ---- HTML StructuredSerializeWithTransfer / StructuredDeserializeWithTransfer ---- */

#define CLONE_MAX_DEPTH 2048u

enum {
    CN_PRIM = 0,       /* primitives (undefined/null/bool/number/string/bigint) */
    CN_BOX_BOOL,
    CN_BOX_NUM,
    CN_BOX_STR,
    CN_BOX_BIGINT,
    CN_DATE,
    CN_REGEXP,
    CN_DOM_EXC,
    CN_CRYPTO_KEY,
    CN_ARRAY_BUF,
    CN_TRANSFER_AB,
    CN_TYPED_ARRAY,
    CN_DATA_VIEW,
    CN_MAP,
    CN_SET,
    CN_ERROR,
    CN_ARRAY,
    CN_OBJECT,
};

typedef struct CloneProp {
    JSAtom key;
    uint32_t val_idx;
} CloneProp;

typedef struct ClonePair {
    uint32_t key_idx;
    uint32_t val_idx;
} ClonePair;

typedef struct CloneNode {
    uint8_t kind;
    uint8_t resizable;
    uint8_t err_kind;
    uint8_t err_has_msg;
    uint8_t err_has_cause;
    uint8_t err_has_errors;
    uint8_t err_has_stack;
    int8_t ta_type;
    JSValue val;          /* CN_PRIM, CN_BOX_*, CN_DOM_EXC, CN_CRYPTO_KEY, CN_TRANSFER_AB(src) */
    JSValue val2;         /* CN_REGEXP(src=val, flags=val2), CN_ERROR(name=val, msg=val2) */
    JSValue err_stack;    /* CN_ERROR(stack) */
    double num;           /* CN_DATE */
    uint8_t *bytes;       /* CN_ARRAY_BUF, CN_TRANSFER_AB snapshot */
    size_t byte_len;
    size_t max_byte_len;
    uint32_t buf_idx;     /* CN_TYPED_ARRAY, CN_DATA_VIEW */
    size_t view_off;
    size_t view_len;
    size_t view_bpe;
    uint8_t view_track_rab;
    uint32_t err_cause_idx;
    uint32_t err_errors_idx;
    uint32_t arr_len;     /* CN_ARRAY */
    CloneProp *props;     /* CN_ARRAY, CN_OBJECT */
    size_t prop_len;
    size_t prop_cap;
    ClonePair *pairs;     /* CN_MAP */
    size_t pair_len;
    size_t pair_cap;
    uint32_t *items;      /* CN_SET */
    size_t item_len;
    size_t item_cap;
} CloneNode;

typedef struct CloneMemSlot {
    uintptr_t ptr;
    uint32_t idx;
    uint8_t used;
} CloneMemSlot;

typedef struct CloneGraph {
    CloneNode *nodes;
    size_t len;
    size_t cap;
    CloneMemSlot *mem;
    size_t mem_cap;
    size_t mem_len;
    uint32_t *transfer_nodes;
    size_t transfer_len;
    size_t transfer_cap;
} CloneGraph;

static inline bool is_prim_cloneable(JSValueConst v) {
    return JS_IsUndefined(v) || JS_IsNull(v) || JS_IsBool(v) ||
           JS_IsNumber(v) || JS_IsString(v) || JS_IsBigInt(v);
}

static bool mem_grow(CloneGraph *g) {
    size_t ncap = (g->mem_cap == 0) ? 64u : g->mem_cap * 2u;
    CloneMemSlot *nmem = (CloneMemSlot *)calloc(ncap, sizeof(CloneMemSlot));
    if (!nmem) return false;
    size_t mask = ncap - 1u;
    for (size_t i = 0; i < g->mem_cap; i++) {
        if (!g->mem[i].used) continue;
        size_t pos = ((size_t)(g->mem[i].ptr >> 3) * 11400714819323198485ull) & mask;
        while (nmem[pos].used) pos = (pos + 1u) & mask;
        nmem[pos] = g->mem[i];
    }
    free(g->mem);
    g->mem = nmem;
    g->mem_cap = ncap;
    return true;
}

static bool mem_lookup(const CloneGraph *g, uintptr_t ptr, uint32_t *out_idx) {
    if (g->mem_cap == 0 || g->mem_len == 0) return false;
    size_t mask = g->mem_cap - 1u;
    size_t pos = ((size_t)(ptr >> 3) * 11400714819323198485ull) & mask;
    while (g->mem[pos].used) {
        if (g->mem[pos].ptr == ptr) {
            *out_idx = g->mem[pos].idx;
            return true;
        }
        pos = (pos + 1u) & mask;
    }
    return false;
}

static bool mem_insert(CloneGraph *g, uintptr_t ptr, uint32_t idx) {
    if (g->mem_cap == 0 || (g->mem_len + 1u) * 10u >= g->mem_cap * 7u) {
        if (!mem_grow(g)) return false;
    }
    size_t mask = g->mem_cap - 1u;
    size_t pos = ((size_t)(ptr >> 3) * 11400714819323198485ull) & mask;
    while (g->mem[pos].used) {
        if (g->mem[pos].ptr == ptr) {
            g->mem[pos].idx = idx;
            return true;
        }
        pos = (pos + 1u) & mask;
    }
    g->mem[pos].ptr = ptr;
    g->mem[pos].idx = idx;
    g->mem[pos].used = 1u;
    g->mem_len++;
    return true;
}

static uint32_t graph_add_node(JSContext *ctx, CloneGraph *g, uint8_t kind) {
    if (g->len >= UINT32_MAX - 1u) {
        JS_ThrowRangeError(ctx, "structuredClone graph too large");
        return UINT32_MAX;
    }
    if (g->len == g->cap) {
        size_t ncap = (g->cap == 0) ? 16u : g->cap * 2u;
        CloneNode *nn = (CloneNode *)realloc(g->nodes, ncap * sizeof(CloneNode));
        if (!nn) {
            JS_ThrowOutOfMemory(ctx);
            return UINT32_MAX;
        }
        g->nodes = nn;
        g->cap = ncap;
    }
    uint32_t idx = (uint32_t)g->len++;
    CloneNode *n = &g->nodes[idx];
    memset(n, 0, sizeof(*n));
    n->kind = kind;
    n->val = JS_UNDEFINED;
    n->val2 = JS_UNDEFINED;
    n->err_stack = JS_UNDEFINED;
    n->ta_type = -1;
    return idx;
}

static bool node_push_prop(JSContext *ctx, CloneNode *n, JSAtom key, uint32_t val_idx) {
    if (n->prop_len == n->prop_cap) {
        size_t ncap = (n->prop_cap == 0) ? 8u : n->prop_cap * 2u;
        CloneProp *np = (CloneProp *)realloc(n->props, ncap * sizeof(CloneProp));
        if (!np) {
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        n->props = np;
        n->prop_cap = ncap;
    }
    n->props[n->prop_len].key = key;
    n->props[n->prop_len].val_idx = val_idx;
    n->prop_len++;
    return true;
}

static bool node_push_pair(JSContext *ctx, CloneNode *n, uint32_t key_idx, uint32_t val_idx) {
    if (n->pair_len == n->pair_cap) {
        size_t ncap = (n->pair_cap == 0) ? 8u : n->pair_cap * 2u;
        ClonePair *np = (ClonePair *)realloc(n->pairs, ncap * sizeof(ClonePair));
        if (!np) {
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        n->pairs = np;
        n->pair_cap = ncap;
    }
    n->pairs[n->pair_len].key_idx = key_idx;
    n->pairs[n->pair_len].val_idx = val_idx;
    n->pair_len++;
    return true;
}

static bool node_push_item(JSContext *ctx, CloneNode *n, uint32_t item_idx) {
    if (n->item_len == n->item_cap) {
        size_t ncap = (n->item_cap == 0) ? 8u : n->item_cap * 2u;
        uint32_t *ni = (uint32_t *)realloc(n->items, ncap * sizeof(uint32_t));
        if (!ni) {
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        n->items = ni;
        n->item_cap = ncap;
    }
    n->items[n->item_len++] = item_idx;
    return true;
}

static void graph_free(JSContext *ctx, CloneGraph *g) {
    for (size_t i = 0; i < g->len; i++) {
        CloneNode *n = &g->nodes[i];
        JS_FreeValue(ctx, n->val);
        JS_FreeValue(ctx, n->val2);
        JS_FreeValue(ctx, n->err_stack);
        free(n->bytes);
        if (n->props) {
            for (size_t j = 0; j < n->prop_len; j++) {
                JS_FreeAtom(ctx, n->props[j].key);
            }
            free(n->props);
        }
        free(n->pairs);
        free(n->items);
    }
    free(g->nodes);
    free(g->mem);
    free(g->transfer_nodes);
    memset(g, 0, sizeof(*g));
}

static bool call_bool_getter(JSContext *ctx, JSValueConst getter, JSValueConst obj, bool *out) {
    *out = false;
    if (!JS_IsFunction(ctx, getter)) return true;
    JSValue v = JS_Call(ctx, getter, obj, 0, NULL);
    if (JS_IsException(v)) return false;
    int b = JS_ToBool(ctx, v);
    JS_FreeValue(ctx, v);
    if (b < 0) return false;
    *out = (b != 0);
    return true;
}

static bool call_size_getter(JSContext *ctx, JSValueConst getter, JSValueConst obj, size_t *out) {
    *out = 0;
    if (!JS_IsFunction(ctx, getter)) return true;
    JSValue v = JS_Call(ctx, getter, obj, 0, NULL);
    if (JS_IsException(v)) return false;
    double d = 0.0;
    int rc = JS_ToFloat64(ctx, &d, v);
    JS_FreeValue(ctx, v);
    if (rc != 0 || !isfinite(d) || d < 0.0) return false;
    *out = (size_t)d;
    return true;
}

static bool snapshot_array_buffer(JSContext *ctx, const JamWebCtx *wc, JSValueConst ab, CloneNode *n) {
    bool detached = false;
    if (!call_bool_getter(ctx, wc->ab_detached_get, ab, &detached)) return false;
    if (detached) {
        jam_web_throw_dom_exception(ctx, "Cannot clone a detached ArrayBuffer", "DataCloneError");
        return false;
    }
    bool resizable = false;
    if (!call_bool_getter(ctx, wc->ab_resizable_get, ab, &resizable)) return false;
    size_t max_len = 0;
    if (resizable && !call_size_getter(ctx, wc->ab_maxlen_get, ab, &max_len)) return false;

    size_t sz = 0;
    uint8_t *ptr = JS_GetArrayBuffer(ctx, &sz, ab);
    if (!ptr) {
        if (JS_HasException(ctx)) JS_FreeValue(ctx, JS_GetException(ctx));
        if (sz == 0) {
            n->bytes = NULL;
            n->byte_len = 0;
            n->resizable = resizable ? 1u : 0u;
            n->max_byte_len = max_len;
            return true;
        }
        jam_web_throw_dom_exception(ctx, "Cannot clone a detached ArrayBuffer", "DataCloneError");
        return false;
    }
    uint8_t *copy = NULL;
    if (sz > 0) {
        copy = (uint8_t *)malloc(sz);
        if (!copy) {
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        memcpy(copy, ptr, sz);
    }
    n->bytes = copy;
    n->byte_len = sz;
    n->resizable = resizable ? 1u : 0u;
    n->max_byte_len = max_len;
    return true;
}

static uint32_t serialize_value(JSContext *ctx, const JamWebCtx *wc, CloneGraph *g, JSValueConst v, uint32_t depth);

static bool serialize_own_enum_props(
    JSContext *ctx,
    const JamWebCtx *wc,
    CloneGraph *g,
    uint32_t node_idx,
    JSValueConst obj,
    uint32_t depth
) {
    JSPropertyEnum *tab = NULL;
    uint32_t count = 0;
    if (JS_GetOwnPropertyNames(ctx, &tab, &count, obj, JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0) {
        return false;
    }
    for (uint32_t i = 0; i < count; i++) {
        JSAtom key = tab[i].atom;
        JSValue pv = JS_GetProperty(ctx, obj, key);
        if (JS_IsException(pv)) {
            JS_FreePropertyEnum(ctx, tab, count);
            return false;
        }
        uint32_t val_idx = serialize_value(ctx, wc, g, pv, depth + 1u);
        JS_FreeValue(ctx, pv);
        if (val_idx == UINT32_MAX) {
            JS_FreePropertyEnum(ctx, tab, count);
            return false;
        }
        JSAtom kdup = JS_DupAtom(ctx, key);
        if (!node_push_prop(ctx, &g->nodes[node_idx], kdup, val_idx)) {
            JS_FreeAtom(ctx, kdup);
            JS_FreePropertyEnum(ctx, tab, count);
            return false;
        }
    }
    JS_FreePropertyEnum(ctx, tab, count);
    return true;
}

static bool get_dv_info(
    JSContext *ctx,
    const JamWebCtx *wc,
    JSValueConst dv,
    JSValue *out_ab,
    size_t *out_off,
    size_t *out_len
) {
    *out_ab = JS_UNDEFINED;
    *out_off = 0;
    *out_len = 0;
    JSValue ab = JS_Call(ctx, wc->dv_buf_get, dv, 0, NULL);
    if (JS_IsException(ab)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        jam_web_throw_dom_exception(ctx, "Cannot clone invalid DataView", "DataCloneError");
        return false;
    }
    JSValue vo = JS_Call(ctx, wc->dv_off_get, dv, 0, NULL);
    if (JS_IsException(vo)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        JS_FreeValue(ctx, ab);
        jam_web_throw_dom_exception(ctx, "Cannot clone OOB or detached DataView", "DataCloneError");
        return false;
    }
    JSValue vl = JS_Call(ctx, wc->dv_len_get, dv, 0, NULL);
    if (JS_IsException(vl)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        JS_FreeValue(ctx, vo);
        JS_FreeValue(ctx, ab);
        jam_web_throw_dom_exception(ctx, "Cannot clone OOB or detached DataView", "DataCloneError");
        return false;
    }
    double off_d = 0.0, len_d = 0.0;
    int ro = JS_ToFloat64(ctx, &off_d, vo);
    int rl = JS_ToFloat64(ctx, &len_d, vl);
    JS_FreeValue(ctx, vo);
    JS_FreeValue(ctx, vl);
    if (ro != 0 || rl != 0 || !isfinite(off_d) || !isfinite(len_d) || off_d < 0.0 || len_d < 0.0) {
        JS_FreeValue(ctx, ab);
        jam_web_throw_dom_exception(ctx, "Cannot clone OOB or detached DataView", "DataCloneError");
        return false;
    }
    *out_ab = ab;
    *out_off = (size_t)off_d;
    *out_len = (size_t)len_d;
    return true;
}

static uint32_t serialize_value(JSContext *ctx, const JamWebCtx *wc, CloneGraph *g, JSValueConst v, uint32_t depth) {
    if (depth > CLONE_MAX_DEPTH) {
        jam_web_throw_dom_exception(ctx, "Object graph too deep to clone", "DataCloneError");
        return UINT32_MAX;
    }
    if (is_prim_cloneable(v)) {
        uint32_t idx = graph_add_node(ctx, g, CN_PRIM);
        if (idx == UINT32_MAX) return UINT32_MAX;
        g->nodes[idx].val = JS_DupValue(ctx, v);
        return idx;
    }
    if (JS_IsSymbol(v)) {
        jam_web_throw_dom_exception(ctx, "Symbol cannot be cloned", "DataCloneError");
        return UINT32_MAX;
    }
    if (!JS_IsObject(v)) {
        jam_web_throw_dom_exception(ctx, "Value cannot be cloned", "DataCloneError");
        return UINT32_MAX;
    }

    uintptr_t ptr = (uintptr_t)JS_VALUE_GET_PTR(v);
    uint32_t existing = 0;
    if (mem_lookup(g, ptr, &existing)) {
        return existing;
    }

    if (JS_IsFunction(ctx, v)) {
        jam_web_throw_dom_exception(ctx, "Function cannot be cloned", "DataCloneError");
        return UINT32_MAX;
    }

    /* 1. DOMException / QuotaExceededError (must precede JS_IsError due to [[ErrorData]]). */
    if (jam_web_is_dom_exception(ctx, v)) {
        uint32_t idx = graph_add_node(ctx, g, CN_DOM_EXC);
        if (idx == UINT32_MAX || !mem_insert(g, ptr, idx)) return UINT32_MAX;
        g->nodes[idx].val = JS_DupValue(ctx, v);
        return idx;
    }

    /* 2. CryptoKey (preserves non-extractable keys via internal handle store). */
    if (jam_web_crypto_is_key(ctx, v)) {
        uint32_t idx = graph_add_node(ctx, g, CN_CRYPTO_KEY);
        if (idx == UINT32_MAX || !mem_insert(g, ptr, idx)) return UINT32_MAX;
        g->nodes[idx].val = JS_DupValue(ctx, v);
        return idx;
    }

    JSClassID cid = JS_GetClassID(v);

    /* 3. SharedArrayBuffer (not crossOriginIsolated in Jam workers -> DataCloneError). */
    if (wc->cid_sab != 0 && cid == wc->cid_sab) {
        jam_web_throw_dom_exception(ctx, "SharedArrayBuffer cannot be cloned", "DataCloneError");
        return UINT32_MAX;
    }

    /* 4. ArrayBuffer (non-transferred; transferred ABs hit mem_lookup above). */
    if (JS_IsArrayBuffer(v)) {
        uint32_t idx = graph_add_node(ctx, g, CN_ARRAY_BUF);
        if (idx == UINT32_MAX || !mem_insert(g, ptr, idx)) return UINT32_MAX;
        if (!snapshot_array_buffer(ctx, wc, v, &g->nodes[idx])) return UINT32_MAX;
        return idx;
    }

    /* 5. TypedArray. */
    int ta = JS_GetTypedArrayType(v);
    if (ta >= 0) {
        size_t bo = 0, bl = 0, bpe = 1;
        JSValue ab = JS_GetTypedArrayBuffer(ctx, v, &bo, &bl, &bpe);
        if (JS_IsException(ab)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
            jam_web_throw_dom_exception(ctx, "Cannot clone OOB or detached TypedArray", "DataCloneError");
            return UINT32_MAX;
        }
        bool resizable = false;
        size_t ab_len = 0;
        bool ok_meta = call_bool_getter(ctx, wc->ab_resizable_get, ab, &resizable) &&
                       call_size_getter(ctx, wc->ab_len_get, ab, &ab_len);
        if (!ok_meta) {
            JS_FreeValue(ctx, ab);
            return UINT32_MAX;
        }
        uint32_t buf_idx = serialize_value(ctx, wc, g, ab, depth + 1u);
        JS_FreeValue(ctx, ab);
        if (buf_idx == UINT32_MAX) return UINT32_MAX;
        uint32_t idx = graph_add_node(ctx, g, CN_TYPED_ARRAY);
        if (idx == UINT32_MAX || !mem_insert(g, ptr, idx)) return UINT32_MAX;
        CloneNode *n = &g->nodes[idx];
        n->ta_type = (int8_t)ta;
        n->buf_idx = buf_idx;
        n->view_off = bo;
        n->view_len = bl;
        n->view_bpe = bpe;
        n->view_track_rab = (resizable && bo + bl == ab_len) ? 1u : 0u;
        return idx;
    }

    /* 6. DataView. */
    if (JS_IsDataView(v)) {
        JSValue ab = JS_UNDEFINED;
        size_t bo = 0, bl = 0;
        if (!get_dv_info(ctx, wc, v, &ab, &bo, &bl)) return UINT32_MAX;
        bool resizable = false;
        size_t ab_len = 0;
        bool ok_meta = call_bool_getter(ctx, wc->ab_resizable_get, ab, &resizable) &&
                       call_size_getter(ctx, wc->ab_len_get, ab, &ab_len);
        if (!ok_meta) {
            JS_FreeValue(ctx, ab);
            return UINT32_MAX;
        }
        uint32_t buf_idx = serialize_value(ctx, wc, g, ab, depth + 1u);
        JS_FreeValue(ctx, ab);
        if (buf_idx == UINT32_MAX) return UINT32_MAX;
        uint32_t idx = graph_add_node(ctx, g, CN_DATA_VIEW);
        if (idx == UINT32_MAX || !mem_insert(g, ptr, idx)) return UINT32_MAX;
        CloneNode *n = &g->nodes[idx];
        n->buf_idx = buf_idx;
        n->view_off = bo;
        n->view_len = bl;
        n->view_track_rab = (resizable && bo + bl == ab_len) ? 1u : 0u;
        return idx;
    }

    /* 7. Date. */
    if (JS_IsDate(v)) {
        JSValue tv = JS_Call(ctx, wc->date_get_time, v, 0, NULL);
        if (JS_IsException(tv)) return UINT32_MAX;
        double ms = 0.0;
        int rc = JS_ToFloat64(ctx, &ms, tv);
        JS_FreeValue(ctx, tv);
        if (rc != 0) return UINT32_MAX;
        uint32_t idx = graph_add_node(ctx, g, CN_DATE);
        if (idx == UINT32_MAX || !mem_insert(g, ptr, idx)) return UINT32_MAX;
        g->nodes[idx].num = ms;
        return idx;
    }

    /* 8. RegExp. */
    if (JS_IsRegExp(v)) {
        JSValue src = JS_Call(ctx, wc->re_src_get, v, 0, NULL);
        if (JS_IsException(src)) return UINT32_MAX;
        JSValue fl = JS_Call(ctx, wc->re_flags_get, v, 0, NULL);
        if (JS_IsException(fl)) {
            JS_FreeValue(ctx, src);
            return UINT32_MAX;
        }
        uint32_t idx = graph_add_node(ctx, g, CN_REGEXP);
        if (idx == UINT32_MAX || !mem_insert(g, ptr, idx)) {
            JS_FreeValue(ctx, src);
            JS_FreeValue(ctx, fl);
            return UINT32_MAX;
        }
        g->nodes[idx].val = src;
        g->nodes[idx].val2 = fl;
        return idx;
    }

    /* 9. Boxed primitives (Boolean, Number, String, BigInt). */
    if (wc->cid_boolean != 0 && cid == wc->cid_boolean) {
        JSValue pv = JS_Call(ctx, wc->bool_val, v, 0, NULL);
        if (JS_IsException(pv)) return UINT32_MAX;
        uint32_t idx = graph_add_node(ctx, g, CN_BOX_BOOL);
        if (idx == UINT32_MAX || !mem_insert(g, ptr, idx)) { JS_FreeValue(ctx, pv); return UINT32_MAX; }
        g->nodes[idx].val = pv;
        return idx;
    }
    if (wc->cid_number != 0 && cid == wc->cid_number) {
        JSValue pv = JS_Call(ctx, wc->num_val, v, 0, NULL);
        if (JS_IsException(pv)) return UINT32_MAX;
        uint32_t idx = graph_add_node(ctx, g, CN_BOX_NUM);
        if (idx == UINT32_MAX || !mem_insert(g, ptr, idx)) { JS_FreeValue(ctx, pv); return UINT32_MAX; }
        g->nodes[idx].val = pv;
        return idx;
    }
    if (wc->cid_string != 0 && cid == wc->cid_string) {
        JSValue pv = JS_Call(ctx, wc->str_val, v, 0, NULL);
        if (JS_IsException(pv)) return UINT32_MAX;
        uint32_t idx = graph_add_node(ctx, g, CN_BOX_STR);
        if (idx == UINT32_MAX || !mem_insert(g, ptr, idx)) { JS_FreeValue(ctx, pv); return UINT32_MAX; }
        g->nodes[idx].val = pv;
        return idx;
    }
    if (wc->cid_bigint != 0 && cid == wc->cid_bigint) {
        JSValue pv = JS_Call(ctx, wc->bi_val, v, 0, NULL);
        if (JS_IsException(pv)) return UINT32_MAX;
        uint32_t idx = graph_add_node(ctx, g, CN_BOX_BIGINT);
        if (idx == UINT32_MAX || !mem_insert(g, ptr, idx)) { JS_FreeValue(ctx, pv); return UINT32_MAX; }
        g->nodes[idx].val = pv;
        return idx;
    }

    /* 10. Map. */
    if (JS_IsMap(v)) {
        uint32_t idx = graph_add_node(ctx, g, CN_MAP);
        if (idx == UINT32_MAX || !mem_insert(g, ptr, idx)) return UINT32_MAX;
        JSValue it = JS_Call(ctx, wc->map_entries, v, 0, NULL);
        if (JS_IsException(it)) return UINT32_MAX;
        JSValue next_fn = JS_GetPropertyStr(ctx, it, "next");
        if (JS_IsException(next_fn)) { JS_FreeValue(ctx, it); return UINT32_MAX; }
        while (true) {
            JSValue step = JS_Call(ctx, next_fn, it, 0, NULL);
            if (JS_IsException(step)) { JS_FreeValue(ctx, next_fn); JS_FreeValue(ctx, it); return UINT32_MAX; }
            JSValue dv = JS_GetPropertyStr(ctx, step, "done");
            int done = JS_IsException(dv) ? -1 : JS_ToBool(ctx, dv);
            JS_FreeValue(ctx, dv);
            if (done < 0) { JS_FreeValue(ctx, step); JS_FreeValue(ctx, next_fn); JS_FreeValue(ctx, it); return UINT32_MAX; }
            if (done) { JS_FreeValue(ctx, step); break; }
            JSValue pair = JS_GetPropertyStr(ctx, step, "value");
            JS_FreeValue(ctx, step);
            if (JS_IsException(pair)) { JS_FreeValue(ctx, next_fn); JS_FreeValue(ctx, it); return UINT32_MAX; }
            JSValue mk = JS_GetPropertyUint32(ctx, pair, 0);
            JSValue mv = JS_GetPropertyUint32(ctx, pair, 1);
            JS_FreeValue(ctx, pair);
            if (JS_IsException(mk) || JS_IsException(mv)) {
                JS_FreeValue(ctx, mk); JS_FreeValue(ctx, mv);
                JS_FreeValue(ctx, next_fn); JS_FreeValue(ctx, it);
                return UINT32_MAX;
            }
            uint32_t k_idx = serialize_value(ctx, wc, g, mk, depth + 1u);
            JS_FreeValue(ctx, mk);
            if (k_idx == UINT32_MAX) {
                JS_FreeValue(ctx, mv);
                JS_FreeValue(ctx, next_fn); JS_FreeValue(ctx, it);
                return UINT32_MAX;
            }
            uint32_t v_idx = serialize_value(ctx, wc, g, mv, depth + 1u);
            JS_FreeValue(ctx, mv);
            if (v_idx == UINT32_MAX || !node_push_pair(ctx, &g->nodes[idx], k_idx, v_idx)) {
                JS_FreeValue(ctx, next_fn); JS_FreeValue(ctx, it);
                return UINT32_MAX;
            }
        }
        JS_FreeValue(ctx, next_fn);
        JS_FreeValue(ctx, it);
        return idx;
    }

    /* 11. Set. */
    if (JS_IsSet(v)) {
        uint32_t idx = graph_add_node(ctx, g, CN_SET);
        if (idx == UINT32_MAX || !mem_insert(g, ptr, idx)) return UINT32_MAX;
        JSValue it = JS_Call(ctx, wc->set_values, v, 0, NULL);
        if (JS_IsException(it)) return UINT32_MAX;
        JSValue next_fn = JS_GetPropertyStr(ctx, it, "next");
        if (JS_IsException(next_fn)) { JS_FreeValue(ctx, it); return UINT32_MAX; }
        while (true) {
            JSValue step = JS_Call(ctx, next_fn, it, 0, NULL);
            if (JS_IsException(step)) { JS_FreeValue(ctx, next_fn); JS_FreeValue(ctx, it); return UINT32_MAX; }
            JSValue dv = JS_GetPropertyStr(ctx, step, "done");
            int done = JS_IsException(dv) ? -1 : JS_ToBool(ctx, dv);
            JS_FreeValue(ctx, dv);
            if (done < 0) { JS_FreeValue(ctx, step); JS_FreeValue(ctx, next_fn); JS_FreeValue(ctx, it); return UINT32_MAX; }
            if (done) { JS_FreeValue(ctx, step); break; }
            JSValue item = JS_GetPropertyStr(ctx, step, "value");
            JS_FreeValue(ctx, step);
            if (JS_IsException(item)) { JS_FreeValue(ctx, next_fn); JS_FreeValue(ctx, it); return UINT32_MAX; }
            uint32_t i_idx = serialize_value(ctx, wc, g, item, depth + 1u);
            JS_FreeValue(ctx, item);
            if (i_idx == UINT32_MAX || !node_push_item(ctx, &g->nodes[idx], i_idx)) {
                JS_FreeValue(ctx, next_fn); JS_FreeValue(ctx, it);
                return UINT32_MAX;
            }
        }
        JS_FreeValue(ctx, next_fn);
        JS_FreeValue(ctx, it);
        return idx;
    }

    /* 12. Error (including EvalError, RangeError, ReferenceError, SyntaxError, TypeError, URIError, AggregateError). */
    if (JS_IsError(v)) {
        uint32_t idx = graph_add_node(ctx, g, CN_ERROR);
        if (idx == UINT32_MAX || !mem_insert(g, ptr, idx)) return UINT32_MAX;
        JSValue name_v = JS_GetPropertyStr(ctx, v, "name");
        if (JS_IsException(name_v)) return UINT32_MAX;
        uint32_t err_kind = 0u;
        if (JS_IsString(name_v)) {
            size_t nlen = 0;
            const char *ns = JS_ToCStringLen(ctx, &nlen, name_v);
            if (ns) {
                err_kind = jam_web_clone_normalize_error_name(safe_cp((const uint8_t *)ns, nlen), nlen);
                JS_FreeCString(ctx, ns);
            }
        }
        g->nodes[idx].err_kind = (uint8_t)err_kind;
        g->nodes[idx].val = name_v;

        JSAtom am = JS_NewAtom(ctx, "message");
        JSPropertyDescriptor d;
        int hm = JS_GetOwnProperty(ctx, &d, v, am);
        JS_FreeAtom(ctx, am);
        if (hm > 0) {
            JS_FreeValue(ctx, d.getter);
            JS_FreeValue(ctx, d.setter);
            JSValue msg_v = (d.flags & JS_PROP_GETSET) ? JS_GetPropertyStr(ctx, v, "message") : d.value;
            if (d.flags & JS_PROP_GETSET) JS_FreeValue(ctx, d.value);
            if (JS_IsException(msg_v)) return UINT32_MAX;
            JSValue ms = JS_IsString(msg_v) ? msg_v : JS_ToString(ctx, msg_v);
            if (!JS_IsString(msg_v)) JS_FreeValue(ctx, msg_v);
            if (JS_IsException(ms)) return UINT32_MAX;
            g->nodes[idx].err_has_msg = 1u;
            g->nodes[idx].val2 = ms;
        }

        JSAtom as = JS_NewAtom(ctx, "stack");
        int hs = JS_GetOwnProperty(ctx, &d, v, as);
        JS_FreeAtom(ctx, as);
        if (hs > 0) {
            JS_FreeValue(ctx, d.getter);
            JS_FreeValue(ctx, d.setter);
            JSValue sv = (d.flags & JS_PROP_GETSET) ? JS_GetPropertyStr(ctx, v, "stack") : d.value;
            if (d.flags & JS_PROP_GETSET) JS_FreeValue(ctx, d.value);
            if (JS_IsException(sv)) {
                JS_FreeValue(ctx, JS_GetException(ctx));
            } else if (JS_IsString(sv)) {
                g->nodes[idx].err_has_stack = 1u;
                g->nodes[idx].err_stack = sv;
            } else {
                JS_FreeValue(ctx, sv);
            }
        }

        JSAtom ac = JS_NewAtom(ctx, "cause");
        int hc = JS_GetOwnProperty(ctx, &d, v, ac);
        JS_FreeAtom(ctx, ac);
        if (hc > 0) {
            JS_FreeValue(ctx, d.getter);
            JS_FreeValue(ctx, d.setter);
            JSValue cv = (d.flags & JS_PROP_GETSET) ? JS_GetPropertyStr(ctx, v, "cause") : d.value;
            if (d.flags & JS_PROP_GETSET) JS_FreeValue(ctx, d.value);
            if (JS_IsException(cv)) return UINT32_MAX;
            uint32_t c_idx = serialize_value(ctx, wc, g, cv, depth + 1u);
            JS_FreeValue(ctx, cv);
            if (c_idx == UINT32_MAX) return UINT32_MAX;
            g->nodes[idx].err_has_cause = 1u;
            g->nodes[idx].err_cause_idx = c_idx;
        }

        if (err_kind == 7u) {
            JSAtom ae = JS_NewAtom(ctx, "errors");
            int he = JS_GetOwnProperty(ctx, &d, v, ae);
            JS_FreeAtom(ctx, ae);
            if (he > 0) {
                JS_FreeValue(ctx, d.getter);
                JS_FreeValue(ctx, d.setter);
                JSValue ev = (d.flags & JS_PROP_GETSET) ? JS_GetPropertyStr(ctx, v, "errors") : d.value;
                if (d.flags & JS_PROP_GETSET) JS_FreeValue(ctx, d.value);
                if (JS_IsException(ev)) return UINT32_MAX;
                uint32_t e_idx = serialize_value(ctx, wc, g, ev, depth + 1u);
                JS_FreeValue(ctx, ev);
                if (e_idx == UINT32_MAX) return UINT32_MAX;
                g->nodes[idx].err_has_errors = 1u;
                g->nodes[idx].err_errors_idx = e_idx;
            }
        }
        return idx;
    }

    /* 13. Array (preserves sparse holes and extra non-index properties). */
    if (JS_IsArray(v)) {
        int64_t len = 0;
        if (JS_GetLength(ctx, v, &len) < 0 || len < 0 || len > UINT32_MAX) {
            if (!JS_HasException(ctx)) jam_web_throw_dom_exception(ctx, "Invalid array length", "DataCloneError");
            return UINT32_MAX;
        }
        uint32_t idx = graph_add_node(ctx, g, CN_ARRAY);
        if (idx == UINT32_MAX || !mem_insert(g, ptr, idx)) return UINT32_MAX;
        g->nodes[idx].arr_len = (uint32_t)len;
        if (!serialize_own_enum_props(ctx, wc, g, idx, v, depth)) return UINT32_MAX;
        return idx;
    }

    /* 14. Plain Object, arguments, or non-callable Proxy. */
    if (cid == wc->cid_object ||
        (wc->cid_args != 0 && cid == wc->cid_args) ||
        (wc->cid_mapped_args != 0 && cid == wc->cid_mapped_args) ||
        JS_IsProxy(v)) {
        uint32_t idx = graph_add_node(ctx, g, CN_OBJECT);
        if (idx == UINT32_MAX || !mem_insert(g, ptr, idx)) return UINT32_MAX;
        if (!serialize_own_enum_props(ctx, wc, g, idx, v, depth)) return UINT32_MAX;
        return idx;
    }

    /* 15. Any other platform/exotic object is not cloneable. */
    jam_web_throw_dom_exception(ctx, "Object could not be cloned", "DataCloneError");
    return UINT32_MAX;
}

static JSValue make_array_buffer_from_node(JSContext *ctx, const JamWebCtx *wc, const CloneNode *n) {
    if (n->resizable) {
        JSValue len_v = JS_NewInt64(ctx, (int64_t)n->byte_len);
        JSValue opts = JS_NewObject(ctx);
        JS_SetPropertyStr(ctx, opts, "maxByteLength", JS_NewInt64(ctx, (int64_t)n->max_byte_len));
        JSValue args[2] = { len_v, opts };
        JSValue ab = JS_CallConstructor(ctx, wc->ab_ctor, 2, args);
        JS_FreeValue(ctx, len_v);
        JS_FreeValue(ctx, opts);
        if (JS_IsException(ab)) return JS_EXCEPTION;
        if (n->byte_len > 0) {
            size_t sz = 0;
            uint8_t *dst = JS_GetArrayBuffer(ctx, &sz, ab);
            if (!dst || sz < n->byte_len) {
                JS_FreeValue(ctx, ab);
                return JS_ThrowInternalError(ctx, "resizable ArrayBuffer alloc failed");
            }
            memcpy(dst, n->bytes, n->byte_len);
        }
        return ab;
    }
    return JS_NewArrayBufferCopy(ctx, n->bytes ? n->bytes : (const uint8_t *)"", n->byte_len);
}

static JSValue deserialize_node(JSContext *ctx, const JamWebCtx *wc, const CloneGraph *g, JSValue *out, uint32_t idx) {
    if (!JS_IsUninitialized(out[idx])) {
        return JS_DupValue(ctx, out[idx]);
    }
    const CloneNode *n = &g->nodes[idx];
    JSValue res = JS_UNDEFINED;

    switch (n->kind) {
    case CN_PRIM:
        res = JS_DupValue(ctx, n->val);
        out[idx] = JS_DupValue(ctx, res);
        return res;
    case CN_BOX_BOOL: {
        JSValue arg = n->val;
        res = JS_CallConstructor(ctx, wc->bool_ctor, 1, &arg);
        if (JS_IsException(res)) return JS_EXCEPTION;
        out[idx] = JS_DupValue(ctx, res);
        return res;
    }
    case CN_BOX_NUM: {
        JSValue arg = n->val;
        res = JS_CallConstructor(ctx, wc->num_ctor, 1, &arg);
        if (JS_IsException(res)) return JS_EXCEPTION;
        out[idx] = JS_DupValue(ctx, res);
        return res;
    }
    case CN_BOX_STR: {
        JSValue arg = n->val;
        res = JS_CallConstructor(ctx, wc->str_ctor, 1, &arg);
        if (JS_IsException(res)) return JS_EXCEPTION;
        out[idx] = JS_DupValue(ctx, res);
        return res;
    }
    case CN_BOX_BIGINT: {
        JSValue arg = n->val;
        res = JS_Call(ctx, wc->obj_ctor, JS_UNDEFINED, 1, &arg);
        if (JS_IsException(res)) return JS_EXCEPTION;
        out[idx] = JS_DupValue(ctx, res);
        return res;
    }
    case CN_DATE:
        res = JS_NewDate(ctx, n->num);
        if (JS_IsException(res)) return JS_EXCEPTION;
        out[idx] = JS_DupValue(ctx, res);
        return res;
    case CN_REGEXP: {
        JSValue args[2] = { n->val, n->val2 };
        res = JS_CallConstructor(ctx, wc->re_ctor, 2, args);
        if (JS_IsException(res)) return JS_EXCEPTION;
        out[idx] = JS_DupValue(ctx, res);
        return res;
    }
    case CN_DOM_EXC:
        res = jam_web_clone_dom_exception(ctx, n->val);
        if (JS_IsException(res)) return JS_EXCEPTION;
        out[idx] = JS_DupValue(ctx, res);
        return res;
    case CN_CRYPTO_KEY:
        res = jam_web_crypto_clone_key(ctx, n->val);
        if (JS_IsException(res)) return JS_EXCEPTION;
        out[idx] = JS_DupValue(ctx, res);
        return res;
    case CN_ARRAY_BUF:
    case CN_TRANSFER_AB:
        res = make_array_buffer_from_node(ctx, wc, n);
        if (JS_IsException(res)) return JS_EXCEPTION;
        out[idx] = JS_DupValue(ctx, res);
        return res;
    case CN_TYPED_ARRAY: {
        JSValue ab = deserialize_node(ctx, wc, g, out, n->buf_idx);
        if (JS_IsException(ab)) return JS_EXCEPTION;
        JSValue off_v = JS_NewInt64(ctx, (int64_t)n->view_off);
        if (n->view_track_rab) {
            JSValue args[2] = { ab, off_v };
            res = JS_NewTypedArray(ctx, 2, args, (JSTypedArrayEnum)n->ta_type);
        } else {
            size_t bpe = n->view_bpe ? n->view_bpe : 1u;
            JSValue len_v = JS_NewInt64(ctx, (int64_t)(n->view_len / bpe));
            JSValue args[3] = { ab, off_v, len_v };
            res = JS_NewTypedArray(ctx, 3, args, (JSTypedArrayEnum)n->ta_type);
            JS_FreeValue(ctx, len_v);
        }
        JS_FreeValue(ctx, off_v);
        JS_FreeValue(ctx, ab);
        if (JS_IsException(res)) return JS_EXCEPTION;
        out[idx] = JS_DupValue(ctx, res);
        return res;
    }
    case CN_DATA_VIEW: {
        JSValue ab = deserialize_node(ctx, wc, g, out, n->buf_idx);
        if (JS_IsException(ab)) return JS_EXCEPTION;
        JSValue off_v = JS_NewInt64(ctx, (int64_t)n->view_off);
        if (n->view_track_rab) {
            JSValue args[2] = { ab, off_v };
            res = JS_CallConstructor(ctx, wc->dv_ctor, 2, args);
        } else {
            JSValue len_v = JS_NewInt64(ctx, (int64_t)n->view_len);
            JSValue args[3] = { ab, off_v, len_v };
            res = JS_CallConstructor(ctx, wc->dv_ctor, 3, args);
            JS_FreeValue(ctx, len_v);
        }
        JS_FreeValue(ctx, off_v);
        JS_FreeValue(ctx, ab);
        if (JS_IsException(res)) return JS_EXCEPTION;
        out[idx] = JS_DupValue(ctx, res);
        return res;
    }
    case CN_MAP: {
        res = JS_CallConstructor(ctx, wc->map_ctor, 0, NULL);
        if (JS_IsException(res)) return JS_EXCEPTION;
        out[idx] = JS_DupValue(ctx, res);
        for (size_t i = 0; i < n->pair_len; i++) {
            JSValue mk = deserialize_node(ctx, wc, g, out, n->pairs[i].key_idx);
            if (JS_IsException(mk)) { JS_FreeValue(ctx, res); return JS_EXCEPTION; }
            JSValue mv = deserialize_node(ctx, wc, g, out, n->pairs[i].val_idx);
            if (JS_IsException(mv)) { JS_FreeValue(ctx, mk); JS_FreeValue(ctx, res); return JS_EXCEPTION; }
            JSValue args[2] = { mk, mv };
            JSValue sr = JS_Call(ctx, wc->map_set, res, 2, args);
            JS_FreeValue(ctx, mk);
            JS_FreeValue(ctx, mv);
            if (JS_IsException(sr)) { JS_FreeValue(ctx, res); return JS_EXCEPTION; }
            JS_FreeValue(ctx, sr);
        }
        return res;
    }
    case CN_SET: {
        res = JS_CallConstructor(ctx, wc->set_ctor, 0, NULL);
        if (JS_IsException(res)) return JS_EXCEPTION;
        out[idx] = JS_DupValue(ctx, res);
        for (size_t i = 0; i < n->item_len; i++) {
            JSValue iv = deserialize_node(ctx, wc, g, out, n->items[i]);
            if (JS_IsException(iv)) { JS_FreeValue(ctx, res); return JS_EXCEPTION; }
            JSValue ar = JS_Call(ctx, wc->set_add, res, 1, &iv);
            JS_FreeValue(ctx, iv);
            if (JS_IsException(ar)) { JS_FreeValue(ctx, res); return JS_EXCEPTION; }
            JS_FreeValue(ctx, ar);
        }
        return res;
    }
    case CN_ERROR: {
        JSValue ctor = wc->err_ctors[n->err_kind < 8 ? n->err_kind : 0];
        if (n->err_kind == 7u) {
            JSValue empty_arr = JS_NewArray(ctx);
            res = JS_CallConstructor(ctx, ctor, 1, &empty_arr);
            JS_FreeValue(ctx, empty_arr);
        } else {
            res = JS_CallConstructor(ctx, ctor, 0, NULL);
        }
        if (JS_IsException(res)) return JS_EXCEPTION;
        out[idx] = JS_DupValue(ctx, res);
        int ef = JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE;
        if (n->err_has_msg) {
            JSAtom am = JS_NewAtom(ctx, "message");
            (void)JS_DefinePropertyValue(ctx, res, am, JS_DupValue(ctx, n->val2), ef);
            JS_FreeAtom(ctx, am);
        }
        if (n->err_has_stack) {
            JSAtom as = JS_NewAtom(ctx, "stack");
            (void)JS_DefinePropertyValue(ctx, res, as, JS_DupValue(ctx, n->err_stack), ef);
            JS_FreeAtom(ctx, as);
        }
        if (n->err_has_cause) {
            JSValue cv = deserialize_node(ctx, wc, g, out, n->err_cause_idx);
            if (JS_IsException(cv)) { JS_FreeValue(ctx, res); return JS_EXCEPTION; }
            JSAtom ac = JS_NewAtom(ctx, "cause");
            (void)JS_DefinePropertyValue(ctx, res, ac, cv, ef);
            JS_FreeAtom(ctx, ac);
        }
        if (n->err_has_errors) {
            JSValue ev = deserialize_node(ctx, wc, g, out, n->err_errors_idx);
            if (JS_IsException(ev)) { JS_FreeValue(ctx, res); return JS_EXCEPTION; }
            JSAtom ae = JS_NewAtom(ctx, "errors");
            (void)JS_DefinePropertyValue(ctx, res, ae, ev, ef);
            JS_FreeAtom(ctx, ae);
        }
        return res;
    }
    case CN_ARRAY: {
        res = JS_NewArray(ctx);
        if (JS_IsException(res)) return JS_EXCEPTION;
        if (JS_SetLength(ctx, res, (int64_t)n->arr_len) < 0) {
            JS_FreeValue(ctx, res);
            return JS_EXCEPTION;
        }
        out[idx] = JS_DupValue(ctx, res);
        for (size_t i = 0; i < n->prop_len; i++) {
            JSValue pv = deserialize_node(ctx, wc, g, out, n->props[i].val_idx);
            if (JS_IsException(pv)) { JS_FreeValue(ctx, res); return JS_EXCEPTION; }
            if (JS_DefinePropertyValue(ctx, res, n->props[i].key, pv, JS_PROP_C_W_E) < 0) {
                JS_FreeValue(ctx, res);
                return JS_EXCEPTION;
            }
        }
        return res;
    }
    case CN_OBJECT: {
        res = JS_NewObject(ctx);
        if (JS_IsException(res)) return JS_EXCEPTION;
        out[idx] = JS_DupValue(ctx, res);
        for (size_t i = 0; i < n->prop_len; i++) {
            JSValue pv = deserialize_node(ctx, wc, g, out, n->props[i].val_idx);
            if (JS_IsException(pv)) { JS_FreeValue(ctx, res); return JS_EXCEPTION; }
            if (JS_DefinePropertyValue(ctx, res, n->props[i].key, pv, JS_PROP_C_W_E) < 0) {
                JS_FreeValue(ctx, res);
                return JS_EXCEPTION;
            }
        }
        return res;
    }
    default:
        return JS_ThrowInternalError(ctx, "invalid clone node");
    }
}

static bool collect_transfer_list(
    JSContext *ctx,
    const JamWebCtx *wc,
    JSValueConst options,
    CloneGraph *g
) {
    if (JS_IsUndefined(options) || JS_IsNull(options)) return true;
    if (!is_obj_or_fn(ctx, options)) {
        JS_ThrowTypeError(ctx, "structuredClone: options must be an object");
        return false;
    }
    JSValue tr = JS_GetPropertyStr(ctx, options, "transfer");
    if (JS_IsException(tr)) return false;
    if (JS_IsUndefined(tr)) return true;

    JSAtom iter_at = JS_ValueToAtom(ctx, wc->sym_iter);
    if (iter_at == JS_ATOM_NULL) { JS_FreeValue(ctx, tr); return false; }
    JSValue iter_fn = JS_GetProperty(ctx, tr, iter_at);
    JS_FreeAtom(ctx, iter_at);
    if (JS_IsException(iter_fn)) { JS_FreeValue(ctx, tr); return false; }
    if (!JS_IsFunction(ctx, iter_fn)) {
        JS_FreeValue(ctx, iter_fn);
        JS_FreeValue(ctx, tr);
        JS_ThrowTypeError(ctx, "structuredClone: transfer must be iterable");
        return false;
    }
    JSValue it = JS_Call(ctx, iter_fn, tr, 0, NULL);
    JS_FreeValue(ctx, iter_fn);
    JS_FreeValue(ctx, tr);
    if (JS_IsException(it)) return false;
    JSValue next_fn = JS_GetPropertyStr(ctx, it, "next");
    if (JS_IsException(next_fn)) { JS_FreeValue(ctx, it); return false; }

    uint64_t *ids = NULL;
    size_t ids_len = 0, ids_cap = 0;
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
        if (!is_obj_or_fn(ctx, item)) {
            JS_FreeValue(ctx, item);
            JS_ThrowTypeError(ctx, "structuredClone: transfer list items must be objects");
            ok = false;
            break;
        }
        JSClassID cid = JS_GetClassID(item);
        if (!JS_IsArrayBuffer(item) || (wc->cid_sab != 0 && cid == wc->cid_sab)) {
            JS_FreeValue(ctx, item);
            jam_web_throw_dom_exception(ctx, "Object in transfer list is not transferable", "DataCloneError");
            ok = false;
            break;
        }
        uintptr_t ptr = (uintptr_t)JS_VALUE_GET_PTR(item);
        if (ids_len == ids_cap) {
            size_t ncap = (ids_cap == 0) ? 8u : ids_cap * 2u;
            uint64_t *ni = (uint64_t *)realloc(ids, ncap * sizeof(uint64_t));
            if (!ni) { JS_FreeValue(ctx, item); JS_ThrowOutOfMemory(ctx); ok = false; break; }
            ids = ni;
            ids_cap = ncap;
        }
        ids[ids_len++] = (uint64_t)ptr;
        if (g->transfer_len == g->transfer_cap) {
            size_t ncap = (g->transfer_cap == 0) ? 8u : g->transfer_cap * 2u;
            uint32_t *nt = (uint32_t *)realloc(g->transfer_nodes, ncap * sizeof(uint32_t));
            if (!nt) { JS_FreeValue(ctx, item); JS_ThrowOutOfMemory(ctx); ok = false; break; }
            g->transfer_nodes = nt;
            g->transfer_cap = ncap;
        }
        uint32_t tidx = graph_add_node(ctx, g, CN_TRANSFER_AB);
        if (tidx == UINT32_MAX || !mem_insert(g, ptr, tidx)) {
            JS_FreeValue(ctx, item);
            ok = false;
            break;
        }
        g->nodes[tidx].val = item;
        g->transfer_nodes[g->transfer_len++] = tidx;
    }

    JS_FreeValue(ctx, next_fn);
    JS_FreeValue(ctx, it);

    if (ok && ids_len > 1 && jam_web_clone_has_duplicate_ids(ids, ids_len) != 0) {
        jam_web_throw_dom_exception(ctx, "Transfer list contains duplicate ArrayBuffer", "DataCloneError");
        ok = false;
    }
    free(ids);
    return ok;
}

static bool execute_transfers_atomic(JSContext *ctx, const JamWebCtx *wc, CloneGraph *g) {
    /* Pass 1: validate & snapshot ALL transferables before detaching ANY. */
    for (size_t i = 0; i < g->transfer_len; i++) {
        CloneNode *n = &g->nodes[g->transfer_nodes[i]];
        if (JS_IsImmutableArrayBuffer(n->val) == 1) {
            jam_web_throw_dom_exception(ctx, "Cannot transfer an immutable ArrayBuffer", "DataCloneError");
            return false;
        }
        if (!snapshot_array_buffer(ctx, wc, n->val, n)) {
            return false;
        }
    }
    /* Pass 2: detach ALL transferables now that validation + serialization succeeded. */
    for (size_t i = 0; i < g->transfer_len; i++) {
        CloneNode *n = &g->nodes[g->transfer_nodes[i]];
        JS_DetachArrayBuffer(ctx, n->val);
    }
    return true;
}

JSValue jam_web_fn_structured_clone(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!jam_web_require_args(ctx, argc, 1, "structuredClone")) return JS_EXCEPTION;
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) return JS_ThrowInternalError(ctx, "web context missing");

    /* Fast path when no options are provided and input is a cloneable primitive. */
    if (argc < 2 || JS_IsUndefined(argv[1]) || JS_IsNull(argv[1])) {
        if (is_prim_cloneable(argv[0])) {
            return JS_DupValue(ctx, argv[0]);
        }
        if (JS_IsSymbol(argv[0])) {
            return jam_web_throw_dom_exception(ctx, "Symbol cannot be cloned", "DataCloneError");
        }
    }

    CloneGraph g;
    memset(&g, 0, sizeof(g));
    JSValue *deser = NULL;
    JSValue ret = JS_EXCEPTION;

    /* 1. Validate options & pre-register transfer list before serializing value. */
    JSValue opts = (argc >= 2) ? argv[1] : JS_UNDEFINED;
    if (!collect_transfer_list(ctx, wc, opts, &g)) {
        goto done;
    }

    /* 2. Phase 1: serialize value graph without detaching any transferables. */
    uint32_t root_idx = serialize_value(ctx, wc, &g, argv[0], 0u);
    if (root_idx == UINT32_MAX) {
        goto done;
    }

    /* 3. Atomically validate, snapshot, and detach all transferables. */
    if (!execute_transfers_atomic(ctx, wc, &g)) {
        goto done;
    }

    /* 4. Phase 2: deserialize graph with cycle-safe shell allocation. */
    deser = (JSValue *)malloc(g.len * sizeof(JSValue));
    if (!deser) {
        JS_ThrowOutOfMemory(ctx);
        goto done;
    }
    for (size_t i = 0; i < g.len; i++) {
        deser[i] = JS_UNINITIALIZED;
    }
    ret = deserialize_node(ctx, wc, &g, deser, root_idx);

done:
    if (deser) {
        for (size_t i = 0; i < g.len; i++) {
            if (!JS_IsUninitialized(deser[i])) {
                JS_FreeValue(ctx, deser[i]);
            }
        }
        free(deser);
    }
    graph_free(ctx, &g);
    return ret;
}
