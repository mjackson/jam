# Jam Roadmap

**Goal:** Zero-JIT, isolated JavaScript workers in under 1ms—packing thousands
of OS-sandboxed TypeScript and JavaScript workers onto a single machine via
Blood-first AOT LLVM compilation with a QuickJS-NG fallback. See
[DESIGN.md](DESIGN.md) for system design and
[AGENTS.md](AGENTS.md) for language-boundary and verification guardrails.

## Shared Invariants for Remaining Work

1. **Blood-first dual bindings:** Core Web APIs live in pure Blood
   (`packages/web`, with no mutable global caches so worker processes can share
   read-only memory, owning untrusted parsing, state machines, codecs, and
   resource ownership) and export typed `@c_fn` C-ABI entrypoints shared
   directly by pure-AOT LLVM workers (`JamHostApi`) and thin, declarative
   QuickJS-NG C bindings (`JSCFunctionListEntry` tables in `.rodata` under
   `packages/runtime/c/`)—no fine-grained FFI wrapper layers or duplicate binary
   wire bridges.
2. **Opaque handles:** When Milestones 1–5 introduce native per-request and
   per-worker resources (timers, `AbortSignal`, streams,
   `Headers`/`Request`/`Response`, outbound `fetch`, VFS file handles,
   `node:sqlite` databases/statements), expose them via opaque generational IDs
   (`WebHandleTable`)—never raw pointers exposed to JS—and tear them down
   deterministically on stream/worker close.
3. **No direct OS access:** Workers have zero direct OS/net/FS syscalls; all
   external I/O (HTTP, outbound `fetch()`, persistent VFS storage for
   `fs_mounts`/`node:sqlite`, WebSockets, logs) flows exclusively through framed
   host↔worker IPC.
4. **Unified single-threaded Blood worker scheduler:** Inside each sandboxed
   worker, one Blood-owned `WorkerScheduler`
   (`packages/runtime/src/ipc/worker_scheduler.blood`) drives all timers and
   stream wall deadlines via `std.sys.TimerHeap` and dispatches all pending
   async completions via a single `WebHandleTable`-keyed `Continuation` table
   supporting both AOT LLVM coroutines (`JamAsyncResumeFn`) and QuickJS-NG
   Promises—preserving strict ECMAScript microtask turn-checkpoint draining
   (`JS_ExecutePendingJob`) on the worker's single `poll(2)` `ipc_fd` loop
   without OS threads (`std.tasks.PoolTasks` is disallowed under
   `seccomp-bpf`) or C-side linear polling arrays.

---

## Milestone 1 — Unified Blood Worker Scheduler, Timer Heap & Async Continuation Engine

- [ ] **Blood-owned timer & deadline scheduler via `std.sys.TimerHeap` + `WebHandleTable` (`packages/runtime/src/ipc/worker_scheduler.blood`, `packages/runtime/src/ipc/worker_loop.blood`, `packages/web/src/web_handles.blood`):**
  - Move timer scheduling, deadline tracking, and cancellation out of C (`JamQjsTimer timers[256]` linear arrays in `packages/runtime/c/qjs_adapter.c`) into a pure-Blood `WorkerScheduler` backed by Blood's zero-syscall indexed binary min-heap **`std.sys.TimerHeap`** ($O(\log N)$ arm/cancel/pop, $O(1)$ next-deadline peek) and **`WebHandleTable`** (`WebHandleKind.Timer`) for opaque generational handle IDs `(gen << 16) | slot_idx` and deterministic per-stream teardown.
  - Unify **both** JS timers (`setTimeout`, and subsequent `setInterval` / `AbortSignal.timeout`) **and** per-stream wall-clock deadlines on the same `std.sys.TimerHeap` (partitioning dense heap slot IDs between stream wall slots `0..64` and `WebHandleTable` timer slots `64..`) so `wl_compute_poll_timeout_ms` computes the `poll(2)` timeout in $O(1)$ without scanning 64 slots or polling C over FFI.
  - Reduce `packages/runtime/c/qjs_adapter.c` timer state to a thin callback payload table (`JSValue fn` + `args` keyed by opaque Blood handle ID), registering and cancelling deadlines through a narrow `@c_fn` / callback seam while keeping `poll(2)` on the worker's single `ipc_fd` (avoiding OS-threaded `std.tasks.PoolTasks` and multi-FD `std.sync.IoSlot`/`std.sys.Poller` syscalls outside the `seccomp-bpf` allowlist).
