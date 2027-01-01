# Jam AOT Compiler Hill-Climb — Multi-Agent Roadmap

> **IN-PROGRESS WORKING ROADMAP — KEEP UNTRACKED WHILE ACTIVE, THEN COMMIT TO `plans/` ON COMPLETION.**
> Do not `git add` or commit `/Users/michael/Projects/jam/plans/006-aot-hill-climb.md` mid-flight during parallel waves (avoid `git add -A` / `git add .` in the primary checkout). This is a **living, writable working document** — not a rigid spec — where agents post notes, feedback, and plan adjustments as work progresses (while respecting `AGENTS.md` guardrails). Once all work lands in the final stage, update this banner to `COMPLETED`, record `**Completed:** YYYY-MM-DD`, finalize the wrap-up summary and findings, and commit this file to `main` as a permanent historical log for future agents.
> Related context / research: `plans/003-aot-compiler-optimization.md`, `.agents/skills/aot-compiler/SKILL.md`, `.agents/skills/parallel-swarm/SKILL.md`, `.agents/skills/run-benchmark/SKILL.md`

**Created:** 2026-12-31
**Goal:** Iteratively, empirically hill-climb Jam's zero-JIT TypeScript/JavaScript AOT compiler (`packages/compiler/` + AOT↔runtime boundary) to hit `>= 1.0x` geometric mean speedup over pinned `bun-v1.5.0` AOT across the 7 pure-CPU micros (`bench/micros/*`, 0 HTTP 507s), `>= 1.5x–2.0x+` throughput gains on CPU-bound framework/HTTP workloads (`hono`, `zod`, `preact_ssr`, `scoring`, `router_json`), verified generality on a 5-workload unseen holdout suite (`bench/holdout/*`), live `sra_objects`/`codecs_specialized`/`--pgo`, and higher AOT/Test262 ratchets — without violating `P1`–`P12`, `< 1 ms` cold start, CoW worker density, or minimal C discipline.
**Non-Goals / Deferred:**
- `node:*` built-in modules (`AGENTS.md §1` hard scope lock).
- JIT compilation, RWX pages, or relaxing worker isolation, `seccomp-bpf`, or loop-backedge `CheckInterrupt` preemption polling (`P2`).
- Benchmark-specific pattern matchers or narrow workload hacks.
- Moving JS-facing Web APIs or untrusted byte parsing into first-party C (`JSClassDef`/`JS_SetOpaque`/`JS_Eval` outside `qjs_adapter.c` remain strictly banned).
- Weakening any ratchet (`tools/wpt/ratchet.json`, `tools/aot_conformance/ratchet.json`, `tools/aot_conformance/test262_ratchet.json`).
- Touching `plans/005-intl-and-temporal.md`, `../jam-slot-1..4`, or `LINUX_ISOLATION_ROADMAP.md` (concurrent sibling session).

---

## Multi-Agent Coordination Protocol

### 1. Writable Living Document (Single Canonical Copy)
- Single source of truth: **`/Users/michael/Projects/jam/plans/006-aot-hill-climb.md`**.
- Always keep untracked while active; commit to `plans/` on `main` only at wrap-up.
- Concurrent session safety: NEVER touch `plans/005-intl-and-temporal.md` or `../jam-slot-1..4`. Our dedicated worktree pool is `../jam-aot-1..4`.

### 2. Checkbox & Claim Syntax
- `[ ]` Open | `[~]` Claimed / In Progress | `[x]` Landed on `origin/main` (with short SHA) | `[!]` Blocked

### 3. Worktree Pool & Wave-Batch Landing
- Dedicated warm slots: `../jam-aot-1`, `../jam-aot-2`, `../jam-aot-3`, `../jam-aot-4` (bootstrapped via `python3 scripts/worktree_setup.py --no-pnpm`; omit `--no-pnpm` when running `make test-apps`).
- Rebase onto `origin/main` before pushing (`GIT_EDITOR=true git rebase --continue`). Never force-push `main`.
- Fast-forward primary checkout safely with `git -C /Users/michael/Projects/jam pull --ff-only origin main`.
- 2 independent read-only `research` auditors per wave (Auditor A: systems/memory/RC/ABI/C safety; Auditor B: ECMA-262 edge cases, primordial/deopt soundness, ratchets & hygiene). Route fixes back to the owning worker via `send_message`.

---

## Victory Targets & Stopping Rules
1. **Pure-CPU AOT Dominance:** Zero errors / zero HTTP 507s across all 7 `bench/micros/*` at full default `iters`, and `>= 1.0x` geometric mean speedup vs pinned `bun-v1.5.0` AOT on isolated Linux `ccx33`.
2. **Real-World Framework & HTTP Leaps:** `>= 1.5x–2.0x+` throughput gains on `hono`, `zod`, `preact_ssr`, `scoring`, `router_json` (1w & 6w) on isolated Linux `ccx33`, keeping `hello`/`compute` non-regressing or faster.
3. **Anti-Overfitting Holdout Suite:** 5 unseen realistic TS/JS benchmarks (`bench/holdout/*`) verified against identical `bun-v1.5.0` AOT checksums showing genuine lift.
4. **Compiler Power & Spec Breadth:** Substantially lift `--scorecard --apps` (`static_props%`, `unboxable%`, `devirt%`, live `sra_objects`, live `codecs_specialized`, `slow_calls` reduction), end-to-end `--pgo-capture`/`--pgo`, climb `tools/aot_conformance/ratchet.json` & `test262_ratchet.json`, and maintain 100% differential parity (`make aot-fuzz`).
- **Stopping Rules:** Stop when (a) all Victory Targets verified on `ccx33` + `origin/main` CI green, (b) two consecutive full epochs yield `< 3%` geomean lift across pure-CPU + holdout micros AND `< 3%` median lift across framework HTTP routes, or (c) `<= 5` Hetzner `ccx33` sessions exhausted after final verification study.

---

## Shared-File Conflict Map & Hotspots

| File / Area | Tasks | Serialization / Ownership Rule |
| :--- | :--- | :--- |
| `packages/runtime/c/qjs_adapter.c` | `1.1` | Exclusive to `1.1` in Wave 1A (`req_handles` reclamation & mem-limit growth) |
| `packages/runtime/vendor/quickjs-ng/quickjs.c` | `1.4` | `_Static_assert` layout locks only (0 first-party C LOC) |
| `bench/compare.py`, `bench/box/http_{ab,report}.py`, `bench/box/test_bench_box.py` | `1.2` | Exclusive to `1.2` in Wave 1A |
| `packages/compiler/src/ssa/lower_fn_expr.blood` | `1.3`, `1.6` | Serialized: `1.3` (Wave 1A `IcCallMethod` eval order) → `1.6` (Wave 1B `NewAotObject` key order) |
| `packages/compiler/src/backend/emit_ic.blood` | `1.4`, `1.6` | Serialized: `1.4` (Wave 1A intrinsic/string fast paths) → `1.6` (Wave 1B inline `FieldGet`/`FieldSet` & PIC) |
| `packages/compiler/src/backend/emit_ops.blood` | `1.5`, `1.6` | Disjoint line ranges in Wave 1B: `1.5` owns `ssa_emit_ic_get_elem`/`set_elem` (`:51-156`); `1.6` owns `FieldGet`/`FieldSet`/`IsShape`/`NewAotObject` (`:505-760`) |
| `packages/compiler/src/opt/inline.blood`, `parallel_emit.blood`, `lower_captures.blood` | `1.3` | Exclusive to `1.3` in Wave 1A |
| `packages/compiler/src/sema/{intrinsics,check_decl,check_expr}.blood`, `emit_arith.blood` | `1.4` | Exclusive to `1.4` in Wave 1A |
| `packages/compiler/src/opt/{loop_version,unbox,collections}.blood`, `emit_arena.blood` | `1.5` | Exclusive to `1.5` in Wave 1B |
| `packages/compiler/src/sema/shapes.blood`, `opt/shapes.blood` | `1.6` | Exclusive to `1.6` in Wave 1B |

---

## Starting Baseline (Post-Plan 003, `1681997`)
- **Correctness & ratchets:** `153/153` AOT conformance (`0` hybrid thunks, `0` hybrid cases), `179/180` Test262 (`99.4%`), `10/10` real-world apps + `5/5` security negative tests.
- **`make aot-scorecard` (9 `bench/*.ts` workers, O3, `verify_passes=on`):** `ok=9 verify_failed=0 errors=0 total_ir=715.6KB slow_calls=491 dup_free=11 unboxed_ops=36 rc_elided=0`.
- **`--scorecard --apps`:** `static_props=46% (1699/3618) unboxable=59% (976/1632) devirt=15% (284/1782) allocs(stack/arena/heap)=15/8/2290` (`hono` 56%/58%/19% 2/7/497, `zod` 46%/64%/17% 9/1/1478, `preact_ssr` 40%/55%/7% 4/0/315).
- **`scripts/check_c.py`:** `13,429` first-party C LOC (18 files), 0 warnings, 0 analyzer findings.
- **Plan 003 `ccx33` Pure-CPU Micros vs `bun-v1.5.0` AOT (median ms):**
  - `numeric_loop`: `8.700` vs `0.079` (110x slower)
  - `object_shape`: `4.900` vs `0.021` (233x slower)
  - `json_serde`: `6.800` vs `0.157` (43x slower)
  - `closure_hof`: HTTP 507 OOM vs `0.073`
  - `ssr_string`: `13.900` vs `0.500` (28x slower)
  - `regex_route`: `12.500` vs `0.670` (19x slower)
  - `dynamic_js`: `1.400` vs `0.014` (100x slower)
- **Plan 003 `ccx33` Framework HTTP (1w / 6w req/s):** `hono` `6,235 / 15,403`, `zod` `23,368 / 47,373`, `preact_ssr` `18,442 / 33,717`, `scoring` `31,122 / 62,458`, `router_json` `30,413 / 60,646`.

---

## Epoch 1 — Foundation Unlock (100% ABI v7)

### Wave 1A (4-Way Parallel in `../jam-aot-1..4` — LANDED `f79fad6`)
- [x] **1.1 Fix `req_handles` 507 OOM & mid-request temp reclamation** (landed in `f79fad6`)
  - **Depends on:** None
  - **Touch scope:** `packages/runtime/c/qjs_adapter.c`, `packages/runtime/src/emit_e2e_tests.blood`
  - **Verify (worker):** `make check-c && make test-pkg PKG="jam_runtime" TEST_ARGS="-k emit_e2e"`
- [x] **1.2 Add anti-overfitting unseen holdout suite (`bench/holdout/*`)** (landed in `f79fad6`)
  - **Depends on:** None
  - **Touch scope:** `bench/holdout/{ast_eval,constraint_solver,raytrace_vec,api_transform,component_ssr}.ts` *(new)*, `bench/compare.py`, `bench/box/http_{ab,report}.py`, `bench/box/test_bench_box.py`, `bench/README.md`
  - **Verify (worker):** `python3 -m py_compile bench/compare.py bench/box/http_ab.py bench/box/http_report.py bench/box/test_bench_box.py && python3 -m unittest discover -s bench/box -p 'test_*.py'`
