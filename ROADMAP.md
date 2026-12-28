# Jam Roadmap

**Goal:** A small, fast, secure, standards-compliant web runtime—Blood-first AOT
LLVM IR + QuickJS-NG fallback inside zygote-forked process sandboxes. See
[docs/architecture.md](docs/architecture.md) for system design and
[AGENTS.md](AGENTS.md) for language-boundary and verification guardrails.

## Shared Invariants for Remaining Work

1. **Blood-first dual bindings:** Core Web APIs live in pure Blood
   (`packages/web`, CoW-clean with no mutable global caches, owning untrusted
   parsing, state machines, codecs, and resource ownership) and export typed
   `@c_fn` C-ABI entrypoints shared directly by pure-AOT LLVM workers
   (`JamHostApi`) and thin, declarative QuickJS-NG C bindings
   (`JSCFunctionListEntry` tables in `.rodata` under `packages/runtime/c/`)—no
   fine-grained FFI ping-pong trampolines or duplicate binary wire bridges.
2. **Opaque handles:** Once Milestones 2–5 introduce handle-backed native
   per-request resources (`CryptoKey`, timers, `AbortSignal`, streams,
   `Headers`/`Request`/`Response`, outbound `fetch`), they use generational IDs
   in `WebHandleTable`—never raw pointers exposed to JS—and tear down
   deterministically on stream close. (Avoid allocating an unused handle table
   before those resources exist.)
3. **Zero ambient authority:** All clocks, randomness, and external I/O flow
   exclusively through `JamHostApi` (`clock_now_ns`, `clock_epoch_ms`,
   `fill_random`) and framed host↔worker IPC—zero direct worker OS/net/FS
   syscalls.

---

## Milestone 1 — Codebase Cleanup & Native Web Binding Simplification

- [ ] **Native Web binding simplification (`packages/web/`, `packages/runtime/c/`, `packages/runtime/src/web/`):**
  - Export direct, typed `@c_fn` C-ABI entrypoints from pure Blood
    (`packages/web`) for `URL`, `URLSearchParams`, `TextEncoder`, `TextDecoder`,
    `atob`/`btoa`, `FormData`, `DOMException`, and `Buffer`.
  - Replace the 2,958-LOC integer-handle trampoline VM
    (`packages/runtime/c/web_qjs.{h,c}`, `packages/runtime/src/web/web_js.blood`,
    `packages/runtime/src/web/web_native.blood`) with thin, declarative
    QuickJS-NG C bindings (`JSCFunctionListEntry` tables in `.rodata` +
    `JS_GetOpaque2`, zero untrusted parsing in C, 1 C→Blood call per mutating
    operation, and 0 crossings for cached property getters).
  - Delete the dead binary wire-protocol bridge
    (`packages/runtime/c/web_bridge.{h,c}`,
    `packages/runtime/src/web/web_bridge.blood`,
    `packages/web/src/web_opcodes.blood`, `scripts/check_web_opcodes.py`, and
    `make check-web-opcodes`), and remove the inaccurate native `JSON` global
    claim (`web_json_canonicalize` in `packages/web/src/web_json_buffer.blood`,
    `README.md`, `docs/architecture.md`) where QuickJS-NG's built-in `JSON` is
    used.