- [ ] **Unified `PendingOp` → `Continuation` dispatcher for AOT coroutines & QuickJS Promises (`packages/runtime/src/ipc/worker_scheduler.blood`, `packages/runtime/src/ipc/worker_loop.blood`, `packages/runtime/c/aot_abi.{h,c}`, `packages/runtime/c/zygote.{h,c}`, `packages/runtime/c/qjs_adapter.{h,c}`):**
  - Replace C's `JamPendingFetch pending_fetches[64]` linear polling array (`jam_worker_qjs_poll_settled`) and the synchronous-only AOT resume loop (`while (sc->ctx.has_pending)` in `packages/runtime/c/zygote.c`) with one Blood-owned `PendingOp` → `Continuation` table keyed by opaque generational `WebHandleTable` IDs (`WebHandleKind.Fetch`, `Timer`, and future `ByteStream` / WebSocket / VFS ops).
  - Support two continuation variants in the same table:
    - `Continuation.Qjs { cb_handle }` (settles QuickJS-NG `Promise` resolvers/rejecters or invokes timer callbacks), and
    - `Continuation.Aot { slot_idx, frame_ptr, resume_fn }` (suspends and resumes AOT LLVM coroutine frames across `poll(2)` turns via `JamAsyncResumeFn`).
  - Extend `JamHostApi` / `JamRequestCtx` (`packages/runtime/c/aot_abi.{h,c}`) so AOT `async` coroutines can suspend on a timer or host IPC op (`async_pending = 1`) and resume in a later `worker_process_loop` turn rather than bailing out to QuickJS-NG.
  - Preserve strict ECMAScript/HTML turn-checkpoint ordering: after each macrotask (IPC frame dispatch, due timer callback, or async op settlement), drain QuickJS microtasks (`JS_ExecutePendingJob`) completely before the next macrotask, attributing CPU budgets directly to the active continuation's owning `stream_id` (eliminating the `last_js_stream_id` heuristic).
  - Deterministically cancel and release all pending ops, timers, and AOT/QJS continuations for a `stream_id` from one owner table on `OP_STREAM_RESET`, timeout, OOM, or stream completion.
- [ ] **Unified `JamHostApi` clock seam (`packages/runtime/c/aot_abi.{h,c}`, `packages/runtime/c/os_shim.{h,c}`, `packages/runtime/src/ipc/worker_loop.blood`):**
  - Add monotonic and wall-clock entrypoints to `JamHostApi` (alongside the existing `fill_random`/`crypto_random_uuid` entropy seam) with Spectre timer coarsening for untrusted tenant code, shared by Blood's `std.sys.TimerHeap` and Milestone 2's Web timer/clock APIs.
- [ ] **Formal verification & C-shim reduction (`packages/runtime/src/ipc/worker_scheduler_tests.blood`, `packages/runtime/src/ffi/ffi.blood`):**
  - Model `WorkerSchedulerSm` (timer arm/cancel/fire, pending-op register/settle/cancel, deterministic per-stream teardown, and microtask checkpoint invariants) as a pure Blood state machine verified with `pkg/verify` (`verify.spec` exhaustive exploration + `verify.property` fuzzing).
  - Remove redundant per-tick C polling FFI symbols (`jam_worker_qjs_next_timer_ns`, `jam_worker_qjs_has_due_timer`, `jam_worker_qjs_poll_settled`) and linear timer/fetch arrays from `packages/runtime/c/qjs_adapter.{h,c}` and `packages/runtime/c/zygote.{h,c}`.

**Acceptance:** `pkg/verify` exhaustive and property specs pass for `WorkerSchedulerSm` (zero leaked timers or continuations on stream reset/timeout/OOM, earliest-deadline ordering, strict cross-stream isolation); `worker_loop_tests.blood`, `http_host_tests.blood`, `qjs_tests.blood`, and new tests covering >256 concurrent timers, AOT coroutine suspension/resumption across `poll(2)` turns, and deterministic stream cancellation pass under `make test` and `make test-san` (`--asan`/`--ubsan`) with zero `make check-c` warnings.

---

## Milestone 2 — Events, Abort, Timers, `console`, `structuredClone`, WebCrypto OKP & Core Node Shims