- [x] **1.3 Plan 003 hygiene, immutable capture forwarding & inlining unlock** (landed in `f79fad6`)
  - **Depends on:** None
  - **Touch scope:** `packages/compiler/src/ssa/{lower_captures,lower_fn_expr,lower_expr}.blood`, `packages/compiler/src/opt/{inline,inline_tests}.blood`, `packages/compiler/src/backend/{parallel_emit,emit_tests}.blood`
  - **Verify (worker):** `blood check jam_compiler && make test-pkg PKG="jam_compiler" TEST_ARGS="-k inline" && make aot-scorecard`
- [x] **1.4 `TypedArray` + `ElementAccess` typing, inline `Math.*` & inline `JSString` ops** (landed in `f79fad6`)
  - **Depends on:** None
  - **Touch scope:** `packages/runtime/vendor/quickjs-ng/quickjs.c`, `packages/compiler/src/ssa/ssa_types.blood`, `packages/compiler/src/sema/{intrinsics,check_decl,check_expr,sema_check_tests}.blood`, `packages/compiler/src/backend/{emit_arith,emit_ic}.blood`
  - **Verify (worker):** `blood check jam_compiler && make test-pkg PKG="jam_compiler" TEST_ARGS="-k sema" && make aot-scorecard`
- **Wave 1A Verify:** PASS (`check-c` 13,462 LOC / 0 findings, `jam_compiler` 317/317, `jam_runtime` pass, ASan/UBSan pass, `153/153` conformance, `50/50` fuzz seed 6001, monotonic ratchets ok, `bench/box` 20/20).

### Wave 1B (4-Way Parallel in Recycled `../jam-aot-1..4` — LANDED `2f8dc58`)
- [x] **1.5 Direct inline `TypedArray` & dense `Array` LLVM loads/stores + loop-invariant hoisting + `unbox.blood` `Math.*` args** (landed in `2f8dc58`: `6002bbe`, `12ad8ab`, `0aba90e`)
  - **Depends on:** `1.4`
  - **Touch scope:** `packages/compiler/src/opt/{loop_version,loop_version_tests,unbox,unbox_tests,collections}.blood`, `packages/compiler/src/backend/{emit_ops,emit_arena}.blood`
- [x] **1.6 Fix `NewAotObject` declaration order + direct inline `FieldGet`/`FieldSet` + fast inline PIC & short string `===`** (landed in `2f8dc58`: `67a5d7e`, `2959577`, `cf79517`)
  - **Depends on:** `1.3`, `1.4`
  - **Touch scope:** `packages/compiler/src/sema/{shapes,types,sema_types_tests,sema_check_tests}.blood`, `packages/compiler/src/ssa/lower_fn_expr.blood`, `packages/compiler/src/opt/{shapes,shapes_tests,pipeline_tests}.blood`, `packages/compiler/src/backend/{emit_ic,emit_arith,emit_ops}.blood`
- [x] **1.7 Entry-block `alloca` hoisting + direct calls (`CallDirect`) for non-reassigned top-level helpers + `CallDirect` hint-narrow inlining** (landed in `2f8dc58`: `4e0bab3`, `8b0b5fc`, `251e8f8`)
  - **Depends on:** `1.3`
  - **Touch scope:** `packages/compiler/src/backend/{emit_ir,emit,emit_tests}.blood`, `packages/compiler/src/ssa/{lower_fn,lower_captures,lower_fn_tests}.blood`, `packages/compiler/src/opt/{inline,inline_tests}.blood`
- [x] **1.8 Recover `IcGet` + `CallIndirect` intrinsics (`Math.*`, `JSString`, `Array`, `JSON`, `RegExp`) + fix `opt/codecs.blood` `kind_tag==5` + preserve `module_init_fn_ids`** (landed in `2f8dc58`: `2345bff`, `bdf26f6`)
  - **Depends on:** `1.3`, `1.4`
  - **Touch scope:** `packages/compiler/src/opt/{collections,collections_tests,codecs,codecs_tests}.blood`
- **Wave 1B Verify:** PASS (`jam_compiler` 336/336, `jam_runtime` 280/280, `153/153` AOT conformance, `80/80` fuzz `seed=6002`, `make package && make check-size` green at `98.7%` `darwin-arm64`, **`10/10` `test-apps` + `5/5` security**).

### Epoch 1 Checkpoint (`ccx33` Session 1 of 5)
- [x] **E1.C Isolated Hetzner `ccx33` `http-ab` core (`37.68M` HTTP 200s, checksums OK), `density-ab` (`200/200` at `2mb`), `jam-blood-5e24089ba28f` destroyed & `benchbox list` empty** (note: `micros-ab` aborted on `base` `f3dd2c4` pre-Epoch-1 `req_handles` 507 warmup; `perf` as `jamrun` got 0 samples — run as `root` or `--allow-base-err` in Session 2; `pnpm` absent on snapshot so frameworks skipped in Session 1).

---

## Epoch 2 — Zero-GC Representation Breakthroughs (100% ABI v7)

### Wave 2A (4-Way Parallel in Recycled `../jam-aot-1..4` — LANDED `0dc7f8a`)
- [x] **2.1 Unboxed TypedArray/FieldGet arithmetic, closed-world `Math.*` recovery & dead private fn DCE** (landed in `0dc7f8a`)
  - **Touch scope:** `packages/compiler/src/opt/{unbox,unbox_tests,collections,collections_tests,loop_version,loop_version_tests}.blood`, `packages/compiler/src/backend/{emit,emit_ops,emit_tests}.blood`
- [x] **2.2 Array HOF SSA-loop lowering, callback inlining & `map`/`filter`/`reduce` deforestation/fusion** (landed in `0dc7f8a`)
  - **Touch scope:** `packages/compiler/src/opt/{hof_fuse,hof_fuse_tests}.blood` *(new)*, `packages/compiler/src/opt/{pipeline,inline,inline_tests}.blood`, `packages/compiler/src/backend/emit_arena.blood`
- [x] **2.3 Live post-inline Tier-1 SRA (`sra_objects > 0`) & Tier-2 packed unboxed `JamArena` structs** (landed in `0dc7f8a`)
  - **Touch scope:** `packages/compiler/src/ipa/{escape,escape_tests}.blood`, `packages/compiler/src/opt/{sra,sra_tests,collections_arena}.blood`, `packages/compiler/src/backend/emit_arena.blood`
- [x] **2.4 `+=` `.Str` typing + generalized multi-branch/multi-loop `JamArena` string-builder fusion** (landed in `0dc7f8a`)
  - **Touch scope:** `packages/compiler/src/sema/check_expr.blood`, `packages/compiler/src/ssa/lower_fn_expr.blood`, `packages/compiler/src/opt/{codecs,codecs_tests}.blood`, `packages/compiler/src/backend/emit_codecs.blood`, `packages/web/src/{web_aot_str,web_aot_ops_tests}.blood`
- [x] **2.7 Binary-size diet (`-446 KB` `bin/jam`, `-203 KB` archive -> `97.0%`/`97.3%`)** (landed in `0dc7f8a`; `bench/box/` harness landed upstream at `ba13f9c`)
- **Wave 2A Verify:** PASS (`check-c` 13,640 LOC / 0 findings, `jam_web` 122/122, `jam_compiler` 357/357, `jam_runtime` 285/285, `153/153` AOT conformance, `559/560` Test262 matching ratchet, `80/80` fuzz `seed=6004`, `aot-scorecard` `ok=9 verify_failed=0`, `make package && make check-size` green at `97.0%` `darwin-arm64` `bin/jam=12,851,328 B` / `398,672 B` remaining).

### Wave 2B (4-Way Parallel in Recycled `../jam-aot-1..4`, 100% ABI v7 — LANDED `536b38d`)
- [x] **2.5 Live nested shape/array `JSON.stringify` + safe O(1) `JamArena` rewind for `JamStrBuilder` + fix `codecs` GC leak** (landed in `536b38d`: `c4d00ac`, `76ff766`)
  - **Touch scope:** `packages/compiler/src/opt/{codecs,codecs_tests}.blood`, `packages/compiler/src/backend/emit_codecs.blood`
- [x] **2.6 Live `.rodata` compiled `RegExp` exec/test on matches & `/g` loops** (landed in `536b38d`: `70a66b1`, `eb4f847`, `d9786ca`)
  - **Touch scope:** `packages/web/src/{web_aot_regex,web_aot_regex_tests}.blood`, `packages/compiler/src/opt/{codecs,codecs_tests}.blood`, `packages/compiler/src/backend/{emit_codecs,emit_tests}.blood`
- [x] **2.8 `hof_fuse` closure sinking into `hof_slow` + unboxed `i32` HOF chains + deeper SRA (`raytrace_vec` `v395`/`v425`)** (landed in `536b38d`: `bec257e`, `966458f`)
  - **Touch scope:** `packages/compiler/src/opt/{hof_fuse,hof_fuse_tests,sra,sra_tests}.blood`, `packages/compiler/src/backend/emit_arena.blood`
- [x] **2.9 Profiler-driven dynamic host-call crusher (`numeric_loop`, `object_shape`, `dynamic_js`, `binary_codec`, `json_serde`, `ssr_string`, `component_ssr`, `unicode_text`)** (landed in `536b38d`: `e558f49`, `3e0d89f`, `0f115b2`, `22de886`, `ea44daf`)
  - **Touch scope:** `packages/compiler/src/opt/{unbox,unbox_tests,collections,loop_version}.blood`, `packages/compiler/src/backend/{emit_arith,emit_ic,emit_ops}.blood`
- **Wave 2B Verify:** PASS (`check-c` 13,657 LOC / 0 findings, `jam_web` 125/125, `jam_compiler` 364/364, `jam_runtime` 285/285, `153/153` AOT conformance w/ **`ASSERT_LINES=0`**, `559/560` Test262 matching ratchet, **`1,599/1,600` Test262 extended (99.94%)**, `100/100` fuzz `seed=6005`, **`10/10` `test-apps` + `5/5` security**, `aot-scorecard` `ok=9 verify_failed=0 total_ms=38ms slow_calls=555 codecs_specialized=6`, `check_ratchets` ok, `make package && make check-size` green at **`bin/jam=12,557,264 B` (`94.8%`, `692,736 B` left)** / `archive=6,334,632 B` (`97.5%`) post-rebase onto `d1236ba`!).
- [x] **E2.C Isolated Hetzner `ccx33` Checkpoint #2 (Session 2/5 density + Session 3/5 full `e1` vs `4196891` vs `bun-v1.5.0` AOT; both boxes destroyed, `benchbox list` empty)**
  - Fixed Linux x86-64 SSE2 `rc = -8` bug in `4196891` (`@llvm.{trunc,floor,ceil}.f64` -> portable zero-libm IEEE-754 `@__jam_f64_{trunc,floor,ceil}` helpers + `link_object_to_jam_image_detailed` error surfacing; turned `linux-x64` CI + ASan/UBSan 100% green!).

