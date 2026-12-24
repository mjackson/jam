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
./jam serve /tmp/compute.dylib --port 8787
./jam bench        # runs cold-start, density (100 workers), and 10k-req IPC benchmarks
python3 bench/compare.py   # head-to-head vs Bun 1.5.0 (--compile --aot) & QuickJS-NG
```

## Status

**Milestone 1 Complete → Milestone 2 Next:**
- Full TypeScript (`tsb` semantic checker) → Jam SSA IR (`src/ir/`) → day-one `async`/`await` coroutine state machines → direct opaque-pointer LLVM IR (`src/llvm/`) → native `.dylib`/`.so` (`clang -O3 -fPIC -shared`) with zero external libc imports.
- Pre-warmed zygote fork-server (`runtime/zygote.c`), multiplexed Unix `socketpair` binary IPC (`runtime/ipc.c`), Tier-2 O(1)-reset per-request bump arena (`runtime/aot_abi.c`), and HTTP/1.1 keep-alive host proxy (`runtime/http_host.c`).
- All unit and integration tests pass with `0` lint findings and zero memory/UB errors under `--asan` and `--ubsan`.

### Milestone 1 Benchmark Snapshot (Apple Silicon macOS)

| Metric | **jam** (AOT LLVM IR + Zygote) | **Bun 1.5.0** (`--compile --aot`) | **QuickJS-NG** (Interpreted) |
|---|---:|---:|---:|
| Worker artifact size | **33.5 KB** (`.dylib`) | 51.1 MB standalone / 606.6 KB module | 1.16 MB |
| Steady-state cold start | **0.35 ms** | 14.24 ms | 2.80 ms |
| RSS / worker | **1.3 MB** (100 workers, flat across 10k reqs) | 20.7 MB | 2.35 MB |
| Compute throughput (`computeSum(1000)` + JSON) | **276,924 req/s** (multiplexed IPC) | — | 71,850 req/s (in-proc) |
| HTTP/1.1 keep-alive (single Python client) | **9,783 req/s** (sandboxed + IPC) | 12,000 req/s (in-proc) | — |
