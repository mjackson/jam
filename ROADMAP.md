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
2. **Opaque handles:** When Milestones 2–5 introduce native per-request and
   per-worker resources (streams,
   `Headers`/`Request`/`Response`, outbound `fetch`, VFS file handles,
   `node:sqlite` databases/statements, `node:crypto`/`node:fs`/`node:zlib`
   handles), expose them via opaque generational IDs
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

- [x] **Host-side zero-copy span HTTP/1.1 & streaming chunked substrate (`packages/runtime/src/host/`):**
  - Implement [DESIGN.md §9.6 Phase 2](DESIGN.md#96-phased-implementation-plan):
    zero-copy byte spans (`HttpHeadSpans` / `HttpRequestSpans`) with Blood SIMD
    (`u8x16`) header scanning, incremental `Transfer-Encoding: chunked` request
    decoding, host-side chunked response streaming coupled to IPC
    `WINDOW_UPDATE` backpressure, and formally verified `HttpConnSm`,
    `HttpChunkDecoder`, and host streaming response fault/credit models.
- [x] Standalone native Blood zero-copy byte-stream ring buffer & backpressure
  queue (`packages/web/src/web_stream_buf.blood`, backed by `WebHandleTable` and
  formally verified against the real ring store via `pkg/verify`).
- [x] Worker-side `ByteStreamStore` integration for streaming responses in
  `worker_loop.blood` with QuickJS `__jamStreamPull` bridge, credit-window
  `WINDOW_UPDATE` backpressure, and formal `WorkerStreamSm` conformance.
- [ ] Full-duplex streaming request bodies over IPC `WINDOW_UPDATE` (replacing
  worker-side request body buffering) and AOT streaming ABI.
- [x] WHATWG `ReadableStream`, `WritableStream`, `TransformStream`,
  `ByteLengthQueuingStrategy`, `CountQueuingStrategy` (custom user callbacks,
  `pipeTo`/`pipeThrough`, `tee()`, `Symbol.asyncIterator`, `ReadableStream.from()`,
  BYOB readers), `TextEncoderStream`, `TextDecoderStream`, and
  `new Response(readableStream)` streaming integration (`packages/web/src/web_streams.blood`,
  `packages/web/src/web_encoding.blood`, `packages/runtime/c/web_streams_qjs.c`,
  `packages/runtime/c/web_encoding_qjs.c`).

**Acceptance:** Passes zero-copy HTTP/1.1 chunked streaming tests, WPT
`encoding/idlharness.any.js` (57/57), `encoding/streams/` (9/11 passing, 1
legacy `iso-8859-2` xfail, 1 legacy non-UTF skip), `streams/` (45/74 passing, 20 xfail, 9 skip [5 PENDING, 4 unsupported/tentative]), concurrent streaming SSE across worker pool slots,
and full-duplex request-body / AOT streaming ABI tests.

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
- [ ] **Host-held event-driven WebSockets, fan-out SSE, radix router & supervisor hardening (`packages/runtime/src/host/`):**
  - Implement [DESIGN.md §9.6 Phase 4](DESIGN.md#96-phased-implementation-plan):
    pure-Blood RFC 6455 WebSocket upgrade/framing engine (word-wide/SIMD
    unmasking, corked writes, backpressure watermarks, zero-JS `PING`/`PONG`
    and `autoResponse`, bounded per-connection `data` attachments, cross-shard
    single-format pub/sub fan-out) keeping the single-request-per-worker model
    with zero pinned workers for idle sockets, exposed as Bun-style worker hooks
    (`export default { fetch, websocket: { open, message, close, drain } }`)
    plus `ctx.upgradeWebSocket`, host-held fan-out SSE (`ctx.subscribeSSE`),
    and `ctx.publish`, alongside a radix `HttpRouter` for host/path/tenant
    routing.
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

## Milestone 4 — Core Node.js Compatibility (`node:async_hooks`, `node:crypto`, `node:stream`, VFS `node:fs`, `node:zlib` & Core Built-ins)

- [ ] **`node:async_hooks` (`packages/runtime/src/ipc/worker_scheduler.blood`, `packages/web/`, `packages/runtime/c/`):**
  - Implement `AsyncLocalStorage` and `AsyncResource` with per-worker async
    context propagation wired into `WorkerScheduler`, Promises/microtasks,
    timers, WHATWG Streams, and IPC `fetch()`/VFS continuations—establishing
    the context-slot ABI before Milestone 7's AOT `async`/`await` lowering.
- [ ] **`node:crypto` (`packages/web/`, `packages/runtime/c/crypto_shim.{h,c}`):**
  - Reuse the existing OpenSSL 3 `libcrypto` linkage (zero new C library
    dependencies) and `WebHandleTable` handles to expose `createHash`,
    `createHmac`, `createCipheriv`/`createDecipheriv`,
    `createSign`/`createVerify`, `randomBytes`, `randomFill`/`randomFillSync`,
    `randomInt`, `randomUUID`, `timingSafeEqual`, `pbkdf2`/`pbkdf2Sync`,
    `scrypt`/`scryptSync`, `hkdf`/`hkdfSync`, `KeyObject`
    (`createSecretKey`/`createPublicKey`/`createPrivateKey`), and `webcrypto`.
- [ ] **`node:stream` & `node:string_decoder` (`packages/web/`, `packages/runtime/c/`):**
  - Implement `node:stream` (`Readable`, `Writable`, `Duplex`, `Transform`,
    `PassThrough`, `pipeline`, `finished`, `addAbortSignal`),
    `node:stream/promises`, and `node:stream/web` (re-exporting Milestone 1's
    native Blood WHATWG Streams with `toWeb()`/`fromWeb()` interop), plus
    `node:string_decoder` (`StringDecoder`) backed by `TextDecoder`.
- [ ] **VFS-scoped `node:fs` & `node:fs/promises` (`packages/runtime/src/ipc/`, `packages/web/`):**
  - Expose a sandboxed filesystem subset (`readFile`/`readFileSync`,
    `writeFile`/`writeFileSync`, `appendFile`, `stat`/`statSync`, `lstat`,
    `readdir`/`readdirSync`, `mkdir`/`mkdirSync`, `rm`/`unlink`/`rename`,
    `existsSync`, `open`/`FileHandle` via `WebHandleTable`, and
    `createReadStream`/`createWriteStream`) routed exclusively through
    Milestone 3's per-worker VFS (`:memory:` and `fs_mounts` over `VFS_*` IPC)
    with zero direct worker OS syscalls.
- [ ] **`node:zlib` (`packages/web/`, `packages/runtime/c/compress_shim.{h,c}`, `packages/runtime/package.blood`, `scripts/check_c.py`):**
  - Add the thin stateless allowlisted `packages/runtime/c/compress_shim.{h,c}`
    wrapping streaming `zlib`/`libbrotli`/`libzstd` compression and
    decompression with bounded buffers and `WebHandleTable` handles (later reused
    by Milestone 8 for host HTTP response compression), exposing sync, callback,
    and stream APIs (`gzip`/`gunzip`, `deflate`/`inflate`,
    `deflateRaw`/`inflateRaw`, `brotliCompress`/`brotliDecompress`,
    `zstdCompress`/`zstdDecompress`).
- [ ] **Core utility built-ins & `Buffer` completion (`packages/web/`, `packages/runtime/c/`):**
  - Ship `node:path` (`posix`/`win32`), `node:process` (expanding Milestone 2's
    `process.env` with `process.nextTick`, `process.hrtime.bigint()`,
    `process.uptime()`, `process.versions`, `process.platform`/`arch`,
    `process.cwd()` rooted at VFS `/`, and `process.stdout`/`stderr` bridged to
    the worker log stream), `node:timers` & `node:timers/promises`
    (`setTimeout`, `setInterval`, `setImmediate` over `WorkerScheduler`),
    `node:url`, `node:querystring`, `node:assert` / `node:assert/strict`, and
    `node:diagnostics_channel`.
  - Complete `Buffer` / `node:buffer` (numeric readers/writers
    `readInt*`/`readUInt*`/`readFloat*`/`readDouble*`/`readBigInt64*`/`write*`,
    `write()`, `copy()`, `fill()`, `indexOf()`, `lastIndexOf()`, `includes()`,
    `swap16`/`swap32`/`swap64`, `toJSON()`, `Buffer.isEncoding()`,
    `utf16le`/`ucs2`, and `Blob`/`File` exports).

**Acceptance:** Conformance and unit tests pass across `node:async_hooks`
(`AsyncLocalStorage` across nested `await`/timers/concurrent `fetch()`),
`node:crypto` (OpenSSL test vectors and `scrypt`/`pbkdf2`/ciphers/HMAC/keys),
`node:stream` + `node:string_decoder` (backpressure and WHATWG
`toWeb`/`fromWeb` interop), VFS-backed `node:fs` (confinement and quota
enforcement with zero worker FS syscalls), `node:zlib`
(gzip/deflate/brotli/zstd round-trips and streaming),
`node:path`/`node:process`/`node:timers`/`node:url`/`node:querystring`/`node:assert`/`node:diagnostics_channel`,
and complete `Buffer`; `compress_shim.{h,c}` passes `make check-c` and all
suites run clean under `--asan`/`--ubsan`.

---

## Milestone 5 — Internationalization (`Intl` / ECMA-402) & `Temporal`

- [ ] **Shared read-only CLDR & IANA `tzdata` layer (`packages/web/`, `packages/runtime/c/`):**
  - Pre-load immutable CLDR locale data and IANA time zone (`tzdata`) +
    calendar tables as read-only pages in the pre-warmed template process (zero
    mutable global caches, zero worker filesystem reads of
    `/usr/share/zoneinfo`, preserving Copy-on-Write page sharing across forked
    workers per Invariant 1).
  - Keep BCP 47 locale tag parsing, RFC 9557/ISO 8601 Temporal string parsing,
    option validation, and calendar/formatter state machines in pure Blood
    (`packages/web`), with a thin stateless allowlisted C adapter
    (`packages/runtime/c/intl_shim.{h,c}`, e.g. over ICU4X C-ABI) if delegating
    CLDR formatting/collation/segmentation tables, exposed via `@c_fn` /
    QuickJS-NG bindings.
- [ ] **`Intl` (ECMA-402) (`packages/web/`, `packages/runtime/c/`):**
  - Implement `Intl.DateTimeFormat` (including IANA time zones and
    `formatRange`), `Intl.NumberFormat` (decimal, currency, percent, unit,
    compact notation, `formatRange`), `Intl.PluralRules`, `Intl.Collator`,
    `Intl.RelativeTimeFormat`, `Intl.ListFormat`, `Intl.DisplayNames`,
    `Intl.Segmenter`, `Intl.Locale`, `Intl.DurationFormat`, and
    `Intl.supportedValuesOf`, wired into
    `Date.prototype.toLocaleString`/`toLocaleDateString`/`toLocaleTimeString`,
    `Number.prototype.toLocaleString`, and `String.prototype.localeCompare`.
- [ ] **`Temporal` (ECMA-262 / TC39 Temporal) (`packages/web/`, `packages/runtime/c/`):**
  - Implement the `Temporal` namespace (`Temporal.Now`, `Temporal.Instant`,
    `Temporal.ZonedDateTime`, `Temporal.PlainDate`, `Temporal.PlainTime`,
    `Temporal.PlainDateTime`, `Temporal.PlainYearMonth`,
    `Temporal.PlainMonthDay`, `Temporal.Duration`) wired to `JamHostApi` clocks
    (`clock_wall_ms` / `clock_monotonic_ns`) and the shared read-only IANA
    `tzdata` + calendar tables, plus `Date.prototype.toTemporalInstant()` and
    `Intl.DateTimeFormat` interop with `Temporal` types.

**Acceptance:** Passes targeted Test262 `intl402/` and `built-ins/Temporal/`
conformance suites (locales, IANA time zones, DST transitions, calendar math,
rounding, and `Intl`–`Temporal` interop) and real-world i18n/date libraries
with zero worker filesystem syscalls; any allowlisted C shim passes
`make check-c` and `make test-san`; shared read-only CLDR/`tzdata` pages add
negligible per-worker private RSS across forks.

---

## Milestone 6 — Live Linux Kernel Isolation, Build Sandbox & Production Soak

- [ ] **Complete Linux zero-FS lockdown & live kernel adversarial tests
  (`packages/runtime/c/sandbox_linux.c`):**
  - Add empty read-only root (`CLONE_NEWNS` + `pivot_root`) before mapping the
    anonymous sealed-`memfd` `.jam` (`JAM1`) image so workers have zero
    filesystem visibility.
  - Gate Linux CI (`linux-x64`, `linux-arm64`) on live kernel adversarial tests
    confirming forbidden syscalls (`openat`, `socket`, `connect`, `fork`,
    `clone`, `execve`) terminate with `SIGSYS`, VFS/`node:sqlite`/`node:fs`,
    `node:crypto`, `node:zlib`, and `Intl`/`Temporal` (shared read-only
    CLDR/`tzdata` with zero `/usr/share/zoneinfo` lookups) run cleanly under
    zero-FS `pivot_root` + `seccomp-bpf` lockdown, and live `cgroups v2`
    (`memory.max`, `cpu.max`, `pids.max`) enforce hard caps.
- [ ] **Ephemeral network-less Linux deploy build sandbox:**
  - Run untrusted `jam build` (`jam_ts` + bundler + `clang`) inside an isolated,
    network-less Linux sandbox (Bubblewrap/nsjail) with strict wall-clock, RAM,
    disk, and artifact-size caps.
- [ ] **Linux density, soak & comparative benchmarks:**
  - Measure real `smaps_rollup` PSS across 1,000+ live workers to verify
    **>3,000 workers/GiB** density (including shared read-only CLDR/`tzdata`
    pages).
  - Run a 24-hour multi-tenant Linux soak test verifying flat RSS, zero FD
    leaks, and zero zombie processes, plus reproducible Linux benchmarks against
    Bun AOT, QuickJS-NG, and `workerd`.

**Acceptance:** Linux `x86_64` & `aarch64` CI passes live `SIGSYS`,
`pivot_root`, `cgroups v2`, VFS/`node:sqlite`/`node:fs`, `node:crypto`,
`node:zlib`, `Intl`/`Temporal`, and sandboxed build tests; `smaps_rollup` PSS
exceeds 3,000 workers/GiB; 24-hour soak holds flat RSS with zero leaks.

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
    promises while preserving Milestone 4's `AsyncLocalStorage` context across
    AOT `async`/`await` suspensions.
- [ ] **Direct native Web API fast paths in LLVM IR:**
  - Emit direct `@c_fn` / `JamHostApi` calls into `packages/web` (`URL`,
    `Headers`, `TextEncoder`/`TextDecoder`, `Response`, known-shape
    `JSON.stringify`) to bypass QuickJS boxing on hot request paths.

**Acceptance:** Differential tests against QuickJS-NG pass with zero UB across
**Hono**, **Zod**, **`jose`**, and **React SSR** (clean under
`--asan`/`--ubsan`), and profiling confirms measurable throughput improvements
over hybrid QuickJS-NG execution on typed hot paths.

---

## Milestone 8 — Native Edge Host: Automatic TLS, Static Assets, Compression & Declarative Rules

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
- [ ] **Native response compression (`packages/runtime/src/host/`, `packages/runtime/c/compress_shim.{h,c}`):**
  - Pure-Blood RFC 9110 `Accept-Encoding` negotiation (`zstd > br > gzip`,
    q-values, `Vary: Accept-Encoding`) and zero-CPU serving of pre-compressed
    `.zst`/`.br`/`.gz` static files (disk and embedded `.jam` assets).
  - Reuse Milestone 4's stateless allowlisted
    `packages/runtime/c/compress_shim.{h,c}` (`libzstd`/`libbrotli`/`zlib`) on
    the host loop with bounded output buffers composed with `shared_cork` and
    chunked HTTP/1.1 streaming, automatically skipping tiny bodies (below
    threshold, e.g. 1 KiB), already-encoded responses,
    `Cache-Control: no-transform`, `Range`/`206` responses, and non-compressible
    MIME types.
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