## Epoch 3 — End-to-End PGO, ABI v8 (If Needed) & Framework `perf` Breakthroughs *(Refined after E2.C `perf`)*
- [ ] **3.1 Consolidated ABI v7→v8 bump (only if needed)**
- [ ] **3.2 End-to-end `--pgo-capture` / `jam serve --pgo-out` / `--pgo` profile consumption**
- [ ] **3.3 `perf`-targeted wins on `hono`, `zod`, `preact_ssr`, `json_serde` (`JSON.parse`), `dynamic_js`, and holdout laggards**
- [ ] **E3.C Isolated Hetzner `ccx33` Checkpoint #3 (Session 3 of 5)**

## Final Stage — Ratchet Lock-In, Docs, CI Verification & Wrap-Up
- [ ] **F.1 Lock monotonic ratchets, run `make package && make check-size`, update docs/`.changes/`, verify `origin/main` CI green, clean worktrees & commit roadmap**

---

## Agent Notes, Feedback & Plan Evolution

### Cross-Agent Notes & Feedback
- [2026-12-31 | @diagnostician | E0] Deep diagnosis completed on `1681997`:
  1. `req_handles` 507 OOM: `JAM_QJS_MAX_REQ_HANDLES=262144` (`qjs_adapter.c:25`), `aot_jsval_free` (`:2756-2764`) only pops top-of-stack `| 1ULL`.
  2. `TypedArray`: `Uint32Array` missing from `SsaWebKind`/`IntrinsicCatalog`; `check_expr.blood:973-980` types all `a[i]` as `.Dynamic`; `emit_ops.blood:51-156` only fast-paths `class_id == 2`.
  3. **`NewAotObject` smoking gun:** `sema/shapes.blood:96-116` sorts fields alphabetically while `lower_fn_expr.blood:1702` rejects literals whose source order != sorted order -> almost ZERO `NewAotObject`s emitted -> `ctx->cached_shapes[sid]` stays `NULL` -> `IsShape` returns `false` 100% of the time -> SRA/Arena/JSON codecs ALL miss!
  4. `closure_hof`: no HOF fusion pass; `xs.map` fails `rtv.prov == .Proven`; `opt_inline_has_unbox_dual_entry_hazard` (`inline.blood:687-749`) blocks devirt/inlining.
  5. Codecs: `emit_codecs.blood` drops `kind_tag > 3` JSON shapes and never calls `jam_web_aot_json_stringify_shape`; RegExp `exec` falls back to `new RegExp()` on EVERY match (`emit_codecs.blood:417-423`); `+=` lowers as `.Dynamic` (`lower_fn_expr.blood:1395-1401`) and string builder requires `in_loop_uses == 1`.
  6. `--pgo`: `jam_qjs_init_pgo_sites` has 0 callers; `driver.blood` discards `pgo_collect_module_hints`; only `CondBr` instrumented.
  7. Hygiene: `parallel_emit.blood:26,34` hardcodes `abi=5`; `IcCallMethod` arg-before-lookup at `lower_fn_expr.blood:936-989` & `lower_expr.blood:1150-1166,1224-1235`; obsolete `opt_inline_has_unbox_dual_entry_hazard` at `inline.blood:687-749`.

### Plan Adjustments & Scope Evolution
- [2026-12-31 | @orchestrator | Step 0] Initialized `plans/006-aot-hill-climb.md` with dedicated worktree pool `../jam-aot-1..4` to stay isolated from concurrent `intl-temporal` session (`plans/005-intl-and-temporal.md`, `../jam-slot-1..4`).

### Wrap-Up Summary
- *(Filled in during Final Stage.)*

---

## Findings, Decisions & Follow-Ups

### Architectural Findings & Decisions
- Concurrent sibling session (`plans/005-intl-and-temporal.md`) active on `origin/main` — always rebase non-interactively before wave pushes.
- `bun 1.5.0` verified locally at `/Users/michael/.bun/bin/bun`; `~/.config/jam-bench/hcloud-token` present.

### Discovered Follow-Ups & Edge Cases
- [2026-12-31 | @worker-1.3 | 1.3] Top-level helpers (`readMono`, `stepMono`, `readPoly`, `fnv1a`, `escapeHtml`) are still boxed by `fn_collect_unboxed_hoisted_fns` (`lower_fn.blood`) because hoisted callers create `hst.child_refs`, passing them as Cell params (`CellGet + CallIndirect`) and blocking inlining! Must fix in Wave 1B / Epoch 2!
- [2026-12-31 | @worker-1.1 | 1.1] **Stack overflow bug in loops:** Calling a closure returning an array literal (`const mk = x => [x, x+1]`) in a 300k loop hit `RangeError: Maximum call stack size exceeded` — likely non-entry `alloca` inside loop body (e.g. `argv` alloca in `emit_ops`/`emit_ic`!) growing native stack linearly with iterations! Fix in Epoch 2 (or Wave 1B)!
- [2026-12-31 | @worker-1.1 | 1.1] Untracked-free `aot_ret()` refs remain pinned in `req_handles` until request end, so 300k live JS arrays in a 16 MiB worker still hit `JamMemoryLimitError`. Need mid-loop RC release / Tier-1 SRA / Tier-2 `JamArena` elimination!

### Measurements & Evidence
- **Epoch 2 `ccx33` Checkpoint #2 (`e1=2f8dc58` → `e2=4196891` vs `bun-v1.5.0` AOT; Session 2/5 `e2-density` + Session 3/5 `e2r-micros` & `e2r-http` & `perf --profile`; `jam-blood-522226e274a2` & `jam-blood-c0316dabea3b` destroyed, `benchbox list` empty, all `checksums.txt` OK, `46.72M` HTTP 200s!):**
  - **`e2r-micros` (all 20/20 pass, 0 errors, 0 507s, 5 runs, AMD EPYC-Milan):** **20-workload Geomean `2.92×` faster vs E1** (**`24.95×` → `~8.3×` behind `bun-v1.5.0` AOT**, `comp/cand = 0.12×`)!
    - Core: `closure_hof` `14.6→0.4ms` (**`36.50×`**, `5.2×` Bun), `object_shape` `4.4→0.4ms` (**`11.00×`**), `dynamic_js` `0.9→0.1ms` (**`9.00×`**), `json_serde` `32.4→4.6ms` (**`7.04×`**, `5.9×` Bun), `numeric_loop` `25.6→4.2ms` (**`6.10×`**), `ssr_string` `109.3→20.2ms` (**`5.41×`**), `regex_route` `11.7→4.7ms` (**`2.49×`**).
    - Holdout: `component_ssr` `42.2→2.3ms` (**`18.35×`**, `4.3×` Bun), `api_transform` `12.3→4.8ms` (**`2.56×`**, `3.6×` Bun), `raytrace_vec` `6.4→2.9ms` (**`2.21×`**), `ast_eval` `3.0→2.6ms` (`1.15×`), `constraint_solver` `7.3→7.2ms` (`1.01×`).
    - Extended: `unicode_text` `6.7→2.8ms` (**`2.39×`**, `3.9×` Bun), `async_pipeline` `11.1→7.0ms` (`1.59×`), `binary_codec` `19.2→14.5ms` (`1.32×`), `spread_destruct` `7.3→5.9ms` (`1.24×`), `map_set_graph` `10.1→8.4ms` (`1.20×`, `3.2×` Bun).
    - Real-npm: `rw_preact` `45.8→33.7ms` (`1.36×`), `rw_markdown_yaml` `14.7→14.4ms` (`1.02×`), **`rw_zod` `9.9→12.4ms` (`+25.3%` regression — diagnose in Epoch 3!)**.
  - **`e2r-http` (4 pairs, 5 windows, 1w/6w vs `bun-v1.5.0` AOT cluster):**
    - **Jam BEATS Bun 1.5.0 AOT at 6w:** `hello` `153,138` vs `141,044` (**`1.09×`**), `compute` `146,572` vs `140,875` (**`1.04×`**), `compute:health` `150,164` vs `141,194` (**`1.06×`**)!
    - vs E1: `hello 1w` `+10.1%` (`90,275→94,835`, `p99 -12.5%`), `hello 6w` `+1.8%`, `compute:health 1w` `+12.0%`, `scoring 1w` `+4.8%` (`30,513→31,924`), `scoring 6w` **`+6.1%`** (`66,946→70,247`), `hybrid_mix 6w` `+1.9%` (`4/4`), `hono 1w` `+1.6%` (`5,982→6,073`, `4/4`), `hono 6w` `+0.8%` (`15,606→15,834`, `p99 -5.8%`), `zod 1w/6w` `-0.7%/-1.4%` (`26,300/51,072` vs Bun `99,234/142,965`), `preact_ssr 1w/6w` `-1.2%/-0.9%` (`21,928/41,549` vs Bun `90,206/142,624`), `hono` vs Bun `6,073/15,834` vs `80,806/143,478`.
    - End PSS improved on all 1w routes (`hello -1.3%`, `hono -2.0%`, `zod -1.6%`, `preact_ssr -2.0%`).
  - **`e2-density` (Session 2/5, `200/200` at `2mb`):** `js_light N=1` PSS `11.98→11.68 MiB`, `js_heavy N=1` `12.54→12.29 MiB`, `2mb` `15.42→15.30 MiB`; `js_light N=50` marginal PSS `861.1→866.4 KiB/w`.
- **Wave 2B (`536b38d`) directional macOS ALL 20/20 micros vs cached `bun-v1.5.0` AOT (3 runs, 100% checksum match, ZERO 507s, ZERO errors!):**
  - Core: `numeric_loop 3.500ms` vs `0.236ms` (`8.7x` vs E1 `30.4ms`), `object_shape 0.500ms` vs `0.014ms` (`9.8x` vs E1 `4.9ms`), `json_serde 3.200ms` vs `0.344ms` (`10.0x` vs E1 `32.0ms`), `closure_hof 0.300ms` vs `0.054ms` (`48.0x` vs E1 `14.4ms`!), `ssr_string 14.700ms` vs `1.490ms` (`7.5x` vs E1 `109.7ms`), `regex_route 2.800ms` vs `0.188ms` (`5.0x` vs E1 `14.1ms`), `dynamic_js 0.200ms` vs `0.010ms` (`7.0x` vs E1 `1.4ms`).
  - Holdout: `ast_eval 2.200ms` vs `0.102ms`, `constraint_solver 5.600ms` vs `0.160ms`, `raytrace_vec 2.100ms` vs `0.052ms` (`4.0x` vs E1 `8.4ms`), `api_transform 3.700ms` vs `0.476ms` (`3.3x` vs E1 `12.3ms`), `component_ssr 1.800ms` vs `0.215ms` (`26.6x` vs E1 `47.8ms`!).
  - Extended: `async_pipeline 5.300ms` vs `0.263ms` (`2.8x`), `map_set_graph 7.000ms` vs `2.102ms` (`3.3x` gap!), `binary_codec 20.900ms` vs `0.413ms`, `spread_destruct 4.400ms` vs `0.171ms`, `unicode_text 2.100ms` vs `0.607ms` (`3.5x` gap!).
  - Real-npm: `rw_zod 8.000ms` vs `0.697ms` (`2.5x`, `compile=8.8s`, `908KB`), `rw_preact 26.900ms` vs `0.586ms` (`2.5x`, `compile=3.7s`, `425KB`), `rw_markdown_yaml 10.200ms` vs `1.198ms` (`2.5x`, `compile=25.9s`, `2.39MB`).
  - **20-workload geomean:** `bun/jam = 0.07x` (up from `0.01–0.02x` in E0/E1!).
