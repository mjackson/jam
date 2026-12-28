# Jam Roadmap

**Goal:** Zero-JIT, isolated JavaScript workers in under 1ms—packing thousands
of OS-sandboxed TypeScript and JavaScript workers onto a single machine via
Blood-first AOT LLVM compilation with a QuickJS-NG fallback. See
[DESIGN.md](DESIGN.md) for system design and
[AGENTS.md](AGENTS.md) for language-boundary and verification guardrails.

## Shared Invariants for Remaining Work

1. **Blood-first dual bindings:** Core Web APIs live in pure Blood
   (`packages/web`, CoW-clean with no mutable global caches, owning untrusted
   parsing, state machines, codecs, and resource ownership) and export typed
   `@c_fn` C-ABI entrypoints shared directly by pure-AOT LLVM workers
   (`JamHostApi`) and thin, declarative QuickJS-NG C bindings
   (`JSCFunctionListEntry` tables in `.rodata` under `packages/runtime/c/`)—no
   fine-grained FFI ping-pong trampolines or duplicate binary wire bridges.
2. **Opaque handles:** When Milestones 2–5 introduce native per-request and
   per-worker resources (timers, `AbortSignal`, streams,
   `Headers`/`Request`/`Response`, outbound `fetch`, VFS file handles,
   `node:sqlite` databases/statements), expose them via opaque generational IDs
   (`WebHandleTable`)—never raw pointers exposed to JS—and tear them down
   deterministically on stream/worker close.
3. **Zero ambient authority:** Workers have zero direct OS/net/FS syscalls; all
   external I/O (HTTP, outbound `fetch()`, persistent VFS storage for
   `fs_mounts`/`node:sqlite`, WebSockets, logs) flows exclusively through framed
   host↔worker IPC.

---

## Milestone 1 — Host Event Loop (`kqueue`/`epoll`), `jam.json`, Multi-Tenant Routing & Sticky Worker Pool

