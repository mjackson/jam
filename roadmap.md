# jam implementation roadmap

Jam is an ahead-of-time (AOT) compiled, multi-tenant TypeScript/JavaScript
Workers runtime built in Blood on top of [`tsb`](../tsb), LLVM IR, QuickJS-NG,
and zygote-forked Linux process sandboxes. See
[docs/architecture.md](docs/architecture.md) for the full architecture spec.

**Current milestone** — **Milestone 0 complete!** `tsb`'s read-only Semantic
API is exposed, `jam` links directly to `../tsb` in Blood, QuickJS-NG and our
Tier-2 bump arena C11 glue pass under ASan and UBSan, and `jam preflight`
verifies LLVM IR → PIC shared-library compilation. Next up is **Milestone 1**
(the end-to-end vertical slice and first benchmark gate against Bun 1.5 and
QuickJS-NG).

Checked boxes describe delivered and verified capabilities. Open boxes describe
remaining work. Every milestone has an explicit **Acceptance check** that must
pass before moving on.

## Build order

1. **Validate the thesis early (Milestones 0–1).** Get a single typed
   `async fetch(req)` worker compiling through `tsb` → LLVM IR → `.so`/`.dylib`
   → zygote + IPC and measure cold start, RSS, and req/s before building the
   full runtime surface.
2. **Achieve full JS/TS + npm soundness (Milestone 2).** Add whole-program
   bundling, guarded QuickJS-NG fallback, escape analysis, and stack traces,
   verified differentially against QuickJS-NG/Node.
3. **Lock down the sandbox (Milestone 3).** Enforce Linux namespaces, cgroups,
   seccomp, loop preemption, and build-time artifact verification with active
   adversarial tests.
4. **Deliver the v1 Workers platform (Milestone 4).** Implement WinterCG APIs,
   Node shims, all v1 host-proxied capabilities, and scale-to-zero pooling.
5. **Optimize for peak speed and density (Milestone 5).** Push devirtualization,
   zero-copy streaming, `io_uring`, and continuous benchmark parity/leadership.

---

## Milestone 0 — `tsb` Semantic API seam & repository scaffold

- [x] Finalize [docs/architecture.md](docs/architecture.md) covering the
  compiler, memory model, sandbox, IPC protocol, and capability set.
- [x] Expose a read-only public Semantic API in [`../tsb`](../tsb):
  - Make syntax types public (`Span`, `Syntax`, `Operator`, `Node`, `Parsed`,
    `spelling`).
  - Make binder types public (`Bindings`, `Symbol`, `Scope`, `Reference`,
    `Site`, symbol flag constants, lookup helpers).
  - Add `check_program_semantic(mut program, options) -> SemanticProgram`
    retaining the `Type` arena (`Form`, `Type`, `Field`, intrinsic IDs) and a
    per-file map of declared and **flow-narrowed** expression types keyed by
    `(file_id, byte_offset)`.
- [x] Verify `make test` (`check`, `lint`, and unit tests) in `../tsb` stays 100%
  green with zero regressions or lint warnings after exposing the Semantic API.
- [x] Initialize `~/Projects/jam` Blood package (`package.blood` depending on
  `../tsb`, `Makefile`, CI/check targets) and verify Blood builds against `tsb`.
- [x] Vendor pinned **QuickJS-NG** under `third_party/quickjs-ng/` and build
  a minimal C11 glue static library (`runtime/qjs_adapter.h/.c`,
  `runtime/aot_abi.h/.c`) linked cleanly on both Linux and macOS.
- [x] Add toolchain preflight checks for `opt`, `llc`, and `clang` (verifying
  LLVM version, PIC `.so`/`.dylib` emission, and target triple detection).

**Acceptance check.** A Blood unit test in `jam` imports `tsb`, type-checks an
in-memory TypeScript module with flow narrowing (e.g. `typeof x === "number"`),
queries the narrowed type of an expression, and invokes a smoke-test C call
into QuickJS-NG—passing on both macOS and Linux with zero leaks.

---

## Milestone 1 — End-to-end vertical slice & first benchmark gate