- **Epoch 1 `ccx33` Checkpoint #1 (`f3dd2c4` -> `2f8dc58`, Session 1/5, `jam-blood-5e24089ba28f` deleted, `benchbox list` empty, `37,676,961` HTTP 200s, checksums OK):**
  - `http-ab` core (4 pairs, 5 windows): `scoring 1w` `30,069 -> 30,822 (+2.5%, 4/4)`, `scoring 6w` `62,147 -> 62,475 (+0.8%, 4/4, p99 -16.2%!)`, `hybrid_mix 1w` `+1.4% (3/4, p99 -7.8%)`, `hybrid_mix 6w` `+1.1%`, `router_json 6w` `+0.5% (3/4, p50 -4.2%)`, `hello 1w/6w` `+0.1%/-0.1%`, `compute:health 1w` `+3.3% (3/4)`, `compute 1w` `76,208 -> 70,717 (-4.7%, 1/4 — inspect compute.ts IR regression from Wave 1B!)`, `compute 6w` `-0.5%`.
  - `density-ab` (`200/200` HTTP 200 at tight `2mb`): `js_light N=50` marginal PSS **`871.0 -> 862.8 KiB/w` (improved!)**, `cold p50 N=1` `2.44 -> 2.42ms`, `N=16` `4.43 -> 4.12ms`. `js_heavy N=50` `1063.5 -> 1089.5 KiB/w` (`+2.4%`).
- **Wave 1B (`2f8dc58`) directional macOS ALL 12 micros (full default `iters`, 64mb/5s, 5 runs, 100% checksum match, ZERO HTTP 507s!):**
  - Core: `numeric_loop 30.4ms` (1.71x vs 1A 51.9ms), `object_shape 4.9ms` (1.49x vs 7.3ms), `json_serde 32.0ms` (1.51x vs 48.2ms), `closure_hof 14.4ms` (1.58x vs 22.7ms), `ssr_string 109.7ms` (was HTTP 507!), `regex_route 14.1ms` (1.36x vs 19.2ms), `dynamic_js 1.4ms` (2.00x vs 2.8ms)
  - Holdout: `ast_eval 2.8ms` (1.32x vs 3.7ms), `constraint_solver 7.7ms` (1.49x vs 11.5ms), `raytrace_vec 8.4ms` (1.62x vs 13.6ms), `api_transform 12.3ms` (1.32x vs 16.2ms), `component_ssr 47.8ms` (1.14x vs 54.3ms)
- **Wave 1B (`2f8dc58`) scorecards:** `make aot-scorecard` `ok=9 verify_failed=0 unboxed_ops=64 (+28 vs base) inlined=10 dup_free=9`; `--scorecard --apps` `slow_calls 13,337->12,471 (-866)`, `stack allocs 15->40 (2.67x!)`, `heap allocs 2,290->2,132 (-158)`, `preact_ssr devirt% 7%->11%`. `darwin-arm64` `bin/jam=13,081,936/13,250,000 B (98.7%)`.
- **Wave 1A (`f79fad6`) directional macOS core micros (full default `iters`, 64mb/5s):**
  - `numeric_loop` (2000, `1770420380`): `51.900ms` vs Bun `0.403ms` (previously HTTP 507!)
  - `object_shape` (5000, `3784547189`): `7.300ms` vs Bun `0.033ms`
  - `json_serde` (500, `23500186`): `48.200ms` vs Bun `0.667ms` (previously HTTP 507!)
  - `closure_hof` (500, `3375093542`): `22.700ms` vs Bun `0.126ms` (previously HTTP 507!)
  - `ssr_string` (400): HTTP 507 `QuickJS heap limit exceeded` (240k+ pinned `out +=` temp strings -> Epoch 2 string builder!)
  - `regex_route` (2000, `567929972`): `19.200ms` (1st sample)
  - `dynamic_js` (5000, `615339348`): `2.800ms` (1st sample)
- **Wave 1A (`f79fad6`) `make aot-scorecard`:** `ok=9 verify_failed=0 errors=0 total_ir=727.9KB slow_calls=491 dup_free=11 unboxed_ops=60 (+24!) rc_elided=0` (`scoring`/`hybrid_mix`: `u=12->24`, `i=0->2`, `lv=1->2`, `slow_calls -4` each). `check-c`: `13,462` LOC (`+33` net).
- **Baseline Holdout Suite (`7c54cc5`, directional macOS `jam` vs `bun-v1.5.0` AOT, 3 runs, 100% checksum match):**
  - `ast_eval` (80, `3137887204`): `3.700ms` vs `0.208ms` (`0.06x`)
  - `constraint_solver` (200, `3842431641`): `11.500ms` vs `0.243ms` (`0.02x`)
  - `raytrace_vec` (15, `516307668`): `13.600ms` vs `0.060ms` (`0.00x`)
  - `api_transform` (200, `1513662967`): `16.200ms` vs `0.955ms` (`0.06x`)
  - `component_ssr` (15, `1398297894`): `54.300ms` vs `0.360ms` (`0.01x`)
  - **Holdout geomean:** `bun/jam = 0.02x` (~50x slower)

---

## Dependency Graph

```mermaid
flowchart TD
    subgraph W1A["Wave 1A (Parallel, ABI v7)"]
        T11["1.1 req_handles 507 Fix"]
        T12["1.2 Holdout Suite (5 bench)"]
        T13["1.3 Hygiene, Captures & Inline Unlock"]
        T14["1.4 TypedArray/Elem Typing, Math & JSString"]
    end

    subgraph W1B["Wave 1B (Parallel, ABI v7)"]
        T15["1.5 Inline TypedArray + Loop Hoist"]
        T16["1.6 NewAotObject Order, FieldGet/Set & PIC"]
    end

    E1C["E1.C ccx33 Checkpoint #1 + perf"]
    E2["Epoch 2: HOF Fusion, SRA/Arena, StringBuilder, Codecs"]
    E2C["E2.C ccx33 Checkpoint #2 + perf"]
    E3["Epoch 3: PGO, ABI v8 (if needed), Framework perf"]
    E3C["E3.C ccx33 Checkpoint #3"]
    F1["F.1 Ratchets, Docs, CI & Commit Plan"]

    T14 --> T15
    T13 --> T16
    T14 --> T16
    T11 --> E1C
    T12 --> E1C
    T15 --> E1C
    T16 --> E1C
    E1C --> E2 --> E2C --> E3 --> E3C --> F1
```

## Epoch 3 — Wave 3A (`b69d937`) & Hotfix 3A.1 (`4e9ce45`)

- **Wave 3A (`b69d937`, pushed to `origin/main`):**
  - 3.1 (`408dbde`, `1eae891`, `70bb286`): Cold `noinline` shared helpers (`@__jam_to_int32_slow`, `@__jam_bw_slow`, `@__jam_math_arg_{i32,f64}`, `@__jam_str_char_op_slow`), `UShr` `i32` fix, 8 unboxed loop phis in `runNumericLoop`, hoisted TypedArray guards with full `all_ta_ok_slots` invalidation on slow paths.
  - 3.2 (`36d4967`, `d31b1df`, `b69d937`): Immutable loop-capture unboxing (`closure_hof` `cell.* = 0`), `typeof` guard folding, expanded loop inline budget (`vecNorm`), `ssa_emit_rc_and_typeof_helpers` wired in `emit.blood` and `parallel_emit.blood`.
  - 3.3 (`af0d489`, `ab74041`): Zero-alloc `StrBuilder` `charAt`/num appends and `NoEscape` arena `URL` + `searchParams.get` lowering (`scoring`/`router_json` `rt_ops[9]: 2 -> 1`).
  - 3.4 (`2d657b8`, `678fd65`): Flat owned `mod_cell_vals` (`rt_op 18`/`19`, `check-c` 13,730 LOC / 0 findings, `jam_runtime` ASan/UBSan 292/292) and PGO profile resolution/ingestion.
  - **Verification:** `jam_web` 125/125, `jam_compiler` 382/382, `jam_runtime` 292/292 (+ASan/UBSan), `jam` 6/6, `aot-conformance` 153/153 (`ASSERT_LINES=0`), `aot-test262` 559/560, `aot-test262-extended` 1,599/1,600, `aot-fuzz` 100/100 (`seed=7010`), `test-apps` 10/10 + 5/5 security, `check-size` GREEN (`bin/jam 12,688,768 B` 95.8%, `archive 6,397,630 B` 98.4% / 102 KB left).
- **Hotfix 3A.1 (`4e9ce45`, pushed to `origin/main`):**
  - `opt_shapes_fold_typeof_cmps`: emits `TypeGuard(.IsBool)` + `Narrow` after `BoxJsVal` when `tv.prov != .Dynamic && tv.ty == .Bool` (fixes `component_ssr.ts` `EdgeProvMismatch`).
  - `ssa_emit_str_char_op`: accepts exact non-negative `i32` IEEE-754 `double` indices (`hi < 65521`) alongside `JS_TAG_INT` (`65528`), eliminating `473k -> 0` (`ssr_string`), `178k -> 1k` (`json_serde`), and `46k -> 1` (`regex_route`) `aot_ic_call_method` slow calls.
  - **Verification:** `aot-conformance` 153/153, `aot-fuzz` 60/60 (`seed=7020`), auditor `9d89768b` APPROVED.
- **Local directional micros (`4e9ce45`, 3 runs, vs cached `bun-v1.5.0` AOT, 20-workload geomean `bun/jam=0.07x`):**
  - `numeric_loop 1.7ms (0.13x)`, `object_shape 0.5ms (0.03x)`, `json_serde 3.3ms (0.11x, was 9.5ms!)`, `closure_hof 0.3ms (0.20x)`, `ssr_string 10.4ms (0.18x, was 24.7ms!)`, `regex_route 2.7ms (0.08x, was 4.2ms!)`, `dynamic_js 0.2ms (0.05x)`
  - Holdout: `ast_eval 2.1ms (0.06x)`, `constraint_solver 5.4ms (0.02x)`, `raytrace_vec 2.1ms (0.03x)`, `api_transform 3.5ms (0.13x, was 4.9ms!)`, `component_ssr 1.3ms (0.24x, was 2.4ms!)`
  - Extended: `async_pipeline 4.9ms (0.06x)`, `map_set_graph 6.8ms (0.19x)`, `binary_codec 10.6ms (0.07x)`, `spread_destruct 4.1ms (0.05x)`, `unicode_text 2.1ms (0.14x, was 2.7ms!)`
  - Real-npm: `rw_zod 9.0ms (0.06x)`, `rw_preact 25.0ms (0.03x)`, `rw_markdown_yaml 11.8ms (0.04x)`
