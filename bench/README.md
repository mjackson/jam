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

> **Note on Bun comparator:** Historical `results.json` was captured with Bun `1.4.4` (`--compile` only, `aot_module_bytes: null`). The harness now requires pinned **Bun `bun-v1.5.0`** (`bun build --compile --aot`, SHA-256 verified in [`box/http-prepare.sh`](./box/http-prepare.sh)) and refuses earlier `1.4.x`/`1.3.x` versions.

### Linux HTTP A/B Summary (Hetzner `ccx33`)

Exploratory paired run comparing `289394a` → `48f8d89` on dedicated **AMD EPYC-Milan** (8 vCPU, ~32 GiB RAM, kernel `6.8.0-137-generic`, 3 pairs × 3 windows, `checksums.txt` OK, `16,109,195` HTTP 200s, server destroyed). Repeat with six pairs and five windows before drawing conclusions. `%` deltas are medians of within-pair percentages (not ratios of displayed req/s medians). This historical run predated the `hono`, `zod`, and `preact_ssr` routes now registered in `http_ab.py`.

| Workload | 1w req/s (`289394a` → `48f8d89`) | 6w req/s (`289394a` → `48f8d89`) | 6w stats (`p50` / `p99` / `PSS`) |
| --- | ---: | ---: | --- |
| `hello` | 78,856 → 85,847 (+6.6%) | 144,503 → 137,184 (-5.1%) | p50 0.11→0.10 ms, p99 2.50→3.01 ms, PSS 11.68→11.63 MiB |
| `webapi` | 29,917 → 32,659 (+11.7%) | 51,027 → 67,522 (+32.1%) | p50 0.57→0.29 ms, p99 1.53→3.33 ms, PSS 13.96→14.40 MiB |
| `router_json` | 27,998 → 29,846 (+9.3%) | 47,465 → 60,598 (+26.5%) | p50 0.63→0.33 ms, p99 1.47→3.39 ms, PSS 14.18→14.75 MiB |
| `compute` | 25,428 → 60,510 (+134.2%) | 45,549 → 125,177 (+174.7%) | p50 0.68→0.17 ms, p99 1.40→1.92 ms (+23.2%), PSS 11.98→11.83 MiB |
| `compute:health` | 76,277 → 82,302 (+7.1%) | 144,670 → 137,304 (-6.2%) | p99 2.26→3.09 ms (+30.4%) |
| `scoring` | 15,446 → 27,953 (+83.2%) | 30,765 → 61,022 (+98.7%) | p50 1.03→0.32 ms, p99 1.78→3.49 ms (+99.3%) |
| `hybrid_mix` | 15,743 → 30,151 (+87.3%) | 31,388 → 61,901 (+99.3%) | p50 0.99→0.30 ms, p99 1.58→3.51 ms (+102.1%) |
| `js_heavy` | 2,762 → 2,736 (-0.9%) | 8,372 → 8,110 (-3.1%) | p99 6.08→6.90 ms (+11.9%), PSS 15.89→16.23 MiB |

`First response ms` (which includes process launch) rose `+0.8%` to `+6.9%` across all 16 rows. Marginal density (`N=50`): `hello` PSS `357.7 → 359.1 KiB/w` (Dirty `345.9 → 345.8`), `js_light` PSS `469.1 → 475.6 KiB/w`, `js_heavy` PSS `711.2 → 809.7 KiB/w`. Under tight `max_memory` (`2mb`), `js_light` served `200/200` HTTP 200 responses (`11.58 → 11.77 MiB` PSS).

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
| [`micros/`](./micros/) | 7 deterministic pure-AOT CPU microbenchmarks (`numeric_loop`, `object_shape`, `json_serde`, `closure_hof`, `ssr_string`, `regex_route`, `dynamic_js`). |
| [`holdout/`](./holdout/) | 5 unseen anti-overfitting holdout benchmarks (`ast_eval`, `constraint_solver`, `raytrace_vec`, `api_transform`, `component_ssr`). |
| [`extended/`](./extended/) | 5 extended language-category pure-CPU benchmarks (`async_pipeline`, `map_set_graph`, `binary_codec`, `spread_destruct`, `unicode_text`). |
| `tests/apps/*/src/bench_cpu.ts(x)` | 3 real-world unmodified external npm pure-CPU workloads (`rw_zod`, `rw_preact`, `rw_markdown_yaml`). |
| [`box/http_ab.py`](./box/http_ab.py) | Isolated Linux paired HTTP A/B runner (12 workloads including `hono`, `zod`, `preact_ssr`, optional `--comparator bun-aot`) and `micros` runner (`--suite core\|holdout\|extended\|realworld\|all`) with pinned Bun `1.5.0` AOT comparator. |
| [`box/perf_profile.py`](./box/perf_profile.py) | Isolated Linux `perf record`/`perf report` (with `perf stat` fallback) + optional `JAM_AOT_PROFILE=1` dynamic host-call profiler (`bench/box/benchbox perf`). |
| [`compare.py`](./compare.py) | Runs `jam-bench`, `jam serve`, QuickJS-NG, and Bun 1.5.x AOT locally for directional checks, with `--suite core\|holdout\|extended\|realworld\|all`, `--filter`, Bun AOT binary caching, compile time / `.jam` size reporting, and resilient per-workload error handling. |