Prove the core AOT + zygote + IPC pipeline end to end on a minimal typed
Worker before expanding language or API coverage.

- [x] Define **Jam SSA IR** (`src/ir/ir.blood`, `src/ir/lower.blood`) with explicit types (`f64`, `i32`,
  `i1`, `str`, `ptr`, `jam_val`), basic blocks, direct calls, and explicit
  allocation-tier tags (`Stack`, `RequestArena`, `Heap`).
- [x] Implement **day-one `async`/`await` state-machine lowering** (`src/ir/async.blood`, `src/llvm/emit.blood`):
  - Split `async` functions into Tier-2 arena-allocated coroutine frame structs (`state`, `ctx`,
    `on_done_frame`, `on_done_fn`, locals, and cross-suspension spilled SSA values), a `start` function, and a `switch`-dispatched
    `resume` function.
  - Drive synchronous/chained `await` continuations via tail-invoked `resume` and the worker scheduler trampoline.
- [x] Implement the **direct LLVM IR (`.ll`) emitter** (`src/llvm/emit.blood`, `src/llvm/build.blood`) for the
  vertical-slice subset:
  - Numeric/boolean math, conditionals, loops, strings, local variables, direct
    `fastcc` function calls, `async fetch(req)` state machines, zero-external-symbol `JamHostApi` vtable dispatch, and exported
    `jam_worker_descriptor`.
  - Driver invoking `clang -O3 -fPIC -shared` to produce `worker.so` (Linux) / `worker.dylib` (macOS).
- [x] Implement **Tier-2 per-request bump arena** in `runtime/aot_abi.c`
  (64 KB initial chunk, bounded growth, `O(1)` reset on request completion).
- [x] Implement the **pre-warmed zygote fork-server** (`runtime/zygote.c`, `src/runtime.blood`)
  with `fork()` → `dlopen()` → `kqueue`/`epoll` event loop serving concurrent requests.
- [x] Implement minimal **multiplexed binary IPC** (`runtime/ipc.c`) over Unix
  domain `socketpair` (`REQ_HEAD`, `REQ_BODY`, `RES_HEAD`, `RES_BODY`,
  `STREAM_END`, `SCM_RIGHTS` FD passing) and a minimal HTTP/1.1 keep-alive host proxy (`runtime/http_host.c`) with `Request` and
  `Response` objects.
- [x] Build the **Milestone 1 benchmark harness** (`bench/compare.py`, `bench/hello.ts`, `bench/compute.ts`, `bench/qjs_bench.c`, `jam bench`):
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

- [x] Build the **runtime module resolver & bundler** (`src/bundler/resolve.blood`, `src/bundler/bundle.blood`):
  - Walk `node_modules` JS/ESM/CJS (`package.json` `exports` with `"worker"`,
    `"browser"`, `"import"`, `"require"`, `"default"` priority conditions, subpath wildcards `./*`; legacy
    `browser`, `module`, `main` fields; scoped `@scope/pkg`).
  - Crawl `require(...)` calls inside expressions, dynamic `import()`, JSON
    modules, and re-exports (including circular ESM/CJS dependencies).
  - Perform whole-program linking, line-preserving `tsb`-AST TypeScript type stripping,
    ESM↔CJS interop registry (`__jam_req`), `define` constant folding, and dead-code elimination (DCE).
- [x] Implement **whole-program fixpoint analysis** (`src/analysis/fixpoint.blood`, `jam analyze <worker.ts>`):
  - Closed-world class & object-literal shape discovery (assigning fixed `shape_id` and field offsets).
  - Direct-call devirtualization for single-target call sites.
  - Closure capture analysis (lifting captured locals via `tsb.Bindings` function-scope hierarchy).
  - **Conservative static escape analysis:** fixpoint proving `NoEscape` (Tier-2
    per-request arena) vs. `MayEscape` (Tier-3 QuickJS heap) across global writes,
    returns, alias assignments, and untyped boundaries.