- [ ] `EventTarget`/`Event`, `AbortController`/`AbortSignal` (`abort`,
  `timeout`, `any`), `setInterval`/`clearInterval`, `queueMicrotask`,
  `performance.now()`, and rate-limited IPC `console` output, plus upgrading
  `setTimeout`/`clearTimeout` to full HTML spec-compliant timer semantics
  (nested-timer clamping, string/arg handling, interval rescheduling) on top of
  Milestone 1's Blood `WorkerScheduler` (`std.sys.TimerHeap` + `WebHandleTable`).
  - Wire `Date.now()`, `performance.now()`, `Math.random()`, and JS timer
    deadlines through Milestone 1's `JamHostApi` clock & entropy seam with
    Spectre timer coarsening for untrusted tenant code, and register
    `AbortSignal` / `AbortSignal.timeout()` directly on `WebHandleTable` +
    `WorkerScheduler`.
- [ ] `structuredClone` (native Blood fast path for primitives, typed arrays,
  and plain data + QuickJS-NG graph cloner for `Map`/`Set`/`RegExp`,
  `CryptoKey`, circular references, and `ArrayBuffer` transfer lists).
- [ ] **Complete v1 WebCrypto OKP curves (`Ed25519` / `X25519`):** implement
  `Ed25519` (`EdDSA` `sign`/`verify`/`generateKey`/`importKey`/`exportKey`) and
  `X25519` (`deriveBits`/`deriveKey`/`generateKey`/`importKey`/`exportKey`) in
  `packages/web`, `packages/runtime/c/crypto_shim.c`, and `web_crypto_qjs.c`.
- [ ] **Core Node shims (`node:events`, `node:util`):** provide `EventEmitter`
  (`node:events`) and `promisify`/`TextEncoder`/`TextDecoder`/`inspect`
  (`node:util`) alongside existing `Buffer` (`process.env` wires in Milestone 4;
  `node:sqlite` ships in Milestone 5).

**Acceptance:** Passes WPT `dom/events/`, `dom/abort/`,
`html/webappapis/timers/`, `html/webappapis/microtask-queuing/`,
`html/webappapis/structured-clone/` (Workers subset, unblocking
`url/historical.any.js`, all 13 `WebCryptoAPI/serialization/*` and
`WebCryptoAPI/sign_verify/ecdsa.https.any.js` entries in
`tools/wpt/manifest.json`), all `Ed25519`/`X25519` WebCrypto WPT tests in
`tools/wpt/manifest.json`, `console/`, and `node:events`/`node:util` tests.

---

## Milestone 3 — WHATWG Streams, Encoding Streams & Zero-Copy Streaming HTTP/1.1

