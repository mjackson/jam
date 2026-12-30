# Jam Architecture Design

**Jam** delivers **zero-JIT, isolated JavaScript workers in under 1ms**—an ahead-of-time (AOT) compiled, multi-tenant TypeScript/JavaScript workers runtime built to pack thousands of OS-sandboxed workers onto a single machine with near-native throughput and no heavyweight JIT engine like V8 or JavaScriptCore.

Jam includes its own native TypeScript frontend in Blood (`packages/ts`, package `jam_ts`), compiling TypeScript and JavaScript workers at deploy time via **LLVM IR → `clang -c` → pure-Blood flat `JAM1` linker (`.jam`)**, backed by **QuickJS-NG** as a tiny, spec-compliant dynamic fallback runtime inside **isolated Linux worker processes forked from a pre-warmed template process** with `seccomp-bpf` and zero `dlopen()`.

---

## 1. Goals, Targets & Platform Matrix

### Primary Goals
1. **Strong untrusted-code isolation:** OS process boundary per tenant/worker with zero direct network or filesystem syscalls inside the worker.
2. **Extreme worker density:** Thousands of workers per host via shared read-only AOT machine code, shared read-only pages from a pre-warmed template process, and per-request bump arenas.
3. **Near-C speed on typed TypeScript:** Type-guided native LLVM machine code with unboxed primitives, fixed-layout structs, direct calls, and native `async`/`await` state machines—zero JIT warmup.
4. **Full modern JS/TS + `npm` compatibility:** Guarded specialization falls back cleanly to QuickJS-NG for untyped or dynamic JavaScript with zero undefined behavior.

### Target Budgets (Design North Stars)
| Metric | Target | Notes |
| :--- | :--- | :--- |
| Cold start (template process `fork` → first byte) | **< 1 ms** steady-state (**< 5 ms** pool revival SLA) | Pre-warmed template process + single `mmap()` of flat `.jam` image |
| Base worker binary + runtime footprint | **~2–6 MB** | vs. ~19 MB+ trimmed JSC / ~95 MB full JIT runtimes |
| Idle worker RSS (shared read-only pages across forks) | **< 1–2 MB** | Shared `.text` + base QuickJS-NG pages across forks |
| Worker density (Linux `smaps_rollup` PSS) | **> 3,000 workers/GiB** | Verified across 1,000+ live workers (Milestone 6) |
| Typed TS hot-path throughput | **≥ Bun 1.5 AOT** | LLVM `-O3` optimizations + zero refcounting on arena/stack values |
| Request arena teardown | **O(1) (< 1 µs)** | Single pointer reset after response + `waitUntil` finish |

### Platform Matrix
| Environment | Role | Isolation Primitives | Event Loop / Transport |
| :--- | :--- | :--- | :--- |
| **Linux (x86_64, ARM64)** | Production | `unshare`/namespaces (`CLONE_NEWNS` + `pivot_root` in Milestone 6), `cgroups v2`, `PR_SET_NO_NEW_PRIVS`, `seccomp-bpf`, `memfd` | `epoll`, Unix `socketpair` + `memfd` shm |
| **macOS (ARM64, x86_64)** | Local Dev | `fork` + anonymous unlinked FD + `MAP_JIT` + `setrlimit` (graceful non-Linux fallback) | `kqueue`, Unix `socketpair` + POSIX `shm` |

---

## 2. High-Level System Architecture

```mermaid
flowchart TD
    Upload["Untrusted Worker Upload (TS/JS + package.json)"]
    subgraph BuildSandbox["Deploy-Time Sandboxed Build (No Network, Strict Caps)"]
        Deps["Pre-fetched npm deps (--ignore-scripts)"]
        TSFront["jam_ts Frontend (Scan + Parse + Bind + Transpile)"]
        Bundler["Whole-Program Bundler & Linker"]
        Analyzer["Fixpoint Type, Escape & Capture Analysis"]
        Codegen["Jam SSA IR -> LLVM IR (.ll)"]
        LLVM["clang -O3 -c -fPIC -> Blood jam_linker"]
        Verify["JAM1 Verifier (Bounds + SHA-256 + Ed25519)"]
        Deps --> TSFront --> Bundler --> Analyzer --> Codegen --> LLVM --> Verify
    end
    Upload --> BuildSandbox
    Verify --> Store["Compiled Worker Artifact (.jam Flat Image)"]

    subgraph RuntimeHost["Jam Host Process (Blood + Native I/O)"]
        Ingress["HTTP / WS Ingress & Router"]
        Pool["Worker Pool Manager (Scale-to-Zero, Idle Eviction, Watchdog)"]
        CapProxy["Capability Proxy (fetch/SSRF, VFS / fs_mounts, WebSockets, Logs)"]
        Launcher["Pre-Warmed Worker Launcher"]
        Ingress --> Pool
        Pool --> Launcher
        Pool <--> CapProxy
    end

    Store -. "sealed memfd mmap() (zero dlopen)" .-> Worker1
    Launcher -- "fork() < 5ms" --> Worker1

    subgraph Worker1["Sandboxed Worker Process (seccomp + namespaces + cgroups, 0 Net/FS Syscalls)"]
        Loop["Single-Threaded Async Event Loop"]
        AOT["AOT Native Machine Code (.jam) + Static Stack Table"]
        Arena["Per-Request Bump Arenas (Tier 2)"]
        QJS["QuickJS-NG via Thin C Adapter (Tier 3 Fallback)"]
        VFS["Worker VFS + node:sqlite"]
        Loop <--> AOT
        AOT <--> Arena
        AOT <--> QJS
        Loop <--> VFS
    end

    CapProxy <== "Multiplexed Unix socketpair + optional memfd/shm" ==> Loop
```

### Workspace Layout (`~/Projects/jam`)
- **`packages/cli` (`jam`)** — Public `jam` CLI binary containing the entry points, command-line routing, and dev server/watch mode.
- **`packages/ts` (`jam_ts`)** — Zero-capability (`caps: []`) native TypeScript frontend: SIMD-accelerated scanner, flat `NodeId(u32)` AST parser, lexical binder, modern ESNext TS/JSX transpiler, and Source Map v3 encoder/decoder.
- **`packages/web` (`jam_web`)** — Pure-Blood WHATWG/WinterCG Web standard APIs (`URL`, `URLSearchParams`, `TextEncoder`/`TextDecoder`, `atob`/`btoa`, WebCrypto `crypto`/`SubtleCrypto`/`CryptoKey`, `WebHandleTable`, and Node `Buffer`), exporting typed `@c_fn` C-ABI entrypoints shared by QuickJS-NG and pure-AOT LLVM workers, plus precompiled JS/TS built-in modules (`packages/web/builtins/` → `packages/web/src/web_builtins_gen.blood`).
- **`packages/compiler` (`jam_compiler`)** — The bundler, SSA IR compiler, LLVM IR generator, pure-Blood `JAM1` linker, and static artifact verifier (with typed SSA analysis planned in Milestone 7).
- **`packages/runtime` (`jam_runtime`)** — High-performance runtime and sandbox: event loop, pre-warmed worker launcher process (copy-on-write fork server), Linux namespace/capabilities/seccomp/macOS-fallback sandboxing, streaming backpressured host-worker IPC multiplexer, and HTTP/1.1 non-blocking host proxy.
- **`tools/wpt` (`jam_wpt`), `tools/node_compat` (`jam_node_compat`), `tools/gen_builtins` (`jam_gen_builtins`), `tools/bench` (`jam_bench`), `tools/ts_conformance` (`jam_ts_conformance`) & `tools/aot_conformance` (`jam_aot_conformance`)** — Internal test, build-time generator, benchmark, and conformance drivers.

