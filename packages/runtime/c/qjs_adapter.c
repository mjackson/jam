#include "qjs_adapter.h"

#include "cutils.h"
#include "os_shim.h"
#include "quickjs.h"
#include "web_ops.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct JamQjsRuntime {
    JSRuntime *rt;
    size_t mem_limit_bytes;
    size_t mem_used_bytes;
    size_t mem_baseline_bytes;
    int32_t oom_hit;
    int32_t req_oom_hit;
};

#define JAM_QJS_MAX_TIMERS          4096u
#define JAM_QJS_MAX_TIMER_ARGS      64
#define JAM_QJS_MAX_REQ_HANDLES     16384u
#define JAM_QJS_MAX_QUEUED_LOGS     128u
#define JAM_QJS_LOG_MAX_MSG         4096u
#define JAM_QJS_RES_STREAM_MAX_BUF  1048576u

typedef struct JamQjsResStream {
    uint8_t active;
    uint8_t closed;
    uint8_t errored;
    uint8_t pulling;
    uint32_t stream_id;
    uint32_t generation;
    uint32_t error_code;
    JSValue pull_fn;
    JSValue body_obj;
    JSValue enqueue_fn;
    JSValue close_fn;
    JSValue error_fn;
    uint8_t *buf;
    size_t buf_len;
    size_t buf_off;
    size_t buf_cap;
} JamQjsResStream;

typedef struct JamQjsLogEntry {
    uint32_t stream_id;
    uint8_t level;
    uint16_t len;
    uint8_t *msg;
} JamQjsLogEntry;

typedef struct JamPendingFetch {
    uint32_t stream_id;
    uint32_t generation;
    uint8_t in_use;
    uint8_t settled;
    uint8_t rejected;
    uint8_t registered;
    JSValue result;
} JamPendingFetch;

/* Callback payload table only; deadlines & ordering live in Blood's `std.sys.TimerHeap`. */
typedef struct JamQjsTimerPayload {
    uint32_t id;
    uint32_t stream_id;
    uint32_t delay_ms;
    uint32_t nesting_level;
    JSValue fn;
    JSValue *args;
    int argc;
    uint8_t active;
    uint8_t is_interval;
    uint8_t is_code_str;
    uint8_t in_callback;
    uint8_t cancelled;
} JamQjsTimerPayload;

struct JamQjsContext {
    JamQjsRuntime *rt_wrap;
    JSRuntime *rt;
    JSContext *ctx;
    JamRequestCtx *active_req;
    /* Request-scoped handle table: 1-based JamVal indices -> owned JSValues for the single active request. */
    JSValue *req_handles;
    size_t req_handle_count;
    size_t req_handle_cap;
    size_t req_handle_active;
    /* Registered AOT dual-entrypoint thunks indexed by JS_NewCFunctionData magic. */
    JamQjsThunkFn *thunks;
    uint8_t *thunk_arities;
    size_t thunk_count;
    size_t thunk_cap;
    uint8_t thunk_binder_installed;
    /* Push-based scheduler event outbox (borrowed from JamWorkerRt, or owned_outbox standalone). */
    JamSchedOutbox *owned_outbox;
    JamSchedOutbox *outbox;
    /* Single active inbound async fetch() Promise & lazy timer callback payloads. */
    JamPendingFetch pending_fetch;
    uint32_t settled_fetch_gen;
    uint8_t settled_fetch_ready;
    uint32_t next_fetch_gen;
    JamQjsTimerPayload *timer_payloads;
    size_t timer_payload_len;
    size_t timer_payload_cap;
    size_t timer_payload_active;
    uint32_t next_timer_id;
    uint32_t timer_nesting_level;
    /* Bounded pull-drained console log queue (flushed over IPC OP_LOG). */
    JamQjsLogEntry *log_entries;
    size_t log_head;
    size_t log_len;
    size_t log_cap;
    uint32_t log_dropped;
    /* Tamper-proof hidden JS `+` helper (never stored on globalThis). */
    JSValue add_fn;
    /* Native ES module default/namespace entry (avoids polluting globalThis.__jam_entry). */
    JSValue entry_obj;
    /* Active streaming response source (`__jamStreamPull`). */
    uint32_t next_res_stream_gen;
    JamQjsResStream res_stream;
};

static uint64_t track_jsval(JamQjsContext *qctx, JSValue v) {
    if (!qctx) {
        return 0;
    }
    if (qctx->req_handle_count == qctx->req_handle_cap) {
        if (qctx->req_handle_cap >= JAM_QJS_MAX_REQ_HANDLES) {
            if (qctx->active_req) {
                static const uint8_t kHandleCapMsg[] = "JS handle table limit exceeded";
                qctx->active_req->has_exception = 1;
                qctx->active_req->res_status = 507;
                qctx->active_req->exc_msg_ptr = kHandleCapMsg;
                qctx->active_req->exc_msg_len = sizeof(kHandleCapMsg) - 1u;
            }
            (void)JS_ThrowOutOfMemory(qctx->ctx);
            JS_FreeValue(qctx->ctx, v);
            return 0;
        }
        size_t next_cap = qctx->req_handle_cap == 0 ? 64 : qctx->req_handle_cap * 2;
        if (next_cap > JAM_QJS_MAX_REQ_HANDLES) {
            next_cap = JAM_QJS_MAX_REQ_HANDLES;
        }
        JSValue *grown = (JSValue *)realloc(qctx->req_handles, next_cap * sizeof(JSValue));
        if (!grown) {
            if (qctx->active_req) {
                static const uint8_t kHandleOomMsg[] = "out of memory growing JS handle table";
                qctx->active_req->has_exception = 1;
                qctx->active_req->res_status = 507;
                qctx->active_req->exc_msg_ptr = kHandleOomMsg;
                qctx->active_req->exc_msg_len = sizeof(kHandleOomMsg) - 1u;
            }
            (void)JS_ThrowOutOfMemory(qctx->ctx);
            JS_FreeValue(qctx->ctx, v);
            return 0;
        }
        qctx->req_handles = grown;
        qctx->req_handle_cap = next_cap;
    }
    size_t idx = qctx->req_handle_count++;
    qctx->req_handles[idx] = v;
    qctx->req_handle_active++;
    return (uint64_t)(idx + 1); /* 1-based handle ID */
}

static JSValue lookup_jsval(const JamQjsContext *qctx, uint64_t handle) {
    if (!qctx || handle == 0 || handle > qctx->req_handle_count) {
        return JS_UNDEFINED;
    }
    return qctx->req_handles[handle - 1];
}

void jam_qjs_set_active_req(JamQjsContext *ctx, JamRequestCtx *req) {
    if (ctx) {
        ctx->active_req = req;
    }
}

void jam_qjs_release_request_handles(JamQjsContext *ctx) {
    if (!ctx || !ctx->ctx) {
        return;
    }
    for (size_t i = 0; i < ctx->req_handle_count; i++) {
        JS_FreeValue(ctx->ctx, ctx->req_handles[i]);
        ctx->req_handles[i] = JS_UNDEFINED;
    }
    ctx->req_handle_count = 0;
    ctx->req_handle_active = 0;
    if (ctx->req_handle_cap > 256u) {
        free(ctx->req_handles);
        ctx->req_handles = NULL;
        ctx->req_handle_cap = 0;
    }
}

uint64_t jam_qjs_active_handle_count(const JamQjsContext *ctx) {
    return ctx ? (uint64_t)ctx->req_handle_active : 0;
}

int32_t jam_qjs_oom_hit(const JamQjsContext *ctx) {
    return (ctx && ctx->rt_wrap && (ctx->rt_wrap->oom_hit || ctx->rt_wrap->req_oom_hit)) ? 1 : 0;
}

void jam_qjs_clear_oom_hit(JamQjsContext *ctx) {
    if (ctx && ctx->rt_wrap) {
        ctx->rt_wrap->oom_hit = 0;
        ctx->rt_wrap->req_oom_hit = 0;
    }
}

static int jam_qjs_over_limit(JamQjsRuntime *w, size_t add) {
    if (!w || w->mem_limit_bytes == 0) {
        return 0;
    }
    if (w->mem_used_bytes < w->mem_baseline_bytes) {
        w->mem_baseline_bytes = w->mem_used_bytes;
    }
    size_t eff = w->mem_used_bytes - w->mem_baseline_bytes;
    if (add > w->mem_limit_bytes || eff > w->mem_limit_bytes - add) {
        w->oom_hit = 1;
        return 1;
    }
    return 0;
}

static void *jam_qjs_mf_malloc(void *opaque, size_t size) {
    JamQjsRuntime *w = (JamQjsRuntime *)opaque;
    if (size == 0 || jam_qjs_over_limit(w, size)) return NULL;
    void *p = malloc(size);
    if (!p) {
        if (w) w->oom_hit = 1;
        return NULL;
    }
    if (w) w->mem_used_bytes += js__malloc_usable_size(p);
    return p;
}

static void *jam_qjs_mf_calloc(void *opaque, size_t count, size_t size) {
    JamQjsRuntime *w = (JamQjsRuntime *)opaque;
    if (count == 0 || size == 0) return NULL;
    if (count > SIZE_MAX / size) {
        if (w) w->oom_hit = 1;
        return NULL;
    }
    if (jam_qjs_over_limit(w, count * size)) return NULL;
    void *p = calloc(count, size);
    if (!p) {
        if (w) w->oom_hit = 1;
        return NULL;
    }
    if (w) w->mem_used_bytes += js__malloc_usable_size(p);
    return p;
}

static void jam_qjs_mf_free(void *opaque, void *ptr) {
    if (!ptr) {
        return;
    }
    JamQjsRuntime *w = (JamQjsRuntime *)opaque;
    if (w) {
        size_t sz = js__malloc_usable_size(ptr);
        w->mem_used_bytes = w->mem_used_bytes >= sz ? (w->mem_used_bytes - sz) : 0;
    }
    free(ptr);
}

static void *jam_qjs_mf_realloc(void *opaque, void *ptr, size_t size) {
    if (!ptr) return jam_qjs_mf_malloc(opaque, size);
    if (size == 0) {
        jam_qjs_mf_free(opaque, ptr);
        return NULL;
    }
    JamQjsRuntime *w = (JamQjsRuntime *)opaque;
    size_t old_sz = js__malloc_usable_size(ptr);
    if (size > old_sz && jam_qjs_over_limit(w, size - old_sz)) return NULL;
    void *np = realloc(ptr, size);
    if (!np) {
        if (w) w->oom_hit = 1;
        return NULL;
    }
    if (w) {
        size_t new_sz = js__malloc_usable_size(np);
        w->mem_used_bytes = w->mem_used_bytes >= old_sz ? (w->mem_used_bytes - old_sz) : 0;
        w->mem_used_bytes += new_sz;
    }
    return np;
}

static const JSMallocFunctions g_jam_qjs_mf = {
    .js_calloc = jam_qjs_mf_calloc,
    .js_malloc = jam_qjs_mf_malloc,
    .js_free = jam_qjs_mf_free,
    .js_realloc = jam_qjs_mf_realloc,
    .js_malloc_usable_size = js__malloc_usable_size,
};

JamQjsRuntime *jam_qjs_runtime_new(uint64_t memory_limit_bytes) {
    JamQjsRuntime *wrap = (JamQjsRuntime *)calloc(1, sizeof(JamQjsRuntime));
    if (!wrap) {
        return NULL;
    }
    wrap->mem_limit_bytes = (size_t)memory_limit_bytes;
    JSRuntime *rt = JS_NewRuntime2(&g_jam_qjs_mf, wrap);
    if (!rt) {
        free(wrap);
        return NULL;
    }
    JS_SetMemoryLimit(rt, 0);
    JS_SetGCThreshold(rt, 256u * 1024u);
    JS_SetMaxStackSize(rt, 4 * 1024 * 1024);
    wrap->rt = rt;
    return wrap;
}

void jam_qjs_set_memory_limit(JamQjsRuntime *rt, uint64_t memory_limit_bytes) {
    if (rt && rt->rt && memory_limit_bytes > 0) {
        rt->mem_limit_bytes = (size_t)memory_limit_bytes;
        rt->oom_hit = 0;
    }
}

void jam_qjs_snapshot_baseline(JamQjsRuntime *rt) {
    if (rt) {
        rt->mem_baseline_bytes = rt->mem_used_bytes;
        if (rt->rt) {
            JSMemoryUsage mu;
            JS_ComputeMemoryUsage(rt->rt, &mu);
            size_t live = (mu.malloc_size > 0) ? (size_t)mu.malloc_size : 0u;
            size_t pad = 256u * 1024u;
            JS_SetGCThreshold(rt->rt, (live <= SIZE_MAX - pad) ? (live + pad) : SIZE_MAX);
        }
    }
}

void jam_qjs_runtime_free(JamQjsRuntime *rt) {
    if (!rt) {
        return;
    }
    if (rt->rt) {
        /* QuickJS-NG asserts zero GC object / JSValue refcount leaks here. */
        JS_FreeRuntime(rt->rt);
        rt->rt = NULL;
    }
    free(rt);
}

static int qjs_interrupt_handler(JSContext *ctx, void *opaque) {
    (void)ctx;
    JamQjsContext *qctx = (JamQjsContext *)opaque;
    if (qctx && qctx->active_req && qctx->active_req->interrupt_flag
        && *qctx->active_req->interrupt_flag != 0) {
        return 1;
    }
    return 0;
}

static void maybe_shrink_timer_payloads(JamQjsContext *qctx) {
    if (!qctx || qctx->timer_payload_active != 0) {
        return;
    }
    qctx->timer_payload_len = 0;
    if (qctx->timer_payload_cap > 256u) {
        free(qctx->timer_payloads);
        qctx->timer_payloads = NULL;
        qctx->timer_payload_cap = 0;
    }
}

static void free_timer_slot(JamQjsContext *qctx, JamQjsTimerPayload *t) {
    if (!qctx || !qctx->ctx || !t || !t->active) {
        return;
    }
    JS_FreeValue(qctx->ctx, t->fn);
    if (t->args) {
        for (int i = 0; i < t->argc; i++) {
            JS_FreeValue(qctx->ctx, t->args[i]);
        }
        js_free(qctx->ctx, t->args);
    }
    memset(t, 0, sizeof(*t));
    if (qctx->timer_payload_active > 0) {
        qctx->timer_payload_active--;
    }
}

static JamQjsTimerPayload *alloc_timer_payload_slot(JamQjsContext *qctx) {
    if (!qctx) {
        return NULL;
    }
    if (qctx->timer_payload_active < qctx->timer_payload_len) {
        for (size_t i = 0; i < qctx->timer_payload_len; i++) {
            if (!qctx->timer_payloads[i].active) {
                return &qctx->timer_payloads[i];
            }
        }
    }
    if (qctx->timer_payload_len == qctx->timer_payload_cap) {
        if (qctx->timer_payload_cap >= JAM_QJS_MAX_TIMERS) {
            return NULL;
        }
        size_t next_cap = qctx->timer_payload_cap == 0 ? 16u : qctx->timer_payload_cap * 2u;
        if (next_cap > JAM_QJS_MAX_TIMERS) {
            next_cap = JAM_QJS_MAX_TIMERS;
        }
        JamQjsTimerPayload *grown = (JamQjsTimerPayload *)realloc(
            qctx->timer_payloads,
            next_cap * sizeof(JamQjsTimerPayload)
        );
        if (!grown) {
            return NULL;
        }
        memset(grown + qctx->timer_payload_cap, 0, (next_cap - qctx->timer_payload_cap) * sizeof(JamQjsTimerPayload));
        qctx->timer_payloads = grown;
        qctx->timer_payload_cap = next_cap;
    }
    return &qctx->timer_payloads[qctx->timer_payload_len++];
}