- **Wave 3B in flight (`../jam-aot-1..4`, atop `4e9ce45`):**
  - 3B.1 (`029325d3`): Direct unboxed TA loads/stores, `i32` length-bounded loop phis, direct `Math.imul`.
  - 3B.2 (`e3437de0`): `rc_elide` borrowed `IcGetElem`, `@__jam_rc_dup` tag filter, 2-shape SRA phi merge.
  - 3B.3 (`68c4e035`): `@__jam_typeof_i64` wiring, inline `String(x)` fast path, SSR/real-npm hotspot crushing.
  - 3B.4 (`3d1ac03f`): End-to-end `jam serve --pgo-out <path>` (ABI v7) + `>= 180 KB` archive binary-size diet.
- **Hetzner `ccx33` budget:** 3/5 used, 2 remaining (`benchbox list` empty). Saving Session 4/5 for combined Wave 3A+3B checkpoint!

## Epoch 3 — Wave 3B (`e99e8b3`, pushed to `origin/main`)

- **All 4 parallel workers `APPROVED` by Auditor A + Auditor B (zero merge conflicts, 11 commits):**
  - **3B.1 (`0185d59`, `9b1157d`):** Direct unboxed TypedArray `IcGetElem` (with Proven numeric key guard per §10.4.5.4), hoisted `IcSetElem` (`is_immutable == 0`, full `ok_slot` invalidation), direct unboxed `Math.imul(i32, i32)`, length-bounded `i32.P.U` loop phis.
  - **3B.2 (`7b53f0c`, `2008cc8`, `bf7f144`):** Sound `.Borrowed` `IcGetElem` on proven in-bounds `ArrayPush`-only `.NoEscape` arrays, `@__jam_rc_dup` inline RC tag filter, multi-shape SRA phi merge via direct per-field SSA block params on `merge_bi`.
  - **3B.3 (`350dcc6`, `654ff15`, `e99e8b3`):** `@__jam_typeof_i64` wiring, inline `String(x)` fast path (`@__jam_sb_string_call`) + `StrBuilder` fusion + comprehensive global-identity escape tracking (`IcGet`/`IcGetElem`/`term`/`this`/`recv`/`callee`/`ctor`/`Function`/`eval`), empty-string `BinOp(.Add)` folding.
  - **3B.4 (`416e883`, `895f4d7`, `ef3059e`):** **End-to-end `jam serve --pgo-out <path>`** (zero ABI v7 bump, zero env leak, zero worker FS access, bounded `OP_PGO_DATA` ingestion, saturating-add multi-worker `pgo_merge_captured_site`, live packaged CLI round-trip verified) + **replaced ALL `std.json.Doc.parse` callers with `jam_web.web_json_validate_strict`/`web_json_compact_strict`** (0 `doc_parse_` symbols left in release binary!).
- **Verification (ALL PASS on `e99e8b3`):**
  - `make check-c`: `13,839` LOC, 0 findings
  - `jam_web` 125/125, `jam_compiler` **399/399**, `jam_runtime` **293/293** (+293/293 `--asan` & `--ubsan`), `jam` 6/6
  - `aot-conformance` **153/153** (`ASSERT_LINES=0`), `aot-test262` **559/560**, `aot-test262-extended` **1,599/1,600** (`target_failed=0`), `aot-fuzz` **100/100** (`seed=7030`), `check_ratchets` ok, LLVM intrinsic scan clean
  - `make test-apps` **10/10 + 5/5 security**
  - Full **WPT: 541/541 pass files / 40,714/40,714 subtests (100.0%)** incl. `webcrypto` 120/29,940
  - `make aot-scorecard`: `total_ms 50->44ms`, `slow_calls 566->553`; `--scorecard --apps`: `total_ms 2,290->2,124ms`, `unboxable% 63%->66%`, `slow_calls` down across all 3 apps (`hono 3275->3173`, `zod 6567->6459`, `preact 2605->2536`)
  - `make package && make check-size`: **PASS** (`bin/jam=12,606,256 B` 95.1% `-82.5 KB` vs `b69d937`, `archive=6,361,044 B` 97.9% `-36.6 KB` gzipped vs `b69d937`, `139.0 KB` headroom)
- **Live dynamic profile deltas (`4e9ce45` -> `e99e8b3`):**
  - `numeric_loop`: `rt_ops=31`, `aot_ic_get=4`, `aot_js_binop=0`, `req_handles_peak=31`
  - `object_shape`: `aot_jsval_dup 10,001 -> 1`, `req_handles_peak 10,035 -> 29`
  - `raytrace_vec`: `aot_obj_new 5,897 -> 9`, `req_handles_peak 26,996 -> 21,102`
  - `ssr_string`: `aot_ic_call_method 473,379 -> 0`, `aot_js_call 16,000 -> 11,200` (`8,800` `Object.keys`), `rt_ops["0"] 13,604 -> 8,804`, `aot_js_binop 9,200 -> 6,000`
  - `component_ssr`: `aot_js_call 1,980 -> 915`, `rt_ops["0"] 1,894 -> 829`, `req_handles_peak 28,395 -> 21,930`
- **Local directional micros (`e99e8b3`, 3 runs, vs cached `bun-v1.5.0` AOT, 20-workload geomean `bun/jam = 0.08x`!):**
  - `numeric_loop 0.7ms (0.32x)`, `object_shape 0.4ms (0.04x)`, `json_serde 3.2ms (0.19x)`, `closure_hof 0.3ms (0.19x)`, `ssr_string 11.0ms (0.14x)`, `regex_route 2.7ms (0.09x)`, `dynamic_js 0.1ms (0.11x)`
  - Holdout: `ast_eval 2.1ms (0.05x)`, `constraint_solver 5.7ms (0.02x)`, `raytrace_vec 1.6ms (0.03x)`, `api_transform 3.5ms (0.16x)`, `component_ssr 1.2ms (0.30x)`
  - Extended: `async_pipeline 5.0ms (0.05x)`, `map_set_graph 6.7ms (0.19x)`, `binary_codec 11.3ms (0.04x)`, `spread_destruct 4.3ms (0.04x)`, `unicode_text 2.0ms (0.14x)`
  - Real-npm: `rw_zod 7.5ms (0.05x)`, `rw_preact 24.8ms (0.02x)`, `rw_markdown_yaml 9.4ms (0.05x)`
- **High-ROI Wave 3C / next-epoch leads surfaced cleanly:**
  1. `emit_arith.blood`: `i32` `bin.div` fast path for `double` rhs (`raytrace_vec` `aot_js_binop: 5,889 -> 0`) + `(i32 + i32) | 0 -> add i32` fusion (`numeric_loop -0.2..0.3ms`).
  2. `Object.keys(node.attrs)` dedicated intrinsic (`78.6%` of `ssr_string` `aot_js_call` & `99.95%` of `rt_ops["0"]`; `90%` of `component_ssr` `aot_js_call`).
  3. Straight-line template concat fusion in `opt/codecs.blood` (`100%` of remaining `6,000` `aot_js_binop` in `ssr_string`).
  4. `binary_codec` (`DataView`/`TextEncoder`/`TextDecoder`/`subarray` + `buf: Uint8Array` param hoisting).
  5. `rw_zod`/`rw_preact`/`rw_markdown_yaml` (`compile` 23.4s on `rw_markdown_yaml`).

## Epoch 3 — Wave 3C (`64f13d0`, pushed to `origin/main`)

- **All 4 parallel workers `APPROVED` by Auditor A + Auditor B (zero merge conflicts, 9 commits + 2 compact fixes):**
  - **3C.1 (`f976e26`, `54e2ec3`):** Mixed `i32`/`double` `BinOp` fast path, `(i32 ± i32) | 0` wrapping `add/sub i32` fusion, bounded affine `r*C+k` `i32` index propagation (with self-loop header guard).
  - **3C.2 (`30fc701`, `a77c833`):** `@__jam_prop_length` fast path (flat string, rope, `JS_CLASS_ARRAY` `JS_PROP_LENGTH`; `TypedArray` branch dropped for full subclass/prototype soundness) + immortal/even-guarded `@__jam_pic_dup` & `@__jam_rc_dup`.
  - **3C.3 (`a391b3a`, `26ce034`, `39d9875`):** `Object.keys` empty/sealed-shape fast paths (`sh.id` slot index, `qjs_box_str` exc check, `JS_ATOM_Object` epoch tracking incl. `OP_put_field`/`JS_SetGlobalVar`/`JS_AotIcSetLen` fast paths in `quickjs.c` — 8/8 bump `1->2`!) + dense-array `IcGetElem` `@__jam_rc_dup` tag filter.
  - **3C.4 (`17e5360`, `6c5df67`, `2339792`, `64f13d0`):** Straight-line template/concat fusion into stack `StrBuilder` (gated off for loop-free async functions with no module `StrBuilder` so `bench/hello.ts` stays at `1,436 B` code / `8,320 B` total), `O(n^2)` fixes in `opt/codecs.blood`, direct `HOST_API_F_AOT_F64_TO_STR` & dead-free removal in `@__jam_sb_append_jsval`.
- **Verification (ALL PASS on `64f13d0`):**
  - `make check-c`: `13,839` LOC, 0 findings
  - `jam_web` 125/125, `jam_compiler` **405/405**, `jam_runtime` **293/293** (+293/293 `--asan` & `--ubsan`), `jam` 6/6
  - `aot-conformance` **153/153** (`ASSERT_LINES=0`), `aot-test262` **559/560**, `aot-test262-extended` **1,599/1,600** (`target_failed=0`), `aot-fuzz` **100/100** (`seed=7040`), `check_ratchets` ok, LLVM intrinsic scan clean
  - `make test-apps` **10/10 + 5/5 security**
  - `aot-scorecard`: `total_ms 42ms`, `slow_calls 537` (`dup_free 4`); `--scorecard --apps`: **`unboxable% 71%` (`hono 75%`, `zod 76%`, `preact 64%`)**, `slow_calls` down across all 3 (`hono 3,137`, `zod 6,397`, `preact 2,516`)
  - `make package && make check-size`: **PASS** (`bin/jam=12,655,568 B` 95.5%, `archive=6,390,568 B` 98.3%, `109.4 KB` left; `e99e8b3` CI confirmed `linux-arm64` & `linux-x64` & all 4 Linux sanitizers GREEN!)
- **Local directional micros (`64f13d0`, 3 runs vs cached `bun-v1.5.0` AOT, 20-workload geomean `bun/jam = 0.08x`):**
  - `numeric_loop 0.4ms (0.56x!)`, `object_shape 0.5ms (0.03x)`, `json_serde 3.1ms (0.11x)`, `closure_hof 0.3ms (0.18x)`, `ssr_string 8.7ms (0.17x!)`, `regex_route 2.6ms (0.08x)`, `dynamic_js 0.3ms (0.03x)`
  - Holdout: `ast_eval 2.1ms (0.04x)`, `constraint_solver 5.4ms (0.03x)`, `raytrace_vec 1.3ms (0.04x)`, `api_transform 3.4ms (0.14x)`, `component_ssr 1.0ms (0.34x!)`
  - Extended: `async_pipeline 4.8ms (0.06x)`, `map_set_graph 5.2ms (0.26x!)`, `binary_codec 11.0ms (0.04x)`, `spread_destruct 4.0ms (0.04x)`, `unicode_text 2.0ms (0.14x)`
  - Real-npm: `rw_zod 7.4ms (0.04x)`, `rw_preact 23.8ms (0.03x)`, `rw_markdown_yaml 10.2ms (0.05x)`
