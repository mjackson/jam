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

**Milestone 2 Complete → Milestone 3 Next:**
- **Whole-program bundler & resolver (`src/bundler/`):** `node_modules` resolution (`package.json` `exports` with `worker` > `browser` > `import`/`require` > `default`, subpath wildcards, legacy fields), circular ESM/CJS/JSON bundling, line-preserving `tsb`-AST type stripping, `define` constant folding, and DCE.
- **Whole-program fixpoint analysis (`src/analysis/`):** closed-world shape discovery, direct-call devirtualization, closure capture analysis via `tsb.Bindings`, and conservative static escape analysis (`NoEscape` Tier-2 arena vs `MayEscape` Tier-3 QuickJS heap).
- **Guarded specialization & QuickJS-NG fallback (`src/ir/`, `src/llvm/`, `runtime/`):** `llvm.expect.i1` tag guards with spec-compliant QuickJS-NG slow paths, dual-entrypoint `@jam_qjs_*` thunks, deterministic per-request QuickJS handle table (10,000-request stress test with zero `JS_FreeRuntime` refcount leaks), and `.jam_frames` merged TS `file:line:col` stack traces.
- All 12 unit & integration tests pass with `0` lint findings and zero memory/UB errors under `--asan` and `--ubsan`.

### Milestone 1 Benchmark Snapshot (Apple Silicon macOS)

| Metric | **jam** (AOT LLVM IR + Zygote) | **Bun 1.5.0** (`--compile --aot`) | **QuickJS-NG** (Interpreted) |
|---|---:|---:|---:|
| Worker artifact size | **33.5 KB** (`.dylib`) | 51.1 MB standalone / 606.6 KB module | 1.16 MB |
| Steady-state cold start | **0.35 ms** | 14.24 ms | 2.80 ms |
| RSS / worker | **1.3 MB** (100 workers, flat across 10k reqs) | 20.7 MB | 2.35 MB |
| Compute throughput (`computeSum(1000)` + JSON) | **276,924 req/s** (multiplexed IPC) | — | 71,850 req/s (in-proc) |
| HTTP/1.1 keep-alive (single Python client) | **9,783 req/s** (sandboxed + IPC) | 12,000 req/s (in-proc) | — |
