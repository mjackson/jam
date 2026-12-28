# jam implementation roadmap

Jam is an ahead-of-time (AOT) compiled, multi-tenant TypeScript/JavaScript
Workers runtime built in Blood with a native TypeScript frontend (`packages/ts`),
LLVM IR, QuickJS-NG, and zygote-forked Linux process sandboxes. See
[docs/architecture.md](docs/architecture.md) for the full architecture spec.

**Current milestone** — **Milestone 4B complete!** The Blood-first AOT/hybrid
compiler (`jam_ts` frontend → `WorkerTypes` & symbol-ID fixpoint analysis → Jam SSA IR →
LLVM IR → `.so`/`.dylib`), whole-program disk/VFS bundler with AST-span
defines/DCE, modern TS/JSX transpilation, and precompiled QuickJS-NG bytecode, clean self-re-execed CoW
zygote, concurrent `stream_id`-multiplexed Blood IPC & HTTP/1.1 host proxy
(`packages/runtime/src/ipc/host_ipc.blood`, `packages/runtime/src/ipc/worker_loop.blood`, `packages/runtime/src/host/http_host.blood`),
CPU-time vs. wall-time split preemption, portable `seccomp-bpf` allowlist,
Blood-native ELF64/Mach-O artifact verifier (`packages/compiler/src/security/artifact_verify.blood`),
and WPT-verified native Blood Web Standards (`URL`, `URLSearchParams`,
`TextEncoder`/`TextDecoder`, `atob`/`btoa`, `JSON`, `Buffer` via `packages/web/src/web_*.blood`
and `tools/wpt`) are all built and passing (`0` lint findings, `scripts/check_c.sh`
0 warnings/analyzer findings, clean under `--asan` and `--ubsan`). Next up is
**Milestone 4C** (native Blood WebCrypto). Live Linux kernel verification is
broken out into **Milestone 6** so Milestones 4–5 can be built and verified on
macOS without blocking on a Linux machine.

Checked boxes describe delivered and verified capabilities. Open boxes describe
remaining work. Every milestone has an explicit **Acceptance check** that must
pass before moving on.

## Build order

1. **Validate the thesis early (Milestones 0–1).** Get a single typed
   `async fetch(req)` worker compiling through `jam_ts` → LLVM IR → `.so`/`.dylib`
   → zygote + IPC and measure cold start, RSS, and req/s before building the
   full runtime surface.
2. **Achieve JS/TS + npm soundness & CoW density (Milestone 2).** Add
   whole-program bundling, precompiled QuickJS-NG bytecode, guarded fallback,
   escape analysis, merged `.jam_frames` stack traces, and pure-AOT CoW zygote
   density hardening.
3. **Lock down the sandbox & build verifier (Milestone 3).** Implement Linux
   namespaces/cgroups/seccomp-bpf, monotonic atomic loop preemption, host
   watchdog `SIGKILL`, and static ELF64/Mach-O + `package.json` verification.
4. **Deliver streaming IPC & WPT-verified WinterCG APIs (Milestones 4A–4F).**
   Split into six incremental, independently verified chunks: concurrent
   `stream_id` multiplexing & CPU-time preemption (`4A`); native Blood `URL`,
   Encoding, `JSON`, & `Buffer` (`4B`); native Blood WebCrypto (`4C`); Events,
   Abort, Timers, & `structuredClone` (`4D`); WHATWG Streams (`4E`); and
   `Headers`/`Request`/`Response`, SSRF-safe outbound `fetch()`,
   `ctx.waitUntil()`, & `env` bindings (`4F`) — each gated on its WPT suites.
5. **Ship a multi-tenant platform & framework compatibility (Milestone 5).**
   Build the multi-tenant router/pool supervisor, expand per-function AOT
   lowering to run real frameworks (Hono, Zod, `jose`, React SSR), add Ed25519
   artifact signing + symlink confinement + timer coarsening, and ship
   observability, `jam dev` / JSONC config, and fuzzing.
6. **Prove live Linux kernel isolation & production soak (Milestone 6).** Once
   running on Linux (`x86_64` & `aarch64`), wire sealed `memfd` + `pivot_root`,
   verify live `SIGSYS` seccomp & `cgroups v2` caps, measure >3,000 workers/GiB
   PSS density, sandbox deploy builds on Linux, and run the 24-hour soak test
   and CI benchmarks.
7. **Unlock compiler-native durable continuations & time-travel replay (Milestone 7).**
   Leverage self-describing LLVM coroutine frames, contiguous Tier-2 arenas,
   and 100% host-proxied IPC to deliver bit-exact production request replay
   (`jam replay`) and zero-RAM hibernatable `async` continuations across hosts.

> **Forward-compatibility invariants (for Milestone 7 time-travel replay &
> durable continuations):** Milestones 4C–5 intentionally do **not** implement
> continuation serialization or replay yet, but every implementation in 4C–5
> MUST preserve five lightweight seams so Milestone 7 lands without a rewrite:
> 1. **Single Clock & Entropy seam** (`JamHostApi` / `JamRequestCtx`) for all
>    RNG and time APIs (`getRandomValues`, `randomUUID`, `Math.random`,
>    `Date.now`, `performance.now`, timers) — never scattered direct OS calls.
> 2. **Opaque per-request integer handle IDs** for native resources
>    (`CryptoKey`, timers, `AbortSignal`, streams, `Headers`/`Request`/`Response`,
>    outbound `fetch`) — never raw C/Blood heap pointers inside coroutine frames
>    or user-visible objects.
> 3. **Complete IPC framing** — every nondeterministic host → worker input
>    (requests, `fetch` responses, `env` RPCs, timer ticks, optional clock/PRNG
>    seed) arrives as a self-contained binary IPC frame on the `socketpair`.
> 4. **Self-describing, ASLR-independent AOT `async` frames** — `u32
>    frame_type_id` header, `.rodata` `@jam_async_frames` descriptor/dispatch
>    table instead of raw `on_done_fn` pointers, and tagged resume values.
> 5. **Pinned `artifact_hash`** — embed a canonical 32-byte `artifact_hash` in
>    `JamWorkerDescriptor` and retain pinned old signed `.so` hashes across
>    deploys.