- [ ] **Remove orphaned forward-compatibility seams & dead runtime/ABI plumbing (`packages/runtime/`, `packages/compiler/`, `packages/web/`):**
  - Remove the unallocated per-worker `WebHandleTable` wiring
    (`packages/web/src/web_handles*.blood`,
    `packages/runtime/src/ipc/worker_loop.blood`, `JamRequestCtx.web_handles`)
    until Milestones 2–5 add handle-backed resources.
  - Remove unused `JamHostApi` slots (`web_call`, `clock_now_ns`,
    `clock_epoch_ms`, `fill_random`) until emitted/wired by the compiler, and
    drop the unused `JamWorkerDescriptor.artifact_hash[32]` field along with the
    duplicate hand-rolled `sha256_bytes` in
    `packages/compiler/src/llvm/emit.blood` (`JAM1` already computes and
    verifies its header SHA-256 via `std.crypto.Sha256` in `jam_linker.blood`).
  - Remove dead `so_path` serialization across zygote spawn IPC
    (`packages/runtime/src/ipc/{zygote,worker_loop}.blood`,
    `packages/runtime/src/ffi/ffi.blood`, `packages/runtime/c/zygote.{h,c}`).
  - Remove dead production helpers only called by tests
    (`is_safe_npm_pkg_spec` / `safe_npm_install_args` in
    `packages/runtime/src/security/build_guard.blood`, smoke wrappers in
    `packages/runtime/src/qjs.blood`, and `jam_qjs_test_req_*` test harness
    exports in `packages/runtime/c/qjs_adapter.c` / `ffi.blood`).
  - Clean up stale `.so`/`dlopen`/historical-milestone references
    (`compile_ll_to_shared` in `packages/runtime/src/build/build.blood`,
    `.so`/`.dylib` temp paths and `dlopen` comments in tests, and obsolete
    `Milestone *` comments in `aot_abi.h`, `qjs_adapter.{h,c}`, and
    `emit.blood`).
- [ ] **Trim unused `packages/ts` helpers & delete unwired compiler analysis (`packages/ts/`, `packages/compiler/`):**
  - Keep `jam_ts` self-contained in `packages/ts/` with full 13,213-fixture
    TypeScript 7.1.2 (`tsgo`) parity intact (`tools/ts_conformance/`, `jsdoc*`,
    `expando`/`commonjs`, and `trace.blood` untouched), and delete only the
    genuinely unused, non-oracle modules (~3,130 LOC): the unused AST
    query/visitor library (`packages/ts/src/syntax/query.blood`,
    `packages/ts/src/syntax/query_tests.blood`) and unused Source Map v3
    encoder/decoder (`packages/ts/src/emit/source_map_decode.blood`,
    `packages/ts/src/emit/source_map.blood`,
    `packages/ts/src/emit/source_map_tests.blood`).
  - Delete the unwired AST-span analysis passes
    (`packages/compiler/src/analysis/fixpoint.blood`,
    `packages/compiler/src/analysis/types.blood`, and their tests), keeping only
    minimal `offset_to_line_col` and annotation helpers in `lower.blood`
    alongside the working `JAM1` linker, verifier, bundler, and minimal AOT
    vertical slice—deferring real SSA-based compiler analyses until Milestone 8.

**Acceptance:** `make test`, `make test-san` (`--asan` / `--ubsan`),
`make wpt`, and `make ts-upstream` pass with zero leaks and full WPT/TS
conformance parity (`atob`, `encoding`, `url`, `urlsearchparams`, and the
13,213-fixture TypeScript 7.1.2 corpus); `scripts/check_c.sh` passes with
updated allowlist and zero warnings/analyzer findings; net repo LOC drops
substantially with zero dead `web_bridge`, unused ABI/IPC plumbing, or
trampoline FFI ping-pong remaining.

---

## Milestone 2 — WebCrypto (`crypto` & `SubtleCrypto`)

- [ ] Native Blood WebCrypto core (`packages/web`) backed by BoringSSL/OpenSSL
  via a minimal stateless shim in `packages/runtime/c/`:
  - `crypto.getRandomValues` and `crypto.randomUUID` (via `JamHostApi.fill_random`).
  - `crypto.subtle`: `digest`, `sign`/`verify`, `encrypt`/`decrypt`,
    `generateKey`, `importKey`/`exportKey` (raw/JWK/SPKI/PKCS8), and
    `deriveBits`/`deriveKey` for SHA-256/384/512, HMAC, AES-GCM/CBC/CTR,
    RSA-PSS/RSASSA-PKCS1-v1_5/RSA-OAEP, ECDSA/ECDH (P-256/P-384), HKDF, and
    PBKDF2 (`CryptoKey` stored in `WebHandleTable`).
