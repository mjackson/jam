---
name: design-principles
description: Durable architectural, security, and product decision principles for Jam, including strict tradeoff tie-breakers and evaluation cases. Use when designing features, reviewing architecture or PRs, choosing between competing approaches, or deciding whether a proposed shortcut violates Jam invariants.
---

# Design Principles

Durable principles for making autonomous engineering decisions in Jam. Every principle is self-contained with an explicit tie-breaker so agents can resolve tradeoffs consistently without waiting on routine clarification.

## Priority Hierarchy (Strict Tie-Breaker Order)

When two principles or goals collide, resolve the conflict strictly in this order:

1. **Security & Memory Safety** *(hard floor — never traded away for speed, compatibility, or convenience)*
2. **Density & Sub-Millisecond Cold Start**
3. **Compatibility & Developer Experience**
4. **Peak Throughput**

If an option violates a higher tier, **reject or redesign it** even if it delivers large gains in a lower tier.

---

## Core Durable Principles (`P1`–`P12`)

### P1 — Strict 3-Tier Boundary (Blood + Precompiled TS + Minimal C Shims)

- **Rule:**
  - **Blood (`packages/*/src/`, `tools/*`):** Default for all untrusted byte parsing (HTTP/1.1, chunked encoding, WebSockets, `JAM1`/ELF/Mach-O, JSON/JSONC, URLs, Base64, UTF-8, IPC payloads), hot byte/buffer loops, crypto, encoding/decoding, URL/HTTP/protocol codecs, AOT runtime helpers (`web_aot_ops.blood`), state machines, handle tables (`WebHandleTable`), build guards, and OS resource ownership.
  - **Precompiled TypeScript (`packages/web/builtins/web/*.ts` → `packages/web/src/web_builtins_gen.blood` via `make gen-builtins`):** Default for **all JS-facing Web APIs** (classes, prototypes, WebIDL coercion, Promises, iterators, `DOMException`, `URL`, `TextEncoder`/`TextDecoder`, `EventTarget`, `AbortSignal`, `ReadableStream`, `Headers`, `Request`, `Response`, `FormData`, `SubtleCrypto`, `structuredClone`, `console`, timers). Bootstrap factories capture primordials (`Object`, `Error`, `TypeError`, `Promise`, `Uint8Array`, `Array`, etc.) once at startup before user code runs and receive a private `ops` closure (never attached to `globalThis`), delegating untrusted parsing and hot byte loops to Blood `@c_fn` primitives.
  - **Minimal C (`packages/runtime/c/`):** Confined to `packages/runtime/c/` (`scripts/check_c.py`), `-Werror`/`clang --analyze`/sanitizer-verified shims (no hard C LOC cap, but exercise caution to keep C as small as practical so it does not balloon): OS/syscall/sandbox/zygote glue, C-library adapters (`crypto_shim.c`), QuickJS engine adapter (`qjs_adapter.c`), `aot_abi.c` on a strict diet (`JamArena`, `JamSchedOutbox`, `JamHostApi` vtable wiring, QuickJS deopt/boxing guards, `_Static_assert` ABI layout locks — zero byte parsing, string manipulation, UTF-8 decoding, or JSON escaping), and `web_ops.c` as the single flat op-bridge (zero `JSClassDef`/`JS_NewClass`/`JS_NewClassID`/`JS_SetOpaque`, zero `JS_Eval`, zero raw libc `malloc`/`calloc`/`realloc`).