---

## Milestone 0 — Built-in TypeScript frontend (`packages/ts`) & repository scaffold

- [x] Finalize [docs/architecture.md](docs/architecture.md) covering the
  compiler, memory model, sandbox, IPC protocol, and capability set.
- [x] Integrate the zero-capability native TypeScript frontend (`packages/ts`, package `jam_ts`):
  - SIMD-accelerated scanner, flat `NodeId(u32)` AST parser, `LineIndex`, and `Bindings` (100% parity on the upstream TypeScript 7.1.2 scanner and syntax/binder corpus including `packages/ts/src/binder/binder.blood` via `make ts-upstream` and `tools/ts_conformance/harness/`).
  - Checker-free modern ESNext TS/JSX transpiler and Source Map v3 encoder/decoder (`packages/ts/src/emit/`).
  - Jam-local `IrType` inference and `typeof` control-flow narrowing (`packages/compiler/src/analysis/types.blood`).
- [x] Initialize `~/Projects/jam` Blood workspace (`workspace.blood`, member packages like `packages/ts`, `packages/compiler`, `packages/runtime`, `packages/cli`, `packages/web` depending on local `packages/ts` and standard libraries, `Makefile`, CI/check targets) with zero external TypeScript compiler dependencies.
- [x] Vendor pinned **QuickJS-NG** under `packages/runtime/vendor/quickjs-ng/` and build
  a minimal C11 glue static library (`packages/runtime/c/qjs_adapter.*`,
  `packages/runtime/c/aot_abi.*`) linked cleanly on both Linux and macOS.
- [x] Add toolchain preflight checks for `opt`, `llc`, and `clang` (verifying
  LLVM version, PIC `.so`/`.dylib` emission, and target triple detection).

**Acceptance check.** Blood unit tests and upstream conformance suites verify
`jam_ts` (100% of upstream TypeScript 7.1.2 scanner + syntax/binder corpus +
single-file ESNext/JSX transpile tests), flow-narrowed `IrType` inference
(e.g. `typeof x === "number"`), and QuickJS-NG execution with zero leaks on
both macOS and Linux.

---

## Milestone 1 — End-to-end vertical slice & first benchmark gate

Prove the core AOT + zygote + IPC pipeline end to end on a minimal typed
Worker before expanding language or API coverage.

- [x] Define **Jam SSA IR** (`packages/compiler/src/ir/ir.blood`, `packages/compiler/src/ir/lower.blood`) with explicit types (`f64`, `i32`,
  `i1`, `str`, `ptr`, `jam_val`), basic blocks, direct calls, and explicit
  allocation-tier tags (`Stack`, `RequestArena`, `Heap`).
- [x] Implement **day-one `async`/`await` state-machine lowering** (`packages/compiler/src/ir/async.blood`, `packages/compiler/src/llvm/emit.blood`):
  - Split `async` functions into Tier-2 arena-allocated coroutine frame structs (`state`, `ctx`,
    `on_done_frame`, `on_done_fn`, locals, and cross-suspension spilled SSA values), a `start` function, and a `switch`-dispatched
    `resume` function.
  - Drive synchronous/chained `await` continuations via tail-invoked `resume` and the worker scheduler trampoline.
- [x] Implement the **direct LLVM IR (`.ll`) emitter** (`packages/compiler/src/llvm/emit.blood`, `packages/runtime/src/build/build.blood`) for the
  vertical-slice subset:
  - Numeric/boolean math, conditionals, loops, strings, local variables, direct
    `fastcc` function calls, `async fetch(req)` state machines, zero-external-symbol `JamHostApi` vtable dispatch, and exported
    `jam_worker_descriptor`.
  - Driver invoking `clang -O3 -fPIC -shared` to produce `worker.so` (Linux) / `worker.dylib` (macOS).
- [x] Implement **Tier-2 per-request bump arena** in `packages/runtime/c/aot_abi.c`
  (64 KB initial chunk, bounded growth, `O(1)` reset on request completion).
- [x] Implement the **pre-warmed zygote fork-server** (`packages/runtime/c/zygote.c`, `packages/runtime/src/runtime.blood`, `packages/runtime/src/ipc/zygote.blood`, and `packages/runtime/src/ffi/ffi.blood`)
  with `fork()` → `dlopen()` → `kqueue`/`epoll` event loop serving concurrent requests.
- [x] Implement minimal **multiplexed binary IPC** (`packages/runtime/c/ipc.h`, `packages/runtime/src/ipc/host_ipc.blood`, `packages/runtime/src/ipc/worker_loop.blood`) over Unix
  domain `socketpair` (`REQ_HEAD`, `REQ_BODY`, `RES_HEAD`, `RES_BODY`,
  `STREAM_END`, `SCM_RIGHTS` FD passing) and a minimal HTTP/1.1 keep-alive host proxy (`packages/runtime/src/host/http_host.blood`) with `Request` and
  `Response` objects.
