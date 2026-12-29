#include "web_qjs_internal.h"

#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* ---- PairIterator (shared live iterator for URLSearchParams & FormData) ---- */

static JSValue pair_iter_next(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JSPairIter *it = cls ? (JSPairIter *)JS_GetOpaque2(ctx, this_val, cls->pair_iter) : NULL;
    if (!it) return JS_EXCEPTION;

    JSValue val = JS_UNDEFINED;
    bool done = true;
    if (!it->exhausted) {
        JSClassID target_cls = it->is_fd ? cls->form_data : cls->url_search_params;
        JSPairList *pl = (JSPairList *)JS_GetOpaque(it->target, target_cls);
        if (pl && it->index < pl->len) {
            const JsPair *p = &pl->pairs[it->index++];
            done = false;
            if (it->kind == 1) {
                val = JS_DupValue(ctx, p->key);
            } else if (it->kind == 2) {
                val = JS_DupValue(ctx, p->val);
            } else {
                val = JS_NewArray(ctx);
                if (JS_IsException(val)) return JS_EXCEPTION;
                if (JS_DefinePropertyValueUint32(ctx, val, 0, JS_DupValue(ctx, p->key), JS_PROP_C_W_E) < 0 ||
                    JS_DefinePropertyValueUint32(ctx, val, 1, JS_DupValue(ctx, p->val), JS_PROP_C_W_E) < 0) {
                    JS_FreeValue(ctx, val);
                    return JS_EXCEPTION;
                }
            }
        } else {
            it->exhausted = 1;
            JS_FreeValue(ctx, it->target);
            it->target = JS_UNDEFINED;
        }
    }
    JSValue res = JS_NewObject(ctx);
    if (JS_IsException(res)) {
        JS_FreeValue(ctx, val);
        return JS_EXCEPTION;
    }
    if (JS_DefinePropertyValueStr(ctx, res, "value", val, JS_PROP_C_W_E) < 0 ||
        JS_DefinePropertyValueStr(ctx, res, "done", JS_NewBool(ctx, done), JS_PROP_C_W_E) < 0) {
        JS_FreeValue(ctx, res);
        return JS_EXCEPTION;
    }
    return res;
}

static JSValue make_pair_iter(JSContext *ctx, JSValueConst target, int kind, int is_fd) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!cls || !wc) return JS_ThrowInternalError(ctx, "web context missing");
    JSValue *slot = is_fd ? &wc->fd_iter_proto : &wc->usp_iter_proto;
    if (JS_IsUndefined(*slot)) {
        JSValue p = JS_NewObjectProto(ctx, wc->iter_proto);
        if (JS_IsException(p)) return JS_EXCEPTION;
        JSValue next_fn = JS_NewCFunction(ctx, pair_iter_next, "next", 0);
        if (JS_IsException(next_fn)) {
            JS_FreeValue(ctx, p);
            return JS_EXCEPTION;
        }
        JSAtom tag_atom = JS_ValueToAtom(ctx, wc->sym_tag);
        if (tag_atom == JS_ATOM_NULL) {
            JS_FreeValue(ctx, next_fn);
            JS_FreeValue(ctx, p);
            return JS_EXCEPTION;
        }
        if (JS_DefinePropertyValueStr(ctx, p, "next", next_fn, JS_PROP_C_W_E) < 0 ||
            JS_DefinePropertyValue(ctx, p, tag_atom,
                JS_NewString(ctx, is_fd ? "FormData Iterator" : "URLSearchParams Iterator"),
                JS_PROP_CONFIGURABLE) < 0) {
            JS_FreeAtom(ctx, tag_atom);
            JS_FreeValue(ctx, p);
            return JS_EXCEPTION;
        }
        JS_FreeAtom(ctx, tag_atom);
        *slot = p;
    }
    JSValue it_obj = JS_NewObjectProtoClass(ctx, *slot, cls->pair_iter);
    if (JS_IsException(it_obj)) return JS_EXCEPTION;
    JSPairIter *it = (JSPairIter *)js_mallocz(ctx, sizeof(*it));
    if (!it) {
        JS_FreeValue(ctx, it_obj);
        return JS_ThrowOutOfMemory(ctx);
    }
    it->target = JS_DupValue(ctx, target);
    it->kind = (uint8_t)kind;
    it->is_fd = (uint8_t)is_fd;
    JS_SetOpaque(it_obj, it);
    return it_obj;
}

/* ---- PairList helpers ---- */