- **Tie-breaker:** When implementing a Web API, choose **precompiled TS over Blood `@c_fn`** rather than C. When an OS syscall or opaque C library truly requires C, prefer one cohesive, audited C shim with a narrow FFI boundary over raw-pointer FFI ping-pong from Blood — never put untrusted parsing or JS-API logic in C.
- **Why:** Memory safety is Jam's primary invariant; keeping Web APIs in precompiled TS with captured primordials avoids manual C refcounting/GC-marking bugs and eliminates `JSClassDef` bloat while hot byte loops stay in native Blood LLVM code.
- **Red flags:** Adding `JSClassDef`/`JS_NewClass`/`JS_NewClassID`/`JS_SetOpaque` anywhere in first-party C/H; `JS_Eval` outside `qjs_adapter.c`; `malloc`/`calloc`/`realloc` in `web_ops.{c,h}`; parsing untrusted bytes in C; unsafe libc calls (`strcpy`, `strcat`, `sprintf`, `vsprintf`, `gets`, `sscanf`, `system`, `popen`, `mktemp`, `tmpnam`); adding a `.c`/`.h` file outside `packages/runtime/c/`; letting C code balloon with logic that belongs in Blood or precompiled TS.

### P2 — Process Isolation, Zero-Syscall Workers & Belt-and-Suspenders Preemption

- **Rule:**
  - Run every worker inside a dedicated OS process forked from a clean, pre-warmed template process with an empty environment, zero direct network or filesystem syscalls (`seccomp-bpf` + Linux namespaces/`pivot_root`/`MDWE`), zero `dlopen()`, and zero writable+executable (`WX`) memory.
  - Verify `.jam` (`JAM1`) artifacts (bounds, 4 KiB-aligned code/rodata split, zero external imports/relocations/writable globals, valid `.jam_frames` metadata, SHA-256 / Ed25519) before mapping from a sealed `memfd` (Linux) or unlinked FD (macOS) passed over `SCM_RIGHTS`.
  - Route all external I/O (HTTP, outbound `fetch()`, persistent VFS/`fs_mounts`, WebSockets, logs, `env.ASSETS`) exclusively through framed, policy-enforced host↔worker IPC (with optional per-worker private 64 KiB Linux `memfd` SHM fast path where workers never share writable memory).
  - Enforce belt-and-suspenders runaway-code preemption: emit relaxed/monotonic atomic `interrupt_flag` polling on LLVM loop backedges and non-leaf prologues (throwing a catch-proof `JamTimeoutError` that unwinds only the offending request), backed by Linux `cgroups v2` hard caps and host watchdog `SIGKILL`.
  - Coarsen tenant monotonic clock (`clock_monotonic_ns`) to 100 µs for Spectre mitigation on untrusted code.
- **Tie-breaker:** When *direct worker OS access, shared writable memory, or unguarded loops* conflict with *host-proxied IPC and preemptable isolation*, choose isolation and preemption.
- **Why:** A compromised tenant or runaway loop must never escape the process, touch the host filesystem, bypass SSRF/egress policies, stall sibling tenants, or observe fine-grained timing side channels.
- **Red flags:** Adding `open`/`openat`, `socket`, `connect`, `fork`, `clone`, or `execve` to worker `seccomp-bpf`; calling `dlopen()` on worker artifacts; skipping integrity checks on hot paths; sharing writable SHM across workers; dropping loop-backedge interrupt polls from native AOT loops.

### P3 — Blood-Owned Control Flow (No Loop Inversion, No Worker Threads)

- **Rule:** Keep Blood in full ownership of both host and worker event loops. C shims must be stateless and pull-based: `kqueue`/`epoll` readiness polling (`jam_os_ev_wait`), tri-state non-blocking TLS (`OK(n)`, `WANT_READ`, `WANT_WRITE`, `EOF`, `ERR`), and pull-based `JamSchedOutbox` scheduling with zero C→Blood re-entrancy. Inside each sandboxed worker, one single-threaded `WorkerScheduler` drives timers and async continuations on the single `ipc_fd` loop (preserving ECMAScript microtask turn-checkpoint draining via `JS_ExecutePendingJob`).
- **Tie-breaker:** When *embedding a fast callback-driven C/C++ runtime or spawning worker helper threads* conflicts with *Blood-owned pull-based loops*, choose Blood-owned loops.
- **Why:** Inverted loops hide backpressure, watchdog preemption, and worker death detection from Blood; OS threads violate minimal `seccomp-bpf` worker sandboxes.
- **Red flags:** Embedding callback-driven loops (`uWebSockets`/`uSockets`); C functions invoking Blood closures re-entrantly; using `std.tasks.PoolTasks` or `pthread_create` inside sandboxed workers; linear C polling arrays instead of `WorkerScheduler` (`TimerHeap` + `WebHandleTable`).