- [ ] Pure-AOT (`JamHostApi`) and lazy QuickJS-NG `globalThis.crypto` bindings.

**Acceptance:** Passes WPT `WebCryptoAPI/` suites (registered in
`tools/wpt/manifest.json`) in standalone Blood and inside `jam` (pure-AOT +
hybrid), clean under `--asan`/`--ubsan`.

---

## Milestone 3 — Events, Abort, Timers, `console` & `structuredClone`

- [ ] `EventTarget`/`Event`, `AbortController`/`AbortSignal` (`abort`,
  `timeout`, `any`), `setTimeout`/`clearTimeout`, `setInterval`/`clearInterval`,
  `queueMicrotask`, `performance.now()`, and rate-limited IPC `console` output.
  - Wire `Date.now()`, `performance.now()`, `Math.random()`, and timer deadlines
    through `JamHostApi`'s clock/entropy seam with Spectre timer coarsening for
    untrusted tenant code.
  - Drive active timers and `AbortSignal` registrations via `WebHandleTable` on
    the worker `poll(2)` loop.
- [ ] `structuredClone` (native Blood fast path for primitives, typed arrays,
  and plain data + QuickJS-NG graph cloner for `Map`/`Set`/`RegExp`, circular
  references, and `ArrayBuffer` transfer lists).

**Acceptance:** Passes WPT `dom/events/`, `dom/abort/`,
`html/webappapis/timers/`, `html/webappapis/microtask-queuing/`,
`html/webappapis/structured-clone/` (Workers subset, unblocking
`url/historical.any.js`), and `console/`.

---

## Milestone 4 — WHATWG Streams & Encoding Streams

- [ ] Native Blood zero-copy byte-stream ring buffer & backpressure queue
  (backed by `WebHandleTable`), integrated with IPC `WINDOW_UPDATE` streaming
  bodies.
- [ ] WHATWG `ReadableStream`, `WritableStream`, `TransformStream`,
  `ByteLengthQueuingStrategy`, `CountQueuingStrategy` (custom user callbacks,
  `pipeTo`/`pipeThrough`, `tee()`, `Symbol.asyncIterator`, BYOB readers), plus
  `TextEncoderStream` and `TextDecoderStream`.

**Acceptance:** Passes WPT `streams/` and `encoding/streams/` (unblocking all
11 skipped entries in `tools/wpt/manifest.json`), plus multiplexed SSE and
large-body backpressure tests.

---

## Milestone 5 — Fetch (`Headers`, `Request`, `Response`, `Blob`/`FormData`, `fetch()`) & Lifecycle

- [ ] Spec-compliant native Blood `Headers`, `Request`, `Response`,
  `Blob`/`File`, and full `FormData` (replacing the minimal `FormData` and
  `Response` stubs, including `formData()` body parsing).
