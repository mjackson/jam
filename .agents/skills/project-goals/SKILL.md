---
name: project-goals
description: Objective success criteria, North-Star budgets, hard regression floors, and per-subsystem measurement commands for Jam. Use when scoping work, evaluating whether a change improves Jam, defining acceptance criteria, or checking for regressions.
---

# Project Goals

Objective targets, non-negotiable regression floors, and exact measurement commands for Jam and every workspace subsystem. Keep decisions anchored to what can be measured and reproduced.

## Overall Runtime North-Star Targets

| Metric | Target | Notes |
| :--- | :--- | :--- |
| Cold start (`fork` → first byte) | **< 1 ms** steady-state (**< 5 ms** pool revival SLA) | Pre-warmed template process + single `mmap()` of flat `.jam` image |
| Base worker binary + runtime footprint | **~2–6 MB** | Compact zero-JIT runtime without heavyweight JIT engines |
| Idle worker RSS | **< 1–2 MB** | Shared read-only `.text`/`.rodata` pages across forks |
| Worker density (Linux `smaps_rollup` PSS) | **> 3,000 workers/GiB** | Measured across 1,000+ live workers on Linux |
| Typed TS hot-path throughput | **≥ Bun 1.5 AOT** | LLVM `-O3` optimizations + zero refcounting on arena/stack values |
| Request arena teardown | **O(1) (< 1 µs)** | Single pointer reset after response + `ctx.waitUntil()` settle |
| Production soak reliability | **24-hour flat RSS** | Multi-tenant Linux soak with zero FD leaks and zero zombie processes |

---

## Hard Regression Floors (Non-Negotiable Gates)

A change does **not** ship if any applicable floor fails. All applicable floors are enforced by **CI** (`.github/workflows/ci.yml`) on every push to `main` and PR. Locally before pushing, run only the scoped subset covering changed files per `AGENTS.md §2` (`make test-pkg PKG="..."`, area conformance suites, and targeted checks) rather than running `make verify-full` serially on every push:

| Gate | Requirement | Command |
| :--- | :--- | :--- |
| **C safety & boundary checks** | First-party C/H confined to `packages/runtime/c/`, informational C LOC report (no hard cap — exercise caution so C does not balloon), structural bans (`JS_Eval` outside `qjs_adapter.c`, no `JSClassDef`/opaque in C, no `malloc`/`calloc`/`realloc` in `web_ops.{c,h}`), 0 suppression pragmas (comment-stripped), 0 unsafe libc imports (`nm -u`), 0 `-Werror` / `clang --analyze` findings | `make check-c` |
| **Precompiled built-ins hygiene** | `packages/web/src/web_builtins_gen.blood` matches `packages/web/builtins/` byte-for-byte with zero `eval()`, `new Function()`, or `node:*` imports | `make check-builtins` |
| **Monotonic WPT & AOT ratchets** | Live outputs meet `tools/wpt/ratchet.json` and `tools/aot_conformance/ratchet.json`, and ceilings/floors/manifest entries never regress vs. `origin/main` | `make check-ratchets` and `python3 scripts/check_ratchets.py --monotonic-only --base origin/main` |
| **Typecheck & lint** | 0 check errors, 0 `blood lint` findings (scoped locally; all workspace packages in CI) | `make test-pkg PKG="<pkg>"` (CI: `make check && make lint`) |
| **Tests & formal verification** | 100% passing unit tests, sibling `*_tests.blood` suites, host fast-path regression assertions, Pure-AOT `.jam` size budgets, and `pkg/verify` state-machine specs | `make test-pkg PKG="<pkg>"` (CI: `make test`) |
| **Sanitizers** | Clean AddressSanitizer and UndefinedBehaviorSanitizer runs (CI-enforced on Linux x64/arm64 via `san_re` in `.github/workflows/ci.yml`; run locally via `make test-pkg-san PKG="jam_runtime"` when touching C/FFI) | `make test-pkg-san PKG="<pkg>"` (CI: `make test-san`) |
| **Real-world apps E2E** | Differential Layer 2 (Node ESM) + Layer 3 (Jam HTTP E2E + security) app suite passes (CI-enforced; run locally when touching bundler/CLI/HTTP E2E behavior) | `make test-apps` |
| **Release package & binary size** | Relocatable release archive builds, passes relocated smoke test, and stays within `scripts/binary_size_budgets.json` (CI-enforced; run locally when touching packaging or large codegen/web cuts) | `make package && make check-size` |
| **Release-note parity** | Valid `.changes/` entries and lockstep 7-file version parity (when making user-facing changes) | `make changes-validate` |
| **Isolation & fault containment** | Zero direct worker net/FS syscalls (forbidden syscalls terminate with `SIGSYS` on Linux zero-FS lockdown); zero cross-request or cross-tenant fault blast radius on OOM, timeout, or crash | Adversarial sandbox & fault tests |
| **Official perf evidence** | Local runs (`make bench`, `bench/compare.py`) are **directional only**; official benchmark claims require paired isolated Linux runs via [run-benchmark](../run-benchmark/SKILL.md) (`bench/box/benchbox`) | `bench/box/benchbox` (with explicit user authorization for cloud infrastructure) |

---

## Per-Subsystem Scorecards & Measurement Commands

### `packages/ts` (`jam_ts`) — Native TypeScript Frontend

- **Success criteria:**
  - **100% parity** on the pinned upstream TypeScript 7.1.2 scanner, syntax, binder, and transpile suites.
  - Zero runtime capabilities (`caps: []`).
  - Checker-free, source-coordinate-preserving ESNext TS/JSX emission + Source Map v3 encoding.
