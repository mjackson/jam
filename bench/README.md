# Benchmarks

This directory contains `jam`'s head-to-head benchmark suite, the latest summary results, and the raw JSON output ([`results.json`](./results.json)) from the last run.

> **Official benchmarks:** All official benchmarks and paired A/B comparisons must run on a dedicated, isolated Linux server via `bench/box/benchbox` on the Hetzner `jam-bench` project (see [`.agents/skills/run-benchmark/SKILL.md`](../.agents/skills/run-benchmark/SKILL.md)). Local macOS/desktop runs (`make bench`, `python3 bench/compare.py`) are for quick directional checks only.

## Latest Results

Measured on **Apple M5** running **macOS 26.7.3 (25G342)** (`arm64`, `Apple clang version 21.0.0`), recorded on `2026-12-29T01:30:33Z` at commit [`fa8d411`](../) (`jam 0.11.1`). Full machine-readable output is stored in [`results.json`](./results.json).

| Metric | **jam** (AOT LLVM + Pre-Warmed Worker Launcher) | **Bun 1.4.4** (`--compile`) | **QuickJS-NG** (Interpreted) |
| --- | ---: | ---: | ---: |
| Worker artifact / binary size | **8.1 KB** `hello` / **8.1 KB** `compute` (`.jam`) | 85.0 MB standalone | 1.10 MB |
| Steady-state cold start | **0.56 ms** `hello` / **0.61 ms** `compute` | 7.68 ms | 3.27 ms (process) |
| Memory per worker | **960 KB** avg physical footprint (**1.3 MB** avg RSS) | 28.7 MB RSS | 2.25 MB max RSS |
| Hello throughput (multiplexed IPC) | **427,606 req/s** | — | — |
| Compute throughput (`computeSum(1000)` + JSON) | **292,834 req/s** (multiplexed IPC) | — | 72,499 req/s (in-proc) |
| HTTP/1.1 keep-alive (5,000 reqs, single Python client) | **20,518 req/s** (sandboxed + IPC) | 11,774 req/s (in-proc) | — |

**Worker density (`jam.density`):** 100 concurrent `hello` workers spawned in **37.5 ms**, averaging **960 KB** physical footprint and **1,360 KB** RSS per worker (**~1,092 workers/GiB**).

> **Note on Bun flags:** Bun `1.4.4` does not expose `--aot` or `--no-compile-runtime` in `bun build --help`, so `compare.py` ran `bun build --compile` and recorded `aot_module_bytes: null` in `results.json`.

## Raw Results (`results.json`)

The raw output from the latest run is checked in as [`results.json`](./results.json) (`schema_version: 1`) so scripts, dashboards, or regression checkers can process it directly without scraping Markdown tables.

Top-level keys:

- `schema_version` — Schema version integer (`1`).
- `metadata` — UTC timestamp, git commit SHA, `jam` version, OS/CPU/clang info, and benchmark parameters.
- `jam` — `hello` and `compute` worker stats (artifact bytes, compile time, first/steady cold start, throughput, RSS/footprint), `density` stats, and `http_keepalive` stats.
- `quickjs_ng` — Binary size, process cold start, max RSS, in-process cold start, batch timing, throughput, and JS heap usage.
- `bun` — Bun version, exact `build_flags`, compile time, standalone (and optional AOT module) byte size, steady-state cold start samples and mean, RSS, and `http_keepalive` stats (`null` if Bun is not installed).

Example query with `jq`:

```sh
jq '{jam_rps: .jam.compute.req_per_sec, jam_fp_kb: .jam.density.avg_footprint_kb, bun_cold_ms: .bun.steady_cold_start_ms}' bench/results.json
```

## Workloads & Reproducing

| File | Description |
| --- | --- |
| [`hello.ts`](./hello.ts) | Minimal JSON `fetch` worker used for baseline artifact size, cold start, IPC throughput, and density measurements. |
| [`compute.ts`](./compute.ts) | Typed `async`/`await` loop (`computeSum(1000)`) + JSON response worker used for AOT compute and HTTP/1.1 keep-alive measurements. |
| [`qjs_bench.c`](./qjs_bench.c) | In-process C harness running the equivalent compute workload on vendored QuickJS-NG. |
| [`compare.py`](./compare.py) | Runs `jam-bench`, `jam serve`, QuickJS-NG, and Bun (when installed) and writes raw JSON to `bench/results.json`. |

### Run Jam-Only Benchmarks

```sh
make bench
make bench BENCH_ARGS="200 8 3"   # quick smoke run (reqs concurrency density)
```

### Run Full Head-to-Head Comparison

Build `jam` and `jam-bench`, then run `compare.py` (writes `bench/results.json` by default):

```sh
make build bench-build
python3 bench/compare.py
```

Options for `bench/compare.py`:

- `--output <path>` — Write raw JSON results to a custom path instead of `bench/results.json`.
- `--no-write` — Print results to stdout without writing a JSON file.