- [x] Build the **Milestone 1 benchmark harness** (`bench/compare.py`, `bench/hello.ts`, `bench/compute.ts`, `bench/qjs_bench.c`, `packages/runtime/src/bench.blood`, `jam bench`):
  - Workloads: hello-world JSON response, typed numeric `async fetch` loop (`computeSum(1000)` + `bonus`), and multi-tenant density test (100 workers).
  - Measured head-to-head on Apple Silicon macOS (2026-12-23) against **Bun 1.5.0 (`--compile --aot`)** and **QuickJS-NG**:
    - **Artifact size:** `jam` **33.5 KB** (`.dylib`) vs Bun 1.5.0 **51.1 MB** standalone / **606.6 KB** `--no-compile-runtime` vs QuickJS-NG **1.16 MB**.
    - **Cold start (steady-state fork → first response):** `jam` **0.35 ms** vs Bun 1.5.0 **14.24 ms** (**40× faster**) vs QuickJS-NG **2.80 ms** process.
    - **Memory density:** `jam` **1.3 MB / worker** (`1,312 KB` avg across 100 workers spawned in `11.8 ms`, `1,360 KB → 1,360 KB` flat RSS across 10,000 requests) vs Bun 1.5.0 **20.7 MB** (**16× smaller**) vs QuickJS-NG **2.35 MB**.
    - **Throughput (`computeSum(1000)` + JSON):** `jam` **276,924 req/s** over multiplexed IPC (**3.9× faster** than in-process QuickJS-NG at **71,850 req/s**); **9,783 req/s** on single-connection Python HTTP/1.1 keep-alive (vs Bun 1.5.0 **12,000 req/s**).

**Acceptance check (PASSED).** `jam build` compiles a typed `async fetch(req)` worker to
a `33.5 KB` (`< 500 KB`) `.dylib`/`.so`; `jam serve` forks a worker from the zygote in
`0.35 ms` (`< 5 ms`), handles 10,000 multiplexed requests with flat RSS (`1,360 KB -> 1,360 KB`, zero leaks under `--asan` and `--ubsan`), and publishes reproducible
benchmark numbers against Bun 1.5.0 and QuickJS-NG (`python3 bench/compare.py`).

---

## Milestone 2 — Whole-program bundler, guarded QuickJS-NG fallback & memory safety

Expand from the typed vertical slice to arbitrary real-world TypeScript,
JavaScript, and `npm` packages while keeping typed hot paths native.

- [x] Build the **runtime module resolver & bundler** (`packages/compiler/src/bundler/resolve.blood`, `packages/compiler/src/bundler/bundle.blood`):
  - Walk `node_modules` JS/ESM/CJS (`package.json` `exports` with `"worker"`,
    `"browser"`, `"import"`, `"require"`, `"default"` priority conditions, subpath wildcards `./*`; legacy
    `browser`, `module`, `main` fields; scoped `@scope/pkg`).
  - Crawl `require(...)` calls inside expressions, dynamic `import()`, JSON
    modules, and re-exports (including circular ESM/CJS dependencies).
  - Perform whole-program linking, `jam_ts` modern ESNext/JSX transpilation (type erasure, enums, namespaces, parameter properties, `import type` pruning, JSX),
    ESM↔CJS interop registry (`__jam_req`), `define` constant folding, and dead-code elimination (DCE).
- [x] Implement **whole-program fixpoint analysis** (`packages/compiler/src/analysis/fixpoint.blood`, `jam analyze <worker.ts>`):
  - Closed-world class & object-literal shape discovery (assigning fixed `shape_id` and field offsets).
  - Direct-call devirtualization for single-target call sites.
  - Closure capture analysis (lifting captured locals via `jam_ts.Bindings` function-scope hierarchy).
  - **Conservative static escape analysis:** fixpoint proving `NoEscape` (Tier-2
    per-request arena) vs. `MayEscape` (Tier-3 QuickJS heap) across global writes,
    returns, alias assignments, and untyped boundaries.
- [x] Implement **guarded specialization & QuickJS-NG fallback** (`packages/compiler/src/ir/`, `packages/compiler/src/llvm/emit.blood`, `packages/runtime/c/qjs_adapter.c`):
  - Emit dual entrypoints (unboxed `fastcc` + boxed `@jam_qjs_*` thunk registered on `globalThis`) for exported/escaped typed numeric functions.
  - Insert lightweight tag guards (`llvm.expect.i1`) at `any`/untyped boundaries (`as any`, `JSON.parse`) with cold slow-path fallback to QuickJS-NG (`qjs_add_vals`) for zero undefined behavior.
  - Route unsupported dynamic constructs (`eval`, `with`, dynamic `arguments`, legacy CJS, npm packages) to QuickJS-NG seamlessly sharing the same `JSContext` and microtask queue (`JS_ExecutePendingJob`).
- [x] Implement **deterministic QuickJS handle cleanup** (`packages/runtime/c/qjs_adapter.c`, `packages/runtime/c/zygote.c`):
  - Request-scoped handle table (`req_handles` / `jam_qjs_release_request_handles`) guarantees every Tier-3 `JSValue` borrowed during a request is freed on request teardown (including thrown exceptions and deopt slow paths).
- [x] Embed the **`.jam_frames` static stack-trace table** (`@jam_frames_table` in `packages/compiler/src/llvm/emit.blood`, `shadow_push`/`shadow_pop` & `jam_qjs_format_merged_stack` in `packages/runtime/c/aot_abi.c` & `packages/runtime/c/qjs_adapter.c`) and merge AOT shadow-stack TS `file:line:col` frames with QuickJS-NG stack frames on `Error` construction.