- [x] Implement **guarded specialization & QuickJS-NG fallback** (`src/ir/`, `src/llvm/emit.blood`, `runtime/qjs_adapter.c`):
  - Emit dual entrypoints (unboxed `fastcc` + boxed `@jam_qjs_*` thunk registered on `globalThis`) for exported/escaped typed numeric functions.
  - Insert lightweight tag guards (`llvm.expect.i1`) at `any`/untyped boundaries (`as any`, `JSON.parse`) with cold slow-path fallback to QuickJS-NG (`qjs_add_vals`) for zero undefined behavior.
  - Route unsupported dynamic constructs (`eval`, `with`, dynamic `arguments`, legacy CJS, npm packages) to QuickJS-NG seamlessly sharing the same `JSContext` and microtask queue (`JS_ExecutePendingJob`).
- [x] Implement **deterministic QuickJS handle cleanup** (`runtime/qjs_adapter.c`, `runtime/zygote.c`):
  - Request-scoped handle table (`req_handles` / `jam_qjs_release_request_handles`) guarantees every Tier-3 `JSValue` borrowed during a request is freed on request teardown (including thrown exceptions and deopt slow paths).
- [x] Embed the **`.jam_frames` static stack-trace table** (`@jam_frames_table` in `src/llvm/emit.blood`, `shadow_push`/`shadow_pop` & `jam_qjs_format_merged_stack` in `runtime/aot_abi.c` & `runtime/qjs_adapter.c`) and merge AOT shadow-stack TS `file:line:col` frames with QuickJS-NG stack frames on `Error` construction.

- [x] **Density & architecture hardening (informed by `../jam-qjs`):**
  - Clean self-re-execed `jam-zygote` process (cleared host environment, `RLIMIT_CORE=0`, `RLIMIT_FSIZE=0`, Linux `PR_SET_PDEATHSIG(SIGKILL)`, `mallopt`/`malloc_trim(0)`/`malloc_zone_pressure_relief`, single `poll(2)` loop).
  - `JAM_WORKER_FLAG_PURE_AOT`: pure AOT workers skip QuickJS-NG completely (dropping live worker heap from `282 KB` → **`24 KB`**, `880 KB` macOS physical footprint — just `32 KB` above an empty C `fork()` process); hybrid workers instantiate a fresh post-fork `JSRuntime` (independent OS CSPRNG entropy per tenant), shrink Tier-2 arena to `4 KiB` initial, and run `JS_RunGC()` + heap trim after request #1.
  - Build-time QuickJS-NG bytecode precompilation (`@jam_fallback_bc` + `JAM_WORKER_FLAG_HAS_BYTECODE` via `JS_WriteObject(..., JS_WRITE_OBJ_BYTECODE | JS_WRITE_OBJ_STRIP_SOURCE)` and `JS_ReadObject()` + `JS_EvalFunction()`).
  - AST-span ESM rewriting (`collect_esm_rewrites` in `src/bundler/bundle.blood`) handling multiline `import`/`export` forms without string-literal false positives.
  - Clean `JS_SetContextOpaque` + `JS_NewCFunctionMagic` dual-entrypoint thunk dispatch (`runtime/qjs_adapter.c`).
  - Non-blocking `poll(2)` multiplexed multi-client HTTP/1.1 keep-alive host proxy (`runtime/http_host.c`).

**Acceptance check (PASSED).**
1. **Correctness & differential tests (`src/milestone2_tests.blood`):** Verified `package.json` `exports` (`worker`/`browser`/`import`/`require`, wildcards, scoped packages), `define` folding & DCE, AST-span multiline ESM `import`/`export`, circular CJS/ESM + JSON + `eval()` + build-time precompiled bytecode (`@jam_fallback_bc`) + `JS_NewCFunctionMagic` AOT thunks (`@jam_qjs_fastScale`), `JAM_WORKER_FLAG_PURE_AOT` zero-QJS execution, fixpoint shapes/devirt/captures/escape analysis, `as any` type lies + `JSON.parse` guarded specialization, and merged `.jam_frames` TS `file:line:col` stack traces.
2. **Memory safety & concurrency suite:** All 13 tests (including 10,000-request mixed `JSON.parse` / `as any` deopt / exception handle stress test with `JS_FreeRuntime` refcount leak assertion) pass under normal, `--asan`, and `--ubsan` runs with `0` lint findings, plus concurrent multi-client HTTP/1.1 keep-alive verified without head-of-line blocking.