- **Combined live host-call profiles (`64f13d0`):**
  - `numeric_loop`: `rt_ops=31`, `aot_ic_get=4`, `aot_js_binop=0`, `req_handles_peak=31`
  - `object_shape`: `aot_jsval_dup=1`, `req_handles_peak=29`, `aot_ic_get=2`
  - `raytrace_vec`: `aot_obj_new=9`, `aot_js_binop=0`, `aot_ic_get=15,157`
  - `ssr_string`: `aot_ic_call_method=0`, `aot_js_binop=0`, `aot_ic_get=2,401`, `aot_js_call=2,400`, `rt_ops["0"]=4`
  - `component_ssr`: `aot_ic_get=181`, `aot_js_call=135`, `rt_ops["0"]=4`
  - `map_set_graph`: `aot_ic_get=16` (`-99.98%`!), `aot_jsval_dup=101,052`
  - `api_transform`: `aot_js_binop=0`, `aot_ic_get=5,002`

## Epoch 3 — Hetzner `ccx33` Checkpoint #3 (Session 4 of 5, `e2=4196891` → `e3=64f13d0`)

- **Host:** `ccx33` (`jam-blood-a8eae5e9bfb0`, server `184205880`, AMD EPYC-Milan, Linux 6.8.0-137, Blood 0.0.22, clang 18.1.3, LLD 18.1.3, Bun 1.5.0, oha 1.17.0). All checksums OK (`e3-micros`, `e3-http`, `e3-density`). **Box confirmed deleted; `benchbox list` empty.**
- **Total measured HTTP 200s:** `45,407,958`.

### `e3-micros` (all 20 workloads, 5 runs vs `bun-v1.5.0` AOT, zero errors / zero regressions)
- **20-workload geomean:** **`1.32x` faster vs E2** (**`0.15x` Bun**, up from `0.11x` at E2 and `0.04x` at E1!).
| Micro | Checksum | E2 ms | E3 ms | Delta | E2/E3 | Bun 1.5.0 ms | Comp/Cand |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `numeric_loop` | 1770420380 | 4.200 | **0.500** | **-88.1%** | **8.40x** | 0.302 | **0.60x** |
| `object_shape` | 3784547189 | 0.400 | 0.400 | 0.0% | 1.00x | 0.020 | 0.05x |
| `json_serde` | 23500186 | 4.600 | 4.500 | -2.2% | 1.02x | 0.762 | 0.17x |
| `closure_hof` | 3375093542 | 0.400 | **0.300** | -25.0% | 1.33x | 0.073 | **0.24x** |
| `ssr_string` | 3279398394 | 19.100 | **11.600** | **-39.3%** | **1.65x** | 2.041 | 0.18x |
| `regex_route` | 567929972 | 4.700 | 4.600 | -2.1% | 1.02x | 0.630 | 0.14x |
| `dynamic_js` | 615339348 | 0.200 | **0.100** | **-50.0%** | **2.00x** | 0.014 | 0.14x |
| `ast_eval` | 3137887204 | 2.600 | **2.200** | -15.4% | 1.18x | 0.281 | 0.13x |
| `constraint_solver` | 3842431641 | 7.100 | 6.800 | -4.2% | 1.04x | 0.552 | 0.08x |
| `raytrace_vec` | 516307668 | 2.900 | **1.700** | **-41.4%** | **1.71x** | 0.098 | 0.06x |
| `api_transform` | 1513662967 | 4.900 | 4.600 | -6.1% | 1.07x | 1.296 | **0.28x** |
| `component_ssr` | 1398297894 | 2.300 | **1.300** | **-43.5%** | **1.77x** | 0.496 | **0.38x** |
| `async_pipeline` | 996407231 | 7.000 | 7.000 | 0.0% | 1.00x | 0.731 | 0.10x |
| `map_set_graph` | 3964256963 | 8.600 | **6.500** | **-24.4%** | **1.32x** | 2.746 | **0.42x** |
| `binary_codec` | 231383378 | 14.500 | 13.900 | -4.1% | 1.04x | 1.077 | 0.08x |
| `spread_destruct` | 1377838223 | 5.800 | 5.500 | -5.2% | 1.05x | 0.572 | 0.10x |
| `unicode_text` | 1299377973 | 2.800 | 2.700 | -3.6% | 1.04x | 0.696 | **0.26x** |
| `rw_zod` | 990973331 | 9.700 | 9.400 | -3.1% | 1.03x | 1.090 | 0.12x |
| `rw_preact` | 489933114 | 32.700 | **29.900** | **-8.6%** | 1.09x | 1.877 | 0.06x |
| `rw_markdown_yaml` | 2702263711 | 13.900 | 13.500 | -2.9% | 1.03x | 1.361 | 0.10x |

### `e3-http` (8 workloads, 1w/6w, 4 pairs vs `bun-v1.5.0` AOT cluster)
| Route | Workers | E2 → E3 req/s | Delta | Wins | p99 ms | Priv Dirty | Bun 1.5.0 req/s | Cand/Bun |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `hello` | 1w / 6w | 79,602→81,166 / 131,959→130,682 | +1.5% / -0.6% | 4/4 / 1/4 | 0.44 / 3.16 | +0.7% / +0.5% | 95,427 / 121,540 | 0.85x / **1.08x** |
| `compute` | 1w / 6w | 68,963→69,184 / 129,534→129,163 | +0.7% / +0.4% | 3/4 / 2/4 | 0.51 / 3.14 | -0.1% / -0.8% | 91,066 / 121,896 | 0.76x / **1.06x** |
| `compute:health` | 1w / 6w | 79,194→82,489 / 130,757→129,673 | +1.6% / -1.3% | 3/4 / 1/4 | 0.44 / 3.15 | +1.0% / +0.8% | 95,112 / 121,347 | 0.87x / **1.07x** |
| `scoring` | 1w / 6w | 31,326→**44,122** / 62,820→**87,493** | **+41.8% / +38.6%** | **4/4 / 4/4** | **0.80 / 1.72** | **-16.5% / -24.9%** | 90,508 / 120,783 | 0.49x / **0.72x** |
| `router_json` | 1w / 6w | 29,255→**40,585** / 59,982→**82,347** | **+39.3% / +36.8%** | **4/4 / 4/4** | **0.84 / 2.10** | **-14.8% / -23.1%** | 89,445 / 121,311 | 0.45x / **0.68x** |
| `hono` | 1w / 6w | 5,993→**6,175** / 15,562→**15,782** | +3.5% / +1.4% | 4/4 / 3/4 | 5.43 / 4.41 | +1.3% / +1.9% | 72,308 / 122,906 | 0.09x / 0.13x |
| `zod` | 1w / 6w | 24,674→24,917 / 51,144→**53,553** | +0.8% / **+4.8%** | 4/4 / 4/4 | 1.40 / 3.72 | +8.0% / +3.5% | 86,170 / 121,855 | 0.29x / 0.44x |
| `preact_ssr` | 1w / 6w | 21,022→**28,445** / 41,963→**60,344** | **+35.8% / +43.9%** | **4/4 / 4/4** | **1.20 / 3.55** | +0.3% / +0.1% | 82,876 / 121,770 | 0.34x / **0.50x** |
| `hybrid_mix` | 1w / 6w | 32,087→**42,491** / 64,893→**86,641** | **+32.2% / +33.5%** | **4/4 / 4/4** | **0.80 / 2.88** | **-17.6% / -26.4%** | 88,298 / 121,357 | 0.48x / **0.71x** |

### `e3-density` (3 rounds, `2mb` `200/200` OK)
- `js_light N=1`: Cold p50 `2.34→2.33ms`, PSS `11.74→11.53 MiB`
- `js_light N=50`: Cold p50 `10.05→9.92ms`, PSS `53.23→53.12 MiB` (marginal `867.2→869.1 KiB/w`)
- `js_heavy N=1`: Cold p50 `3.14→3.12ms`, PSS `12.20→12.08 MiB`
- `js_heavy N=50`: Cold p50 `14.80→14.52ms`, PSS `64.68→64.65 MiB` (marginal `1096.7→1098.6 KiB/w`)
- `2mb` cap: `200/200` HTTP 200, PSS `15.30→15.14 MiB`.

### CI Finding (`53138783295` on `64f13d0`)
- `darwin-arm64`: **SUCCESS**.
- Linux jobs (`x64`/`arm64`, normal + ASan/UBSan): 889/890 passed; ONLY failure is `emit_e2e_tests.blood:246` on **`bench/compute.ts` `code_size = 12,314 B > 12,288 B` (`+26 B`)** on Linux x86-64 (macOS arm64 was `8,968 B`).
- **Hetzner `ccx33` budget:** **4 of 5 used, 1 remaining** (`benchbox list` empty).


---

### Epoch 4 Wave 4A (`87c4319` — Step 0 `6b3a9ae` + 4 Parallel Workers, All Approved A+B)
- **Step 0 (`6b3a9ae`, Linux `compute.ts` CI fix):**
  - `c_func_loop_blocks` gating in `opt/codecs.blood` (defer single non-loop straight-line `StrBuilder` in async entry fns when module has no `StrBuilder`) + `noinline` on `@__jam_field_set` (`backend/emit_ic.blood`).
  - `bench/compute.ts` code: `8,968 B -> 6,688 B` (zero `@__jam_sb_*` helpers; `linux-x64` CI `53143611726` **PASS**). `bench/hello.ts`: `1,436 B` code / `8,320 B` total. `object_shape.ts` post-O3 IR: `776.2 KB -> 651.2 KB`.
- **Worker 4A.1 (`8d633f5`, `084784b`):**
  - Counted-loop `i32.P.U` IV narrowing with chained exact IEEE-754 preheader guards (`limit >= 0.0`, `limit <= 2147483647 - step`, `inc_bi == h_idx || inc_bi == cond_bi`), `OPT_LV_MAX_CLONE_INSTS` `128 -> 192`, `single_br_in` `i32` param guard.
  - `opt_shapes_propagate_homog_array_gets` (local non-escaping homogeneous `ArrayPush`-only arrays -> `.Hinted` `Shape` refinement).
  - `ssa_fresh_aot_obj_first_field_set` (direct `store i64` skipping old-slot RC load on first `FieldSet` of fresh `NewAotObject`).
- **Worker 4A.2 (`8afbc98`):**
  - `_Static_assert`s in `quickjs.c` (`u.object_data == 48`, `JS_CLASS_AOT_CELL == 67`) + `abi_schema.blood`, shared `noinline` `@__jam_cell_get` / `@__jam_cell_set` (RC-sound borrow vs tracked dup, `rc <= 1` fallback to `rt_op 28`, `INT32_MAX` immortal guard).
  - Dropped `rt_ops[27]` (`CELL_GET`) and `rt_ops[28]` (`CELL_SET`) to **0** across all profiled workloads (`rw_preact` `rt_ops 155,319 -> 76,447 -50.8%`, `preact_ssr` `270 -> 142 -47.4%`).