int32_t jam_qjs_arm_timer(
    JSContext *js_ctx,
    JSValueConst fn_or_code,
    int is_code_str,
    int is_interval,
    uint32_t delay_ms,
    int targc,
    JSValueConst *targv,
    uint32_t *out_id
) {
    if (out_id) *out_id = 0u;
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (!qctx || !qctx->outbox) {
        JS_ThrowInternalError(js_ctx, "scheduler outbox unavailable");
        return -1;
    }
    if (targc < 0 || targc > JAM_QJS_MAX_TIMER_ARGS) {
        JS_ThrowRangeError(js_ctx, "too many timer arguments");
        return -1;
    }
    if (delay_ms > 86400000u) {
        delay_ms = 86400000u;
    }
    uint32_t nesting = qctx->timer_nesting_level;
    if (nesting < 100u) nesting += 1u;
    uint32_t eff_delay = delay_ms;
    if (nesting > 5u && eff_delay < 4u) {
        eff_delay = 4u;
    }

    JamQjsTimerPayload *slot = alloc_timer_payload_slot(qctx);
    if (!slot) {
        JS_ThrowInternalError(js_ctx, "too many active timers");
        return -1;
    }
    uint32_t tid = ++qctx->next_timer_id;
    if (tid == 0) {
        tid = ++qctx->next_timer_id;
    }
    uint32_t stream_id = qctx->active_req ? qctx->active_req->stream_id : 0u;
    uint64_t now_ns = jam_sched_outbox_next_timer_clock_ns(qctx->outbox);
    uint64_t delta_ns = (uint64_t)eff_delay * 1000000ull;
    uint64_t wake_at_ns = (delta_ns > UINT64_MAX - 1ull - now_ns)
        ? (UINT64_MAX - 1ull)
        : (now_ns + delta_ns);

    JSValue *args = NULL;
    if (targc > 0 && targv) {
        args = (JSValue *)js_malloc(js_ctx, (size_t)targc * sizeof(JSValue));
        if (!args) {
            JS_ThrowOutOfMemory(js_ctx);
            return -1;
        }
        for (int i = 0; i < targc; i++) {
            args[i] = JS_DupValue(js_ctx, targv[i]);
        }
    }
    JamSchedEvent ev;
    memset(&ev, 0, sizeof(ev));
    ev.kind = JAM_SCHED_EV_ARM_QJS_TIMER;
    ev.stream_id = stream_id;
    ev.op_id = tid;
    ev.wake_at_ns = wake_at_ns;
    if (jam_sched_outbox_push(qctx->outbox, &ev) != 0) {
        if (args) {
            for (int i = 0; i < targc; i++) {
                JS_FreeValue(js_ctx, args[i]);
            }
            js_free(js_ctx, args);
        }
        JS_ThrowInternalError(js_ctx, "scheduler event queue full");
        return -1;
    }
    slot->id = tid;
    slot->stream_id = stream_id;
    slot->delay_ms = delay_ms;
    slot->nesting_level = nesting;
    slot->fn = JS_DupValue(js_ctx, fn_or_code);
    slot->args = args;
    slot->argc = targc;
    slot->active = 1;
    slot->is_interval = is_interval ? 1u : 0u;
    slot->is_code_str = is_code_str ? 1u : 0u;
    slot->in_callback = 0u;
    slot->cancelled = 0u;
    qctx->timer_payload_active++;
    if (out_id) *out_id = tid;
    return 0;
}

void jam_qjs_clear_timer(JSContext *js_ctx, uint32_t tid) {
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (!qctx || tid == 0) {
        return;
    }
    uint32_t active_sid = qctx->active_req ? qctx->active_req->stream_id : 0u;
    for (size_t i = 0; i < qctx->timer_payload_len; i++) {
        JamQjsTimerPayload *slot = &qctx->timer_payloads[i];
        if (slot->active && slot->id == tid) {
            if (slot->stream_id == active_sid) {
                if (slot->in_callback) {
                    slot->cancelled = 1u;
                } else {
                    free_timer_slot(qctx, slot);
                    maybe_shrink_timer_payloads(qctx);
                    if (qctx->outbox) {
                        if (!jam_sched_outbox_cancel_undrained_arm(
                                qctx->outbox, JAM_SCHED_EV_ARM_QJS_TIMER, active_sid, tid)) {
                            JamSchedEvent ev;
                            memset(&ev, 0, sizeof(ev));
                            ev.kind = JAM_SCHED_EV_CANCEL_QJS_TIMER;
                            ev.stream_id = active_sid;
                            ev.op_id = tid;
                            (void)jam_sched_outbox_push(qctx->outbox, &ev);
                        }
                    }
                }
            }
            break;
        }
    }
}

void jam_qjs_push_log(JSContext *js_ctx, uint8_t level, const uint8_t *msg, size_t msg_len) {
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (!qctx) return;
    if (qctx->log_len == qctx->log_cap && qctx->log_head > 0) {
        size_t live = qctx->log_len - qctx->log_head;
        if (live > 0) {
            memmove(qctx->log_entries, qctx->log_entries + qctx->log_head, live * sizeof(JamQjsLogEntry));
        }
        qctx->log_head = 0;
        qctx->log_len = live;
    }
    if (qctx->log_len - qctx->log_head >= JAM_QJS_MAX_QUEUED_LOGS) {
        if (qctx->log_dropped < UINT32_MAX) qctx->log_dropped++;
        return;
    }
    size_t use_len = msg_len;
    bool truncated = false;
    if (use_len > JAM_QJS_LOG_MAX_MSG) {
        use_len = JAM_QJS_LOG_MAX_MSG - 3u;
        while (use_len > 0 && msg && (msg[use_len] & 0xC0u) == 0x80u) {
            use_len--;
        }
        truncated = true;
    }
    size_t alloc_len = truncated ? (use_len + 3u) : use_len;
    uint8_t *copy = NULL;
    if (alloc_len > 0) {
        copy = (uint8_t *)malloc(alloc_len);
        if (!copy) {
            if (qctx->log_dropped < UINT32_MAX) qctx->log_dropped++;
            return;
        }
        if (use_len > 0 && msg) memcpy(copy, msg, use_len);
        if (truncated) {
            copy[use_len] = '.';
            copy[use_len + 1u] = '.';
            copy[use_len + 2u] = '.';
        }
    }
    if (qctx->log_len == qctx->log_cap) {
        size_t ncap = qctx->log_cap == 0 ? 16u : qctx->log_cap * 2u;
        if (ncap > JAM_QJS_MAX_QUEUED_LOGS) ncap = JAM_QJS_MAX_QUEUED_LOGS;
        JamQjsLogEntry *grown = (JamQjsLogEntry *)realloc(qctx->log_entries, ncap * sizeof(JamQjsLogEntry));
        if (!grown) {
            free(copy);
            if (qctx->log_dropped < UINT32_MAX) qctx->log_dropped++;
            return;
        }
        qctx->log_entries = grown;
        qctx->log_cap = ncap;
    }
    JamQjsLogEntry *e = &qctx->log_entries[qctx->log_len++];
    e->stream_id = qctx->active_req ? qctx->active_req->stream_id : 0u;
    e->level = level <= 4u ? level : 0u;
    e->len = (uint16_t)alloc_len;
    e->msg = copy;
}

int32_t jam_qjs_has_pending_logs(const JamQjsContext *ctx) {
    return (ctx && (ctx->log_len > 0u || ctx->log_dropped > 0u)) ? 1 : 0;
}

uint64_t jam_qjs_drain_logs(
    JamQjsContext *ctx,
    uint8_t *out_buf,
    size_t out_cap,
    uint32_t *out_dropped,
    size_t out_dropped_cap
) {
    if (out_dropped && out_dropped_cap > 0) out_dropped[0] = 0u;
    if (!ctx) return 0;
    if (out_dropped && out_dropped_cap > 0) {
        out_dropped[0] = ctx->log_dropped;
        ctx->log_dropped = 0u;
    }
    if (!out_buf || out_cap < 8u || ctx->log_head >= ctx->log_len) {
        return 0;
    }
    size_t pos = 0;
    while (ctx->log_head < ctx->log_len) {
        JamQjsLogEntry *e = &ctx->log_entries[ctx->log_head];
        size_t rec_len = 8u + (size_t)e->len;
        if (rec_len > out_cap - pos) {
            break;
        }
        out_buf[pos + 0] = (uint8_t)(e->stream_id & 0xFFu);
        out_buf[pos + 1] = (uint8_t)((e->stream_id >> 8) & 0xFFu);
        out_buf[pos + 2] = (uint8_t)((e->stream_id >> 16) & 0xFFu);
        out_buf[pos + 3] = (uint8_t)((e->stream_id >> 24) & 0xFFu);
        out_buf[pos + 4] = e->level;
        out_buf[pos + 5] = 0u;
        out_buf[pos + 6] = (uint8_t)(e->len & 0xFFu);
        out_buf[pos + 7] = (uint8_t)((e->len >> 8) & 0xFFu);
        if (e->len > 0 && e->msg) {
            memcpy(out_buf + pos + 8u, e->msg, e->len);
        }
        free(e->msg);
        e->msg = NULL;
        pos += rec_len;
        ctx->log_head++;
    }
    if (ctx->log_head == ctx->log_len) {
        ctx->log_head = 0;
        ctx->log_len = 0;
        if (ctx->log_cap > 64u) {
            free(ctx->log_entries);
            ctx->log_entries = NULL;
            ctx->log_cap = 0;
        }
    }
    return (uint64_t)pos;
}

static JSValue qjs_fetch_on_fulfill(
    JSContext *js_ctx,
    JSValueConst this_val,
    int argc,
    JSValueConst *argv,
    int magic,
    JSValue *func_data
) {
    (void)this_val;
    JamQjsContext *qctx = (JamQjsContext *)JS_GetContextOpaque(js_ctx);
    if (!qctx || magic != 0 || !func_data) {
        return JS_UNDEFINED;
    }
    uint32_t cb_gen = 0;
    if (JS_ToUint32(js_ctx, &cb_gen, func_data[0]) != 0) {
        return JS_UNDEFINED;
    }
    JamPendingFetch *pf = &qctx->pending_fetch;
    if (pf->in_use && !pf->settled && pf->generation == cb_gen) {
        pf->result = (argc > 0) ? JS_DupValue(js_ctx, argv[0]) : JS_UNDEFINED;
        pf->rejected = 0;
        pf->settled = 1;
        if (pf->registered) {
            qctx->settled_fetch_ready = 1u;
            qctx->settled_fetch_gen = cb_gen;
        }
    }
    return JS_UNDEFINED;
}

static JSValue qjs_fetch_on_reject(
    JSContext *js_ctx,
    JSValueConst this_val,
    int argc,
    JSValueConst *argv,
    int magic,
    JSValue *func_data
) {
    (void)this_val;
    JamQjsContext *qctx = (JamQjsContext *)JS_GetContextOpaque(js_ctx);
    if (!qctx || magic != 0 || !func_data) {
        return JS_UNDEFINED;
    }
    uint32_t cb_gen = 0;
    if (JS_ToUint32(js_ctx, &cb_gen, func_data[0]) != 0) {
        return JS_UNDEFINED;
    }
    JamPendingFetch *pf = &qctx->pending_fetch;
    if (pf->in_use && !pf->settled && pf->generation == cb_gen) {
        pf->result = (argc > 0) ? JS_DupValue(js_ctx, argv[0]) : JS_UNDEFINED;
        pf->rejected = 1;
        pf->settled = 1;
        if (pf->registered) {
            qctx->settled_fetch_ready = 1u;
            qctx->settled_fetch_gen = cb_gen;
        }
    }
    return JS_UNDEFINED;
}

static JamQjsContext *qjs_context_new_impl(JamQjsRuntime *rt, int install_web_globals) {
    if (!rt || !rt->rt) {
        return NULL;
    }
    JS_UpdateStackTop(rt->rt);
    JSContext *ctx = JS_NewContext(rt->rt);
    if (!ctx) {
        return NULL;
    }
    JamQjsContext *wrap = (JamQjsContext *)calloc(1, sizeof(JamQjsContext));
    if (!wrap) {
        JS_FreeContext(ctx);
        return NULL;
    }
    wrap->owned_outbox = jam_sched_outbox_new();
    if (!wrap->owned_outbox) {
        free(wrap);
        JS_FreeContext(ctx);
        return NULL;
    }
    wrap->outbox = wrap->owned_outbox;
    wrap->rt_wrap = rt;
    wrap->rt = rt->rt;
    wrap->ctx = ctx;
    wrap->add_fn = JS_UNDEFINED;
    wrap->entry_obj = JS_UNDEFINED;
    wrap->res_stream.pull_fn = JS_UNDEFINED;
    wrap->res_stream.body_obj = JS_UNDEFINED;
    wrap->res_stream.enqueue_fn = JS_UNDEFINED;
    wrap->res_stream.close_fn = JS_UNDEFINED;
    wrap->res_stream.error_fn = JS_UNDEFINED;
    JS_SetContextOpaque(ctx, wrap);
    JS_SetInterruptHandler(rt->rt, qjs_interrupt_handler, wrap);

    if (install_web_globals && jam_qjs_install_web_globals(ctx) != 0) {
        jam_qjs_context_free(wrap);
        return NULL;
    }
    return wrap;
}

JamQjsContext *jam_qjs_context_new(JamQjsRuntime *rt) {
    return qjs_context_new_impl(rt, 1);
}

void jam_qjs_immortalize_prefork(JamQjsRuntime *rt) {
    if (rt && rt->rt) JS_ImmortalizePrefork(rt->rt);
}

JamQjsContext *jam_qjs_context_new_bare(JamQjsRuntime *rt) {
    return qjs_context_new_impl(rt, 0);
}

static void res_stream_reset(JamQjsContext *qctx);