---

## Milestone 3 — Hardened Linux sandbox, preemption & build security

Make the runtime safe to execute hostile, untrusted tenant code in production.

- [ ] Implement **Linux worker lockdown** (`runtime/sandbox_linux.c`) executed
  after `fork()` + `dlopen()` and before untrusted module init:
  - `unshare` namespaces (`CLONE_NEWNET`, `CLONE_NEWNS`, `CLONE_NEWPID`,
    `CLONE_NEWUTS`, `CLONE_NEWIPC`) + empty read-only `pivot_root`.
  - `cgroups v2` attachment per worker (`memory.max`, `cpu.max`, `pids.max`).
  - `PR_SET_NO_NEW_PRIVS` + strict **`seccomp-bpf` allowlist** permitting
    only memory, epoll/timer, futex, and already-open IPC/shm FD operations
    (blocking `open`/`openat`, `socket`, `connect`, `execve`, `fork`, `clone`).
  - Load worker `.so` via read-only `memfd` so the worker never needs
    filesystem visibility.
- [ ] Verify **macOS dev-mode parity** (`runtime/sandbox_macos.c`) using
  `setrlimit` and identical IPC/runtime semantics.
- [ ] Implement **belt-and-suspenders preemption**:
  - Emit monotonic atomic interrupt-flag polls on LLVM loop backedges and
    non-leaf prologues (`load atomic i8 ... monotonic`), throwing a catch-proof
    `JamTimeoutError` that aborts only the timed-out request.
  - Wire QuickJS-NG's `JS_SetInterruptHandler` to the same per-request flag.
  - Add host watchdog `SIGKILL` backstop if a worker fails to yield within the
    grace window.
- [ ] Implement **ephemeral sandboxed deploy-time builds**:
  - Fetch `npm` dependencies with `--ignore-scripts`.
  - Run `tsb` + Jam + `opt`/`llc`/`clang` in a network-less ephemeral sandbox
    with strict CPU, RAM, disk, and `.so` output-size caps.
  - Implement **ELF / Mach-O artifact verifier** rejecting any `.so`/`.dylib`
    that imports symbols outside the `jam_*` ABI whitelist, contains `WX`
    segments, or lacks a valid `jam_worker_descriptor`.

**Acceptance check.** Run an automated **adversarial security suite** on Linux:
1. Infinite native LLVM loop (`while (true) {}`) and infinite QuickJS fallback
   loop both abort cleanly within deadline without dropping concurrent requests
   on the same worker.
2. Memory bomb (arena + QuickJS heap + `ArrayBuffer`) is stopped cleanly by
   soft limits and hard `cgroup v2` `memory.max` without affecting sibling
   tenants.
3. Syscall-escape probes (direct `openat`, `socket`, `connect`, `fork`,
   `execve`) terminate immediately via `SIGSYS` (`seccomp-bpf`).
4. Maliciously crafted `.so` / `package.json` uploads with `postinstall`
   scripts or extra `libc` imports are rejected by the build verifier.

---

## Milestone 4 — WinterCG Web Standards, Node shims & v1 capabilities

Turn the hardened runtime into a complete, usable multi-tenant Workers platform.

- [ ] Upgrade the **IPC layer** (`src/ipc/`) with per-`stream_id`
  credit-based backpressure (`WINDOW_UPDATE`) and optional `memfd`/POSIX `shm`
  ring buffers for zero-copy large HTTP bodies and streaming.