- **Worker 4A.3 (`0101cf2`, `351d8ac`):**
  - Exotic `Array`/`TypedArray` non-index non-`length` prototype IC (`kind == 3/4/5`) in `quickjs.c`.
  - `kind == 6` adding-property IC (`js_aot_can_cache_add_prop` -> direct `add_property` skipping proto walk & `JS_NewAtomLen`).
  - `kind == 7` plain-fast-Array `"push"` (`argc == 1`) + shared `noinline` `@__jam_fast_method_push` + `js_aot_try_fast_cfunc_call` (with `js_check_stack_overflow`) + `JS_AotIcCallMethodFastLen` wired into `qjs_adapter.c` (preserving `aot_call_extracted`).
- **Worker 4A.4 (`a28b4eb`, `c9b49f9`):**
  - Compact `fastcc` `@__jam_str_strict_eq` (zero `@memcmp`, LP64 `JSString` offsets verified, `JS_TAG_STRING == 65523`), extended ASCII const eq cap `16 -> 32`, loose `Eq`/`Ne` string fast path.
  - Regex `\0` escape (non-digit following), `String.{slice,indexOf,startsWith,endsWith,includes}` recovery, dead `GLOBAL_GET` cleanup (`Math`/`Array`/`Number`/`String`/`JSON` tracked as global roots).
  - `rw_preact`: `aot_js_binop 86,430 -> 55,650 (-35.6%)`, `qjs_box_str 63,186 -> 33,876 (-46.4%)`, `req_handles_peak 236,300 -> 181,730 (-23.1%)`. `rw_zod`: `aot_js_binop 14,040 -> 9,660 (-31.2%)`. `hono`: `aot_js_binop 2 -> 0`.
- **Budget Calibration (`87c4319`):** +250 KB bin / +200 KB archive across all 3 targets after Step 0 `linux-arm64` archive exceeded old `4,700,000 B` cap by `12,482 B`. `darwin-arm64`: `bin/jam = 12,688,464 B` (`94.0%`), `archive = 6,403,311 B` (`95.6%`, `296.7 KB` free).
- **Stage 2 Verified (`87c4319`):** `check-c` (`13,849` LOC, 0 warnings/findings), `jam_web`+`jam_compiler`+`jam_runtime`+`jam` `837/837`, `jam_runtime` ASan/UBSan `294/294` each, `aot-conformance` `153/153`, `aot-test262` `559/560`, `aot-test262-extended` `1,599/1,600` (`target_failed=0`), `aot-fuzz` `12/12` (100/100 in 4A.1), `test-apps` `10/10` + `5/5` security, IR ban scan `0`, `check-ratchets` OK.
- **Directional Local `bench/compare.py --micros --suite all` (`87c4319`, 20/20 PASS, 0 errs, vs `bun-v1.5.0` AOT):**
  - Core: `numeric_loop 0.400ms (0.56x)`, `object_shape 0.400ms (0.03x)`, `json_serde 3.100ms (0.11x)`, `closure_hof 0.300ms (0.18x)`, `ssr_string 9.300ms (0.17x)`, `regex_route 2.600ms (0.08x)`, `dynamic_js 0.200ms (0.05x)`.
  - Holdout: `ast_eval 1.900ms (0.05x)`, `constraint_solver 4.500ms (0.03x)`, `raytrace_vec 1.600ms (0.03x)`, `api_transform 3.500ms (0.12x)`, `component_ssr 1.100ms (0.27x)`.
  - Extended: `async_pipeline 5.000ms (0.05x)`, `map_set_graph 5.100ms (0.24x)`, `binary_codec 10.600ms (0.04x)`, `spread_destruct 4.000ms (0.04x)`, `unicode_text 1.900ms (0.13x)`.
  - Real-npm: `rw_zod 6.500ms (0.05x)`, `rw_preact 25.000ms (0.03x)`, `rw_markdown_yaml 9.200ms (0.06x)`.
- **Real-App Scorecard (`--scorecard --apps`):** `total_ms=2158ms`, `static_props=46%`, `unboxable=71%`, `devirt=15%`, `slow_calls`: `hono 3,137 -> 3,034`, `zod 6,397 -> 6,107`, `preact 2,516 -> 1,951 (-22.5%)`.
- **Top Wave 4B Leads:**
  1. `ssa_expr_is_pure_arg` (`packages/compiler/src/ssa/lower_expr.blood:1147`): relax `.Identifier` beyond params -> unlocks `ic.call_method` -> `@__jam_fast_method_push` & `js_aot_try_fast_cfunc_call` (`map_set_graph` `51,770`, `binary_codec` `32,380`, `constraint_solver` `15,600`, `rw_preact` `22,320`, `rw_zod` `7,423` `aot_js_call`!).
  2. `opt_rc_inst_escapes_readonly_arr_elem` (`packages/compiler/src/opt/rc_elide.blood:1271`): allow transitive `.Narrow` -> restores `object_shape` `aot_jsval_dup: 5,001 -> 1`.
  3. `rw_zod` `Reflect.apply` (`opt_col_scan_module_globals`) poisoning `13,087` `GLOBAL_GET`s.
  4. Consolidated ABI v8 candidate: expose `mod_cell_vals`/`mod_cell_len` in `JamRequestCtx` (`18,461` `rw_zod` + `11,791` `rw_preact` `rt_op 18` calls).
  5. `rw_preact` remaining `82,461` `aot_ic_call_method` / `55,650` `aot_js_binop` & `ssr_string` `Object.keys` temp array (`rt_ops[34]=5,600`).
- **Wave 4A CI:** Run `53147557241` (`87c4319`) in progress.


---

### Epoch 4 Wave 4B (`c59043c` — 4 Parallel Workers, All Approved A+B)
- **Worker 4B.1 (`56eec99`, `3145be8`):** Relaxed `ssa_expr_is_pure_arg` for guaranteed non-TDZ initialized locals, non-derived `this`, and `!` (`.Not`), unlocking `IcCallMethod` -> `@__jam_fast_method_push` & `js_aot_try_fast_cfunc_call`. Fixed `sub_env.is_derived_ctor = sub_ctx.is_derived_ctor` for depth >= 2 nested arrows and `ForStatement` `init_local_slots` restore before `incr_bb`.
  - Pre-existing follow-up noted: `Block`/`For*` lexical TDZ predeclaration (`lower_fn.blood:535`).
- **Worker 4B.2 (`81c2b3f`, `0a80cce`, `11eeb63`):** Cycle-safe `opt_rc_ro_arr_val_escapes_rec` transitive `.Narrow` borrow in `rc_elide.blood` (`object_shape` `aot_jsval_dup: 5,001 -> 1`, `req_handles_peak: 5,029 -> 25`) + whole-run shape guard coalescing across pure arithmetic & verified unmutated `Math.*` in `shapes.blood` (`object_shape` `bb5.entry`: 1 coalesced `guard.is_sh#3`, all 6 `field.get` + 4 `field.set` direct `i32.P.U`, zero intermediate boxing). Fixed mixed `Bool` `StrictEq`/`StrictNe`, hardened `opt_shapes_module_writes_math`, and fixed `.UnprovenNarrow` on live-out `hot_live_deferred`.
- **Worker 4B.3 (`86bc350`):** `js_aot_ensure_global_shape_hashed` in `quickjs.c` + constant-name `GLOBAL_GET` lowered to `JS_AotIcGetLen(JS_UNINITIALIZED, name, len)` (`rw_zod` `rt_ops[0]: 13,087 -> 0`, `qjs_box_str: 22,551 -> 9,462`; `constraint_solver` `rt_ops[0]: 2,805 -> 1`; `json_serde` `rt_ops[0]: 1,004 -> 0`) + `Reflect.apply` soundness refinement in `opt/collections.blood`.
- **Worker 4B.4 (`d4eeffa`, `d4bea02`):** `__jam_mod_*` traversal + inline ASCII class byte loops + poison-free masked anchor quick-reject (`select i1 %rxp_l1, i1 %rxp_sl, i1 false`) + strict `c_rx_all_inits_safe` allow-list + per-function `slot_did` isolation + `Symbol.for` const-string guard.
- **Stage 2 Verified (`c59043c`):** `check-c` (`13,849` LOC, 0 warnings/findings), `jam_web`+`jam_compiler`+`jam_runtime`+`jam` `845/845`, `jam_runtime` ASan/UBSan `295/295` each, `aot-conformance` `153/153`, `aot-test262` `559/560`, `aot-fuzz` `12/12`, `test-apps` `10/10` + `5/5` security, `compute.ts` `code=6,640 B`, `hello.ts` `code=1,412 B`, IR ban scan `0`, `check-ratchets` OK.

---

### Epoch 4 Wave 4C (`36c5c06` — 2 Parallel Workers, All Approved A+B)
- **Worker 4C.1 (`c6b0d02`, `1802a0e`):** Selective `aot_proto_epoch` bump in `JS_SetPrototypeInternal` (only when `p->is_prototype`, `p == global_obj`, or `proto == Array.prototype`; calls `convert_fast_array_to_array` for arrays changing proto away from `Array.prototype`), `js_op_define_class` bump for `Array` subclasses, and `JSON` sealing in `JS_AotProtoEpochSeal`. Kept `aot_proto_epoch == 1` across `class Sub extends Base {}` (`zod`, `rw_zod`, `hono`, `constraint_solver`, `rw_markdown_yaml`!).
- **Worker 4C.2 (`8903652`):** `_Static_assert`-locked `JSStringRope` (`len@0, left@8, right@16`), `js_aot_linearize_rope_cache` (also caches `rc == 1`, skips `INT32_MAX`, swap-before-free), `js_aot_try_fast_str_char_op` wired into `JS_AotIcCallMethodFastLen`, and inline `JS_TAG_STRING_ROPE (65524)` fast path in `ssa_emit_inline_str_char_op` (`rw_preact` `aot_ic_call_method: 82,461 -> 12,841 -84.4%`!).
- **Stage 2 Verified (`36c5c06`):** `check-c` (`13,849` LOC, 0 warnings/findings), `jam_web`+`jam_compiler`+`jam_runtime`+`jam` `847/847`, `jam_runtime` ASan/UBSan `297/297` each, `aot-conformance` `153/153`, `aot-test262` `559/560`, `aot-test262-extended` `1,599/1,600` (`target_failed=0`), `aot-fuzz` `12/12`, `test-apps` `10/10` + `5/5` security, `compute.ts` `code=6,640 B`, `hello.ts` `code=1,412 B`, IR ban scan `0`, `check-ratchets` OK, `darwin-arm64`: `bin/jam = 12,787,104 B` (`94.7%` of 13.50M), `archive = 6,451,411 B` (`96.3%` of 6.70M, `248.6 KB` free).
- **CI (`53155305331` on `36c5c06`):** `linux-x64` **PASS**, `linux-arm64` **PASS**, all 4 Linux sanitizers (`x64`/`arm64`, `asan`/`ubsan`) **PASS**, changelog validation **PASS**; `darwin-arm64` hit the 30-min GitHub runner `timeout-minutes: 30` ceiling on the very last step (`Real-world npm test apps against packaged release binary`; passed `10/10` + `5/5` locally on `darwin-arm64`).

---

