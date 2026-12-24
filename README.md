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
./jam verify /tmp/compute.dylib
./jam analyze bench/compute.ts
./jam serve /tmp/compute.dylib --port 8787
./jam bench        # runs cold-start, density (100 workers), and 10k-req IPC benchmarks
python3 bench/compare.py   # head-to-head vs Bun 1.5.0 (--compile --aot) & QuickJS-NG
```

## Status

**Milestone 3 Complete (Hardened Sandbox, Preemption & Build Security) → Milestone 4 Next:**
- **Linux & macOS sandbox layer (`runtime/sandbox.h`, `runtime/sandbox_linux.c`, `runtime/sandbox_macos.c`, `runtime/seccomp_bpf.c`):** Post-`dlopen` / pre-init worker lockdown with Linux `unshare` namespaces (`USER`/`NET`/`IPC`/`UTS`), full capability drop (`PR_CAPBSET_DROP`, `PR_CAP_AMBIENT_CLEAR_ALL`, `capset` v3), `PR_SET_PDEATHSIG(SIGKILL)`, `PR_SET_DUMPABLE(0)`, `PR_SET_NO_NEW_PRIVS`, `PR_SET_MDWE`, `cgroups v2` attachment, sealed `memfd` helper, and a portable classic-BPF `seccomp-bpf` allowlist (`x86_64` & `aarch64`, W^X `mmap`/`mprotect`, self-only `tgkill`, blocking `openat`/`socket`/`connect`/`fork`/`clone`/`execve`/x32/foreign arch) verified cross-platform via a classic-BPF VM self-test, plus honest `macos-process-only` `setrlimit` dev-mode parity.
- **Belt-and-suspenders preemption (`src/llvm/emit.blood`, `runtime/qjs_adapter.c`, `runtime/zygote.c`):** Monotonic atomic interrupt-flag polls (`load atomic i8 ... monotonic` + `@llvm.expect.i1`) on every LLVM loop backedge and non-leaf prologue, `JS_SetInterruptHandler` wired to the same flag in QuickJS-NG, per-request `setitimer(ITIMER_REAL)` delivering catch-proof HTTP `408` `JamTimeoutError` while keeping the worker alive for subsequent traffic, soft Tier-2 arena & QuickJS heap memory-bomb caps (HTTP `507` `JamMemoryLimitError`), and a host `poll()` watchdog `SIGKILL` backstop for uncooperative workers.
- **ELF64 / Mach-O artifact verifier & build security (`runtime/artifact_verify.c`, `src/security/build_guard.blood`, `jam verify`):** Zero-execution static binary verifier automatically invoked on `jam build` and before `jam_zygote_spawn()`, rejecting `W^X` segments, executable stacks, disallowed external imports (`system`/`open`/`socket`/etc.), and missing `jam_worker_descriptor`, plus `package.json` lifecycle script auditing (`postinstall`/`preinstall`/`install`) and `--ignore-scripts` enforcement.
- **Ultra-dense self-re-exec CoW Zygote, bundler & fixpoint compiler (`runtime/zygote.c`, `src/bundler/`, `src/analysis/`, `src/llvm/`):** Pure-AOT workers (`JAM_WORKER_FLAG_PURE_AOT`) run with **24 KB** live heap / **896 KB** macOS footprint (~3,000–5,000+ workers/GiB on Linux 4 KB pages), whole-program ESM/CJS/JSON bundling with build-time QuickJS `.qbc` bytecode, guarded specialization, `.jam_frames` merged TS stack traces, and non-blocking `poll(2)` HTTP/1.1 keep-alive proxy.
- All **19/19** unit, integration, and adversarial security tests pass with `0` lint findings and zero errors under `--asan` and `--ubsan`.

### Benchmark Snapshot (Apple Silicon macOS)

| Metric | **jam** (AOT LLVM IR + Clean Re-exec Zygote) | **Bun 1.5.0** (`--compile --aot`) | **QuickJS-NG** (Interpreted) |
|---|---:|---:|---:|
| Worker artifact size | **33.5 KB** (`.dylib`) | 51.1 MB standalone / 606.6 KB module | 1.16 MB |
| Steady-state cold start | **0.44 ms** | 13.48 ms | 2.94 ms |
| Footprint / worker (macOS 16 KB pages) | **880 KB** physical footprint (**24 KB** live heap; **1.2 MB** RSS) | 20.7 MB RSS | 2.35 MB RSS |
| Hello throughput (multiplexed IPC) | **348,310 req/s** | — | — |
| Compute throughput (`computeSum(1000)` + JSON) | **276,533 req/s** (multiplexed IPC) | — | 66,346 req/s (in-proc) |
| HTTP/1.1 keep-alive (single Python client) | **9,449 req/s** (sandboxed + `poll(2)` IPC) | 11,353 req/s (in-proc) | — |
