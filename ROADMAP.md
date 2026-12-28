# Jam Roadmap

**Goal:** A small, fast, secure, standards-compliant web runtime—Blood-first AOT
LLVM IR + QuickJS-NG fallback inside zygote-forked process sandboxes. See
[docs/architecture.md](docs/architecture.md) for system design and
[AGENTS.md](AGENTS.md) for language-boundary and verification guardrails.

## Shared Invariants for Remaining Work

1. **Blood-first dual bindings:** Core Web APIs live in pure Blood
   (`packages/web`, CoW-clean with no mutable global caches) exposed via
   `JamHostApi` for pure-AOT workers and zero-JS per-global lazy native Blood
   bindings (`packages/runtime/src/web/web_{js,native}.blood`) for QuickJS-NG.
2. **Opaque handles:** Native per-request resources (`CryptoKey`, timers,
   `AbortSignal`, streams, `Headers`/`Request`/`Response`, outbound `fetch`)
   use generational IDs in `WebHandleTable`—never raw pointers exposed to JS—and
   tear down deterministically on stream close.
3. **Zero ambient authority:** All clocks, randomness, and external I/O flow
   exclusively through `JamHostApi` (`clock_now_ns`, `clock_epoch_ms`,
   `fill_random`) and framed host↔worker IPC—zero direct worker OS/net/FS
   syscalls.

---

## Next Milestone — Changesets, Native Packaging & npm Publish (`jam` / `npx jam`)

Adopt the same `.changes/` + automated Release PR + GitHub Releases + npm OIDC
Trusted Publishing workflow used in `mjackson/tsb`, distributing prebuilt
standalone `jam` binaries so users can run `npx jam` or install `jam` globally
without installing the Blood toolchain.

- [ ] **Version centralization & workspace lockstep:**
  - Extract `packages/cli/src/version.blood` (`pub fn jam_version() -> str`) so
    `jam --version` / `-v` reads a single source constant instead of a hardcoded
    literal in `packages/cli/src/main.blood`.
  - Keep `npm/package.json`, all five workspace manifests
    (`packages/{web,ts,compiler,runtime,cli}/package.blood`), and
    `packages/cli/src/version.blood` strictly in sync.
  - Account for legacy `jam` versions on npm (`0.1.0`–`0.11.1`): seed the
    baseline at `0.11.1` (guarded in `scripts/publish.mjs --check` like
    `0.0.0`) so the first published release of the Blood runtime cuts cleanly as
    `0.12.0`.
  - Add `LICENSE` and `THIRD-PARTY-NOTICES.md` (covering Blood and vendored
    QuickJS-NG) at the repo root for inclusion in release archives and the npm
    tarball.
- [ ] **`.changes/` release-note workflow & automated Release PR:**
  - Add `.changes/README.md`, `.agents/skills/make-changes/SKILL.md`, and
    release-note guidelines in `AGENTS.md` (`.changes/[major|minor|patch].<slug>.md`,
    no leading bullets, `####`–`######` headings only, `BREAKING CHANGE: ` rules
    for `0.x` vs `1.0+`).
  - Port `scripts/lib/changes.mjs`, `scripts/lib/github.mjs`,
    `scripts/changes-validate.mjs`, `scripts/changes-preview.mjs`,
    `scripts/changes-version.mjs`, `scripts/release-pr.mjs`, and
    `scripts/publish.mjs` adapted for `mjackson/jam` and the multi-package Blood
    workspace, plus `make changes-validate`, `make changes-preview`, and
    `make package` targets in `Makefile`.
  - Add `.github/workflows/release-pr.yml` to maintain the rolling
    `Release vX.Y.Z` PR (`release-pr/main` -> `main`) on every push to `main`
    (using `secrets.GH_RELEASE_PAT`), and update `.github/workflows/ci.yml` to
    validate `.changes/` on PRs and enforce the `release-pr/main` file
    allowlist + version-parity check.
- [ ] **Relocatable native release archives (`tools/package.mjs`):**
  - Build release `jam` binaries from a clean workspace copy for `darwin-arm64`,
    `linux-x64`, and `linux-arm64`, producing deterministic
    `jam-<version>-<platform>-<arch>.tar.gz` archives + `.sha256` sidecars
    containing `bin/jam` and `share/doc/jam/{LICENSE,README.md,THIRD-PARTY-NOTICES.md,ROADMAP.md}`.
  - Run a relocated smoke test in an isolated temp directory (clean `HOME` /
    `TMPDIR` and `PATH` lookup) verifying `jam --version`, `jam preflight`,
    `jam build`, `jam verify`, and `jam serve` (confirming clean self-re-exec
    zygote discovery via `_NSGetExecutablePath` / `/proc/self/exe`).
- [ ] **npm wrapper package (`npm/`) for `npx jam` & Publish pipeline:**
  - Add `npm/package.json` (`"name": "jam"`, `"bin": { "jam": "bin/jam.mjs" }`,
    `"os": ["darwin", "linux"]`, `"cpu": ["arm64", "x64"]`,
    `"engines": { "node": ">=20" }`, `postinstall`), `npm/bin/install.mjs`
    (downloads `jam-<version>-<target>.tar.gz` + `SHA256SUMS.txt` from GitHub
    Releases, verifies SHA-256, extracts atomically into `npm/vendor/` with
    fallback to user cache `~/Library/Caches/jam` / `$XDG_CACHE_HOME/jam` /
    `~/.cache/jam` or `tmpdir()` for read-only `npx` stores, with
    `JAM_SKIP_DOWNLOAD`, `JAM_CACHE_DIR`, `JAM_DOWNLOAD_BASE_URL`, and
    `JAM_REPO` overrides), and `npm/bin/jam.mjs` (lazy `ensureBinary()` +
    `stdio: 'inherit'` spawn forwarding `SIGINT`/`SIGTERM` and exit codes).
  - Add `.github/workflows/publish.yml` (`check` -> 3-target `build` matrix ->
    `release` generating `SHA256SUMS.txt`, CycloneDX SBOM `jam-sbom.cdx.json`
    covering vendored `quickjs-ng`, SLSA build provenance via
    `actions/attest-build-provenance@v2`, git tag `vX.Y.Z`, and GitHub Release
    -> `publish-npm` via OIDC Trusted Publishing with `id-token: write`, no
    long-lived `NPM_TOKEN`).
  - Document `npx jam` / `npm install -g jam` installation (and system `clang` /
    `ld.lld` prerequisite for `jam build`) in `README.md`.

**Acceptance:** `make changes-validate`, `make changes-preview`, and
`make package` pass on `darwin-arm64`, `linux-x64`, and `linux-arm64`; merging
the automated `Release v0.12.0` PR tags `v0.12.0`, publishes signed-provenance
GitHub Release archives + `SHA256SUMS.txt` + CycloneDX SBOM, publishes `jam` to
npm via OIDC Trusted Publishing, and `npx jam --version` / `npx jam preflight`
succeeds on a clean machine without Blood installed (including with
`--ignore-scripts` via lazy download fallback).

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
  - Upgrade the host proxy to the Blood-owned `kqueue`/`epoll` + shared
    `rx`/`tx` cork buffer + zero-copy span HTTP/1.1 + WebSocket engine
    ([docs/architecture.md §9](docs/architecture.md#9-host-networking-engine-blood-owned-io-zero-copy-buffering--tls))
    and route HTTP by `Host`/path/tenant behind standard edge proxies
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