### P4 — Two-Lifetime Memory Model, CoW Density & Default `JamArena` Request Heap

- **Rule:** Respect Jam's two-lifetime memory model to pack thousands of isolated workers per GiB while keeping request-time JS off refcounted heaps:
  1. **Registers & native stack (Tier 1):** Unboxed primitives (`double`, `i32`, `i1`) and scalarized locals. Zero allocation or refcount overhead.
  2. **Immutable / CoW startup heap:** Module-initialization objects, compiled regexes, schemas, route tables (`const app = new Hono()`), and frozen built-in prototypes initialized once at boot and shared Copy-on-Write (CoW) across forked workers.
  3. **Default per-request `JamArena` JS heap:** All request-time JS allocations — including dynamic, polymorphic, and escaping objects, arrays, closures, strings, class instances, `JSON.parse` trees, `Map`/`Set`, and `Promise`/async frames — bump-allocate in **`JamArena` by default** (with loop-scoped arena checkpoints/rewinds for high-iteration single-request workloads) and reset in `O(1)` after the HTTP response and `ctx.waitUntil()` settle. Between requests, reset mutable module slots (`mod_cell_vals`) and any dirty-startup undo log (e.g. `RegExp.lastIndex`) back to their post-init snapshot so request-scoped arena pointers never dangle or leak across requests.
  4. **Cold QuickJS-NG interop hatch:** Reserved strictly for unported cold builtins and lazy materialization boundaries — never the default heap for request-time JS values. QuickJS-NG remains bounded by `JS_SetMemoryLimit()` (soft cap) and Linux `cgroups v2` `memory.max` (hard cap), with exact `JS_DupValue`/`JS_FreeValue` pairing across every exit/unwind path (checked by `JS_FreeRuntime` leak assertions).
  - Keep `packages/web` and worker boot state free of mutable cross-request caches so forked workers share `.text`/`.rodata` pages via Copy-on-Write (CoW). On the host loop, use shared per-loop `rx` scratch and `tx` cork buffers, spilling to lazily allocated per-connection buffers only on partial reads or `EAGAIN`.
- **Tie-breaker:** When *mutable cross-request caches, default refcounted JS heaps, or permanent per-connection buffers* conflict with *CoW page sharing, ephemeral `O(1)` arena reset, and idle memory density*, choose immutable startup state, default per-request `JamArena` allocation, and lazy buffers.
- **Why:** A few kilobytes of dirty CoW pages or permanent idle buffers multiplied across thousands of workers destroys host density, while routing ordinary request-time JS through a refcounted heap adds massive `JS_DupValue`/`JS_FreeValue`/IC overhead on every hot path.
- **Red flags:** Module-level mutable LRU/memoization caches inside `packages/web` or worker init; promising mutable global persistence across requests; permanent 64 KiB read/write buffers on idle connections; routing ordinary request-time objects/arrays/closures/strings/JSON through QuickJS-NG instead of `JamArena`; leaving stale arena pointers in `mod_cell_vals` or startup objects across requests; unbalanced QuickJS refcounts on cold interop error/deopt exits.

### P5 — Single-Request-Per-Worker Simplicity (Host-Held Long-Lived Sockets)

