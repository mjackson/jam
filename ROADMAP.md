# Jam Roadmap

**Goal:** Zero-JIT, isolated JavaScript workers in under 1ms—packing thousands
of OS-sandboxed TypeScript and JavaScript workers onto a single machine via
Blood-first AOT LLVM compilation with a QuickJS-NG fallback. See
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
2. **Opaque handles:** When Milestones 2–5 introduce native per-request
   resources (`CryptoKey`, timers, `AbortSignal`, streams,
   `Headers`/`Request`/`Response`, outbound `fetch`), expose them via opaque
   generational IDs—never raw pointers exposed to JS—and tear them down
   deterministically on stream close.
3. **Zero ambient authority:** Workers have zero direct OS/net/FS syscalls; all
   external I/O flows exclusively through framed host↔worker IPC.

---

## Milestone 1 — Configuration (`jam.json`), Multi-Tenant Routing & Sticky Worker Pool

- [ ] **JSONC `jam.json` parser, strict schema & CLI integration (`packages/runtime/src/config/`, `packages/cli/src/main.blood`):**
  - Parse JSONC (`//` and `/* */` comments, trailing commas) with `snake_case` keys, human-readable byte sizes (`"16mb"`, `b`/`kb`/`mb`/`gb`) and durations (`"50ms"`, `"30s"`, `us`/`ms`/`s`/`m`/`h`), and fail-fast unknown-key rejection.
  - Support both single-worker (`"main"`) and multi-worker (`"workers": { "<name>": { ... } }`) shapes (mutually exclusive). Allow `"main"` to point to `.ts`/`.js` sources (compiled automatically by `jam serve` or prebuilt via `jam build`) or prebuilt `.jam` artifacts.
  - Support top-level defaults inherited and overridable per worker: `host` (`"127.0.0.1"`), `port` (`8787`), `max_memory` (`"16mb"`, auto-deriving QuickJS heap cap, OS limit, and per-request bump arena cap `min(max_memory / 2, 8mb)`), `max_cpu` (`"50ms"`), `max_wall_time` (`"15s"`), `max_response` (`"4mb"`), `max_workers` (`64`), `max_workers_per_tenant` (`8`, `0` = elastic up to `max_workers`), `max_concurrent_requests` (`16`, capped at `64`), `idle_timeout` (`"30s"`, `0` = disable age eviction), `max_connections`, and `env` (plain string map merged over top-level `env`, with `TENANT_ID` defaulting to the worker key name; runtime JS `fetch(req, env)`/`jam:env` exposure wired in Milestone 5). Reject unimplemented security/networking fields (`outbound`, `fs_mounts`, `trusted_proxies`, `ca_certs`) until enforced.
  - Update `jam serve` to auto-discover `./jam.json` with zero args, accept `jam serve <path/to/jam.json>` or `jam serve <worker.jam>`, and allow CLI flags (`--host`, `--port`, `--max-workers`, `--max-workers-per-tenant`, `--max-concurrent-requests`, `--max-memory`, `--max-cpu`, `--max-wall-time`, `--idle-timeout`, `--max-connections`) to override `jam.json`.
- [ ] **Multi-tenant `Host` & path-prefix router (`packages/runtime/src/host/`):**
  - Route incoming HTTP requests by per-worker `domains` (exact hostname, `*.example.com` suffix wildcard, `*`) and/or `path_prefix` with exact-host / longest-prefix precedence and an optional `default` fallback worker.
  - Preserve the original request path by default with an optional `strip_prefix: true` flag per worker.
- [ ] **Sticky per-tenant worker pool & enforced runtime limits (`packages/runtime/src/host/`, `packages/runtime/src/ipc/zygote.blood`, `packages/runtime/c/os_shim.c`):**
  - Scale-to-zero zygote spawning with O(1) sticky per-tenant warm worker buckets (never shared across tenants): reuse a warm worker up to `max_concurrent_requests` before scaling out to a new process up to `max_workers_per_tenant`.
  - Fair eviction when `max_workers` is reached: protect each tenant's single warm worker by evicting duplicate idle workers from multi-worker tenants before global LRU eviction, never allowing a tenant with live workers to evict sibling tenants; reap idle workers after `idle_timeout` and recover cleanly from worker crashes.
  - Enforce configured `host` bind address, `OP_SET_LIMITS` (`qjs_mem_limit_kb`, derived `arena_max_kb`), per-request `max_cpu`/`max_wall_time`, and `max_response` limits end-to-end.

**Acceptance:** Unit and `pkg/verify` state-machine tests verify JSONC/schema validation (including unknown-key rejection), `Host`/path-prefix routing precedence, sticky per-tenant pooling, concurrency-driven scale-out, and duplicate-first LRU eviction; end-to-end `jam serve jam.json` tests verify multi-tenant routing, `.ts`/`.js` & `.jam` loading, CLI flag overrides, idle reaping, and enforced `max_memory`/`max_cpu`/`max_wall_time` limits; clean under `make test` and `make test-san`.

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

## Milestone 6 — Host Networking Engine, Edge Hardening & DX

- [ ] **Host networking engine & supervisor hardening (`packages/runtime/src/host/`):**
  - Upgrade the host proxy to the Blood-owned `kqueue`/`epoll` + shared
    `rx`/`tx` cork buffer + zero-copy span HTTP/1.1 + WebSocket engine + radix
    `HttpRouter`
    ([docs/architecture.md §9](docs/architecture.md#9-host-networking-engine-blood-owned-io-zero-copy-buffering--tls))
    behind standard edge proxies (Envoy/Caddy/Pingora) with `trusted_proxies`,
    health checks, and graceful request draining.
  - Build on Milestone 1's sticky pool supervisor with crash-loop backoff,
    zero-downtime artifact swaps, and `SIGHUP` reload.
  - Deploy and gate CI on real-world WinterCG apps (**Hono**, **Zod**,
    **`jose`**, **React SSR**) running on the hybrid runtime + native Blood Web
    APIs behind the pool supervisor.
- [ ] **Supply-chain hardening, DX & fuzzing:**
  - Sign verified `JAM1` artifacts at build time (`sign_jam_artifact`), expose
    `jam verify <worker.jam>` on the CLI, and verify Ed25519 signatures
    (`verify_worker_artifact_signed`) in the host before spawn.
  - Add `jam dev` watch/reload (`-O0`/`-O1`), lightweight runtime metrics
    (cold starts, active workers, RSS/PSS, preemptions/OOMs), and continuous
    fuzzing of the IPC decoder, `JAM1` linker/verifier, and bundler.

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