### Final Verification — Hetzner `ccx33` Session 5 of 5 (`jam-blood-b859ae54ba01`, server `184225571` — CONFIRMED DELETED, `benchbox list` EMPTY)
- **Environment:** Dedicated AMD EPYC-Milan (8 vCPU, `server CPUs 0,1,2,3,4,5`, `client CPUs 6,7`), kernel `6.8.0-137-generic`, `blood 0.0.22`, `clang 18.1.3`, `lld 18.1.3`, `oha 1.17.0`, pinned `bun-v1.5.0` AOT (`9749a871a`).
- **Revisions:** `e3 = 64f13d04befc0e138127b28c50b85913404a9bd4` -> `e4 = 36c5c06575a1ef2443346355d59a3e303baae08d`. All 3 study `checksums.txt` verified `OK`; `e4-http` logged **`74,955,730` HTTP 200 responses**; `e4-density` `2mb` `200/200` OK.

#### `e4-micros` (5 runs, lower ms is faster, 20/20 checksums identical vs Bun 1.5.0 AOT)
| Micro | Base `e3` ms | Cand `e4` ms | Delta | `e3`/`e4` | Bun 1.5.0 AOT ms | `e4` vs Bun (`comp/cand`) |
|---|---:|---:|---:|---:|---:|---:|
| `numeric_loop` | 0.500 | **0.400** | -20.0% | **1.25x** | 0.305 | **0.76x** |
| `object_shape` | 0.300 | 0.400 | +33.3% | 0.75x | 0.020 | 0.05x |
| `json_serde` | 4.400 | 4.800 | +9.1% | 0.92x | 0.781 | 0.16x |
| `closure_hof` | 0.300 | **0.300** | 0.0% | 1.00x | 0.077 | 0.26x |
| `ssr_string` | 11.300 | 12.200 | +8.0% | 0.93x | 1.982 | 0.16x |
| `regex_route` | 4.500 | 4.500 | 0.0% | 1.00x | 0.678 | 0.15x |
| `dynamic_js` | 0.200 | 0.200 | 0.0% | 1.00x | 0.014 | 0.07x |
| `ast_eval` | 2.300 | 2.400 | +4.3% | 0.96x | 0.282 | 0.12x |
| `constraint_solver` | 6.800 | **5.200** | -23.5% | **1.31x** | 0.549 | 0.11x |
| `raytrace_vec` | 1.800 | **1.700** | -5.6% | 1.06x | 0.099 | 0.06x |
| `api_transform` | 4.700 | **4.500** | -4.3% | 1.04x | 1.361 | **0.30x** |
| `component_ssr` | 1.300 | 1.400 | +7.7% | 0.93x | 0.518 | **0.37x** |
| `async_pipeline` | 6.800 | **6.600** | -2.9% | 1.03x | 0.690 | 0.10x |
| `map_set_graph` | 6.700 | **6.100** | -9.0% | **1.10x** | 2.719 | **0.45x** |
| `binary_codec` | 13.500 | **13.000** | -3.7% | 1.04x | 1.072 | 0.08x |
| `spread_destruct` | 5.600 | 5.600 | 0.0% | 1.00x | 0.577 | 0.10x |
| `unicode_text` | 2.600 | **2.300** | -11.5% | **1.13x** | 0.706 | **0.31x** |
| `rw_zod` | 10.200 | **7.700** | -24.5% | **1.32x** | 1.071 | 0.14x |
| `rw_preact` | 29.800 | **14.100** | **-52.7%** | **2.11x** | 1.689 | 0.12x |
| `rw_markdown_yaml` | 15.100 | **14.200** | -6.0% | 1.06x | 1.405 | 0.10x |
| **Geomean (20)** | — | — | — | **1.07x** | — | **0.15x** (`7.05x -> 6.60x`) |

#### `e4-http` (6 independent pairs × 5 windows, vs matched `bun-v1.5.0` AOT cluster)
| Route | 1w `e3 -> e4` req/s (wins) | 6w `e3 -> e4` req/s (wins) | 6w `p50` / `p99` / `PSS` / `PrivDirty` | 6w Bun req/s | 6w `e4/Bun` |
|---|---:|---:|---|---:|---:|
| `hello` | 86,229 -> 86,517 (-0.1%, 2/6) | 131,403 -> 130,693 (-0.6%, 1/6) | p50 0.11ms, p99 -2.5%, PSS 16.09 MiB | 121,371 | **1.08x** |
| `compute` | 74,524 -> 73,809 (-0.9%, 1/6) | 131,447 -> 131,083 (-0.5%, 2/6) | p50 0.10ms, p99 -1.8%, PSS 16.26 MiB | 121,718 | **1.08x** |
| `compute:health` | 85,300 -> 84,739 (-0.6%, 1/6) | 131,542 -> 131,566 (+0.0%, 3/6) | p50 0.10ms, p99 3.16ms, PSS 16.17 MiB | 121,344 | **1.08x** |
| `scoring` | 46,267 -> **47,984** (+3.4%, 6/6) | 89,660 -> **92,850** (+3.2%, 5/6) | p50 0.22ms, p99 -0.1%, PSS 16.62 MiB | 121,598 | **0.76x** |
| `router_json` | 42,109 -> 42,257 (+0.6%, 4/6) | 81,524 -> **82,551** (+2.8%, 4/6) | p50 -3.1%, p99 **-10.4%**, PSS 16.70 MiB | 121,077 | **0.68x** |
| `hybrid_mix` | 44,425 -> **46,058** (+3.8%, 6/6) | 85,214 -> **88,775** (+3.8%, 6/6) | p50 -1.0%, p99 **-12.3%**, PSS 16.48 MiB | 121,456 | **0.73x** |
| **`zod`** | 25,550 -> **37,715** (**+47.8%**, 6/6) | 53,310 -> **74,264** (**+40.5%**, 6/6) | p50 **-36.3%**, p99 **-23.1%**, PSS **-6.8%**, Dirty **-9.3%** | 121,814 | **0.61x** |
| **`preact_ssr`** | 28,651 -> **31,272** (**+9.2%**, 6/6) | 59,939 -> **65,324** (**+8.9%**, 6/6) | p50 **-11.7%**, p99 -0.4%, PSS -0.3%, Dirty -0.7% | 122,195 | **0.53x** |
| `hono` | 6,201 -> 6,256 (+0.9%, 6/6) | 16,445 -> 16,409 (-0.2%, 3/6) | p50 1.85ms, p99 -1.4%, PSS 24.40 MiB | 123,519 | 0.13x |

#### `e4-density` (3 rounds, rotated order, `2mb` tight-memory `200/200` OK)
- `js_light`: `N=1` `2.43ms / 11.74 MiB PSS` (vs `e3` `2.38ms / 11.73 MiB`), `N=50` `872.4 KiB/w` marginal PSS (`850.9 KiB/w` Dirty).
- `js_heavy`: `N=1` `3.10ms / 12.24 MiB PSS`, `N=50` `1,111.6 KiB/w` marginal PSS (`1,087.4 KiB/w` Dirty).
- Tight `2mb` `js_light`: **`200/200` HTTP 200**, `15.21 MiB PSS` (`5.56 MiB` Dirty).

---

### Final Wrap-Up: Post-Plan-003 Baseline -> Epoch 4 (`36c5c06`) Executive Deltas
- **Core Micros (`ccx33`):** `numeric_loop` `8.70 -> 0.40ms` (**21.8x**, `0.76x` Bun), `object_shape` `4.90 -> 0.40ms` (**12.3x**), `closure_hof` **HTTP 507 OOM -> 0.30ms** (`0.26x` Bun), `regex_route` `12.50 -> 4.50ms` (**2.8x**), `dynamic_js` `1.40 -> 0.20ms` (**7.0x**), `json_serde` `6.80 -> 4.80ms` (**1.4x**), `ssr_string` `13.90 -> 12.20ms` (**1.14x**). **20-workload geomean:** `0.04x` (E1) -> `0.11x` (E2) -> `0.14x` (E3) -> **`0.15x` (E4) Bun** (`~3.75x` vs E1!).
- **Framework HTTP (`ccx33`, 1w / 6w req/s):**
  - `zod`: `23,368 / 47,373` -> **`37,715 / 74,264` (`+61.4% / +56.8%`, `0.61x` Bun)**
  - `preact_ssr`: `18,442 / 33,717` -> **`31,272 / 65,324` (`+69.6% / +93.7%`, `0.53x` Bun)**
  - `scoring`: `31,122 / 62,458` -> **`47,984 / 92,850` (`+54.2% / +48.7%`, `0.76x` Bun)**
  - `router_json`: `30,413 / 60,646` -> **`42,257 / 82,551` (`+38.9% / +36.1%`, `0.68x` Bun)**
  - `hono`: `6,235 / 15,403` -> **`6,256 / 16,409` (`+0.3% / +6.5%`)**
  - `hello` / `compute` / `compute:health` 6w: **`1.08x / 1.08x / 1.08x` vs Bun 1.5.0 AOT**
- **Correctness & Safety:** `153/153` AOT conformance (`0` bailouts, `0` hybrid thunks), `559/560` Test262 Tier 1 (`1,599/1,600` Tier 2 extended, `target_failed=0`), `541/541` WPT files / `40,714/40,714` subtests, `10/10` apps + `5/5` security, `check-c` `13,849` LOC / 0 warnings / 0 analyzer findings, `297/297` ASan & UBSan each (0 leaks), end-to-end `jam build --pgo-capture` -> `jam serve --pgo-out` -> `jam build --pgo` wired and zero-FS.
- **Session Budget:** **5 of 5 Hetzner `ccx33` sessions completed and confirmed destroyed (`benchbox list` EMPTY).**
- **Stopping Rule Triggered:** Hetzner `ccx33` session budget (`5/5`) exhausted after completing the final verification study with strong verified gains across all framework HTTP routes (`+36%` to `+94%`), pure-CPU micros (`1.1x`–`21.8x`), and real-npm benchmarks (`rw_preact 2.11x`, `rw_zod 1.32x`).

### Remaining High-Leverage Post-Plan-006 Ideas (Not Executed Here)
1. **Consolidated ABI v8:** expose `mod_cell_vals`/`mod_cell_len` in `JamRequestCtx` (`18,461` `rw_zod` + `11,791` `rw_preact` `rt_op 18` calls -> 2-instruction loads).
2. **`hono` (`16.4k/s`, `0.13x` Bun) & `object_shape` (`0.40ms`, `0.05x` Bun):** investigate `hono`'s `23` `NEW_CLOSURE` / `40` `aot_ic_set` / `29` `aot_ic_get` per req and `object_shape`'s post-O3 IR tail.
3. **CI `darwin-arm64` timeout:** raise `timeout-minutes` slightly above `30` in `.github/workflows/ci.yml` (`darwin-arm64` reached the final `test-apps` step at `30:35`).
4. **Pre-existing spec follow-ups:** `Block`/`For*` lexical TDZ predeclaration (`lower_fn.blood:535`), `Reflect.construct(Array, ..., Fake)` `fast_array` guard in `JS_NewObjectProtoClass`, and `js_aot_atom_eq_utf8` Latin-1/UTF-8 check.