- [x] **Density & architecture hardening (informed by `../jam-qjs`):**
  - Clean self-re-execed `jam-zygote` process (cleared host environment, `RLIMIT_CORE=0`, `RLIMIT_FSIZE=0`, Linux `PR_SET_PDEATHSIG(SIGKILL)`, `mallopt`/`malloc_trim(0)`/`malloc_zone_pressure_relief`, single `poll(2)` loop).
  - `JAM_WORKER_FLAG_PURE_AOT`: pure AOT workers skip QuickJS-NG completely (dropping live worker heap from `282 KB` → **`24 KB`**, `880 KB` macOS physical footprint — just `32 KB` above an empty C `fork()` process); hybrid workers instantiate a fresh post-fork `JSRuntime` (independent OS CSPRNG entropy per tenant), shrink Tier-2 arena to `4 KiB` initial, and run `JS_RunGC()` + heap trim after request #1.
  - Build-time QuickJS-NG bytecode precompilation (`@jam_fallback_bc` + `JAM_WORKER_FLAG_HAS_BYTECODE` via `JS_WriteObject(..., JS_WRITE_OBJ_BYTECODE | JS_WRITE_OBJ_STRIP_SOURCE)` and `JS_ReadObject()` + `JS_EvalFunction()`).
  - AST-span ESM rewriting (`collect_esm_rewrites` in `packages/compiler/src/bundler/bundle.blood`) handling multiline `import`/`export` forms without string-literal false positives.
  - Clean `JS_SetContextOpaque` + `JS_NewCFunctionMagic` dual-entrypoint thunk dispatch (`packages/runtime/c/qjs_adapter.c`).
  - Non-blocking `poll(2)` multiplexed multi-client HTTP/1.1 keep-alive host proxy (`packages/runtime/src/host/http_host.blood`).

**Acceptance check (PASSED).**
1. **Correctness & differential tests (`packages/runtime/src/build/build_tests.blood` and compiler sibling tests):** Verified `package.json` `exports` (`worker`/`browser`/`import`/`require`, wildcards, scoped packages), `define` folding & DCE, AST-span multiline ESM `import`/`export`, circular CJS/ESM + JSON + `eval()` + build-time precompiled bytecode (`@jam_fallback_bc`) + `JS_NewCFunctionMagic` AOT thunks (`@jam_qjs_fastScale`), `JAM_WORKER_FLAG_PURE_AOT` zero-QJS execution, fixpoint shapes/devirt/captures/escape analysis, `as any` type lies + `JSON.parse` guarded specialization, and merged `.jam_frames` TS `file:line:col` stack traces.
2. **Memory safety & concurrency suite:** All 13 tests (including 10,000-request mixed `JSON.parse` / `as any` deopt / exception handle stress test with `JS_FreeRuntime` refcount leak assertion) pass under normal, `--asan`, and `--ubsan` runs with `0` lint findings, plus concurrent multi-client HTTP/1.1 keep-alive verified without head-of-line blocking.

---

## Milestone 3 — Hardened Linux sandbox, preemption & build security

Make the runtime safe to execute hostile, untrusted tenant code in production.

- [x] Implement **Linux worker lockdown** (`packages/runtime/c/sandbox_linux.c`,
  `packages/runtime/c/seccomp_bpf.c`, `packages/runtime/c/sandbox.h`) executed after `fork()` +
  `dlopen()` and before untrusted module init:
  - `unshare` namespaces (`CLONE_NEWUSER`, `CLONE_NEWNET`, `CLONE_NEWIPC`,
    `CLONE_NEWUTS`) + uid/gid maps + full capability drop (`PR_CAPBSET_DROP`,
    `PR_CAP_AMBIENT_CLEAR_ALL`, `capset` v3).
  - `cgroups v2` attachment helper per worker (`memory.max`, `cpu.max`,
    `pids.max`, `cgroup.procs`).
  - `PR_SET_PDEATHSIG(SIGKILL)`, `PR_SET_DUMPABLE(0)`, `PR_SET_NO_NEW_PRIVS`,
    `PR_SET_MDWE`, and strict portable classic-BPF **`seccomp-bpf` allowlist**
    (`x86_64` & `aarch64`) permitting only memory (W^X enforced on
    `mmap`/`mprotect`), poll/epoll/timer (`setitimer`), futex, self-only
    `tgkill`, and already-open IPC FD operations (blocking `open`/`openat`,
    `socket`, `connect`, `execve`, `fork`, `clone`, x32 ABI, and foreign
    `AUDIT_ARCH`).
  - Read-only sealed `memfd` helper (`jam_sandbox_create_sealed_memfd`) for
    zero-filesystem-visibility `.so` loading on Linux.
- [x] Verify **macOS dev-mode parity** (`packages/runtime/c/sandbox_macos.c`) using
  `setrlimit` (`RLIMIT_CORE=0`, `RLIMIT_FSIZE=0`, `RLIMIT_NOFILE=64`),
  `SIGXFSZ=SIG_IGN`, honest `macos-process-only` posture reporting, and
  identical IPC/runtime semantics.
- [x] Implement **belt-and-suspenders preemption**:
  - Emit monotonic atomic interrupt-flag polls on LLVM loop backedges and
    non-leaf prologues (`load atomic i8 ... monotonic` + `@llvm.expect.i1`),
    throwing a catch-proof `JamTimeoutError` (HTTP `408`) that aborts only the
    timed-out request while keeping the worker alive for subsequent traffic.
  - Wire QuickJS-NG's `JS_SetInterruptHandler` to the same per-request flag
    with catch-proof timeout propagation and zero handle/refcount leaks.
  - Add per-request `setitimer(ITIMER_REAL)` + host `poll()` watchdog `SIGKILL`
    backstop (`jam_worker_request_with_deadline`) killing the worker process
    group if a worker fails to yield within the grace window.
