# jam

An ahead-of-time (AOT) compiled, ultra-dense TypeScript/JavaScript Workers runtime for untrusted code—built in Blood with a native TypeScript frontend (`packages/ts`), direct LLVM IR emission, QuickJS-NG, and zygote-forked process sandboxes.

## Documentation

- [Architecture Design](docs/architecture.md) — Complete system architecture, built-in TypeScript frontend (`packages/ts`), LLVM IR AOT lowering, 3-tier memory model, zygote/seccomp isolation, IPC protocol, and key risks.
- [Implementation Roadmap](ROADMAP.md) — Remaining milestones (4C–6), shared invariants, and concrete acceptance checks for completing the runtime.

## Quickstart

```sh
make check         # check-c (allowlist, -Werror, nm -u, clang --analyze) + check-web-opcodes + blood check
make test          # check + blood lint (0 findings) + blood test
make test-san      # blood test --asan and --ubsan
make wpt           # run WPT Web Standards suite via tools/wpt (.cache/jam-wpt)
make ts-upstream   # run upstream TypeScript 7.1.2 scanner, syntax/binder corpus, and transpile suites via tools/ts_conformance (tools/ts_conformance/harness/)
make build         # builds ./jam
./jam preflight    # verifies clang/LLVM, QuickJS-NG, Tier-2 arena, and built-in TS frontend
./jam build bench/compute.ts -o /tmp/compute.dylib --emit-ll
./jam verify /tmp/compute.dylib
./jam analyze bench/compute.ts
./jam serve /tmp/compute.dylib --port 8787
./jam bench        # runs cold-start, density (100 workers), and 10k-req IPC benchmarks
python3 bench/compare.py   # head-to-head vs Bun 1.5.0 (--compile --aot) & QuickJS-NG
```

## Status

**Milestone 4B Complete (Blood-First Runtime, Concurrent Streaming IPC & WPT-Verified Web Standards) → Milestone 4C Next:**
- **Blood-first workspace & mechanical C guardrails (`AGENTS.md`, `scripts/check_c.sh`):** All untrusted parsers, binary verifiers, IPC multiplexers, worker event loops, HTTP/1.1 host proxy, bundler, analyzer, IR/LLVM compiler, TypeScript frontend, and Web Standards live in memory-safe Blood across five layered workspace packages (`packages/ts`, `packages/web`, `packages/compiler`, `packages/runtime`, `packages/cli`). First-party C (`packages/runtime/c/`) is strictly restricted to an allowlisted syscall/QuickJS/C-ABI shim set gated by `-Wall -Wextra -Wshadow -Wconversion -Wundef -Wformat=2 -Werror`, `nm -u` unsafe-symbol audit, and `clang --analyze` (0 findings).
- **Concurrent streaming IPC & non-blocking HTTP/1.1 host proxy (`packages/runtime/src/ipc/`, `packages/runtime/src/host/http_host.blood`):** Single non-blocking `poll(2)` loops on both host and worker multiplex concurrent `stream_id`s with `WINDOW_UPDATE` credit backpressure, faithful `Content-Type` forwarding, strict RFC 9112 smuggling rejection, and `pkg/verify` formally verified state machines (`WorkerStreamSm`, `HttpConnSm`).
- **Native Blood WinterCG Web Standards (`packages/web/src/web_*.blood`, `packages/runtime/src/web/web_{bridge,js,native}.blood`, plus `tools/wpt/manifest.json`):** Standalone native Blood implementations of WHATWG `URL`, `URLSearchParams`, `TextEncoder`/`TextDecoder`, `atob`/`btoa`, `JSON`, `FormData`, `DOMException`, and Node `Buffer` exposed via a stack-fast-path `JamHostApi` bridge (for pure-AOT workers) and zero-JS per-global lazy native QuickJS-NG bindings, verified against upstream WPT suites (`make wpt`).
- **Unified AOT + Hybrid compiler, bundler & fixpoint analysis (`packages/compiler/`, `packages/runtime/src/build/build.blood`):** `jam build` compiles single-file pure-AOT workers (`JAM_WORKER_FLAG_PURE_AOT`, **24 KB** live heap / **880 KB** macOS footprint) and multi-file/hybrid ESM/CJS/JSON workers (precompiled QuickJS `.qbc` bytecode + dual-entry `jam_qjs_*` thunks) through one unified pipeline with AST-span defines/DCE, symbol-ID escape analysis wired into IR lowering, tagged `async`/`await` resume (`Void`/`F64`/`I1`/`I32`/`Str`/`JamVal`), compile-time `_Static_assert` C↔LLVM ABI locks, and `.jam_frames` merged TS stack traces.
- **Hardened sandbox, preemption & static artifact verifier (`packages/compiler/src/security/artifact_verify.blood`, `packages/runtime/src/security/build_guard.blood`, `packages/runtime/c/sandbox_*.c`, `packages/runtime/c/seccomp_bpf.c`):** Linux namespaces/capabilities/`seccomp-bpf` allowlist (`x86_64` & `aarch64`), macOS `setrlimit` dev parity, CPU-time vs. wall-time split preemption with atomic LLVM loop-backedge polls + host watchdog `SIGKILL`, and Blood-native ELF64/Mach-O 64-bit static artifact verification.
- All unit, property, `pkg/verify` formal verification, WPT, and adversarial security tests pass with `0` lint findings and zero errors under `--asan` and `--ubsan`.

### Benchmark Snapshot (Apple Silicon macOS)

| Metric | **jam** (AOT LLVM IR + Clean Re-exec Zygote) | **Bun 1.5.0** (`--compile --aot`) | **QuickJS-NG** (Interpreted) |
|---|---:|---:|---:|
| Worker artifact size | **33.5 KB** (`.dylib`) | 51.1 MB standalone / 606.6 KB module | 1.16 MB |
| Steady-state cold start | **0.44 ms** | 13.48 ms | 2.94 ms |
| Footprint / worker (macOS 16 KB pages) | **880 KB** physical footprint (**24 KB** live heap; **1.2 MB** RSS) | 20.7 MB RSS | 2.35 MB RSS |
| Hello throughput (multiplexed IPC) | **348,310 req/s** | — | — |
| Compute throughput (`computeSum(1000)` + JSON) | **276,533 req/s** (multiplexed IPC) | — | 66,346 req/s (in-proc) |
| HTTP/1.1 keep-alive (single Python client) | **9,449 req/s** (sandboxed + `poll(2)` IPC) | 11,353 req/s (in-proc) | — |