### Directory Layout (`~/Projects/jam`)
```text
jam/
├── workspace.blood               # Blood workspace manifest (all 5 packages and 3 tools)
├── AGENTS.md                     # Blood-first language boundary & mechanical C guardrails
├── DESIGN.md                     # System Architecture Design spec (this document)
├── ROADMAP.md                    # Step-by-step Milestones and acceptance criteria
├── scripts/
│   ├── check_c.py                # C allowlist, -Werror, nm -u, clang --analyze
│   └── setup_wpt.py              # Sets up Web Platform Tests fixtures and resources
├── docs/
│   └── README.md                 # Jam User Guide (book-style chapters)
├── packages/
│   ├── ts/                       # Pure zero-capability TypeScript frontend (`jam_ts`, `caps: []`)
│   │   └── src/
│   │       ├── api.blood         # Public API entry points
│   │       ├── diagnostics.blood # Scanner/Parser diagnostics
│   │       ├── syntax/           # SIMD-accelerated lexer, parser, JSX, recover, flat AST
│   │       ├── binder/           # Lexical scope binder, module export resolver, symbols, binder.blood
│   │       └── emit/             # Checker-free TS/JSX ESNext transpiler & Source Map v3 encode
│   ├── web/                      # Standalone native Web Standards & precompiled built-ins (`jam_web`)
│   │   ├── builtins/             # JS/TS built-in sources (`node/path.ts`, `manifest.json`)
│   │   └── src/                  # web_url.blood, web_encoding.blood, web_buffer.blood, web_crypto.blood, web_handles.blood, web_cabi.blood, web_builtins_gen.blood
│   ├── compiler/                 # Pure-Blood compiler (`jam_compiler`, zero FFI/QuickJS)
│   │   └── src/
│   │       ├── bundler/          # Disk/VFS module resolution, CJS/ESM/JSON linking, AST defines/DCE
│   │       ├── ir/               # Jam SSA IR, async state-machine lowering, guard insertion
│   │       ├── llvm/             # Direct LLVM IR (.ll) emitter (named ABI constants)
│   │       └── security/         # Pure-Blood flat `.o` -> `.jam` linker (`jam_linker.blood`) & `JAM1` verifier
│   ├── runtime/                  # High-performance runtime & sandbox (`jam_runtime`)
│   │   ├── src/                  # Event loop, FFI, IPC, HTTP host proxy, worker launcher, build engine
│   │   │   ├── runtime.blood     # Core runtime setup
│   │   │   ├── ffi/              # FFI bindings (ffi.blood)
│   │   │   ├── config/           # JSONC `jam.json` parser & strict schema
│   │   │   ├── host/             # Non-blocking HTTP/1.1 host proxy & router (http_host.blood)
│   │   │   ├── security/         # Build-time lifecycle-script & symlink guard (build_guard.blood)
│   │   │   ├── web/              # QuickJS-NG Web Standards & WebCrypto tests (web_native_tests.blood, web_crypto_tests.blood)
│   │   │   ├── build/            # Unified AOT build pipelines (build.blood)
│   │   │   └── ipc/              # Backpressured host/worker IPC, worker launcher, scheduler & loop (zygote.blood, host_ipc.blood, worker_scheduler.blood, worker_loop.blood)
│   │   ├── c/                    # Strictly allowlisted stateless C11 glue (`scripts/check_c.py`)
│   │   │   ├── aot_abi.h / .c    # Shared ABI between worker .jam, bump arenas, _Static_assert layout locks
│   │   │   ├── crypto_shim.h/.c  # OpenSSL 3 `libcrypto` WebCrypto adapter
│   │   │   ├── os_shim.h / .c    # Stateless POSIX socket/poll/rlimit/SCM_RIGHTS syscall wrappers
│   │   │   ├── qjs_adapter.h/.c  # Thin, swappable adapter over QuickJS-NG
│   │   │   ├── web_crypto_qjs.h/.c # Thin declarative QuickJS-NG WebCrypto bindings
│   │   │   ├── web_qjs.h / .c    # Thin declarative QuickJS-NG C bindings calling Blood `@c_fn` entrypoints
│   │   │   ├── zygote.h / .c     # Minimal fork/reexec & worker slot C-ABI runtime primitives
│   │   │   ├── sandbox.h         # Sandbox C-ABI declarations
│   │   │   ├── sandbox_linux.c   # Linux namespaces, capabilities, cgroups v2, sealed memfd
│   │   │   ├── sandbox_macos.c   # macOS dev-mode fallback (`setrlimit`)
│   │   │   └── seccomp_bpf.c     # Portable classic-BPF seccomp-bpf allowlist + self-test VM
│   │   └── vendor/
│   │       └── quickjs-ng/       # Pinned QuickJS-NG source
│   └── cli/                      # Public `jam` CLI binary (`jam.main`)
├── tools/
│   ├── wpt/                      # Internal WPT test runner package (`jam_wpt` -> `.cache/jam-wpt`, tools/wpt/manifest.json)
│   ├── node_compat/              # Internal upstream Node.js compatibility runner (`jam_node_compat` -> `.cache/jam-node-compat`)
│   ├── gen_builtins/             # Build-time JS/TS built-in bytecode generator (`jam_gen_builtins` -> `.cache/jam-gen-builtins`)
│   ├── bench/                    # Internal benchmark runner package (`jam_bench` -> `.cache/jam-bench`)
│   └── ts_conformance/           # Internal TS 7.1.2 conformance driver (`jam_ts_conformance`, tools/ts_conformance/harness/)
└── bench/                        # Vertical-slice & comparative benchmarks (vs Bun 1.5, QuickJS-NG)
```

---

## 3. Built-In TypeScript Frontend (`packages/ts`, `jam_ts`)

Rather than depending on an external full TypeScript type checker, Jam owns a pure, zero-capability (`caps: []`) TypeScript frontend directly in the workspace (`packages/ts`) verified against the pinned TypeScript 7.1.2 upstream conformance suites (`make ts-upstream`):

### Core Capabilities in `jam_ts`
1. **Scanner, Flat AST Parser & Diagnostics (`packages/ts/src/syntax/`, `packages/ts/src/diagnostics.blood`):**
   - SIMD-accelerated lexer, full TS/TSX/JS/JSX parser producing compact `SyntaxTree` + `NodeId(u32)` handles (`Span`, `Syntax`, `Operator`, `Parsed`, `node_spelling`), and O(log N) `LineIndex` / `position_at`.
   - 100% parity on the upstream TypeScript 7.1.2 scanner and syntax corpus.
2. **Lexical Binder (`packages/ts/src/binder/binder.blood`, `packages/ts/src/binder/`):**
   - File-local scopes, symbols, declaration sites, and lexical reference resolution (`Bindings`, `Symbol`, `Scope`, `Reference`, `Site`, `scope_locals`, `symbol_declarations`, `reference_at`).
   - 100% parity on the upstream TypeScript 7.1.2 binder corpus.
3. **Modern ESNext TS/JSX Transpiler & Source Map v3 Encode (`packages/ts/src/emit/`):**
   - Checker-free, source-coordinate-preserving ESNext JS emitter (`transpile`, `emit_parsed`, `EmitOptions`, `JsxEmit`) supporting type erasure, `import type` pruning, `enum` / `const enum`, `namespace`, parameter properties, and classic/automatic JSX (`react`, `react-jsx`, `react-jsxdev`) plus VLQ Source Map v3 encoding.
4. **Future Typed SSA Analysis (Milestone 7):**
   - Jam defers type narrowing, closed-world object shapes, and escape analysis until Milestone 7, where they will be built directly on typed SSA IR with live LLVM codegen consumers rather than as unwired AST-span passes.

---

## 4. Deploy-Time Sandboxed Build & Bundling Pipeline

### Untrusted Build Security
Because both `npm` and compilers (`opt`/`llc`/`clang`) are high-value attack surfaces:
1. **Dependency fetch:** Runs in an isolated fetcher with `--ignore-scripts` (no `postinstall` execution).
2. **Ephemeral build sandbox:** `jam_ts`, the Jam bundler/analyzer, and LLVM (`clang -c`) execute inside a fresh, **network-less** sandboxed container/process with strict caps on wall time, CPU time, RAM, temporary disk, and output `.jam` size.
3. **Artifact verification:** Before an emitted `.jam` (`JAM1`) flat image is published to the artifact store, the verifier validates:
   - Zero external symbol imports, zero relocations, and zero writable globals (workers receive `JamHostApi*` via `init_fn` and never invoke `dlopen()`).
   - Strict `JAM1` header bounds/alignment (4 KiB-aligned code/rodata split, no writable+executable `WX` segments, valid `.jam_frames` metadata table, bounded binary size).
   - SHA-256 integrity digest (plus optional Ed25519 signature verification wired on the CLI/host in Milestone 3) and valid fixed header entrypoint offsets (`fetch_fn_off`, optional `init_fn_off`).