- [ ] **Zero-copy span HTTP/1.1 & streaming chunked bodies (`packages/runtime/src/host/`):**
  - Implement [DESIGN.md §9.6 Phase 2](DESIGN.md#96-phased-implementation-plan):
    convert `parse_http1_request` to zero-copy byte spans (`HttpRequestSpans`)
    with Blood SIMD (`u8x16`) header scanning, add streaming
    `Transfer-Encoding: chunked` decoding/encoding coupled to IPC
    `WINDOW_UPDATE` backpressure, and extend `pkg/verify` `HttpConnSm`.
- [ ] Native Blood zero-copy byte-stream ring buffer & backpressure queue
  (backed by `WebHandleTable`), integrated with IPC `WINDOW_UPDATE` streaming
  bodies.
- [ ] WHATWG `ReadableStream`, `WritableStream`, `TransformStream`,
  `ByteLengthQueuingStrategy`, `CountQueuingStrategy` (custom user callbacks,
  `pipeTo`/`pipeThrough`, `tee()`, `Symbol.asyncIterator`, BYOB readers), plus
  `TextEncoderStream` and `TextDecoderStream`.

**Acceptance:** Passes zero-copy HTTP/1.1 chunked streaming tests, WPT
`streams/` and `encoding/streams/` (unblocking all 11 skipped entries in
`tools/wpt/manifest.json`), plus multiplexed SSE and large-body backpressure
tests.

---

## Milestone 4 — Fetch (`Headers`, `Request`, `Response`, `Blob`/`FormData`, `fetch()`), `env` & Lifecycle

- [ ] Spec-compliant native Blood `Headers`, `Request`, `Response`,
  `Blob`/`File`, and full `FormData` (replacing the minimal `FormData` and
  `Response` stubs, including `formData()` body parsing).
- [ ] SSRF-safe host egress proxy for outbound `fetch()` over framed IPC
  (`FETCH_*`), implementing
  [DESIGN.md §9.6 Phase 3](DESIGN.md#96-phased-implementation-plan):
  - Add OpenSSL 3 `libssl` linkage in `packages/runtime/package.blood` and
    stateless non-blocking `packages/runtime/c/tls_shim.{h,c}`, running outbound
    `fetch()` directly on the unified `kqueue`/`epoll` loop.
  - TLS termination, connection pooling, DNS resolution with IP pinning
    (anti-DNS-rebinding), `jam.json` `outbound` allow/deny policies and
    `ca_certs`, and strict SSRF blocking (loopback, RFC1918, IPv6
    link-local/ULA, `::ffff:127.0.0.1`, cloud metadata `169.254.169.254`, and
    unsafe 30x redirects).
- [ ] `ctx.waitUntil()` bounded post-response promise draining (before Tier-2
  arena reset) and tenant `env` wiring into `fetch(request, env, ctx)` and
  `process.env` (using the `jam.json` `env` map, with `TENANT_ID`
  defaulting to the worker key name).

**Acceptance:** Passes WPT `fetch/api/{headers,request,response,basic,redirect,abort}/`
and `url/urlencoded-parser.any.js`; adversarial tests confirm SSRF targets,
redirects, and `outbound` allow/deny rules are enforced (including `ca_certs`),
streaming `fetch()` enforces backpressure and survives beyond CPU-time budgets,
`fetch(req, env, ctx)` and `process.env` are tenant-isolated, and
`ctx.waitUntil()` drains cleanly.

---

## Milestone 5 — Worker VFS, `node:sqlite`, WebSockets & Edge Hardening

- [ ] **Per-worker Virtual File System (VFS) & `node:sqlite` (`packages/runtime/src/host/`, `packages/runtime/src/ipc/`, `packages/runtime/c/`):**
  - Implement a per-worker Virtual File System (VFS) with an in-worker in-memory
    VFS (`:memory:` and ephemeral scratch files) plus host-proxied persistent
    tenant-scoped mounts configured via `jam.json` `fs_mounts` over framed
    `VFS_*` IPC (`VFS_OPEN`, `VFS_READ`, `VFS_WRITE`, `VFS_SYNC`,
    `VFS_TRUNCATE`, `VFS_STAT`, `VFS_LOCK`, `VFS_UNLINK`, `VFS_CLOSE`),
    enforcing host-side symlink confinement, path normalization, and per-tenant
    storage quotas with zero direct OS filesystem syscalls in the worker.
  - Ship `node:sqlite` (`DatabaseSync`, `StatementSync`, prepared statements,
    parameter binding, transactions) built on a custom `sqlite3_vfs` adapter
    routed exclusively through the worker's VFS (both `:memory:` and `fs_mounts`
    paths) with deterministic handle teardown via `WebHandleTable`.
- [ ] **WebSockets, radix router & supervisor hardening (`packages/runtime/src/host/`):**
  - Implement [DESIGN.md §9.6 Phase 4](DESIGN.md#96-phased-implementation-plan):
    pure-Blood RFC 6455 WebSocket upgrade/framing engine (word-wide/SIMD
    unmasking, corked writes, backpressure watermarks, single-format pub/sub
    fan-out) wired to worker JS `WebSocket` API over `WS_*` IPC frames, plus a
    radix `HttpRouter` for host/path/tenant routing.
  - Harden behind standard edge proxies (Envoy/Caddy/Pingora) with
    `trusted_proxies`, health checks, and graceful request draining.
  - Build on the sticky pool supervisor with crash-loop backoff,
    zero-downtime artifact swaps, and `SIGHUP` reload.
  - Deploy and gate CI on real-world WinterCG apps (**Hono**, **Zod**,
    **`jose`** including `EdDSA`, **React SSR**, and a **`node:sqlite`/VFS
    worker**) running on the hybrid runtime + native Blood Web APIs behind the
    pool supervisor.
- [ ] **Supply-chain hardening, DX & fuzzing:**
  - Sign verified `JAM1` artifacts at build time (`sign_jam_artifact`), expose
    `jam verify <worker.jam>` on the CLI, and verify Ed25519 signatures
    (`verify_worker_artifact_signed`) in the host before spawn.
  - Add `jam dev` watch/reload (`-O0`/`-O1`), lightweight runtime metrics
    (cold starts, active workers, RSS/PSS, preemptions/OOMs), and continuous
    fuzzing of the IPC decoder, VFS IPC codec, `JAM1` linker/verifier, and
    bundler.

**Acceptance:** Hono + Zod + `jose` (including `EdDSA`) + React SSR +
`node:sqlite`/VFS worker deploy, pass Ed25519 + binary verification, and run
behind the pool supervisor; adversarial tests verify VFS path-traversal
confinement and storage quotas with zero worker FS syscalls; WebSocket echo and
backpressure tests pass; a 500-tenant scale-to-zero / LRU eviction /
crash-recovery test holds `< 5 ms` cold revival; fuzzers run clean under
`--asan`/`--ubsan`.

---

## Milestone 6 — Live Linux Kernel Isolation, Build Sandbox & Production Soak

- [ ] **Complete Linux zero-FS lockdown & live kernel adversarial tests
  (`packages/runtime/c/sandbox_linux.c`):**
  - Add empty read-only root (`CLONE_NEWNS` + `pivot_root`) before mapping the
    anonymous sealed-`memfd` `.jam` (`JAM1`) image so workers have zero
    filesystem visibility.
  - Gate Linux CI (`linux-x64`, `linux-arm64`) on live kernel adversarial tests
    confirming forbidden syscalls (`openat`, `socket`, `connect`, `fork`,
    `clone`, `execve`) terminate with `SIGSYS`, VFS/`node:sqlite` workers run
    cleanly under zero-FS `pivot_root` + `seccomp-bpf` lockdown, and live
    `cgroups v2` (`memory.max`, `cpu.max`, `pids.max`) enforce hard caps.
- [ ] **Ephemeral network-less Linux deploy build sandbox:**
  - Run untrusted `jam build` (`jam_ts` + bundler + `clang`) inside an isolated,
    network-less Linux sandbox (Bubblewrap/nsjail) with strict wall-clock, RAM,
    disk, and artifact-size caps.
- [ ] **Linux density, soak & comparative benchmarks:**
  - Measure real `smaps_rollup` PSS across 1,000+ live workers to verify
    **>3,000 workers/GiB** density.
  - Run a 24-hour multi-tenant Linux soak test verifying flat RSS, zero FD
    leaks, and zero zombie processes, plus reproducible Linux benchmarks against
    Bun AOT, QuickJS-NG, and `workerd`.

**Acceptance:** Linux `x86_64` & `aarch64` CI passes live `SIGSYS`,
`pivot_root`, `cgroups v2`, VFS/`node:sqlite`, and sandboxed build tests;
`smaps_rollup` PSS exceeds 3,000 workers/GiB; 24-hour soak holds flat RSS with
zero leaks.

---

## Milestone 7 — AOT LLVM Compiler Depth & Typed Specialization

- [ ] **Per-function hybrid AOT (`packages/compiler/`):**
  - Demote individual unsupported functions to QuickJS-NG instead of bailing out
    the entire worker, compiling AOT-eligible functions and `fetch` handlers to
    native LLVM IR while interoperating cleanly with QuickJS-NG for dynamic JS
    (`eval`, `with`, `Proxy`, dynamic prototypes, untyped CJS).
- [ ] **SSA-based analysis & typed lowering (`packages/compiler/src/ir/`, `packages/compiler/src/llvm/`):**
  - Build type propagation/narrowing, closed-world object shape layouts, and
    conservative escape analysis directly on typed SSA IR with live codegen
    consumers (no unwired AST-span passes).
  - Lower fixed-layout classes/objects, `Array<T>`/`Uint8Array`,
    `for`/`for..of`, template strings, captured closures, `try/catch/finally`,
    `switch`, and `async`/`await` over host IPC `fetch()` / VFS / async runtime
    promises.
- [ ] **Direct native Web API fast paths in LLVM IR:**
  - Emit direct `@c_fn` / `JamHostApi` calls into `packages/web` (`URL`,
    `Headers`, `TextEncoder`/`TextDecoder`, `Response`, known-shape
    `JSON.stringify`) to bypass QuickJS boxing on hot request paths.

**Acceptance:** Differential tests against QuickJS-NG pass with zero UB across
**Hono**, **Zod**, **`jose`**, and **React SSR** (clean under
`--asan`/`--ubsan`), and profiling confirms measurable throughput improvements
over hybrid QuickJS-NG execution on typed hot paths.
