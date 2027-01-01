# Worker Global Scope, Global Events, Messaging & Server Web API Foundations — Multi-Agent Roadmap

> **COMPLETED MULTI-AGENT ROADMAP** — Archived at `plans/002-web-platform-foundations.md`.
> Executed across Stages 1–5 with all 11/11 tasks landed on `origin/main`. Historical coordination notes, task specifications, measurements, and wrap-up findings are preserved below.

**Created:** 2026-12-31 | **Completed:** 2026-12-31
**Goal:** Fill every remaining gap in Jam's Worker Global Scope (`WorkerGlobalScope`, `self`, `isSecureContext`, `origin`, minimal ECMA-429 `navigator.userAgent`), Global Events & Promise Rejection layer (`EventHandler` IDL attributes, `onerror`/`onunhandledrejection`/`onrejectionhandled`, `MessageEvent`, `CloseEvent`, `PromiseRejectionEvent`, listener/timer exception reporting), and Messaging & Transferables layer (`MessageChannel`, `MessagePort`, generic transferable registry in `structuredClone`, transferable `ReadableStream`/`WritableStream`/`TransformStream`), alongside the fundamental runtime, WebIDL, and User Timing / Performance Timeline primitives (`ops.queueTask`, QuickJS `HostPromiseRejectionTracker` & microtask-checkpoint bridge, WebIDL sequence/integer/implicit-`this` helpers, `PerformanceEntry`/`Mark`/`Measure`/`Observer`) required to expand Jam into `WebSocket`, `EventSource`, `Cache`, `Intl`, and `Temporal` cleanly on Jam's 3-tier architecture — removing WPT runner fake shims and locking monotonic WPT ratchets with zero `JAM_AOT_ABI_VERSION` bump.
**Non-Goals / Deferred:** Implementing `WebSocket`, `EventSource`, `Cache`/`CacheStorage`, `Intl`, `Temporal`, `WebAssembly`, or host-proxied TCP/TLS `connect()` themselves (this roadmap builds and verifies their shared runtime/WebIDL/event/messaging/timing dependencies with live consumers per `P9` — zero speculative/unwired host protocols or IPC opcodes); patching `packages/runtime/vendor/quickjs-ng/` (such as adding an immutable-prototype exotic object flag for `webidl/ecmascript-binding/global-immutable-prototype.any.js`); breaking `JAM_AOT_ABI_VERSION` / `JamHostApi` layout changes; `node:*` built-in modules (`AGENTS.md` §1 scope lock); browser-only DOM/device APIs (`document`, `FileReader`, `BroadcastChannel`, `URL.createObjectURL`, and browser `Navigator` properties like `language`/`languages`/`hardwareConcurrency`/`onLine`/`platform`); and legacy non-UTF `TextDecoder` CJK/single-byte encodings.

---

## Multi-Agent Coordination Protocol (Read First)

### 1. Writable Living Document (Single Canonical Copy)
- There is **one** source of truth for task claims, status, notes, and findings: **`plans/002-web-platform-foundations.md`**.
- Always read and update **this exact path** — never edit a copy inside a sibling worktree.
- If a subagent is sandboxed to its own worktree, the **orchestrator** updates this file on its behalf immediately on dispatch and on landing.
- Re-read the relevant lines immediately before editing a checkbox or appending a note/finding so sibling updates are not clobbered.
- **Writable by agents:** Treat this document as a shared workspace, not a read-only spec. Actively write handoff notes, gotchas, review feedback, and plan adjustments into **Agent Notes, Feedback & Plan Evolution** so peer and downstream agents benefit.
- **Evolve the plan as needed:** Tasks, `Touch scope:`, and deliverables are a concrete starting plan, not a prescriptive contract. When live code reveals a cleaner design, missing prerequisite, or obsolete task, update the roadmap in place (split, merge, add, reorder, or mark superseded tasks) and log a short note explaining why under **Agent Notes, Feedback & Plan Evolution**.

### 2. Checkbox & Claim Syntax
- `[ ]` **Open** — Eligible to claim *only* when every task in `Depends on:` is `[x]`.
- `[~]` **Claimed / In Progress** — Flip `[ ]` → `[~]` and append metadata *before* editing code:
  ```text
  - [~] **1.2 <Task title>** (@agent-id, branch: web-foundations-1.2-<slug>, worktree: ../jam-web-foundations-1.2-<slug>, claimed: YYYY-MM-DDTHH:MMZ)
  ```
- `[x]` **Landed on `origin/main`** — Flip `[~]` → `[x]` *only after* rebase, scoped wave verification, proportional adversarial audit, push to `origin/main`, primary-checkout fast-forward, and worktree cleanup:
  ```text
  - [x] **1.2 <Task title>** (landed: <short-sha>)
  ```
- `[!]` **Blocked** — Flip `[~]` → `[!]` and append a one-line blocker reason + owner so the orchestrator can unblock or re-route.

### 3. Worktree Isolation & Wave-Batch Landing
Follow `.agents/skills/parallel-swarm/SKILL.md` and `.agents/skills/land-changes/SKILL.md`:

```sh
# 1. Create and bootstrap an isolated sibling worktree per task
git fetch origin --prune
git worktree add --no-track -b web-foundations-<id>-<slug> ../jam-web-foundations-<id>-<slug> origin/main
cd ../jam-web-foundations-<id>-<slug>
python3 scripts/worktree_setup.py --no-pnpm

# 2. Inner-loop checks inside the task worktree (fast, scoped)
make gen-builtins && make check-builtins
make test-pkg PKG="<changed-pkg>"
# (Plus area-specific checks only when those areas change: make check-c, make test-pkg-san PKG="jam_runtime", or filtered make wpt WPT_ARGS="--filter <area>")

# 3. Wave integration (batch 2–3 cohesive same-wave commits onto one wave branch):
#    - Rebase non-interactively: GIT_EDITOR=true git rebase --continue
#    - Regenerate packages/web/src/web_builtins_gen.blood ONCE via `make gen-builtins`
#    - Bump ratchets ONCE on the wave integration branch (keep the stricter value)
#    - Run ONE scoped wave verification (affected make test-pkg, make check-c if C changed,
#      make check-builtins, affected make wpt, monotonic ratchet check, plus make test-pkg-san
#      only if C/FFI changed) and ONE combined 2-auditor adversarial review
#      (Angle A: systems/memory/CoW/refcounts/size; Angle B: WebIDL/HTML spec/primordials/hygiene)
#    - Push directly to main (never force-push):
git push origin HEAD:main

# 4. Fast-forward the primary checkout & clean up finished worktrees/branches
git -C /Users/michael/Projects/jam fetch origin --prune
git -C /Users/michael/Projects/jam pull --ff-only origin main
git -C /Users/michael/Projects/jam worktree remove ../jam-web-foundations-<id>-<slug>
git -C /Users/michael/Projects/jam branch -D web-foundations-<id>-<slug>
```

- **Cross-stage pipelining:** Start greenfield next-stage files (`global_scope.ts`, `messaging.ts`, `performance.ts`) once their prerequisite symbols are merged (or stubbed locally and rebased) while the prior wave runs wave verification / adversarial audit.
- **Context hygiene:** Run `/compact` at stage boundaries after updating this board.
- **Terse worker replies (`<= 15` lines):** Return only `status`, `commit SHA`, `diff stat`, `checks & bin/jam size`, and `blockers`.
- While active, `plans/002-web-platform-foundations.md` stayed untracked so `git -C /Users/michael/Projects/jam pull --ff-only origin main` left it intact across parallel waves; upon Stage 5 completion it was archived and committed into `plans/`. Never run `git checkout --` or `git reset` in a shared primary checkout with concurrent sessions, and never touch unrelated untracked roadmaps or dirty files.

---

## Shared-File Conflict Map & Hotspots