### Whole-Program Bundling & Fixpoint Analysis
1. **Runtime resolution:** Walks `node_modules` JS/CJS/ESM (`exports` conditions `"worker"`, `"browser"`, `"import"`, `"require"`, `"default"`, plus legacy `module`/`main`/`browser`), `require(...)` calls inside expressions, dynamic `import()`, and JSON modules using `jam_ts` AST spans.
2. **Module linking & DCE:** Links reachable modules into a whole-program graph, performs `define` constant folding and dead-code elimination, and classifies each module/function as:
   - **AOT-eligible (LLVM IR):** Typed TS and analyzable ESM functions.
   - **QuickJS-NG bytecode fallback:** Functions using `eval`, `with`, unanalyzable `arguments` mutations, or untyped legacy CJS wrappers that benefit little from AOT.
3. **Whole-program fixpoint passes (Milestone 7 — typed SSA IR):**
   - Scheduled directly on typed SSA IR with live LLVM codegen consumers (per §3.4 and `ROADMAP.md` Milestone 7):
   - **Closed-world shape & devirtualization:** Identifies classes/object literals with fixed field sets and call sites with a single known target function, assigning fixed byte offsets and direct LLVM call targets.
   - **Closure capture analysis:** Uses `jam_ts.Bindings` to mark variables captured by inner functions so they are allocated in shared capture cells rather than plain stack slots.
   - **Conservative static escape analysis:** Marks every allocation site as either `NoEscape` (provably confined to the current request lifetime) or `MayEscape` (stored in module globals, cross-request closures, or passed into untyped QuickJS objects).

---

## 5. LLVM IR AOT Compiler

### Compilation Pipeline
```text
jam_ts SyntaxTree + Bindings + WorkerTypes (Narrowed IrTypes)
  ──▶ Jam SSA IR (desugared control flow, explicit guards, capture cells, escape tags)
  ──▶ Async Lowering (async/await -> explicit state-machine structs + resume fns)
  ──▶ Direct LLVM IR (.ll) Emitter (written in Blood)
  ──▶ clang -O3 -c -fPIC -fno-builtin  ──▶  jam_linker.blood  ──▶  worker.jam (JAM1)
```

Emitting `.ll` directly from Blood gives full control over:
- Custom calling conventions (`fastcc` for internal AOT-to-AOT calls).
- Explicit `musttail` / state-machine dispatch for `async` continuations.
- Exact atomic memory orderings for loop preemption checks.
- Custom read-only data sections (`.jam_frames`) for zero-overhead stack traces.

### Value Representation & Guarded Specialization
TypeScript types are not sound at untrusted/dynamic boundaries (`any`, `as T`, `JSON.parse`, untyped `npm` callbacks). Jam uses **guarded specialization**:

| TS / Analyzed Type | Fast Native LLVM Representation | Boundary Guard on Entry from Dynamic JS |
| :--- | :--- | :--- |
| `number` | Unboxed `double` (or `i32` for proven integer loops) | `jam_is_number(v)` → unbox; else deopt to slow path |
| `boolean` | Unboxed `i1` | `jam_is_bool(v)` → unbox; else slow path |
| Fixed-shape `class` / record | Pointer `ptr` to fixed-offset struct (`{ tag, fields... }`) | Check `shape_id` matches; else QuickJS property lookup |
| `string` | `ptr` to `JamString` (interned UTF-8/UTF-16 view bridged to QJS) | `jam_is_string(v)` → unwrap; else slow path |
| `any` / `unknown` / open union | Boxed `JamVal` (`i64` / QuickJS `JSValue`) | Direct QuickJS-NG C adapter helpers |

- **Zero undefined behavior:** Any runtime type violation hits an explicit cold slow-path block (`llvm.expect.i1(..., 0)`) that delegates to QuickJS-NG's spec-compliant semantics.
- **Dual entrypoints:** Exported/escaped typed functions emit both a **fast unboxed LLVM entrypoint** (`double @fn_fast(ptr %ctx, double %a, double %b)`) for direct AOT callers and a thin **boxed thunk** (`i64 @fn_qjs(ptr %qjs_ctx, i64 %this, i32 %argc, ptr %argv)`) for QuickJS callers.
- **Clock & entropy seam (`JamHostApi`):** `JamHostApi` exposes `fill_random` and `crypto_random_uuid` for pure-AOT entropy plus `clock_monotonic_ns` (coarsened to 100 µs for Spectre mitigation on untrusted tenant code) and `clock_wall_ms`; `Date.now()`, `performance.now()`, `Math.random()`, and full HTML timer semantics are wired through it.

### `async`/`await` Lowering (Day-One Native State Machines)
Because every Worker entrypoint (`async fetch`) is `async`, Jam lowers `async` functions directly to LLVM state machines from day one:
1. Each `async` function compiles into:
   - A **coroutine frame struct** `{ i32 state, ptr promise_handle, ptr req_ctx, ...spilled_locals }`.
   - A **`start` function** that allocates the frame (in the **per-request bump arena** when proven request-bound, else on the heap), initializes parameters, and runs until the first pending `await`.
   - A **`resume(ptr %frame, i64 %resolved_val, i1 %is_rejection)` function** containing an LLVM `switch i32 %state` dispatching directly to the continuation block after the suspended `await`.
2. **Fast-path synchronous resolution:** If an awaited expression is already resolved (or not a thenable), execution continues inline without allocating a microtask or suspending.
3. **Interop:** Pending promises register `(resume_fn, frame_ptr)` directly on the worker's single-threaded Blood `WorkerScheduler` (`std.sys.TimerHeap` + `WebHandleTable` `Continuation` table in `packages/runtime/src/ipc/worker_scheduler.blood`), fed by the pull-based `JamSchedOutbox` with zero C→Blood re-entrancy. AOT coroutines suspend via `JamHostApi.suspend_timer` and resume across `poll(2)` turns alongside QuickJS-NG `Promise` settlements on the worker's single `ipc_fd` loop, preserving ECMAScript microtask turn-checkpoint draining (`JS_ExecutePendingJob`).

### Loop Preemption & Runaway-Code Protection
Native LLVM loops bypass QuickJS's bytecode interrupt checks, so Jam enforces **belt-and-suspenders preemption**:
1. **LLVM loop-backedge polling:** Every loop backedge and non-leaf function prologue emits a single relaxed/monotonic atomic load of a per-worker `volatile/atomic i8* interrupt_flag` (set by the host or a worker timer thread on request deadline):
   ```llvm
   %flag = load atomic i8, ptr %interrupt_ptr monotonic, align 1
   %stop = icmp ne i8 %flag, 0
   br i1 %stop, label %cold_interrupt, label %loop_body
   ```
   On trip, `%cold_interrupt` throws a catch-proof `JamTimeoutError` that unwinds *only* the offending request cleanly without killing concurrent in-flight requests.
2. **Hard OS limits:** Linux `cgroups v2` caps total memory and CPU shares for the worker process, and the host watchdog issues `SIGKILL` if a worker exceeds its hard grace window.

### Static Stack-Trace Frame Table
To produce accurate TypeScript stack traces without DWARF bloat or runtime overhead on the happy path:
- Each compiled `.jam` embeds a compact pointer-free `JamImageFrame` table referencing NUL-terminated strings in `.rodata` mapping integer `frame_id`s to `(file_idx, line, col, fn_name)` (derived from `jam_ts` `Span`s and `LineIndex`).
- AOT functions push/pop a tiny integer `frame_id` on a thread-local shadow stack *only* across calls that can throw (elided completely for leaf/non-throwing math functions).
- On exception creation, the runtime walks the AOT shadow stack and merges it with QuickJS-NG's JS stack frames into a single standard `Error.stack` string.