- **Rule:** Serve at most **one active inbound HTTP request per warm worker process** (sequential warm reuse across requests). Reserve framed IPC `stream_id` multiplexing for *within-request* concurrent async work (parallel outbound `fetch()`, streaming bodies, VFS, timers, `ctx.waitUntil()`). Scale concurrency via fast warm worker pools, `O(1)` duplicate-first LRU eviction, bounded checkout waiter queues, and optional pre-forked unassigned spares. Decouple long-lived WebSockets and fan-out SSE from worker processes: the Blood host holds idle TCP/TLS/RFC 6455/SSE sockets (~200 B/conn, answering `PING`/`PONG`, keepalives, and `autoResponse` with zero JS wakeups) and dispatches events serially per connection to any warm worker via single-request IPC so workers can scale to zero while sockets stay open.
- **Tie-breaker:** When *multiplexing concurrent inbound HTTP requests or pinning idle WebSockets inside a worker* conflicts with *single-request isolation and simple teardown*, choose single-request-per-worker with host-held long-lived sockets.
- **Why:** One active inbound request gives unambiguous `O(1)` arena reset, exact per-request CPU/timer/OOM attribution, zero microtask cross-attribution hacks, zero cross-request blast radius on fault, and zero-downtime reloads without dropping connected sockets.
- **Red flags:** Reintroducing multi-inbound-request worker slots (`WORKER_MAX_STREAMS`), `stream_id`-tagged QuickJS handle tables, cross-request microtask attribution heuristics, or pinning worker processes to idle WebSocket/SSE connections.

### P6 — Closed-World Dialect, Frozen Intrinsics, Guarded Specialization & Zero UB

- **Rule:** Workers run a **strict closed-world ESM dialect** (`eval`, `new Function`, and `with` are disallowed) with **frozen built-in prototypes at startup** (`Object.prototype`, `Array.prototype`, `String.prototype`, `Number.prototype`, `Boolean.prototype`, `Function.prototype`, `TypedArray.prototype`, `DataView.prototype`, `Map.prototype`, `Set.prototype`, `Promise.prototype`, `RegExp.prototype`, `Error.prototype`, `Math`, `JSON` — no runtime monkey-patching of standard intrinsics or `Object.setPrototypeOf` on built-ins). This eliminates `proto_epoch` and mutable-intrinsic deopt paranoia on standard operations. TypeScript types remain unsound at dynamic and untrusted boundaries (`any`, `as T`, `JSON.parse`, untyped `npm` callbacks): emit fast unboxed LLVM native paths guarded by explicit cold checks (`llvm.expect.i1(..., 0)`) that widen cleanly to **native NaN-boxed `JamArena` values** by default, lazily bridging to QuickJS-NG only when crossing into an unported cold builtin. Export dual entrypoints (`fastcc` unboxed internal calls + boxed thunk for dynamic callers). Version `jam_worker_descriptor.abi_version` strictly and lock struct layouts with `_Static_assert` in `aot_abi.h` so host and `.jam` artifacts never silently drift. Emit compact read-only `.jam_frames` tables and push/pop integer shadow-stack `frame_id`s only across calls that can throw (accurate TS stack traces without DWARF bloat).
- **Tie-breaker:** When *omitting runtime type guards, allowing `eval`/`with` or mutable built-in prototypes, or skipping ABI layout locks* conflicts with *memory safety, closed-world invariants, and spec compliance*, choose closed-world dialect enforcement, frozen intrinsics, guarded specialization, and strict ABI locks.
- **Why:** Unchecked native assumptions turn ordinary JavaScript input into memory corruption or UB, mutable built-in prototypes force speculative guards everywhere, and silent host↔artifact ABI drift crashes workers on deploy.
- **Red flags:** Allowing `eval`/`new Function`/`with` in worker compilation; leaving standard built-in prototypes mutable at runtime; adding `proto_epoch` checks for frozen standard intrinsics; dropping boundary type guards on exported AOT functions because parameters are typed in TS; defaulting dynamic/escaping request values to QuickJS-NG's refcounted heap instead of `JamArena`; changing ABI structs without updating `_Static_assert` layout locks; pushing shadow frames on non-throwing leaf math.