- [ ] Implement the **WinterCG Web Standards core** (`src/worker/`, native
  Blood/C fast paths):
  - `Request`, `Response`, `Headers`, `fetch`, `URL`, `URLSearchParams`.
  - `ReadableStream`, `WritableStream`, `TransformStream`.
  - `TextEncoder`, `TextDecoder`, `structuredClone`, `AbortController`,
    `EventTarget`, `console`, `setTimeout`/`clearTimeout`, `queueMicrotask`.
  - WebCrypto (`crypto.getRandomValues`, `crypto.subtle` HMAC/SHA/AES/RSA/ECDSA
    backed by native crypto).
- [ ] Implement **lightweight Node shims**: `Buffer`, `events` (`EventEmitter`),
  `process.env`, `util`.
- [ ] Implement all **v1 host-proxied capabilities** (`src/host/`):
  - **Outbound `fetch()`** with host-terminated TLS, configurable egress
    policies, and SSRF protection (blocking loopback, RFC1918, link-local, and
    cloud metadata IPs).
  - **`ctx.waitUntil()`** lifecycle tracking (deferring arena reset until
    bounded background promises settle) + structured telemetry/log batching.
  - **WebSockets & SSE** multiplexed over the worker IPC socketpair.
  - **KV storage binding** (`get`, `put`, `delete`, `list`) with strict tenant
    namespace isolation and quota checks.
  - **SQLite / relational storage binding** (`exec`, `query`, `batch`) with
    parameterized queries and tenant-isolated databases.
  - **Worker-to-worker service bindings** (direct host-routed IPC dispatch
    between tenant workers bypassing public HTTP).
- [ ] Implement the **Pool Manager** (`src/host/`):
  - Scale-to-zero cold spawning via zygote.
  - Per-tenant concurrency limits and horizontal scaling across multiple worker
    processes.
  - LRU eviction of idle worker processes under host memory pressure.

**Acceptance check.**
1. Web Platform / WinterCG conformance subset passes for `URL`, `Headers`,
   `Request`/`Response`, Streams, `TextEncoder`/`TextDecoder`, WebCrypto, and
   `Buffer`.
2. End-to-end integration tests exercise a multi-worker app using inbound HTTP,
   outbound `fetch()` (including blocked SSRF to `127.0.0.1` / `169.254.169.254`),
   `ctx.waitUntil()`, WebSocket echo, SSE streaming, KV, SQLite, and
   worker-to-worker service RPC.
3. Scale-to-zero and LRU eviction test boots 500 distinct tenant workers under
   a tight host RAM cap, verifying graceful eviction and `< 5 ms` cold revival.

---

## Milestone 5 — Peak performance, density tuning & production readiness

Push runtime throughput, build latency, and memory density to their limits.

- [ ] Optimize **AOT hot paths**:
  - Whole-program devirtualization and fixed-offset class/record structs with
    inline fast-path field loads.
  - Native Blood/C fast paths for `JSON.parse`, `JSON.stringify`, `Headers`,
    `URL`, and string concatenation avoiding QuickJS allocations.
  - Linux `io_uring` async networking on the host proxy + `memfd` zero-copy
    streaming end-to-end.
- [ ] Optimize **developer workflow (`jam dev`)**:
  - Fast `-O0`/`-O1` LLVM pipeline for sub-second edit-compile-reload cycles.
  - Content-hashed caching of compiled `node_modules` IR/object units across
    deploys.
- [ ] Run **fuzzing & 24-hour soak testing**:
  - Fuzz the IPC binary framing decoder, ELF verifier, and AOT compiler on
    malformed TS/JS inputs.
  - 24-hour continuous multi-tenant soak test verifying zero RSS drift, zero FD
    leaks, and zero zombie processes.
- [ ] Maintain a **continuous comparative benchmark suite** tracking cold
  start, 1,000-worker RSS density, p50/p99 latency, and sustained req/s against
  **Bun 1.5 AOT**, **QuickJS-NG**, and **Cloudflare `workerd`**.

**Acceptance check.** All target budgets from
[docs/architecture.md](docs/architecture.md) are met and reproduced on Linux
CI hardware: `< 5 ms` cold start, `< 2 MB` idle worker RSS post-CoW fork, zero
leaks across a 24-hour soak, and typed TS throughput matching or exceeding
Bun 1.5 AOT.