| File / Area | Tasks | Serialization / Ownership Rule |
| :--- | :--- | :--- |
| `packages/runtime/c/qjs_adapter.{h,c}`, `packages/runtime/c/web_ops.{h,c}` | `1.1` | Single owner in Stage 1 (`1.1`); zero JS-API logic or `JSClassDef`/raw `malloc` in `web_ops.c`; verify with `make check-c` + `make test-pkg-san PKG="jam_runtime"` |
| `packages/runtime/src/ipc/worker_scheduler.blood`, `packages/runtime/src/ipc/worker_scheduler_tests.blood` | `1.1` | Single owner (`1.1`); update `WorkerSchedulerSm` `pkg/verify` spec in same task |
| `packages/web/builtins/manifest.json` | `2.2`, `3.1`, `3.2` | `2.2` adds `"web/global_scope"` after `"web/events"`; in Wave 3 integration, cleanly merge `"web/performance"` (after `"web/timers"`) from `3.2` and `"web/messaging"` (after `"web/clone"`, before `"web/streams"`) from `3.1` |
| `packages/web/src/web_builtins_gen.blood` | `1.2`, `1.3`, `2.1`, `2.2`, `3.1`, `3.2`, `4.1` | Generated file — each task runs `make gen-builtins` locally for testing; wave integration always resolves by running `make gen-builtins && make check-builtins` ONCE after rebasing `packages/web/builtins/web/*.ts` |
| `packages/web/builtins/web/timers.ts` | `2.2`, `3.2` | Strictly serialized (`2.2` lands in Stage 2 before `3.2` begins in Stage 3) |
| `packages/runtime/src/web/web_native_tests.blood` | `1.3`, `4.2` | Strictly serialized (`1.3` lands in Stage 1 before `4.2` begins in Stage 4) |
| `tools/wpt/src/runner.blood`, `tools/wpt/manifest.json`, `scripts/setup_wpt.py` | `4.3` | Single owner in Sequential Gate 4B (`4.3`) |
| `tools/wpt/ratchet.json` | `5.1` | Bump floors ONCE on the Stage 5 closing wave (never weaken) |

`Touch scope:` is the initial ownership boundary to prevent silent merge conflicts. If implementation needs a different split or file, coordinate with any active owner (or mark `[!]`), update `Touch scope:` / the conflict map in place, and log the adjustment under **Agent Notes, Feedback & Plan Evolution**.

---

## Jam Guardrails

- **3-tier layer separation & C-growth vigilance (`AGENTS.md`, `P1`):** Put all JS-facing Web API classes, prototypes, WebIDL coercion, EventHandler attributes, `MessageChannel`/`MessagePort`, `Performance*`, and `PromiseRejectionEvent` in precompiled TS (`packages/web/builtins/web/*.ts` → `make gen-builtins`) using captured primordials (`ops._`) and zero mutable global caches (`P4`). Restrict C edits (`1.1` only) to minimal QuickJS engine hooks in `packages/runtime/c/qjs_adapter.c` and flat op entries in `packages/runtime/c/web_ops.c` (zero `JSClassDef`/`JS_NewClass`/`JS_NewClassID`/`JS_SetOpaque`, zero `JS_Eval` outside `qjs_adapter.c`, zero `malloc`/`calloc`/`realloc` in `web_ops.{c,h}`).
- **CoW prefork & warm-worker lifecycle (`P4`, `P5`):** Pre-warmed zygote globals (`jam_zygote_prewarm_qjs` + `JS_ImmortalizePrefork`) must remain free of mutable global caches and pass `JS_FreeRuntime` leak assertions. Across sequential warm HTTP requests in one worker, **module-level global listeners** (e.g., top-level `addEventListener("unhandledrejection", ...)`) persist as expected, while **request-scoped async work** (queued `ops.queueTask` macrotasks, timers, buffered unhandled rejections, active fetches) is deterministically cancelled/flushed on `jam_qjs_cancel_stream` so request 1 never leaks callbacks, promises, or tasks into request 2.
- **Monotonic ratchets (`P12`):** Never lower `tools/wpt/ratchet.json` or `tools/aot_conformance/ratchet.json` floors, never add `xfail`/`skip` for regressions, and never suppress compiler/analyzer/sanitizer warnings.
- **Binary-size vigilance:** Check `make package && make check-size` on the Stage 5 closing gate (and inspect `packages/web/src/web_builtins_gen.blood` bytecode growth across waves — treat `>= 95%` of `scripts/binary_size_budgets.json` or `> +150 KB` wave growth as an early warning).
- **Deterministic tests, `blood test -k` & Linux-vs-macOS parity (`P8`, `P12`):** No sleeps or tight wall-clock latency assertions in unit/e2e tests; update `pkg/verify` specs for scheduler lifecycle changes (`1.1`). Note `blood test -k <substr>` filters **test titles** (not filenames) — name tests with the module prefix and confirm `executed > 0`. Guard against Linux-only CI asymmetries: pair every `JS_DupValue`/`JS_FreeValue` on all exit/error/cancel paths (LeakSanitizer + QuickJS leak assertions), free every host/egress test struct on all paths, and never call `worker_rt_open` or seccomp-installing entrypoints in-process (use `zygote_start()`).
- **Pre-push gate:** Run scoped checks covering the changed files per `AGENTS.md §2` after the final rebase; CI runs the full cross-platform matrix, sanitizers, E2E apps, and packaging in parallel on `origin/main`.

---

## Stage 1 — Runtime Event-Loop & WebIDL/Transferable Foundations
*Zero `JAM_AOT_ABI_VERSION` bump. Adds minimal QuickJS/scheduler primitives (unclamped internal macrotasks + `HostPromiseRejectionTracker` & microtask-checkpoint hooks) alongside shared WebIDL conversions, global implicit-`this` binding helpers, and an extensible transferable registry in `structuredClone`.*

**Parallel Group 1A** *(disjoint source files — safe to run concurrently in sibling worktrees; regenerate `packages/web/src/web_builtins_gen.blood` once on Wave 1 integration)*:

- [x] **1.1 Add unclamped internal macrotask op (`ops.queueTask`), QuickJS promise-rejection & microtask-checkpoint hooks, and `WorkerSchedulerSm` verification** (landed: 49735ec, a6baf1e)
  - **Depends on:** None
  - **Touch scope:** `packages/runtime/c/qjs_adapter.h`, `packages/runtime/c/qjs_adapter.c`, `packages/runtime/c/web_ops.h`, `packages/runtime/c/web_ops.c`, `packages/runtime/src/ipc/worker_scheduler.blood`, `packages/runtime/src/ipc/worker_scheduler_tests.blood`, `packages/runtime/src/qjs_tests.blood`
  - **Deliverables:**
    - **C layer justification (`P1`):** `JS_SetHostPromiseRejectionTracker`, QuickJS `JSValue` lifetime tracking across microtask checkpoints, and scheduler outbox task payload storage live in the QuickJS engine adapter (`qjs_adapter.c`) and flat op-bridge (`web_ops.c`); zero JS-API logic or custom QuickJS classes in C.
    - **Unclamped internal macrotask (`jam_qjs_queue_task` / `ops.queueTask(fn)`):** Extend `JamQjsTimerPayload` with `uint8_t is_task` (or dedicated internal-task bit) so `ops.queueTask(fn)` schedules a zero-delay FIFO macrotask via `JAM_SCHED_EV_ARM_QJS_TIMER` (`delay_ms = 0`, never increments `timer_nesting_level`, never applies HTML's 4 ms clamp after nesting depth 5, returns `undefined` and is unreachable by `jam_qjs_clear_timer` so user `clearTimeout()` cannot cancel internal tasks, and is deterministically freed on `jam_qjs_cancel_stream` and `jam_qjs_context_free`). Bounded by `JAM_QJS_MAX_TIMERS` to prevent DoS.
    - **QuickJS `HostPromiseRejectionTracker` & microtask-checkpoint hooks:**
      - Register `JS_SetHostPromiseRejectionTracker(rt->rt, qjs_promise_rejection_tracker, wrap)` in `qjs_context_new_impl()` (cleared in `jam_qjs_context_free()`). Buffer `{ JSValue promise; JSValue reason; uint8_t is_handled; uint32_t stream_id; }` in a bounded per-context queue (`JAM_QJS_MAX_REJECTION_EVENTS`, e.g. `256` entries, exact `JS_DupValue`/`JS_FreeValue` pairing, cleared on `jam_qjs_cancel_stream` and `jam_qjs_context_free`).
      - Add flat `ops` registration hooks in `web_ops.c` (matching existing `ops.setFetchDeliver` / `ops.setInboundDispatch` pattern — never exposed on `globalThis`, freed in `jam_qjs_context_free` and immortalization-safe under `jam_qjs_immortalize_prefork`):
        - `ops.setPromiseRejectionHook(fn)` — called from `drain_qjs_jobs()` at the microtask checkpoint (right after `JS_ExecutePendingJob` returns `0`, with re-entrancy guard, looping to re-drain any newly queued microtasks) with `(promise, reason, is_handled)` for buffered events and a checkpoint-end signal `(null, null, -1)`.
        - `ops.setMicrotaskCheckpointHook(fn)` — zero-arg callback invoked at the microtask checkpoint (live consumer: `PerformanceObserver` in `3.2` and promise rejection flush in `2.1`).
        - `ops.setErrorReportHook(fn)` — invoked on uncaught JS exceptions in `run_timer_cb` (when not aborted by timeout/OOM) so timer/macrotask exceptions dispatch global `ErrorEvent("error")` via `reportException` before fallback logging.
      - Update `jam_qjs_has_pending_jobs()` to also return `1` when buffered rejection events or a dirty microtask checkpoint remain, ensuring both `worker_loop.blood` and `tools/wpt/src/runner.blood` always flush checkpoints.
    - **Formal verification (`P8`):** Update `WorkerSchedulerSm` and `worker_scheduler_tests.blood` (`pkg/verify`) to model internal immediate macrotasks alongside timers + microtasks + `CancelStream1`, proving liveness (queued tasks execute without starving timers) and deterministic zero-leak stream teardown.
    - **Unit & sanitizer tests:** Add tests in `packages/runtime/src/qjs_tests.blood` verifying: (a) `ops.queueTask` runs strictly after `queueMicrotask`, never clamps after 10+ nested hops, ignores `clearTimeout`, and cancels cleanly on `jam_qjs_cancel_stream`; (b) buffered unhandled/late-handled rejections fire at checkpoint with zero QuickJS refcount or ASan/LeakSanitizer leaks, including post-`jam_qjs_immortalize_prefork`.
  - **Verify:** `make check-c && make test-pkg PKG="jam_runtime" TEST_ARGS="-k 'qjs|sched'" && make test-pkg-san PKG="jam_runtime" TEST_ARGS="-k 'qjs|sched'"`

- [x] **1.2 Add shared WebIDL conversion primitives, global implicit-`this` helpers, and transferable registry slot in `webidl.ts`** (landed: 5e17649, a6baf1e)
  - **Depends on:** None
  - **Touch scope:** `packages/web/builtins/web/webidl.ts` *(plus generated `packages/web/src/web_builtins_gen.blood`)*
  - **Deliverables:**
    - Add reusable primordial-safe WebIDL conversion helpers on private `ops._` (`W`):
      - `W.toWebIDLSequence(v, fnName)` — spec-compliant ECMAScript iterable → array conversion using captured `Symbol.iterator` / `Reflect` primitives (handles `RegExp` with custom `[Symbol.iterator]` for `webidl/ecmascript-binding/no-regexp-special-casing.any.js`, rejects non-iterables with `TypeError`).
      - `W.toWebIDLBoolean(v)`, `W.toWebIDLLong(v)`, `W.toWebIDLUnsignedLong(v)`, `W.toWebIDLUnsignedShort(v, opts?)` (supporting `clamp` / `enforceRange` semantics for `CloseEvent.code`, `ErrorEvent.lineno`/`colno`, timers, and future `WebSocket.close`), and `W.toWebIDLByteString(v, fnName)` (rejects code units > `0xFF` with `TypeError`).
    - Add WebIDL `[Global]` binding helpers on `W`:
      - `W.checkGlobalThis(receiver, memberName)` — maps `undefined` / `null` → `globalThis`, accepts `receiver === globalThis`, and throws `TypeError("Illegal invocation")` on incompatible receivers (including `Object.create(globalThis)`, `new Proxy(globalThis, {})`, plain objects).
      - `W.defineGlobalGetter(name, getter)`, `W.defineGlobalAccessor(name, getter, setter)`, `W.defineGlobalMethod(name, fn, length)`, and `W.defineReplaceableGlobal(name, getter)` (configurable getter + `[Replaceable]` setter defining an own data property on `globalThis` when invoked on valid global receiver, throwing `TypeError` on incompatible receivers).
    - Add transferable handler registry on `W` (mirroring existing `W.cloneHandlers` / `W.registerCloneHandler` in `webidl.ts`): `W.transferHandlers` array and `W.registerTransferHandler(handler)` so any builtin module (`messaging.ts`, `streams.ts`, etc.) can register transferables independent of `manifest.json` load order.
    - Keep `webidl.ts` 100% primordial-tamper-resistant and CoW-clean (`P4`).
  - **Verify:** `make gen-builtins && make check-builtins && make test-pkg PKG="jam_web" && make wpt WPT_ARGS="--filter webidl"`

- [x] **1.3 Add extensible transferable-object engine and atomic `W.structuredSerializeWithTransfer` in `clone.ts`** (landed: d458dbd, a6baf1e)
  - **Depends on:** None *(uses `W.transferHandlers` from `1.2` if present, defaulting gracefully to an internal array if running standalone before Wave 1 rebase — unify onto `W.transferHandlers` during Wave 1 integration)*
  - **Touch scope:** `packages/web/builtins/web/clone.ts`, `packages/runtime/src/web/web_native_tests.blood` *(plus generated `packages/web/src/web_builtins_gen.blood`)*
  - **Deliverables:**
    - Generalize `structuredClone` transfer handling in `packages/web/builtins/web/clone.ts` beyond hardcoded `ArrayBuffer` checks to iterate registered `W.transferHandlers` (`{ test(v), isDetached(v), checkConflict?(v, transferSet), transfer(v) }`).
    - Enforce strict **two-phase HTML `StructuredSerializeWithTransfer` atomicity**:
      1. Validate every item in `transferList` (object check, transferable check, duplicate check, detached/locked check, cross-entry conflict check such as `[transformStream, transformStream.readable]`).
      2. Serialize/clone the entire `value` graph into placeholders **before** executing any `transfer()` step, guaranteeing a `DataCloneError` never detaches or mutates any `ArrayBuffer`, `MessagePort`, or stream.
      3. Execute all `transfer()` operations and resolve placeholders inside objects, arrays, `Map`s, `Set`s, `Error.cause` / `AggregateError.errors`, and `TypedArray`/`DataView` views.
    - Export `W.structuredSerializeWithTransfer(value, transferList)` and `W.structuredDeserializeWithTransfer(record)` on private `ops._` (reused by `MessagePort.prototype.postMessage` in `3.1`, returning transferred objects list for `MessageEvent.ports` extraction).
    - Add native tests in `packages/runtime/src/web/web_native_tests.blood` verifying two-phase atomicity on failure, duplicate transfer rejection, `DataCloneError` ordering, and zero handle leaks.
  - **Verify:** `make gen-builtins && make check-builtins && make test-pkg PKG="jam_runtime" TEST_ARGS="-k 'clone|web_ops|tamper'"`

---

## Stage 2 — Global Events Core & Worker Global Scope Basics
*Depends on Stage 1 (`1.1`, `1.2`, `1.3`). Wires spec-compliant `EventHandler` attributes, `MessageEvent`, `CloseEvent`, `PromiseRejectionEvent`, unhandled/late-handled promise rejection events, and real Worker Global Scope properties (`WorkerGlobalScope`, `self`, `isSecureContext`, `origin`, `navigator`) directly into the worker runtime.*

**Parallel Group 2A** *(disjoint source files — safe to run concurrently in sibling worktrees; regenerate `packages/web/src/web_builtins_gen.blood` once on Wave 2 integration)*:

- [x] **2.1 Implement `W.defineEventHandler`, listener exception reporting, `MessageEvent`, `CloseEvent`, `PromiseRejectionEvent`, and global rejection/error handlers** (landed: d6fa580, 0c2f53e)
  - **Depends on:** `1.1`, `1.2`
  - **Touch scope:** `packages/web/builtins/web/events.ts` *(plus generated `packages/web/src/web_builtins_gen.blood`)*
  - **Deliverables:**
    - Implement shared **`W.defineEventHandler(targetObjOrProto, eventType, opts?)`** per HTML §8.1.7.2:
      - Getter returns the registered handler function or `null`; setter coerces non-functions to `null`, preserves listener ordering slot in `EventTarget` when reassigned to a new function, and removes the backing listener only when set to `null`.
      - Supports `isGlobal: true` (enforces `W.checkGlobalThis` on getter/setter so `Object.create(globalThis).onerror` throws `TypeError` and `.call(null)` / `.call(undefined)` binds to `globalThis`), and `isOnError: true` (HTML `OnErrorEventHandler` invoking `(ev.message, ev.filename, ev.lineno, ev.colno, ev.error)` on `ErrorEvent` and calling `ev.preventDefault()` if return value is `true`).
      - Refactor `AbortSignal.prototype.onabort` to use `W.defineEventHandler`.
    - Fix uncaught listener exception handling in `dispatchEventInternal`: report listener errors via `reportException(err)` guarded by a re-entrancy flag (`_inReportException`) so throwing inside an `error` listener cannot recurse infinitely (HTML §8.1.7.3.1), while continuing to invoke subsequent listeners. Register `reportException` with `ops.setErrorReportHook` (from `1.1`) so uncaught timer/macrotask exceptions also dispatch global `error` events.
    - Implement **`MessageEvent`** (`extends Event`): `data` (default `null`), `origin` (default `""`), `lastEventId` (default `""`), `source` (default `null`), `ports` (frozen `Array` coerced via `W.toWebIDLSequence` and validated against `W.isMessagePort` hook registered by `3.1`), plus `initMessageEvent()`. Export `W.MessageEvent` and `W.createTrustedMessageEvent` on `ops._`.
    - Implement **`CloseEvent`** (`extends Event`): `wasClean` (`boolean`, default `false`), `code` (`unsigned short` via `W.toWebIDLUnsignedShort`, default `0`), `reason` (`USVString`, default `""`). Export `W.CloseEvent` on `ops._`.
    - Implement **`PromiseRejectionEvent`** (`extends Event`): requires dictionary with `promise` (`Promise` brand check) and optional `reason`; exposes `promise` and `reason` getters. Mark `MessageEvent`, `CloseEvent`, and `PromiseRejectionEvent` non-serializable in `W.registerNonSerializable`.
    - Wire **`unhandledrejection` & `rejectionhandled`** lifecycle via `ops.setPromiseRejectionHook` and `ops.queueTask`:
      - Track current-turn unhandled rejections in a per-checkpoint list (and previously-notified rejections in a `WeakSet` so settled Promises are GC-collected and never leak across warm requests).
      - At microtask checkpoint, dispatch trusted cancelable `PromiseRejectionEvent("unhandledrejection", { promise, reason, cancelable: true })` on `globalThis`; if not prevented (`!ev.defaultPrevented`), emit a concise diagnostic via `ops.pushLog`.
      - On `is_handled === true` for a previously-notified Promise, queue an unclamped macrotask via `ops.queueTask` to dispatch trusted `PromiseRejectionEvent("rejectionhandled", { promise, reason })` on `globalThis`.
    - Install own global event handlers on `globalThis` via `W.defineEventHandler`: `onerror` (`isGlobal: true, isOnError: true`), `onunhandledrejection` (`isGlobal: true`), `onrejectionhandled` (`isGlobal: true`). Enforce `W.checkGlobalThis` on `reportError` and incompatible-receiver `EventTarget.prototype.{addEventListener,removeEventListener,dispatchEvent}` calls when receiver is not a branded `EventTarget`.
  - **Verify:** `make gen-builtins && make check-builtins && make wpt WPT_ARGS="--filter 'events|abort|microtask'"`

- [x] **2.2 Implement Worker Global Scope (`WorkerGlobalScope`, `self`, `isSecureContext`, `origin`, minimal `navigator.userAgent`) and global implicit-`this` retrofit** (landed: 1e9ec64, d918734)
  - **Depends on:** `1.1`, `1.2`
  - **Touch scope:** `packages/web/builtins/web/global_scope.ts` *(new)*, `packages/web/builtins/manifest.json`, `packages/web/builtins/web/encoding.ts`, `packages/web/builtins/web/timers.ts`, `packages/web/builtins/web/crypto.ts` *(plus generated `packages/web/src/web_builtins_gen.blood`)*
  - **Deliverables:**
    - Create `packages/web/builtins/web/global_scope.ts` and register `"web/global_scope"` in `packages/web/builtins/manifest.json` immediately after `"web/events"`.
    - Define `WorkerGlobalScope` (illegal constructor, extends `EventTarget`) and `DedicatedWorkerGlobalScope` (illegal constructor, extends `WorkerGlobalScope`), wiring `Object.setPrototypeOf(globalThis, DedicatedWorkerGlobalScope.prototype)` so `globalThis instanceof EventTarget`, `globalThis instanceof WorkerGlobalScope`, and `globalThis instanceof DedicatedWorkerGlobalScope` hold in real workers without WPT runner shims (note: verify `EventTarget` WeakMap state on `globalThis` remains intact).
    - Expose standard Worker Global Scope own properties on `globalThis` using `W.defineGlobalGetter` / `W.defineReplaceableGlobal` (WebIDL implicit-`this` compliant):
      - `globalThis.self` → returns `globalThis`
      - `globalThis.isSecureContext` → returns `true`
      - `globalThis.origin` → `[Replaceable]`, returns `"null"` (opaque origin by default; allows replaceable override per HTML/WebIDL)
      - Minimal `Navigator` (illegal constructor) and `globalThis.navigator` singleton exposing **only** `navigator.userAgent` → `"Jam"` (matching WinterTC ECMA-429 and Cloudflare Workers' minimal `navigator`; intentionally omits browser/device properties like `language`, `languages`, `hardwareConcurrency`, `onLine`, and `platform`). Mark `navigator` non-serializable via `W.registerNonSerializable`.
    - Retrofit existing global methods/getters in `encoding.ts` (`atob`, `btoa`), `timers.ts` (`setTimeout`, `clearTimeout`, `setInterval`, `clearInterval`, `queueMicrotask`, `performance`), and `crypto.ts` (`crypto`) to validate receiver via `W.checkGlobalThis` (preserving `crypto` / `performance` tamper-resistance and existing WPT `atob`/`timers`/`hr-time`/`webcrypto` suites).
    - Verify `JS_ImmortalizePrefork` CoW safety (zero mutable global caches, clean `jam_zygote_prewarm_qjs`).
  - **Verify:** `make gen-builtins && make check-builtins && make wpt WPT_ARGS="--filter 'atob|timers|hr-time|webidl|webcrypto/getRandomValues'"`

---

## Stage 3 — Messaging Layer & User Timing / Performance Timeline
*Depends on Stages 1 & 2 (`1.1`, `1.2`, `1.3`, `2.1`, `2.2`). Builds spec-compliant `MessageChannel`/`MessagePort` (live consumer of `ops.queueTask`, `W.registerTransferHandler`, `W.structuredSerializeWithTransfer`, `MessageEvent`, and `W.defineEventHandler`) in parallel with User Timing Level 3 & Performance Timeline (live consumer of `ops.setMicrotaskCheckpointHook`, `W.toWebIDLSequence`, and `Performance`).*

**Parallel Group 3A** *(disjoint new files; coordinate the two one-line entries in `packages/web/builtins/manifest.json` and regenerate `web_builtins_gen.blood` once on Wave 3 integration)*:

- [x] **3.1 Implement spec-compliant `MessageChannel` and `MessagePort` with unclamped macrotask delivery and full transferability** (landed: a4e08ff)
  - **Depends on:** `1.1`, `1.2`, `1.3`, `2.1`, `2.2`
  - **Touch scope:** `packages/web/builtins/web/messaging.ts` *(new)*, `packages/web/builtins/manifest.json` *(add `"web/messaging"` after `"web/clone"`, before `"web/streams"`)* *(plus generated `packages/web/src/web_builtins_gen.blood`)*
  - **Deliverables:**
    - Create `packages/web/builtins/web/messaging.ts` implementing HTML §9.3 **`MessagePort`** (`extends EventTarget`, illegal constructor) and **`MessageChannel`** (`new MessageChannel()` creating entangled `port1` and `port2` readonly getters).
    - Maintain port state in a primordial `WeakMap`: `entangled` peer, `enabled` (initially `false`), `closed` / `neutered`, FIFO `queue`, `pumpScheduled`, and `onmessage`/`onmessageerror` handlers via `W.defineEventHandler`.
    - Implement exact HTML §9.3 port lifecycle invariants:
      - `port.start()` sets `enabled = true` and schedules draining any buffered messages via `ops.queueTask` (unclamped FIFO macrotask — runs strictly after current microtasks, never hits 4 ms timer clamp).
      - Assigning `port.onmessage` implicitly enables (`start()`) the port per HTML §9.3.3; `addEventListener("message", ...)` does **not** implicitly start the port.
      - `port.close()` disentangles both sides cleanly and drops queued/future deliveries without throwing.
      - `port.postMessage(message, transfer)` and `port.postMessage(message, { transfer })`: parses transfer list via `W.toWebIDLSequence`, rejects transferring `this` port or its currently entangled peer with `DataCloneError`, calls `W.structuredSerializeWithTransfer(message, transferList)` atomically, creates a trusted `MessageEvent("message", { data, ports: frozenTransferredPorts })`, and enqueues delivery on the peer port (or dispatches `MessageEvent("messageerror")` if deserialization fails).
    - Wire hooks onto `ops._`:
      - Register `W.isMessagePort(v)` (consumed by `MessageEvent` constructor in `events.ts` to validate `init.ports` entries).
      - Register `MessagePort` with `W.registerTransferHandler` in `clone.ts`: transferring a `MessagePort` (via `structuredClone` or `postMessage`) rejects neutered/duplicate ports with `DataCloneError`, creates a fresh `MessagePort` entangled with the original peer, migrates any undelivered queued messages to the new port, and marks the source port neutered/disentangled.
      - Export `W.MessageChannel` and `W.MessagePort` on `ops._` for `streams.ts` (`4.1`).
  - **Verify:** `make gen-builtins && make check-builtins && make test-pkg PKG="jam_web jam_runtime" TEST_ARGS="-k 'web_ops|tamper'"`

- [x] **3.2 Implement User Timing Level 3 & Performance Timeline (`PerformanceEntry`, `PerformanceMark`, `PerformanceMeasure`, `PerformanceObserver`, `PerformanceObserverEntryList`)** (landed: d88fb98)
  - **Depends on:** `1.1`, `1.2`, `2.1`, `2.2`
  - **Touch scope:** `packages/web/builtins/web/performance.ts` *(new)*, `packages/web/builtins/web/timers.ts`, `packages/web/builtins/manifest.json` *(add `"web/performance"` right after `"web/timers"`)* *(plus generated `packages/web/src/web_builtins_gen.blood`)*
  - **Deliverables:**
    - Create `packages/web/builtins/web/performance.ts` (consuming `W.Performance`, `W.perfNow` / `W.perfState` exported cleanly from `timers.ts`) implementing W3C Performance Timeline Level 2 and User Timing Level 3:
      - **`PerformanceEntry`** (illegal constructor): `name`, `entryType`, `startTime`, `duration`, `toJSON()`.
      - **`PerformanceMark`** (`extends PerformanceEntry`, constructible `new PerformanceMark(markName, markOptions?)`): `detail` (cloned via `W.structuredClone`, default `null`), `startTime` (default `performance.now()`), `duration` (`0`), `entryType` (`"mark"`), rejecting negative `startTime` with `TypeError`.
      - **`PerformanceMeasure`** (`extends PerformanceEntry`, illegal constructor): `detail`, `startTime`, `duration`, `entryType` (`"measure"`).
      - **`PerformanceObserverEntryList`** (illegal constructor): `getEntries()`, `getEntriesByType(type)`, `getEntriesByName(name, type?)`.
      - **`PerformanceObserver`** (`new PerformanceObserver(callback)`): `observe(options)` (validating `entryTypes` via `W.toWebIDLSequence` vs `type` + `buffered`, rejecting mixing `entryTypes` with `type`/`buffered`), `disconnect()`, `takeRecords()`, static `PerformanceObserver.supportedEntryTypes` (frozen `["mark", "measure"]`), delivering queued notifications via `ops.queueTask` / microtask checkpoint (respecting HTML/W3C Performance Timeline queuing semantics and reporting callback exceptions via `W.reportException`).
    - Extend `Performance.prototype` in `performance.ts` with `mark(markName, markOptions?)`, `clearMarks(markName?)`, `measure(measureName, startOrMeasureOptions?, endMark?)`, `clearMeasures(measureName?)`, `getEntries()`, `getEntriesByType(type)`, and `getEntriesByName(name, type?)`.
    - **Warm-worker memory hygiene (`P4`):** Cap the per-context performance entry buffer (e.g., FIFO ring cap of `4096` entries per type, configurable constant, zero unbounded growth across long-lived warm workers) and respect Jam's 100 µs coarsened monotonic clock (`P2`) via `performance.now()`. Mark all `Performance*` interfaces non-serializable in `clone.ts`.
  - **Verify:** `make gen-builtins && make check-builtins && make wpt WPT_ARGS="--filter hr-time"`

---

## Stage 4 — Stream Transferability, Real-Worker Isolation & WPT Harness Cutover
*Completes the transferable ecosystem (`ReadableStream`/`WritableStream`/`TransformStream`), validates real forked warm-worker lifecycle & CoW isolation under ASan/UBSan, strips fake shims from the WPT harness, and onboards upstream WPT suites for every new layer.*

**Parallel Group 4A** *(disjoint files — safe to run concurrently after Stage 3 lands)*:

- [x] **4.1 Implement transferable `ReadableStream`, `WritableStream`, and `TransformStream` via `MessageChannel` & `clone.ts` transfer registry** (landed: f7bcd9b, cfd4e07)
  - **Depends on:** `1.3`, `3.1`
  - **Touch scope:** `packages/web/builtins/web/streams.ts` *(plus generated `packages/web/src/web_builtins_gen.blood`)*
  - **Deliverables:**
    - Register `ReadableStream`, `WritableStream`, and `TransformStream` with `W.registerTransferHandler` in `packages/web/builtins/web/streams.ts` per WHATWG Streams §4.5 / §5.5 / §6.4:
      - `isDetached(s)`: returns true if stream is locked (`rs.locked` / `ws.locked`, or either side of `TransformStream` is locked).
      - `checkConflict(s, transferSet)`: rejects transferring a `TransformStream` together with its own `.readable` or `.writable` (matching `streams/transferable/transform-stream-members.any.js`).
      - `transfer(rs)` / `transfer(ws)` / `transfer(ts)`: creates an internal `MessageChannel` pair (`W.MessageChannel`), locks and pipes chunks/backpressure/close/abort/cancel/error signals across the entangled ports per WHATWG cross-realm transfer algorithms (`SetUpCrossRealmTransformReadable` / `SetUpCrossRealmTransformWritable`), and returns the freshly constructed peer stream.
    - Preserve existing non-serializable behavior when passed to `structuredClone(stream)` *without* being listed in `transfer` (throws `DataCloneError`).
    - Verify zero regressions on all 70 existing WPT `streams` files (1,408+ subtests).
  - **Verify:** `make gen-builtins && make check-builtins && make wpt WPT_ARGS="--filter streams"`

- [x] **4.2 Add end-to-end warm-worker lifecycle, prefork CoW, and adversarial hardening tests for Global Scope, Events, Messaging, and User Timing** (landed: 9e9c783, fc6068c)
  - **Depends on:** `2.1`, `2.2`, `3.1`, `3.2`
  - **Touch scope:** `packages/runtime/src/web/web_native_tests.blood`, `packages/runtime/src/ipc/worker_loop_tests.blood`, `packages/runtime/src/web/fixtures/web_adversarial_hardening.js`
  - **Deliverables:**
    - Extend `packages/runtime/src/web/web_native_tests.blood` and `packages/runtime/src/web/fixtures/web_adversarial_hardening.js` with adversarial primordial-tampering & brand-check tests covering `self`, `isSecureContext`, `origin`, `navigator`, `MessageEvent`, `CloseEvent`, `PromiseRejectionEvent`, `onerror`/`onunhandledrejection`/`onrejectionhandled`, `MessageChannel`/`MessagePort` (including port transfer & error isolation), and `PerformanceMark`/`PerformanceMeasure`/`PerformanceObserver`.
    - Add real forked zygote multi-request E2E tests in `packages/runtime/src/ipc/worker_loop_tests.blood` (using `zygote_start()`, never calling `worker_rt_open` in-process for Linux seccomp parity):
      - Sequential warm requests verifying `self === globalThis`, `isSecureContext === true`, `navigator.userAgent === "Jam"`, and `MessageChannel` async responses inside `fetch(req)`.
      - Unhandled rejection during Request 1 fires `unhandledrejection` cleanly and does **not** leak into Request 2; top-level module `addEventListener("unhandledrejection", ...)` survives across warm requests while Request 1's dangling `MessagePort` tasks/timers cancel deterministically on stream end.
      - Repeated `performance.mark()`/`measure()` across sequential requests stays within the bounded entry buffer cap with flat QuickJS memory and zero `JS_FreeRuntime` / LeakSanitizer leaks.
  - **Verify:** `make test-pkg PKG="jam_runtime" TEST_ARGS="-k 'web_native|worker_loop|adversarial'" && make test-pkg-san PKG="jam_runtime" TEST_ARGS="-k 'web_native|worker_loop'"`

**Sequential Gate 4B** *(depends on `4.1` and `4.2`; removes WPT runner fake shims and onboards upstream WPT suites)*:

- [x] **4.3 Remove fake WPT runner shims (`self`, `isSecureContext`, `MessageChannel`, `WorkerGlobalScope`) and onboard upstream WPT suites** (landed: 5d4be7f, 7de97c8)
  - **Depends on:** `4.1`, `4.2`
  - **Touch scope:** `scripts/setup_wpt.py`, `tools/wpt/src/runner.blood`, `tools/wpt/manifest.json`, `tools/wpt/src/wpt_suites_tests.blood`
  - **Deliverables:**
    - Remove the fake runtime shims from `tools/wpt/src/runner.blood` (`globalThis.self = globalThis`, `globalThis.isSecureContext = true`, fake `MessageChannel` class, and fake `WorkerGlobalScope`/`DedicatedWorkerGlobalScope` prototype wrapper) so every WPT suite tests Jam's **real** worker globals! (Keep only legitimate WPT harness fixtures: `GLOBAL`, `location`, `fetch_json`, and the `WebAssembly.Memory` shim until WebAssembly lands.)
    - Verify `wpt_pump_events` / `wpt_pump_events_real_fetch` in `tools/wpt/src/runner.blood` cleanly drains `ops.queueTask` macrotasks and microtask checkpoints (via `QjsRuntime.pump_pending_jobs` + `WorkerScheduler`).
    - Expand `SPARSE_PATHS` and `SENTINEL_FILES` in `scripts/setup_wpt.py` (keeping pinned `WPT_REV` or updating cleanly if required) to check out worker-applicable upstream WPT directories:
      - `web-messaging` (`MessageChannel`, `MessagePort`, `MessageEvent`)
      - `user-timing` & `performance-timeline`
      - `html/webappapis/scripting/events` & `html/webappapis/scripting/processing-model-2` (event handlers, `error`, `unhandledrejection`, `rejectionhandled`)
    - Update `tools/wpt/manifest.json` (monotonic only — never downgrade existing entries):
      - Promote previously skipped tests now passing: `webidl/ecmascript-binding/no-regexp-special-casing.any.js`, `hr-time/idlharness.any.js`, and check `webidl/ecmascript-binding/global-object-implicit-this-value.any.js` (documenting any genuinely window-only `ononline`/`onoffline`/`location` subtests accurately if skipped).
      - Add `streams/transferable/locked-stream.any.js` and `streams/transferable/transform-stream-members.any.js` under `streams`.
      - Add new tracked suites (`web-messaging`, `user-timing`, `performance-timeline`, `global-events`) with all runnable `.any.js` / worker-compatible tests marked `"pass"` and browser/window/iframe-only files explicitly documented as `"skip"`.
    - Run full `make wpt` and confirm `make test-pkg PKG="jam_wpt"` passes all shards cleanly.
  - **Verify:** `python3 scripts/setup_wpt.py && make wpt && make test-pkg PKG="jam_wpt" && python3 scripts/check_ratchets.py --monotonic-only --base origin/main`

---

## Stage 5 — Final Validation, Ratchet Lock-In, Docs, Release Notes & Wrap-Up
*Sequential closing gate after Stages 1–4 land.*

- [x] **5.1 Lock monotonic WPT ratchets, check binary size, update docs & `.changes/`, verify `origin/main` CI, and finalize roadmap** (landed: ecaa935)
  - **Depends on:** `4.3`
  - **Touch scope:** `tools/wpt/ratchet.json`, `docs/appendix-a-web-apis.md`, `docs/02-writing-workers.md`, `.changes/minor.worker-global-scope-events-messaging.md` *(new)*
  - **Deliverables:**
    - Tighten `tools/wpt/ratchet.json` monotonically to lock in all newly passing WPT files and subtests across updated and newly added suites (`max_xfail_files: 0`).
    - Follow `.agents/skills/update-docs/SKILL.md`:
      - Update `docs/appendix-a-web-apis.md` to accurately document `WorkerGlobalScope`, `self`, `isSecureContext`, `origin`, `navigator.userAgent`, `MessageEvent`, `CloseEvent`, `PromiseRejectionEvent`, global `onerror`/`onunhandledrejection`/`onrejectionhandled`, `MessageChannel`/`MessagePort`, `PerformanceEntry`/`PerformanceMark`/`PerformanceMeasure`/`PerformanceObserver`, and transferable Streams (verifying every entry matches live code).
      - Update `docs/02-writing-workers.md` if any worker global/error/performance guidance should reference the newly supported APIs.
    - Follow `.agents/skills/make-changes/SKILL.md`: add `.changes/minor.worker-global-scope-events-messaging.md` (plain prose, no leading bullets, no manual PR/issue links, no version bumps, no AI attribution) and validate with `make changes-validate && make changes-preview`.
    - Run full scoped verification after final rebase onto `origin/main` including `make package && make check-size` to confirm `web_builtins_gen.blood` + C additions stay well inside `scripts/binary_size_budgets.json`.
    - Push to `origin/main` and confirm all CI jobs on `origin/main` (including Linux x64/arm64 sanitizers, WPT, and packaging) pass.
    - Finalize `plans/002-web-platform-foundations.md` in place with all `[x]` statuses, landed SHAs, final verification/CI status, and wrap-up summary, then commit and land it in `plans/` on `origin/main` as a permanent historical log for future agents.
  - **Verify:** `make check-c && make check-builtins && make changes-validate && make wpt && make check-ratchets && python3 scripts/check_ratchets.py --monotonic-only --base origin/main && make test-pkg PKG="jam_web jam_runtime jam_wpt" && make test-pkg-san PKG="jam_runtime" && make package && make check-size` + confirm `origin/main` CI green

---

## Agent Notes, Feedback & Plan Evolution
*A shared writable space for agents to leave notes for each other, review feedback, and evolve this roadmap as work progresses. Keep entries short, actionable, and tagged with agent/task ID.*

### Cross-Agent Notes & Feedback
- [2026-12-31 | @orchestrator | Wave 1 -> Stage 2/3] Wave 1 landed cleanly (`49735ec`, `5e17649`, `d458dbd`, `a6baf1e`). Key handoffs:
  - `ops.isPromise(v)` (using `JS_IsPromise`) was added in `web_ops.c` and exported as `W.isPromise(v)` — use `W.isPromise(init.promise)` in `2.1` (`PromiseRejectionEvent`) for a side-effect-free Promise brand check.
  - `ops.setPromiseRejectionHook(fn)` receives `(promise, reason, 0|1)` for buffered rejections followed by `(null, null, -1)` at checkpoint end; `ops.setMicrotaskCheckpointHook(fn)` runs after rejection flush + microtask re-drain; `ops.setErrorReportHook(fn)` receives `(err)` for uncaught timer/`queueTask` exceptions (returning truthy suppresses fallback `report_qjs_error_value`).
  - `W.toWebIDLSequence(v, fnName?, convertItem?)`, `W.toWebIDLBoolean`, `W.toWebIDLLong`, `W.toWebIDLUnsignedLong`, `W.toWebIDLUnsignedShort`, `W.toWebIDLByteString`, `W.checkGlobalThis`, `W.defineGlobalGetter/Accessor/Method`, `W.defineReplaceableGlobal`, `W.registerTransferHandler`, `W.structuredSerializeWithTransfer`, `W.structuredDeserializeWithTransfer` are all live on `ops._`.
  - Note: `blood test -k <substr>` is plain substring matching (not regex `|`); pass separate `-k` invocations if filtering multiple substrings.
- [2026-12-31 | @orchestrator | Wave 2 -> Stage 3] Wave 2 landed cleanly (`d6fa580`, `1e9ec64`, `0c2f53e`, `d918734`). Key handoffs:
  - `W.defineEventHandler(proto, eventType, { brandCheck })`, `W.reportException(err)`, `W.createTrustedMessageEvent(type, data, origin, lastEventId, source, frozenPorts)`, and the dynamic `W.isMessagePort` slot are live on `ops._` for `3.1`/`3.2`.
  - All `WorkerGlobalScope`/`WindowOrWorkerGlobalScope` members (`self`, `isSecureContext`, `origin`, `navigator`, `performance`, `crypto`, `btoa`, `atob`, `reportError`, `onerror`, `onunhandledrejection`, `onrejectionhandled`, timers, `queueMicrotask`) live on `WorkerGlobalScope.prototype` with `W.checkGlobalThis` receiver validation (no production `postMessage` stub; WPT-only shim isolated in `tools/wpt/src/runner.blood`).
  - `2.1` also fixed a latent `streams.ts` bug (marking internal derived promises in `uponPromise`/`uponFulfillment`/`uponRejection` as handled per WebIDL §3.7.4).
- [2026-12-31 | @orchestrator | Wave 3 -> Stage 4] Wave 3 landed cleanly (`a4e08ff`, `d88fb98`). Key handoffs:
  - `W.MessageChannel`, `W.MessagePort`, and `W.isMessagePort` are live on `ops._` (loaded immediately after `web/clone`, before `web/streams`) for `4.1` transferable Streams.
  - `events.ts` `createTrustedMessageEvent` fixed to preserve `undefined` payloads; `MessagePort.postMessage` implements HTML §9.3.2 `doomed` target-port transfer semantics and disentangles transferred ports on dropped messages.
  - `PerformanceObserver` claims write-once `ops.setMicrotaskCheckpointHook` at bootstrap and uses `ops.queueTask` batching; `qjs_tests.blood` updated accordingly.
- [2026-12-31 | @orchestrator | Wave 4A -> Gate 4B] Wave 4A landed cleanly (`f7bcd9b`, `9e9c783`, `fc6068c`, `cfd4e07`). Key handoffs:
  - Transferable `ReadableStream`, `WritableStream`, and `TransformStream` are live and pass `streams/transferable/locked-stream.any.js` (2/2) and `streams/transferable/transform-stream-members.any.js` (4/4).
  - Note for `4.3`: keep the 1-line WPT-harness-only `if (typeof globalThis.postMessage === 'undefined') { globalThis.postMessage = function() {}; }` shim in `tools/wpt/src/runner.blood` prelude (needed by WPT `testharness.js` `DedicatedWorkerTestEnvironment`), while removing all fake runtime shims (`self`, `isSecureContext`, fake `MessageChannel`, fake `WorkerGlobalScope`/`DedicatedWorkerGlobalScope`).
  - Note on `hr-time/idlharness.any.js`: Worker 2.2 probed 30/31 pass (only 1/31 fails on browser-only `AudioWorkletGlobalScope`); verify exact status in `4.3` and never weaken `manifest.json`/`ratchet.json`.
  - CI note: Investigated `Sanitizers (linux-arm64)` failure on run `53044652983` (`d918734`): zero Wave 1/2/3 regressions (`--asan` 556/556 pass, `linux-x64` sanitizers pass); pre-existing TCP-coalescing flake in `packages/runtime/src/host/egress_mgr.blood:1933-1950` (`fetch/api/basic/error-after-response.any.js`).
- [2026-12-31 | @orchestrator | Gate 4B -> Stage 5] Task `4.3` landed cleanly (`5d4be7f`, `7de97c8`): all fake WPT runtime shims (`self`, `isSecureContext`, fake `MessageChannel`, fake `WorkerGlobalScope`/`DedicatedWorkerGlobalScope`) removed from `runner.blood`; `setup_wpt.py` expanded with `webmessaging`, `user-timing`, `performance-timeline`, and `html/webappapis/scripting` (preserving pinned `WPT_REV`, clean in-place sparse-checkout upgrade); `messaging.ts` updated so closed ports are detached per HTML §9.3.3 (`webmessaging/message-channels/close.any.js` 6/6); `performance.ts` updated with `PerformanceEntry.prototype.navigationId` (`0`) and window-only `PerformanceTiming` mark rejection (`performance-timeline/idlharness.any.js` 57/57, `user-timing/performance-measure-invalid.worker.js` 2/2). Total WPT pass count jumped from `332` -> `401` (+69 files), subtests `36,199` -> `36,527` (+328, 100.0%, 0 fail, 0 xfail).

### Plan Adjustments & Scope Evolution
- [2026-12-31 | @orchestrator | Wave 1] Added a 4-line side-effect-free `ops.isPromise(v)` (`JS_IsPromise`) in `web_ops.c` exposed as `W.isPromise(v)` to eliminate phantom unhandled rejections and `Symbol.species` side effects in `clone.ts` and give `PromiseRejectionEvent` (`2.1`) an exact Promise brand check.
- [2026-12-31 | @orchestrator | Wave 2] Relocated all `WorkerGlobalScope` / `WindowOrWorkerGlobalScope` attributes and operations (`self`, `isSecureContext`, `origin`, `navigator`, `performance`, `crypto`, `btoa`, `atob`, `reportError`, `onerror`, `onunhandledrejection`, `onrejectionhandled`, timers, `queueMicrotask`) onto `WorkerGlobalScope.prototype` per WebIDL §3.7.4/§3.7.5; kept WPT `testharness.js` `postMessage` sink strictly inside `tools/wpt/src/runner.blood` prelude rather than exposing a production no-op `globalThis.postMessage`.
- [2026-12-31 | @orchestrator | Wave 3 & Gate 4B] Updated `MessagePort.postMessage` to HTML §9.3.2 `doomed` target-port semantics, updated `MessagePort` transfer to treat closed ports as detached per HTML §9.3.3 (`webmessaging/message-channels/close.any.js`), added `PerformanceEntry.prototype.navigationId` (`0`) + window-only `PerformanceTiming` mark rejection (`performance-timeline/idlharness.any.js`, `user-timing/performance-measure-invalid.worker.js`), and added strict top-level literal-only `.worker.js` `importScripts(...)` preloading in `tools/wpt/src/runner.blood`.
- [2026-12-31 | @orchestrator | Workflow] Incorporated updated `.agents/skills/parallel-swarm/SKILL.md` guidance mid-run (coordinator-as-router, warm worktree reuse, two-stage fail-fast verification, early auditing, and pre-commit soundness checklists).

### Wrap-Up Summary
- **All 11 tasks across Stages 1–5 completed and landed on `origin/main`** with zero `JAM_AOT_ABI_VERSION` bumps, zero `AGENTS.md` C/3-tier boundary violations, and every wave passing independent adversarial review:
  - **Stage 1 (`49735ec`, `5e17649`, `d458dbd`, `a6baf1e`):** Added unclamped `ops.queueTask`, QuickJS `HostPromiseRejectionTracker` / microtask-checkpoint / error-report hooks, `ops.isPromise`, `WorkerSchedulerSm` `pkg/verify` liveness & zero-leak proofs, shared WebIDL conversions + `[Global]` binding helpers + `W.transferHandlers` registry in `webidl.ts`, and an atomic two-phase transferable engine (`W.structuredSerializeWithTransfer`/`W.structuredDeserializeWithTransfer`) in `clone.ts`.
  - **Stage 2 (`d6fa580`, `1e9ec64`, `0c2f53e`, `d918734`):** Implemented `W.defineEventHandler`, `MessageEvent`, `CloseEvent`, `PromiseRejectionEvent`, listener/timer exception reporting, `unhandledrejection`/`rejectionhandled` lifecycle, `WorkerGlobalScope`/`DedicatedWorkerGlobalScope`/`Navigator` (`userAgent: "Jam"`), `self`/`isSecureContext`/`origin`/`navigator`, and `WorkerGlobalScope.prototype` implicit-`this` retrofits (plus latent `streams.ts` internal-promise handled fix).
  - **Stage 3 (`a4e08ff`, `d88fb98`):** Implemented HTML §9.3 `MessageChannel`/`MessagePort` (unclamped FIFO macrotask delivery, `doomed` target-port semantics, port transfer & queue migration) and W3C Performance Timeline L2 / User Timing L3 (`PerformanceEntry`, `PerformanceMark`, `PerformanceMeasure`, `PerformanceObserver`, `PerformanceObserverEntryList`, bounded 4096-entry per-type rings).
  - **Stage 4 (`f7bcd9b`, `9e9c783`, `fc6068c`, `cfd4e07`, `5d4be7f`, `7de97c8`):** Implemented WHATWG transferable `ReadableStream`/`WritableStream`/`TransformStream`, added adversarial primordial-tampering & real forked-zygote warm-worker isolation E2E tests (ASan+UBSan clean), stripped fake `self`/`isSecureContext`/`MessageChannel`/`WorkerGlobalScope` shims from `tools/wpt/src/runner.blood`, and onboarded upstream `web-messaging`, `user-timing`, `performance-timeline`, and `global-events` WPT suites.
  - **Stage 5 (`ecaa935`):** Monotonically tightened `tools/wpt/ratchet.json` from `332` -> `401` passing files (+69) and `36,199` -> `36,527` subtests (+328, `max_xfail_files: 0` across all 29 suites), audited and updated `docs/appendix-a-web-apis.md` & `docs/02-writing-workers.md`, added `.changes/minor.worker-global-scope-events-messaging.md`, and verified `make package && make check-size` within budget.
- **Final Verification & `origin/main` CI Status:**
  - **Local Stage 5 Gate (`ecaa935`):** `make check-c` (12,372 C LOC, 0 warnings, 0 analyzer findings), `make check-builtins` (18 globals, `341,858 B` bytecode), `make changes-validate`, `make check-ratchets` + `--monotonic-only` (WPT 401/36,527, AOT 145/145 pure-aot), `make test-pkg PKG="jam_web jam_runtime jam_wpt"` (340/340 pass), `jam_runtime` ASan+UBSan (`qjs`, `sched`, `web_native`, `worker_loop`) pass, `make package && make check-size` PASS (`bin/jam`: `11,639,568 B / 12,300,000 B` = `94.63%`; `.tar.gz`: `5,700,051 B / 6,050,000 B` = `94.22%`).
  - **`origin/main` CI:** Run `53057106839` (`749c0c1`, including `ecaa935`) **GREEN (`CI Gate: success`)** across `Test & Build (darwin-arm64)`, `Test & Build (linux-x64)`, `Test & Build (linux-arm64)`, `Real-world npm test apps (linux-x64)`, and `Validate change files & release tooling`; full Linux sanitizers verified **GREEN** on Run `53055368722` (`7de97c8`, `Sanitizers (linux-x64): success`, `Sanitizers (linux-arm64): success`).
- **Observed Pre-Existing Follow-Up (Unrelated to this roadmap):** `packages/runtime/src/host/egress_mgr.blood:1933-1950` (`em_feed_body_bytes`) can intermittently drop already-decoded chunks in `res_decoded_buf` before emitting `.Abort` when TCP coalesces a valid chunk + malformed trailing bytes in `fetch/api/basic/error-after-response.any.js`. Worth a small follow-up fix to eliminate that pre-existing CI flake.

---

## Findings, Decisions & Follow-Ups
*Append short, task-tagged notes here so parallel agents share discoveries without duplicating investigation.*

### Architectural Findings & Decisions
- **Zero `JAM_AOT_ABI_VERSION` bump required:** `ops.queueTask(fn)` can reuse `JAM_SCHED_EV_ARM_QJS_TIMER` with an internal `is_task` flag on `JamQjsTimerPayload` (`delay_ms = 0`, skipping `timer_nesting_level` increment/4 ms clamp, ignored by `jam_qjs_clear_timer`), so `WorkerScheduler`, `worker_loop.blood`, and `tools/wpt/src/runner.blood` drive unclamped macrotasks without changing `JamHostApi` or IPC frame formats.
- **QuickJS-NG `HostPromiseRejectionTracker` & checkpoint flushing:** QuickJS-NG (`packages/runtime/vendor/quickjs-ng/quickjs.h:1274`) already provides `JS_SetHostPromiseRejectionTracker`. Buffering `(promise, reason, is_handled)` on `JamQjsContext` and flushing in `drain_qjs_jobs()` avoids re-entrant JS execution inside QuickJS internals. Crucially, `jam_qjs_has_pending_jobs()` (`qjs_adapter.c:1861`) must also return `1` when buffered rejections or a pending microtask checkpoint exist, and `run_timer_cb()` (`qjs_adapter.c:1888`) must route uncaught exceptions through `ops.setErrorReportHook` instead of silently freeing them when `owner_req == NULL`.
- **`global-immutable-prototype.any.js` deferred by design:** Verified in `packages/runtime/vendor/quickjs-ng/quickjs.c:9677-9682` that QuickJS-NG only hardcodes `Object.prototype` as an immutable prototype object; `Object.preventExtensions(globalThis)` would illegally block defining globals. Supporting immutable-prototype exotic `globalThis` requires a vendored QuickJS-NG change and is explicitly deferred.
- **Minimal `navigator` (`userAgent` only):** Expose only `navigator.userAgent = "Jam"` (matching WinterTC ECMA-429 and Cloudflare Workers' `"Cloudflare-Workers"`). Intentionally omit browser/device properties (`language`, `languages`, `hardwareConcurrency`, `onLine`, `platform`) that do not apply to single-threaded sandboxed edge workers; the fixed `"Jam"` token also avoids version-fingerprinting (`P2`) and avoids coupling `packages/web/builtins/` to Jam's 7-file release version parity (`scripts/changes.py`).
- **Load-order-independent transferable registry (`webidl.ts`):** Define `W.transferHandlers` / `W.registerTransferHandler` inside `packages/web/builtins/web/webidl.ts` (matching existing `W.cloneHandlers` and `W.nonSerializableChecks`), so `messaging.ts` (`MessagePort`) and `streams.ts` (`ReadableStream`/`WritableStream`/`TransformStream`) register cleanly regardless of `manifest.json` ordering.
- **Existing docs discrepancy caught:** `docs/appendix-a-web-apis.md:36` currently lists `MessageEvent` as supported, though `packages/web/builtins/web/events.ts` does not yet define `MessageEvent`. Task `2.1` implements `MessageEvent` and Task `5.1` audits every row of `docs/appendix-a-web-apis.md` against live code.
- **Downstream server Web APIs unlocked by this roadmap:** Once Stages 1–5 land, every prerequisite needed for `WebSocket` (`CloseEvent`, `MessageEvent`, `W.defineEventHandler`, `ops.queueTask`, `W.toWebIDLUnsignedShort`, `W.toWebIDLSequence`, `WebHandleTable`), `EventSource` (`MessageEvent`, `W.defineEventHandler`, `ops.queueTask`), `Cache`/`CacheStorage` (`W.toWebIDLSequence`, `W.checkGlobalThis`, `DOMException`), and observability/profiling (`PerformanceObserver` + `User Timing` + `unhandledrejection`) is already live and WPT-ratcheted.

### Discovered Follow-Ups & Edge Cases
- **Next follow-up roadmaps after this foundation lands:** (1) `WebSocket` (host-held RFC 6455 sockets per `P5` + outbound `WebSocket` client), (2) Brotli (`"br"`) in `CompressionStream`/`DecompressionStream`, (3) Size-budgeted `Intl` (ECMA-402) + `Temporal` sharing a single read-only IANA TZ database, (4) `Cache`/`CacheStorage` & host-proxied TCP/TLS `connect()`, and (5) targeted OpenSSL-3-backed WebCrypto Level 2 algorithms (`Argon2`, `ChaCha20-Poly1305`, `SHA-3`, `Ed448`/`X448`).

### Measurements & Evidence
- **Wave 1 (`a6baf1e`):** `web_builtins_gen.blood` bytecode = `295,933 B` (15 globals); first-party runtime C LOC = `12,271` (18 files, 0 clang `-Werror` warnings, 0 `clang --analyze` findings); `jam_web` + `jam_runtime` = 318/318 pass; `jam_runtime` ASan+UBSan pass; WPT = 332/332 pass (36,199/36,199 subtests, 100.0%).
- **Wave 2 (`d918734`):** `web_builtins_gen.blood` bytecode = `310,518 B` (16 globals, `+14.6 KB` vs Wave 1); `jam_web` + `jam_runtime` = 320/320 pass; WPT = 332/332 pass (36,199/36,199 subtests, 100.0%).
- **Wave 3 (`d88fb98`):** `web_builtins_gen.blood` bytecode = `335,448 B` (18 globals, `+24.9 KB` vs Wave 2); `jam_web` = 161/161 pass, `jam_runtime` + WPT = 332/332 pass (36,199/36,199 subtests, 100.0%).
- **Wave 4A (`cfd4e07`):** `web_builtins_gen.blood` bytecode = `340,966 B` (18 globals, `+5.5 KB` vs Wave 3); `jam_web` = 165/165 pass, `jam_runtime` (`web_native`/`adversarial`/`worker_loop`) native + ASan + UBSan pass; WPT = 332/332 pass (36,199/36,199 subtests, 100.0%).
- **Gate 4B (`7de97c8`):** `web_builtins_gen.blood` bytecode = `341,858 B` (18 globals, `+0.9 KB` vs Wave 4A); WPT = `401/401` pass (+69 files), `36,527/36,527` subtests (+328, 100.0%, 0 xfail, 0 fail); `jam_wpt` = 27/27 pass; `jam_web` = 175/175 pass.
- **Stage 5 Closing Gate (`ecaa935`):** WPT ratchet locked at `401` files / `36,527` subtests across 29 suites (`max_xfail_files: 0`); `darwin-arm64` `make package && make check-size`: `bin/jam` = `11,639,568 B / 12,300,000 B` (`94.63%`, `660,432 B` headroom), `.tar.gz` = `5,700,051 B / 6,050,000 B` (`94.22%`, `349,949 B` headroom); `origin/main` CI Run `53057106839` = **GREEN** (`CI Gate: success`), Linux x64/arm64 Sanitizers Run `53055368722` = **GREEN**.

---

## Dependency Graph

```mermaid
flowchart TD
    subgraph S1["Stage 1 (Parallel Group 1A: Runtime & WebIDL Foundations)"]
        T11["1.1 queueTask + Rejection/Checkpoint Hooks + WorkerSchedulerSm"]
        T12["1.2 WebIDL Conversions + Global Implicit-this + Transfer Registry"]
        T13["1.3 Extensible Transferable Engine in structuredClone"]
    end

    subgraph S2["Stage 2 (Parallel Group 2A: Global Events & Worker Global Scope)"]
        T21["2.1 EventHandler + MessageEvent + CloseEvent + PromiseRejectionEvent"]
        T22["2.2 WorkerGlobalScope + self + isSecureContext + origin + navigator"]
    end

    subgraph S3["Stage 3 (Parallel Group 3A: Messaging & Performance Timeline)"]
        T31["3.1 MessageChannel + MessagePort + Port Transferability"]
        T32["3.2 User Timing L3 + Performance Timeline + PerformanceObserver"]
    end

    subgraph S4["Stage 4 (Parallel Group 4A + Sequential Gate 4B)"]
        T41["4.1 Transferable Readable/Writable/TransformStream"]
        T42["4.2 Warm-Worker E2E Isolation + CoW + Adversarial Tests"]
        T43["4.3 Remove WPT Fake Shims + Onboard Upstream WPT Suites"]
    end

    subgraph S5["Stage 5 (Closing Gate)"]
        T51["5.1 Lock Ratchets + Check Size + Docs + Changelog + CI"]
    end

    T11 --> T21
    T12 --> T21
    T11 --> T22
    T12 --> T22

    T11 --> T31
    T12 --> T31
    T13 --> T31
    T21 --> T31
    T22 --> T31

    T11 --> T32
    T12 --> T32
    T21 --> T32
    T22 --> T32

    T13 --> T41
    T31 --> T41

    T21 --> T42
    T22 --> T42
    T31 --> T42
    T32 --> T42

    T41 --> T43
    T42 --> T43
    T43 --> T51
```