- [x] Implement **ephemeral sandboxed deploy-time builds & artifact verifier**:
  - `package.json` manifest auditor (`audit_package_json`) rejecting dangerous
    npm lifecycle scripts (`preinstall`, `install`, `postinstall`, `prepare`,
    etc.) and canonical `--ignore-scripts` install helper (`safe_npm_install_args`).
  - Ephemeral `clang` runner with strict `RLIMIT_CPU`, `RLIMIT_FSIZE`, and
    `RLIMIT_CORE=0` caps.
  - Zero-execution static **ELF64 & Mach-O 64-bit artifact verifier**
    (`packages/compiler/src/security/artifact_verify.blood`, `jam verify <worker.dylib|.so|package.json>`)
    automatically run after build and before `jam_zygote_spawn()`, rejecting
    binaries with `W^X` segments, executable stacks, external imports outside
    the minimal compiler-rt/`jam_*` whitelist, or missing `jam_worker_descriptor`.

**Acceptance check.** Automated **adversarial security suite**
(`packages/runtime/src/security/build_guard_tests.blood` and `packages/compiler/src/security/artifact_verify_tests.blood`, 19/19 tests passing native, `--asan`, and
`--ubsan` on macOS; Linux kernel enforcement verified via portable classic-BPF
VM emulation on macOS and ready for live Linux kernel run):
1. Infinite native LLVM loop (`while (true) {}`) and infinite QuickJS fallback
   loop (even wrapped in `try/catch`) both abort cleanly within deadline with
   HTTP `408` `JamTimeoutError` while the same worker immediately serves the
   next HTTP `200` request; host watchdog `SIGKILL` terminates an unresponsive
   worker cleanly.
2. Memory bombs (Tier-2 arena string doubling + QuickJS `Uint8Array` heap
   exhaustion) return HTTP `507` `JamMemoryLimitError`, recover on subsequent
   requests, and leave sibling tenants unaffected.
3. Cross-arch (`x86_64` & `aarch64`) `seccomp-bpf` allowlist probes confirm
   `open`/`openat`, `socket`, `connect`, `fork`, `clone`, `execve`, `W+X`
   `mmap`/`mprotect`, foreign-PID `tgkill`, x32 ABI, and foreign `AUDIT_ARCH`
   all trigger `SECCOMP_RET_KILL_PROCESS` (`SIGSYS`).
4. Maliciously crafted `.dylib`/ELF64 binaries (extra `system` libc import,
   `W+X` segments, missing `jam_worker_descriptor`) and `package.json` uploads
   with `postinstall` scripts are rejected by `jam verify`, `jam build`, and
   `jam_zygote_spawn()`.

---

## Milestone 4 — Streaming IPC & WPT-verified WinterCG Web Standards (4A–4F)

Add concurrent async I/O and the Web Standard APIs real Workers need in six
small, independently testable chunks (all buildable and verifiable on macOS).
Core Web API logic is implemented in **standalone native Blood packages** (zero
QuickJS dependency, CoW-clean with no mutable global caches) and exposed to
`jam` via a thin dual-binding layer: `JamHostApi` (so
`JAM_WORKER_FLAG_PURE_AOT` workers never initialize QuickJS-NG) plus thin
QuickJS-NG `globalThis` class wrappers so AOT and fallback JS share one source
of truth.

### Milestone 4A — Concurrent `stream_id` multiplexing & CPU-time preemption

- [x] **Concurrent `stream_id` multiplexing & credit-based backpressure (`packages/runtime/src/ipc/host_ipc.blood`, `packages/runtime/src/ipc/worker_loop.blood`, `packages/runtime/src/host/http_host.blood`):**
  - Drive multiple suspended async coroutines and QuickJS-NG Promises
    concurrently on a single worker `epoll`/`kqueue` loop so an `await fetch()`
    never blocks other requests on the same worker.
  - Add per-`stream_id` `WINDOW_UPDATE` credits for bounded streaming request
    and response bodies (SSE, large uploads, LLM token streams) with strict
    frame/header/body size caps.
- [x] **CPU-time vs. wall-time preemption split:**
  - Bill compute preemption against CPU time (`ITIMER_VIRTUAL` /
    `CLOCK_PROCESS_CPUTIME_ID`) while keeping a separate wall-clock timeout so
    waiting on async I/O (`await fetch()`) does not falsely trigger CPU timeout.

**Acceptance check (4A).** Concurrent multiplexed requests never head-of-line
block on a single worker; `WINDOW_UPDATE` backpressure caps in-flight memory
under slow readers; I/O-waiting requests outlive the CPU-time budget without
false HTTP `408`s while tight CPU loops still abort cleanly.

### Milestone 4B — Native Blood `URL`, Encoding, `JSON` & `Buffer`

- [x] **Standalone native Blood packages (zero QuickJS dependency):**
  - WHATWG `URL` & `URLSearchParams`.
  - WHATWG `TextEncoder` & `TextDecoder` (UTF-8, `fatal`, `ignoreBOM`,
    streaming decoder state) plus `atob` / `btoa`.
  - `JSON` (`parse` / `stringify`) backed by Blood's `std.json`.
  - Minimal Node `Buffer` (UTF-8 / Base64 / Hex encode/decode, slicing, concat).
- [x] **Thin dual-binding layer in `jam` (`packages/runtime/src/web/web_bridge.blood`, `packages/web/src/web_globals.blood`, `packages/web/js/*.js`, `tools/wpt/manifest.json`, `packages/runtime/c/web_bridge.*`, `packages/runtime/c/web_qjs.*`):**
  - Expose native Blood implementations via `JamHostApi` (reverse-FFI / C-ABI
    function pointers) for pure-AOT workers and via thin QuickJS-NG
    `globalThis` wrappers for hybrid workers.

**Acceptance check (4B — WPT).** Passes:
- `.cache/wpt/url/` (`urltestdata.json`, `setters_tests.json`, `toascii.json`,
  `urlsearchparams-*.any.js` inside `tools/wpt/manifest.json`)
- `.cache/wpt/encoding/` (`textencoder-*.any.js`, `textdecoder-*.any.js`, UTF-8
  BOM/fatal/streaming tests inside `tools/wpt/manifest.json`)