- **Measure:**
  - `make ts-upstream` (runs `make ts-scanner`, `make ts-corpus`, `make ts-transpile`)
  - `make test-pkg PKG="jam_ts"` (CI: `make test`)

### `packages/web` (`jam_web`) — Precompiled TS Web APIs & Pure-Blood Primitives

- **Success criteria:**
  - Monotonically rising Web Platform Tests (WPT) pass counts across `tools/wpt/ratchet.json` and `tools/wpt/manifest.json`.
  - All JS-facing Web APIs implemented in precompiled TypeScript (`packages/web/builtins/web/*.ts` with captured primordials and private `ops` closure); zero mutable global caches (preserving CoW fork sharing).
  - Untrusted byte parsing, codecs, crypto, ring buffers, opaque handle tables (`WebHandleTable`), and AOT runtime helpers (`web_aot_ops.blood`) live once in `packages/web/src/*.blood` as `@c_fn`s shared by QuickJS-NG (`web_ops.c`) and AOT LLVM (`JamHostApi`).
- **Measure:**
  - `make gen-builtins && make check-builtins`
  - `make wpt` (or `make wpt WPT_ARGS="--filter <area>"`)
  - `make wpt-report`
  - `make check-ratchets`
  - `make test-pkg PKG="jam_web"` (CI: `make test` and `make test-san`)

### `packages/compiler` (`jam_compiler`) — Bundler, SSA IR, LLVM Emitter & `JAM1` Linker/Verifier

- **Success criteria:**
  - 100% differential parity against the QuickJS-NG oracle with zero undefined behavior (including sequential multi-request arena resets).
  - Monotonically rising `aot` tier coverage (`tools/aot_conformance/ratchet.json`, `aot` > `hybrid_thunk` > `hybrid`) with zero unrecorded tier downgrades.
  - Compact, self-contained `.jam` (`JAM1`) flat images with zero external imports, zero relocations, zero writable globals, 4 KiB-aligned code/rodata split, and zero `WX` segments.
  - Fast dev compile latency (`-O0`/`-O1`) alongside peak production optimization (`-O3`).
- **Measure:**
  - `make aot-scorecard` (zero-`clang` post-opt SSA stats, per-pass SSA verify, and emitted LLVM IR slow-call counts)
  - `make aot-fuzz` (deterministic 3-way QuickJS vs `-O1` vs `-O3` differential fuzzing across typed + dynamic JS workers)
  - `make aot-conformance` and `make aot-conformance-report` (per-pass SSA verification on by default)
  - `./.cache/jam-aot-conformance --case <file.ts> --bisect` and `--dump-ir [--fn <substr>]`
  - `./.cache/jam-aot-conformance --audit-apps` (bailout leaderboard for `examples/` and `tests/apps/`)
  - `make aot-test262` (pinned upstream Test262 differential sweep)
  - `jam build <entry> -o <out.jam> --explain-aot` (inspect printed `mode=`, module count, byte size, and specialization hints)
  - `make check-ratchets` and `make test-pkg PKG="jam_compiler"` (CI: `make test` and `make test-san`)

### `packages/runtime` (`jam_runtime`) — Sandbox, IPC, Scheduler & Host Loop

- **Success criteria:**
  - Verified pure-Blood state machines via `pkg/verify` (`HttpConnSm`, `WorkerPoolSm`, `WorkerStreamSm`, `WsConnSm`, `EgressConnSm`, as implemented).
  - `< 1 ms` steady-state cold start (`< 5 ms` pool revival SLA) without stalling hot-tenant p99 latency during churn or cold bursts.
  - Zero FD leaks, zero zombie processes, and flat RSS under load and soak tests.
  - Strict protocol and security enforcement: RFC 9112 smuggling checks, SSRF/IP-pinning egress protection, VFS symlink/path-traversal confinement and storage quotas, and hard `seccomp-bpf`/`cgroups v2` caps on Linux.
- **Measure:**
  - `make check-c`, `make test-pkg PKG="jam_runtime"`, and `make test-pkg-san PKG="jam_runtime"` when touching C/FFI (CI: `make test` and `make test-san`)
  - Churn latency probe: `./jam serve bench/churn.json --max-workers 3` vs `--max-workers 2` with `./.cache/jam-bench churn 8787 375` (compare hot p50/p99 and total elapsed time)
  - Directional local perf: `make bench BENCH_ARGS="200 8 3"` or `python3 bench/compare.py`
  - Official Linux perf: `bench/box/benchbox bench` / `bench/box/benchbox http-ab` (via [run-benchmark](../run-benchmark/SKILL.md))

### `packages/cli` (`jam`) & Real-World Compatibility

- **Success criteria:**
  - Zero external toolchain required to serve prebuilt `.jam` artifacts.
  - Clean relocatable release archives staying within `scripts/binary_size_budgets.json` and passing relocated smoke tests.
  - Real-world WinterCG apps (Hono, Zod, `jose` including `EdDSA`, React SSR) deploy, pass verification, and run end-to-end behind the worker pool supervisor.
- **Measure:**
  - `make build`
  - `make test-apps`
  - `make package` and `make check-size`

---

## Using & Updating in Autonomous Goal Loops

- **During autonomous goal runs:** Treat this skill as **read-only**. Do not loosen targets, floors, or measurement commands mid-run to declare victory.
- **Updating out-of-band:** If a run discovers a missing subsystem metric or stale verification command, note it in the commit/handoff summary so it can be updated in a dedicated follow-up change.