void jam_qjs_context_free(JamQjsContext *ctx) {
    if (!ctx) {
        return;
    }
    if (ctx->ctx) {
        JS_FreeValue(ctx->ctx, ctx->add_fn);
        ctx->add_fn = JS_UNDEFINED;
        JS_FreeValue(ctx->ctx, ctx->entry_obj);
        ctx->entry_obj = JS_UNDEFINED;
        for (size_t i = 0; i < ctx->timer_payload_len; i++) {
            free_timer_slot(ctx, &ctx->timer_payloads[i]);
        }
        if (ctx->pending_fetch.in_use) {
            if (ctx->pending_fetch.settled) {
                JS_FreeValue(ctx->ctx, ctx->pending_fetch.result);
            }
            memset(&ctx->pending_fetch, 0, sizeof(ctx->pending_fetch));
        }
    }
    res_stream_reset(ctx);
    free(ctx->timer_payloads);
    ctx->timer_payloads = NULL;
    ctx->timer_payload_len = 0;
    ctx->timer_payload_cap = 0;
    ctx->timer_payload_active = 0;
    for (size_t i = ctx->log_head; i < ctx->log_len; i++) {
        free(ctx->log_entries[i].msg);
    }
    free(ctx->log_entries);
    ctx->log_entries = NULL;
    ctx->log_head = 0;
    ctx->log_len = 0;
    ctx->log_cap = 0;
    ctx->log_dropped = 0;
    jam_sched_outbox_free(ctx->owned_outbox);
    ctx->owned_outbox = NULL;
    ctx->outbox = NULL;
    jam_qjs_release_request_handles(ctx);
    free(ctx->req_handles);
    ctx->req_handles = NULL;
    ctx->req_handle_cap = 0;
    free(ctx->thunks);
    ctx->thunks = NULL;
    free(ctx->thunk_arities);
    ctx->thunk_arities = NULL;
    ctx->thunk_count = 0;
    ctx->thunk_cap = 0;
    ctx->thunk_binder_installed = 0;
    if (ctx->rt) {
        JS_SetInterruptHandler(ctx->rt, NULL, NULL);
    }
    if (ctx->ctx) {
        JS_SetContextOpaque(ctx->ctx, NULL);
        JS_FreeContext(ctx->ctx);
        ctx->ctx = NULL;
    }
    free(ctx);
}

static void log_qjs_exc(JSContext *js_ctx, const char *prefix);
static void delete_thunk_binder(JamQjsContext *ctx) {
    if (!ctx || !ctx->ctx || !ctx->thunk_binder_installed) return;
    ctx->thunk_binder_installed = 0;
    JSValue g = JS_GetGlobalObject(ctx->ctx);
    JSAtom a = JS_NewAtom(ctx->ctx, "__jam_bind_aot_thunk");
    (void)JS_DeleteProperty(ctx->ctx, g, a, 0);
    JS_FreeAtom(ctx->ctx, a);
    JS_FreeValue(ctx->ctx, g);
}

int32_t jam_qjs_load_script(JamQjsContext *ctx, const char *code, size_t code_len, const char *filename) {
    if (!ctx || !ctx->ctx || !code || code_len > 64u * 1024u * 1024u) { delete_thunk_binder(ctx); return -1; }
    JS_UpdateStackTop(ctx->rt);
    char *buf = (char *)malloc(code_len + 1);
    if (!buf) { delete_thunk_binder(ctx); return -2; }
    memcpy(buf, code, code_len);
    buf[code_len] = '\0';
    JSValue val = JS_Eval(ctx->ctx, buf, code_len, filename ? filename : "<bundle>", JS_EVAL_TYPE_GLOBAL);
    free(buf);
    delete_thunk_binder(ctx);
    if (JS_IsException(val)) { log_qjs_exc(ctx->ctx, "jam_qjs_load_script error"); return -3; }
    JS_FreeValue(ctx->ctx, val);
    return 0;
}