- `.cache/wpt/html/webappapis/atob/` (defined in `tools/wpt/manifest.json`)

Verified both standalone in Blood (zero QuickJS) and inside `jam` across
pure-AOT (zero QuickJS init) and QuickJS-NG fallback workers.

### Milestone 4C — Native Blood WebCrypto

- [ ] **Standalone native Blood WebCrypto package (zero QuickJS dependency, backed by BoringSSL/OpenSSL):**
  - `crypto.getRandomValues`, `crypto.randomUUID`.
  - `crypto.subtle`: `digest`, `sign`/`verify`, `encrypt`/`decrypt`,
    `generateKey`, `importKey`/`exportKey` (JWK/SPKI/PKCS8/raw), and
    `deriveBits`/`deriveKey` across SHA-256/384/512, HMAC, AES-GCM/CBC/CTR,
    RSA-PSS/RSASSA-PKCS1-v1_5/RSA-OAEP, ECDSA/ECDH (P-256/P-384), HKDF, and
    PBKDF2.
- [ ] **Thin AOT (`JamHostApi`) & QuickJS-NG `globalThis.crypto` bindings.**
- [ ] **Replay/durability seams (Milestone 7 prep):**
  - Route all entropy (`crypto.getRandomValues`, `crypto.randomUUID`, key
    generation) through a single injectable **Clock & Entropy seam** on
    `JamHostApi` / `JamRequestCtx` rather than scattered direct OS
    `getrandom()` calls.
  - Represent `CryptoKey` objects behind **opaque per-request integer handle
    IDs** rather than raw C/Blood heap pointers inside user-visible objects or
    coroutine frames.

**Acceptance check (4C — WPT).** Passes `.cache/wpt/WebCryptoAPI/` (as mapped in `tools/wpt/manifest.json`)
(`getRandomValues.any.js`, `randomUUID.https.any.js`, `digest/`,
`sign_verify/`, `encrypt_decrypt/`, `generateKey/`, `import_export/`,
`derive_bits_keys/`) both standalone in Blood and inside `jam` (pure-AOT +
QuickJS-NG).

### Milestone 4D — Events, Abort, Timers, `console`, `structuredClone` & Node shims

- [ ] **Core event & scheduling primitives:**
  - Native Blood core for `EventTarget`/`Event`, `AbortController`/`AbortSignal`
    (`abort`, `timeout`, `any`), `setTimeout`/`clearTimeout` (wired to worker
    event loop), `queueMicrotask`, and `console`.
  - Minimal Node shims: `events` (`EventEmitter`) and `process.env`.
  - `structuredClone` (native Blood fast path for primitives/typed arrays/plain
    data + QuickJS-NG graph cloner for arbitrary JS `Map`/`Set`/`RegExp`,
    circular references, and `ArrayBuffer` transfer lists).
- [ ] **Replay/durability seams (Milestone 7 prep):**
  - Route all clocks & randomness (`Date.now`, `performance.now`,
    `Math.random`, `setTimeout` deadlines) through the shared injectable
    **Clock & Entropy seam** on `JamHostApi` / `JamRequestCtx` (which also
    backs Milestone 5 Spectre timer coarsening).
  - Keep timers and `AbortSignal` registrations behind **opaque per-request
    integer handle IDs** and drive timer wakeups through explicit scheduler /
    IPC events.

**Acceptance check (4D — WPT).** Passes:
- `.cache/wpt/dom/events/` (`EventTarget-*.any.js` inside `tools/wpt/manifest.json`)
- `.cache/wpt/dom/abort/` (`AbortController-*.any.js`, `AbortSignal-*.any.js` inside `tools/wpt/manifest.json`)
- `.cache/wpt/html/webappapis/timers/` and `.cache/wpt/html/webappapis/microtask-queuing/` (mapped in `tools/wpt/manifest.json`)
- `.cache/wpt/html/webappapis/structured-clone/` (Workers-relevant subset inside `tools/wpt/manifest.json`)
- `.cache/wpt/console/` (mapped in `tools/wpt/manifest.json`)

### Milestone 4E — WHATWG Streams (`ReadableStream`, `WritableStream`, `TransformStream`)

- [ ] **Native Blood byte-stream core + thin JS/QuickJS WHATWG Streams layer:**
  - Native Blood zero-copy byte-stream ring buffer & backpressure queue engine
    (driving IPC HTTP/SSE/LLM streaming bodies directly).
  - Thin JS/QuickJS-NG layer over the native core implementing full WHATWG
    Streams semantics: custom user `start`/`pull`/`cancel`/`write`/`transform`
    callbacks, `pipeTo`/`pipeThrough`, `tee()`, queuing strategies,
    `Symbol.asyncIterator`, and BYOB readers.
  - Expose native byte-stream rings behind **opaque per-request integer handle
    IDs** (never raw heap pointers embedded in coroutine frames or QuickJS
    opaque slots) so Milestone 7 can cleanly distinguish hibernatable vs.
    live-stream handles.

**Acceptance check (4E — WPT).** Passes `.cache/wpt/streams/` (`readable-streams/`,
`writable-streams/`, `transform-streams/`, `readable-byte-streams/`, `piping/`,
`queuing-strategies-*.any.js` as registered in `tools/wpt/manifest.json`) plus `jam` multiplexed SSE / large-body
backpressure tests.

### Milestone 4F — `Headers`, `Request`, `Response`, outbound `fetch()`, `ctx.waitUntil()` & `env` bindings

- [ ] **Native Blood `Headers`, `Request`, and `Response` models** (exposed via
  both `JamHostApi` for pure-AOT workers and QuickJS-NG `globalThis`).