static bool pair_list_push(JSContext *ctx, JSPairList *pl, JSValue key, JSValue val) {
    if (pl->len == pl->cap) {
        size_t ncap = pl->cap == 0 ? 4 : pl->cap * 2;
        if (ncap < pl->cap || ncap > SIZE_MAX / sizeof(JsPair)) {
            JS_FreeValue(ctx, key);
            JS_FreeValue(ctx, val);
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        JsPair *np = (JsPair *)js_realloc(ctx, pl->pairs, ncap * sizeof(JsPair));
        if (!np) {
            JS_FreeValue(ctx, key);
            JS_FreeValue(ctx, val);
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        pl->pairs = np;
        pl->cap = ncap;
    }
    pl->pairs[pl->len].key = key;
    pl->pairs[pl->len].val = val;
    pl->len++;
    return true;
}

static void pair_list_clear(JSContext *ctx, JSPairList *pl) {
    for (size_t i = 0; i < pl->len; i++) {
        JS_FreeValue(ctx, pl->pairs[i].key);
        JS_FreeValue(ctx, pl->pairs[i].val);
    }
    js_free(ctx, pl->pairs);
    pl->pairs = NULL;
    pl->len = 0;
    pl->cap = 0;
}

static bool js_str_eq(JSContext *ctx, JSValueConst a, JSValueConst b) {
    size_t la = 0, lb = 0;
    const char *sa = JS_ToCStringLen2(ctx, &la, a, 0);
    const char *sb = JS_ToCStringLen2(ctx, &lb, b, 0);
    bool eq = sa && sb && la == lb && (la == 0 || memcmp(sa, sb, la) == 0);
    if (sa) JS_FreeCString(ctx, sa);
    if (sb) JS_FreeCString(ctx, sb);
    return eq;
}

static bool pack_pairs(JSContext *ctx, const JSPairList *pl, uint8_t **out_buf, size_t *out_len) {
    *out_buf = NULL;
    *out_len = 0;
    if (pl->len > UINT32_MAX) {
        JS_ThrowOutOfMemory(ctx);
        return false;
    }
    size_t total = 4;
    for (size_t i = 0; i < pl->len; i++) {
        size_t kl = 0, vl = 0;
        const char *ks = JS_ToCStringLen2(ctx, &kl, pl->pairs[i].key, 0);
        const char *vs = JS_ToCStringLen2(ctx, &vl, pl->pairs[i].val, 0);
        if (!ks || !vs || kl > UINT32_MAX || vl > UINT32_MAX ||
            kl > SIZE_MAX - 8 || vl > SIZE_MAX - 8 - kl || total > SIZE_MAX - (8 + kl + vl)) {
            if (ks) JS_FreeCString(ctx, ks);
            if (vs) JS_FreeCString(ctx, vs);
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        total += 8 + kl + vl;
        JS_FreeCString(ctx, ks);
        JS_FreeCString(ctx, vs);
    }
    uint8_t *buf = (uint8_t *)js_malloc(ctx, total);
    if (!buf) {
        JS_ThrowOutOfMemory(ctx);
        return false;
    }
    write_u32_le(buf, (uint32_t)pl->len);
    size_t pos = 4;
    for (size_t i = 0; i < pl->len; i++) {
        size_t kl = 0, vl = 0;
        const char *ks = JS_ToCStringLen2(ctx, &kl, pl->pairs[i].key, 0);
        const char *vs = JS_ToCStringLen2(ctx, &vl, pl->pairs[i].val, 0);
        if (!ks || !vs || pos + 8 + kl + vl > total) {
            if (ks) JS_FreeCString(ctx, ks);
            if (vs) JS_FreeCString(ctx, vs);
            js_free(ctx, buf);
            JS_ThrowInternalError(ctx, "pair packing failed");
            return false;
        }
        write_u32_le(buf + pos, (uint32_t)kl); pos += 4;
        if (kl > 0) memcpy(buf + pos, ks, kl); pos += kl;
        write_u32_le(buf + pos, (uint32_t)vl); pos += 4;
        if (vl > 0) memcpy(buf + pos, vs, vl); pos += vl;
        JS_FreeCString(ctx, ks);
        JS_FreeCString(ctx, vs);
    }
    *out_buf = buf;
    *out_len = total;
    return true;
}

static bool unpack_pairs_into(JSContext *ctx, const uint8_t *buf, size_t len, JSPairList *pl) {
    if (len < 4) return true;
    uint32_t count = read_u32_le(buf);
    size_t pos = 4;
    if ((size_t)count > (len - pos) / 8u) return false;
    for (uint32_t i = 0; i < count; i++) {
        if (len - pos < 4) return false;
        uint32_t kl = read_u32_le(buf + pos); pos += 4;
        if (kl > len - pos) return false;
        JSValue k = JS_NewStringLen(ctx, kl > 0 ? (const char *)(buf + pos) : "", kl);
        pos += kl;
        if (JS_IsException(k) || len - pos < 4) {
            JS_FreeValue(ctx, k);
            return false;
        }
        uint32_t vl = read_u32_le(buf + pos); pos += 4;
        if (vl > len - pos) {
            JS_FreeValue(ctx, k);
            return false;
        }
        JSValue v = JS_NewStringLen(ctx, vl > 0 ? (const char *)(buf + pos) : "", vl);
        pos += vl;
        if (JS_IsException(v)) {
            JS_FreeValue(ctx, k);
            return false;
        }
        if (!pair_list_push(ctx, pl, k, v)) return false;
    }
    return true;
}

static bool load_usp_from_bytes(JSContext *ctx, const uint8_t *raw, size_t raw_len, JSPairList *pl) {
    uint8_t stack[256];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t out_len = 0;
    int32_t rc = jam_web_urlsp_parse(safe_cp(raw, raw_len), raw_len, buf, cap, &out_len, 1);
    if (rc == WEB_RC_BUF_TOO_SMALL) {
        cap = (size_t)out_len;
        buf = (uint8_t *)js_malloc(ctx, cap > 0 ? cap : 1);
        if (!buf) {
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        rc = jam_web_urlsp_parse(safe_cp(raw, raw_len), raw_len, safe_mp(buf, cap), cap, &out_len, 1);
    }
    bool ok = (rc == WEB_RC_OK) && unpack_pairs_into(ctx, buf, (size_t)out_len, pl);
    if (buf != stack) js_free(ctx, buf);
    return ok;
}

static bool serialize_usp(JSContext *ctx, const JSPairList *pl, uint8_t **out_buf, size_t *out_len) {
    *out_buf = NULL;
    *out_len = 0;
    uint8_t *packed = NULL;
    size_t packed_len = 0;
    if (!pack_pairs(ctx, pl, &packed, &packed_len)) return false;

    uint8_t stack[256];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t slen = 0;
    int32_t rc = jam_web_urlsp_serialize(safe_cp(packed, packed_len), packed_len, buf, cap, &slen, 1);
    if (rc == WEB_RC_BUF_TOO_SMALL) {
        cap = (size_t)slen;
        buf = (uint8_t *)js_malloc(ctx, cap > 0 ? cap : 1);
        if (!buf) {
            js_free(ctx, packed);
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        rc = jam_web_urlsp_serialize(safe_cp(packed, packed_len), packed_len, safe_mp(buf, cap), cap, &slen, 1);
    }
    js_free(ctx, packed);
    if (rc != WEB_RC_OK) {
        if (buf != stack) js_free(ctx, buf);
        return false;
    }
    if (slen > 0) {
        uint8_t *res = (uint8_t *)js_malloc(ctx, (size_t)slen);
        if (!res) {
            if (buf != stack) js_free(ctx, buf);
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        memcpy(res, buf, (size_t)slen);
        *out_buf = res;
        *out_len = (size_t)slen;
    }
    if (buf != stack) js_free(ctx, buf);
    return true;
}

static void apply_url_setter_bytes(JSContext *ctx, JSValueConst url_obj, uint32_t field_id, const uint8_t *val, size_t val_len, bool from_sp);

static bool sync_usp_to_url(JSContext *ctx, const JSPairList *pl) {
    if (!JS_IsObject(pl->url_obj)) return true;
    uint8_t *ser = NULL;
    size_t ser_len = 0;
    if (!serialize_usp(ctx, pl, &ser, &ser_len)) return false;
    if (ser_len > 0) {
        if (ser_len == SIZE_MAX) {
            js_free(ctx, ser);
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        uint8_t *q = (uint8_t *)js_malloc(ctx, ser_len + 1);
        if (!q) {
            js_free(ctx, ser);
            JS_ThrowOutOfMemory(ctx);
            return false;
        }
        q[0] = '?';
        memcpy(q + 1, ser, ser_len);
        apply_url_setter_bytes(ctx, pl->url_obj, URL_SET_SEARCH, q, ser_len + 1, true);
        js_free(ctx, q);
        js_free(ctx, ser);
    } else {
        apply_url_setter_bytes(ctx, pl->url_obj, URL_SET_SEARCH, NULL, 0, true);
    }
    return !JS_HasException(ctx);
}

static void iterator_close_on_err(JSContext *ctx, JSValueConst iter) {
    bool had_exc = JS_HasException(ctx);
    JSValue saved = had_exc ? JS_GetException(ctx) : JS_UNDEFINED;
    JSValue ret_fn = JS_GetPropertyStr(ctx, iter, "return");
    if (JS_IsException(ret_fn)) {
        if (had_exc) {
            JS_FreeValue(ctx, JS_GetException(ctx));
            JS_Throw(ctx, saved);
        }
        return;
    }
    if (JS_IsFunction(ctx, ret_fn)) {
        JSValue r = JS_Call(ctx, ret_fn, iter, 0, NULL);
        if (JS_IsException(r)) {
            if (had_exc) {
                JS_FreeValue(ctx, JS_GetException(ctx));
                JS_Throw(ctx, saved);
            }
            JS_FreeValue(ctx, ret_fn);
            return;
        }
        if (!had_exc && !is_obj_or_fn(ctx, r)) {
            JS_FreeValue(ctx, r);
            JS_FreeValue(ctx, ret_fn);
            JS_ThrowTypeError(ctx, "Iterator result is not an object");
            return;
        }
        JS_FreeValue(ctx, r);
    }
    JS_FreeValue(ctx, ret_fn);
    if (had_exc) JS_Throw(ctx, saved);
}

/* ---- URLSearchParams (WHATWG URL §6.1) ---- */

static JSValue new_usp_object(JSContext *ctx, JSValueConst proto) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JSValue obj = JS_NewObjectProtoClass(ctx, proto, cls->url_search_params);
    if (JS_IsException(obj)) return JS_EXCEPTION;
    JSPairList *pl = (JSPairList *)js_mallocz(ctx, sizeof(*pl));
    if (!pl) {
        JS_FreeValue(ctx, obj);
        return JS_ThrowOutOfMemory(ctx);
    }
    pl->url_obj = JS_UNDEFINED;
    JS_SetOpaque(obj, pl);
    return obj;
}

static JSValue usp_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    JamWebCtx *wc = jam_web_get_ctx(ctx);
    if (!wc) return JS_ThrowInternalError(ctx, "web context missing");
    JSValue proto = jam_web_resolve_subclass_proto(ctx, new_target, GID_URL_SEARCH_PARAMS);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    JSValue obj = new_usp_object(ctx, proto);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) return JS_EXCEPTION;
    JSPairList *pl = (JSPairList *)JS_GetOpaque(obj, jam_web_get_cls(ctx)->url_search_params);

    if (argc >= 1 && !JS_IsUndefined(argv[0])) {
        if (JS_IsString(argv[0])) {
            uint8_t *raw = NULL;
            size_t raw_len = 0;
            if (!jam_web_str_to_usv(ctx, argv[0], &raw, &raw_len, NULL, NULL)) {
                JS_FreeValue(ctx, obj);
                return JS_EXCEPTION;
            }
            bool ok = load_usp_from_bytes(ctx, raw, raw_len, pl);
            js_free(ctx, raw);
            if (!ok) {
                JS_FreeValue(ctx, obj);
                return JS_EXCEPTION;
            }
        } else if (is_obj_or_fn(ctx, argv[0])) {
            JSAtom iter_atom = JS_ValueToAtom(ctx, wc->sym_iter);
            JSValue iter_fn = iter_atom != JS_ATOM_NULL ? JS_GetProperty(ctx, argv[0], iter_atom) : JS_EXCEPTION;
            if (JS_IsException(iter_fn)) {
                if (iter_atom != JS_ATOM_NULL) JS_FreeAtom(ctx, iter_atom);
                JS_FreeValue(ctx, obj);
                return JS_EXCEPTION;
            }
            if (JS_IsFunction(ctx, iter_fn)) {
                JSValue iter = JS_Call(ctx, iter_fn, argv[0], 0, NULL);
                JS_FreeValue(ctx, iter_fn);
                if (JS_IsException(iter)) {
                    JS_FreeAtom(ctx, iter_atom);
                    JS_FreeValue(ctx, obj);
                    return JS_EXCEPTION;
                }
                if (!is_obj_or_fn(ctx, iter)) {
                    JS_FreeValue(ctx, iter);
                    JS_FreeAtom(ctx, iter_atom);
                    JS_FreeValue(ctx, obj);
                    return JS_ThrowTypeError(ctx, "Iterator result is not an object");
                }
                JSValue next_fn = JS_GetPropertyStr(ctx, iter, "next");
                if (JS_IsException(next_fn)) {
                    JS_FreeValue(ctx, iter);
                    JS_FreeAtom(ctx, iter_atom);
                    JS_FreeValue(ctx, obj);
                    return JS_EXCEPTION;
                }
                for (;;) {
                    JSValue step = JS_Call(ctx, next_fn, iter, 0, NULL);
                    if (JS_IsException(step)) goto iter_fail;
                    if (!is_obj_or_fn(ctx, step)) {
                        JS_FreeValue(ctx, step);
                        JS_ThrowTypeError(ctx, "Iterator result is not an object");
                        goto iter_fail;
                    }
                    JSValue dv = JS_GetPropertyStr(ctx, step, "done");
                    if (JS_IsException(dv)) { JS_FreeValue(ctx, step); goto iter_fail; }
                    int done = JS_ToBool(ctx, dv);
                    JS_FreeValue(ctx, dv);
                    if (done < 0) { JS_FreeValue(ctx, step); goto iter_fail; }
                    if (done) { JS_FreeValue(ctx, step); break; }

                    JSValue item = JS_GetPropertyStr(ctx, step, "value");
                    JS_FreeValue(ctx, step);
                    if (JS_IsException(item)) goto iter_fail;
                    if (!is_obj_or_fn(ctx, item)) {
                        JS_FreeValue(ctx, item);
                        iterator_close_on_err(ctx, iter);
                        if (!JS_HasException(ctx)) JS_ThrowTypeError(ctx, "Failed to construct URLSearchParams: sequence element is not iterable");
                        goto iter_fail;
                    }
                    JSValue i_fn = JS_GetProperty(ctx, item, iter_atom);
                    if (JS_IsException(i_fn)) { JS_FreeValue(ctx, item); goto iter_fail; }
                    if (!JS_IsFunction(ctx, i_fn)) {
                        JS_FreeValue(ctx, i_fn);
                        JS_FreeValue(ctx, item);
                        iterator_close_on_err(ctx, iter);
                        if (!JS_HasException(ctx)) JS_ThrowTypeError(ctx, "Failed to construct URLSearchParams: sequence element is not iterable");
                        goto iter_fail;
                    }
                    JSValue i_it = JS_Call(ctx, i_fn, item, 0, NULL);
                    JS_FreeValue(ctx, i_fn);
                    JS_FreeValue(ctx, item);
                    if (JS_IsException(i_it)) goto iter_fail;
                    if (!is_obj_or_fn(ctx, i_it)) {
                        JS_FreeValue(ctx, i_it);
                        iterator_close_on_err(ctx, iter);
                        if (!JS_HasException(ctx)) JS_ThrowTypeError(ctx, "Iterator result is not an object");
                        goto iter_fail;
                    }
                    JSValue n2 = JS_GetPropertyStr(ctx, i_it, "next");
                    if (JS_IsException(n2)) { JS_FreeValue(ctx, i_it); goto iter_fail; }
                    JSValue e0 = JS_UNDEFINED, e1 = JS_UNDEFINED;
                    int cnt = 0;
                    for (;;) {
                        JSValue s2 = JS_Call(ctx, n2, i_it, 0, NULL);
                        if (JS_IsException(s2)) {
                            JS_FreeValue(ctx, e0); JS_FreeValue(ctx, e1);
                            JS_FreeValue(ctx, n2); JS_FreeValue(ctx, i_it);
                            goto iter_fail;
                        }
                        if (!is_obj_or_fn(ctx, s2)) {
                            JS_FreeValue(ctx, s2);
                            JS_FreeValue(ctx, e0); JS_FreeValue(ctx, e1);
                            JS_FreeValue(ctx, n2); JS_FreeValue(ctx, i_it);
                            iterator_close_on_err(ctx, iter);
                            if (!JS_HasException(ctx)) JS_ThrowTypeError(ctx, "Iterator result is not an object");
                            goto iter_fail;
                        }
                        JSValue d2 = JS_GetPropertyStr(ctx, s2, "done");
                        if (JS_IsException(d2)) {
                            JS_FreeValue(ctx, s2);
                            JS_FreeValue(ctx, e0); JS_FreeValue(ctx, e1);
                            JS_FreeValue(ctx, n2); JS_FreeValue(ctx, i_it);
                            goto iter_fail;
                        }
                        int is_d2 = JS_ToBool(ctx, d2);
                        JS_FreeValue(ctx, d2);
                        if (is_d2 < 0) {
                            JS_FreeValue(ctx, s2);
                            JS_FreeValue(ctx, e0); JS_FreeValue(ctx, e1);
                            JS_FreeValue(ctx, n2); JS_FreeValue(ctx, i_it);
                            goto iter_fail;
                        }
                        if (is_d2) { JS_FreeValue(ctx, s2); break; }
                        JSValue v2 = JS_GetPropertyStr(ctx, s2, "value");
                        JS_FreeValue(ctx, s2);
                        if (JS_IsException(v2)) {
                            JS_FreeValue(ctx, e0); JS_FreeValue(ctx, e1);
                            JS_FreeValue(ctx, n2); JS_FreeValue(ctx, i_it);
                            goto iter_fail;
                        }
                        if (cnt == 0) e0 = v2;
                        else if (cnt == 1) e1 = v2;
                        else JS_FreeValue(ctx, v2);
                        cnt++;
                        if (cnt > 2) {
                            iterator_close_on_err(ctx, i_it);
                            break;
                        }
                    }
                    JS_FreeValue(ctx, n2);
                    JS_FreeValue(ctx, i_it);
                    if (cnt != 2) {
                        JS_FreeValue(ctx, e0); JS_FreeValue(ctx, e1);
                        iterator_close_on_err(ctx, iter);
                        if (!JS_HasException(ctx)) JS_ThrowTypeError(ctx, "Failed to construct URLSearchParams: sequence tuple must have length 2");
                        goto iter_fail;
                    }
                    uint8_t *kb = NULL, *vb = NULL;
                    size_t kl = 0, vl = 0;
                    JSValue ks = JS_UNDEFINED, vs = JS_UNDEFINED;
                    bool okk = jam_web_str_to_usv(ctx, e0, &kb, &kl, NULL, &ks);
                    JS_FreeValue(ctx, e0);
                    js_free(ctx, kb);
                    bool okv = okk && jam_web_str_to_usv(ctx, e1, &vb, &vl, NULL, &vs);
                    JS_FreeValue(ctx, e1);
                    js_free(ctx, vb);
                    if (!okv || !pair_list_push(ctx, pl, ks, vs)) {
                        if (okk && !okv) JS_FreeValue(ctx, ks);
                        goto iter_fail;
                    }
                }
                JS_FreeValue(ctx, next_fn);
                JS_FreeValue(ctx, iter);
                JS_FreeAtom(ctx, iter_atom);
                return obj;
            iter_fail:
                JS_FreeValue(ctx, next_fn);
                JS_FreeValue(ctx, iter);
                JS_FreeAtom(ctx, iter_atom);
                JS_FreeValue(ctx, obj);
                return JS_EXCEPTION;
            }
            JS_FreeAtom(ctx, iter_atom);
            if (!JS_IsUndefined(iter_fn) && !JS_IsNull(iter_fn)) {
                JS_FreeValue(ctx, iter_fn);
                JS_FreeValue(ctx, obj);
                return JS_ThrowTypeError(ctx, "Failed to construct URLSearchParams: object is not iterable");
            }
            JS_FreeValue(ctx, iter_fn);

            /* Record<USVString, USVString>: own enumerable string keys; deduplicate on surrogate collision. */
            JSPropertyEnum *tab = NULL;
            uint32_t klen = 0;
            if (JS_GetOwnPropertyNames(ctx, &tab, &klen, argv[0], JS_GPN_STRING_MASK | JS_GPN_ENUM_ONLY) < 0) {
                JS_FreeValue(ctx, obj);
                return JS_EXCEPTION;
            }
            bool any_sur = false;
            for (uint32_t i = 0; i < klen; i++) {
                JSValue kv = JS_AtomToString(ctx, tab[i].atom);
                if (JS_IsException(kv)) {
                    JS_FreePropertyEnum(ctx, tab, klen);
                    JS_FreeValue(ctx, obj);
                    return JS_EXCEPTION;
                }
                JSValue vv = JS_GetProperty(ctx, argv[0], tab[i].atom);
                if (JS_IsException(vv)) {
                    JS_FreeValue(ctx, kv);
                    JS_FreePropertyEnum(ctx, tab, klen);
                    JS_FreeValue(ctx, obj);
                    return JS_EXCEPTION;
                }
                uint8_t *kb = NULL, *vb = NULL;
                size_t kl = 0, vl = 0;
                bool rep = false;
                JSValue ks = JS_UNDEFINED, vs = JS_UNDEFINED;
                bool ok = jam_web_str_to_usv(ctx, kv, &kb, &kl, &rep, &ks) &&
                          jam_web_str_to_usv(ctx, vv, &vb, &vl, NULL, &vs);
                JS_FreeValue(ctx, kv);
                JS_FreeValue(ctx, vv);
                js_free(ctx, kb);
                js_free(ctx, vb);
                if (!ok) {
                    JS_FreeValue(ctx, ks);
                    JS_FreeValue(ctx, vs);
                    JS_FreePropertyEnum(ctx, tab, klen);
                    JS_FreeValue(ctx, obj);
                    return JS_EXCEPTION;
                }
                if (rep) any_sur = true;
                bool replaced = false;
                if (any_sur) {
                    for (size_t j = 0; j < pl->len; j++) {
                        if (js_str_eq(ctx, pl->pairs[j].key, ks)) {
                            JS_FreeValue(ctx, pl->pairs[j].val);
                            pl->pairs[j].val = vs;
                            JS_FreeValue(ctx, ks);
                            replaced = true;
                            break;
                        }
                    }
                }
                if (!replaced && !pair_list_push(ctx, pl, ks, vs)) {
                    JS_FreePropertyEnum(ctx, tab, klen);
                    JS_FreeValue(ctx, obj);
                    return JS_EXCEPTION;
                }
            }
            JS_FreePropertyEnum(ctx, tab, klen);
        } else {
            uint8_t *raw = NULL;
            size_t raw_len = 0;
            if (!jam_web_str_to_usv(ctx, argv[0], &raw, &raw_len, NULL, NULL)) {
                JS_FreeValue(ctx, obj);
                return JS_EXCEPTION;
            }
            bool ok = load_usp_from_bytes(ctx, raw, raw_len, pl);
            js_free(ctx, raw);
            if (!ok) {
                JS_FreeValue(ctx, obj);
                return JS_EXCEPTION;
            }
        }
    }
    return obj;
}

static JSValue usp_get_size(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JSPairList *pl = cls ? (JSPairList *)JS_GetOpaque2(ctx, this_val, cls->url_search_params) : NULL;
    return pl ? JS_NewUint32(ctx, (uint32_t)pl->len) : JS_EXCEPTION;
}

static bool coerce_pair_str(JSContext *ctx, JSValueConst v, bool is_usv, JSValue *out) {
    if (!is_usv) {
        JSValue s = JS_ToString(ctx, v);
        if (JS_IsException(s)) return false;
        *out = s;
        return true;
    }
    uint8_t *tmp = NULL;
    size_t len = 0;
    bool ok = jam_web_str_to_usv(ctx, v, &tmp, &len, NULL, out);
    js_free(ctx, tmp);
    return ok;
}

static JSValue pair_op_append(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, JSClassID cid, bool is_usv, bool sync_url) {
    JSPairList *pl = (JSPairList *)JS_GetOpaque2(ctx, this_val, cid);
    if (!pl || !jam_web_require_args(ctx, argc, 2, "")) return JS_EXCEPTION;
    JSValue ks = JS_UNDEFINED, vs = JS_UNDEFINED;
    if (!coerce_pair_str(ctx, argv[0], is_usv, &ks)) return JS_EXCEPTION;
    if (!coerce_pair_str(ctx, argv[1], is_usv, &vs)) { JS_FreeValue(ctx, ks); return JS_EXCEPTION; }
    if (!pair_list_push(ctx, pl, ks, vs)) return JS_EXCEPTION;
    return (!sync_url || sync_usp_to_url(ctx, pl)) ? JS_UNDEFINED : JS_EXCEPTION;
}

static JSValue pair_op_delete(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, JSClassID cid, bool is_usv, bool allow_val, bool sync_url) {
    JSPairList *pl = (JSPairList *)JS_GetOpaque2(ctx, this_val, cid);
    if (!pl || !jam_web_require_args(ctx, argc, 1, "")) return JS_EXCEPTION;
    JSValue ks = JS_UNDEFINED, vs = JS_UNDEFINED;
    bool has_v = allow_val && argc >= 2 && !JS_IsUndefined(argv[1]);
    if (!coerce_pair_str(ctx, argv[0], is_usv, &ks)) return JS_EXCEPTION;
    if (has_v && !coerce_pair_str(ctx, argv[1], is_usv, &vs)) { JS_FreeValue(ctx, ks); return JS_EXCEPTION; }
    size_t w = 0;
    for (size_t i = 0; i < pl->len; i++) {
        if (js_str_eq(ctx, pl->pairs[i].key, ks) && (!has_v || js_str_eq(ctx, pl->pairs[i].val, vs))) {
            JS_FreeValue(ctx, pl->pairs[i].key);
            JS_FreeValue(ctx, pl->pairs[i].val);
        } else {
            pl->pairs[w++] = pl->pairs[i];
        }
    }
    pl->len = w;
    JS_FreeValue(ctx, ks);
    JS_FreeValue(ctx, vs);
    return (!sync_url || sync_usp_to_url(ctx, pl)) ? JS_UNDEFINED : JS_EXCEPTION;
}

static JSValue pair_op_get(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, JSClassID cid, bool is_usv) {
    JSPairList *pl = (JSPairList *)JS_GetOpaque2(ctx, this_val, cid);
    if (!pl || !jam_web_require_args(ctx, argc, 1, "")) return JS_EXCEPTION;
    JSValue ks = JS_UNDEFINED;
    if (!coerce_pair_str(ctx, argv[0], is_usv, &ks)) return JS_EXCEPTION;
    JSValue ret = JS_NULL;
    for (size_t i = 0; i < pl->len; i++) {
        if (js_str_eq(ctx, pl->pairs[i].key, ks)) {
            ret = JS_DupValue(ctx, pl->pairs[i].val);
            break;
        }
    }
    JS_FreeValue(ctx, ks);
    return ret;
}

static JSValue pair_op_get_all(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, JSClassID cid, bool is_usv) {
    JSPairList *pl = (JSPairList *)JS_GetOpaque2(ctx, this_val, cid);
    if (!pl || !jam_web_require_args(ctx, argc, 1, "")) return JS_EXCEPTION;
    JSValue ks = JS_UNDEFINED;
    if (!coerce_pair_str(ctx, argv[0], is_usv, &ks)) return JS_EXCEPTION;
    JSValue arr = JS_NewArray(ctx);
    if (JS_IsException(arr)) { JS_FreeValue(ctx, ks); return JS_EXCEPTION; }
    uint32_t idx = 0;
    for (size_t i = 0; i < pl->len; i++) {
        if (js_str_eq(ctx, pl->pairs[i].key, ks)) {
            if (JS_DefinePropertyValueUint32(ctx, arr, idx++, JS_DupValue(ctx, pl->pairs[i].val), JS_PROP_C_W_E) < 0) {
                JS_FreeValue(ctx, arr);
                JS_FreeValue(ctx, ks);
                return JS_EXCEPTION;
            }
        }
    }
    JS_FreeValue(ctx, ks);
    return arr;
}

static JSValue pair_op_has(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, JSClassID cid, bool is_usv, bool allow_val) {
    JSPairList *pl = (JSPairList *)JS_GetOpaque2(ctx, this_val, cid);
    if (!pl || !jam_web_require_args(ctx, argc, 1, "")) return JS_EXCEPTION;
    JSValue ks = JS_UNDEFINED, vs = JS_UNDEFINED;
    bool has_v = allow_val && argc >= 2 && !JS_IsUndefined(argv[1]);
    if (!coerce_pair_str(ctx, argv[0], is_usv, &ks)) return JS_EXCEPTION;
    if (has_v && !coerce_pair_str(ctx, argv[1], is_usv, &vs)) { JS_FreeValue(ctx, ks); return JS_EXCEPTION; }
    bool found = false;
    for (size_t i = 0; i < pl->len; i++) {
        if (js_str_eq(ctx, pl->pairs[i].key, ks) && (!has_v || js_str_eq(ctx, pl->pairs[i].val, vs))) {
            found = true;
            break;
        }
    }
    JS_FreeValue(ctx, ks);
    JS_FreeValue(ctx, vs);
    return JS_NewBool(ctx, found);
}

static JSValue pair_op_set(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, JSClassID cid, bool is_usv, bool sync_url) {
    JSPairList *pl = (JSPairList *)JS_GetOpaque2(ctx, this_val, cid);
    if (!pl || !jam_web_require_args(ctx, argc, 2, "")) return JS_EXCEPTION;
    JSValue ks = JS_UNDEFINED, vs = JS_UNDEFINED;
    if (!coerce_pair_str(ctx, argv[0], is_usv, &ks)) return JS_EXCEPTION;
    if (!coerce_pair_str(ctx, argv[1], is_usv, &vs)) { JS_FreeValue(ctx, ks); return JS_EXCEPTION; }
    bool found = false;
    size_t w = 0;
    for (size_t i = 0; i < pl->len; i++) {
        if (js_str_eq(ctx, pl->pairs[i].key, ks)) {
            if (!found) {
                JS_FreeValue(ctx, pl->pairs[i].val);
                pl->pairs[i].val = JS_DupValue(ctx, vs);
                pl->pairs[w++] = pl->pairs[i];
                found = true;
            } else {
                JS_FreeValue(ctx, pl->pairs[i].key);
                JS_FreeValue(ctx, pl->pairs[i].val);
            }
        } else {
            pl->pairs[w++] = pl->pairs[i];
        }
    }
    pl->len = w;
    if (!found) {
        if (!pair_list_push(ctx, pl, ks, vs)) return JS_EXCEPTION;
    } else {
        JS_FreeValue(ctx, ks);
        JS_FreeValue(ctx, vs);
    }
    return (!sync_url || sync_usp_to_url(ctx, pl)) ? JS_UNDEFINED : JS_EXCEPTION;
}

static JSValue usp_append(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return cls ? pair_op_append(ctx, this_val, argc, argv, cls->url_search_params, true, true) : JS_EXCEPTION;
}
static JSValue usp_delete(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return cls ? pair_op_delete(ctx, this_val, argc, argv, cls->url_search_params, true, true, true) : JS_EXCEPTION;
}
static JSValue usp_get(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return cls ? pair_op_get(ctx, this_val, argc, argv, cls->url_search_params, true) : JS_EXCEPTION;
}
static JSValue usp_get_all(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return cls ? pair_op_get_all(ctx, this_val, argc, argv, cls->url_search_params, true) : JS_EXCEPTION;
}
static JSValue usp_has(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return cls ? pair_op_has(ctx, this_val, argc, argv, cls->url_search_params, true, true) : JS_EXCEPTION;
}
static JSValue usp_set(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return cls ? pair_op_set(ctx, this_val, argc, argv, cls->url_search_params, true, true) : JS_EXCEPTION;
}

static JSValue usp_sort(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JSPairList *pl = cls ? (JSPairList *)JS_GetOpaque2(ctx, this_val, cls->url_search_params) : NULL;
    if (!pl) return JS_EXCEPTION;
    uint8_t *packed = NULL;
    size_t packed_len = 0;
    if (!pack_pairs(ctx, pl, &packed, &packed_len)) return JS_EXCEPTION;

    uint8_t stack[256];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t out_len = 0;
    int32_t rc = jam_web_urlsp_sort(safe_cp(packed, packed_len), packed_len, buf, cap, &out_len, 1);
    if (rc == WEB_RC_BUF_TOO_SMALL) {
        cap = (size_t)out_len;
        buf = (uint8_t *)js_malloc(ctx, cap > 0 ? cap : 1);
        if (!buf) {
            js_free(ctx, packed);
            return JS_ThrowOutOfMemory(ctx);
        }
        rc = jam_web_urlsp_sort(safe_cp(packed, packed_len), packed_len, safe_mp(buf, cap), cap, &out_len, 1);
    }
    js_free(ctx, packed);
    if (rc != WEB_RC_OK) {
        if (buf != stack) js_free(ctx, buf);
        return JS_ThrowInternalError(ctx, "URLSearchParams.sort failed");
    }
    JSPairList tmp = { 0 };
    tmp.url_obj = JS_UNDEFINED;
    if (!unpack_pairs_into(ctx, buf, (size_t)out_len, &tmp)) {
        pair_list_clear(ctx, &tmp);
        if (buf != stack) js_free(ctx, buf);
        return JS_EXCEPTION;
    }
    if (buf != stack) js_free(ctx, buf);
    pair_list_clear(ctx, pl);
    pl->pairs = tmp.pairs;
    pl->len = tmp.len;
    pl->cap = tmp.cap;
    return sync_usp_to_url(ctx, pl) ? JS_UNDEFINED : JS_EXCEPTION;
}

static JSValue usp_to_string(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JSPairList *pl = cls ? (JSPairList *)JS_GetOpaque2(ctx, this_val, cls->url_search_params) : NULL;
    if (!pl) return JS_EXCEPTION;
    uint8_t *ser = NULL;
    size_t ser_len = 0;
    if (!serialize_usp(ctx, pl, &ser, &ser_len)) return JS_EXCEPTION;
    JSValue ret = JS_NewStringLen(ctx, ser_len > 0 ? (const char *)ser : "", ser_len);
    js_free(ctx, ser);
    return ret;
}

static JSValue usp_iter_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls || !JS_GetOpaque2(ctx, this_val, cls->url_search_params)) return JS_EXCEPTION;
    return make_pair_iter(ctx, this_val, magic, 0);
}

static JSValue pair_list_for_each(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, JSClassID cid) {
    JSPairList *pl = (JSPairList *)JS_GetOpaque2(ctx, this_val, cid);
    if (!pl) return JS_EXCEPTION;
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) {
        return JS_ThrowTypeError(ctx, "callback must be a function");
    }
    JSValueConst this_arg = argc >= 2 ? argv[1] : JS_UNDEFINED;
    for (size_t i = 0; i < pl->len; i++) {
        JSValue args[3] = {
            JS_DupValue(ctx, pl->pairs[i].val),
            JS_DupValue(ctx, pl->pairs[i].key),
            JS_DupValue(ctx, this_val),
        };
        JSValue r = JS_Call(ctx, argv[0], this_arg, 3, args);
        JS_FreeValue(ctx, args[0]);
        JS_FreeValue(ctx, args[1]);
        JS_FreeValue(ctx, args[2]);
        if (JS_IsException(r)) return JS_EXCEPTION;
        JS_FreeValue(ctx, r);
    }
    return JS_UNDEFINED;
}

static JSValue usp_for_each(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return cls ? pair_list_for_each(ctx, this_val, argc, argv, cls->url_search_params) : JS_EXCEPTION;
}

static const JSCFunctionListEntry kUspProto[] = {
    JS_CGETSET_DEF2("size", usp_get_size, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CFUNC_DEF2("append", 2, usp_append, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("delete", 1, usp_delete, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("get", 1, usp_get, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("getAll", 1, usp_get_all, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("has", 1, usp_has, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("set", 2, usp_set, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("sort", 0, usp_sort, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("toString", 0, usp_to_string, JS_PROP_C_W_E),
    { "entries", JS_PROP_C_W_E, JS_DEF_CFUNC, 0, { .func = { 0, JS_CFUNC_generic_magic, { .generic_magic = usp_iter_fn } } } },
    { "keys",    JS_PROP_C_W_E, JS_DEF_CFUNC, 1, { .func = { 0, JS_CFUNC_generic_magic, { .generic_magic = usp_iter_fn } } } },
    { "values",  JS_PROP_C_W_E, JS_DEF_CFUNC, 2, { .func = { 0, JS_CFUNC_generic_magic, { .generic_magic = usp_iter_fn } } } },
    JS_CFUNC_DEF2("forEach", 1, usp_for_each, JS_PROP_C_W_E),
    JS_ALIAS_DEF("[Symbol.iterator]", "entries"),
    JS_PROP_STRING_DEF("[Symbol.toStringTag]", "URLSearchParams", JS_PROP_CONFIGURABLE),
};

JSValue jam_web_build_url_search_params(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    return jam_web_build_class_ctor(ctx, "URLSearchParams", 0, usp_ctor, JS_UNDEFINED, JS_UNDEFINED,
                            kUspProto, sizeof(kUspProto) / sizeof(kUspProto[0]), NULL, 0);
}

/* ---- URL (WHATWG URL §6) ---- */

static bool unpack_url_fields(JSContext *ctx, const uint8_t *buf, size_t len, JSValue out_fields[URL_FLD_COUNT]) {
    for (int i = 0; i < URL_FLD_COUNT; i++) out_fields[i] = JS_UNDEFINED;
    size_t pos = 0;
    for (int i = 0; i < URL_FLD_COUNT; i++) {
        if (pos > len || len - pos < 4) goto fail;
        uint32_t sl = read_u32_le(buf + pos); pos += 4;
        if (sl > len - pos) goto fail;
        JSValue s = JS_NewStringLen(ctx, sl > 0 ? (const char *)(buf + pos) : "", sl);
        pos += sl;
        if (JS_IsException(s)) goto fail;
        out_fields[i] = s;
    }
    return true;
fail:
    for (int i = 0; i < URL_FLD_COUNT; i++) {
        JS_FreeValue(ctx, out_fields[i]);
        out_fields[i] = JS_UNDEFINED;
    }
    return false;
}

static JSValue new_url_from_packed(JSContext *ctx, JSValueConst new_target, const uint8_t *buf, size_t len) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JSValue url_proto = jam_web_resolve_subclass_proto(ctx, new_target, GID_URL);
    if (JS_IsException(url_proto)) return JS_EXCEPTION;
    JSValue obj = JS_NewObjectProtoClass(ctx, url_proto, cls->url);
    JS_FreeValue(ctx, url_proto);
    if (JS_IsException(obj)) return JS_EXCEPTION;
    JSUrl *u = (JSUrl *)js_mallocz(ctx, sizeof(*u));
    if (!u) {
        JS_FreeValue(ctx, obj);
        return JS_ThrowOutOfMemory(ctx);
    }
    for (int i = 0; i < URL_FLD_COUNT; i++) u->fields[i] = JS_UNDEFINED;
    u->search_params = JS_UNDEFINED;
    if (!unpack_url_fields(ctx, buf, len, u->fields)) {
        js_free(ctx, u);
        JS_FreeValue(ctx, obj);
        return JS_EXCEPTION;
    }
    JS_SetOpaque(obj, u);
    return obj;
}

static void apply_url_setter_bytes(JSContext *ctx, JSValueConst url_obj, uint32_t field_id, const uint8_t *val, size_t val_len, bool from_sp) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JSUrl *u = cls ? (JSUrl *)JS_GetOpaque(url_obj, cls->url) : NULL;
    if (!u) return;

    size_t hlen = 0;
    const char *hcs = JS_ToCStringLen2(ctx, &hlen, u->fields[URL_FLD_HREF], 0);
    if (!hcs) return;

    uint8_t stack[512];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t out_len = 0;
    int32_t rc = jam_web_url_set(field_id, safe_cp((const uint8_t *)hcs, hlen), hlen, safe_cp(val, val_len), val_len, buf, cap, &out_len, 1);
    if (rc == WEB_RC_BUF_TOO_SMALL) {
        cap = (size_t)out_len;
        buf = (uint8_t *)js_malloc(ctx, cap > 0 ? cap : 1);
        if (!buf) {
            JS_FreeCString(ctx, hcs);
            JS_ThrowOutOfMemory(ctx);
            return;
        }
        rc = jam_web_url_set(field_id, safe_cp((const uint8_t *)hcs, hlen), hlen, safe_cp(val, val_len), val_len, safe_mp(buf, cap), cap, &out_len, 1);
    }
    JS_FreeCString(ctx, hcs);
    if (rc != WEB_RC_OK) {
        if (buf != stack) js_free(ctx, buf);
        if (field_id == URL_SET_HREF) JS_ThrowTypeError(ctx, "Invalid URL");
        return;
    }

    JSValue nf[URL_FLD_COUNT];
    if (!unpack_url_fields(ctx, buf, (size_t)out_len, nf)) {
        if (buf != stack) js_free(ctx, buf);
        return;
    }
    if (buf != stack) js_free(ctx, buf);
    for (int i = 0; i < URL_FLD_COUNT; i++) {
        JS_FreeValue(ctx, u->fields[i]);
        u->fields[i] = nf[i];
    }
    if (!from_sp && (field_id == URL_SET_HREF || field_id == URL_SET_SEARCH) && JS_IsObject(u->search_params)) {
        JSPairList *pl = (JSPairList *)JS_GetOpaque(u->search_params, cls->url_search_params);
        if (pl) {
            size_t slen = 0;
            const char *scs = JS_ToCStringLen2(ctx, &slen, u->fields[URL_FLD_SEARCH], 0);
            if (scs) {
                pair_list_clear(ctx, pl);
                (void)load_usp_from_bytes(ctx, (const uint8_t *)scs, slen, pl);
                JS_FreeCString(ctx, scs);
            }
        }
    }
}

static JSValue url_parse_common(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv, bool throw_on_invalid, const char *prefix) {
    if (!jam_web_require_args(ctx, argc, 1, prefix)) return JS_EXCEPTION;
    uint8_t *inp = NULL, *base = NULL;
    size_t inp_len = 0, base_len = 0;
    uint32_t has_base = 0;
    if (!jam_web_str_to_usv(ctx, argv[0], &inp, &inp_len, NULL, NULL)) return JS_EXCEPTION;
    if (argc >= 2 && !JS_IsUndefined(argv[1])) {
        has_base = 1u;
        if (!jam_web_str_to_usv(ctx, argv[1], &base, &base_len, NULL, NULL)) {
            js_free(ctx, inp);
            return JS_EXCEPTION;
        }
    }
    uint8_t stack[512];
    uint8_t *buf = stack;
    size_t cap = sizeof(stack);
    uint64_t out_len = 0;
    int32_t rc = jam_web_url_parse(safe_cp(inp, inp_len), inp_len, has_base, safe_cp(base, base_len), base_len, buf, cap, &out_len, 1);
    if (rc == WEB_RC_BUF_TOO_SMALL) {
        cap = (size_t)out_len;
        buf = (uint8_t *)js_malloc(ctx, cap > 0 ? cap : 1);
        if (!buf) {
            js_free(ctx, inp); js_free(ctx, base);
            return JS_ThrowOutOfMemory(ctx);
        }
        rc = jam_web_url_parse(safe_cp(inp, inp_len), inp_len, has_base, safe_cp(base, base_len), base_len, safe_mp(buf, cap), cap, &out_len, 1);
    }
    js_free(ctx, inp);
    js_free(ctx, base);
    if (rc != WEB_RC_OK) {
        if (buf != stack) js_free(ctx, buf);
        return throw_on_invalid ? JS_ThrowTypeError(ctx, "Invalid URL") : JS_NULL;
    }
    JSValue obj = new_url_from_packed(ctx, new_target, buf, (size_t)out_len);
    if (buf != stack) js_free(ctx, buf);
    return obj;
}

static JSValue url_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    return url_parse_common(ctx, new_target, argc, argv, true, "Failed to construct URL");
}

static JSValue url_can_parse(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    if (!jam_web_require_args(ctx, argc, 1, "")) return JS_EXCEPTION;
    uint8_t *inp = NULL, *base = NULL;
    size_t inp_len = 0, base_len = 0;
    uint32_t has_base = 0;
    if (!jam_web_str_to_usv(ctx, argv[0], &inp, &inp_len, NULL, NULL)) return JS_EXCEPTION;
    if (argc >= 2 && !JS_IsUndefined(argv[1])) {
        has_base = 1u;
        if (!jam_web_str_to_usv(ctx, argv[1], &base, &base_len, NULL, NULL)) {
            js_free(ctx, inp);
            return JS_EXCEPTION;
        }
    }
    int32_t ok = jam_web_url_can_parse(safe_cp(inp, inp_len), inp_len, has_base, safe_cp(base, base_len), base_len);
    js_free(ctx, inp);
    js_free(ctx, base);
    return JS_NewBool(ctx, ok != 0);
}

static JSValue url_parse_static(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    return url_parse_common(ctx, JS_UNDEFINED, argc, argv, false, "");
}

/* Cached 0-FFI getters for all 11 URL string fields + toString + toJSON. */
static JSValue url_get_field_m(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JSUrl *u = cls ? (JSUrl *)JS_GetOpaque2(ctx, this_val, cls->url) : NULL;
    return u ? JS_DupValue(ctx, u->fields[magic]) : JS_EXCEPTION;
}

static JSValue url_get_origin(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JSUrl *u = cls ? (JSUrl *)JS_GetOpaque2(ctx, this_val, cls->url) : NULL;
    return u ? JS_DupValue(ctx, u->fields[URL_FLD_ORIGIN]) : JS_EXCEPTION;
}

static JSValue url_get_sp(JSContext *ctx, JSValueConst this_val) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JSUrl *u = cls ? (JSUrl *)JS_GetOpaque2(ctx, this_val, cls->url) : NULL;
    if (!u) return JS_EXCEPTION;
    if (!JS_IsUndefined(u->search_params)) {
        return JS_DupValue(ctx, u->search_params);
    }
    JSValue usp_proto = jam_web_get_cached_proto(ctx, GID_URL_SEARCH_PARAMS);
    if (JS_IsException(usp_proto)) return JS_EXCEPTION;
    JSValue sp = new_usp_object(ctx, usp_proto);
    JS_FreeValue(ctx, usp_proto);
    if (JS_IsException(sp)) return JS_EXCEPTION;
    JSPairList *pl = (JSPairList *)JS_GetOpaque(sp, cls->url_search_params);
    size_t slen = 0;
    const char *scs = JS_ToCStringLen2(ctx, &slen, u->fields[URL_FLD_SEARCH], 0);
    if (!scs) {
        JS_FreeValue(ctx, sp);
        return JS_EXCEPTION;
    }
    bool ok = load_usp_from_bytes(ctx, (const uint8_t *)scs, slen, pl);
    JS_FreeCString(ctx, scs);
    if (!ok) {
        JS_FreeValue(ctx, sp);
        return JS_EXCEPTION;
    }
    pl->url_obj = JS_DupValue(ctx, this_val);
    u->search_params = JS_DupValue(ctx, sp);
    return sp;
}

/* Uses JS_CFUNC_generic_magic so 0-arg setter calls throw TypeError (WebIDL). */
static JSValue url_set_field_m(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls || !JS_GetOpaque2(ctx, this_val, cls->url)) return JS_EXCEPTION;
    if (!jam_web_require_args(ctx, argc, 1, "")) return JS_EXCEPTION;
    uint8_t *val = NULL;
    size_t val_len = 0;
    if (!jam_web_str_to_usv(ctx, argv[0], &val, &val_len, NULL, NULL)) return JS_EXCEPTION;
    apply_url_setter_bytes(ctx, this_val, (uint32_t)magic, val, val_len, false);
    js_free(ctx, val);
    return JS_HasException(ctx) ? JS_EXCEPTION : JS_UNDEFINED;
}

static const JSCFunctionListEntry kUrlProto[] = {
    JS_CGETSET_DEF2("origin", url_get_origin, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    JS_CGETSET_DEF2("searchParams", url_get_sp, NULL, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE),
    { "toString", JS_PROP_C_W_E, JS_DEF_CFUNC, URL_FLD_HREF, { .func = { 0, JS_CFUNC_generic_magic, { .generic_magic = url_get_field_m } } } },
    { "toJSON",   JS_PROP_C_W_E, JS_DEF_CFUNC, URL_FLD_HREF, { .func = { 0, JS_CFUNC_generic_magic, { .generic_magic = url_get_field_m } } } },
    JS_PROP_STRING_DEF("[Symbol.toStringTag]", "URL", JS_PROP_CONFIGURABLE),
};

static const JSCFunctionListEntry kUrlCtor[] = {
    JS_CFUNC_DEF2("canParse", 1, url_can_parse, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("parse", 1, url_parse_static, JS_PROP_C_W_E),
};

typedef struct UrlRwProp {
    const char *name;
    int get_idx;
    int set_id;
} UrlRwProp;

static const UrlRwProp kUrlRwProps[] = {
    { "href",     URL_FLD_HREF,     (int)URL_SET_HREF },
    { "protocol", URL_FLD_PROTOCOL, (int)URL_SET_PROTOCOL },
    { "username", URL_FLD_USERNAME, (int)URL_SET_USERNAME },
    { "password", URL_FLD_PASSWORD, (int)URL_SET_PASSWORD },
    { "host",     URL_FLD_HOST,     (int)URL_SET_HOST },
    { "hostname", URL_FLD_HOSTNAME, (int)URL_SET_HOSTNAME },
    { "port",     URL_FLD_PORT,     (int)URL_SET_PORT },
    { "pathname", URL_FLD_PATHNAME, (int)URL_SET_PATHNAME },
    { "search",   URL_FLD_SEARCH,   (int)URL_SET_SEARCH },
    { "hash",     URL_FLD_HASH,     (int)URL_SET_HASH },
};

JSValue jam_web_build_url(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    JSValue ctor = JS_NewCFunction2(ctx, url_ctor, "URL", 1, JS_CFUNC_constructor, 0);
    JSValue proto = JS_NewObject(ctx);
    if (JS_IsException(ctor) || JS_IsException(proto)) {
        JS_FreeValue(ctx, ctor);
        JS_FreeValue(ctx, proto);
        return JS_EXCEPTION;
    }
    if (JS_SetConstructor(ctx, ctor, proto) < 0 ||
        JS_SetPropertyFunctionList(ctx, proto, kUrlProto, (int)(sizeof(kUrlProto) / sizeof(kUrlProto[0]))) < 0 ||
        JS_SetPropertyFunctionList(ctx, ctor, kUrlCtor, (int)(sizeof(kUrlCtor) / sizeof(kUrlCtor[0]))) < 0) {
        JS_FreeValue(ctx, ctor);
        JS_FreeValue(ctx, proto);
        return JS_EXCEPTION;
    }
    for (size_t i = 0; i < sizeof(kUrlRwProps) / sizeof(kUrlRwProps[0]); i++) {
        char gname[32], sname[32];
        snprintf(gname, sizeof(gname), "get %s", kUrlRwProps[i].name);
        snprintf(sname, sizeof(sname), "set %s", kUrlRwProps[i].name);
        JSValue g = JS_NewCFunctionMagic(ctx, url_get_field_m, gname, 0, JS_CFUNC_generic_magic, kUrlRwProps[i].get_idx);
        if (JS_IsException(g)) {
            JS_FreeValue(ctx, ctor);
            JS_FreeValue(ctx, proto);
            return JS_EXCEPTION;
        }
        JSValue s = JS_NewCFunctionMagic(ctx, url_set_field_m, sname, 1, JS_CFUNC_generic_magic, kUrlRwProps[i].set_id);
        if (JS_IsException(s)) {
            JS_FreeValue(ctx, g);
            JS_FreeValue(ctx, ctor);
            JS_FreeValue(ctx, proto);
            return JS_EXCEPTION;
        }
        JSAtom at = JS_NewAtom(ctx, kUrlRwProps[i].name);
        if (at == JS_ATOM_NULL) {
            JS_FreeValue(ctx, g);
            JS_FreeValue(ctx, s);
            JS_FreeValue(ctx, ctor);
            JS_FreeValue(ctx, proto);
            return JS_EXCEPTION;
        }
        if (JS_DefinePropertyGetSet(ctx, proto, at, g, s, JS_PROP_ENUMERABLE | JS_PROP_CONFIGURABLE) < 0) {
            JS_FreeAtom(ctx, at);
            JS_FreeValue(ctx, ctor);
            JS_FreeValue(ctx, proto);
            return JS_EXCEPTION;
        }
        JS_FreeAtom(ctx, at);
    }
    JS_FreeValue(ctx, proto);
    return ctor;
}

/* ---- FormData ---- */

static JSValue fd_ctor(JSContext *ctx, JSValueConst new_target, int argc, JSValueConst *argv) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    JSValue proto = jam_web_resolve_subclass_proto(ctx, new_target, GID_FORM_DATA);
    if (JS_IsException(proto)) return JS_EXCEPTION;
    JSValue obj = JS_NewObjectProtoClass(ctx, proto, cls->form_data);
    JS_FreeValue(ctx, proto);
    if (JS_IsException(obj)) return JS_EXCEPTION;
    JSPairList *pl = (JSPairList *)js_mallocz(ctx, sizeof(*pl));
    if (!pl) {
        JS_FreeValue(ctx, obj);
        return JS_ThrowOutOfMemory(ctx);
    }
    pl->url_obj = JS_UNDEFINED;
    JS_SetOpaque(obj, pl);
    return obj;
}

static JSValue fd_append(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return cls ? pair_op_append(ctx, this_val, argc, argv, cls->form_data, false, false) : JS_EXCEPTION;
}
static JSValue fd_delete(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return cls ? pair_op_delete(ctx, this_val, argc, argv, cls->form_data, false, false, false) : JS_EXCEPTION;
}
static JSValue fd_get(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return cls ? pair_op_get(ctx, this_val, argc, argv, cls->form_data, false) : JS_EXCEPTION;
}
static JSValue fd_get_all(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return cls ? pair_op_get_all(ctx, this_val, argc, argv, cls->form_data, false) : JS_EXCEPTION;
}
static JSValue fd_has(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return cls ? pair_op_has(ctx, this_val, argc, argv, cls->form_data, false, false) : JS_EXCEPTION;
}
static JSValue fd_set_entry(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return cls ? pair_op_set(ctx, this_val, argc, argv, cls->form_data, false, false) : JS_EXCEPTION;
}

static JSValue fd_iter_fn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic) {
    (void)argc; (void)argv;
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    if (!cls || !JS_GetOpaque2(ctx, this_val, cls->form_data)) return JS_EXCEPTION;
    return make_pair_iter(ctx, this_val, magic, 1);
}

static JSValue fd_for_each(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    const JamWebClasses *cls = jam_web_get_cls(ctx);
    return cls ? pair_list_for_each(ctx, this_val, argc, argv, cls->form_data) : JS_EXCEPTION;
}

static const JSCFunctionListEntry kFdProto[] = {
    JS_CFUNC_DEF2("append", 2, fd_append, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("delete", 1, fd_delete, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("get", 1, fd_get, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("getAll", 1, fd_get_all, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("has", 1, fd_has, JS_PROP_C_W_E),
    JS_CFUNC_DEF2("set", 2, fd_set_entry, JS_PROP_C_W_E),
    { "entries", JS_PROP_C_W_E, JS_DEF_CFUNC, 0, { .func = { 0, JS_CFUNC_generic_magic, { .generic_magic = fd_iter_fn } } } },
    { "keys",    JS_PROP_C_W_E, JS_DEF_CFUNC, 1, { .func = { 0, JS_CFUNC_generic_magic, { .generic_magic = fd_iter_fn } } } },
    { "values",  JS_PROP_C_W_E, JS_DEF_CFUNC, 2, { .func = { 0, JS_CFUNC_generic_magic, { .generic_magic = fd_iter_fn } } } },
    JS_CFUNC_DEF2("forEach", 1, fd_for_each, JS_PROP_C_W_E),
    JS_ALIAS_DEF("[Symbol.iterator]", "entries"),
    JS_PROP_STRING_DEF("[Symbol.toStringTag]", "FormData", JS_PROP_CONFIGURABLE),
};

JSValue jam_web_build_form_data(JSContext *ctx, JamWebCtx *wc) {
    (void)wc;
    return jam_web_build_class_ctor(ctx, "FormData", 0, fd_ctor, JS_UNDEFINED, JS_UNDEFINED,
                            kFdProto, sizeof(kFdProto) / sizeof(kFdProto[0]), NULL, 0);
}

