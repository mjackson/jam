---
name: profile-performance
description: Diagnose Jam performance gaps, isolate Blood AOT LLVM IR vs. QuickJS-NG fallback and IPC costs, and verify optimizations on isolated Linux hardware.
---

# Profile Jam performance

Agree on the metric and workload before interpreting profiles. Use `make bench BENCH_ARGS="200 8 3"` or `python3 bench/compare.py` only for quick local directional checks. For official measurements and Linux profiling, use an isolated Hetzner `ccx33` server via [run-benchmark](../run-benchmark/SKILL.md), including its cleanup trap.

## Locate the cost

1. Preserve the slow workload, target commit, Blood toolchain version (`workspace.blood`), `clang`/`ld.lld` versions, build flags (`--release --lto thin --opt 3`), input artifact hash, and expected response body.
2. Measure compile time, `.jam` artifact size, first cold start, steady-state cold start, warm IPC/HTTP throughput, latency percentiles (`p50`/`p99`), and memory (`VmRSS`, `RssAnon`, or root-readable `smaps_rollup` PSS) separately.
3. Reproduce the uninstrumented baseline in balanced paired blocks using `bench/box/benchbox http-ab`. Inspect both run orders (`base first / candidate first`), min–max range, and sample spread before treating a delta as real. At concurrency 1, `1,000,000 / req_per_sec` gives µs/op for that window; inverting median throughput does not give mean latency or p99.
4. Confirm whether the workload compiles through the **AOT LLVM IR** fast path or falls back to **QuickJS-NG** (`jam build` prints `mode=...`). Separate compiler/lowering time, worker spawn/fork time, host HTTP proxy overhead, IPC framing/dispatch, and JS/Web API execution.
5. Build nested controls with the same observable output (for example: `/health` fixed response, `/hello` minimal JSON, `/compute` async compute loop) and verify exact HTTP status, headers, and response body hashes.

## Identify and test a mechanism

- Sample release binaries (`blood build --release --lto thin --opt 3`) separately from throughput runs. On Linux, use `perf` when host permissions allow it; never relax host monitoring policy. Keep `bins/<name>.toolchain` (including `readelf -p .comment`) alongside raw profile data.
- Check both AOT-generated worker code (`jam` IR/LLVM output) and first-party runtime C shims (`packages/runtime/c/`) as well as QuickJS-NG (`packages/runtime/vendor/quickjs-ng/`). Verify that hot paths stay within the Blood-first language boundary and `scripts/check_c.sh` rules.
- For multi-part optimizations, run a 3-way paired ablation (`before` vs. `part A` vs. `part A+B`) on the same isolated Hetzner box so a regression in one part is not masked by another.
- Re-run uninstrumented `benchbox bench` and `benchbox http-ab` after each change and check throughput, p99, first-response cold start, and RSS independently. Treat small or unstable deltas as inconclusive.
- Record raw commands, tested revisions, host topology/pinning, useful dead ends, tradeoffs, and cleanup verification in the PR description.