### P7 — Single Source of Truth in Blood & Opaque Generational Handles

- **Rule:** Untrusted byte parsing, codecs, crypto/header validation, ring buffers, opaque handle tables (`WebHandleTable`), and AOT runtime helpers (`web_aot_ops.blood`) live **once** in `packages/web/src/*.blood` as `@c_fn`s. Precompiled TS built-ins call them through `web_ops.c`, and AOT LLVM code calls the exact same `@c_fn` through `JamHostApi`. Expose native per-request and per-worker resources (streams, HTTP objects, VFS handles, SQLite databases/statements, async continuations) exclusively via opaque generational IDs (`WebHandleTable`) — never raw pointers exposed to JS — with deterministic teardown on stream or worker close.
- **Tie-breaker:** When *duplicating Web API/codec logic across QuickJS and AOT or passing raw pointers to JS* conflicts with *a single Blood `@c_fn` and opaque generational handles*, choose the single Blood source of truth with `WebHandleTable`.
- **Why:** One implementation eliminates drift between QuickJS and AOT execution paths while preventing use-after-free from JS.
- **Red flags:** Re-implementing URL/encoding/crypto/header parsing in C or duplicating it separately for QuickJS vs. AOT; duplicate binary wire bridges; storing raw pointers in JS values or opaque slots.

### P8 — Formal State Machines Before Lifecycle Complexity

- **Rule:** Model stateful connection, pool, stream, and IPC lifecycles as pure Blood structs/enums with explicit `requires` contracts and verify them with `pkg/verify` (exhaustive exploration, temporal liveness, SUT conformance, mutation checks, and `verify.property` fuzzing). Pair host event-loop tokens and handle references with generations (`(kind | generation | slot_idx)`) so stale readiness events after slot close are ignored in `O(1)`.
- **Tie-breaker:** When *ad-hoc boolean flags and implicit transitions* conflict with *an explicit `pkg/verify`-checked state machine*, choose the explicit state machine.
- **Why:** Concurrent I/O, eviction, cancellation, and fault recovery hide rare interleaving bugs that unit tests miss and exhaustive state exploration catches.
- **Red flags:** Scattering lifecycle state across unrelated booleans; reusing pool/connection slots without generation checks; shipping new protocol or pool transitions without updating sibling `pkg/verify` specs.

### P9 — Wire to Live Consumers (No Speculative Passes)

- **Rule:** Build compiler analyses, IR layers, and runtime abstractions only alongside a live downstream consumer that exercises them end-to-end. Build type narrowing, closed-world shapes, and escape analysis directly on typed SSA IR with live LLVM codegen consumers — keep `jam_ts` checker-free and zero-capability (`caps: []`).
- **Tie-breaker:** When *building speculative ahead-of-consumer infrastructure* conflicts with *minimal end-to-end vertical slices*, choose the live-consumer slice.
- **Why:** Unwired passes rot against changing IR/ABI invariants, add maintenance cost, and deliver zero measurable benefit or verification signal.
- **Red flags:** Adding AST-span analysis passes with no codegen consumer; introducing plugin/extension frameworks or config plumbing before the feature behind them is implemented and enforced.

### P10 — Native Host Offload for Non-Dynamic Edge Work

- **Rule:** Keep non-dynamic edge work in Blood on the unified host event loop so it finishes natively without waking or spawning JS: TLS termination, ACME challenges, HTTP→HTTPS redirects, radix routing, declarative CORS `OPTIONS` preflights, redirects/rewrites, static assets (disk-backed with `openat`/`O_NOFOLLOW` confinement and embedded `.jam_assets`), response headers, compression (Blood RFC 9110 negotiation + stateless allowlisted shim), and opt-in buffered access logging. Route with deterministic radix/segment matching (exact, `:param`, `/*` splat — zero regex / zero ReDoS).
- **Tie-breaker:** When *delegating static/policy edge work to tenant JS* conflicts with *native Blood host offload*, choose host offload.
- **Why:** Avoiding worker wakeups cuts latency, memory churn, and attack surface while keeping tenant workers focused on dynamic application logic.
- **Red flags:** Using regexes for routing/rewrite rules (ReDoS risk); waking a worker solely to answer a CORS preflight, static asset hit, or declarative redirect; blocking the host loop on synchronous access logging when `access_log` is off.

