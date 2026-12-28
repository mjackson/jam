# Jam Roadmap

**Goal:** A small, fast, secure, standards-compliant web runtime—Blood-first AOT
LLVM IR + QuickJS-NG fallback inside zygote-forked process sandboxes. See
[docs/architecture.md](docs/architecture.md) for system design and
[AGENTS.md](AGENTS.md) for language-boundary and C-budget guardrails.

## Current Baseline (Shipped & Verified)

Through **Milestone 4B**, the core runtime and compiler pipeline are built and
passing CI (`linux-x64`, `linux-arm64`, `darwin-arm64`, `--asan`/`--ubsan`,
`0` lint/analyzer findings):

- **Frontend, bundler & AOT/hybrid compiler (`packages/ts`, `packages/compiler`):**
  Native TypeScript 7.1.2 frontend (`jam_ts`), whole-program ESM/CJS/JSON
  bundler with AST-span defines/DCE, symbol-ID escape/fixpoint analysis, direct
  LLVM IR emission with tagged `async`/`await` state machines, embedded
  32-byte SHA-256 `artifact_hash`, precompiled QuickJS-NG bytecode fallback,
  guarded deopt paths, `.jam_frames` stack traces, and Blood-native ELF64/Mach-O
  static artifact verification.
- **Zygote, sandbox & multiplexed IPC (`packages/runtime`):** Clean self-re-exec
  CoW zygote (24 KB live heap / 880 KB macOS footprint for pure-AOT workers),
  Linux sealed-`memfd` `dlopen()` + namespaces/capabilities/`seccomp-bpf`
  allowlist + macOS `setrlimit` parity, CPU- vs. wall-time split preemption with
  atomic LLVM backedge polls and host `SIGKILL` watchdog, and credit-windowed
  `stream_id`-multiplexed IPC + non-blocking HTTP/1.1 host proxy.
- **Web Standards foundation (`packages/web`, `tools/wpt`):** Lazy per-API
  precompiled bytecode globals, opaque generational handle table
  (`WebHandleTable`), injectable `JamHostApi` clock/entropy seams, and
  WPT-verified native Blood `URL`, `URLSearchParams`, `TextEncoder`/
  `TextDecoder`, `atob`/`btoa`, `JSON`, and `Buffer`.

## Shared Invariants for Remaining Work

1. **Blood-first dual bindings:** Core Web APIs live in pure Blood
   (`packages/web`, CoW-clean with no mutable global caches) exposed via
   `JamHostApi` for pure-AOT workers and lazy `packages/web/js/*.js` wrappers
   for QuickJS-NG.
2. **Opaque handles:** Native per-request resources (`CryptoKey`, timers,
   `AbortSignal`, streams, `Headers`/`Request`/`Response`, outbound `fetch`)
   use generational IDs in `WebHandleTable`—never raw pointers exposed to JS—and
   tear down deterministically on stream close.
3. **Zero ambient authority:** All clocks, randomness, and external I/O flow
   exclusively through `JamHostApi` (`clock_now_ns`, `clock_epoch_ms`,
   `fill_random`) and framed host↔worker IPC—zero direct worker OS/net/FS
   syscalls.

---

## Milestone 4C — WebCrypto (`crypto` & `SubtleCrypto`)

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

## Milestone 4D — Events, Abort, Timers, `console` & `structuredClone`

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

## Milestone 4E — WHATWG Streams & Encoding Streams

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

## Milestone 4F — Fetch (`Headers`, `Request`, `Response`, `Blob`/`FormData`, `fetch()`) & Lifecycle

- [ ] Spec-compliant native Blood `Headers`, `Request`, `Response`,
  `Blob`/`File`, and full `FormData` (replacing the minimal `30_form_data.js`
  and `50_response.js` shims, including `formData()` body parsing).
- [ ] SSRF-safe host egress proxy for outbound `fetch()` over framed IPC:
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

## Milestone 5 — AOT Compiler Depth, Multi-Tenant Supervisor & Hardening

- [ ] **Per-function hybrid AOT & native lowering (`packages/compiler/`):**
  - Demote individual unsupported functions to QuickJS-NG instead of the whole
    worker.
  - Lower closed-world object shapes (`fixpoint.blood` layouts),
    `Array<T>`/`Uint8Array`, `for`/`for..of`, captured closures,
    `try/catch/finally`, `switch`, and direct LLVM fast paths into native Blood
    `JSON`, `URL`, and `Headers`.
  - Gate CI on real-world WinterCG apps (**Hono**, **Zod**, **`jose`**,
    **React SSR**) with differential tests against QuickJS-NG.
- [ ] **Multi-tenant router & worker pool supervisor (`packages/runtime/src/host/`):**
  - Route HTTP by `Host`/path/tenant behind standard edge proxies
    (Envoy/Caddy/Pingora) with health checks and graceful request draining.
  - Scale-to-zero zygote spawning, warm worker reuse, per-tenant concurrency
    limits, LRU idle eviction under host memory pressure, crash-loop backoff,
    and zero-downtime artifact swaps.
- [ ] **Supply-chain hardening, DX & fuzzing:**
  - Enforce symlink canonicalization (`realpath`) confinement inside the
    workspace root in `packages/compiler/src/bundler/resolve.blood`.
  - Sign verified artifacts (`artifact_hash`) with Ed25519 at build time and
    verify signatures in the host before spawn.
  - Add `jam dev` watch/reload (`-O0`/`-O1`), minimal `jam.json` config,
    lightweight runtime metrics (cold starts, active workers, RSS/PSS,
    preemptions/OOMs), and continuous fuzzing of the IPC decoder, ELF64/Mach-O
    verifier, and AOT compiler.

**Acceptance:** Hono + Zod + `jose` + React SSR deploy, pass Ed25519 + binary
verification, and run behind the pool supervisor; a 500-tenant scale-to-zero /
LRU eviction / crash-recovery test holds `< 5 ms` cold revival; fuzzers run
clean under `--asan`/`--ubsan`.

---

## Milestone 6 — Live Linux Kernel Isolation, Build Sandbox & Production Soak

- [ ] **Complete Linux zero-FS lockdown & live kernel adversarial tests
  (`packages/runtime/c/sandbox_linux.c`):**
  - Add empty read-only root (`CLONE_NEWNS` + `pivot_root`) after sealed-`memfd`
    `dlopen()` so workers have zero filesystem visibility.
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