int32_t jam_qjs_compile_bytecode(const uint8_t *code, size_t code_len, uint8_t *out_buf, size_t out_cap, size_t *out_len) {
    if (!code || !out_len || code_len > 64u * 1024u * 1024u) return -1;
    JSRuntime *rt = JS_NewRuntime();
    if (!rt) return -2;
    JS_SetMaxStackSize(rt, 1024 * 1024);
    JSContext *ctx = JS_NewContextRaw(rt);
    if (!ctx || JS_AddIntrinsicBaseObjects(ctx) < 0 || JS_AddIntrinsicEval(ctx) < 0 || JS_AddIntrinsicBigInt(ctx) < 0) {
        if (ctx) JS_FreeContext(ctx);
        JS_FreeRuntime(rt);
        return -3;
    }
    JS_AddIntrinsicRegExpCompiler(ctx);
    char *src = (char *)malloc(code_len + 1);
    if (!src) { JS_FreeContext(ctx); JS_FreeRuntime(rt); return -4; }
    memcpy(src, code, code_len);
    src[code_len] = '\0';
    JSValue obj = JS_Eval(ctx, src, code_len, "<jam:bundle>", JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
    free(src);
    if (JS_IsException(obj)) {
        log_qjs_exc(ctx, "jam_qjs_compile_bytecode error");
        JS_FreeContext(ctx);
        JS_FreeRuntime(rt);
        return -5;
    }
    size_t bc_len = 0;
    uint8_t *bc = JS_WriteObject(ctx, &bc_len, obj, JS_WRITE_OBJ_BYTECODE | JS_WRITE_OBJ_STRIP_SOURCE);
    JS_FreeValue(ctx, obj);
    if (!bc) { JS_FreeContext(ctx); JS_FreeRuntime(rt); return -6; }
    *out_len = bc_len;
    int32_t rc = (out_buf && bc_len <= out_cap) ? (memcpy(out_buf, bc, bc_len), 0) : -7;
    js_free(ctx, bc);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    return rc;
}

int32_t jam_qjs_load_bytecode(JamQjsContext *ctx, const uint8_t *bc, size_t bc_len) {
    if (!ctx || !ctx->ctx || !bc || bc_len == 0) { delete_thunk_binder(ctx); return -1; }
    JS_UpdateStackTop(ctx->rt);
    JSValue obj = JS_ReadObject(ctx->ctx, bc, bc_len, JS_READ_OBJ_BYTECODE);
    if (JS_IsException(obj)) { delete_thunk_binder(ctx); log_qjs_exc(ctx->ctx, "jam_qjs_load_bytecode read error"); return -2; }
    JSValue val = JS_EvalFunction(ctx->ctx, obj);
    delete_thunk_binder(ctx);
    if (JS_IsException(val)) { log_qjs_exc(ctx->ctx, "jam_qjs_load_bytecode eval error"); return -3; }
    JS_FreeValue(ctx->ctx, val);
    return 0;
}

static void log_qjs_exc(JSContext *js_ctx, const char *prefix) {
    JSValue exc = JS_GetException(js_ctx);
    const char *msg = JS_ToCString(js_ctx, exc);
    if (msg) {
        fprintf(stderr, "%s: %s\n", prefix, msg);
        JS_FreeCString(js_ctx, msg);
    } else if (JS_HasException(js_ctx)) {
        JS_FreeValue(js_ctx, JS_GetException(js_ctx));
    }
    JS_FreeValue(js_ctx, exc);
}

static int32_t eval_and_bind_module(JamQjsContext *ctx, JSValue mod_obj, const char *label) {
    if (JS_VALUE_GET_TAG(mod_obj) != JS_TAG_MODULE) {
        JS_FreeValue(ctx->ctx, mod_obj);
        return -2;
    }
    JSModuleDef *mod = (JSModuleDef *)JS_VALUE_GET_PTR(mod_obj);
    if (JS_ResolveModule(ctx->ctx, mod_obj) < 0) {
        log_qjs_exc(ctx->ctx, label);
        JS_FreeValue(ctx->ctx, mod_obj);
        return -3;
    }
    /* JS_EvalFunction takes ownership of mod_obj. */
    JSValue eval_res = JS_EvalFunction(ctx->ctx, mod_obj);
    if (JS_IsException(eval_res)) {
        log_qjs_exc(ctx->ctx, label);
        return -4;
    }

    /* QuickJS-NG always returns a Promise from module evaluation; drain microtasks
     * (supporting top-level await) and surface rejections loudly. */
    if (JS_PromiseState(ctx->ctx, eval_res) == JS_PROMISE_PENDING) {
        int jobs = 0;
        const int kMaxInitJobs = 100000;
        while (JS_IsJobPending(ctx->rt) && jobs < kMaxInitJobs) {
            JSContext *jctx = NULL;
            int jrc = JS_ExecutePendingJob(ctx->rt, &jctx);
            if (jrc < 0) {
                if (jctx) {
                    log_qjs_exc(jctx, label);
                }
                JS_FreeValue(ctx->ctx, eval_res);
                return -5;
            }
            if (jrc == 0) {
                break;
            }
            jobs++;
        }
    }

    JSPromiseStateEnum pst = JS_PromiseState(ctx->ctx, eval_res);
    if (pst == JS_PROMISE_REJECTED) {
        JSValue reason = JS_PromiseResult(ctx->ctx, eval_res);
        const char *msg = JS_ToCString(ctx->ctx, reason);
        if (msg) {
            fprintf(stderr, "%s (rejected): %s\n", label, msg);
            JS_FreeCString(ctx->ctx, msg);
        } else if (JS_HasException(ctx->ctx)) {
            JS_FreeValue(ctx->ctx, JS_GetException(ctx->ctx));
        }
        JS_FreeValue(ctx->ctx, reason);
        JS_FreeValue(ctx->ctx, eval_res);
        return -6;
    }
    if (pst == JS_PROMISE_PENDING) {
        fprintf(stderr, "%s: unresolved top-level await during module init\n", label);
        JS_FreeValue(ctx->ctx, eval_res);
        return -7;
    }
    JS_FreeValue(ctx->ctx, eval_res);

    JSValue ns = JS_GetModuleNamespace(ctx->ctx, mod);
    if (JS_IsException(ns)) {
        log_qjs_exc(ctx->ctx, label);
        return -8;
    }
    JSValue def = JS_GetPropertyStr(ctx->ctx, ns, "default");
    JS_FreeValue(ctx->ctx, ctx->entry_obj);
    ctx->entry_obj = JS_UNDEFINED;
    if (JS_IsException(def)) {
        JS_FreeValue(ctx->ctx, JS_GetException(ctx->ctx));
        ctx->entry_obj = ns;
    } else if (!JS_IsUndefined(def) && !JS_IsNull(def)) {
        ctx->entry_obj = def;
        JS_FreeValue(ctx->ctx, ns);
    } else {
        JS_FreeValue(ctx->ctx, def);
        ctx->entry_obj = ns;
    }
    return 0;
}

int32_t jam_qjs_compile_module_bytecode(
    const uint8_t *code,
    size_t code_len,
    uint8_t *out_buf,
    size_t out_cap,
    size_t *out_len
) {
    if (!code || !out_len || code_len > 64u * 1024u * 1024u) {
        return -1;
    }
    JSRuntime *rt = JS_NewRuntime();
    if (!rt) {
        return -2;
    }
    JS_SetMaxStackSize(rt, 2u * 1024u * 1024u);
    JSContext *ctx = JS_NewContext(rt);
    if (!ctx) {
        JS_FreeRuntime(rt);
        return -3;
    }
    char *src = (char *)malloc(code_len + 1u);
    if (!src) {
        JS_FreeContext(ctx);
        JS_FreeRuntime(rt);
        return -4;
    }
    memcpy(src, code, code_len);
    src[code_len] = '\0';

    JSValue obj = JS_Eval(ctx, src, code_len, "<jam:bundle>", JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    free(src);
    if (JS_IsException(obj)) {
        log_qjs_exc(ctx, "jam_qjs_compile_module_bytecode error");
        JS_FreeContext(ctx);
        JS_FreeRuntime(rt);
        return -5;
    }

    size_t bc_len = 0;
    uint8_t *bc = JS_WriteObject(ctx, &bc_len, obj, JS_WRITE_OBJ_BYTECODE | JS_WRITE_OBJ_STRIP_SOURCE);
    JS_FreeValue(ctx, obj);
    if (!bc) {
        JS_FreeContext(ctx);
        JS_FreeRuntime(rt);
        return -6;
    }

    *out_len = bc_len;
    int32_t rc = 0;
    if (out_buf && bc_len <= out_cap) {
        memcpy(out_buf, bc, bc_len);
    } else {
        rc = -7;
    }
    js_free(ctx, bc);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    return rc;
}

static int32_t compile_named_bytecode(
    JamQjsContext *qctx,
    const uint8_t *filename,
    size_t filename_len,
    const uint8_t *code,
    size_t code_len,
    int eval_type,
    const char *label,
    uint8_t *out_buf,
    size_t out_cap,
    size_t *out_len
) {
    if (!qctx || !qctx->ctx || !filename || filename_len == 0u || filename_len >= 256u ||
        (!code && code_len > 0u) || !out_len || code_len > 64u * 1024u * 1024u) {
        return -1;
    }
    JS_UpdateStackTop(qctx->rt);
    char fname[256];
    memcpy(fname, filename, filename_len);
    fname[filename_len] = '\0';
    char *src = (char *)malloc(code_len + 1u);
    if (!src) {
        return -2;
    }
    if (code_len > 0u) {
        memcpy(src, code, code_len);
    }
    src[code_len] = '\0';

    JSValue obj = JS_Eval(qctx->ctx, src, code_len, fname, eval_type | JS_EVAL_FLAG_COMPILE_ONLY);
    free(src);
    if (JS_IsException(obj)) {
        log_qjs_exc(qctx->ctx, label);
        return -3;
    }

    size_t bc_len = 0;
    uint8_t *bc = JS_WriteObject(qctx->ctx, &bc_len, obj, JS_WRITE_OBJ_BYTECODE | JS_WRITE_OBJ_STRIP_SOURCE | JS_WRITE_OBJ_STRIP_DEBUG);
    JS_FreeValue(qctx->ctx, obj);
    if (!bc) {
        if (JS_HasException(qctx->ctx)) {
            JS_FreeValue(qctx->ctx, JS_GetException(qctx->ctx));
        }
        return -4;
    }

    *out_len = bc_len;
    int32_t rc = 0;
    if (out_buf && bc_len <= out_cap) {
        memcpy(out_buf, bc, bc_len);
    } else {
        rc = -7;
    }
    js_free(qctx->ctx, bc);
    return rc;
}

int32_t jam_qjs_compile_named_module_bytecode(
    JamQjsContext *qctx,
    const uint8_t *filename,
    size_t filename_len,
    const uint8_t *code,
    size_t code_len,
    uint8_t *out_buf,
    size_t out_cap,
    size_t *out_len
) {
    return compile_named_bytecode(
        qctx, filename, filename_len, code, code_len,
        JS_EVAL_TYPE_MODULE, "jam_qjs_compile_named_module_bytecode error",
        out_buf, out_cap, out_len
    );
}

int32_t jam_qjs_compile_script_bytecode(
    JamQjsContext *qctx,
    const uint8_t *filename,
    size_t filename_len,
    const uint8_t *code,
    size_t code_len,
    uint8_t *out_buf,
    size_t out_cap,
    size_t *out_len
) {
    return compile_named_bytecode(
        qctx, filename, filename_len, code, code_len,
        JS_EVAL_TYPE_GLOBAL, "jam_qjs_compile_script_bytecode error",
        out_buf, out_cap, out_len
    );
}

int32_t jam_qjs_load_module_bytecode(JamQjsContext *ctx, const uint8_t *bc, size_t bc_len) {
    if (!ctx || !ctx->ctx || !bc || bc_len == 0u) { delete_thunk_binder(ctx); return -1; }
    JS_UpdateStackTop(ctx->rt);
    JSValue obj = JS_ReadObject(ctx->ctx, bc, bc_len, JS_READ_OBJ_BYTECODE);
    if (JS_IsException(obj)) { delete_thunk_binder(ctx); log_qjs_exc(ctx->ctx, "jam_qjs_load_module_bytecode read error"); return -2; }
    int32_t rc = eval_and_bind_module(ctx, obj, "jam_qjs_load_module_bytecode");
    delete_thunk_binder(ctx);
    return rc;
}

int32_t jam_qjs_load_module_script(JamQjsContext *ctx, const char *code, size_t code_len, const char *filename) {
    if (!ctx || !ctx->ctx || !code || code_len > 64u * 1024u * 1024u) { delete_thunk_binder(ctx); return -1; }
    JS_UpdateStackTop(ctx->rt);
    char *buf = (char *)malloc(code_len + 1u);
    if (!buf) { delete_thunk_binder(ctx); return -2; }
    memcpy(buf, code, code_len);
    buf[code_len] = '\0';
    JSValue obj = JS_Eval(ctx->ctx, buf, code_len, filename ? filename : "<jam:bundle>", JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
    free(buf);
    if (JS_IsException(obj)) { delete_thunk_binder(ctx); log_qjs_exc(ctx->ctx, "jam_qjs_load_module_script compile error"); return -3; }
    int32_t rc = eval_and_bind_module(ctx, obj, "jam_qjs_load_module_script");
    delete_thunk_binder(ctx);
    return rc;
}

void jam_qjs_run_gc(JamQjsContext *ctx) { if (ctx && ctx->rt) JS_RunGC(ctx->rt); }

static JAM_NO_SANITIZE_FUNCTION uint64_t call_jam_worker_thunk(
    JamQjsThunkFn fn, JamRequestCtx *ctx, uint32_t argc, const uint64_t *argv
) {
    return fn(ctx, argc, argv);
}

static JSValue qjs_aot_thunk_trampoline(
    JSContext *js_ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValueConst *func_data
) {
    JamQjsContext *qctx = (JamQjsContext *)JS_GetContextOpaque(js_ctx);
    if (!qctx || !qctx->active_req || magic < 0 || (size_t)magic >= qctx->thunk_count || !qctx->thunks[magic] || argc > 16) {
        return (func_data && JS_IsFunction(js_ctx, func_data[0]))
            ? JS_Call(js_ctx, func_data[0], this_val, argc, argv) : JS_UNDEFINED;
    }
    uint64_t handles[16];
    uint32_t n = (uint32_t)(argc > 0 ? argc : 0);
    for (uint32_t i = 0; i < n; i++) {
        uint64_t h = track_jsval(qctx, JS_DupValue(js_ctx, argv[i]));
        if (h == 0) return JS_EXCEPTION;
        handles[i] = h;
    }
    int32_t prev_ready = qctx->active_req->res_ready;
    uint64_t ret_h = call_jam_worker_thunk(qctx->thunks[magic], qctx->active_req, n, handles);
    int32_t is_to = qctx->active_req->is_timeout || (qctx->active_req->interrupt_flag && *qctx->active_req->interrupt_flag != 0);
    if (qctx->active_req->has_exception || is_to) {
        if (is_to) {
            if (qctx->active_req->api && qctx->active_req->api->throw_timeout) qctx->active_req->api->throw_timeout(qctx->active_req);
            else qctx->active_req->is_timeout = 1;
            const char *tmsg = qctx->active_req->exc_msg_ptr ? (const char *)qctx->active_req->exc_msg_ptr : "interrupted";
            uint64_t tlen_u = qctx->active_req->exc_msg_ptr ? qctx->active_req->exc_msg_len : (uint64_t)strlen(tmsg);
            int tlen = tlen_u > (uint64_t)INT_MAX ? INT_MAX : (int)tlen_u;
            JSValue exc = JS_NewInternalError(js_ctx, "%.*s", tlen, tmsg);
            JS_SetUncatchableError(js_ctx, exc);
            return JS_Throw(js_ctx, exc);
        }
        const char *msg = qctx->active_req->exc_msg_ptr ? (const char *)qctx->active_req->exc_msg_ptr : "AOT exception";
        uint64_t raw_len = qctx->active_req->exc_msg_ptr ? qctx->active_req->exc_msg_len : (uint64_t)strlen(msg);
        int mlen = raw_len > (uint64_t)INT_MAX ? INT_MAX : (int)raw_len;
        qctx->active_req->has_exception = 0;
        qctx->active_req->exc_msg_ptr = NULL;
        qctx->active_req->exc_msg_len = 0;
        if (!prev_ready) { qctx->active_req->res_ready = 0; qctx->active_req->res_status = 200; qctx->active_req->res_body_ptr = NULL; qctx->active_req->res_body_len = 0; }
        return JS_ThrowPlainError(js_ctx, "%.*s", mlen, msg);
    }
    if (ret_h == JAM_DEOPT_SENTINEL) {
        return (func_data && JS_IsFunction(js_ctx, func_data[0]))
            ? JS_Call(js_ctx, func_data[0], this_val, argc, argv) : JS_UNDEFINED;
    }
    return JS_DupValue(js_ctx, lookup_jsval(qctx, ret_h));
}

static JSValue qjs_bind_aot_thunk(JSContext *js_ctx, JSValueConst this_val, int argc, JSValueConst *argv) {
    (void)this_val;
    JamQjsContext *qctx = (JamQjsContext *)JS_GetContextOpaque(js_ctx);
    int32_t idx = -1;
    if (!qctx || argc < 2 || JS_ToInt32(js_ctx, &idx, argv[0]) != 0 || idx < 0 ||
        (size_t)idx >= qctx->thunk_count || !JS_IsFunction(js_ctx, argv[1])) {
        return JS_ThrowTypeError(js_ctx, "invalid AOT thunk bind");
    }
    JSValueConst orig = argv[1];
    return JS_NewCFunctionData(js_ctx, qjs_aot_thunk_trampoline, (int)qctx->thunk_arities[idx], idx, 1, &orig);
}

int32_t jam_qjs_register_thunk(JamQjsContext *ctx, const JamQjsThunkEntry *entry) {
    if (!ctx || !ctx->ctx || !entry || !entry->name || !entry->thunk_fn) return -1;
    if (ctx->thunk_count >= 32767u || entry->arity > 16u) return -5;
    if (ctx->thunk_count == ctx->thunk_cap) {
        size_t next_cap = ctx->thunk_cap == 0 ? 8 : ctx->thunk_cap * 2;
        JamQjsThunkFn *grown = (JamQjsThunkFn *)realloc(ctx->thunks, next_cap * sizeof(*grown));
        if (!grown) return -2;
        ctx->thunks = grown; /* retain ownership: realloc may have freed old ptr */
        uint8_t *ar = (uint8_t *)realloc(ctx->thunk_arities, next_cap * sizeof(*ar));
        if (!ar) return -2; /* keep thunk_cap at old count so next call retries */
        ctx->thunk_arities = ar;
        ctx->thunk_cap = next_cap;
    }
    size_t idx = ctx->thunk_count++;
    ctx->thunks[idx] = entry->thunk_fn;
    ctx->thunk_arities[idx] = (uint8_t)entry->arity;
    if (!ctx->thunk_binder_installed) {
        JSValue b = JS_NewCFunction(ctx->ctx, qjs_bind_aot_thunk, "__jam_bind_aot_thunk", 2);
        if (JS_IsException(b)) { JS_FreeValue(ctx->ctx, JS_GetException(ctx->ctx)); return -3; }
        JSValue g = JS_GetGlobalObject(ctx->ctx);
        int rc = JS_SetPropertyStr(ctx->ctx, g, "__jam_bind_aot_thunk", b);
        JS_FreeValue(ctx->ctx, g);
        if (rc < 0) { JS_FreeValue(ctx->ctx, JS_GetException(ctx->ctx)); return -4; }
        ctx->thunk_binder_installed = 1;
    }
    return 0;
}

void jam_qjs_format_merged_stack(JamRequestCtx *req, const char *js_exc_msg, const char *js_stack) {
    if (!req || !req->arena) {
        return;
    }
    char buf[4096];
    const size_t cap = sizeof(buf);
    const char *msg = (js_exc_msg && js_exc_msg[0]) ? js_exc_msg : "Error";
    int n = snprintf(buf, cap, "%s", msg);
    size_t pos = (n > 0) ? ((size_t)n < cap ? (size_t)n : cap - 1u) : 0u;

    /* Append AOT .jam_frames shadow stack from innermost frame outward. */
    if (req->frames && req->shadow_depth > 0) {
        uint32_t depth = req->shadow_depth > JAM_SHADOW_STACK_MAX ? JAM_SHADOW_STACK_MAX : req->shadow_depth;
        for (uint32_t idx = depth; idx > 0 && pos + 1u < cap; idx--) {
            uint32_t fid = req->shadow_stack[idx - 1u];
            if (fid < req->frame_count) {
                const JamFrameEntry *fe = &req->frames[fid];
                int w = snprintf(
                    buf + pos, cap - pos, "\n    at %s (%s:%u:%u)",
                    fe->function_name ? fe->function_name : "<anonymous>",
                    fe->file_name ? fe->file_name : "<worker.ts>",
                    fe->line, fe->column
                );
                if (w > 0) {
                    pos = ((size_t)w < cap - pos) ? (pos + (size_t)w) : (cap - 1u);
                }
            }
        }
    }
    if (js_stack && js_stack[0] && pos + 1u < cap) {
        int w = snprintf(buf + pos, cap - pos, "\n%s", js_stack);
        if (w > 0) {
            pos = ((size_t)w < cap - pos) ? (pos + (size_t)w) : (cap - 1u);
        }
    }

    static const char kFallbackExc[] = "Error: exception formatting failed (arena OOM)";
    uint8_t *arena_copy = (uint8_t *)jam_arena_alloc(req->arena, pos + 1u, 1u);
    const uint8_t *msg_ptr = (const uint8_t *)kFallbackExc;
    size_t msg_len = sizeof(kFallbackExc) - 1u;
    if (arena_copy) {
        if (pos > 0) {
            memcpy(arena_copy, buf, pos);
        }
        arena_copy[pos] = '\0';
        msg_ptr = arena_copy;
        msg_len = pos;
    }
    req->has_exception = 1;
    req->exc_msg_ptr = msg_ptr;
    req->exc_msg_len = msg_len;
    if (!req->res_ready) {
        req->res_status = 500;
        req->res_body_ptr = msg_ptr;
        req->res_body_len = msg_len;
        req->res_ct_ptr = (const uint8_t *)"text/plain; charset=utf-8";
        req->res_ct_len = 25;
        req->res_ready = 1;
    }
}

static void report_qjs_error_value(JamRequestCtx *req, JSContext *js_ctx, JSValue exc, const char *fallback_msg, int check_timeout) {
    JamQjsContext *qctx = (JamQjsContext *)JS_GetContextOpaque(js_ctx);
    JamQjsRuntime *rt_wrap = qctx ? qctx->rt_wrap : NULL;
    int is_oom = JS_IsUninitialized(exc) ? 1 : 0;
    if (!is_oom && rt_wrap && rt_wrap->oom_hit && (JS_IsNull(exc) || JS_IsUncatchableError(exc))) {
        is_oom = 1;
    }
    const char *msg = is_oom ? NULL : JS_ToCString(js_ctx, exc);
    if (!msg && !is_oom && JS_HasException(js_ctx)) {
        JSValue sec = JS_GetException(js_ctx);
        if (JS_IsUninitialized(sec) || (rt_wrap && rt_wrap->oom_hit)) {
            is_oom = 1;
        } else {
            const char *smsg = JS_ToCString(js_ctx, sec);
            if (!smsg && JS_HasException(js_ctx)) {
                JS_FreeValue(js_ctx, JS_GetException(js_ctx));
                is_oom = 1;
            } else if (smsg && strstr(smsg, "out of memory") != NULL) {
                is_oom = 1;
            }
            if (smsg) {
                JS_FreeCString(js_ctx, smsg);
            }
        }
        JS_FreeValue(js_ctx, sec);
    }
    if (rt_wrap) {
        if (is_oom) {
            rt_wrap->req_oom_hit = 1;
        }
        rt_wrap->oom_hit = 0;
    }
    JSValue stack_val = is_oom ? JS_UNDEFINED : JS_GetPropertyStr(js_ctx, exc, "stack");
    if (JS_IsException(stack_val)) {
        JS_FreeValue(js_ctx, JS_GetException(js_ctx));
        stack_val = JS_UNDEFINED;
    }
    const char *stack_str = JS_IsString(stack_val) ? JS_ToCString(js_ctx, stack_val) : NULL;
    if (!stack_str && JS_HasException(js_ctx)) {
        JS_FreeValue(js_ctx, JS_GetException(js_ctx));
    }

    int is_timeout = check_timeout && req && (req->is_timeout || (req->interrupt_flag && *req->interrupt_flag != 0));
    if (!is_oom && msg && strstr(msg, "out of memory") != NULL) {
        is_oom = 1;
    }

    if (is_timeout && req->api && req->api->throw_timeout) {
        req->api->throw_timeout(req);
    } else if (is_oom && req) {
        static const char kOomMsg[] = "JamMemoryLimitError: QuickJS heap limit exceeded";
        jam_qjs_format_merged_stack(req, kOomMsg, stack_str);
        if (!req->res_ready) {
            req->res_body_ptr = (const uint8_t *)kOomMsg;
            req->res_body_len = sizeof(kOomMsg) - 1;
            req->res_ct_ptr = (const uint8_t *)"text/plain; charset=utf-8";
            req->res_ct_len = 25;
            req->res_ready = 1;
        }
        req->res_status = 507;
    } else {
        jam_qjs_format_merged_stack(req, msg ? msg : fallback_msg, stack_str);
    }
    if (stack_str) {
        JS_FreeCString(js_ctx, stack_str);
    }
    JS_FreeValue(js_ctx, stack_val);
    if (msg) {
        JS_FreeCString(js_ctx, msg);
    }
    JS_FreeValue(js_ctx, exc);
}

static void capture_qjs_exception(JamRequestCtx *req, JSContext *js_ctx) {
    report_qjs_error_value(req, js_ctx, JS_GetException(js_ctx), "JS Exception", 1);
}

int32_t jam_qjs_bridge_guard_f64(JamRequestCtx *req, uint64_t jam_val, double *out_f64) {
    if (!req || !req->qjs_ctx || !out_f64) {
        return 0;
    }
    JSValue v = lookup_jsval(req->qjs_ctx, jam_val);
    if (JS_IsNumber(v)) {
        double d = 0.0;
        if (JS_ToFloat64(req->qjs_ctx->ctx, &d, v) == 0) {
            *out_f64 = d;
            return 1;
        }
    }
    return 0;
}

int32_t jam_qjs_bridge_guard_str(JamRequestCtx *req, uint64_t jam_val, const uint8_t **out_ptr, uint64_t *out_len) {
    if (!req || !req->qjs_ctx || !req->arena || !out_ptr || !out_len) {
        return 0;
    }
    JSValue v = lookup_jsval(req->qjs_ctx, jam_val);
    if (!JS_IsString(v)) {
        return 0;
    }
    JSContext *js_ctx = req->qjs_ctx->ctx;
    size_t len = 0;
    const char *s = JS_ToCStringLen(js_ctx, &len, v);
    if (!s) {
        return 0;
    }
    if (len == 0) {
        *out_ptr = (const uint8_t *)"";
        *out_len = 0;
        JS_FreeCString(js_ctx, s);
        return 1;
    }
    uint8_t *copy = (uint8_t *)jam_arena_alloc(req->arena, len, 1);
    if (!copy) {
        JS_FreeCString(js_ctx, s);
        return 0;
    }
    memcpy(copy, s, len);
    *out_ptr = copy;
    *out_len = (uint64_t)len;
    JS_FreeCString(js_ctx, s);
    return 1;
}

int32_t jam_qjs_bridge_guard_bool(JamRequestCtx *req, uint64_t jam_val, int32_t *out_bool) {
    if (!req || !req->qjs_ctx || !out_bool) {
        return 0;
    }
    JSValue v = lookup_jsval(req->qjs_ctx, jam_val);
    if (!JS_IsBool(v)) {
        return 0;
    }
    *out_bool = JS_ToBool(req->qjs_ctx->ctx, v) ? 1 : 0;
    return 1;
}

uint64_t jam_qjs_bridge_eval_val(JamRequestCtx *req, const uint8_t *code, uint64_t code_len) {
    if (!req || !req->qjs_ctx || !code || code_len > 64u * 1024u * 1024u) {
        return 0;
    }
    JSContext *js_ctx = req->qjs_ctx->ctx;
    char *buf = (char *)malloc((size_t)code_len + 1);
    if (!buf) {
        return 0;
    }
    memcpy(buf, code, (size_t)code_len);
    buf[code_len] = '\0';
    JSValue val = JS_Eval(js_ctx, buf, (size_t)code_len, "<jam:eval>", JS_EVAL_TYPE_GLOBAL);
    free(buf);
    if (JS_IsException(val)) {
        capture_qjs_exception(req, js_ctx);
        return 0;
    }
    return track_jsval(req->qjs_ctx, val);
}

uint64_t jam_qjs_bridge_add_vals(JamRequestCtx *req, uint64_t lhs, uint64_t rhs) {
    if (!req || !req->qjs_ctx) {
        return 0;
    }
    JSContext *js_ctx = req->qjs_ctx->ctx;
    JSValue a = lookup_jsval(req->qjs_ctx, lhs);
    JSValue b = lookup_jsval(req->qjs_ctx, rhs);
    /* Use a hidden JS `+` helper stored inside JamQjsContext (never on globalThis)
     * for 100% ECMAScript ToPrimitive/string/number semantics without tampering risk. */
    if (!JS_IsFunction(js_ctx, req->qjs_ctx->add_fn)) {
        const char *add_src = "(function(a, b) { return a + b; })";
        JSValue compiled = JS_Eval(js_ctx, add_src, strlen(add_src), "<jam:add>", JS_EVAL_TYPE_GLOBAL);
        if (JS_IsException(compiled)) {
            capture_qjs_exception(req, js_ctx);
            return 0;
        }
        JS_FreeValue(js_ctx, req->qjs_ctx->add_fn);
        req->qjs_ctx->add_fn = compiled;
    }
    JSValue args[2] = { a, b };
    JSValue res = JS_Call(js_ctx, req->qjs_ctx->add_fn, JS_UNDEFINED, 2, args);
    if (JS_IsException(res)) {
        capture_qjs_exception(req, js_ctx);
        return 0;
    }
    return track_jsval(req->qjs_ctx, res);
}

void jam_qjs_bridge_val_to_str(JamRequestCtx *req, uint64_t jam_val, const uint8_t **out_ptr, uint64_t *out_len) {
    *out_ptr = (const uint8_t *)"";
    *out_len = 0;
    if (!req || !req->qjs_ctx || !req->arena) {
        return;
    }
    JSContext *js_ctx = req->qjs_ctx->ctx;
    JSValue v = lookup_jsval(req->qjs_ctx, jam_val);
    size_t len = 0;
    const char *s = JS_ToCStringLen(js_ctx, &len, v);
    if (!s) {
        capture_qjs_exception(req, js_ctx);
        return;
    }
    uint8_t *copy = (uint8_t *)jam_arena_alloc(req->arena, len > 0 ? len : 1, 1);
    if (copy && len > 0) {
        memcpy(copy, s, len);
        *out_ptr = copy;
        *out_len = (uint64_t)len;
    }
    JS_FreeCString(js_ctx, s);
}

uint64_t jam_qjs_bridge_box_f64(JamRequestCtx *req, double val) {
    if (!req || !req->qjs_ctx) {
        return 0;
    }
    return track_jsval(req->qjs_ctx, JS_NewFloat64(req->qjs_ctx->ctx, val));
}

uint64_t jam_qjs_bridge_box_str(JamRequestCtx *req, const uint8_t *ptr, uint64_t len) {
    if (!req || !req->qjs_ctx) {
        return 0;
    }
    const char *s = ptr ? (const char *)ptr : "";
    size_t slen = ptr ? (size_t)len : 0u;
    JSValue v = JS_NewStringLen(req->qjs_ctx->ctx, s, slen);
    if (JS_IsException(v)) {
        capture_qjs_exception(req, req->qjs_ctx->ctx);
        return 0;
    }
    return track_jsval(req->qjs_ctx, v);
}

uint64_t jam_qjs_bridge_box_bool(JamRequestCtx *req, int32_t val) {
    return (!req || !req->qjs_ctx) ? 0 : track_jsval(req->qjs_ctx, JS_NewBool(req->qjs_ctx->ctx, val ? 1 : 0));
}

static int drain_qjs_jobs(JamQjsContext *qctx, JamRequestCtx *req);
uint64_t jam_qjs_bridge_call_export(JamRequestCtx *req, const uint8_t *name_ptr, uint64_t name_len, uint32_t argc, const uint64_t *argv) {
    if (!req || !req->qjs_ctx || !req->qjs_ctx->ctx) return 0;
    if (!name_ptr || name_len == 0u || name_len >= 256u || argc > 16u || (argc > 0u && !argv) || memchr(name_ptr, 0, (size_t)name_len) != NULL) {
        jam_qjs_format_merged_stack(req, "invalid QJS export call argument", NULL);
        return 0;
    }
    JamQjsContext *qctx = req->qjs_ctx;
    JSContext *js_ctx = qctx->ctx;
    char cname[256];
    memcpy(cname, name_ptr, (size_t)name_len);
    cname[name_len] = '\0';
    JSValue global = JS_GetGlobalObject(js_ctx), this_obj = global, fn = JS_UNDEFINED;
    if (JS_IsObject(qctx->entry_obj)) {
        fn = JS_GetPropertyStr(js_ctx, qctx->entry_obj, cname);
        if (JS_IsException(fn)) { capture_qjs_exception(req, js_ctx); JS_FreeValue(js_ctx, global); return 0; }
        if (!JS_IsUndefined(fn)) this_obj = qctx->entry_obj;
    }
    if (JS_IsUndefined(fn)) {
        fn = JS_GetPropertyStr(js_ctx, global, cname);
        if (JS_IsException(fn)) { capture_qjs_exception(req, js_ctx); JS_FreeValue(js_ctx, global); return 0; }
    }
    if (!JS_IsFunction(js_ctx, fn)) {
        JS_FreeValue(js_ctx, fn);
        JS_FreeValue(js_ctx, global);
        (void)JS_ThrowTypeError(js_ctx, "QJS export '%s' is not a function", cname);
        capture_qjs_exception(req, js_ctx);
        return 0;
    }
    JSValue jargs[16];
    for (uint32_t i = 0; i < argc; i++) jargs[i] = lookup_jsval(qctx, argv[i]);
    JSValue res = JS_Call(js_ctx, fn, this_obj, (int)argc, jargs);
    JS_FreeValue(js_ctx, fn);
    JS_FreeValue(js_ctx, global);
    if (JS_IsException(res)) { capture_qjs_exception(req, js_ctx); return 0; }
    JSPromiseStateEnum pst = JS_PromiseState(js_ctx, res);
    if (pst == JS_PROMISE_PENDING) {
        int drc = drain_qjs_jobs(qctx, req);
        if (drc < 0) {
            JS_FreeValue(js_ctx, res);
            if (drc == -1) {
                if (req->api && req->api->throw_timeout) req->api->throw_timeout(req);
                else { req->is_timeout = 1; jam_qjs_format_merged_stack(req, "Error: script execution timed out", NULL); }
            }
            return 0;
        }
        pst = JS_PromiseState(js_ctx, res);
    }
    if (pst == JS_PROMISE_FULFILLED) {
        JSValue inner = JS_PromiseResult(js_ctx, res);
        JS_FreeValue(js_ctx, res);
        res = inner;
    } else if (pst == JS_PROMISE_REJECTED) {
        JSValue reason = JS_PromiseResult(js_ctx, res);
        JS_FreeValue(js_ctx, res);
        report_qjs_error_value(req, js_ctx, reason, "JS Exception", 1);
        return 0;
    } else if (pst == JS_PROMISE_PENDING) {
        JS_FreeValue(js_ctx, res);
        jam_qjs_format_merged_stack(req, "unresolved Promise in QJS export call", NULL);
        return 0;
    }
    return track_jsval(qctx, res);
}

static void res_stream_reset(JamQjsContext *qctx) {
    if (!qctx) return;
    JamQjsResStream *rs = &qctx->res_stream;
    if (qctx->ctx) {
        if (rs->active && JS_IsObject(rs->body_obj)) {
            JSValue cancel_fn = JS_GetPropertyStr(qctx->ctx, rs->body_obj, "__jamStreamCancel");
            if (JS_IsException(cancel_fn)) {
                JS_FreeValue(qctx->ctx, JS_GetException(qctx->ctx));
            } else if (JS_IsFunction(qctx->ctx, cancel_fn)) {
                JSValue rv = JS_Call(qctx->ctx, cancel_fn, rs->body_obj, 0, NULL);
                if (JS_IsException(rv)) {
                    JS_FreeValue(qctx->ctx, JS_GetException(qctx->ctx));
                } else {
                    JS_FreeValue(qctx->ctx, rv);
                }
            }
            JS_FreeValue(qctx->ctx, cancel_fn);
        }
        JS_FreeValue(qctx->ctx, rs->pull_fn);
        JS_FreeValue(qctx->ctx, rs->body_obj);
        JS_FreeValue(qctx->ctx, rs->enqueue_fn);
        JS_FreeValue(qctx->ctx, rs->close_fn);
        JS_FreeValue(qctx->ctx, rs->error_fn);
    }
    free(rs->buf);
    rs->active = 0u;
    rs->closed = 0u;
    rs->errored = 0u;
    rs->pulling = 0u;
    rs->stream_id = 0u;
    rs->generation = 0u;
    rs->error_code = 0u;
    rs->pull_fn = JS_UNDEFINED;
    rs->body_obj = JS_UNDEFINED;
    rs->enqueue_fn = JS_UNDEFINED;
    rs->close_fn = JS_UNDEFINED;
    rs->error_fn = JS_UNDEFINED;
    rs->buf = NULL;
    rs->buf_len = 0u;
    rs->buf_off = 0u;
    rs->buf_cap = 0u;
}

static int res_stream_cb_matches(JSContext *js_ctx, const JamQjsContext *qctx, JSValueConst *func_data) {
    if (!js_ctx || !qctx || !func_data || !qctx->res_stream.active || qctx->res_stream.generation == 0u) {
        return 0;
    }
    uint32_t cb_gen = 0u;
    if (JS_ToUint32(js_ctx, &cb_gen, func_data[0]) != 0) {
        if (JS_HasException(js_ctx)) {
            JS_FreeValue(js_ctx, JS_GetException(js_ctx));
        }
        return 0;
    }
    return cb_gen == qctx->res_stream.generation ? 1 : 0;
}

static int res_stream_append_bytes(JamQjsResStream *rs, const uint8_t *data, size_t len) {
    if (len == 0u) return 0;
    if (!data || len > JAM_QJS_RES_STREAM_MAX_BUF) return -2;
    size_t pending = rs->buf_len - rs->buf_off;
    if (len > JAM_QJS_RES_STREAM_MAX_BUF - pending) return -2;
    if (rs->buf_off > 0u && rs->buf_len + len > rs->buf_cap) {
        if (pending > 0u) {
            memmove(rs->buf, rs->buf + rs->buf_off, pending);
        }
        rs->buf_len = pending;
        rs->buf_off = 0u;
    }
    size_t need = rs->buf_len + len;
    if (need > rs->buf_cap) {
        size_t next_cap = rs->buf_cap == 0u ? 4096u : rs->buf_cap;
        while (next_cap < need) {
            if (next_cap >= JAM_QJS_RES_STREAM_MAX_BUF) {
                next_cap = JAM_QJS_RES_STREAM_MAX_BUF;
                break;
            }
            next_cap = (next_cap > JAM_QJS_RES_STREAM_MAX_BUF / 2u)
                ? JAM_QJS_RES_STREAM_MAX_BUF
                : next_cap * 2u;
        }
        uint8_t *grown = (uint8_t *)realloc(rs->buf, next_cap);
        if (!grown) return -1;
        rs->buf = grown;
        rs->buf_cap = next_cap;
    }
    memcpy(rs->buf + rs->buf_len, data, len);
    rs->buf_len += len;
    return 0;
}

static JSValue res_stream_enqueue_cb(
    JSContext *js_ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (!res_stream_cb_matches(js_ctx, qctx, func_data) || qctx->res_stream.closed || qctx->res_stream.errored) {
        return JS_FALSE;
    }
    if (argc < 1) {
        return JS_ThrowTypeError(js_ctx, "stream enqueue expects a Uint8Array, ArrayBuffer, or string");
    }
    JamQjsResStream *rs = &qctx->res_stream;
    int rc = 0;
    if (JS_IsString(argv[0])) {
        size_t slen = 0u;
        const char *sptr = JS_ToCStringLen(js_ctx, &slen, argv[0]);
        if (!sptr) return JS_EXCEPTION;
        rc = res_stream_append_bytes(rs, (const uint8_t *)sptr, slen);
        JS_FreeCString(js_ctx, sptr);
    } else if (JS_GetTypedArrayType(argv[0]) >= 0) {
        size_t boff = 0u, blen = 0u, bpe = 0u;
        JSValue backing = JS_GetTypedArrayBuffer(js_ctx, argv[0], &boff, &blen, &bpe);
        if (JS_IsException(backing)) {
            return JS_EXCEPTION;
        }
        size_t tlen = 0u;
        uint8_t *tptr = JS_GetArrayBuffer(js_ctx, &tlen, backing);
        if (!tptr || boff > tlen || blen > tlen - boff) {
            JS_FreeValue(js_ctx, backing);
            if (JS_HasException(js_ctx)) {
                JS_FreeValue(js_ctx, JS_GetException(js_ctx));
            }
            return JS_ThrowTypeError(js_ctx, "stream enqueue received detached buffer view");
        }
        if (blen > 0u) {
            rc = res_stream_append_bytes(rs, tptr + boff, blen);
        }
        JS_FreeValue(js_ctx, backing);
    } else if (JS_IsDataView(argv[0])) {
        return JS_ThrowTypeError(js_ctx, "stream enqueue DataView not supported yet; pass Uint8Array");
    } else if (JS_IsArrayBuffer(argv[0])) {
        size_t raw_len = 0u;
        uint8_t *raw_ptr = JS_GetArrayBuffer(js_ctx, &raw_len, argv[0]);
        if (!raw_ptr) {
            if (JS_HasException(js_ctx)) {
                JS_FreeValue(js_ctx, JS_GetException(js_ctx));
            }
            return JS_ThrowTypeError(js_ctx, "stream enqueue received detached ArrayBuffer");
        }
        if (raw_len > 0u) {
            rc = res_stream_append_bytes(rs, raw_ptr, raw_len);
        }
    } else {
        return JS_ThrowTypeError(js_ctx, "stream enqueue expects a Uint8Array, ArrayBuffer, or string");
    }
    if (rc == -2) {
        return JS_ThrowRangeError(js_ctx, "stream buffer limit exceeded");
    }
    if (rc != 0) {
        return JS_ThrowOutOfMemory(js_ctx);
    }
    rs->pulling = 0u;
    return JS_TRUE;
}

static JSValue res_stream_close_cb(
    JSContext *js_ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (res_stream_cb_matches(js_ctx, qctx, func_data) && !qctx->res_stream.errored) {
        qctx->res_stream.closed = 1u;
        qctx->res_stream.pulling = 0u;
    }
    return JS_UNDEFINED;
}

static JSValue res_stream_error_cb(
    JSContext *js_ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)magic;
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (res_stream_cb_matches(js_ctx, qctx, func_data) && !qctx->res_stream.closed && !qctx->res_stream.errored) {
        uint32_t code = 12u;
        if (argc >= 1 && JS_IsNumber(argv[0])) {
            uint32_t parsed = 0u;
            if (JS_ToUint32(js_ctx, &parsed, argv[0]) == 0 && parsed != 0u) {
                code = parsed;
            }
        }
        qctx->res_stream.errored = 1u;
        qctx->res_stream.pulling = 0u;
        qctx->res_stream.error_code = code;
    }
    return JS_UNDEFINED;
}

static JSValue res_stream_reject_cb(
    JSContext *js_ctx, JSValueConst this_val, int argc, JSValueConst *argv,
    int magic, JSValue *func_data
) {
    (void)this_val; (void)argc; (void)argv; (void)magic;
    JamQjsContext *qctx = js_ctx ? (JamQjsContext *)JS_GetContextOpaque(js_ctx) : NULL;
    if (res_stream_cb_matches(js_ctx, qctx, func_data) && !qctx->res_stream.closed && !qctx->res_stream.errored) {
        qctx->res_stream.errored = 1u;
        qctx->res_stream.pulling = 0u;
        if (qctx->res_stream.error_code == 0u) {
            qctx->res_stream.error_code = 12u;
        }
    }
    return JS_UNDEFINED;
}

int32_t jam_qjs_has_active_res_stream(const JamQjsContext *ctx, uint32_t stream_id) {
    if (!ctx || stream_id == 0u) return 0;
    return (ctx->res_stream.active && ctx->res_stream.stream_id == stream_id) ? 1 : 0;
}

int32_t jam_qjs_res_stream_needs_pull(const JamQjsContext *ctx) {
    if (!ctx) return 0;
    const JamQjsResStream *rs = &ctx->res_stream;
    return (rs->active && !rs->pulling && !rs->closed && !rs->errored && rs->buf_off == rs->buf_len) ? 1 : 0;
}

int32_t jam_qjs_step_res_stream(
    JamQjsContext *ctx,
    JamRequestCtx *req,
    int32_t invoke_pull,
    uint8_t *out_buf,
    size_t out_cap,
    uint64_t *out_len,
    uint32_t *out_flags
) {
    if (!ctx || !ctx->ctx || !out_len || !out_flags) return -1;
    *out_len = 0u;
    *out_flags = 0u;
    JamQjsResStream *rs = &ctx->res_stream;
    if (!rs->active) {
        *out_flags = JAM_STREAM_FLAG_CLOSED;
        return 0;
    }
    int oom = 0;
    if (invoke_pull != 0 && jam_qjs_res_stream_needs_pull(ctx)) {
        JS_UpdateStackTop(ctx->rt);
        JSContext *js_ctx = ctx->ctx;
        ctx->active_req = req;
        rs->pulling = 1u;
        JSValue fns[3] = { rs->enqueue_fn, rs->close_fn, rs->error_fn };
        JSValue rv = JS_Call(js_ctx, rs->pull_fn, rs->body_obj, 3, fns);
        if (JS_IsException(rv)) {
            JS_FreeValue(js_ctx, JS_GetException(js_ctx));
            rs->pulling = 0u;
            if (req && (req->is_timeout || (req->interrupt_flag && *req->interrupt_flag != 0))) {
                ctx->active_req = NULL;
                return 1;
            }
            rs->errored = 1u;
            rs->error_code = 12u;
        } else {
            int step_err = 0;
            if (JS_IsObject(rv)) {
                JSValue then_fn = JS_GetPropertyStr(js_ctx, rv, "then");
                if (JS_IsException(then_fn)) {
                    JS_FreeValue(js_ctx, JS_GetException(js_ctx));
                    step_err = 1;
                } else if (JS_IsFunction(js_ctx, then_fn)) {
                    JSValue gen_val = JS_NewUint32(js_ctx, rs->generation);
                    JSValue rej_fn = JS_NewCFunctionData2(
                        js_ctx, res_stream_reject_cb, "onReject", 1, 0, 1, &gen_val
                    );
                    JS_FreeValue(js_ctx, gen_val);
                    if (JS_IsException(rej_fn)) {
                        JS_FreeValue(js_ctx, JS_GetException(js_ctx));
                        step_err = 1;
                    } else {
                        JSValue args[2] = { JS_UNDEFINED, rej_fn };
                        JSValue chained = JS_Call(js_ctx, then_fn, rv, 2, args);
                        if (JS_IsException(chained)) {
                            JS_FreeValue(js_ctx, JS_GetException(js_ctx));
                            step_err = 1;
                        } else {
                            JS_FreeValue(js_ctx, chained);
                        }
                        JS_FreeValue(js_ctx, rej_fn);
                    }
                }
                JS_FreeValue(js_ctx, then_fn);
            }
            JS_FreeValue(js_ctx, rv);
            if (step_err) {
                if (req && (req->is_timeout || (req->interrupt_flag && *req->interrupt_flag != 0))) {
                    ctx->active_req = NULL;
                    return 1;
                }
                if (!rs->closed && !rs->errored) {
                    rs->errored = 1u;
                    rs->pulling = 0u;
                    rs->error_code = 12u;
                }
            } else {
                int jrc = drain_qjs_jobs(ctx, req);
                if (jrc == -1) {
                    ctx->active_req = NULL;
                    return 1;
                }
                if (jrc == -2) {
                    if (req && (req->is_timeout || (req->interrupt_flag && *req->interrupt_flag != 0))) {
                        ctx->active_req = NULL;
                        return 1;
                    }
                    if (!rs->closed && !rs->errored) {
                        rs->errored = 1u;
                        rs->pulling = 0u;
                        rs->error_code = 12u;
                    }
                }
            }
        }
        ctx->active_req = NULL;
    }

    if (jam_qjs_oom_hit(ctx)) {
        oom = 1;
        if (!rs->errored) {
            rs->errored = 1u;
            rs->pulling = 0u;
            rs->error_code = 12u;
        }
    }

    if (rs->errored) {
        rs->buf_off = 0u;
        rs->buf_len = 0u;
        *out_len = 0u;
        uint32_t ec = rs->error_code & 0xFFFFu;
        if (ec == 0u) ec = 12u;
        uint32_t flags = JAM_STREAM_FLAG_ERRORED | (ec << 16);
        if (oom || jam_qjs_has_pending_jobs(ctx)) {
            flags |= JAM_STREAM_FLAG_POISONED;
        }
        *out_flags = flags;
        return 0;
    }

    size_t pending = rs->buf_len - rs->buf_off;
    size_t take = (out_buf && out_cap > 0u) ? (pending < out_cap ? pending : out_cap) : 0u;
    if (take > 0u) {
        memcpy(out_buf, rs->buf + rs->buf_off, take);
        rs->buf_off += take;
        if (rs->buf_off >= rs->buf_len) {
            rs->buf_off = 0u;
            rs->buf_len = 0u;
        }
    }
    *out_len = (uint64_t)take;
    uint32_t flags = 0u;
    if (rs->buf_off < rs->buf_len) {
        flags |= JAM_STREAM_FLAG_MORE_BUFFERED;
    }
    if (rs->closed) {
        flags |= JAM_STREAM_FLAG_CLOSED;
        if (rs->buf_off == rs->buf_len && jam_qjs_has_pending_jobs(ctx)) {
            flags |= JAM_STREAM_FLAG_POISONED;
        }
    }
    if (rs->pulling) {
        flags |= JAM_STREAM_FLAG_PULL_PENDING;
    }
    *out_flags = flags;
    return 0;
}

static int32_t finalize_qjs_response(JamRequestCtx *req, JSContext *js_ctx, JSValue res, int rejected) {
    if (rejected) {
        report_qjs_error_value(req, js_ctx, res, "Unhandled Promise rejection", 0);
        return -6;
    }

    int32_t status = 200;
    JSValue st_prop = JS_GetPropertyStr(js_ctx, res, "status");
    if (JS_IsException(st_prop)) {
        JS_FreeValue(js_ctx, res);
        capture_qjs_exception(req, js_ctx);
        return -6;
    }
    if (JS_IsNumber(st_prop)) {
        (void)JS_ToInt32(js_ctx, &status, st_prop);
    }
    JS_FreeValue(js_ctx, st_prop);

    JSValue ct_prop = JS_GetPropertyStr(js_ctx, res, "headers");
    const uint8_t *ct_ptr = (const uint8_t *)"text/plain;charset=UTF-8";
    size_t ct_len = 24;
    if (JS_IsException(ct_prop)) {
        JS_FreeValue(js_ctx, res);
        capture_qjs_exception(req, js_ctx);
        return -6;
    }
    JSValue ct_val = JS_UNDEFINED;
    if (JS_IsObject(ct_prop)) {
        JSValue get_fn = JS_GetPropertyStr(js_ctx, ct_prop, "get");
        if (JS_IsFunction(js_ctx, get_fn)) {
            JSValue key = JS_NewString(js_ctx, "content-type");
            ct_val = JS_Call(js_ctx, get_fn, ct_prop, 1, &key);
            JS_FreeValue(js_ctx, key);
        }
        JS_FreeValue(js_ctx, get_fn);
    }
    JS_FreeValue(js_ctx, ct_prop);
    if (JS_IsException(ct_val)) {
        JS_FreeValue(js_ctx, res);
        capture_qjs_exception(req, js_ctx);
        return -6;
    }
    if (JS_IsString(ct_val)) {
        size_t clen = 0;
        const char *cstr = JS_ToCStringLen(js_ctx, &clen, ct_val);
        if (cstr && clen > 0 && req->arena) {
            uint8_t *ccopy = (uint8_t *)jam_arena_alloc(req->arena, clen, 1);
            if (ccopy) {
                memcpy(ccopy, cstr, clen);
                ct_ptr = ccopy;
                ct_len = clen;
            }
        }
        if (cstr) JS_FreeCString(js_ctx, cstr);
    }
    JS_FreeValue(js_ctx, ct_val);

    JSValue body_prop = JS_GetPropertyStr(js_ctx, res, "__jamRawBody");
    if (JS_IsException(body_prop)) { JS_FreeValue(js_ctx, JS_GetException(js_ctx)); body_prop = JS_UNDEFINED; }
    if (JS_IsUndefined(body_prop)) {
        body_prop = JS_GetPropertyStr(js_ctx, res, "body");
        if (JS_IsException(body_prop)) { JS_FreeValue(js_ctx, res); capture_qjs_exception(req, js_ctx); return -6; }
        if (JS_IsObject(body_prop)) {
            JSValue raw_prop = JS_GetPropertyStr(js_ctx, body_prop, "__jamRawBody");
            if (!JS_IsException(raw_prop) && !JS_IsUndefined(raw_prop)) { JS_FreeValue(js_ctx, body_prop); body_prop = raw_prop; }
            else if (JS_IsException(raw_prop)) JS_FreeValue(js_ctx, JS_GetException(js_ctx));
            else JS_FreeValue(js_ctx, raw_prop);
        }
    }
    if (JS_IsObject(body_prop)) {
        JSValue pull_prop = JS_GetPropertyStr(js_ctx, body_prop, "__jamStreamPull");
        if (JS_IsException(pull_prop)) {
            JS_FreeValue(js_ctx, body_prop);
            JS_FreeValue(js_ctx, res);
            capture_qjs_exception(req, js_ctx);
            return -6;
        }
        if (JS_IsFunction(js_ctx, pull_prop)) {
            if (req->qjs_ctx) {
                res_stream_reset(req->qjs_ctx);
                uint32_t gen = ++req->qjs_ctx->next_res_stream_gen;
                if (gen == 0u) gen = ++req->qjs_ctx->next_res_stream_gen;
                JSValue gen_val = JS_NewUint32(js_ctx, gen);
                JSValue enq_fn = JS_NewCFunctionData2(js_ctx, res_stream_enqueue_cb, "enqueue", 1, 0, 1, &gen_val);
                JSValue cls_fn = JS_NewCFunctionData2(js_ctx, res_stream_close_cb, "close", 0, 0, 1, &gen_val);
                JSValue err_fn = JS_NewCFunctionData2(js_ctx, res_stream_error_cb, "error", 1, 0, 1, &gen_val);
                JS_FreeValue(js_ctx, gen_val);
                if (JS_IsException(enq_fn) || JS_IsException(cls_fn) || JS_IsException(err_fn)) {
                    JS_FreeValue(js_ctx, enq_fn);
                    JS_FreeValue(js_ctx, cls_fn);
                    JS_FreeValue(js_ctx, err_fn);
                    JS_FreeValue(js_ctx, pull_prop);
                    JS_FreeValue(js_ctx, body_prop);
                    JS_FreeValue(js_ctx, res);
                    capture_qjs_exception(req, js_ctx);
                    return -6;
                }
                req->qjs_ctx->res_stream.active = 1u;
                req->qjs_ctx->res_stream.stream_id = req->stream_id;
                req->qjs_ctx->res_stream.generation = gen;
                req->qjs_ctx->res_stream.pull_fn = pull_prop;
                req->qjs_ctx->res_stream.body_obj = body_prop;
                req->qjs_ctx->res_stream.enqueue_fn = enq_fn;
                req->qjs_ctx->res_stream.close_fn = cls_fn;
                req->qjs_ctx->res_stream.error_fn = err_fn;
            } else {
                JS_FreeValue(js_ctx, pull_prop);
                JS_FreeValue(js_ctx, body_prop);
            }
            JS_FreeValue(js_ctx, res);
            req->res_status = status > 0 ? status : 200;
            req->res_body_ptr = (const uint8_t *)"";
            req->res_body_len = 0u;
            req->res_ct_ptr = ct_ptr;
            req->res_ct_len = ct_len;
            req->res_ready = 1;
            req->async_pending = 0;
            return 0;
        }
        JS_FreeValue(js_ctx, pull_prop);
    }
    JSValue body_src = JS_IsUndefined(body_prop) ? res : (JS_IsNull(body_prop) ? JS_NewString(js_ctx, "") : body_prop);
    int free_body_src = JS_IsNull(body_prop);
    uint8_t *copy = NULL;
    size_t blen = 0;
    int handled_binary = 0;
    if (JS_GetTypedArrayType(body_src) >= 0) {
        size_t boff = 0u, vlen = 0u, bpe = 0u;
        JSValue backing = JS_GetTypedArrayBuffer(js_ctx, body_src, &boff, &vlen, &bpe);
        if (JS_IsException(backing)) {
            JS_FreeValue(js_ctx, body_prop);
            JS_FreeValue(js_ctx, res);
            capture_qjs_exception(req, js_ctx);
            return -6;
        }
        size_t tlen = 0u;
        uint8_t *tptr = JS_GetArrayBuffer(js_ctx, &tlen, backing);
        if (!tptr || boff > tlen || vlen > tlen - boff) {
            JS_FreeValue(js_ctx, backing);
            JS_FreeValue(js_ctx, body_prop);
            JS_FreeValue(js_ctx, res);
            if (JS_HasException(js_ctx)) JS_FreeValue(js_ctx, JS_GetException(js_ctx));
            req->has_exception = 1;
            req->res_status = 500;
            return -6;
        }
        blen = vlen;
        if (blen > 0u && req->arena) {
            copy = (uint8_t *)jam_arena_alloc(req->arena, blen, 1);
            if (copy) memcpy(copy, tptr + boff, blen);
        }
        JS_FreeValue(js_ctx, backing);
        handled_binary = 1;
    } else if (JS_IsArrayBuffer(body_src)) {
        size_t raw_len = 0u;
        uint8_t *raw_ptr = JS_GetArrayBuffer(js_ctx, &raw_len, body_src);
        if (!raw_ptr) {
            JS_FreeValue(js_ctx, body_prop);
            JS_FreeValue(js_ctx, res);
            if (JS_HasException(js_ctx)) JS_FreeValue(js_ctx, JS_GetException(js_ctx));
            req->has_exception = 1;
            req->res_status = 500;
            return -6;
        }
        blen = raw_len;
        if (blen > 0u && req->arena) {
            copy = (uint8_t *)jam_arena_alloc(req->arena, blen, 1);
            if (copy) memcpy(copy, raw_ptr, blen);
        }
        handled_binary = 1;
    }
    if (!handled_binary) {
        const char *bstr = JS_ToCStringLen(js_ctx, &blen, body_src);
        if (!bstr && JS_HasException(js_ctx)) {
            JS_FreeValue(js_ctx, body_prop);
            JS_FreeValue(js_ctx, res);
            capture_qjs_exception(req, js_ctx);
            return -6;
        }
        if (bstr && blen > 0 && req->arena) {
            copy = (uint8_t *)jam_arena_alloc(req->arena, blen, 1);
            if (copy) {
                memcpy(copy, bstr, blen);
            }
        }
        if (bstr) {
            JS_FreeCString(js_ctx, bstr);
        }
    }
    if (free_body_src) JS_FreeValue(js_ctx, body_src);
    JS_FreeValue(js_ctx, body_prop);
    JS_FreeValue(js_ctx, res);

    req->res_status = status > 0 ? status : 200;
    req->res_body_ptr = copy ? copy : (const uint8_t *)"";
    req->res_body_len = copy ? blen : 0;
    req->res_ct_ptr = ct_ptr;
    req->res_ct_len = ct_len;
    req->res_ready = 1;
    req->async_pending = 0;
    return 0;
}

static int drain_qjs_jobs(JamQjsContext *qctx, JamRequestCtx *req) {
    JSContext *job_ctx = NULL;
    int jobs = 0;
    while (jobs < 10000) {
        if (req && (req->is_timeout || (req->interrupt_flag && *req->interrupt_flag != 0))) {
            return -1;
        }
        int rc = JS_ExecutePendingJob(qctx->rt, &job_ctx);
        if (rc <= 0) {
            if (rc < 0 && job_ctx) {
                if (req) {
                    capture_qjs_exception(req, job_ctx);
                } else {
                    JSValue exc = JS_GetException(job_ctx);
                    JS_FreeValue(job_ctx, exc);
                }
                return -2;
            }
            break;
        }
        jobs++;
    }
    return 0;
}

int32_t jam_qjs_bridge_dispatch_fetch(JamRequestCtx *req) {
    if (!req || !req->qjs_ctx) {
        return -1;
    }
    if (req->qjs_ctx->rt_wrap) {
        req->qjs_ctx->rt_wrap->oom_hit = 0;
    }
    JS_UpdateStackTop(req->qjs_ctx->rt);
    JSContext *js_ctx = req->qjs_ctx->ctx;
    JSValue entry = JS_UNDEFINED;
    if (!JS_IsUndefined(req->qjs_ctx->entry_obj) && !JS_IsNull(req->qjs_ctx->entry_obj)) {
        entry = JS_DupValue(js_ctx, req->qjs_ctx->entry_obj);
    } else {
        JSValue global = JS_GetGlobalObject(js_ctx);
        entry = JS_GetPropertyStr(js_ctx, global, "__jam_entry");
        JS_FreeValue(js_ctx, global);
        if (JS_IsException(entry)) {
            capture_qjs_exception(req, js_ctx);
            return -4;
        }
    }
    if (JS_IsUndefined(entry) || JS_IsNull(entry)) {
        JS_FreeValue(js_ctx, entry);
        return -2;
    }
    JSValue fetch_fn = JS_GetPropertyStr(js_ctx, entry, "fetch");
    if (JS_IsException(fetch_fn)) {
        JS_FreeValue(js_ctx, entry);
        capture_qjs_exception(req, js_ctx);
        return -4;
    }
    if (!JS_IsFunction(js_ctx, fetch_fn)) {
        JS_FreeValue(js_ctx, fetch_fn);
        JS_FreeValue(js_ctx, entry);
        return -3;
    }

    JSValue req_obj = JS_NewObject(js_ctx);
    if (JS_IsException(req_obj)) {
        JS_FreeValue(js_ctx, fetch_fn);
        JS_FreeValue(js_ctx, entry);
        capture_qjs_exception(req, js_ctx);
        return -4;
    }
    JSValue v_url = JS_NewStringLen(js_ctx, req->url_ptr ? (const char *)req->url_ptr : "", req->url_ptr ? (size_t)req->url_len : 0u);
    if (JS_IsException(v_url) || JS_SetPropertyStr(js_ctx, req_obj, "url", v_url) < 0) {
        JS_FreeValue(js_ctx, req_obj);
        JS_FreeValue(js_ctx, fetch_fn);
        JS_FreeValue(js_ctx, entry);
        capture_qjs_exception(req, js_ctx);
        return -4;
    }
    JSValue v_meth = JS_NewStringLen(js_ctx, req->method_ptr ? (const char *)req->method_ptr : "", req->method_ptr ? (size_t)req->method_len : 0u);
    if (JS_IsException(v_meth) || JS_SetPropertyStr(js_ctx, req_obj, "method", v_meth) < 0) {
        JS_FreeValue(js_ctx, req_obj);
        JS_FreeValue(js_ctx, fetch_fn);
        JS_FreeValue(js_ctx, entry);
        capture_qjs_exception(req, js_ctx);
        return -4;
    }
    JSValue v_body = JS_NewStringLen(js_ctx, req->body_ptr ? (const char *)req->body_ptr : "", req->body_ptr ? (size_t)req->body_len : 0u);
    if (JS_IsException(v_body) || JS_SetPropertyStr(js_ctx, req_obj, "body", v_body) < 0) {
        JS_FreeValue(js_ctx, req_obj);
        JS_FreeValue(js_ctx, fetch_fn);
        JS_FreeValue(js_ctx, entry);
        capture_qjs_exception(req, js_ctx);
        return -4;
    }
    JSValue g_obj = JS_GetGlobalObject(js_ctx);
    JSValue hdr_ctor = JS_GetPropertyStr(js_ctx, g_obj, "Headers");
    JS_FreeValue(js_ctx, g_obj);
    if (JS_IsConstructor(js_ctx, hdr_ctor)) {
        JSValue hdr_inst = JS_CallConstructor(js_ctx, hdr_ctor, 0, NULL);
        if (!JS_IsException(hdr_inst)) {
            (void)JS_SetPropertyStr(js_ctx, req_obj, "headers", hdr_inst);
        } else {
            JS_FreeValue(js_ctx, JS_GetException(js_ctx));
        }
    }
    JS_FreeValue(js_ctx, hdr_ctor);

    JSValue res = JS_Call(js_ctx, fetch_fn, entry, 1, &req_obj);
    JS_FreeValue(js_ctx, req_obj);
    JS_FreeValue(js_ctx, fetch_fn);
    JS_FreeValue(js_ctx, entry);

    if (JS_IsException(res)) {
        capture_qjs_exception(req, js_ctx);
        return -4;
    }
    if (req->is_timeout || (req->interrupt_flag && *req->interrupt_flag != 0)) {
        JS_FreeValue(js_ctx, res);
        if (req->api && req->api->throw_timeout) {
            req->api->throw_timeout(req);
        }
        return -4;
    }

    /* Drain QuickJS-NG microtask queue for async fetch() Promises. */
    if (drain_qjs_jobs(req->qjs_ctx, req) != 0) {
        JS_FreeValue(js_ctx, res);
        if (req->is_timeout || (req->interrupt_flag && *req->interrupt_flag != 0)) {
            if (req->api && req->api->throw_timeout) {
                req->api->throw_timeout(req);
            }
        }
        return -5;
    }

    /* Unwrap resolved Promise or suspend stream if Promise is still pending! */
    JSPromiseStateEnum pstate = JS_PromiseState(js_ctx, res);
    if (pstate == JS_PROMISE_FULFILLED) {
        JSValue inner = JS_PromiseResult(js_ctx, res);
        JS_FreeValue(js_ctx, res);
        return finalize_qjs_response(req, js_ctx, inner, 0);
    }
    if (pstate == JS_PROMISE_REJECTED) {
        JSValue reason = JS_PromiseResult(js_ctx, res);
        JS_FreeValue(js_ctx, res);
        return finalize_qjs_response(req, js_ctx, reason, 1);
    }
    if (pstate == JS_PROMISE_PENDING) {
        JamPendingFetch *pf = &req->qjs_ctx->pending_fetch;
        if (pf->in_use) {
            JS_FreeValue(js_ctx, res);
            jam_qjs_format_merged_stack(req, "Active pending fetch Promise already exists", NULL);
            return -7;
        }
        int slot_idx = 0;
        memset(pf, 0, sizeof(*pf));
        uint32_t gen = ++req->qjs_ctx->next_fetch_gen;
        if (gen == 0) {
            gen = ++req->qjs_ctx->next_fetch_gen;
        }
        pf->stream_id = req->stream_id;
        pf->generation = gen;
        pf->in_use = 1;

        JSValue gen_val = JS_NewUint32(js_ctx, gen);
        JSValue then_fn = JS_GetPropertyStr(js_ctx, res, "then");
        if (JS_IsException(then_fn)) {
            JS_FreeValue(js_ctx, gen_val);
            JS_FreeValue(js_ctx, res);
            memset(pf, 0, sizeof(*pf));
            capture_qjs_exception(req, js_ctx);
            return -8;
        }
        JSValue on_ok = JS_NewCFunctionData(js_ctx, qjs_fetch_on_fulfill, 1, slot_idx, 1, &gen_val);
        JSValue on_err = JS_NewCFunctionData(js_ctx, qjs_fetch_on_reject, 1, slot_idx, 1, &gen_val);
        if (JS_IsException(on_ok) || JS_IsException(on_err)) {
            JS_FreeValue(js_ctx, gen_val);
            if (!JS_IsException(on_ok)) JS_FreeValue(js_ctx, on_ok);
            if (!JS_IsException(on_err)) JS_FreeValue(js_ctx, on_err);
            JS_FreeValue(js_ctx, then_fn);
            JS_FreeValue(js_ctx, res);
            memset(pf, 0, sizeof(*pf));
            capture_qjs_exception(req, js_ctx);
            return -8;
        }
        JSValue args[2] = { on_ok, on_err };
        JSValue chained = JS_Call(js_ctx, then_fn, res, 2, args);
        JS_FreeValue(js_ctx, gen_val);
        JS_FreeValue(js_ctx, on_ok);
        JS_FreeValue(js_ctx, on_err);
        JS_FreeValue(js_ctx, then_fn);
        JS_FreeValue(js_ctx, res);
        if (JS_IsException(chained)) {
            if (pf->settled) {
                JS_FreeValue(js_ctx, pf->result);
            }
            memset(pf, 0, sizeof(*pf));
            capture_qjs_exception(req, js_ctx);
            return -8;
        }
        JS_FreeValue(js_ctx, chained);

        /* Handle synchronous/custom `.then` that settled immediately without throwing. */
        if (pf->settled) {
            JSValue val = pf->result;
            int rejected = pf->rejected;
            memset(pf, 0, sizeof(*pf));
            return finalize_qjs_response(req, js_ctx, val, rejected);
        }
        if (!req->qjs_ctx->outbox) {
            memset(pf, 0, sizeof(*pf));
            jam_qjs_format_merged_stack(req, "Scheduler outbox unavailable", NULL);
            return -8;
        }
        JamSchedEvent ev;
        memset(&ev, 0, sizeof(ev));
        ev.kind = JAM_SCHED_EV_REG_QJS_FETCH;
        ev.stream_id = req->stream_id;
        ev.op_id = (uint32_t)slot_idx;
        ev.aux = gen;
        if (jam_sched_outbox_push(req->qjs_ctx->outbox, &ev) != 0) {
            memset(pf, 0, sizeof(*pf));
            jam_qjs_format_merged_stack(req, "Scheduler event queue full", NULL);
            return -8;
        }
        pf->registered = 1;
        req->async_pending = 1;
        return JAM_FETCH_PENDING;
    }

    return finalize_qjs_response(req, js_ctx, res, 0);
}

void jam_qjs_set_sched_outbox(JamQjsContext *ctx, JamSchedOutbox *outbox) {
    if (!ctx) {
        return;
    }
    ctx->outbox = outbox ? outbox : ctx->owned_outbox;
}

uint64_t jam_qjs_drain_sched_events(JamQjsContext *ctx, JamSchedEvent *out, size_t out_cap) {
    if (!ctx || !ctx->outbox) {
        return 0;
    }
    return jam_sched_outbox_drain(ctx->outbox, out, out_cap);
}

uint64_t jam_qjs_take_settled_fetches(JamQjsContext *ctx, uint32_t *out_gens, size_t out_gens_cap) {
    if (!ctx || !ctx->settled_fetch_ready) {
        return 0;
    }
    if (out_gens && out_gens_cap > 0) {
        out_gens[0] = ctx->settled_fetch_gen;
    }
    ctx->settled_fetch_ready = 0u;
    ctx->settled_fetch_gen = 0u;
    return 1ull;
}

int32_t jam_qjs_has_pending_jobs(const JamQjsContext *ctx) {
    if (!ctx || !ctx->rt) {
        return 0;
    }
    return JS_IsJobPending(ctx->rt) ? 1 : 0;
}

int32_t jam_qjs_pump_pending_jobs(JamQjsContext *ctx, JamRequestCtx *req) {
    if (!ctx || !ctx->rt) {
        return 0;
    }
    JS_UpdateStackTop(ctx->rt);
    ctx->active_req = req;
    int rc = drain_qjs_jobs(ctx, req);
    ctx->active_req = NULL;
    return rc;
}

static void handle_timer_exception(JamQjsContext *ctx, JamRequestCtx *owner_req) {
    JSValue exc = JS_GetException(ctx->ctx);
    if (owner_req) {
        report_qjs_error_value(owner_req, ctx->ctx, exc, "Error", 1);
    } else {
        JS_FreeValue(ctx->ctx, exc);
    }
}

int32_t jam_qjs_invoke_timer(JamQjsContext *ctx, uint32_t timer_id, JamRequestCtx *owner_req) {
    if (!ctx || !ctx->ctx || timer_id == 0) {
        return 0;
    }
    size_t found = ctx->timer_payload_len;
    for (size_t i = 0; i < ctx->timer_payload_len; i++) {
        if (ctx->timer_payloads[i].active && ctx->timer_payloads[i].id == timer_id
            && (!owner_req || ctx->timer_payloads[i].stream_id == owner_req->stream_id)) {
            found = i;
            break;
        }
    }
    if (found == ctx->timer_payload_len) {
        return 0;
    }

    JS_UpdateStackTop(ctx->rt);
    ctx->active_req = owner_req;
    uint32_t prev_nesting = ctx->timer_nesting_level;

    if (!ctx->timer_payloads[found].is_interval) {
        /* Detach payload by value BEFORE invoking JS so re-entrant setTimeout/realloc is safe. */
        JamQjsTimerPayload t = ctx->timer_payloads[found];
        memset(&ctx->timer_payloads[found], 0, sizeof(ctx->timer_payloads[found]));
        if (ctx->timer_payload_active > 0) ctx->timer_payload_active--;
        maybe_shrink_timer_payloads(ctx);

        ctx->timer_nesting_level = t.nesting_level;
        JSValue rv = JS_UNDEFINED;
        if (t.is_code_str) {
            size_t clen = 0;
            const char *cs = JS_ToCStringLen(ctx->ctx, &clen, t.fn);
            if (cs) {
                rv = JS_Eval(ctx->ctx, cs, clen, "<timer>", JS_EVAL_TYPE_GLOBAL);
                JS_FreeCString(ctx->ctx, cs);
            } else {
                rv = JS_EXCEPTION;
            }
        } else {
            JSValue global = JS_GetGlobalObject(ctx->ctx);
            rv = JS_Call(ctx->ctx, t.fn, global, t.argc, t.args);
            JS_FreeValue(ctx->ctx, global);
        }
        if (JS_IsException(rv)) {
            handle_timer_exception(ctx, owner_req);
        } else {
            JS_FreeValue(ctx->ctx, rv);
        }
        JS_FreeValue(ctx->ctx, t.fn);
        if (t.args) {
            for (int i = 0; i < t.argc; i++) JS_FreeValue(ctx->ctx, t.args[i]);
            js_free(ctx->ctx, t.args);
        }
        ctx->timer_nesting_level = prev_nesting;
        (void)drain_qjs_jobs(ctx, owner_req);
        ctx->active_req = NULL;
        return 1;
    }

    /* Interval timer: keep slot marked in_callback while running, dup fn/args across realloc. */
    JamQjsTimerPayload *slot = &ctx->timer_payloads[found];
    slot->in_callback = 1u;
    slot->cancelled = 0u;
    uint32_t nesting = slot->nesting_level;
    uint8_t is_code_str = slot->is_code_str;
    JSValue fn = JS_DupValue(ctx->ctx, slot->fn);
    int argc = slot->argc;
    JSValue *args = NULL;
    if (argc > 0 && slot->args) {
        args = (JSValue *)js_malloc(ctx->ctx, (size_t)argc * sizeof(JSValue));
        if (args) {
            for (int i = 0; i < argc; i++) args[i] = JS_DupValue(ctx->ctx, slot->args[i]);
        } else {
            argc = 0;
        }
    }

    ctx->timer_nesting_level = nesting;
    JSValue rv = JS_UNDEFINED;
    if (is_code_str) {
        size_t clen = 0;
        const char *cs = JS_ToCStringLen(ctx->ctx, &clen, fn);
        if (cs) {
            rv = JS_Eval(ctx->ctx, cs, clen, "<interval>", JS_EVAL_TYPE_GLOBAL);
            JS_FreeCString(ctx->ctx, cs);
        } else {
            rv = JS_EXCEPTION;
        }
    } else {
        JSValue global = JS_GetGlobalObject(ctx->ctx);
        rv = JS_Call(ctx->ctx, fn, global, argc, args);
        JS_FreeValue(ctx->ctx, global);
    }
    if (JS_IsException(rv)) {
        handle_timer_exception(ctx, owner_req);
    } else {
        JS_FreeValue(ctx->ctx, rv);
    }
    JS_FreeValue(ctx->ctx, fn);
    if (args) {
        for (int i = 0; i < argc; i++) JS_FreeValue(ctx->ctx, args[i]);
        js_free(ctx->ctx, args);
    }
    ctx->timer_nesting_level = prev_nesting;

    /* Re-find slot (array may have reallocated during callback). */
    size_t rf = ctx->timer_payload_len;
    for (size_t i = 0; i < ctx->timer_payload_len; i++) {
        if (ctx->timer_payloads[i].active && ctx->timer_payloads[i].id == timer_id) {
            rf = i;
            break;
        }
    }
    if (rf < ctx->timer_payload_len) {
        JamQjsTimerPayload *s2 = &ctx->timer_payloads[rf];
        s2->in_callback = 0u;
        int stop = s2->cancelled || !ctx->outbox ||
                   (owner_req && (owner_req->is_timeout || owner_req->has_exception ||
                                  (owner_req->interrupt_flag && *owner_req->interrupt_flag != 0)));
        if (stop) {
            free_timer_slot(ctx, s2);
            maybe_shrink_timer_payloads(ctx);
        } else {
            if (s2->nesting_level < 100u) s2->nesting_level += 1u;
            uint32_t eff_delay = (s2->nesting_level > 5u && s2->delay_ms < 4u) ? 4u : s2->delay_ms;
            uint64_t now_ns = jam_sched_outbox_next_timer_clock_ns(ctx->outbox);
            uint64_t delta_ns = (uint64_t)eff_delay * 1000000ull;
            uint64_t wake_at_ns = (delta_ns > UINT64_MAX - 1ull - now_ns)
                ? (UINT64_MAX - 1ull)
                : (now_ns + delta_ns);
            JamSchedEvent ev;
            memset(&ev, 0, sizeof(ev));
            ev.kind = JAM_SCHED_EV_ARM_QJS_TIMER;
            ev.stream_id = s2->stream_id;
            ev.op_id = s2->id;
            ev.wake_at_ns = wake_at_ns;
            if (jam_sched_outbox_push(ctx->outbox, &ev) != 0) {
                free_timer_slot(ctx, s2);
                maybe_shrink_timer_payloads(ctx);
            }
        }
    }
    (void)drain_qjs_jobs(ctx, owner_req);
    ctx->active_req = NULL;
    return 1;
}

int32_t jam_qjs_finalize_fetch(JamQjsContext *ctx, uint32_t fetch_slot, uint32_t gen, JamRequestCtx *req) {
    if (!ctx || !ctx->ctx || !req || fetch_slot != 0u) {
        return 0;
    }
    JamPendingFetch *pf = &ctx->pending_fetch;
    if (!pf->in_use || !pf->settled || pf->generation != gen || pf->stream_id != req->stream_id) {
        return 0;
    }
    JSValue val = pf->result;
    int rejected = pf->rejected;
    memset(pf, 0, sizeof(*pf));
    ctx->active_req = req;
    (void)finalize_qjs_response(req, ctx->ctx, val, rejected);
    ctx->active_req = NULL;
    return 1;
}

void jam_qjs_cancel_stream(JamQjsContext *ctx, uint32_t stream_id) {
    if (!ctx || !ctx->ctx) {
        return;
    }
    for (size_t i = 0; i < ctx->timer_payload_len; i++) {
        if (ctx->timer_payloads[i].active && ctx->timer_payloads[i].stream_id == stream_id) {
            if (ctx->timer_payloads[i].in_callback) {
                ctx->timer_payloads[i].cancelled = 1u;
            } else {
                free_timer_slot(ctx, &ctx->timer_payloads[i]);
            }
        }
    }
    maybe_shrink_timer_payloads(ctx);
    if (ctx->pending_fetch.in_use && ctx->pending_fetch.stream_id == stream_id) {
        ctx->settled_fetch_ready = 0u;
        ctx->settled_fetch_gen = 0u;
        if (ctx->pending_fetch.settled) {
            JS_FreeValue(ctx->ctx, ctx->pending_fetch.result);
        }
        memset(&ctx->pending_fetch, 0, sizeof(ctx->pending_fetch));
    }
    if (ctx->res_stream.active && ctx->res_stream.stream_id == stream_id) {
        res_stream_reset(ctx);
    }
    if (stream_id != 0u) {
        jam_qjs_release_request_handles(ctx);
    }
}

static int qjs_eval_global(JamQjsContext *ctx, const uint8_t *code, size_t code_len, JSValue *out_val) {
    char *buf = (char *)malloc(code_len + 1u);
    if (!buf) return -2;
    memcpy(buf, code, code_len);
    buf[code_len] = '\0';
    JS_UpdateStackTop(ctx->rt);
    *out_val = JS_Eval(ctx->ctx, buf, code_len, "<jam>", JS_EVAL_TYPE_GLOBAL);
    free(buf);
    return 0;
}

int32_t jam_qjs_eval_f64(JamQjsContext *ctx, const uint8_t *code, size_t code_len, double *out_value) {
    if (!ctx || !ctx->ctx || !code || !out_value || code_len > 64u * 1024u * 1024u) return -1;
    JSValue val = JS_UNDEFINED;
    if (qjs_eval_global(ctx, code, code_len, &val) != 0) return -2;
    if (JS_IsException(val)) { JS_FreeValue(ctx->ctx, JS_GetException(ctx->ctx)); return -3; }
    double num = 0.0;
    int rc = JS_ToFloat64(ctx->ctx, &num, val);
    JS_FreeValue(ctx->ctx, val);
    if (rc != 0) { JS_FreeValue(ctx->ctx, JS_GetException(ctx->ctx)); return -4; }
    *out_value = num;
    return 0;
}

int32_t jam_qjs_eval_utf8(
    JamQjsContext *ctx, const uint8_t *code, size_t code_len,
    uint8_t *out_buf, size_t out_cap, size_t *out_len
) {
    if (!ctx || !ctx->ctx || !code || !out_buf || !out_len || code_len > 64u * 1024u * 1024u) return -1;
    JSValue val = JS_UNDEFINED;
    if (qjs_eval_global(ctx, code, code_len, &val) != 0) return -2;
    if (JS_IsException(val)) {
        JSValue exc = JS_GetException(ctx->ctx);
        size_t elen = 0;
        const char *estr = JS_ToCStringLen(ctx->ctx, &elen, exc);
        if (estr) {
            size_t take = elen < out_cap ? elen : out_cap;
            if (take > 0) memcpy(out_buf, estr, take);
            *out_len = take;
            JS_FreeCString(ctx->ctx, estr);
        } else {
            if (JS_HasException(ctx->ctx)) JS_FreeValue(ctx->ctx, JS_GetException(ctx->ctx));
            *out_len = 0;
        }
        JS_FreeValue(ctx->ctx, exc);
        return -3;
    }
    size_t len = 0;
    const char *str = JS_ToCStringLen(ctx->ctx, &len, val);
    JS_FreeValue(ctx->ctx, val);
    if (!str) { JS_FreeValue(ctx->ctx, JS_GetException(ctx->ctx)); return -4; }
    *out_len = len;
    if (len > out_cap) { JS_FreeCString(ctx->ctx, str); return -5; }
    memcpy(out_buf, str, len);
    JS_FreeCString(ctx->ctx, str);
    return 0;
}

uint64_t jam_qjs_memory_used(JamQjsRuntime *rt) {
    if (!rt || !rt->rt) {
        return 0;
    }
    JSMemoryUsage stats;
    memset(&stats, 0, sizeof(stats));
    JS_ComputeMemoryUsage(rt->rt, &stats);
    return (uint64_t)stats.memory_used_size;
}

/* Minimal stateless test-request wrappers so handle stress tests live in Blood. */
JamRequestCtx *jam_qjs_test_req_new(JamArena *arena, JamQjsContext *ctx) {
    static const JamFrameEntry kTestFrames[2] = {
        { 0, 12, 5, "parsePayload", "/worker.ts" },
        { 0, 24, 3, "fetch", "/worker.ts" },
    };
    if (!arena || !ctx) {
        return NULL;
    }
    JamRequestCtx *req = (JamRequestCtx *)calloc(1, sizeof(JamRequestCtx));
    if (!req) {
        return NULL;
    }
    req->arena = arena;
    req->api = jam_host_api_default();
    req->qjs_ctx = ctx;
    req->frames = kTestFrames;
    req->frame_count = 2;
    jam_qjs_set_active_req(ctx, req);
    req->api->shadow_push(req, 1);
    req->api->shadow_push(req, 0);
    return req;
}

void jam_qjs_test_req_free(JamRequestCtx *req) {
    if (!req) {
        return;
    }
    if (req->api) {
        req->api->shadow_pop(req);
        req->api->shadow_pop(req);
    }
    if (req->qjs_ctx) {
        jam_qjs_set_active_req(req->qjs_ctx, NULL);
    }
    free(req);
}

void jam_qjs_test_req_set_timeout(JamRequestCtx *req, int32_t v) { if (req) req->is_timeout = v; }

int32_t jam_qjs_test_req_val_to_str(
    JamRequestCtx *req,
    uint64_t val,
    uint8_t *out_buf,
    size_t out_cap,
    size_t *out_len
) {
    if (!req || !out_len) {
        return -1;
    }
    const uint8_t *sp = NULL;
    uint64_t slen = 0;
    jam_qjs_bridge_val_to_str(req, val, &sp, &slen);
    *out_len = (size_t)slen;
    if (slen > out_cap) {
        return -2;
    }
    if (slen > 0 && sp && out_buf) {
        memcpy(out_buf, sp, (size_t)slen);
    }
    return 0;
}

int32_t jam_qjs_test_req_exc_utf8(
    const JamRequestCtx *req,
    uint8_t *out_buf,
    size_t out_cap,
    size_t *out_len
) {
    if (!req || !out_len) {
        return -1;
    }
    if (!req->has_exception || !req->exc_msg_ptr) {
        *out_len = 0;
        return 1;
    }
    size_t len = (size_t)req->exc_msg_len;
    *out_len = len;
    if (len > out_cap) {
        return -2;
    }
    if (len > 0 && out_buf) {
        memcpy(out_buf, req->exc_msg_ptr, len);
    }
    return 0;
}

int32_t jam_qjs_set_global_bytes(
    JamQjsContext *ctx,
    const uint8_t *name, size_t name_len,
    const uint8_t *data, size_t data_len
) {
    if (!ctx || !ctx->ctx || !name || name_len == 0 || name_len >= 64u || (!data && data_len > 0)) return -1;
    char cname[64];
    memcpy(cname, name, name_len);
    cname[name_len] = '\0';
    JS_UpdateStackTop(ctx->rt);
    JSValue arr = JS_NewUint8ArrayCopy(ctx->ctx, data ? data : (const uint8_t *)"", data_len);
    if (JS_IsException(arr)) { JS_FreeValue(ctx->ctx, JS_GetException(ctx->ctx)); return -2; }
    JSValue global = JS_GetGlobalObject(ctx->ctx);
    int set_rc = JS_SetPropertyStr(ctx->ctx, global, cname, arr);
    JS_FreeValue(ctx->ctx, global);
    if (set_rc < 0) { JS_FreeValue(ctx->ctx, JS_GetException(ctx->ctx)); return -3; }
    return 0;
}