### Pure-AOT Microbenchmarks, Holdout, Extended & Real-World npm Suites

Run the 7 core microbenchmarks, 5 unseen holdout benchmarks (`holdout/`), 5 extended language-category benchmarks (`extended/`), 3 real-world npm workloads (`rw_zod`, `rw_preact`, `rw_markdown_yaml`), or all 20 workloads (checksum-verified across Jam baseline, Jam candidate, and pinned Bun `1.5.0` AOT) on an isolated Linux benchbox:

```sh
bench/box/benchbox micros-ab <base> <candidate> --suite core --runs 5 --warmup 1 --comparator bun-aot
bench/box/benchbox micros-ab <base> <candidate> --suite holdout --runs 5 --warmup 1 --comparator bun-aot
bench/box/benchbox micros-ab <base> <candidate> --suite extended --runs 5 --warmup 1 --comparator bun-aot
bench/box/benchbox micros-ab <base> <candidate> --suite realworld --runs 5 --warmup 1 --comparator bun-aot
bench/box/benchbox micros-ab <base> <candidate> --suite all --runs 5 --warmup 1 --comparator bun-aot
```

The report includes a `Geomean` summary row covering `Base/Cand`, `Base/Comp`, and `Comp/Cand` geometric-mean speedups across completed rows, and records per-arm error rows cleanly without aborting remaining workloads.

### Head-to-Head HTTP A/B with Bun `1.5.0` AOT Comparator & Linux `perf` Profiling

Compare two Jam builds head-to-head against pinned Bun `1.5.0` AOT (`--comparator bun-aot`) on identical `oha` load, CPU masks, warmup/duration, and response SHA-256 verification (including real frameworks `hono`, `zod`, `preact_ssr`):

```sh
bench/box/benchbox http-ab <base> <candidate> --workloads hono,zod,preact_ssr,scoring,router_json,compute,hello --comparator bun-aot
```

Profile a single build and workload on an isolated Linux benchbox (top 30 `perf report` symbols with `perf stat` fallback, plus optional `JAM_AOT_PROFILE=1` dynamic host-call breakdown):

```sh
bench/box/benchbox perf <build> <workload> --url /run --duration 5 --profile
```

Or run microbenchmarks locally for quick directional checks (caches compiled Bun 1.5 AOT binaries under `.cache/bench-bun-aot/` and skips Bun if installed version is not `1.5.x`):

```sh
python3 bench/compare.py --micros --micro-runs 3
python3 bench/compare.py --holdout --micro-runs 3
python3 bench/compare.py --micros --suite extended --micro-runs 3
python3 bench/compare.py --micros --suite realworld --micro-runs 3
python3 bench/compare.py --micros --suite all --micro-runs 3
python3 bench/compare.py --micros --suite all --filter rw_ --micro-runs 3
```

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
- `--micros` — Run the pure-AOT microbenchmarks (defaults to `--suite core`).
- `--holdout` — Shorthand for `--micros --suite holdout` (runs the 5 unseen holdout benchmarks under `bench/holdout/`).
- `--suite <core|holdout|extended|realworld|all>` — Select core (`bench/micros/`), holdout (`bench/holdout/`), extended (`bench/extended/`), realworld (`tests/apps/*/src/bench_cpu.ts(x)`), or all 20 benchmarks when running microbenchmarks (implies `--micros`).
- `--filter <substr>` — Filter selected microbenchmarks by substring (e.g. `--filter numeric_loop`).
- `--no-bun-cache` — Disable `.cache/bench-bun-aot/` binary caching for Bun 1.5 AOT microbenchmarks.
- `--micro-runs <N>` — Number of measured runs per microbenchmark when `--micros` or `--holdout` is set (default: `3`).
