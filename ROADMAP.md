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
2. **Opaque handles:** When Milestones 2–4 introduce native per-request and
   per-worker resources (streams,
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

## Milestone 1 — WHATWG Streams, Encoding Streams & Zero-Copy Streaming HTTP/1.1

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

## Milestone 2 — Fetch (`Headers`, `Request`, `Response`, `Blob`/`FormData`, `fetch()`), `env` & Lifecycle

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

## Milestone 3 — Worker VFS, `node:sqlite`, WebSockets & Edge Hardening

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

## Milestone 4 — Live Linux Kernel Isolation, Build Sandbox & Production Soak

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

## Milestone 5 — AOT LLVM Compiler Depth & Typed Specialization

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

---

## Milestone 6 — Native Edge Host: Automatic TLS, Static Assets, Compression & Declarative Rules

- [ ] **Caddy-style inbound TLS termination & automatic HTTPS (`packages/runtime/src/host/`, `packages/runtime/c/tls_shim.{h,c}`, `packages/runtime/c/crypto_shim.{h,c}`, `packages/runtime/src/config/`):**
  - Reuse Milestone 2's stateless non-blocking `tls_shim.{h,c}` (`libssl`) on the
    unified `kqueue`/`epoll` loop for inbound HTTPS/WSS termination (TLS 1.2
    minimum, TLS 1.3 preferred, SNI dispatch, ALPN `http/1.1` and
    `acme-tls/1`).
  - Support manual PEM `cert`/`key` configuration (global and per-host SNI) with
    zero-downtime `SIGHUP` hot-reload; manual certs override automatic TLS.
  - Build a pure-Blood RFC 8555 ACME client (Let's Encrypt and configurable ACME
    directory/staging URLs) using `libcrypto` (`crypto_shim.c`) for JWS/CSR
    generation and the host's outbound HTTPS loop: automatic HTTPS for
    configured public hostnames (binding `:443` + `:80` for HTTP-01 and
    automatic `308 Permanent Redirect` HTTP→HTTPS), both HTTP-01
    (`/.well-known/acme-challenge/*`) and TLS-ALPN-01 (`acme-tls/1`)
    challenges, background renewal (~2/3 lifetime) with atomic locked disk
    storage (`tls.storage`), automatic local self-signed/internal-CA certs for
    dev hosts (`localhost`, `*.localhost`, IP literals, `.internal`), and opt-in
    on-demand TLS for custom/wildcard domains strictly gated by an allowlist /
    `ask` verifier and rate limiter.
- [ ] **Native static file serving — disk directories & embedded `.jam` assets (`packages/runtime/src/host/`, `packages/compiler/src/security/`, `packages/runtime/src/ipc/`, `packages/runtime/src/config/`):**
  - Support both worker-attached `assets` (assets-first by default so static hits
    never wake or invoke JS, with fallthrough to the worker on miss, optional
    `run_worker_first` patterns, and configurable SPA fallback) and standalone
    static-only routes with no `"main"` worker.
  - Disk-backed host serving with strict `openat`/`O_NOFOLLOW` symlink and
    path-traversal confinement, MIME detection, `ETag`/`Last-Modified`,
    conditional `304 Not Modified`, `HEAD`, `Range`/`206 Partial Content`/`416`,
    directory index (`index.html`), pre-indexed metadata + bounded in-memory
    LRU hot cache for small files, and streaming / zero-copy transfer
    (`sendfile` on plaintext, corked chunked TLS writes on HTTPS) for large
    files.
  - Optional embedded asset bundles inside `.jam` (`JAM1`) artifacts via a
    verified read-only `.jam_assets` section (with optional build-time
    pre-compressed `.zst`/`.br`/`.gz` variants, covered by SHA-256 + Ed25519
    signature) mapped read-only by the host so single-file `.jam` deploys serve
    assets directly from host `mmap` with zero disk I/O and zero JS execution.
  - Optional programmatic worker access via `env.ASSETS.fetch(request)` over
    framed host↔worker IPC (zero worker filesystem syscalls) for auth-gated
    assets, custom headers, or SSR fallback.
- [ ] **Native response compression (`packages/runtime/src/host/`, `packages/runtime/c/compress_shim.{h,c}`, `packages/runtime/package.blood`, `scripts/check_c.py`):**
  - Pure-Blood RFC 9110 `Accept-Encoding` negotiation (`zstd > br > gzip`,
    q-values, `Vary: Accept-Encoding`) and zero-CPU serving of pre-compressed
    `.zst`/`.br`/`.gz` static files (disk and embedded `.jam` assets).
  - Thin stateless allowlisted `packages/runtime/c/compress_shim.{h,c}` wrapping
    streaming `libzstd`/`libbrotli`/`zlib` encoders with bounded output buffers
    composed with `shared_cork` and chunked HTTP/1.1 streaming, automatically
    skipping tiny bodies (below threshold, e.g. 1 KiB), already-encoded
    responses, `Cache-Control: no-transform`, `Range`/`206` responses, and
    non-compressible MIME types.
- [ ] **Declarative redirects, rewrites, headers & host-handled CORS (`packages/runtime/src/host/`, `packages/runtime/src/config/`):**
  - Pure `jam.json` rules using deterministic radix/segment patterns (exact,
    `:param`, `/*` splat — zero regex / zero ReDoS): `301`/`302`/`307`/`308`
    redirects, bounded internal path rewrites, route-scoped response/security
    header set/add/remove rules, and declarative CORS where `OPTIONS` preflight
    requests return `204 No Content` directly in Blood without waking JS.
- [ ] **Structured access logging (`packages/runtime/src/host/`, `packages/runtime/src/config/`):**
  - Opt-in via `jam.json` (`access_log`: `json` or `clf`, targeting
    `stdout`/`stderr`/file path; default `off` in `jam serve` for zero
    benchmark/hot-path overhead, concise human log enabled in `jam dev`), using
    buffered non-blocking flushes, sensitive-header redaction (`Authorization`,
    `Cookie`, `Set-Cookie`), and handler-source attribution (`static`,
    `embedded_asset`, `redirect`, `cors`, `acme`, `worker`).

**Acceptance:** End-to-end tests verify inbound TLS (manual PEM + SNI + `SIGHUP`
reload, local dev certs, ACME HTTP-01 & TLS-ALPN-01 against a local ACME test
server like Pebble, and on-demand `ask` gating); static file tests confirm zero
worker spawns/invocations on asset hits for both disk-backed and embedded `.jam`
assets, symlink/traversal confinement, `304`/`206` semantics, SPA fallback, and
`env.ASSETS.fetch()` IPC; compression tests verify pre-compressed negotiation
and streaming `zstd`/`br`/`gzip` with skip rules; declarative rule tests verify
redirects, rewrites, headers, and zero-JS `OPTIONS` CORS preflights; access-log
tests confirm JSON/CLF formatting, redaction, and zero overhead when disabled;
and all new C shims pass `make check-c` and `make test-san`.