---

## 6. 3-Tier Memory Model & QuickJS-NG Adapter

### The 3 Memory Tiers
1. **Tier 1 — Registers & Native Stack:** Unboxed primitives (`double`, `i32`, `i1`) and non-escaping fixed local structs. Zero allocation cost, zero GC/refcount overhead.
2. **Tier 2 — Per-Request Bump Arena:**
   - Each inbound request receives a contiguous bump arena (4 KB initial chunk, dynamically extendable up to the tenant's per-request memory cap, derived as `min(max_memory / 2, 8 MB)`).
   - Used for `async` coroutine frames, temporary AOT structs, and typed buffers **statically proven `NoEscape`** by conservative escape analysis.
   - Tracks a compact side-list of any Tier-3 QuickJS handles borrowed during the request so `JS_FreeValue` runs automatically on teardown.
   - Freed in **O(1)** (pointer reset) once the HTTP response finishes *and* all `ctx.waitUntil()` promises settle.
   - **Memory safety by construction:** Any value whose escape cannot be statically disproven automatically allocates in Tier 3—never leaving dangling pointers into a reset arena.
3. **Tier 3 — QuickJS-NG Managed Heap:**
   - Used for module-level globals, cross-request state, closures escaping into globals, and dynamic/untyped JS values.
   - Bounded by `JS_SetMemoryLimit()` (inner soft cap) and Linux `cgroups v2` `memory.max` (outer hard cap).

### Thin QuickJS-NG C Adapter (`packages/runtime/c/qjs_adapter.h`)
All interaction between Blood/LLVM IR and QuickJS-NG passes through a small, flat C ABI (`jam_qjs_*`):
- Value boxing/unboxing, property get/set, dynamic `call`, array/string creation, exception propagation, bytecode evaluation for fallback functions, and microtask draining (`JS_ExecutePendingJob`).
- Keeps QuickJS-NG cleanly swappable and lets us progressively replace hot built-ins (e.g., `JSON.parse`, `URL`, `TextEncoder`, `Headers`) with native Blood/C implementations without modifying QuickJS-NG internals.

### Built-in Implementation Strategy (3-Tier Split)
Earlier Web and Node built-ins grew to ~29k LOC of manual C (`node_*_qjs.c`, `web_*_qjs.c`) because QuickJS-NG exposes `JSValue` via C macros and manual reference counting (`JS_DupValue`/`JS_FreeValue`/GC mark hooks). To stay memory-safe, compact, and maintainable while keeping hot paths fast without a JIT, Jam splits built-ins across three tiers:

1. **Blood (`packages/web/src/`)** — For untrusted byte parsing, hot byte/buffer loops, crypto, encoding/decoding, URL/HTTP codecs, and protocol state machines, exposed via narrow `@c_fn` C-ABI entrypoints. Because QuickJS-NG is an interpreter with no JIT, tight byte loops belong in native Blood LLVM code.
2. **Precompiled JS/TS bytecode (`packages/web/builtins/` → `packages/web/src/web_builtins_gen.blood`)** — The default for JS-facing Web and Node built-in APIs (`node:path` and all new `node:*` built-ins). Sources are transpiled by `jam_ts.transpile` and compiled to stripped QuickJS-NG ES module bytecode at build time by `tools/gen_builtins` (`make gen-builtins` / `make check-builtins`) so there is zero runtime parsing, zero manual ref-counting or GC-marking bugs, and 3–5× less code than equivalent C bindings.
3. **Minimal C glue (`packages/runtime/c/`)** — Strictly restricted to OS/sandbox/AOT shims, C-library adapters (QuickJS-NG, OpenSSL), and tiny QuickJS-only hooks JS cannot express directly (e.g., `JS_IsProxy`, timer/microtask plumbing, and loading precompiled built-in bytecode via `JS_ReadObject`). New `node_*_qjs.c` / `web_*_qjs.c` built-in files are frozen, and `scripts/check_c.py` enforces strict ratchets (`MAX_FIRST_PARTY_C_LOC` and `MAX_BUILTIN_QJS_C_LOC`) that may only decrease as legacy C built-ins migrate.

---

## 7. Process Isolation, Worker Launcher & Worker Lifecycle

### Boot & Lockdown Sequence (Linux Production)
1. **Worker launcher startup (once per host):**
   - Initializes base Blood runtime, shared WinterCG global templates, and a clean pre-warmed QuickJS-NG `JSRuntime` base image.
   - Waits on an internal control Unix socket for spawn requests from the Pool Manager.
2. **Cold start (`< 5 ms`):**
   - Pool Manager requests a worker for `(tenant_id, artifact_id)` and passes a fresh pre-connected IPC `socketpair` FD + read-only artifact FD (`memfd` or read-only path).
   - The worker launcher calls `fork()` (sharing read-only runtime pages via Copy-on-Write).
   - Child closes unrelated FDs (via `close_range` / `/proc/self/fd`), prepares isolation (rlimits, `PR_SET_DUMPABLE=0`, namespaces, capabilities drop, `PR_SET_NO_NEW_PRIVS`), maps the verified `.jam` image from its sealed `memfd` (`PROT_READ | PROT_EXEC` + `PROT_READ`, zero `dlopen()`), closes the FD, and seals with `MDWE` + `seccomp-bpf`.
3. **Sandbox lockdown (before executing a single byte of untrusted module init):**
   - Enter Linux **namespaces**: `CLONE_NEWUSER`, `CLONE_NEWNET`, `CLONE_NEWIPC`, `CLONE_NEWUTS` (shipped in `sandbox_linux.c`), plus `CLONE_NEWNS` + empty read-only root via `pivot_root` (Milestone 6).
   - Drop all capabilities and set `PR_SET_NO_NEW_PRIVS`.
   - Install strict **`seccomp-bpf`** filter allowing **only** the minimal syscall set needed for memory allocation, timers/epoll, futex, and reading/writing already-open IPC/shm FDs (`read`, `write`, `recvmsg`, `sendmsg`, `mmap`, `mprotect`, `munmap`, `brk`, `epoll_*`, `clock_gettime`, `futex`, `exit_group`). **Zero `open`/`openat`, `socket`, `connect`, `execve`, `fork`, or `clone` syscalls are permitted.**
4. **Module init & Event Loop:**
   - Execute top-level module initialization (with strict init timeout).
   - Enter the single-threaded async event loop serving concurrent requests over the IPC channel.

### macOS Dev Parity
On macOS, the exact same template-process `fork()` → anonymous unlinked FD → `MAP_JIT` `JAM1` mapping → IPC event loop runs, substituting `setrlimit` for cgroups and omitting Linux-only namespaces/`seccomp-bpf` (with a prominent dev-mode warning). All compiler, IPC, arena, and WinterCG behavior stays 100% identical.

### Configuration (`jam.json`), Multi-Tenant Routing & Sticky Pool Management
Declarative JSONC configuration (`jam.json`, single-worker `"main"` or multi-worker `"workers"` shapes, mutually exclusive) runs over the unified `kqueue`/`epoll` host loop (§9.6 Phase 1):
- **Inherited/overridable defaults:** `host` (`"127.0.0.1"`), `port` (`8787`), `max_memory` (`"16mb"`, auto-deriving QuickJS heap cap, OS limit, and per-request bump arena cap `min(max_memory / 2, 8mb)`), `max_cpu` (`"50ms"`), `max_wall_time` (`"15s"`), `max_response` (`"4mb"`), `max_workers` (auto-sized up to `4,096` within host/cgroup limits), `max_workers_per_tenant` (`8`, `0` = elastic up to `max_workers`), `idle_timeout` (`"30s"`, `0` = disable age eviction), `max_connections`, and `env` (plain string map merged over top-level `env`, with `TENANT_ID` defaulting to the worker key name). Fields not yet enforced (`outbound`/`ca_certs` in Milestone 2; `fs_mounts`/`trusted_proxies` in Milestone 3; `tls`, `assets`, `redirects`, `rewrites`, `headers`, `cors`, `compression`, and `access_log` in Milestone 8) are rejected until implemented.
- **Toolchain boundary:** Serving prebuilt `.jam` artifacts requires zero external toolchain; `.ts`/`.js` entries in `jam.json` compile automatically on demand when `clang` is available.
- **Multi-tenant routing.** The byte matcher validates the request target and normalizes the host. The compiled router indexes routes by exact hostname, leading-dot suffix or `*`. It checks each group’s longest matching segment prefix before falling back to the next less specific group. It applies `strip_prefix` after choosing the winning route and uses the configured default on a miss. The string matcher remains a linear reference for differential tests. Milestone 3 extends routing with a radix tree.
- **Batched worker writes.** Dispatch sets one bit per worker with queued request bytes. Each flush visits marked slots in ascending order, clears the bit and lets the worker’s writable event handle partial writes. Retiring a slot clears its bit before reuse.
- **Concurrent response writes.** On Linux a single reactor can use one writer task when at least four CPUs, four connections and four worker slots are available, multiple tenants are configured and their count exceeds the slot count by at most one eighth or fits entirely. The writer borrows a socket for one nonblocking send of a complete keep-alive response up to 2 KiB. Socket IPC needs either four ready events or a preceding eligible reply from either transport. One eventfd can signal many shared-memory completions. With at least two busy slots, the host may hand off a small reply if the previous shared-memory completion was also eligible. This signal carries across scans. A fallback notification does not count as a reply. An ineligible completion or a reactor turn starting without shared-memory work or pending writes resets the signal. If a scan finds no completion and there are no outstanding writes, the host briefly checks the slots again before sleeping. For two through four busy slots it uses up to 64 spin iterations per slot per pass. Larger batches use up to 16. The scan stops at the first state change. With queued callers the reactor limits pending handoffs to half the busy list, rounded down. Both paths share the same 16-write bound. Lone replies, pipelined requests, and replies that do not fit the queue stay on the reactor. Each job owns its complete HTTP bytes, independent of the worker slot and reusable host buffers. The reactor detaches the worker immediately, protects the client descriptor against close and reuse until completion, and handles unsent bytes through normal write readiness. It reclaims unstarted writes at the end of the turn or on a poll error. An empty poll immediately after submitting new jobs does not force a wait for those jobs. The reactor waits on the completion channel only when there is no other ready work or during shutdown. Multi-reactor servers already divide the socket work.
- **Scale-to-zero and tenant affinity.** Inactive tenants need no live worker. The host retains their routing data and staged artifacts. Warm workers serve only their own tenant up to its concurrency limit.
- **Fair eviction.** Reuse takes precedence over growth. A live tenant can displace only an idle duplicate. A cold tenant can also displace an idle singleton. The pool always retires the oldest idle duplicate first.
- **Repeated scans at capacity.** Most cold workers admitted by eviction start on probation. If a tenant needs another cold replacement within as many committed requests as the current admission ceiling, the pool admits it normally so a new working set can settle. This costs one request sequence number per tenant. The next request assigned to it clears that flag. When the number of tenants exceeds the worker cap by up to one eighth, the initial fill places as many evenly spaced slots on probation as there are excess tenants. A second request immediately clears probation. For a cold admission, take the head of the idle probation list until a replacement reaches the head, then recycle the newest probationary worker to give older ones a chance to survive a scan. Both ends are available in constant time. Other configurations take the oldest probationary worker. An empty probation list falls back to the oldest idle resident. Every eighth committed cold swap uses ordinary LRU and admits the new worker normally. This ages out stale residents even with idle reaping disabled and prevents a long scan from gradually putting every worker on probation. Planning, rejected requests, filling free slots and scaling out an existing tenant do not advance the counter. Pressure trimming retains duplicate-first LRU and idle timeouts use the actual last-use time.
- **Warm lookup.** The pool maintains a live count and the XOR of live slot indices for each tenant. When the count is one, the XOR identifies the only worker. With multiple workers the pool selects the most recently used eligible slot and breaks equal timestamps by highest slot number.
- **Pressure monitoring.** The host discovers visible cgroup v2 levels under `/sys/fs/cgroup` at startup. One nonblocking inotify descriptor on the HTTP event loop watches changes to `memory.high`, `memory.max` and `memory.events`. With headroom, notifications and the existing one-second housekeeping sweep replace the 50 ms sampling timer. Near a limit, during recovery or without notification support, Jam samples about every 50 ms.
- **Sudden soft-limit cuts.** Opening a new kernel statistics file while above `memory.high` can throttle the HTTP loop before it can release workers. At startup the host opens and primes `memory.high` and `memory.current` at each visible level. It checks these descriptors with positional reads before the normal sample. The host also checks for cuts before accepting connections. A falling soft limit with usage more than 1/32 above the new budget triggers immediate idle retirement. Estimate capacity by dividing the new budget by the current group cost per live worker, rounded up in bytes. Reserve a sixteenth of that estimate, capped at 12 slots, to allow for fixed charges. Use the lowest estimate across affected levels or the ordinary pressure ceiling, whichever is lower, with at least one slot. This pass can retire more than 32 idle workers. Leave new connections on the listener backlog and defer new launches while memory drains. Recheck every 2 ms and resume once usage is within budget or after 75 ms. Existing clients and busy workers can still make progress. Defer detailed telemetry on other watch events by one short interval to avoid opening files during a cut. A stable or rising limit uses the regular signals. The host closes the pair on read failure or shutdown. Without the pair it uses the existing file reader. During trimming, closing an idle worker’s IPC socket lets it exit on EOF without charging the group for a shutdown message.
- **Eviction signals.** Each level tracks deltas of PSI `some total`, `pgscan`, `pgsteal` and high-limit events. At 95% of `memory.high`, trim for at least 1 ms stalled since the prior sample, 128 high-limit events, or a high-limit event with poor reclaim. Poor reclaim means scanning at least 32 pages and freeing fewer than half. Poor reclaim plus a stall of at least 1 ms also counts away from a soft limit. Without pressure telemetry, retain the soft usage guard. At 95% of `memory.max`, always retain the hard guard. A missing or reset counter contributes no delta.
- **Memory-aware capacity.** When a pressure signal coincides with a soft-limit overshoot of at most 1/32, Jam uses the estimated fit with the same bounded reserve. If usage then falls below the limit, one sample can absorb delayed stall accounting without a second trim. Hard pressure always takes precedence across the hierarchy. Other pressure signals lower the admission ceiling by one eighth of the live population, rounding the reduction up and retaining a minimum capacity of one. The host trims at most 32 idle slots per pass in duplicate-first LRU order and checks again after 5 ms while above target. Busy slots can temporarily exceed the target. Below 80% at every level and without pressure, capacity recovers by one sixteenth of `max_workers` per sample, rounded up, with no speculative starts. With a finite soft limit, queued launches can temporarily leave memory uncharged. The pool holds off on growth during that gap. This feedback loop cannot guarantee a hard memory bound.

---

## 8. Host ↔ Worker IPC Protocol & Runtime API Surface

### IPC Transport
- **Linux synchronous fast path (per-worker `memfd` SHM):** On Linux, each worker receives a private 64 KiB `memfd` single-slot shared-memory ring plus a per-shard `eventfd` via `SCM_RIGHTS` before `seccomp-bpf` lockdown. Short synchronous requests (up to 16 KiB request, 44 KiB response, zero pending timers/fetches/logs) execute end-to-end through `jam_worker_shm_exec_fast` using `futex` + `eventfd` signaling with adaptive worker/host micro-spinning, preserving strict per-worker isolation (workers never share writable memory). Any async timer/fetch, log frame, larger response, or non-Linux host falls back seamlessly to the `AF_UNIX` `socketpair`.
- **Control & general payloads:** Pre-connected Unix domain `socketpair` carrying multiplexed length-prefixed binary frames:
  ```text
  ┌──────────────┬──────────────┬──────────┬──────────┬──────────────────┐
  │ stream_id u32│ opcode   u16 │ flags u16│ len  u32 │ payload [len]    │
  └──────────────┴──────────────┴──────────┴──────────┴──────────────────┘
  ```
- **Large HTTP bodies & streaming:** Optional `memfd` (Linux) / POSIX `shm` ring buffer passed via `SCM_RIGHTS` (prior to lockdown or pre-allocated per worker) for zero-copy streaming of large payloads.
- **Backpressure:** Per-`stream_id` credit-based window updates (`WINDOW_UPDATE` frames) prevent a fast producer from blowing out worker or host memory.

### Worker Entrypoint Contract
```ts
export default {
  async fetch(request: Request, env: Env, ctx: ExecutionContext): Promise<Response> {
    return new Response("hello from jam");
  },
  // Optional Bun-style event-driven WebSocket hooks (Milestone 3).
  // Connections are held by the Blood host; workers stay single-request-per-worker
  // and scale to zero while sockets are idle.
  websocket: {
    open(ws, env, ctx) {},
    message(ws, message, env, ctx) {},
    close(ws, code, reason, env, ctx) {},
    drain(ws, env, ctx) {},
  },
};
```

### v1 Host-Proxied Capabilities (`env`, `ctx`, & Global I/O)
Because the worker has zero direct syscalls for networking or storage, every external capability flows through the host Capability Proxy with per-tenant policy enforcement:

| Capability | IPC Frame Family | Host Enforcement |
| :--- | :--- | :--- |
| **Inbound HTTP** | `REQ_HEAD`, `REQ_BODY`, `RES_HEAD`, `RES_BODY`, `STREAM_END` | Request timeouts, header/body size limits |
| **Outbound `fetch()`** | `FETCH_START`, `FETCH_BODY`, `FETCH_RES_HEAD`, `FETCH_RES_BODY` | SSRF protection (block private/link-local IPs), `outbound` allow/deny policies, `ca_certs`, TLS handled natively on host |
| **`ctx.waitUntil()` & Logs** | `WAIT_UNTIL_REG`, `WAIT_UNTIL_DONE`, `LOG_BATCH` | Bounded post-response grace period; structured telemetry rate-limiting |
| **Host-Held WebSockets & Fan-Out SSE** | `WS_OPEN`, `WS_MESSAGE`, `WS_CLOSE`, `WS_ACTION`, `SSE_HOLD`, `TOPIC_PUBLISH` | Host retains idle sockets (~200 B/conn); single-request worker dispatch per event with optional `JamShmSlot` fast path |
| **Worker Virtual File System (VFS)** | `VFS_OPEN`, `VFS_READ`, `VFS_WRITE`, `VFS_SYNC`, `VFS_TRUNCATE`, `VFS_STAT`, `VFS_LOCK`, `VFS_UNLINK`, `VFS_CLOSE` | Tenant-scoped host `fs_mounts`, symlink confinement, path normalization, storage quotas (paired with in-worker memory VFS for `:memory:` / ephemeral scratch) |

In Milestone 8, workers with attached `assets` can also optionally call `env.ASSETS.fetch(request)` over framed host↔worker IPC (with zero worker filesystem syscalls) to gate or transform static assets served from host directories or embedded `.jam_assets` sections.

### Worker VFS & `node:sqlite` (Milestone 3)
Every worker is provided a sandboxed **Virtual File System (VFS)** with zero direct OS filesystem syscalls:
- **In-memory VFS:** Handles `:memory:` databases and ephemeral scratch files directly inside the worker process within its memory limits.
- **Host-proxied persistent mounts (`fs_mounts`):** Persistent paths declared in `jam.json` `fs_mounts` forward over framed `VFS_*` IPC to the host, which enforces symlink confinement, path normalization, and per-tenant storage quotas.
- **`node:sqlite`:** Exposes `DatabaseSync` and `StatementSync` via a custom allowlisted `sqlite3_vfs` adapter routed exclusively through the worker's VFS (both `:memory:` and `fs_mounts` paths). Database and statement handles are tracked as opaque generational IDs in `WebHandleTable` and torn down deterministically.

### Post-v1 / Future Capabilities
Key-Value (KV) storage and Worker-to-Worker Service Bindings (RPC) are intentionally **out of scope for v1**.

### Runtime API Surface
- **WinterCG Web Standards Core:** `fetch`, `Request`, `Response`, `Headers`, `URL`, `URLSearchParams`, `ReadableStream`, `WritableStream`, `TransformStream`, `TextEncoder`, `TextDecoder`, `crypto.subtle` / `crypto.getRandomValues` / `randomUUID` (including `Ed25519`/`X25519` OKP curves), `setTimeout` / `clearTimeout`, `setInterval` / `clearInterval`, `queueMicrotask`, `AbortController`, `EventTarget`, `WebSocket`, `console`, `structuredClone`; planned `Intl` (ECMA-402) and `Temporal` backed by shared read-only CLDR + IANA `tzdata` pages in the pre-warmed template process (Milestone 5).
- **Node.js Built-Ins (v1):** `Buffer` (shipped), `node:events` (`EventEmitter`), `node:util` (`promisify`, `TextEncoder`/`TextDecoder`, `inspect`), `process.env` (backed by tenant `env`, alongside `fetch(request, env, ctx)`), and `node:sqlite` (built on the per-worker VFS, Milestone 3); planned Milestone 4 built-ins cover `node:async_hooks`, `node:crypto`, `node:stream` / `node:stream/web` / `node:stream/promises`, `node:string_decoder`, VFS-scoped `node:fs` / `node:fs/promises`, `node:zlib`, `node:path`, `node:process`, `node:timers` / `node:timers/promises`, `node:url`, `node:querystring`, `node:assert`, `node:diagnostics_channel`, and complete `Buffer`.

---

## 9. Host Networking Engine (Blood-Owned I/O, Zero-Copy Buffering & TLS)

### Design Principle: Steal uWebSockets' Architecture, Keep Blood in Control
Jam does **not** embed `uWebSockets` (`uWS`/`uSockets`) directly:
- `uWebSockets` is header-only C++20 tightly coupled to `uSockets`'s callback-driven loop (`us_loop_run`), which would invert control away from Blood's event loop (where `worker.ipc_fd`, streaming `WINDOW_UPDATE` credits, watchdogs, and worker death detection are multiplexed) and add a C++20 toolchain/ABI boundary.
- `uWebSockets` parses untrusted wire bytes (HTTP/1.1, chunked encoding, WebSocket frames) in raw C++ pointer arithmetic, conflicting with `AGENTS.md`'s invariant that all untrusted wire parsing runs in memory-safe Blood.
- `uWebSockets` is inbound server-only—it provides no outbound `fetch()` client, DNS/SSRF IP pinning, or egress connection pool.

Instead, Jam adopts the high-ROI systems techniques that make `uWebSockets` fast directly inside Blood (`packages/runtime/src/host/`) on top of thin, **pull-based** stateless C11 syscall and TLS shims—giving both inbound HTTP/WebSockets and outbound `fetch()` egress one unified, non-inverted event loop.

```mermaid
flowchart LR
    subgraph CShim["Stateless C11 Shims (os_shim.c + tls_shim.c)"]
        EV["kqueue (macOS) / epoll (Linux)\njam_os_ev_wait() [pull-based]"]
        SOCK["Non-blocking TCP + SO_REUSEPORT\n+ TCP_NODELAY + IP-pinned connect()"]
        TLS["BoringSSL / OpenSSL non-blocking SSL\n(WANT_READ / WANT_WRITE)"]
    end

    subgraph BloodLoop["Blood Host Event Loop (packages/runtime/src/host/)"]
        RX["Shared 64 KiB Loop rx Buffer\n(spill to per-conn rx_buf only on partial)"]
        CORK["Shared 16-64 KiB Loop tx Cork Buffer\n(spill to per-conn tx_buf only on EAGAIN)"]
        PARSE["Zero-Copy Span HTTP/1.1 + SIMD Scan\n+ RFC 6455 WebSocket Framing"]
        SM["pkg/verify State Machines\n(HttpConnSm / WsConnSm / EgressConnSm)"]
        IPC["Multiplexed worker.ipc_fd\n(WINDOW_UPDATE streaming frames)"]
    end

    EV --> BloodLoop
    SOCK <--> TLS
    TLS <--> RX
    CORK --> TLS
    RX --> PARSE --> SM <--> IPC
    IPC --> CORK
```

### 9.1 Pull-Based `kqueue` / `epoll` Multiplexer (`packages/runtime/c/os_shim.{h,c}`)
Replaces `poll(2)` (currently `O(N)` per tick with `HTTP_MAX_CLIENTS = 64`) with a ~90-line stateless C11 readiness wrapper that keeps Blood in 100% ownership of the loop:

```c
// Readiness flags
#define JAM_EV_READ   (1u << 0)
#define JAM_EV_WRITE  (1u << 1)
#define JAM_EV_ERR    (1u << 2)
#define JAM_EV_HUP    (1u << 3)

// Control operations
#define JAM_EV_ADD 1
#define JAM_EV_MOD 2
#define JAM_EV_DEL 3

int32_t jam_os_ev_create(void);
int32_t jam_os_ev_ctl(int32_t ev_fd, int32_t op, int32_t fd, uint32_t events, uint64_t token);
int32_t jam_os_ev_wait(int32_t ev_fd, uint64_t *out_tokens, uint32_t *out_events, size_t cap, int32_t timeout_ms);
int32_t jam_os_tcp_listen_reuseport(uint16_t port);
int32_t jam_os_tcp_connect_nonblocking(const uint8_t *ip_bytes, size_t ip_len, uint16_t port);
```

- **Generational tokens (never raw pointers):** `token` packs `(kind: u8 | generation: u24 | slot_idx: u32)` so stale readiness events after a connection closes in the same batch are ignored in O(1) with zero use-after-free risk.
- **Socket tuning:** Enable `TCP_NODELAY` (paired with user-space corking below) and `SO_REUSEPORT` (multi-core accept scaling without cross-thread lock contention).
- **Unified multiplexing:** Listener FDs, inbound client sockets, outbound `fetch()` sockets, and `worker.ipc_fd` all register on the exact same `ev_fd`.

### 9.2 Shared Per-Loop `rx` Scratch & `tx` Cork Buffers (`http_host.blood`)
Eliminates per-connection buffer bloat and collapses response syscalls:
- **Shared `rx` scratch buffer (64 KiB per loop):** Read directly into `server.shared_rx`. On the common fast path (a full HTTP/1.1 request or pipelined batch arrives in one TCP read), parse in-place via byte spans and dispatch without ever allocating `client.rx_buf`. Only allocate/append to a per-connection `rx_buf` when a request spans multiple reads; release or shrink it once drained.
- **Shared `tx` cork buffer (16–64 KiB per loop):** Serialize status line + cached `Date:` + response headers + small body directly into `server.shared_cork`, then flush in **one `write()` syscall**. Only spill unwritten tail bytes into a lazily allocated per-connection `tx_buf` and arm `JAM_EV_WRITE` when the kernel returns `EAGAIN` or a short write.
- **Idle connection density:** Idle keep-alive and WebSocket connections hold only compact slot metadata (`~128 bytes`), rather than permanent 64 KiB read/write buffers.

### 9.3 Zero-Copy Span HTTP/1.1 Parser, Cached `Date:` & Coarse Sweep Timers
Upgrades the existing RFC 9112 parser in `packages/runtime/src/host/http_host.blood`:
- **Span-based parsing:** Return `(offset: u32, len: u32)` spans (`HttpRequestSpans`) pointing into `shared_rx` / `client.rx_buf` instead of allocating per-header/target `str`s on the hot path; drain pipelined requests in a loop over the same read buffer.
- **SIMD header scanning:** Scan for `\r\n` and `:` using Blood SIMD (`u8x16`), matching `packages/ts/src/syntax/`.
- **Strict RFC 9112 + streaming chunked bodies:** Preserve strict smuggling checks (single `Host`, no duplicate `Content-Length`, no obs-fold/CTL bytes, strict mutual exclusion of `Transfer-Encoding` and `Content-Length`) while adding streaming `Transfer-Encoding: chunked` decoding coupled to IPC `WINDOW_UPDATE` backpressure.
- **1-second cached `Date:` header:** Pre-format the 37-byte RFC 7231 `Date: ...` header once per second on `HttpMuxServer` rather than formatting timestamps per response.
- **Coarse idle sweep:** Set a 1-bit `active_since_sweep` flag on socket I/O and sweep idle connections on a 1 s coarse timer tick, avoiding `clock_gettime()` syscalls on every read/write event.
- **Formal state-machine verification:** Keep `HttpConnSm` (and sibling `WsConnSm` / `EgressConnSm`) modeled as pure Blood enums/structs verified by `pkg/verify`.

### 9.4 Host-Held Event-Driven WebSockets (RFC 6455), Fan-Out SSE & Single-Format Pub/Sub
Jam permanently retains the **single-request-per-worker** process model (preserving O(1) `WorkerPoolSm`, per-request `JamArena` resets, exact `ITIMER_VIRTUAL` CPU accounting, fault isolation, and the 64 KiB Linux `JamShmSlot` fast path). Long-lived WebSockets and fan-out SSE decouple connection ownership from worker execution using a **Bun-style host-held event-driven model** (`export default { fetch, websocket: { open, message, close, drain } }` plus `ctx.upgradeWebSocket`, `ctx.subscribeSSE`, and `ctx.publish`):
- **Host-held idle sockets (~200 B/conn):** The Blood host owns TCP/TLS/RFC 6455/SSE sockets directly on `kqueue`/`epoll`, handling RFC 6455 `PING`/`PONG`, SSE `: keepalive\n\n` heartbeats, and `autoResponse` request/response pairs with zero JS wakeups. Idle connections pin zero worker processes (workers can scale to zero while sockets stay open, and zero-downtime `.jam` reloads never drop connected clients).
- **Per-connection state & serial dispatch (`WsConnSm`):** Bounded per-connection `data` attachments (≤ 4 KiB) persist in the host across worker evictions. Incoming WebSocket events dispatch serially per connection (`event_in_flight` gating) to any warm worker of the tenant via single-request IPC (including the 64 KiB Linux `JamShmSlot` fast path for small frames), guaranteeing FIFO ordering and automatic TCP backpressure.
- **Word-wide / SIMD XOR unmasking** (8–16 bytes per cycle) rather than byte-at-a-time loops.
- **Corked writes & backpressure watermarks:** Small outbound WS frames coalesce in `shared_cork`; per-connection `max_backpressure` byte caps pause or drop slow consumers before host memory grows unbounded.
- **Cross-shard single-format pub/sub fan-out:** Across `SO_REUSEPORT` reactors, broadcast topics frame a message **once** into an immutable shared byte buffer and dispatch via a tenant-scoped `(tenant_idx, topic) -> shard_bitmask` index + per-shard inbox + `eventfd`/pipe wake; unicast `connId` packs `(shard_id: u8 | gen: u24 | client_slot: u32)`.

### 9.5 Unified Non-Blocking TLS Shim (`packages/runtime/c/tls_shim.{h,c}`)
- `packages/runtime/package.blood` currently links OpenSSL 3 `libcrypto` (for WebCrypto) and will add `libssl` linkage in Milestone 2 for a thin stateless C11 shim (~120 lines) exposing non-blocking `SSL_do_handshake`, `SSL_read`, and `SSL_write` returning explicit tri-state codes (`OK(n)`, `WANT_READ`, `WANT_WRITE`, `EOF`, `ERR`), with SNI, ALPN, and root CA verification.
- Because the shim is purely non-blocking and poll-driven by Blood's `kqueue`/`epoll` loop, **the exact same TLS transport powers both**:
  1. **Inbound HTTPS / WSS** termination (Milestone 8): Caddy-style automatic HTTPS with manual PEM `cert`/`key` + per-host SNI + `SIGHUP` hot-reload, a pure-Blood RFC 8555 ACME client (HTTP-01 on `:80` + `308` HTTP→HTTPS redirect, TLS-ALPN-01 `acme-tls/1`, atomic disk storage, background renewal), automatic local dev certs (`localhost`, `*.localhost`, IP literals, `.internal`), and opt-in on-demand TLS gated by an allowlist / `ask` verifier and rate limiter.
  2. **Outbound `fetch()` egress** (Milestone 2): host DNS resolution → strict SSRF IP validation (blocking loopback, RFC1918, IPv6 link-local/ULA, `::ffff:127.0.0.1`, cloud metadata `169.254.169.254`) → IP-pinned `jam_os_tcp_connect_nonblocking` (anti-DNS-rebinding) → non-blocking TLS handshake → HTTP/1.1 keep-alive connection pool.

### 9.6 Phased Implementation Plan
1. **Phase 1 — Shipped (Event Loop & Zero-Copy Buffers):** `jam_os_ev_*` (`kqueue`/`epoll`) + `SO_REUSEPORT` + `TCP_NODELAY` in `packages/runtime/c/os_shim.{h,c}`; `http_host.blood` runs on generational `ConnToken` slots, shared `rx`/`tx` cork buffers, 1 s cached `Date:`, and coarse sweep timers—unified with `jam.json`, multi-tenant routing, and the sticky per-tenant pool.
2. **Phase 2 — Milestone 1 (Fast HTTP/1.1 & Zero-Copy Streaming Bodies):** Convert `parse_http1_request` to zero-copy header/request spans with Blood SIMD (`u8x16`) scanning, add zero-copy vectored IPC writes (`writev(2)`), add streaming `Transfer-Encoding: chunked` decoding/encoding and > 64 KiB uploads wired to TCP↔IPC `WINDOW_UPDATE` backpressure, embed a CoW-clean Blood `ByteStream` ring buffer (`WebHandleTable`), and extend `pkg/verify` `HttpConnSm` and `WorkerStreamSm`.
3. **Phase 3 — Milestone 2 (Unified Non-Blocking TLS & Outbound `fetch()`):** Add `tls_shim.{h,c}` + `libssl` linkage; build the SSRF-pinned outbound `fetch()` egress pool, `outbound` policies, and `ca_certs` directly on the unified loop.
4. **Phase 4 — Milestone 3 (Host-Held Event-Driven WebSockets, Fan-Out SSE & Radix Router):** Add native Blood RFC 6455 WebSocket upgrade/framing (word-wide unmasking, backpressure watermarks, `autoResponse`, bounded `data` attachments, cross-shard single-format pub/sub), Bun-style worker `websocket: { open, message, close, drain }` + `ctx.upgradeWebSocket` / `ctx.subscribeSSE` / `ctx.publish` over single-request IPC, radix `HttpRouter`, and `trusted_proxies`.
5. **Phase 5 — Milestone 8 (Native Edge Host Offload):** Add Caddy-style inbound TLS termination and automatic HTTPS (ACME HTTP-01/TLS-ALPN-01, local dev certs, gated on-demand TLS), native static asset serving (disk-backed directories and embedded `.jam_assets`, plus optional `env.ASSETS.fetch()` IPC), native response compression (pre-compressed files + reusing Milestone 4's stateless allowlisted `compress_shim.{h,c}`), declarative redirects/rewrites/headers/CORS rules, and opt-in structured access logging.

### 9.7 Native Host-Layer Offload Pipeline (Milestone 8)
Part of Jam's core thesis is keeping non-dynamic work completely out of JavaScript. Offloading TLS termination, HTTP→HTTPS redirects, ACME challenges, CORS preflights, redirects/rewrites, static assets, response headers, compression, and access logging into Blood lets those requests finish natively on the unified host event loop without waking or spawning a worker.

Every inbound request traverses a deterministic Blood pipeline:
1. **TLS termination / `:80` HTTP-01 & `308` redirect:** Handle `acme-tls/1` and `/.well-known/acme-challenge/*` natively; redirect plaintext HTTP to HTTPS with `308 Permanent Redirect` when automatic HTTPS is active.
2. **Radix route match:** Match host/path patterns in `HttpRouter` (exact, `:param`, `/*` splat — zero regex / zero ReDoS) to resolve the tenant, standalone static route, or fallback.
3. **Declarative CORS `OPTIONS` preflight:** Return `204 No Content` with configured CORS headers directly from Blood without waking JS.
4. **Declarative redirects & bounded internal rewrites:** Serve `301`/`302`/`307`/`308` redirects immediately or apply a bounded internal path rewrite before asset/worker lookup.
5. **Native static file server:** Serve disk-backed directories (strict `openat`/`O_NOFOLLOW` confinement, bounded in-memory LRU hot cache for small files, `sendfile` on plaintext and corked chunked TLS writes on HTTPS) or host-`mmap`ped read-only `.jam_assets` sections embedded in `.jam` (`JAM1`) artifacts. Worker-attached `assets` run assets-first by default (with optional `run_worker_first` patterns and SPA fallback); standalone static routes require no JS worker.
6. **Worker dispatch:** Only requests that miss static assets or match `run_worker_first` enter a worker (which may optionally call `env.ASSETS.fetch(request)` over framed IPC for auth-gated assets or SSR fallback).
7. **Declarative response headers & native compression:** Apply route-scoped header set/add/remove rules and negotiate `Accept-Encoding` (`zstd > br > gzip`, `Vary: Accept-Encoding`), serving pre-compressed `.zst`/`.br`/`.gz` assets directly or streaming dynamic responses through Milestone 4's stateless allowlisted `packages/runtime/c/compress_shim.{h,c}` (`libzstd`/`libbrotli`/`zlib`), skipping tiny bodies, already-encoded responses, `Cache-Control: no-transform`, `Range`/`206`, and non-compressible MIME types.
8. **Opt-in buffered structured access log:** When enabled via `jam.json` (`access_log`: `json` or `clf`, default `off` in `jam serve`), emit non-blocking buffered records with sensitive-header redaction and handler-source attribution (`static`, `embedded_asset`, `redirect`, `cors`, `acme`, `worker`).

**Deferred non-goals (out of scope for Milestone 8):** host-layer HTTP response caching (`Cache-Control`/`Vary` LRU), host-layer rate limiting, and inbound HTTP/2 (`h2` over ALPN).

---

## 10. Implementation Roadmap

See [ROADMAP.md](./ROADMAP.md) for remaining milestones and concrete acceptance
checks.

---

## 11. Key Risks & Mitigations

| Risk | Why It Matters | Mitigation |
| :--- | :--- | :--- |
| **Escape analysis bugs across `async` closures** | A dangling pointer into a reset per-request arena causes memory corruption inside the worker. | Strictly conservative static analysis: default to Tier-3 QuickJS heap whenever escape is uncertain; test with ASan/UBSan in CI. |
| **QuickJS `JSValue` refcount leaks on exceptions/deopts** | QuickJS-NG requires exact `JS_DupValue`/`JS_FreeValue` pairing across every control-flow exit. | Track Tier-3 handles created during a request in a deterministic request cleanup table + LLVM unwind landing pads, verified by QuickJS's built-in runtime leak assertions (`JS_FreeRuntime`). |
| **Worker launcher ↔ `.jam` ABI drift** | Updating the runtime host could break already-compiled worker `.jam` artifacts. | Version `jam_worker_descriptor.abi_version` strictly; keep `packages/runtime/c/aot_abi.h` minimal and stable, and support rolling recompilation on ABI bumps. |
| **LLVM `-O3` deploy-time latency** | Slow deploy builds hurt developer experience. | Use `-O0`/`-O1` in `jam dev` for sub-second iteration and `-O3` only in production `jam build`; cache compiled `node_modules` IR/object units by content hash. |
| **v1 IPC capability breadth** | Supporting HTTP, `fetch`, WS/SSE, and VFS in v1 is a substantial surface. | Build all capabilities atop one uniform multiplexed stream/RPC framing layer (`stream_id` + `opcode`) so each binding is a small, isolated codec module. |