- [ ] **Standalone SSRF-safe host egress proxy for outbound `fetch()`:**
  - TLS termination, connection pooling, DNS resolution with IP pinning
    (anti-DNS-rebinding), configurable allow/deny policies, and strict **SSRF
    protection** blocking loopback, RFC1918, IPv6 link-local/ULA,
    `::ffff:127.0.0.1`, cloud metadata `169.254.169.254`, and unsafe 30x
    redirects.
- [ ] **`ctx.waitUntil()` & capability-scoped `env` bindings:**
  - `ctx.waitUntil()` lifecycle tracking (bounded background promises drained
    before Tier-2 arena reset / worker shutdown).
  - Generic capability-scoped `env` binding RPC over IPC (secrets + reference
    tenant-isolated KV / SQLite host adapters) rather than ambient authority.
- [ ] **Replay/durability seams (Milestone 7 prep):**
  - Back `Headers`, `Request`, `Response`, and outbound `fetch()` bodies with
    **opaque per-request integer handle IDs**.
  - Enforce that **every nondeterministic host → worker input** (inbound
    request, `fetch()` response, `env` RPC response, timer tick, and optional
    request clock/PRNG seed) enters exclusively as a self-contained binary IPC
    frame on the `socketpair` — never via out-of-band env vars or unframed
    shared memory.

**Acceptance check (4F — WPT & security).**
1. Passes `.cache/wpt/fetch/api/headers/`, `.cache/wpt/fetch/api/request/`,
   `.cache/wpt/fetch/api/response/`, and local-server `.cache/wpt/fetch/api/basic/`,
   `.cache/wpt/fetch/api/redirect/`, and `.cache/wpt/fetch/api/abort/` (all defined in `tools/wpt/manifest.json`).
2. Egress & lifecycle integration tests verify blocked SSRF targets/redirects
   (`127.0.0.1`, `::ffff:127.0.0.1`, `169.254.169.254`), streaming `fetch()`
   request/response bodies with backpressure, `await fetch()` surviving beyond
   the CPU-time budget, and `ctx.waitUntil()` draining before arena reset.

---

## Milestone 5 — Multi-tenant supervisor, real-world AOT compatibility & DX

Turn the single-worker runtime into a multi-tenant platform capable of running
real-world TypeScript frameworks with supply-chain signing, observability, and
fuzz testing.

- [ ] **Multi-tenant host router & worker pool supervisor (`packages/runtime/src/host/`):**
  - Route incoming HTTP by `Host` / path / tenant ID across thousands of
    isolated workers (designed to sit cleanly behind Envoy/Pingora/Caddy for
    edge TLS & HTTP/2, with health checks and graceful request draining).
  - Scale-to-zero cold spawning via zygote, warm worker pooling, per-tenant
    concurrency limits, and LRU eviction of idle workers under host memory
    pressure.
  - Automatic recovery and crash-loop backoff when workers exit or are killed
    by the watchdog/OOM killer, plus atomic zero-downtime deploys/rollbacks
    (swap tenant → artifact hash and drain old workers, while allowing old
    signed `.so` hashes to remain pinned in the artifact store for future
    in-flight/hibernated continuations).
- [ ] **Real-world JS/TS compatibility & per-function hybrid AOT (`packages/compiler/src/ir/`, `packages/compiler/src/llvm/`):**
  - Per-function hybrid lowering so a single unsupported construct demotes only
    that function to QuickJS-NG instead of the whole worker.
  - Expand native AOT lowering: closed-world object/record shapes (using
    `packages/compiler/src/analysis/fixpoint.blood` layouts), `Array<T>`/`Uint8Array`, `for`/`for..of`,
    closures with captured environments, `try/catch/finally`, `switch`, and
    direct LLVM IR calls into the native Blood `JSON`, `Headers`, and `URL`
    host fast paths.
  - Make AOT `async` coroutine frames **self-describing & ASLR-independent**
    (Milestone 7 prep): add a `u32 frame_type_id` frame header, store
    `on_done_fn` as an index into a static `.rodata` `@jam_async_frames`
    descriptor/dispatch table (`{ resume_fn, frame_size, field_offsets[],
    field_type_tags[] }`), and generalize `JamAsyncResumeFn` from `double` to
    a tagged result (`{ tag, payload, is_rejected }`).
  - Gate CI on real-world framework apps (**Hono**, **Zod**, **`jose`**, and
    **React SSR**) plus differential tests against QuickJS-NG/Node.
- [ ] **Supply-chain & build hardening (`packages/compiler/src/bundler/`, `packages/compiler/src/security/`):**
  - Enforce strict workspace-root path canonicalization and symlink confinement
    in `packages/compiler/src/bundler/resolve.blood` (blocking `../` traversal).
  - Embed a canonical 32-byte `artifact_hash` in `JamWorkerDescriptor`, sign
    verified `.so`/`.dylib` artifacts with an Ed25519 build-pipeline key, and
    verify the signature in the host before loading.
  - Coarsen high-resolution timers (`performance.now()`, `Date.now()`) exposed
    to untrusted tenant code via the shared Clock & Entropy seam (Spectre
    side-channel mitigation).
- [ ] **Observability, local DX & fuzzing:**
  - Rate-limited per-tenant `console.log` streaming over IPC, Prometheus /
    OpenTelemetry metrics (cold-start p50/p99, active workers, RSS/PSS,
    preemption and OOM counters, egress latency), and source-mapped
    `.jam_frames` traces.
  - `jam dev` watch/hot-reload workflow (fast `-O0`/`-O1` compile mode) and a
    declarative JSON/JSONC config file (`jam.json` / `jam.jsonc` and
    `wrangler.jsonc` subset, no TOML), parsed via a byte-offset-preserving
    JSONC preprocessor (stripping `//` & `/* */` comments and trailing commas)
    on top of Blood's `std.json`.
  - Continuous fuzzing of the IPC framing decoder, ELF64/Mach-O verifier, and
    AOT compiler on malformed inputs.