- [ ] **Pull-based `kqueue`/`epoll` host engine & zero-copy buffers (`packages/runtime/c/os_shim.{h,c}`, `packages/runtime/src/host/`):**
  - Implement [DESIGN.md §9.6 Phase 1](DESIGN.md#96-phased-implementation-plan): stateless pull-based `jam_os_ev_*` (`kqueue` on macOS, `epoll` on Linux), `SO_REUSEPORT`, `TCP_NODELAY`, and generational `ConnToken` slots replacing the 64-client `poll(2)` loop.
  - Adopt shared per-loop `rx` scratch (64 KiB) and `tx` cork (16–64 KiB) buffers (spilling to per-connection buffers only on partial read / `EAGAIN`), 1-second cached `Date:` header, and 1-second coarse idle-connection sweep timers.
  - Multiplex listener FDs, inbound client sockets, and all active worker `ipc_fd`s on the unified `ev_fd`.
- [ ] **JSONC `jam.json` parser, strict schema & CLI integration (`packages/runtime/src/config/`, `packages/cli/src/main.blood`):**
  - Parse JSONC (`//` and `/* */` comments, trailing commas) with `snake_case` keys, human-readable byte sizes (`"16mb"`, `b`/`kb`/`mb`/`gb`) and durations (`"50ms"`, `"30s"`, `us`/`ms`/`s`/`m`/`h`), and fail-fast unknown-key rejection.
  - Support both single-worker (`"main"`) and multi-worker (`"workers": { "<name>": { ... } }`) shapes (mutually exclusive). Allow `"main"` to point to `.ts`/`.js` sources (compiled automatically on demand by `jam serve` via `clang`, or prebuilt via `jam build`) or prebuilt `.jam` artifacts (which `jam serve` runs with zero external toolchain).
  - Support top-level defaults inherited and overridable per worker: `host` (`"127.0.0.1"`), `port` (`8787`), `max_memory` (`"16mb"`, auto-deriving QuickJS heap cap, OS limit, and per-request bump arena cap `min(max_memory / 2, 8mb)`), `max_cpu` (`"50ms"`, tightening the legacy `5s` prototype default), `max_wall_time` (`"15s"`), `max_response` (`"4mb"`), `max_workers` (`64`), `max_workers_per_tenant` (`8`, `0` = elastic up to `max_workers`), `max_concurrent_requests` (`16`, capped at `64`), `idle_timeout` (`"30s"`, `0` = disable age eviction), `max_connections`, and `env` (plain string map merged over top-level `env`, with `TENANT_ID` defaulting to the worker key name; runtime JS `fetch(request, env, ctx)` / `process.env` exposure wired in Milestone 4). Reject unimplemented security/networking fields (`outbound`, `fs_mounts`, `trusted_proxies`, `ca_certs`) until enforced in Milestones 4–5.
  - Update `jam serve` to auto-discover `./jam.json` with zero args, accept `jam serve <path/to/jam.json>` or `jam serve <worker.jam>`, and allow CLI flags (`--host`, `--port`, `--max-workers`, `--max-workers-per-tenant`, `--max-concurrent-requests`, `--max-memory`, `--max-cpu`, `--max-wall-time`, `--idle-timeout`, `--max-connections`) to override `jam.json`.
- [ ] **Multi-tenant `Host` & path-prefix router (`packages/runtime/src/host/`):**
  - Route incoming HTTP requests by per-worker `domains` (exact hostname, `*.example.com` suffix wildcard, `*`) and/or `path_prefix` with exact-host / longest-prefix precedence and an optional `default` fallback worker.
  - Preserve the original request path by default with an optional `strip_prefix: true` flag per worker.
- [ ] **Sticky per-tenant worker pool & enforced runtime limits (`packages/runtime/src/host/`, `packages/runtime/src/ipc/zygote.blood`, `packages/runtime/c/os_shim.c`):**
  - Scale-to-zero zygote spawning with O(1) sticky per-tenant warm worker buckets (never shared across tenants): reuse a warm worker up to `max_concurrent_requests` before scaling out to a new process up to `max_workers_per_tenant`.
  - Fair eviction when `max_workers` is reached: protect each tenant's single warm worker by evicting duplicate idle workers from multi-worker tenants before global LRU eviction, never allowing a tenant with live workers to evict sibling tenants; reap idle workers after `idle_timeout` and recover cleanly from worker crashes.
  - Enforce configured `host` bind address, `OP_SET_LIMITS` (`qjs_mem_limit_kb`, derived `arena_max_kb`), per-request `max_cpu`/`max_wall_time`, and `max_response` limits end-to-end.

**Acceptance:** Unit and `pkg/verify` state-machine tests verify generational `ConnToken` slots, the `kqueue`/`epoll` host loop, JSONC/schema validation (including unknown-key rejection), `Host`/path-prefix routing precedence, sticky per-tenant pooling, concurrency-driven scale-out, and duplicate-first LRU eviction; end-to-end `jam serve jam.json` tests verify multi-tenant routing, `.ts`/`.js` & `.jam` loading, CLI flag overrides, idle reaping, and enforced `max_memory`/`max_cpu`/`max_wall_time` limits; clean under `make test` and `make test-san`.

---

## Milestone 2 — Events, Abort, Timers, `console`, `structuredClone`, WebCrypto OKP & Core Node Shims

- [ ] `EventTarget`/`Event`, `AbortController`/`AbortSignal` (`abort`,
  `timeout`, `any`), `setInterval`/`clearInterval`, `queueMicrotask`,
  `performance.now()`, and rate-limited IPC `console` output, plus upgrading
  the existing minimal `setTimeout`/`clearTimeout` in
  `packages/runtime/c/qjs_adapter.c` to full spec-compliant timer semantics.
  - Add a clock entrypoint to `JamHostApi` alongside the existing
    `fill_random`/`crypto_random_uuid` entropy seam, and wire `Date.now()`,
    `performance.now()`, `Math.random()`, and timer deadlines through it with
    Spectre timer coarsening for untrusted tenant code.
  - Drive active timers and `AbortSignal` registrations via `WebHandleTable` on
    the worker `poll(2)` loop.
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
    `fetch()` directly on Milestone 1's unified `kqueue`/`epoll` loop.
  - TLS termination, connection pooling, DNS resolution with IP pinning
    (anti-DNS-rebinding), `jam.json` `outbound` allow/deny policies and
    `ca_certs`, and strict SSRF blocking (loopback, RFC1918, IPv6
    link-local/ULA, `::ffff:127.0.0.1`, cloud metadata `169.254.169.254`, and
    unsafe 30x redirects).
- [ ] `ctx.waitUntil()` bounded post-response promise draining (before Tier-2
  arena reset) and tenant `env` wiring into `fetch(request, env, ctx)` and
  `process.env` (using Milestone 1's `jam.json` `env` map, with `TENANT_ID`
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
  - Build on Milestone 1's sticky pool supervisor with crash-loop backoff,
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