### P11 — Fail-Closed, Zero-Toolchain, Standards-Driven DX

- **Rule:** Prioritize WHATWG/WinterCG standards and real production apps (Hono, Zod, `jose`, React SSR) over proprietary Jam-only APIs. Reject unknown or not-yet-implemented `jam.json` fields loudly instead of silently ignoring them. Serving prebuilt `.jam` artifacts must require zero external toolchain (`clang` only at compile time; use `-O0`/`-O1` for fast dev iteration and `-O3` for production builds). Keep the public `jam` CLI minimal and focused; place internal dev, conformance, and benchmark CLIs in Blood workspace packages under `tools/` (with stdlib-only Python 3 for repo scripts/harnesses).
- **Tie-breaker:** When *convenient silent fallbacks or Jam-specific shortcuts* conflict with *fail-closed standards compliance and minimal public surface*, choose fail-closed standards compliance.
- **Why:** Silently ignored policy fields (`outbound`, `trusted_proxies`) create severe security footguns, while standard APIs let existing ecosystems run unmodified.
- **Red flags:** Ignoring unknown or unimplemented `jam.json` keys; requiring `clang` or Node to serve prebuilt `.jam` binaries; exposing internal runners (`wpt`, `aot-conformance`, `gen-builtins`, `bench`, `ts-conformance`) as public `jam` subcommands; inventing proprietary APIs when a WinterCG/WHATWG standard exists.

### P12 — Monotonic Ratchets & Deterministic Verification

- **Rule:** Never weaken a ratchet: WPT floors (`tools/wpt/ratchet.json`), AOT floors (`tools/aot_conformance/ratchet.json`), and binary size budgets (`scripts/binary_size_budgets.json`) only move in one direction. Never add `xfail`/`skip` entries for regressing suites, never downgrade an AOT case's tier, and never suppress compiler/analyzer/sanitizer warnings. Write deterministic tests (explicit synchronization seams, synthetic timestamps, or virtual clocks — no sleeps or tight wall-clock latency assertions in unit/e2e tests; performance gates belong in `tools/bench` on isolated Linux hardware).
- **Tie-breaker:** When *shipping faster by loosening a ceiling, skipping a failing test, or relying on a flaky timer* conflicts with *monotonic ratchets and deterministic verification*, keep the ratchet strict and fix the root cause.
- **Why:** Monotonic ratchets guarantee Jam's safety, size, conformance, and AOT coverage never silently erode across parallel autonomous runs.
- **Red flags:** Lowering `tools/wpt/ratchet.json` or `tools/aot_conformance/ratchet.json`; adding `#pragma` warning suppressions; using `sleep()` or tight latency asserts in unit tests.

---

## Using & Evolving These Principles in Autonomous Goal Loops

- **During autonomous goal/feature runs:** Treat this skill as **read-only**. Never pause a goal loop or self-edit `design-principles` to make a branch pass. Identify the principles touched (`P1`–`P12`), apply the strict priority hierarchy, and cross-check tricky tradeoffs against any recorded precedents in [references/decision-cases.md](./references/decision-cases.md).
- **When hitting ambiguity mid-run:** Make the safest call under the priority hierarchy and leave a concise **Principle Notes** bullet in the PR description or final report noting the close call or missing rule.
- **Updating out-of-band:** Distill PR review feedback, overrides, and recurring goal-prompt rules into dedicated small PRs that update this skill and append new calibration scenarios to [references/decision-cases.md](./references/decision-cases.md).