**Acceptance check.**
1. Real Hono + Zod + JWT (`jose`) + streaming SSR apps deploy cleanly via
   `jam build`, pass Ed25519 + ELF64/Mach-O verification, and run end-to-end
   behind the multi-tenant pool supervisor.
2. Scale-to-zero & eviction test boots 500 distinct tenant workers under a tight
   host RAM cap, proving graceful LRU eviction, crash-loop recovery, atomic
   zero-downtime deploy draining, and `< 5 ms` cold revival.
3. Fuzzers run clean with zero crashes or UB under `--asan` and `--ubsan`.

---

## Milestone 6 — Live Linux kernel verification, build sandboxing & production soak

Validate all Linux-only kernel isolation, build-sandbox, density, and long-run
stability guarantees on real `x86_64` and `aarch64` Linux machines / CI.

- [ ] **Live Linux worker sandbox & zero-FS loading (`packages/runtime/c/sandbox_linux.c`, `packages/runtime/c/zygote.c`):**
  - Wire sealed `memfd_create` + `SCM_RIGHTS` FD passing +
    `dlopen("/proc/self/fd/N")` + empty read-only `pivot_root` end to end so
    workers have zero filesystem visibility and zero disk TOCTOU.
  - Run real kernel adversarial tests on Linux CI (`x86_64` & `aarch64`)
    confirming `openat`, `socket`, `connect`, `fork`, `clone`, and `execve`
    terminate immediately with `WTERMSIG == SIGSYS`.
  - Verify live `cgroups v2` (`memory.max`, `cpu.max`, `pids.max`) hard caps
    under memory/CPU/fork bomb workloads.
- [ ] **Linux deploy-time build sandbox:**
  - Run untrusted deploy builds (`jam_ts` + bundler + `clang`) inside an
    ephemeral, network-less Linux sandbox (Bubblewrap/nsjail/microVM) with
    strict wall-clock, RAM, disk, and output caps, emitting Ed25519-signed
    `.so` artifacts for `memfd` loading.
- [ ] **Linux density, 24-hour soak & continuous CI benchmarks:**
  - Measure real `smaps_rollup` PSS across 1,000+ live workers on Linux to
    verify the **>3,000 workers/GiB** density target.
  - Run a **24-hour Linux multi-tenant soak test** verifying flat RSS, zero FD
    leaks, and zero zombie processes.
  - Run continuous Linux CI benchmarks tracking cold start, 1,000-worker PSS
    density, p50/p99 latency, and sustained req/s against **Bun AOT**,
    **QuickJS-NG**, and **Cloudflare `workerd`**.

**Acceptance check.**
1. Linux CI (`x86_64` & `aarch64`) passes the full test suite with live
   `SIGSYS` syscall-escape enforcement, `memfd` + `pivot_root` loading, and
   `cgroups v2` memory/CPU/PID hard caps.
2. Untrusted Hono + Zod + `jose` + React SSR deploys compile inside the
   ephemeral network-less Linux build sandbox and boot via signed `memfd`
   artifacts.
3. Measured `smaps_rollup` PSS supports **>3,000 workers/GiB**, and the 24-hour
   Linux soak test holds flat RSS with zero FD/zombie leaks while meeting all
   latency and density targets in [docs/architecture.md](docs/architecture.md).

---

## Milestone 7 — Compiler-native durable continuations & deterministic time-travel replay

Exploit `jam`'s explicit LLVM coroutine state machines, contiguous Tier-2
request arenas, opaque handle tables, and 100% host-proxied IPC to unlock
bit-exact production request replay and zero-RAM hibernatable `async`
continuations across hosts.

- [ ] **Bit-exact production time-travel replay (`jam replay <capture.jrec>`):**
  - Add an optional, zero-overhead-when-disabled host IPC frame tap recording
    the inbound request, `fetch()` / `env` RPC responses, timer events,
    Clock & Entropy stream, and pinned `artifact_hash` into a compact `.jrec`
    capture file.
  - Build `jam replay <capture.jrec>` to load the exact pinned `.so`/`.dylib`
    locally and deterministically re-execute the recorded IPC + Clock/Entropy
    stream, reproducing exact responses, exceptions, and `.jam_frames` traces.
- [ ] **Compiler-native durable `async` continuations (`jam.sleep`, `jam.waitForEvent`):**
  - Implement portable continuation snapshot & restore using the `.rodata`
    `@jam_async_frames` field descriptors (`frame_type_id`, `state`, typed
    spilled locals), Tier-2 bump-arena pointer relocation, opaque handle
    validation (rejecting unserializable live streaming handles with a clear
    error), and `JS_WriteObject` / `JS_ReadObject` serialization for hybrid
    QuickJS-NG frames.
  - Hibernate suspended durable requests to host storage (0 bytes worker RAM)
    pinned to `artifact_hash`, and resume them later—even on a different host
    with different ASLR layout—by spawning the pinned artifact from the zygote,
    rehydrating the frame chain + arena, and invoking `resume()`.

**Acceptance check.**
1. A production-style failing request involving `fetch()`, `crypto.randomUUID()`,
   `Date.now()`, and timers is captured to a `.jrec` file and replayed via
   `jam replay` with byte-identical output and `.jam_frames` stack trace across
   repeated runs.
2. An `async` worker awaiting `jam.sleep(...)` and `jam.waitForEvent(...)`
   serializes its coroutine chain + Tier-2 arena, terminates the worker process
   (0 bytes RAM), survives a new deploy of a different `artifact_hash`, and
   resumes cleanly in a fresh worker process (different PID/ASLR) to completion
   with zero leaks under `--asan` and `--ubsan`.