- [ ] SSRF-safe host egress proxy for outbound `fetch()` over framed IPC
  (built on the unified Blood-owned `kqueue`/`epoll` + non-blocking TLS
  networking engine in [docs/architecture.md §9](docs/architecture.md#9-host-networking-engine-blood-owned-io-zero-copy-buffering--tls)):
  - TLS termination, connection pooling, DNS resolution with IP pinning
    (anti-DNS-rebinding), configurable allow/deny policies, and strict SSRF
    blocking (loopback, RFC1918, IPv6 link-local/ULA, `::ffff:127.0.0.1`,
    cloud metadata `169.254.169.254`, and unsafe 30x redirects).
- [ ] `ctx.waitUntil()` bounded post-response promise draining (before Tier-2
  arena reset) and minimal capability-scoped `env` (secrets/config + generic
  IPC binding hook).

**Acceptance:** Passes WPT `fetch/api/{headers,request,response,basic,redirect,abort}/`
and `url/urlencoded-parser.any.js`; adversarial tests confirm SSRF targets and
redirects are blocked, streaming `fetch()` enforces backpressure and survives
beyond CPU-time budgets, and `ctx.waitUntil()` drains cleanly.

---

## Milestone 6 — Multi-Tenant Supervisor, Host Networking & Hardening

- [ ] **Multi-tenant router & worker pool supervisor (`packages/runtime/src/host/`):**
  - Upgrade the host proxy to the Blood-owned `kqueue`/`epoll` + shared
    `rx`/`tx` cork buffer + zero-copy span HTTP/1.1 + WebSocket engine
    ([docs/architecture.md §9](docs/architecture.md#9-host-networking-engine-blood-owned-io-zero-copy-buffering--tls))
    and route HTTP by `Host`/path/tenant behind standard edge proxies
    (Envoy/Caddy/Pingora) with health checks and graceful request draining.
  - Scale-to-zero zygote spawning, warm worker reuse, per-tenant concurrency
    limits, LRU idle eviction under host memory pressure, crash-loop backoff,
    and zero-downtime artifact swaps.
  - Deploy and gate CI on real-world WinterCG apps (**Hono**, **Zod**,
    **`jose`**, **React SSR**) running on the hybrid runtime + native Blood Web
    APIs behind the pool supervisor.
- [ ] **Supply-chain hardening, DX & fuzzing:**
  - Sign verified `JAM1` artifacts at build time (`sign_jam_artifact`), expose
    `jam verify <worker.jam>` on the CLI, and verify Ed25519 signatures
    (`verify_worker_artifact_signed`) in the host before spawn.
  - Add `jam dev` watch/reload (`-O0`/`-O1`), minimal `jam.json` config,
    lightweight runtime metrics (cold starts, active workers, RSS/PSS,
    preemptions/OOMs), and continuous fuzzing of the IPC decoder, `JAM1`
    linker/verifier, and bundler.

**Acceptance:** Hono + Zod + `jose` + React SSR deploy, pass Ed25519 + binary
verification, and run behind the pool supervisor; a 500-tenant scale-to-zero /
LRU eviction / crash-recovery test holds `< 5 ms` cold revival; fuzzers run
clean under `--asan`/`--ubsan`.

---

## Milestone 7 — Live Linux Kernel Isolation, Build Sandbox & Production Soak

- [ ] **Complete Linux zero-FS lockdown & live kernel adversarial tests
  (`packages/runtime/c/sandbox_linux.c`):**
  - Add empty read-only root (`CLONE_NEWNS` + `pivot_root`) before mapping the
    anonymous sealed-`memfd` `.jam` (`JAM1`) image so workers have zero
    filesystem visibility.
  - Gate Linux CI (`linux-x64`, `linux-arm64`) on live kernel adversarial tests
    confirming forbidden syscalls (`openat`, `socket`, `connect`, `fork`,
    `clone`, `execve`) terminate with `SIGSYS`, and live `cgroups v2`
    (`memory.max`, `cpu.max`, `pids.max`) enforce hard caps.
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
`pivot_root`, `cgroups v2`, and sandboxed build tests; `smaps_rollup` PSS
exceeds 3,000 workers/GiB; 24-hour soak holds flat RSS with zero leaks.

---

## Milestone 8 — AOT LLVM Compiler Depth & Typed Specialization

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
    `switch`, and `async`/`await` over host IPC `fetch()`/KV/SQL promises.
- [ ] **Direct native Web API fast paths in LLVM IR:**
  - Emit direct `@c_fn` / `JamHostApi` calls into `packages/web` (`URL`,
    `Headers`, `TextEncoder`/`TextDecoder`, `Response`, known-shape
    `JSON.stringify`) to bypass QuickJS boxing on hot request paths.

**Acceptance:** Differential tests against QuickJS-NG pass with zero UB across
**Hono**, **Zod**, **`jose`**, and **React SSR** (clean under
`--asan`/`--ubsan`), and profiling confirms measurable throughput improvements
over hybrid QuickJS-NG execution on typed hot paths.
