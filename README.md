# jam

An ahead-of-time (AOT) compiled, ultra-dense TypeScript/JavaScript Workers runtime for untrusted code—built in Blood on top of [`tsb`](https://github.com/mjackson/tsb), direct LLVM IR emission, QuickJS-NG, and zygote-forked process sandboxes.

## Documentation

- [Architecture Design](docs/architecture.md) — Complete system architecture, `tsb` Semantic API seam, LLVM IR AOT lowering, 3-tier memory model, zygote/seccomp isolation, IPC protocol, and key risks.
- [Implementation Roadmap](roadmap.md) — Step-by-step milestones (Milestones 0–5), build order, and concrete acceptance/verification checks for every subsystem.

## Quickstart

```sh
make test          # blood check + blood lint (0 findings) + blood test
make build         # builds ./jam
./jam preflight    # verifies clang/LLVM, QuickJS-NG, Tier-2 arena, and tsb seam
./jam build bench/compute.ts -o /tmp/compute.dylib --emit-ll
./jam analyze bench/compute.ts
./jam serve /tmp/compute.dylib --port 8787
./jam bench        # runs cold-start, density (100 workers), and 10k-req IPC benchmarks
python3 bench/compare.py   # head-to-head vs Bun 1.5.0 (--compile --aot) & QuickJS-NG
```

## Status

**Milestone 2 + Architecture Density Hardening Complete → Milestone 3 Next:**
- **Ultra-dense self-re-exec CoW Zygote & pure-AOT fast path (`runtime/zygote.c`, `src/llvm/emit.blood`):** Clean self-re-execed `jam-zygote` (empty host env, `RLIMIT_CORE=0`, `RLIMIT_FSIZE=0`, Linux `PR_SET_PDEATHSIG(SIGKILL)`, `mallopt`/`malloc_trim(0)`/`malloc_zone_pressure_relief`, single `poll(2)` loop). Pure-AOT workers (`JAM_WORKER_FLAG_PURE_AOT`) skip QuickJS-NG completely (only **24 KB** live heap allocated, **880 KB** physical footprint on macOS arm64 — just **32 KB** above an empty 5-line C `fork()` process; **>3,000–5,000+ workers/GiB** on Linux 4 KB pages). Hybrid workers create a fresh post-fork `JSRuntime` for per-tenant OS CSPRNG entropy, compact GC + trim heap after request #1, and use a `4 KiB` Tier-2 bump arena.
- **Whole-program bundler & build-time QuickJS bytecode (`src/bundler/`, `src/qjs.blood`, `runtime/qjs_adapter.c`):** `node_modules` resolution (`package.json` `exports` with `worker` > `browser` > `import`/`require` > `default`, subpath wildcards, legacy fields), circular ESM/CJS/JSON bundling, AST-span ESM rewriting (multiline `import`/`export`, zero string-literal false positives), line-preserving `tsb`-AST type stripping, `define` constant folding, DCE, and build-time QuickJS-NG `.qbc` bytecode precompilation (`@jam_fallback_bc` via `JS_WriteObject(..., JS_WRITE_OBJ_BYTECODE | JS_WRITE_OBJ_STRIP_SOURCE)`).
- **Whole-program fixpoint analysis (`src/analysis/`):** closed-world shape discovery, direct-call devirtualization, closure capture analysis via `tsb.Bindings`, and conservative static escape analysis (`NoEscape` Tier-2 arena vs `MayEscape` Tier-3 QuickJS heap).
- **Guarded specialization, `JS_NewCFunctionMagic` thunks & `poll(2)` HTTP/1.1 proxy (`src/ir/`, `src/llvm/`, `runtime/`):** `llvm.expect.i1` tag guards with spec-compliant QuickJS-NG slow paths, clean `JS_NewCFunctionMagic` dual-entrypoint `@jam_qjs_*` thunks, deterministic per-request QuickJS handle table (10,000-request stress test with zero `JS_FreeRuntime` refcount leaks), `.jam_frames` merged TS `file:line:col` stack traces, and non-blocking `poll(2)` multiplexed multi-client HTTP/1.1 keep-alive proxy (`runtime/http_host.c`).
- All 13 unit & integration tests pass with `0` lint findings and zero memory/UB errors under `--asan` and `--ubsan`.

### Benchmark Snapshot (Apple Silicon macOS)

| Metric | **jam** (AOT LLVM IR + Clean Re-exec Zygote) | **Bun 1.5.0** (`--compile --aot`) | **QuickJS-NG** (Interpreted) |
|---|---:|---:|---:|
| Worker artifact size | **33.5 KB** (`.dylib`) | 51.1 MB standalone / 606.6 KB module | 1.16 MB |
| Steady-state cold start | **0.44 ms** | 13.48 ms | 2.94 ms |
| Footprint / worker (macOS 16 KB pages) | **880 KB** physical footprint (**24 KB** live heap; **1.2 MB** RSS) | 20.7 MB RSS | 2.35 MB RSS |
| Hello throughput (multiplexed IPC) | **348,310 req/s** | — | — |
| Compute throughput (`computeSum(1000)` + JSON) | **276,533 req/s** (multiplexed IPC) | — | 66,346 req/s (in-proc) |
| HTTP/1.1 keep-alive (single Python client) | **9,449 req/s** (sandboxed + `poll(2)` IPC) | 11,353 req/s (in-proc) | — |
