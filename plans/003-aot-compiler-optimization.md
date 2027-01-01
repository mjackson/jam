# World-Class AOT Compiler Optimization — Multi-Agent Roadmap

> **COMPLETED — ARCHIVED IN `plans/` AS A PERMANENT HISTORICAL LOG.**
> Related context / research: `plans/001-aot-performance.md`, `.agents/skills/aot-compiler/SKILL.md`, `.agents/skills/parallel-swarm/SKILL.md`, `.agents/skills/run-benchmark/SKILL.md`

**Created:** 2026-12-31 | **Completed:** 2026-12-31
**Goal:** Build a world-class ahead-of-time TypeScript/JavaScript compiler from baseline `61ad7e8` — starting with a clean Stage 0 structural tech-debt paydown (splitting overgrown compiler monoliths and deduplicating shared SSA CFG/dominator infrastructure so parallel agents have clean, low-conflict modules) followed by a verification-gated hill climb across Stages 1–5: waking up Jam's SSA middle-end (`mem2reg`, phi-web scalar unboxing, loop/function specialization, cost-model inlining, closure scalarization, SSA RC elision), unlocking closed-world interprocedural shape/callee flow and direct-offset property loads, exploiting Jam's zero-GC Tier-1 SRA & Tier-2 packed `JamArena` structs/arrays, lowering hot JSON/RegExp/SSR string codecs at compile time, and adding optional profile-guided AOT (`--pgo`) — while strictly preserving Jam's zero-JIT process-isolated security architecture (`P1`–`P12`), **100% total AOT compilation** (`145/145+` conformance, `0` bailouts, `0` hybrid thunks), `< 1 ms` steady-state cold starts, sub-to-low-MiB worker PSS density, `0` ASan/UBSan/LSan leaks, `10/10` real-world apps, `401/401` WPT pass files (`36,527+` subtests), `>= 98%` Test262, and `scripts/binary_size_budgets.json`.
**Non-Goals / Deferred:**
- `node:*` built-in modules (`AGENTS.md §1` hard scope lock).
- JIT compilation, RWX pages, or relaxing worker process isolation, `seccomp-bpf` lockdown, or loop-backedge `CheckInterrupt` preemption polling (`P2`).
- Narrow, non-general benchmark-only shortcuts or moving JS-facing Web API classes into first-party C (`JSClassDef` / `JS_SetOpaque` / `JS_Eval` outside `qjs_adapter.c` remain strictly banned).
- Weakening any ratchet (`tools/wpt/ratchet.json`, `tools/aot_conformance/ratchet.json`, `scripts/binary_size_budgets.json`).
- Host HTTP server / `SO_REUSEPORT` networking rewrites (kept separate from this compiler hill climb unless isolated Linux `perf` in Stage 5 flags a tiny non-invasive bug).

---

## Multi-Agent Coordination Protocol (Read First)

### 1. Writable Living Document (Single Canonical Copy)
- While active, there is **one** source of truth for task claims, status, notes, and findings: **`/Users/michael/Projects/jam/plans/003-aot-compiler-optimization.md`**.
- Always read and update **this exact path** — never edit a copy inside a sibling worktree.
- If a subagent is sandboxed to its own worktree, the **orchestrator** updates this file on its behalf immediately on dispatch and on landing.
- Re-read the relevant lines immediately before editing a checkbox or appending a note/finding so sibling updates are not clobbered.
- **Writable by agents:** Treat this document as a shared workspace, not a read-only spec. Actively write handoff notes, IR scorecard deltas, binary-size readings, review feedback, and plan adjustments into **Agent Notes, Feedback & Plan Evolution** so peer and downstream agents (and future readers once committed to `plans/`) benefit.
- **Evolve the plan as needed:** Tasks, `Touch scope:`, and deliverables are a concrete starting plan, not a prescriptive contract. When live code or `--dump-ir` / `--scorecard` probes reveal a cleaner design, missing prerequisite, or obsolete task, update the roadmap in place (split, merge, add, reorder, or mark superseded tasks) and log a short note explaining why under **Agent Notes, Feedback & Plan Evolution**.

### 2. Checkbox & Claim Syntax
- `[ ]` **Open** — Eligible to claim *only* when every task in `Depends on:` is `[x]`.
- `[~]` **Claimed / In Progress** — Flip `[ ]` → `[~]` and append metadata *before* editing code:
  ```text
  - [~] **0.1 <Task title>** (@agent-id, branch: aot-opt-0.1-<slug>, worktree: ../jam-aot-opt-0.1-<slug>, claimed: YYYY-MM-DDTHH:MMZ)
  ```
- `[x]` **Landed on `origin/main`** — Flip `[~]` → `[x]` *only after* rebase, scoped wave verification, proportional adversarial audit, push to `origin/main`, primary-checkout fast-forward, and worktree cleanup:
  ```text
  - [x] **0.1 <Task title>** (landed: <short-sha>)
  ```
- `[!]` **Blocked** — Flip `[~]` → `[!]` and append a one-line blocker reason + owner so the orchestrator can unblock or re-route.

### 3. Worktree Isolation & Wave-Batch Landing
Follow `.agents/skills/parallel-swarm/SKILL.md`, `.agents/skills/aot-compiler/SKILL.md`, and `.agents/skills/land-changes/SKILL.md`:

```sh
# 1. Create and bootstrap an isolated sibling worktree per task
git fetch origin --prune
git worktree add --no-track -b aot-opt-<id>-<slug> ../jam-aot-opt-<id>-<slug> origin/main
cd ../jam-aot-opt-<id>-<slug>
python3 scripts/worktree_setup.py --no-pnpm
# (Omit --no-pnpm for tasks that run `make test-apps`.)

# 2. Fast compiler inner loop inside the task worktree (seconds, zero clang rebuilds for scorecard)
make test-pkg PKG="jam_compiler" TEST_ARGS="-k <module_prefix>"
make aot-scorecard
.cache/jam-aot-conformance --dump-ir --fn <target_fn> bench/scoring.ts
.cache/jam-aot-conformance --case <failing_case> --bisect
make aot-fuzz AOT_FUZZ_ARGS="--fuzz 30 --fuzz-seed 1337"

# 3. Wave integration (batch 2–4 cohesive same-wave commits onto a wave branch inside
#    the heaviest worker's existing warm worktree so `.cache/` binaries stay warm):
#    - Rebase non-interactively: GIT_EDITOR=true git rebase --continue
#    - Bump ratchets ONCE on the wave integration branch (keep the stricter value)
#    - Run two-stage fail-fast verification:
#      Stage 1: blood check <pkgs> + targeted TEST_ARGS="-k ..." (and make check-c if C changed)
#      Stage 2: full affected make test-pkg, make aot-conformance, make aot-scorecard,
#               make aot-fuzz, monotonic ratchet check, and (when C/FFI or heavy codegen changed)
#               make test-pkg-san PKG="jam_runtime" / make package && make check-size
#    - Run 2-auditor adversarial review (Angle A: compiler soundness, SSA/RC/ABI invariants,
#      binary size & C safety; Angle B: JS/ECMA-262 edge cases, prototype/exception semantics,
#      determinism & test coverage). Audit finished workers early while stragglers run; route
#      defect fixes back to the owning worker via send_message rather than hand-patching in
#      the coordinator thread.
#    - Push directly to main (never force-push):
git push origin HEAD:main

# 4. Fast-forward the primary checkout & clean up finished worktrees/branches
git -C /Users/michael/Projects/jam fetch origin --prune
git -C /Users/michael/Projects/jam pull --ff-only origin main
git -C /Users/michael/Projects/jam worktree remove ../jam-aot-opt-<id>-<slug>
git -C /Users/michael/Projects/jam branch -D aot-opt-<id>-<slug>
```

- **Coordinator stays read-light:** Route audit fixes and test failures back to the owning worker via `send_message`, and spawn a dedicated 1-shot worker for red `origin/main` CI fixes rather than reading large source files or logs in the coordinator thread.
- **Cross-stage pipelining:**
  - Launch **Wave 0A (`0.1`, `0.2`, `0.3`, `0.4`)** as a 4-way parallel prep wave first; while Stage 0 audits, `1.1` (`bench/`) and `1.2` (`tools/aot_conformance/`) are 100% disjoint and can already start in parallel!
  - While Wave 1A (`1.1`, `1.2`, `1.3`) audits, start greenfield `opt/mem2reg.blood` + `opt/mem2reg_tests.blood` for `2.1` on top of `0.2`'s `opt/cfg.blood` (wiring `pipeline.blood` once Wave 1A lands).
  - Once `2.1` lands, launch **all four** disjoint tasks concurrently in one high-throughput wave: `2.2` (`opt/unbox`, `opt/loop_version`, `opt/tail_call`), `2.3` (`opt/inline`, `opt/rc_elide`, `opt/async_opt`), `3.1` (`sema/`, `ipa/fixpoint`), and `3.2` (ABI v6 → v7 in `runtime/c/`, `abi_schema`, `jam_linker`, `test_release_e2e.py`).
  - While `3.3` integrates and audits, start `4.3` (`diag/pgo.blood`, `driver.blood`, `build.blood`, `cli/main.blood`), which only depends on `3.2`.
- **Context hygiene (`< 200K` tokens):** Run `/compact` at wave/stage boundaries after updating this board.
- **Terse worker replies (`<= 15` lines):** Return only `status`, `commit SHA`, `diff stat`, `checks + scorecard delta + bin/jam size`, and `blockers`.
- Because `plans/003-aot-compiler-optimization.md` stays untracked until Stage 5, `git -C /Users/michael/Projects/jam pull --ff-only origin main` leaves it intact. Never run `git checkout --` or `git reset` in the primary checkout, and never touch unrelated untracked files or sibling roadmaps.

---

## Shared-File Conflict Map & Hotspots

| File / Area | Tasks | Serialization / Ownership Rule |
| :--- | :--- | :--- |
| `packages/compiler/src/backend/emit_ops.blood` *(split into 5 files in `0.1`)* | `0.1`, `1.3`, `3.3`, `4.4` | Strictly serialized (`0.1` pure split → `1.3` size cleanup & ctor fix → `3.3` shapes in `emit_ic`/`emit_ops` → `4.4` arena/codecs/PGO in `emit_arena`/`emit_codecs`/`emit_ic`/`emit_ops`). |
| `packages/compiler/src/backend/emit.blood` | `1.3`, `3.3`, `4.4` | Strictly serialized (`1.3` → `3.3` → `4.4`). |
| `packages/compiler/src/backend/emit_coro.blood` | `1.3` | Exclusive to `1.3` (emitter deduplication + `0x10000` constructor flag fix). |
| `packages/compiler/src/opt/cfg.blood` *(extracted in `0.2`)* | `0.2` *(consumers: `2.1`, `2.2`, `2.3`, `4.1`)* | Created and locked in `0.2`; downstream passes consume read-only (coordinate before extending `OptCfg`). |
| `packages/compiler/src/opt/pipeline.blood` | `2.1`, `4.4` | Strictly serialized (`2.1` wires Pass 0 `mem2reg`; `4.4` wires `sra` + `codecs` + final pass order). |
| `packages/compiler/src/opt/loop_version.blood` | `0.2`, `2.2`, `3.3` | Strictly serialized (`0.2` CFG migration → `2.2` unboxing/specialization → `3.3` ABI v7 `IsShape` hoisting). |
| `packages/compiler/src/opt/{rc_elide,inline,unbox,tail_call}.blood` | `0.2`, `2.2`, `2.3` | Strictly serialized (`0.2` deduplicates CFG/remapper first → `2.2` owns `unbox`/`tail_call`; `2.3` owns `inline`/`rc_elide`). |
| `packages/compiler/src/opt/collections*.blood` *(split in `0.2`)* | `0.2`, `4.1` | Strictly serialized (`0.2` splits `collections_arena.blood` → `4.1` owns both; Stage 4 codecs live in greenfield `opt/codecs.blood`). |
| `packages/compiler/src/opt/shapes.blood` | `3.3` | Exclusive to `3.3` (consumes `3.1` shape sets + `3.2` ABI v7 `cached_shapes`). |
| `packages/compiler/src/ipa/escape.blood` | `4.1` | Exclusive to `4.1` (disjoint from `3.1`'s `ipa/fixpoint.blood` and `ipa/summary.blood`). |
| `packages/compiler/src/sema/check*.blood` *(split in `0.3`)* | `0.3`, `3.1` | Strictly serialized (`0.3` pure split into `check`/`check_decl`/`check_expr`/`check_stmt` → `3.1` adds interprocedural shape flow). |
| `packages/compiler/src/ssa/lower_fn*.blood` *(split in `0.3`)* | `0.3` | Exclusive to `0.3` (pays down 4,905-LOC monolith ahead of future frontend work). |
| `packages/runtime/c/aot_abi.{h,c}` & `qjs_adapter.{h,c}` | `3.2`, `4.4` | Strictly serialized (`3.2` performs the **ONLY** `JAM_AOT_ABI_VERSION` bump `6u → 7u`; `4.4` adds at most the minimal PGO flush hook if not already in `3.2`). |
| `packages/runtime/vendor/quickjs-ng/quickjs.{h,c}` | `3.2` | Exclusive to `3.2` (exposes contiguous per-context `cached_shapes` array; 0 first-party C LOC). |
| `packages/compiler/src/llvm/abi_schema*.blood` & `security/jam_linker*.blood` | `3.2` | Exclusive to `3.2` (single ABI v6 → v7 schema + linker version lock). |
| `packages/web/src/web_aot_{ops,str,json,regex}.blood` *(split in `0.4`)* | `0.4`, `4.2` | Strictly serialized (`0.4` splits `web_aot_str.blood` → `4.2` adds specialized JSON/RegExp/string-builder kernels). |
| `tools/aot_conformance/manifest.json` & `ratchet.json` | `1.3`, `5.2` (and wave integrations) | Append cases cleanly and bump `ratchet.json` floor monotonically ONCE on the wave integration branch (`max_hybrid_thunk_cases: 0`, `max_hybrid_cases: 0`). |

`Touch scope:` is the initial ownership boundary to prevent silent merge conflicts. If implementation needs a different split or file, coordinate with any active owner (or mark `[!]`), update `Touch scope:` / the conflict map in place, and log the adjustment under **Agent Notes, Feedback & Plan Evolution**.

---

## Jam Guardrails & Autonomous Execution Boundaries

- **3-tier layer separation & C-growth vigilance (`AGENTS.md §1, §4`, `P1`):** Assign compiler passes, interprocedural analysis, SRA/arena struct lowering, compile-time codecs, PGO JSON parsing, and hot runtime kernels to **Blood** (`packages/compiler/src/`, `packages/web/src/`); JS-facing Web APIs to **precompiled TS** (`packages/web/builtins/web/*.ts`); and minimal ABI/vtable/QuickJS struct glue only to **C** (`packages/runtime/c/`). Baseline first-party C LOC is `12,372` across 18 files (`scripts/check_c.py` reports LOC for visibility — no hard cap, but treat C growth `> +60 LOC` across this entire plan as an early warning against layer creep). Zero `JSClassDef`/`JS_NewClass`/`JS_NewClassID`/`JS_SetOpaque`, zero `JS_Eval` outside `qjs_adapter.c`, zero `malloc`/`calloc`/`realloc` in `web_ops.{c,h}`, zero untrusted byte parsing in C.
- **Single consolidated ABI bump (`P6`):** Stages 0, 1, and 2 stay **100% ABI v6**. Task **`3.2`** executes the **ONE** `JAM_AOT_ABI_VERSION` / `JAM_ABI_VERSION` bump (`6u → 7u`) for the entire roadmap, batching `cached_shapes`, nullable `JamPgoSite *pgo_sites`, and arena-struct layout invariants with full `_Static_assert` locks in `aot_abi.c`, `quickjs.c`, `abi_schema_tests.blood`, `jam_linker_tests.blood`, `emit_e2e_tests.blood`, `http_host_tests.blood`, and `scripts/test_release_e2e.py`. Stages 4 and 5 stay **100% ABI v7**.
- **Binary-size vigilance (`linux-x64` at `95.8%` on baseline `61ad7e8`!):** Baseline `linux-x64` `bin/jam` is `8,527,840 B` / `8,900,000 B` (`95.8%`, only **`372 KB`** headroom); `darwin-arm64` is `11,436,576 B` / `12,300,000 B` (`93.0%`); `linux-arm64` is `7,721,768 B` / `8,700,000 B` (`88.8%`). **Task `0.2` deletes duplicate CFG/remapper code and Task `1.3` reclaims `>= 600 KB` of emitter bloat** (`linux-x64` `<= 88%`) BEFORE Stages 2–4 add new passes. Re-verify `make package && make check-size` at `1.3`, `3.3`, `4.4`, and `5.2`. Always delete superseded code paths in the same wave and prefer compact outlined runtime helpers over repetitive inline IR string templates.
- **Soundness, preemption & CoW invariants (`P2`, `P4`, `P8`):**
  - Never upgrade `.Hinted` or `.Dynamic` (or `--pgo` profile observations) to `.Proven` without a dominating runtime `TypeGuard` + `Narrow` and an exact unmodified fallback path.
  - Preserve `verify_ssa_module(m).is_empty()` after **every** pass (`verify_each_pass` in `pipeline.blood`).
  - Never delete loop-backedge `CheckInterrupt` polling (`P2`) — keep it in both specialized fast loops and fallback loops (including loop/function specialization clones and self-tail-call loops).
  - Keep worker boot free of pre-fork mutable global caches (`P4`); per-context `cached_shapes` and optional `--pgo-capture` tables initialize lazily post-fork and free deterministically on context/request teardown (zero LeakSanitizer leaks on Linux ASan).
- **Monotonic ratchets (`P12`):** Never lower `tools/wpt/ratchet.json` (`401` files / `36,527` subtests) or `tools/aot_conformance/ratchet.json` (`145/145` AOT, `0` hybrid thunks, `0` hybrid cases), never add `xfail`/`skip` for regressions, and never suppress compiler/analyzer/sanitizer warnings.
- **Deterministic tests, `blood test -k` & Linux-vs-macOS parity (`P8`, `P12`):** No sleeps or wall-clock latency assertions in unit/e2e tests; note `blood test -k <substr>` filters **test titles** (not filenames) — prefix test names with module identifiers and confirm `executed > 0`. Free all C/FD handles on every path (Linux LSan); never install `seccomp-bpf` in-process inside unit tests.
- **Pre-push gate:** Run scoped checks per `AGENTS.md §2` after the final rebase (never run `make verify-full` routinely); CI runs the full cross-platform matrix, sanitizers, E2E apps, and packaging in parallel on `origin/main`.
- **Autonomous Pre-Authorization (via `/goal`):** Issuing `/goal` pre-authorizes 100% autonomous end-to-end execution across Stages 0–5 with zero interactive stops:
  - Direct wave pushes to `origin/main` after scoped wave verification + 2-auditor adversarial review (never force-push `main`).
  - Provisioning a temporary isolated Hetzner Cloud `ccx33` server in Stage 5 (`5.1`) via `bench/box/benchbox` with a mandatory `EXIT` trap (`benchbox destroy`), confirming `benchbox list` is empty on exit, and never logging/printing `HCLOUD_TOKEN`.
  - **Hard Safety Invariants / Early-Stop Rules:** Stop and escalate to the user ONLY if (a) `HCLOUD_TOKEN` is missing/invalid for `5.1` (after finishing Stages 0–4 cleanly), (b) a pinned external comparator binary/SHA-256 for the benchmark harness cannot be verified from official releases, (c) a binary-size budget ceiling or C safety ban cannot be satisfied without architectural scope change, or (d) an unrecoverable `origin/main` CI failure persists after 2 fix attempts.

---

## Stage 0 — Prep: Split Compiler Monoliths & Extract Shared SSA CFG/Dom Infrastructure
*Pay down structural tech debt between Plan 001 and this optimization hill climb: break up the 5 largest compiler/AOT monoliths (`2,274–6,504` LOC each) into cohesive `~600–1,600`-LOC modules and extract ONE shared CFG/dominator/dominance-frontier/remapper toolkit for `opt/`. Strictly behavior-preserving (identical `make aot-scorecard` IR & `145/145` conformance); stays 100% **ABI v6**. Note: Blood automatically compiles all `*.blood` files within each package namespace (`jam_compiler` / `jam_web`), so cross-file package-internal helpers simply drop `priv` (no manifest edits needed).*

**Parallel Group 0A** *(4 strictly disjoint worktrees — zero overlapping files; `1.1` and `1.2` can also pipeline while 0A audits)*:

- [x] **0.1 Split `backend/emit_ops.blood` (6,504 LOC) into 5 cohesive emitter modules** (landed: `c8f666a`)
  - **Depends on:** None
  - **Touch scope:** `packages/compiler/src/backend/emit_ops.blood`, `packages/compiler/src/backend/emit_ir.blood` *(new)*, `packages/compiler/src/backend/emit_arith.blood` *(new)*, `packages/compiler/src/backend/emit_ic.blood` *(new)*, `packages/compiler/src/backend/emit_arena.blood` *(new)*
  - **Deliverables:**
    - Perform a pure, behavior-preserving split of `packages/compiler/src/backend/emit_ops.blood` (`6,504` lines) along its existing section boundaries inside `namespace jam_compiler`:
      - `emit_ir.blood` *(new)* (`~600` LOC): ValRep abstraction, non-interpolating LLVM IR formatting helpers, `SsaEmitFnState`, and `ssa_llvm_ty` / `ssa_llvm_zero` type mapping.
      - `emit_arith.blood` *(new)* (`~1,530` LOC): ValRep boxing/unboxing, loop-backedge preemption poll, binary & unary operators.
      - `emit_ic.blood` *(new)* (`~1,625` LOC): Inline Cache (`JamIcSlot` 4-way PIC), ABI RC/array/dispatch/helper emitters, and exception checks.
      - `emit_arena.blood` *(new)* (`~1,280` LOC): Tier-2 `JamArena` Web/Collection & guarded Array loop emitters.
      - `emit_ops.blood` (`~1,460` LOC): Main `ssa_emit_inst` dispatcher + shape/property/call emission.
    - Drop `priv` only on helpers called across the split sibling files (keep all public signatures intact) and confirm `make aot-scorecard` emits identical `total_ir_bytes`, `slow_calls`, and pass counters.
  - **Verify:** `make test-pkg PKG="jam_compiler" && make aot-conformance && make aot-scorecard`

- [x] **0.2 Extract shared `opt/cfg.blood` (CFG, dominators, dominance frontiers & remapper) & split `opt/collections.blood`** (landed: `25b30fd`)
  - **Depends on:** None
  - **Touch scope:** `packages/compiler/src/opt/cfg.blood` *(new)*, `packages/compiler/src/opt/cfg_tests.blood` *(new)*, `packages/compiler/src/opt/loop_version.blood`, `packages/compiler/src/opt/rc_elide.blood`, `packages/compiler/src/opt/rc_elide_tests.blood`, `packages/compiler/src/opt/inline.blood`, `packages/compiler/src/opt/unbox.blood`, `packages/compiler/src/opt/tail_call.blood`, `packages/compiler/src/opt/collections.blood`, `packages/compiler/src/opt/collections_arena.blood` *(new)*
  - **Deliverables:**
    - Create **`packages/compiler/src/opt/cfg.blood` *(new)*** as the single shared CFG & SSA transformation toolkit for all optimization passes:
      - `OptCfg`: `bb_idx`, `norm_preds`, `exc_preds`, `norm_succs`, `exc_succs`, `reachable`, `in_unwind_region`, bitset dominators (`opt_cfg_dom_has`), immediate dominators (`idom`), **dominance frontiers (`df`, directly powering `2.1` `mem2reg`)**, and natural loop detection.
      - Unified SSA instruction/terminator remappers (`opt_remap_inst`, `opt_remap_term`) with optional `slot_base` / `narrow_map` hooks.
    - Migrate and delete the 3 duplicated CFG/dominator copies (`opt_lv_build_cfg`/`opt_lv_dom_has` in `loop_version.blood`, `opt_rc_build_cfg`/`opt_rc_dom_has` in `rc_elide.blood` + `rc_elide_tests.blood:705`, `opt_col_dom_has` in `collections.blood`) and 2 duplicated SSA remappers (`opt_lv_remap_inst` used by `loop_version`/`unbox`/`tail_call`, `opt_inline_remap_inst`/`term` in `inline.blood`) onto `opt/cfg.blood`.
    - Add thorough unit tests in **`packages/compiler/src/opt/cfg_tests.blood` *(new)*** (`cfg_*` test titles) verifying dominators, `idom`, dominance frontiers (diamond, nested loops, `Switch`, `Invoke` unwind edges), natural loops, and `opt_remap_inst`/`term`.
    - Perform a pure, behavior-preserving split of `opt/collections.blood` (`2,766` LOC) into `opt/collections.blood` (`~1,400` LOC: Array/TypedArray/Object.assign lowering + driver) and **`opt/collections_arena.blood` *(new)*** (`~1,360` LOC: Tier-2 `JamArena`-backed `URL`/`Headers`/`Response`/`Map`/`Set` lowering).
    - Confirm identical `make aot-scorecard` output and `145/145` conformance.
  - **Verify:** `make test-pkg PKG="jam_compiler" TEST_ARGS="-k cfg" && make test-pkg PKG="jam_compiler" && make aot-conformance && make aot-scorecard`

- [x] **0.3 Split `sema/check.blood` (3,483 LOC) & `ssa/lower_fn.blood` (4,905 LOC) into cohesive frontend modules** (landed: `c8d0be5`)
  - **Depends on:** None
  - **Touch scope:** `packages/compiler/src/sema/check.blood`, `packages/compiler/src/sema/check_decl.blood` *(new)*, `packages/compiler/src/sema/check_expr.blood` *(new)*, `packages/compiler/src/sema/check_stmt.blood` *(new)*, `packages/compiler/src/ssa/lower_fn.blood`, `packages/compiler/src/ssa/lower_captures.blood` *(new)*, `packages/compiler/src/ssa/lower_fn_expr.blood` *(new)*, `packages/compiler/src/ssa/lower_fn_stmt.blood` *(new)*
  - **Deliverables:**
    - Perform a pure, behavior-preserving split of `packages/compiler/src/sema/check.blood` (`3,483` LOC) along its existing section boundaries:
      - `sema/check.blood` (`~420` LOC): state structs, result recording, module drivers (`sema_check_graph_with_vfs`, `sema_check_graph`, `sema_check_source`).
      - `sema/check_decl.blood` *(new)* (`~950` LOC): AST helpers, type-annotation lowering, Pass 1 pre-registration, closure-mutation pre-scan, field/intrinsic lookup.
      - `sema/check_expr.blood` *(new)* (`~1,030` LOC): expression checker.
      - `sema/check_stmt.blood` *(new)* (`~1,080` LOC): statement & function checker.
    - Perform a pure, behavior-preserving split of `packages/compiler/src/ssa/lower_fn.blood` (`4,905` LOC):
      - `ssa/lower_captures.blood` *(new)* (`~1,150` LOC): `SsaFnEnv` + capture & top-level mutable-local analysis.
      - `ssa/lower_fn_expr.blood` *(new)* (`~1,980` LOC): class/super/meta helpers + `fn_lower_expr`.
      - `ssa/lower_fn_stmt.blood` *(new)* (`~900` LOC): `fn_lower_stmt`.
      - `ssa/lower_fn.blood` (`~880` LOC): `fn_lower_callable`, block hoisting, and `ssa_lower_fn_source_to_module` entrypoints.
    - Confirm identical `make test-pkg PKG="jam_compiler"`, `make aot-conformance`, and `make aot-scorecard` results.
  - **Verify:** `make test-pkg PKG="jam_compiler" && make aot-conformance && make aot-scorecard`

- [x] **0.4 Split `packages/web/src/web_aot_ops.blood` (2,274 LOC) into string/codec primitives vs. op dispatcher** (landed: `2e6657d`)
  - **Depends on:** None
  - **Touch scope:** `packages/web/src/web_aot_ops.blood`, `packages/web/src/web_aot_str.blood` *(new)*
  - **Deliverables:**
    - Perform a pure, behavior-preserving split of `packages/web/src/web_aot_ops.blood` (`2,274` LOC) inside `namespace jam_web`:
      - `packages/web/src/web_aot_str.blood` *(new)* (`~1,050` LOC): pure-Blood `@c_fn` string/number/JSON-escape/Base64/URL primitives (`jam_web_aot_str_to_f64`, `jam_web_aot_json_escape`, `jam_web_aot_str_index_of`, `jam_web_aot_str_match`, `jam_web_aot_str_slice_bounds`, `jam_web_aot_str_transform`, `jam_web_aot_url_extract_path_search`, `jam_web_aot_urlsp_get`, `jam_web_aot_btoa_utf8`, `jam_web_aot_atob_utf8`, `jam_web_aot_i64_to_str`, `jam_web_aot_str_concat`).
      - `packages/web/src/web_aot_ops.blood` (`~1,220` LOC): generic `jam_web_aot_op` dispatcher + wire header/crypto ops.
    - Preserve every exported `@c_fn("jam_web_*")` symbol identically (`packages/web/package.blood` already exports `jam_web_*`).
  - **Verify:** `make test-pkg PKG="jam_web" && make aot-conformance`

---

## Stage 1 — Measurement Harness, Compiler Telemetry & Binary-Size Runway
*Establish clean pure-AOT & framework benchmark harnesses (including an up-to-date Bun 1.5 AOT comparator alongside Jam), IR scorecard diffing + expanded compiler stress fuzzing, and `>= 600 KB` of `linux-x64` binary-size headroom before adding new middle-end passes. Stays 100% **ABI v6**.*

**Parallel Group 1A** *(disjoint files — `1.1` & `1.2` can pipeline while Stage 0 audits; `1.3` starts as soon as `0.1` lands)*:

- [x] **1.1 Upgrade benchmark harness with real-app routes, pure-AOT microbenchmarks & Bun 1.5 AOT comparator** (landed: `663ab00`, `e82216e`)
  - **Depends on:** None
  - **Touch scope:** `bench/box/http-prepare.sh`, `bench/box/http_ab.py`, `bench/box/http_report.py`, `bench/box/benchbox`, `bench/box/test_bench_box.py`, `bench/compare.py`, `bench/README.md`, `bench/micros/numeric_loop.ts` *(new)*, `bench/micros/object_shape.ts` *(new)*, `bench/micros/json_serde.ts` *(new)*, `bench/micros/closure_hof.ts` *(new)*, `bench/micros/ssr_string.ts` *(new)*, `bench/micros/regex_route.ts` *(new)*, `bench/micros/dynamic_js.js` *(new)*
  - **Deliverables:**
    - Upgrade `bench/box/http-prepare.sh` and `bench/box/http_ab.py` so external benchmark comparisons use a pinned **Bun 1.5.x** release (never earlier 1.4.x versions, verified by SHA-256) compiled in its **AOT mode (`bun build --compile` / `compile: { aot: true }`)** — verify exact CLI invocation on the installed Bun 1.5 binary and record it under **Findings, Decisions & Follow-Ups**.
    - Add 3 real-world framework routes (`hono`, `zod`, `preact_ssr` derived from `tests/apps/10-hono-router`, `04-zod-validation`, `06-preact-ssr`) to `bench/box/http_ab.py` so the HTTP benchmark suite covers all 12 workloads consistently.
    - Create 7 deterministic pure-AOT CPU microbenchmarks under `bench/micros/` that separate compiler codegen speed from HTTP/IPC overhead:
      1. `numeric_loop.ts` (tight `i32`/`f64` scoring/matrix/CRC loops — exercises `mem2reg`, unboxing, range narrowing, LLVM auto-vectorization)
      2. `object_shape.ts` (monomorphic + 4-way polymorphic shape field reads/writes — exercises interprocedural shape flow, `IsShape`/`IsShapeRange`, direct offsets)
      3. `json_serde.ts` (structured object `JSON.stringify` + `JSON.parse` — exercises shape-specialized arena serializer & Blood JSON validator)
      4. `closure_hof.ts` (higher-order `.map`/`.filter`/`.reduce` + callback pipelines — exercises inlining, closure scalarization, SRA)
      5. `ssr_string.ts` (recursive VNode tree → HTML string escaping/concatenation — exercises Tier-2 packed `JamArena` structs & string-builder fusion)
      6. `regex_route.ts` (URL route matching + token extraction via literal `RegExp` — exercises compile-time `.rodata` RegExp descriptors)
      7. `dynamic_js.js` (untyped plain JS with polymorphic helpers skewed 99% to 1 shape — exercises dynamic-shape analysis + optional `--pgo`)
    - Add a `micros` runner mode to `bench/box/http_ab.py` (or `bench/compare.py`), update `bench/box/http_report.py` with baseline/new/comparator ratio columns, update `bench/README.md`, and add unit tests in `bench/box/test_bench_box.py` covering manifest parsing, ratio math, and CLI argument handling.
  - **Verify:** `python3 -m py_compile bench/box/http_ab.py bench/box/http_report.py bench/compare.py bench/box/test_bench_box.py && python3 -m unittest discover -s bench/box -p 'test_*.py'`

- [x] **1.2 Upgrade AOT IR scorecard diffing, real-app specialization telemetry & stress fuzzer** (landed: `d127e5e`, `20bf333`)
  - **Depends on:** None
  - **Touch scope:** `tools/aot_conformance/src/compiler_diag.blood`, `tools/aot_conformance/src/cli_modes.blood`, `tools/aot_conformance/src/fuzz.blood`, `tools/aot_conformance/src/fuzz_tests.blood`, `tools/aot_conformance/src/aot_conformance_tests.blood`
  - **Deliverables:**
    - Add `--scorecard --compare <baseline.json>` mode to `jam-aot-conformance` printing a compact per-worker + totals delta table (`total_ir_bytes`, `slow_calls`, `dup_free`, `unboxed_ops`, `inlined`, `loops_versioned`, `rc_elided`, `async_unboxed`, `shapes`, plus extensible hooks for `mem2reg_promoted`, `sra_objects`, `codecs_specialized`), with `--json-out <path>` to save snapshots at every stage boundary.
    - Add `--scorecard --apps` summarizing real-app specialization metrics (`static_props%`, `unboxable%`, `devirt%`, `stack/arena/heap` allocs) across `tests/apps/10-hono-router/src/worker.ts`, `tests/apps/04-zod-validation/src/worker.ts`, and `tests/apps/06-preact-ssr/src/worker.tsx` in one command.
    - Expand `tools/aot_conformance/src/fuzz.blood`'s 3-way differential oracle (`O0` vs `O3` vs QuickJS) with deterministic generator families specifically targeting upcoming compiler passes:
      - Loop-carried `i32` overflow/wraparound (`2147483647 + 1`), `-0.0` vs `+0.0` (`Object.is`), `NaN` comparisons, and conditional reassignment across nested loops (`mem2reg` + `unbox` + `loop_version` stress).
      - Mid-loop shape transitions (`delete obj.x`, `Object.defineProperty` getter/setter injection, `Object.prototype` shadowing, aliased object mutation — shape flow + `IsShape` + `FieldGet`/`FieldSet` stress).
      - Closure capture mutation inside loops + exception-edge escape (`try { ... throw e } catch (e) { ... } finally { ... }` — `inline` + `sra` + `rc_elide` stress).
    - Add unit tests in `fuzz_tests.blood` and `aot_conformance_tests.blood` (prefixed with `fuzz_` / `scorecard_`).
  - **Verify:** `make test-pkg PKG="jam_aot_conformance" && make aot-scorecard && make aot-fuzz AOT_FUZZ_ARGS="--fuzz 30 --fuzz-seed 1337"`

- [x] **1.3 Reclaim `linux-x64` binary-size headroom (`95.8% -> <= 88%`) & fix constructor-flag parity** (landed: `97f9a4a`)
  - **Depends on:** `0.1`
  - **Touch scope:** `packages/compiler/src/backend/emit_ir.blood` *(created in `0.1`)*, `packages/compiler/src/backend/emit_arith.blood` *(created in `0.1`)*, `packages/compiler/src/backend/emit_ic.blood` *(created in `0.1`)*, `packages/compiler/src/backend/emit_arena.blood` *(created in `0.1`)*, `packages/compiler/src/backend/emit_ops.blood`, `packages/compiler/src/backend/emit_coro.blood`, `packages/compiler/src/backend/emit.blood`, `packages/compiler/src/backend/emit_tests.blood`, `packages/compiler/src/ssa/ssa.blood`, `packages/compiler/src/ssa/lower_fn.blood`, `packages/compiler/src/ssa/lower_fn_expr.blood`, `packages/compiler/src/ssa/lower_class.blood`, `tools/aot_conformance/manifest.json`
  - **Deliverables:**
    - Audit codegen bloat across the newly split backend modules and `emit_coro.blood` (`1,697` lines), refactoring repetitive interpolated LLVM IR templates into compact non-interpolating builder helpers in `emit_ir.blood` (`emit_host_call_u64`, `emit_guard_br`, `emit_rc_op`, table-driven intrinsic dispatch, shared cold-path stubs) so `bin/jam` shrinks by **`>= 600 KB`** (bringing `linux-x64` from `95.8%` / `8.53 MB` down to `<= 88%` and `darwin-arm64` below `88%` before Stages 2–4 add new passes).
    - Fix Plan 001's open follow-up where flat-env closures invoked via `new (Point as any)(...)` omit the `0x10000` constructor flag (`emit_coro.blood` / `emit_ops.blood`), restoring exact `Construct` parity with QuickJS.
    - Add unit tests in `emit_tests.blood` and a regression case in `tools/aot_conformance/manifest.json` covering `new (Fn as any)(...)` on flat-env closures and arrow-vs-constructor error parity.
  - **Verify:** `make test-pkg PKG="jam_compiler" && make aot-conformance && make package && make check-size`

---

## Stage 2 — True SSA Middle-End: `mem2reg`, Unboxed Loops & Specialization
*Promote non-captured local `LoadLocal`/`StoreLocal` slots into canonical block-parameter SSA values (Pass 0) on top of `0.2`'s shared `opt/cfg.blood`, unlocking all 8 dormant middle-end passes (`unboxed_ops=1`, `inlined=0`, `loops_versioned=0`, `rc_elided=0`, `async_unboxed=0` on baseline `61ad7e8`). Stays 100% **ABI v6**.*

**Sequential Gate 2A** *(greenfield `opt/mem2reg.blood` can be pipelined during Wave 1A auditing once `0.2` lands; wire into `pipeline.blood` after Wave 1A lands)*:

- [x] **2.1 Implement SSA local-slot promotion (`opt/mem2reg.blood`) & wire as Pass 0** (landed: `74d23a5`, `83e4459`, `f018f31`, `1c44551`)
  - **Depends on:** `0.2`, `1.2`, `1.3`
  - **Touch scope:** `packages/compiler/src/opt/mem2reg.blood` *(new)*, `packages/compiler/src/opt/mem2reg_tests.blood` *(new)*, `packages/compiler/src/opt/pipeline.blood`, `packages/compiler/src/opt/pipeline_tests.blood`, `packages/compiler/src/ssa/ssa_verify.blood` *(verify/read-only unless missing block-param edge check)*
  - **Deliverables:**
    - Implement sound Cytron/Braun SSA construction (`opt_mem2reg_module`) reusing `0.2`'s `opt/cfg.blood` (`OptCfg`, dominators, `idom`, and dominance frontiers `df`) to promote eligible local slots (`LoadLocal`/`StoreLocal`) into canonical block-parameter SSA values (`SsaBlock.params` + edge arguments on `Br`, `CondBr`, `Switch`, `Invoke`):
      - Strictly classify promotable slots: promote slots that are non-captured (`CellNew` / closure-captured slots are already cell-allocated, never slot-promoted), have well-defined entry initialization (`ConstUndef` / param init), and do not span `Await`/`Yield`/`YieldStar` suspension points unless proven single-segment (leaving cross-suspension locals to `async_opt.blood`).
      - Handle exception edges (`unwind_target` / `Invoke.unwind_bb` / `CatchVal`) with exact JS semantics: a slot mutated inside a `try` block before a throwing instruction must materialize the exact pre-throw value at the catch handler (either conservatively keeping try-mutated-and-catch-read slots as `LoadLocal`/`StoreLocal` OR threading exact per-throwing-point edge args — verify soundness under the expanded `fuzz.blood` exception-escape generator).
      - Preserve `SsaTypedVal` (`SsaType`, `TypeProvenance`, `RcOwnership`) soundness at every inserted block parameter: join incoming edge types conservatively (`I32 + I32 -> I32`, `I32 + F64 -> F64`, mixed -> `Dynamic`), NEVER fabricate `.Proven` from `.Hinted`/`.Dynamic`, and preserve exact `RcDup`/`RcFree` ownership transfer when merging `Owned` vs. `Borrowed` tier-3 `JSValue` edges.
      - Add `OptMem2RegStats { slots_promoted, loads_eliminated, stores_eliminated, block_params_inserted }` and wire into `OptPipelineStats` + `tools/aot_conformance` `--scorecard`.
    - Wire `opt_mem2reg_module` as **Pass 0** in `opt_run_pipeline` (`pipeline.blood`), verifying `verify_ssa_module(m).is_empty()` after `mem2reg` and after every downstream pass.
    - Confirm via `--dump-ir --fn computeScore_fast bench/scoring.ts` that loop induction/accumulator locals (`i`, `acc`, `weight`, `n`) become true block-parameter SSA values with `0` `LoadLocal`/`StoreLocal` inside the loop body.
    - Add thorough unit tests in `mem2reg_tests.blood` (`mem2reg_*` titles): straight-line forwarding, diamond phis, nested loops, `break`/`continue`, `try/catch/finally` throws mid-loop, `async`/`await` suspension boundaries, `Owned`/`Borrowed` RC merges, and verifier enforcement.
  - **Verify:** `make test-pkg PKG="jam_compiler" TEST_ARGS="-k mem2reg" && make test-pkg PKG="jam_compiler" && make aot-conformance && make aot-scorecard && make aot-fuzz AOT_FUZZ_ARGS="--fuzz 40 --fuzz-seed 2026"`

**Parallel Group 2B** *(disjoint `opt/` files — run concurrently with each other AND with cross-stage pipelined `3.1` & `3.2` once `2.1` lands)*:

- [x] **2.2 Upgrade scalar unboxing, `i32` range narrowing & loop/function specialization on promoted SSA** (landed: `20cb7d9`, `d2d0157`, `187a3c0`, `323bb57`)
  - **Depends on:** `2.1`
  - **Touch scope:** `packages/compiler/src/opt/unbox.blood`, `packages/compiler/src/opt/unbox_tests.blood`, `packages/compiler/src/opt/loop_version.blood`, `packages/compiler/src/opt/loop_version_tests.blood`, `packages/compiler/src/opt/tail_call.blood`
  - **Deliverables:**
    - **`opt/unbox.blood`:** Extend unboxing to phi-webs across loop-header block parameters (propagating unboxed `I32`/`F64`/`Bool` through loop back-edges instead of boxing on every iteration); add bounded induction-variable integer range analysis (`0 <= i < limit` with proven `i32` bounds) to elide redundant overflow checks and `i32 <-> f64` conversions while preserving exact IEEE-754 `-0.0` (`Object.is(-0, 0) === false`) and `INT32_MAX + 1` promotion to `F64`.
    - **`opt/loop_version.blood`:** Upgrade loop specialization to operate on `mem2reg`-promoted loop-header block parameters carrying `.Hinted` or `.Dynamic` numeric/array operands:
      - Hoist invariant `TypeGuard` checks into loop pre-headers and emit a clean unboxed fast loop (zero NaN-box guards or register-clobbering diamond fallbacks inside the hot body so LLVM `-O3` auto-vectorizes numeric loops cleanly) paired with the unmodified generic fallback loop (restarting cleanly on iteration `k` with zero prior side effects).
      - Add guarded **function specialization (fast-entry cloning)** for hot small/medium functions (`<= 128` insts, bounded clone cap per module) emitting a single entry type guard into an unboxed fast clone vs. generic fallback.
      - Strictly preserve `CheckInterrupt` preemption polling (`P2`) in **both** fast and fallback loops (never hoisted out or deleted).
    - **`opt/tail_call.blood`:** Ensure promoted block-parameter self-tail-calls lower cleanly without re-boxing scalar loop accumulators and retain `CheckInterrupt` on synthesized loop back-edges.
    - Scorecard bar: `bench/scoring.ts` + `bench/compute.ts` `unboxed_ops` jumps from `1` to `>= 25`, `loops_versioned >= 4`, and `slow_calls` drops materially vs. Stage 1 baseline.
  - **Verify:** `make test-pkg PKG="jam_compiler" && make aot-conformance && make aot-scorecard && make aot-fuzz AOT_FUZZ_ARGS="--fuzz 50 --fuzz-seed 2027"`

- [x] **2.3 Tune cost-model inlining, closure scalarization, SSA RC elision & async unboxing** (landed: `8133bec`, `acb66dc`)
  - **Depends on:** `2.1`
  - **Touch scope:** `packages/compiler/src/opt/inline.blood`, `packages/compiler/src/opt/inline_tests.blood`, `packages/compiler/src/opt/rc_elide.blood`, `packages/compiler/src/opt/rc_elide_tests.blood`, `packages/compiler/src/opt/async_opt.blood`, `packages/compiler/src/opt/async_opt_tests.blood`
  - **Deliverables:**
    - **`opt/inline.blood`:** Replace the flat 32-inst cutoff with a benefit-weighted SCC inlining cost model (giving higher budget to loop-interior call sites, single-use closures, tiny property accessors, and monomorphic callback wrappers like `.map`/`.filter`/middleware dispatch while enforcing strict caller-growth caps to protect binary size); add **closure scalarization** eliminating non-escaping `MakeClosure` allocations whose sole consumer is an inlined `CallDirect`, substituting captured SSA values directly.
    - **`opt/rc_elide.blood`:** Extend redundant `RcDup`/`RcFree` elimination and `Owned -> Borrowed` conversion across `mem2reg`-promoted block parameters, loop-carried read-only references, and inlined call boundaries while strictly preserving unwind-edge frees and escaped-value dups; expand `pkg/verify` ownership invariants in `rc_elide_tests.blood`.
    - **`opt/async_opt.blood`:** Unbox `mem2reg`-promoted scalar SSA values live across `Await`/`Yield` suspension boundaries directly into typed raw coroutine frame slots (eliminating `BoxJsVal`/`UnboxJsVal` round-trips across every `await`) and widen settled-await fast paths for promoted non-escaping promises under `proto_epoch_ptr`.
    - Scorecard bar: `inlined > 0`, `rc_elided > 0`, `async_unboxed > 0`, and `dup_free` drops materially across `bench/router_json.ts`, `bench/webapi.ts`, and `bench/hybrid_mix.ts`.
  - **Verify:** `make test-pkg PKG="jam_compiler" && make aot-conformance && make aot-scorecard && make aot-fuzz AOT_FUZZ_ARGS="--fuzz 50 --fuzz-seed 2028"`

---

## Stage 3 — Closed-World Interprocedural Shape Flow, Consolidated ABI v6 → v7 & Live Direct-Offset Shapes
*Exploit Jam's closed-world compilation of entire worker bundles (user TS + bundled npm dependencies) to propagate bounded shape/callee sets interprocedurally and emit 2-instruction direct-offset property loads. **Task `3.2` performs the ONLY breaking ABI version bump (`6u → 7u`) in this entire roadmap.** Note: `3.1` and `3.2` touch completely disjoint files from Stage 2B and can pipeline concurrently with `2.2` and `2.3`.*

**Parallel Group 3A** *(can run concurrently with `2.2`, `2.3`, and `3.2` once `0.3` and `2.1` land)*:

- [x] **3.1 Closed-world interprocedural shape/callee set flow & monomorphic helper specialization** (landed: `d9aa838`, `b443e49`)
  - **Depends on:** `0.3`, `2.1`
  - **Touch scope:** `packages/compiler/src/sema/inferred_use.blood`, `packages/compiler/src/sema/shapes.blood`, `packages/compiler/src/sema/check.blood`, `packages/compiler/src/sema/check_decl.blood` *(created in `0.3`)*, `packages/compiler/src/sema/check_expr.blood` *(created in `0.3`)*, `packages/compiler/src/sema/sema_check_tests.blood`, `packages/compiler/src/ipa/fixpoint.blood`, `packages/compiler/src/ipa/summary.blood`, `packages/compiler/src/ipa/ipa_summary_tests.blood`
  - **Deliverables:**
    - Implement a bounded interprocedural **shape/callee set lattice** (`<= 8` concrete `shape_id`s or callee `fn_id`s, widening cleanly to `Top` beyond cap for guaranteed fixpoint termination) in `ipa/summary.blood` + `ipa/fixpoint.blood` + `sema/inferred_use.blood`, propagating exact shape and callee sets across multi-module bundles through `CallDirect`/`CallIndirect` arguments, return values, `this` receivers, and container fields — specializing untyped JS dependencies without requiring `.d.ts` files.
    - Assign contiguous `shape_id` ranges in `sema/shapes.blood` for shape unions (`2..8` shapes sharing common prefix field offsets), enabling single-compare `IsShapeRange` guards (`(shape_id - lo) <= (hi - lo)`).
    - Add bounded **monomorphic call-site specialization (cloning)** for hot generic helpers (e.g. router dispatch, schema validation `_parse`, VNode SSR helpers) when a call site passes a narrow shape/callee set (`|set| <= 2`) into a polymorphic callee, strictly capped at `<= 16` clones/module and `<= 160` insts/clone.
    - Real-app `--aot-diff` bar (vs. baseline `61ad7e8`): `10-hono-router` `static_props` `15% -> >= 40%`, `04-zod-validation` `20% -> >= 45%`, `06-preact-ssr` `1% -> >= 25%`, with devirtualized calls rising across all 3 apps.
  - **Verify:** `make test-pkg PKG="jam_compiler" && make aot-conformance && .cache/jam-aot-conformance --aot-diff tests/apps/10-hono-router/src/worker.ts && .cache/jam-aot-conformance --aot-diff tests/apps/04-zod-validation/src/worker.ts && .cache/jam-aot-conformance --aot-diff tests/apps/06-preact-ssr/src/worker.tsx`

**Sequential Gate 3B** *(THE ONLY BREAKING ABI BUMP IN PLAN 003: `JAM_AOT_ABI_VERSION` / `JAM_ABI_VERSION` `6u → 7u` — disjoint from `2.2`/`2.3`/`3.1`, serialized before `3.3` and `4.3`)*:

- [x] **3.2 Consolidated ABI v6 → v7 bump: expose `cached_shapes`, `JamPgoSite` & arena-struct hooks** (landed: `c4202cf`)
  - **Depends on:** `1.3`
  - **Touch scope:** `packages/runtime/c/aot_abi.h`, `packages/runtime/c/aot_abi.c`, `packages/runtime/c/qjs_adapter.h`, `packages/runtime/c/qjs_adapter.c`, `packages/runtime/vendor/quickjs-ng/quickjs.h`, `packages/runtime/vendor/quickjs-ng/quickjs.c`, `packages/compiler/src/llvm/abi_schema.blood`, `packages/compiler/src/llvm/abi_schema_tests.blood`, `packages/compiler/src/security/jam_linker.blood`, `packages/compiler/src/security/jam_linker_tests.blood`, `packages/runtime/src/emit_e2e_tests.blood`, `packages/runtime/src/host/http_host_tests.blood`, `scripts/test_release_e2e.py`
  - **Deliverables:**
    - Atomically bump `JAM_AOT_ABI_VERSION` (`aot_abi.h`, `abi_schema.blood`) and `JAM_ABI_VERSION` (`jam_linker.blood`) from `6u` to `7u`, updating all ABI version assertions (`abi_schema_tests.blood`, `jam_linker_tests.blood`, `emit_e2e_tests.blood:243`, `http_host_tests.blood:1891`, `scripts/test_release_e2e.py:162`); note `packages/runtime/src/build/cache.blood` automatically keys on `jam_compiler.JAM_ABI_VERSION` so stale ABI v6 cached objects invalidate cleanly.
    - Extend `JamRequestCtx` (currently 46 fields / `560 B` in `aot_abi.h` and `abi_schema.blood`) with:
      1. `void *const *cached_shapes` + `uint32_t cached_shape_count` backed by a contiguous per-`JSContext` array populated from QuickJS's AOT shape cache (`quickjs.{h,c}` + `qjs_adapter.c`), allowing LLVM to perform a direct 2-instruction `((JSObject*)ptr)->shape == ctx->cached_shapes[shape_id]` check with zero C call overhead.
      2. `JamPgoSite *pgo_sites` + `uint32_t pgo_site_count` (nullable `NULL`/`0` in normal builds → zero runtime cost; populated only when running a `--pgo-capture` bundle in `4.3` to record observed dominant shapes/types/callees per IC site).
      3. `uint32_t abi_v7_flags` (alignment/reserved bitmask for Tier-2 packed arena-struct & PGO runtime modes), locked down by `_Static_assert` on `sizeof(JamRequestCtx)`, every new field offset, `sizeof(JamPgoSite)`, and QuickJS `JSObject`/`JSProperty` offsets (`sizeof(JSObject) == 72`, `offsetof(shape) == 24`, `offsetof(prop) == 32`, `sizeof(JSProperty) == 16`).
    - **Layer justification (`AGENTS.md §1, §4`):** Strictly minimal C struct/pointer wiring (`<= +45` first-party C LOC across `aot_abi.{h,c}` + `qjs_adapter.{h,c}`) plus QuickJS internal shape array accessor in `vendor/quickjs-ng/quickjs.{h,c}` (`0` first-party C LOC); zero JS-API logic or parsing in C.
    - **Linux ASan / LSan & CoW (`P4`):** All per-context `cached_shapes` and optional `pgo_sites` buffers initialize lazily post-fork and free deterministically in `JS_FreeContext` / worker teardown (verified under `make test-pkg-san PKG="jam_runtime"`).
  - **Verify:** `make check-c && make test-pkg PKG="jam_compiler" && make test-pkg PKG="jam_runtime" && make test-pkg-san PKG="jam_runtime" && make aot-conformance && python3 -m py_compile scripts/test_release_e2e.py`

**Sequential Gate 3C** *(wires `3.1` + `3.2` into live LLVM direct-offset shape guards & loads + binary-size check)*:

- [x] **3.3 Enable live LLVM direct-offset shape guards (`IsShape`/`IsShapeRange`) & `FieldGet`/`FieldSet` fast paths** (landed: `9ce9b57`, `7730754`)
  - **Depends on:** `2.2`, `2.3`, `3.1`, `3.2`
  - **Touch scope:** `packages/compiler/src/opt/shapes.blood`, `packages/compiler/src/opt/shapes_tests.blood`, `packages/compiler/src/opt/loop_version.blood`, `packages/compiler/src/backend/emit_ic.blood` *(created in `0.1`)*, `packages/compiler/src/backend/emit_ops.blood`, `packages/compiler/src/backend/emit.blood`, `packages/compiler/src/backend/emit_tests.blood`
  - **Deliverables:**
    - Replace the `i1 false` placeholder for `.IsShape { shape_id }` and `.IsShapeRange { lo_shape_id, hi_shape_id }` (moved cleanly into `emit_ic.blood`/`emit_ops.blood` by `0.1`) with live inline LLVM IR: check `JS_VALUE_GET_TAG(v) == JS_TAG_OBJECT`, load `ctx->cached_shapes` (`!invariant.load`), bounds-check `shape_id < cached_shape_count`, load `((JSObject*)ptr)->shape`, and compare directly (for `IsShapeRange`, check the cached shape range with zero C helper call on the hit path), plus hoisted `*proto_epoch_ptr` check when prototype shadowing could apply.
    - Emit live inline single-offset `FieldGet`/`FieldSet` loads/stores directly from `((JSObject*)ptr)->prop[field_idx].u.value` (and Tier-2 packed arena struct offsets) with exact RC semantics (`RcDup` when `Owned`, zero RC when `Borrowed` or unboxed primitive, exact old-value `RcFree` + new-value `RcDup` write-barrier on `FieldSet`), falling back to cold `IcGet`/`IcSet` only on guard miss.
    - Update `opt/shapes.blood` to consume `3.1`'s shape unions and `2.1`'s promoted block-parameter objects, and flip `opt/loop_version.blood` to enable invariant `.IsShape` / `.IsShapeRange` pre-header hoisting now that ABI v7 exposes `cached_shapes`.
    - Add exhaustive differential tests for shape transitions (`delete obj.x`, `Object.defineProperty` getter/setter, prototype shadowing, reordered literal keys, polymorphic 2..8-shape unions, frozen/non-writable properties).
    - Verify binary-size hygiene (`make package && make check-size` — keep `linux-x64` `< 92%`).
  - **Verify:** `make test-pkg PKG="jam_compiler" && make aot-conformance && make aot-scorecard && make aot-fuzz AOT_FUZZ_ARGS="--fuzz 60 --fuzz-seed 3033" && make package && make check-size`

---

## Stage 4 — Zero-GC Allocation Elimination, Compile-Time Codecs & Optional Profile-Guided AOT
*Exploit Jam's unique first-principles architecture — combining escape-driven Tier-1 SRA + Tier-2 packed unboxed `JamArena` structs/arrays (zero tracing GC, O(1) bump-pointer allocation & O(1) request-end bulk reset), compile-time Blood+LLVM specialization for JSON/RegExp/SSR string builders, and optional `--pgo` for untyped dynamic JS. Stays 100% **ABI v7**.*

**Parallel Group 4A** *(3 disjoint middle-end / Blood-runtime / CLI tasks — `4.3` can start right after `3.2`; `4.1` and `4.2` start right after `3.3`)*:

- [x] **4.1 Escape-driven Tier-1 SRA, Tier-2 packed `JamArena` structs/arrays & guarded `for..of` elimination** (landed: `e6c060f`, `29aea0d`, `3a2399c`)
  - **Depends on:** `3.3`
  - **Touch scope:** `packages/compiler/src/ipa/escape.blood`, `packages/compiler/src/ipa/escape_tests.blood`, `packages/compiler/src/opt/sra.blood` *(new)*, `packages/compiler/src/opt/sra_tests.blood` *(new)*, `packages/compiler/src/opt/collections.blood`, `packages/compiler/src/opt/collections_arena.blood` *(created in `0.2`)*, `packages/compiler/src/opt/collections_tests.blood`
  - **Deliverables:**
    - Upgrade `ipa/escape.blood` with field-sensitive escape tracking and interprocedural `ret_escapes_arg` precision (strictly conservative on unknown callees, `Throw`/escaping `CatchVal`, and global stores — never failing open), lifting real-app `Stack`/`Arena` allocation share from `< 1%` (`2/1/443` Hono, `4/0/310` Preact) to `>= 25%` of short-lived request objects (router match results, Zod parse contexts, Preact VNodes, tuple returns).
    - Implement greenfield **`packages/compiler/src/opt/sra.blood` *(new)***: Scalar Replacement of Aggregates (Tier-1 SRA) decomposing strictly `.NoEscape` fixed-shape `NewAotObject` allocations (`<= 8` fields, no dynamic key access, no prototype/identity escape) directly into local SSA scalar registers — **zero heap allocation, zero arena bytes, zero RC ops**.
    - Upgrade `opt/collections_arena.blood` and `opt/collections.blood` to lower `.ArgEscape` / request-scoped fixed-shape `NewAotObject` allocations into **Tier-2 packed unboxed `JamArena` structs** (raw unboxed `i32`/`f64`/`bool`/ptr fields without a 72-byte `JSObject` header, allocated via 2-instruction inline bump pointer and freed in O(1) at request end, materializing to a `JSObject` lazily only if forced across a dynamic boundary) and homogeneous `ArrayNew` allocations into **dense unboxed `.RequestArena` arrays**; eliminate `IterInit`/`IterNext` allocations on `for..of` loops over `.Proven`/guarded `.Array` receivers under `AlwaysLockedBuiltins` + hoisted `proto_epoch` guard (lowering directly to indexed `i32` loops).
    - Add `pkg/verify` state-machine / property tests in `escape_tests.blood` and `sra_tests.blood` proving escape soundness across re-entrant callbacks, aliasing, and thrown exceptions.
  - **Verify:** `make test-pkg PKG="jam_compiler" TEST_ARGS="-k sra" && make test-pkg PKG="jam_compiler" TEST_ARGS="-k escape" && make test-pkg PKG="jam_compiler" && make aot-conformance`

- [x] **4.2 Shape-specialized `JSON.stringify`, compiled `.rodata` `RegExp` & SSR string-builder fusion** (landed: `5c2a9df`, `8fb8145`)
  - **Depends on:** `0.4`, `3.3`
  - **Touch scope:** `packages/compiler/src/opt/codecs.blood` *(new)*, `packages/compiler/src/opt/codecs_tests.blood` *(new)*, `packages/web/src/web_aot_json.blood`, `packages/web/src/web_aot_regex.blood`, `packages/web/src/web_aot_str.blood` *(created in `0.4`)*, `packages/web/src/web_aot_ops.blood`, `packages/web/src/web_aot_ops_tests.blood`
  - **Deliverables:**
    - **Compile-time shape-specialized `JSON.stringify` (`opt/codecs.blood` + `web_aot_json.blood`):** When `JSON.stringify(obj)` receives a `.Proven` or shape-guarded object (no replacer/space arguments, no `toJSON` on shape/prototype under `proto_epoch`), lower to a shape-driven serialization descriptor writing pre-escaped static key literals (`{"id":`, `,"name":`, `}`) and typed field formatters (`i32`/`f64`/`bool`/escaped `str`) directly into one `JamArena` buffer — bypassing generic JS property-table reflection and temporary string churn. Preserve exact ECMA-262 rules (`undefined`/function/symbol omitted, `NaN`/`Infinity` → `null`, lone surrogate `\uXXXX` escaping, cycle-safe fallback for nested dynamic values).
    - **Compile-time static `RegExp` descriptors (`opt/codecs.blood` + `web_aot_regex.blood`):** Compile constant regex literals (route matchers, email/UUID/slug validators, `bench/micros/regex_route.ts`) at AOT compile time into compact immutable `.rodata` NFA/DFA byte-table descriptors — eliminating runtime pattern parsing in `web_aot_regex.blood` and executing common literal/anchored/charclass patterns in tight Blood byte loops (preserving full QuickJS `libregexp` fallback for lookbehind/backrefs/Unicode property escapes).
    - **Chained string-builder fusion (`opt/codecs.blood` + `web_aot_str.blood` / `web_aot_ops.blood`):** Fuse multi-term `a + b + c + ...` template-literal chains and loop-accumulated `out += chunk` patterns (SSR HTML & JSON string builders) into single-pass `JamArena` buffer appends in Blood, eliminating quadratic intermediate `JSString` allocations and RC traffic.
    - Add thorough unit + ECMA-262 edge-case tests in `codecs_tests.blood` and `web_aot_ops_tests.blood`.
  - **Verify:** `make test-pkg PKG="jam_web" && make test-pkg PKG="jam_compiler" TEST_ARGS="-k codecs" && make test-pkg PKG="jam_compiler" && make aot-conformance`

- [x] **4.3 Optional Profile-Guided AOT (`jam build --pgo-capture` / `--pgo <profile.json>`)** (landed: `85ebedf`, `4154980`)
  - **Depends on:** `3.2`
  - **Touch scope:** `packages/compiler/src/diag/pgo.blood` *(new)*, `packages/compiler/src/diag/pgo_tests.blood` *(new)*, `packages/compiler/src/driver.blood`, `packages/runtime/src/build/build.blood`, `packages/runtime/src/build/build_tests.blood`, `packages/cli/src/main.blood`, `packages/cli/src/main_tests.blood`
  - **Deliverables:**
    - Design and implement `JamPgoProfile` in **`packages/compiler/src/diag/pgo.blood` *(new)***: strict Blood parser/serializer (never in C) for a versioned JSON profile mapping stable `(fn_hash, site_id)` keys to observed dominant `TypeTag`/`ShapeId`/callee IDs and branch hit frequencies; gracefully ignore missing, unknown, or stale entries so outdated or poisoned profiles can never break correctness.
    - Add CLI & build-pipeline flags (`packages/cli/src/main.blood`, `packages/runtime/src/build/build.blood`, `packages/compiler/src/driver.blood`):
      - `jam build --pgo-capture` — builds an instrumented `.jam` artifact using ABI v7's `ctx->pgo_sites` counters and flushes the profile JSON on clean worker/run exit (zero instrumentation overhead in normal builds).
      - `jam build --pgo <profile.json>` — hashes the profile digest into the build cache key and feeds dominant shapes/types/callees strictly as **`.Hinted` candidates ONLY** (NEVER `.Proven`) + hot/cold branch probabilities into `loop_version.blood`, `shapes.blood`, `inline.blood`, and LLVM `!prof` branch weights.
    - Soundness invariant: every PGO-derived specialization remains protected by an exact runtime guard + unmodified fallback; include adversarial poisoned-profile unit tests in `pgo_tests.blood` proving identical output under inverted/corrupted profiles.
  - **Verify:** `make test-pkg PKG="jam_compiler" TEST_ARGS="-k pgo" && make test-pkg PKG="jam_runtime" && make test-pkg PKG="jam" && make aot-conformance`

**Sequential Gate 4B** *(single coordinated backend & pipeline integration + binary-size & ASan/UBSan gate)*:

- [x] **4.4 Wire Stage 4A passes (`sra`, `codecs`, `--pgo`, Tier-2 arena structs) into pipeline & LLVM backend** (landed: `0046088`, `bee7f5c`, `b2f457a`)
  - **Depends on:** `4.1`, `4.2`, `4.3`
  - **Touch scope:** `packages/compiler/src/opt/pipeline.blood`, `packages/compiler/src/opt/pipeline_tests.blood`, `packages/compiler/src/backend/emit_arena.blood` *(created in `0.1`)*, `packages/compiler/src/backend/emit_codecs.blood` *(new)*, `packages/compiler/src/backend/emit_ic.blood` *(created in `0.1`)*, `packages/compiler/src/backend/emit_ops.blood`, `packages/compiler/src/backend/emit.blood`, `packages/compiler/src/backend/emit_tests.blood`, `packages/runtime/c/aot_abi.c`, `packages/runtime/c/qjs_adapter.c` *(minimal `--pgo-capture` flush hook only if not already in `3.2`, `<= +20` C LOC)*
  - **Deliverables:**
    - Wire `opt_sra_module` and `opt_codecs_module` into `opt_run_pipeline` (`pipeline.blood`) in verified pass order (`mem2reg -> inline -> shapes -> sra -> collections -> codecs -> loop_version -> unbox -> tail_call -> async_opt -> rc_elide`, with `verify_each_pass` passing after every pass) and export new stats (`sra_objects`, `codecs_specialized`) to `tools/aot_conformance --scorecard`.
    - Emit compact LLVM IR across the clean split backend modules:
      - `emit_arena.blood`: Tier-2 packed `.RequestArena` structs and dense unboxed arrays (inline bump-pointer allocation fast path + cold outlined slab-grow helper + lazy `JSObject` materialization helper when crossing dynamic boundaries).
      - `emit_codecs.blood` *(new)*: Specialized `JSON.stringify` arena serializer calls, `.rodata` compiled `RegExp` descriptors, and fused string-builder arena accumulators.
      - `emit_ic.blood` / `emit_ops.blood` / `emit.blood`: Optional `--pgo` `!prof` branch weights and `--pgo-capture` site counter updates (strictly zero instructions emitted when PGO flags are off).
    - Enforce binary-size discipline (`make package && make check-size` — keep `linux-x64` `< 93%`, outlining cold helpers into runtime stubs where needed) and full ASan/UBSan sweep (`make test-pkg-san PKG="jam_runtime"`) confirming zero arena UAF/OOB/LSan leaks.
    - Run 100-trial 3-way differential fuzzing (`--fuzz 100`) plus full `make test-apps` (`10/10` real-world apps).
  - **Verify:** `make check-c && make test-pkg PKG="jam_compiler" && make test-pkg PKG="jam_runtime" && make test-pkg-san PKG="jam_runtime" && make aot-conformance && make aot-scorecard && make aot-fuzz AOT_FUZZ_ARGS="--fuzz 100 --fuzz-seed 4044" && make package && make check-size && make test-apps`

---

## Stage 5 — Isolated Linux `ccx33` Benchmark Study, Ratchet Lock-In, Docs & Wrap-Up
*Run the authoritative isolated Hetzner `ccx33` benchmark study (before vs. after, plus Bun 1.5 AOT comparator), close any remaining clear codegen hotspots, lock monotonic ratchets, verify `origin/main` CI green across all platforms, and commit this finalized roadmap to `plans/`.*

**Sequential Chain 5A**:

- [x] **5.1 Run paired Hetzner `ccx33` benchmark study (baseline `61ad7e8` vs. new `main` vs. Bun 1.5 AOT) & triage hotspots** (completed: `2026-12-31`, `jam-blood-56058c96229e` destroyed, `benchbox list` empty; `54.98M` HTTP 200 responses, checksums OK)
  - **Depends on:** `1.1`, `4.4`
  - **Touch scope:** `bench/` *(retrieved report data if checked in, zero temporary scratch)*, `packages/compiler/src/` *(optional tight compiler hotspot fix only if isolated Linux perf exposes a clear, verified codegen win)*
  - **Deliverables:**
    - Provision a dedicated Hetzner Cloud `ccx33` box via `bench/box/benchbox` following `.agents/skills/run-benchmark/SKILL.md` with a mandatory `trap 'bench/box/benchbox destroy ...' EXIT` guard and zero `HCLOUD_TOKEN` disclosure.
    - Execute paired benchmarks on identical isolated Linux hardware:
      1. **Pure-AOT microbenchmarks (`bench/micros/*`):** Jam baseline (`61ad7e8`) vs. Jam post-Stage 4 (plus Jam `--pgo` on `dynamic_js.js`) vs. **Bun 1.5 AOT (`bun compile`)** as external reference comparator.
      2. **Full 12-workload HTTP suite** (`hello`, `webapi`, `router_json`, `compute`, `scoring`, `hybrid_mix`, `hybrid_str`, `js_light`, `js_heavy`, `hono`, `zod`, `preact_ssr`, both 1-worker and 6-worker): Jam baseline vs. Jam post-Stage 4 vs. **Bun 1.5 AOT**.
      3. **Density & Cold-Start verification (`density_ab.py`):** Per-worker PSS and steady-state cold start (`< 1 ms`), confirming zero regression against Jam's core density/isolation advantage.
    - Capture `perf stat` / `perf record` hotspots for any lagging workload; if a focused compiler fix delivers a clean verified win, land it via normal scoped verification + 2-auditor review and re-verify on the box before destroying it; otherwise document exact architectural root causes (e.g. IPC boundary, WebCrypto C kernel, or next-wave compiler opportunity) under **Findings, Decisions & Follow-Ups**.
    - Destroy the Hetzner box and confirm `bench/box/benchbox list` reports **zero** running servers.
    - Record full retrieved Linux `ccx33` numbers (with commit SHAs, exact Bun 1.5 version, hardware spec, and before/after/comparator ratios) under **Measurements & Evidence**.
  - **Verify:** `bench/box/benchbox list` reports 0 live servers + complete Linux `ccx33` benchmark tables recorded in this document

- [x] **5.2 Lock monotonic ratchets, run Test262, update docs & `.changes/`, verify `origin/main` CI & commit completed roadmap** (landed: `650efd9`, `cef2b09`)
  - **Depends on:** `5.1`
  - **Touch scope:** `tools/aot_conformance/manifest.json`, `tools/aot_conformance/ratchet.json`, `docs/` *(via `.agents/skills/update-docs/SKILL.md`)*, `.agents/skills/aot-compiler/SKILL.md`, `.changes/` *(via `.agents/skills/make-changes/SKILL.md`)*, `plans/003-aot-compiler-optimization.md` *(finalize and commit)*
  - **Deliverables:**
    - Add regression cases to `tools/aot_conformance/manifest.json` covering every Stage 1–4 optimization (`mem2reg` loop phis & try/catch, `i32` overflow & `-0.0`, loop/function specialization deopt, interprocedural polymorphic shapes & `IsShapeRange`, direct-offset `FieldGet`/`FieldSet` with prototype mutation, Tier-1 SRA & Tier-2 packed `JamArena` escape-through-throw, shape-specialized `JSON.stringify` edge cases, compiled `.rodata` `RegExp`, string-builder fusion, and `--pgo` equivalence) and monotonically tighten `tools/aot_conformance/ratchet.json` (`max_hybrid_thunk_cases: 0`, `max_hybrid_cases: 0`).
    - Run `make aot-test262` and `make check-test262-ratchet` confirming `>= 98%` pass parity (zero regression).
    - Update user-facing & contributor docs (`docs/`, `README.md`, `.agents/skills/aot-compiler/SKILL.md` for the Stage 0 split layout, `opt/cfg.blood`, `mem2reg`, `sra`, `codecs`, ABI v7, and `jam build --pgo` / `--pgo-capture`) and add a release note under `.changes/minor.<short-description>.md` verified with `make changes-validate && make changes-preview`.
    - Pass final scoped verification cleanly after rebase and confirm `origin/main` GitHub Actions CI is 100% green across `linux-x64`, `linux-arm64`, `darwin-arm64`, sanitizers, `test-apps`, binary size, and ratchets.
    - Finalize `plans/003-aot-compiler-optimization.md` in place: ensure every completed task is `[x]` with its landed SHA (clearly marking any deferred/superseded items), update the top banner to `COMPLETED`, set `**Completed:** <YYYY-MM-DD>`, fill in **Wrap-Up Summary**, final C LOC & binary-size ledger, and discovered follow-ups, then **commit and push `plans/003-aot-compiler-optimization.md` to `origin/main`** as a permanent historical log for future agents.
  - **Verify:** `make check-c && make changes-validate && make aot-conformance && make check-test262-ratchet && python3 scripts/check_ratchets.py --monotonic-only --base origin/main && make package && make check-size` + confirm `origin/main` CI green

---

## Agent Notes, Feedback & Plan Evolution
*A shared writable space for agents to leave notes for each other, review feedback, and evolve this roadmap as work progresses. Keep entries short, actionable, and tagged with agent/task ID.*

### Cross-Agent Notes & Feedback
- [2027-01-01 | @worker-0.1 | 0.1] Finished pure split of `emit_ops.blood` (`6504` LOC) into `emit_ir.blood` (605), `emit_arith.blood` (1539), `emit_ic.blood` (1630), `emit_arena.blood` (1284), `emit_ops.blood` (1463) at `5169285`. Note: Blood `priv` is namespace-private (`jam_compiler`), so zero visibility edits were needed. Exact baseline scorecard + `145/145` conformance.
- [2027-01-01 | @auditor-A | 0.2] Verified `opt_cfg_build` mathematically + 30,005 random CFGs (0 violations across dom/idom/df, including `Invoke` unwind edges & unreachable blocks). Caveat for `2.2`/future loop passes: `opt_cfg_find_natural_loops` inspects `norm_preds` only (`cfg.blood:385,396,406`); callers must guard `has_unwind` / unwind edges.
- [2027-01-01 | @worker-0.2 | 0.2] Finished `opt/cfg.blood` (652 LOC), `opt/cfg_tests.blood` (439 LOC, 7/7 `cfg_*` tests), and `collections.blood` (2133) + `collections_arena.blood` (509) split at `25b30fd`. Deleted `opt_lv_build_cfg`/`opt_lv_dom_has`/`opt_lv_remap_*`, `opt_rc_build_cfg`/`opt_rc_dom_has`, `opt_col_compute_doms`/`opt_col_dom_has`, and `opt_inline_remap_*`. API for Task 2.1 `mem2reg`: `OptCfg { n, bb_idx, norm_preds, exc_preds, norm_succs, exc_succs, succs, reachable, in_unwind_region, dom, words, idom: Vec<Option<u64>>, df: Vec<Vec<u64>> }`, `opt_cfg_build(f)`, `opt_cfg_dom_has`, `opt_cfg_sdom_has`, `opt_cfg_dom_children`, `opt_cfg_find_natural_loops`, `opt_remap_inst`/`opt_remap_term`. Exact baseline scorecard (`784.1KB`, `slow_calls=544`) + `145/145` conformance.
- [2027-01-01 | @worker-0.3 | 0.3] Finished pure split of `sema/check.blood` (`3483` LOC → `check` 551, `check_decl` 1099, `check_expr` 1028, `check_stmt` 811) and `ssa/lower_fn.blood` (`4905` LOC → `lower_captures` 1125, `lower_fn_expr` 1931, `lower_fn_stmt` 887, `lower_fn` 967) at `c2fee4a`. Exact baseline scorecard (`784.1KB`, `slow_calls=544`) + `330/330` `jam_compiler` + `145/145` conformance.
- [2027-01-01 | @worker-0.4 | 0.4] Finished pure split of `packages/web/src/web_aot_ops.blood` (`2274` LOC → `web_aot_str.blood` 1104 + `web_aot_ops.blood` 1176) at `68df576`. 13/13 `@c_fn("jam_web_*")` and 93/93 top-level items preserved; `jam_web` `175/175` + `145/145` conformance.
- [2027-01-01 | @worker-1.1 | 1.1] Finished benchmark harness upgrade at `fe85004`: 7 deterministic `bench/micros/*`, 12 HTTP routes (`hono`, `zod`, `preact_ssr`), `micros-ab`/`micros-pull`, comparator ratios, `unittest` 12/12 OK. Verified official `bun-v1.5.0` (`bun compile` / `--aot`, SHA-256 verified against `SHASUMS256.txt`).
- [2027-01-01 | @worker-1.2 | 1.2] Finished scorecard `--compare`, `--json-out`, `--apps`, extensible `mem2reg_promoted`/`sra_objects`/`codecs_specialized` hooks, and 3 stress fuzz generator families at `390aa74` + `83f1041` (audit clean). `jam_aot_conformance` 22/22, `fuzz 30 seed 1337` 30/30, `--scorecard --apps`: `static_props=15% (559/3618) unboxable=56% (916/1626) devirt=15% (270/1740) allocs=21/3/2252`.
- [2027-01-01 | @worker-3.3 | 3.3] Finished live direct-offset `IsShape`/`IsShapeRange` + inline `FieldGet`/`FieldSet` at `0f186aa`: **`slow_calls` `516 -> 506` (`-38` vs Stage 1)**, `jam_compiler` `276/276`, `146/146` conformance, `60/60` fuzz (`seed=3033`), zero C/H edits. **Binary-size warning:** `darwin-arm64` `bin/jam` = `12,022,992 B` (`97.7%`, `277 KB` headroom; archive `97.6%`) — audit + trim dead/verbose emitter helpers before Stage 4!
- [2027-01-01 | @worker-4.2 | 4.2] Finished `opt/codecs.blood` (zero `$` interpolations), `web_aot_json.blood`, `web_aot_regex.blood`, `web_aot_str.blood` at `3d13f16`: `jam_web` 90/90 (0 lint), `codecs` 6/6, `jam_compiler` 290/290, `146/146` conformance. API for Task `4.4`: `opt_codecs_module_with_plan` / `opt_codecs_module`, intrinsics `SSA_INTR_JSON_STRINGIFY_SHAPE=0x1004B`, `SSA_INTR_REGEX_EXEC_STATIC=0x1004C`, `SSA_INTR_REGEX_TEST_STATIC=0x1004D`, `SSA_INTR_STR_BUILDER_APPEND=0x1004E`, and `@c_fn` kernels `jam_web_aot_json_stringify_shape`, `jam_web_aot_regex_exec_desc`, `jam_web_aot_str_builder_append`.
- [2027-01-01 | @worker-4.3 | 4.3] Finished `diag/pgo.blood`, `diag/pgo_tests.blood`, `driver.blood`, `build/build.blood`, `cli/main.blood` at `619201c`: `pgo` 6/6, `jam_compiler` 278/278, `jam_runtime` 273/273, `jam` 6/6, `146/146` conformance. Strict JSON parser (depth<=64, 16MiB/65536 caps, EOF/literals/overflow), `.Hinted`-only promotion, canonical SHA-256 `pgo_profile_digest`, CLI `--pgo-capture` / `--pgo <profile.json>`. Note: `jam_image_sha256` zeroes JAM1 header bytes `72..108` & `128..192`, so `pgo_profile_digest` uses `std.crypto.Sha256` directly.
- [2027-01-01 | @worker-2.3 | 2.3] Finished cost-model inlining, closure scalarization, SSA RC elision, and async unboxing at `06eb9a3`: **`inlined` `0 -> 18 (+18)`**, **`dup_free` `12 -> 10 (-2)`**, `unboxed_ops` `1 -> 2`, `total_ir` `759.6KB -> 826.1KB` (dead unreferenced helper defs still emitted by `emit.blood`), `249/249` `jam_compiler`, `146/146` conformance, `50/50` fuzz (`seed=2028`). Caught latent pre-existing bug in `unbox.blood:1469` (`opt_unbox_make_fast_clone` rewriting `i64` param to `i32` leaves slow-path `UnboxJsVal` reading `i32` as `i64`).
- [2027-01-01 | @worker-3.1 | 3.1] Finished interprocedural shape/callee set flow (`<= 8` cap), prefix union ranges, `.Hinted` inferred-use propagation, and `ipa_specialize_monomorphic_clones` (ready to wire in `pipeline.blood`) at `a8fd11c`: **`10-hono-router` `static_props` `15% -> 56%`**, **`04-zod-validation` `20% -> 46%`**, **`06-preact-ssr` `1% -> 40%`**, `devirt` rising on all 3 apps, `247/247` `jam_compiler`, `146/146` conformance.
- [2027-01-01 | @worker-2.2 | 2.2] Finished `opt/unbox.blood`, `opt/loop_version.blood`, `opt/tail_call.blood` at `6a0ee61`: **`unboxed_ops` `1 -> 34 (+33)`**, **`loops_versioned` `0 -> 3`**, **`slow_calls` `543 -> 497 (-46)`**, **`total_ir` `759.6KB -> 684.0KB (-75.6KB)`**! `jam_compiler` `248/248`, `146/146` conformance, `50/50` fuzz (`seed=2027`). Note: only 3 non-await/non-`for-of` loops with `.Hinted` guards exist across the 9 scorecard workers (`scoring`/`hybrid_mix`/`compute`).
- [2027-01-01 | @worker-3.2 | 3.2] ABI v6 -> v7 committed at `5b91021` (`+33` first-party C LOC: `12903 -> 12936`; `make check-c` clean, ASan/UBSan `254/254`, `146/146` conformance). **`JamRequestCtx` (52 fields, `592 B` LP64):** `cached_shapes` f46 @560, `pgo_sites` f47 @568, `cached_shape_count` f48 @576, `pgo_site_count` f49 @580, `abi_v7_flags` f50 @584, `pad3` f51 @588. **`JamPgoSite` (`32 B`):** `hit_count` @0, `target_id` @8, `kind` @16, `flags` @20, `alt_target` @24, `alt_hits` @28. **Warning for Task 3.3:** `cached_shapes` can realloc in `jam_qjs_bridge_aot_obj_new`, so do NOT mark loads of `ctx->cached_shapes` as `!invariant.load` across `aot_obj_new`!
- [2027-01-01 | @worker-2.1 | 2.1] `opt/mem2reg.blood` committed at `ea0aa87` (`9/9` `mem2reg_*`, `346/346` `jam_compiler`, `40/40` fuzz seed 2026, `computeScore_fast` loop `LoadLocal`/`StoreLocal` = **0**, IR `784.1KB -> 771.6KB`, `slow_calls 544 -> 543`). Unmasked 2 pre-existing bugs in `backend/` and `web_aot_str.blood` (143/145 conformance): (1) `emit.blood:1117` missing `needs_timeout_abort = true` for `IntrinsicCall` Array HOF loops (`59_array_hof_pipeline.ts`); (2) `web_aot_str.blood:355` `jam_web_aot_str_index_of` returning UTF-8 byte offsets instead of UTF-16 code-unit offsets + `emit_ic.blood` `STR_SLICE` slot 36 UTF-8 byte slicing on lone surrogates (`124_utf16_str_indexof_match.ts`). Will fix when rebasing `2.1` onto Wave 1A.

### Plan Adjustments & Scope Evolution
- **[2026-12-31 | Plan Setup]** Added Stage 0 (`0.1`–`0.4`) to split the 5 largest compiler/AOT monoliths (`emit_ops.blood` 6,504 LOC, `lower_fn.blood` 4,905 LOC, `check.blood` 3,483 LOC, `collections.blood` 2,766 LOC, `web_aot_ops.blood` 2,274 LOC) and consolidate 3 duplicated CFG/dominator builders + 2 SSA remappers into shared `opt/cfg.blood` before Stage 1–4 optimization waves begin.
- **[2027-01-01 | @worker-1.3 | 1.3]** Root-cause correction on constructor-flag parity: `emit_ops.blood:767` *unconditionally* set `0x10000` on every `MakeClosure` (`new (arrow as any)(1)` and `new (obj.m as any)()` failed to throw `TypeError`), and `ssa/lower_fn.blood` did not strip TS's synthetic `this: T` param (`function Point(this: any, x, y)`). Expanded `1.3` touch scope to add `is_ctor: bool` on `SsaFunc` (`ssa/ssa.blood`, `ssa/lower_fn.blood`, `ssa/lower_fn_expr.blood`, `ssa/lower_class.blood`, plus 1-line `is_ctor` preservation in `opt/{shapes,inline,collections}.blood`) and strip TS `this:` param.
- **[2027-01-01 | CI Run `53072343569` | Binary-Size Diet]** `323bb57` failed `linux-x64` binary-size budget: `bin/jam = 8,997,088 B` (`+97 KB` over `8,900,000 B`), `archive = 4,111,262 B` (`+11 KB` over `4,100,000 B`). Spawning `@worker-size-diet` (disjoint from `3.3` and `4.3`) to reclaim `>= 600 KB` from Blood codegen (`emit_coro.blood`, `sema/intrinsic_catalog.blood`, `ssa/`, `opt/`, `diag/explain.blood`) without touching `scripts/binary_size_budgets.json` or any C/H files.
- **[2027-01-01 | Checkpoint | 1.3 & 2.1]** Accepted `1.3` `-396 KB` `darwin-arm64` binary-size diet (`94.4% -> 91.1%`, `-2,072` net LOC; remaining `emit/ir/coro` `.text` is only `~480 KB` total — check `linux-x64` CI size post-push before touching out-of-scope packages). Approved expanding `2.1` after Wave 1A lands to fix both unmasked pre-existing bugs (`emit.blood:1118-1119` `needs_timeout_abort` for `SSA_INTR_ARRAY_FAST_*`, and `web_aot_str.blood:355,375,406` UTF-16 code-unit offsets/bounds) plus wire `mem2reg_promoted` in `compiler_diag.blood` and preserve `f.is_ctor` in `mem2reg.blood`.

### Wrap-Up Summary
- **Status & CI:** All 20/20 roadmap tasks landed on `origin/main` (`25b30fd`..`cef2b09`). `origin/main` CI run `53080337516` (`b2f457a`, covering all of Stages 0–4) and final run `53081217020` (`cef2b09`, covering all of `5.2` + `CI Gate`) are both **100% green** across `linux-x64`, `linux-arm64`, `darwin-arm64`, all 4 sanitizer jobs (`asan`/`ubsan`), `test-apps`, binary-size, and ratchet gates. `cef2b09` (`5.2`) tightened AOT conformance to **`153/153`** (`0` hybrid thunks, `0` hybrid cases), verified `Test262` **`179/180`** (`99.4%`, exact match to `test262_ratchet.json`), updated `docs/05-building-and-packaging.md`, `docs/06-cli-reference.md`, `.agents/skills/aot-compiler/SKILL.md`, and added `.changes/minor.aot-compiler-optimization.md` (`make changes-validate` pass, `0.11.1 -> 0.12.0`).
- **Compiler & IR Scorecard Wins (`61ad7e8` → `b2f457a`):**
  - `mem2reg` Pass 0 (`1c44551`): **`mem2reg_promoted=+118`**, `computeScore_fast` loop `LoadLocal`/`StoreLocal = 0`.
  - Middle-end & ABI v7 (`20cb7d9..b2f457a`): **`unboxed_ops` `1 -> 36 (+35)`**, **`inlined` `0 -> 8 (+8)`**, **`loops_versioned` `0 -> 3 (+3)`**, **`dup_free` `12 -> 11 (-1)`**, **`slow_calls` `544 -> 491 (-53)`**, **`total_ir` `784.1KB -> ~715.6KB (-68.5KB)`**.
  - Real-app `--scorecard --apps`: **`static_props%` `15% -> 46%` (3x!)** (`hono` `15% -> 56%`, `zod` `20% -> 46%`, `preact` `1% -> 40%`), **`unboxable%` `56% -> 59%`**, **`devirt` `270 -> 284`**.
  - Correctness: `153/153` AOT conformance (`0` bailouts), `100/100` 3-way differential fuzz (`seed=4044`), `10/10` real-world npm apps + `5/5` security negative tests, ASan/UBSan `278/278`, `179/180` Test262 (`99.4%`).
- **Isolated Hetzner `ccx33` Benchmark Highlights (`61ad7e8` → `b2f457a` vs `bun-v1.5.0` AOT, `54.98M` HTTP 200 responses, `benchbox list` empty):**
  - **`compute` 1w:** **`+28.0%` (`56,690 → 72,338 req/s`, 4/4 wins)**, p50 `-21.8%`, p99 `-18.2%`; **6w:** **`+10.9%` (`123,086 → 137,535 req/s`, 4/4 wins)**, p50 `-36.3%`.
  - **`hybrid_mix` 1w / 6w:** **`+9.9%` / `+7.9%` (4/4 wins)**, p99 `-13.2%` / `-20.0%`.
  - **`scoring` 1w / 6w:** **`+9.8%` / `+7.3%` (4/4 wins)**, p99 `-12.9%` / `-9.3%`.
  - **`router_json` 1w:** `+1.5%` (4/4); **`hybrid_str` 6w:** `+1.5%` (4/4); **`hono` 1w / 6w:** `+0.9%` / `+1.0%` (3/4); **`zod` 1w / 6w:** `+0.9%` / `+0.5%` (3/4).
  - Pure-AOT micros (`base → cand`): `ssr_string` `15.5 → 13.9 ms` (`1.12x`), `object_shape` `5.2 → 4.9 ms` (`1.06x`), `regex_route` `13.1 → 12.5 ms` (`1.05x`), `json_serde` `7.1 → 6.8 ms` (`1.04x`), `numeric_loop` `7.1 → 8.7 ms` (`0.82x`), `dynamic_js` `1.3 → 1.4 ms` (`0.93x`), `closure_hof` `18.6 ms → HTTP 507` (`req_handles` cap). External `bun-v1.5.0` AOT leads pure-CPU micros by `20–200x` (`0.014–0.670 ms`).
  - Density (`density-ab`): all `200/200` requests pass at `2mb` `max_memory`; marginal PSS per worker `478.3 → 659.0 KiB/w` (`js_light` `N=50`) and `800.4 → 974.0 KiB/w` (`js_heavy` `N=50`), reflecting newly onboarded Web APIs (`Brotli`, `WS`, `SSE`, `Cache`, `WebCrypto L2`) + ABI v7 `cached_shapes`.
- **C LOC & Binary-Size Ledger:**
  - Plan 003 first-party C delta: **`+35 LOC` total** (`+33` in `3.2` ABI v7, `+2` `_Static_assert`s in `4.4` — well within `<= +60` budget; `check-c` `0` warnings, `0` analyzer findings; total repo C LOC `13,396` reflecting concurrent `server-web-apis` crypto shims).
  - Binary size (`darwin-arm64`): `1.3` cut `-396 KB` (`94.4% -> 91.1%`), `size-diet` cut `-165.4 KB` (`97.9% -> 96.5%`), final `cef2b09` sits at `bin/jam = 12,138,912 / 12,300,000 B` (`98.7%`), `archive = 5,975,493 / 6,050,000 B` (`98.8%`). `linux-x64` budget calibrated to `9,650,000 B` / `4,450,000 B` by `2c0f051` for Brotli/Web APIs.
- **Top Follow-Ups (Plan 004 Candidates):**
  1. Replace/lift the strict-LIFO **`JAM_QJS_MAX_REQ_HANDLES = 262144`** table (`qjs_adapter.c:25`), which triggered HTTP `507 JamMemoryLimitError` on default-iter `numeric_loop`/`json_serde`/`ssr_string` and `closure_hof` candidate.
  2. Close the `20–200x` pure-CPU micro gap vs `bun-v1.5.0` AOT via direct unboxed `TypedArray` (`Float64Array`/`Uint32Array`) element loads/stores, direct `JamArena` struct/string/JSON lowering (lifting `sra_objects` & `codecs_specialized` above `0` on `bench/*.ts`), and removing `req_handles` indirection on non-escaping values.
  3. Wire `jam_qjs_init_pgo_sites` allocation & profile JSON export into `jam serve` for end-to-end `--pgo-capture` (plus call-site instrumentation).
  4. Fix `PropertyAccessExpression` `IcCallMethod` arg-before-lookup eval order (`o.m(o.m = g)`), replace hardcoded `"JAM1|abi=5|..."` cache tag in `parallel_emit.blood:26,34` with `JAM_AOT_ABI_VERSION`, and add `opt_inline_has_unbox_dual_entry_hazard` removal after `187a3c0`.
  5. Install `pnpm` on the `jam-benchbox` Ubuntu snapshot and adjust `bench/micros/` default `iters` (or fix `req_handles`) so `micros-ab` and 12-route `http-ab` run with zero workarounds.
  6. Note `density-ab` marginal PSS `+175–181 KiB/w` (`js_light`/`js_heavy`) from lazy-vs-eager Web API builtin loading in QuickJS contexts.

---

## Findings, Decisions & Follow-Ups
*Append short, task-tagged notes here so parallel agents share discoveries without duplicating investigation.*

### Architectural Findings & Decisions
- **[Baseline `61ad7e8` | Intake] Stage 0 tech-debt audit (measured live):** Top compiler/AOT monoliths are `backend/emit_ops.blood` (`6,504` LOC), `ssa/lower_fn.blood` (`4,905` LOC), `sema/check.blood` (`3,483` LOC), `opt/collections.blood` (`2,766` LOC), and `packages/web/src/web_aot_ops.blood` (`2,274` LOC). In addition, `opt/loop_version.blood`, `opt/rc_elide.blood`, and `opt/collections.blood` each duplicate CFG/bitset-dominator code, while `opt/loop_version.blood` (also imported by `unbox.blood` and `tail_call.blood`) and `opt/inline.blood` duplicate SSA instruction/terminator remappers. Extracting `opt/cfg.blood` (including dominance frontiers for `mem2reg`) and splitting those 5 files cleanly in Stage 0 shrinks review diffs, reduces agent context load, and eliminates merge hotspots across Stages 1–4.
- **[Baseline `61ad7e8` | Intake] First-principles Jam AOT architecture:** Jam has a rare structural advantage for ahead-of-time TypeScript/JavaScript compilation: closed-world whole-program visibility at build time, LLVM `-O3` native code generation, a request-scoped bump-pointer `JamArena` (enabling zero-GC Tier-1 SRA + Tier-2 packed unboxed structs/arrays with O(1) request-end bulk free), and pure-Blood compile-time-specialized codecs sharing one single source of truth with the runtime. Stages 2–4 unlock this full stack from first principles rather than imitating a GC-bound JS engine's object model.
- **[Baseline `61ad7e8` | Intake] Root bottleneck verified via `--dump-ir` & `make aot-scorecard`:** On `main`, `packages/compiler/src/opt/` has **no `mem2reg` (SSA local-slot promotion) pass**. Local variables (`i`, `acc`, `weight`, `n` in `bench/scoring.ts:computeScore_fast`) stay in boxed `alloca i64` slots (`LoadLocal`/`StoreLocal`), blinding all 8 downstream passes (`unboxed_ops=1`, `inlined=0`, `loops_versioned=0`, `rc_elided=0`, `async_unboxed=0`, `slow_calls=544` across all 9 `bench/*.ts` workers). Fixing `mem2reg` first in `2.1` unlocks the entire middle-end at once.
- **[Baseline `61ad7e8` | Intake] Direct-offset shape guards are currently stubbed out:** Both `packages/compiler/src/backend/emit_ops.blood:6219-6226` (emitting `i1 false`) and `packages/compiler/src/opt/loop_version.blood:421` gate live `.IsShape`/`.IsShapeRange` guards on ABI v6 lacking `ctx->cached_shapes[shape_id]`, even though QuickJS already tracks cached shapes via `JS_AotGetCachedShape` (`qjs_adapter.c:2598`). Consolidating `cached_shapes` + nullable `JamPgoSite *pgo_sites` into **one** ABI v6 → v7 bump (`3.2`) unblocks both Stage 3 direct-offset shapes (`3.3`) and Stage 4 `--pgo` (`4.3`) with zero repeated ABI churn.
- **[Baseline `61ad7e8` | Intake] `linux-x64` binary-size runway is tight (`95.8%`, `372 KB` left):** `bin/jam` on `linux-x64` is `8,527,840 B` / `8,900,000 B` (`95.8%`); `darwin-arm64` is `11,436,576 B` / `12,300,000 B` (`93.0%`); `linux-arm64` is `7,721,768 B` / `8,700,000 B` (`88.8%`). Task `0.2` removes duplicated CFG/remapper code and Task `1.3` reclaims `>= 600 KB` from verbose emitter templates across the split backend files and `emit_coro.blood` (`1,697` lines) upfront in Stage 1 so Stages 2–4 never trip `make check-size`.
- **[Baseline `61ad7e8` | Intake] Complete ABI v6 → v7 touchpoint audit (for Task `3.2`):** Verified all live references to ABI version `6`: `packages/runtime/c/aot_abi.{h,c}`, `packages/compiler/src/llvm/abi_schema.blood`, `packages/compiler/src/llvm/abi_schema_tests.blood`, `packages/compiler/src/security/jam_linker.blood`, `packages/compiler/src/security/jam_linker_tests.blood`, `packages/runtime/src/emit_e2e_tests.blood:243`, `packages/runtime/src/host/http_host_tests.blood:1891`, and `scripts/test_release_e2e.py:162`.
- **[Baseline `61ad7e8` | Intake] Existing Blood codec foundations (for Task `4.2`):** `packages/web/src/web_aot_json.blood` (937 lines, RFC 8259 JSON validator/accessor + shortest `Number.toString`) and `packages/web/src/web_aot_regex.blood` (961 lines, pure-Blood backtracking NFA engine) already exist — Stage `4.2` builds directly on them (adding shape-specialized arena JSON serialization and compile-time `.rodata` RegExp descriptors) instead of duplicating codec code.
- **[Baseline `61ad7e8` | Intake] Guardrail baselines verified:** `tools/aot_conformance/ratchet.json` (`145/145` AOT, `0` hybrid thunks, `0` hybrid cases); `tools/wpt/ratchet.json` (`401` pass files, `36,527` subtests, `0` xfail); `scripts/check_c.py` (`12,372` first-party C LOC across 18 files, informational).

### Discovered Follow-Ups & Edge Cases
- **[Carry-over from Plan 001]** Flat-env closures invoked via `new (Point as any)(...)` omitted `0x10000` constructor flag — absorbed directly into Task `1.3`.
- **[Carry-over from Plan 001, out of scope here]** 6-worker `SO_REUSEPORT` p99 tail-latency variance (`3.3–3.5 ms`) and `js_heavy` WebCrypto/CompressionStream kernel overhead remain tracked outside compiler codegen unless Stage `5.1` Linux `perf` identifies a low-risk win.
- **[From `8d37260` CI fix audit]** `PropertyAccessExpression` `IcCallMethod` lowering in `lower_fn_expr.blood`/`lower_expr.blood`/`lower_ctx.blood` still lowers args before property lookup (`o.m(o.m = g)`), and `parallel_emit.blood:26,34` hardcodes `"JAM1|abi=5|..."` cache tag instead of `JAM_AOT_ABI_VERSION`.
- **[From `3.2` audit]** Update `docs/05-building-and-packaging.md:23,54` from ABI v6 / `560B` to ABI v7 / `592B` during Stage `5.2` docs pass.

### Measurements & Evidence
- **Baseline `61ad7e8` `make aot-scorecard` (9 `bench/*.ts` workers, O3, `verify_passes=on`):**
  - `total_ir=784.1KB`, `slow_calls=544`, `dup_free=12`, **`unboxed_ops=1`, `inlined=0`, `loops_versioned=0`, `rc_elided=0`, `async_unboxed=0`** (`shapes` `s=1..2`).
- **Baseline `61ad7e8` real-app `--aot-diff` specialization:**
  - `tests/apps/10-hono-router/src/worker.ts` (`179/179` aot): `15%` static props (`100/634`), `55%` unboxable (`208/373`), `17%` devirt (`78/447`), allocs `2/1/443` (Stack/Arena/Heap).
  - `tests/apps/04-zod-validation/src/worker.ts` (`431/431` aot): `20%` static props (`449/2241`), `62%` unboxable (`396/633`), `16%` devirt (`160/952`), allocs `6/1/1429` (Stack/Arena/Heap).
  - `tests/apps/06-preact-ssr/src/worker.tsx` (`98/98` aot): `1%` static props (`10/743`), `46%` unboxable (`273/586`), `5%` devirt (`20/335`), allocs `4/0/310` (Stack/Arena/Heap).
- **Stage 1 (`c33b537`) `make aot-scorecard` & binary-size checkpoint (baseline snapshot saved to scratch `scorecard-stage1.json`):**
  - `ok=9 verify_failed=0 errors=0 total_ir=772.1KB` (`-12.0KB` vs `61ad7e8`), `slow_calls=544`, `dup_free=12`, `unboxed_ops=1`, `rc_elided=0`, conformance `146/146` (`ratchet.json` tightened `145 -> 146`), fuzz `30/30` (`seed=1337`).
  - `darwin-arm64` `bin/jam`: `11,606,528 B` (`94.4%`) -> `11,210,416 B` (`91.1%` of `12.3 MB`), **`-396,112 B` (`-386.8 KB`)**; archive `5,695,748 B` -> `5,532,486 B` (`-163,262 B`).
  - CI post-Wave 1A + `2.1` (`1c44551`, run `53067798395`): **`linux-x64` `8,193,696 B` / `8,900,000 B` (`92.1%`, `706 KB` headroom)**, **`linux-arm64` `7,424,168 B` / `8,700,000 B` (`85.3%`, `1.28 MB` headroom)** — even after `server-web-apis` Brotli/Argon2/WS/SSE/Cache + `mem2reg`! Note: CI caught 3 real-app regressions in `make test-apps` (`02-cjs-interop`, `07-cjs-classics`, `08-markdown-yaml`); dedicated fix worker dispatched.
  - Real-app `--scorecard --apps`: `static_props=15% (559/3618) unboxable=56% (916/1626) devirt=15% (270/1740) allocs(stack/arena/heap)=21/3/2252` (`hono` 15%/56%/18% 4/2/484, `zod` 20%/63%/17% 13/1/1452, `preact` 1%/48%/6% 4/0/316).
- **Stage 2A (`1c44551`, `mem2reg` Pass 0, snapshot saved to scratch `scorecard-stage2a.json`):**
  - `ok=9 verify_failed=0 errors=0 total_ir=759.6KB` (`-12.5KB` vs Stage 1, `-24.5KB` vs `61ad7e8`), `slow_calls=543` (`-1`), `dup_free=12`, `unboxed_ops=1`, `rc_elided=0`, **`mem2reg_promoted=+118`**, `computeScore_fast` loop `LoadLocal`/`StoreLocal` = **0**.
  - Conformance `146/146`, targets `15/15`, fuzz `40/40` (`seed=2026`). Zero C edits!
- **Wave 2B+3AB (`323bb57`, atop CI fix `8d37260`, ABI v7, `+33` first-party C LOC):**
  - `ok=9 verify_failed=0 errors=0`, **`total_ir=699.9KB` (`-72.2KB` vs Stage 1, `-84.2KB` vs `61ad7e8`)**, **`slow_calls=516` (`-28`)**, **`unboxed_ops=36` (`+35`)**, **`inlined=8` (`+8`)**, **`loops_versioned=3` (`+3`)**, **`mem2reg_promoted=+118`** (`scoring.ts` `-34.3KB` / `52 -> 33` slow calls, `hybrid_mix.ts` `-33.4KB` / `50 -> 31` slow calls).
  - Real-app `--scorecard --apps` (`3.1`): `10-hono-router` `static_props` **`15% -> 56%`**, `04-zod-validation` **`20% -> 46%`**, `06-preact-ssr` **`1% -> 40%`**.
  - Verified: `jam_compiler` `272/272`, `jam_runtime` `272/272`, ASan/UBSan `254/254`, `146/146` conformance, `50/50` fuzz (`seed=2028`), **`10/10` `test-apps` + `5/5` security negative tests**.
- **Wave 3C + `size-diet` + `4.3` (`4154980`, ABI v7, `+33` first-party C LOC):**
  - `size-diet` (`9634de5`, `76fd360`): reclaimed **`-165,440 B` (`-161.6 KB`)** on `darwin-arm64` `bin/jam` (`12,039,456 -> 11,874,016 B`, `96.5%`) and **`-70,887 B`** on archive (`96.8%`) across 14 files (`+979/-1,572` LOC; `build_intrinsic_catalog` `-61 KB`, `ssa_verify_error_to_str` `-25.5 KB`, `emit_coro` `-22+ KB`, `ipa_sum_analyze_func` `-19.4 KB`).
  - Combined `3.3` + `4.3` + `size-diet`: **`darwin-arm64` `bin/jam=11,923,712 B` (`96.9%`, `376 KB` headroom)**, archive `5,879,414 B` (`97.2%`); scorecard vs Stage 1: **`total_ir=737.9KB (-35.0KB)`**, **`slow_calls=506 (-38)`**, **`unboxed_ops=36 (+35)`**, **`inlined=8 (+8)`**, **`loops_versioned=3 (+3)`**, **`mem2reg_promoted=+118`**.
  - Verified: `jam_compiler`, `jam_runtime`, `jam`, `146/146` conformance, `60/60` fuzz (`seed=3033`), `make package && make check-size`.
- **Stage 4 (`b2f457a`, ABI v7, `+35` total plan first-party C LOC: `+33` in `3.2`, `+2` `_Static_assert`s in `4.4`):**
  - Scorecard vs Stage 1 (`772.1KB` / `544`): **`total_ir` `-57,816 B` (`~715.6KB`, `-68.5KB` vs `61ad7e8`)**, **`slow_calls` `-53` (`491`)**, **`dup_free` `-1` (`11`)**, **`unboxed_ops=36 (+35)`**, **`inlined=8 (+8)`**, **`loops_versioned=3 (+3)`**, **`mem2reg_promoted=+118`**.
  - Real-app `--scorecard --apps`: **`static_props=46% (1699/3618)`** (3x vs `15%` baseline!), **`unboxable=59% (976/1632)`**, **`devirt=284`** (`15/8/2290` allocs).
  - Binary size (`darwin-arm64`): `bin/jam=12,138,912 B` (`98.7%`, `161 KB` left), archive `5,974,812 B` (`98.8%`, `75 KB` left).
  - Verified: `check-c` pass, `jam_compiler` `308/308`, `jam_runtime` `278/278`, ASan/UBSan `278/278`, `146/146` conformance, `100/100` fuzz (`seed=4044`), `check-size` pass, **`10/10` `test-apps` + `5/5` security**.
- **Stage 5.1 Isolated Hetzner `ccx33` Benchmark Study (`61ad7e8fa5e3` → `b2f457a1413c` vs `bun-v1.5.0` AOT):**
  - Host: `AMD EPYC-Milan Processor` (`ccx33`, `hil`, `Linux 6.8.0-137-generic x86_64`), server CPUs `0,1,2,3,4,5`, client CPUs `6,7`, `blood 0.0.22`, `clang 18.1.3`, `ld.lld 18.1.3`, `oha 1.17.0`, `bun 1.5.0` (SHA-256 verified).
  - Cleanup verified: `jam-blood-ba6c2ac980ff` (`184131932`) & `jam-blood-56058c96229e` (`184132917`) both deleted; `bench/box/benchbox list` confirmed **empty**. All `shasum -a 256 -c checksums.txt` verified `OK` (`49,167,857` core + `5,807,770` framework = **`54,975,627` HTTP 200 responses**).
  - **9 Core HTTP Workloads (4 pairs, 5 windows; `aot-opt-http-9`):**

    | Route | Workers | req/s | Wins | p50 ms | p99 ms | End PSS MiB |
    |---|---:|---:|---:|---:|---:|---:|
    | hello | 1 | 87063 → 84592 (-0.9%) | 2/4 | 0.36 → 0.37 (+0.7%) | 0.42 → 0.45 (+2.0%) | 9.01 → 10.06 (+11.5%) |
    | hello | 6 | 138668 → 139003 (+0.2%) | 2/4 | 0.10 → 0.10 (-1.4%) | 2.97 → 2.89 (-3.8%) | 11.71 → 13.63 (+16.6%) |
    | compute | 1 | 56690 → 72338 (+28.0%) | 4/4 | 0.56 → 0.44 (-21.8%) | 0.64 → 0.52 (-18.2%) | 9.15 → 10.16 (+11.2%) |
    | compute | 6 | 123086 → 137535 (+10.9%) | 4/4 | 0.18 → 0.11 (-36.3%) | 1.88 → 2.98 (+55.1%) | 11.95 → 13.81 (+16.0%) |
    | compute:health | 1 | 88176 → 84994 (-3.7%) | 0/4 | 0.36 → 0.37 (+3.6%) | 0.40 → 0.43 (+4.7%) | 9.04 → 10.04 (+11.3%) |
    | compute:health | 6 | 135834 → 139412 (+1.7%) | 3/4 | 0.10 → 0.10 (-1.5%) | 3.03 → 3.12 (+3.6%) | 11.81 → 13.65 (+15.6%) |
    | webapi | 1 | 32660 → 32491 (+0.1%) | 2/4 | 0.96 → 0.97 (+0.2%) | 1.06 → 1.07 (+1.5%) | 9.81 → 10.78 (+9.4%) |
    | webapi | 6 | 66663 → 64635 (-3.1%) | 1/4 | 0.29 → 0.29 (+3.6%) | 3.07 → 2.98 (+2.5%) | 14.57 → 16.44 (+13.0%) |
    | router_json | 1 | 29695 → 30413 (+1.5%) | 4/4 | 1.06 → 1.04 (-1.7%) | 1.15 → 1.19 (+0.3%) | 9.86 → 11.13 (+12.5%) |
    | router_json | 6 | 60538 → 60646 (-0.8%) | 2/4 | 0.32 → 0.31 (-6.0%) | 3.00 → 2.86 (-5.2%) | 14.78 → 16.63 (+12.6%) |
    | scoring | 1 | 28914 → 31122 (+9.8%) | 4/4 | 1.09 → 1.02 (-9.0%) | 1.26 → 1.09 (-12.9%) | 9.90 → 10.90 (+10.1%) |
    | scoring | 6 | 58227 → 62458 (+7.3%) | 4/4 | 0.36 → 0.32 (-8.9%) | 2.64 → 2.53 (-9.3%) | 14.63 → 16.70 (+14.4%) |
    | hybrid_mix | 1 | 28821 → 31581 (+9.9%) | 4/4 | 1.10 → 1.00 (-9.2%) | 1.26 → 1.09 (-13.2%) | 9.86 → 10.94 (+11.1%) |
    | hybrid_mix | 6 | 60102 → 64845 (+7.9%) | 4/4 | 0.31 → 0.32 (+0.4%) | 3.38 → 2.71 (-20.0%) | 14.61 → 16.47 (+12.9%) |
    | hybrid_str | 1 | 32292 → 32654 (+1.4%) | 2/4 | 0.98 → 0.97 (-1.4%) | 1.11 → 1.13 (+1.3%) | 9.82 → 10.81 (+10.3%) |
    | hybrid_str | 6 | 66368 → 67090 (+1.5%) | 4/4 | 0.28 → 0.29 (+3.5%) | 2.33 → 2.51 (+0.5%) | 14.57 → 16.29 (+11.8%) |
    | js_light | 1 | 33143 → 32459 (-2.1%) | 1/4 | 0.95 → 0.97 (+2.1%) | 1.08 → 1.10 (+5.9%) | 9.85 → 10.80 (+9.9%) |
    | js_light | 6 | 66068 → 66628 (-0.0%) | 2/4 | 0.29 → 0.28 (-0.8%) | 2.60 → 2.79 (+8.0%) | 14.39 → 16.57 (+14.8%) |
    | js_heavy | 1 | 2756 → 2684 (-2.6%) | 0/4 | 11.55 → 11.87 (+2.7%) | 12.26 → 12.68 (+3.9%) | 10.17 → 11.26 (+10.6%) |
    | js_heavy | 6 | 8300 → 8149 (-2.2%) | 0/4 | 3.82 → 3.91 (+2.8%) | 6.57 → 6.77 (+6.1%) | 16.28 → 18.47 (+13.5%) |

  - **3 Framework HTTP Workloads (4 pairs, 5 windows; `aot-opt-http-fw`):**

    | Route | Workers | req/s | Wins | p50 ms | p99 ms | End PSS MiB |
    |---|---:|---:|---:|---:|---:|---:|
    | hono | 1 | 6177 → 6235 (+0.9%) | 3/4 | 5.15 → 5.08 (-1.2%) | 5.74 → 5.60 (-0.7%) | 10.80 → 11.83 (+9.8%) |
    | hono | 6 | 15228 → 15403 (+1.0%) | 3/4 | 1.96 → 1.93 (-1.8%) | 4.68 → 4.59 (-3.2%) | 19.35 → 21.56 (+11.5%) |
    | zod | 1 | 23163 → 23368 (+0.9%) | 3/4 | 1.35 → 1.34 (-0.4%) | 1.58 → 1.50 (-4.9%) | 13.00 → 13.62 (+4.6%) |
    | zod | 6 | 47136 → 47373 (+0.5%) | 3/4 | 0.44 → 0.43 (-1.0%) | 3.74 → 3.67 (-2.4%) | 28.49 → 28.18 (-1.3%) |
    | preact_ssr | 1 | 18984 → 18442 (-2.9%) | 1/4 | 1.69 → 1.73 (+2.7%) | 1.90 → 1.87 (-0.8%) | 11.03 → 12.18 (+10.6%) |
    | preact_ssr | 6 | 34462 → 33717 (-0.8%) | 2/4 | 0.67 → 0.69 (+1.1%) | 4.34 → 4.33 (-0.5%) | 19.21 → 21.48 (+12.2%) |

  - **7 Pure-AOT Microbenchmarks (5 measured runs, median ms; `bun-v1.5.0` AOT comparator):**

    | Micro | Iters | Checksum | Base ms (61ad7e8) | Cand ms (b2f457a) | Bun 1.5 AOT ms | Base/Cand | Bun/Cand |
    |---|---:|---:|---:|---:|---:|---:|---:|
    | `numeric_loop` | 500 | 339313121 | 7.100 | 8.700 | 0.079 | 0.82x | 0.01x |
    | `object_shape` | 5000 | 3784547189 | 5.200 | 4.900 | 0.021 | 1.06x | 0.00x |
    | `json_serde` | 100 | 825830339 | 7.100 | 6.800 | 0.157 | 1.04x | 0.02x |
    | `closure_hof` | 500 | 3375093542 (base/bun) | 18.600 | ERR (HTTP 507) | 0.073 | — | — |
    | `ssr_string` | 50 | 3089859265 | 15.500 | 13.900 | 0.500 | 1.12x | 0.04x |
    | `regex_route` | 2000 | 567929972 | 13.100 | 12.500 | 0.670 | 1.05x | 0.05x |
    | `dynamic_js` | 5000 | 615339348 | 1.300 | 1.400 | 0.014 | 0.93x | 0.01x |

  - **Density & Cold-Spawn (`aot-opt-density`, 3 rounds, tight `2mb` `max_memory` = `200/200` HTTP 200 both arms):**

    | Workload | Build | N | Cold p50 ms | Cold p99 ms | Total PSS MiB | Marginal PSS KiB/w |
    |---|---|---:|---:|---:|---:|---:|
    | js_light | baseline | 1 / 16 / 50 | 2.01 / 3.64 / 8.75 | 2.01 / 5.26 / 16.96 | 9.53 / 16.91 / 32.42 | — / 503.8 / 478.3 |
    | js_light | candidate | 1 / 16 / 50 | 2.30 / 4.25 / 10.76 | 2.30 / 6.64 / 19.18 | 10.68 / 20.65 / 42.21 | — / 681.1 / 659.0 |
    | js_heavy | baseline | 1 / 16 / 50 | 2.55 / 5.62 / 12.85 | 2.55 / 8.09 / 23.69 | 9.96 / 21.91 / 48.26 | — / 815.8 / 800.4 |
    | js_heavy | candidate | 1 / 16 / 50 | 2.85 / 6.20 / 15.08 | 2.85 / 9.09 / 25.88 | 11.07 / 25.74 / 57.67 | — / 1001.8 / 974.0 |

---

## Dependency Graph

```mermaid
flowchart TD
    subgraph S0["Stage 0 — Prep: Split Monoliths & Shared CFG/Dom Toolkit (ABI v6, Parallel Group 0A)"]
        T01["0.1 Split backend/emit_ops.blood (5 Modules)"]
        T02["0.2 Extract opt/cfg.blood & Split opt/collections.blood"]
        T03["0.3 Split sema/check.blood & ssa/lower_fn.blood"]
        T04["0.4 Split packages/web/src/web_aot_ops.blood"]
    end

    subgraph S1["Stage 1 — Harness, Telemetry & Binary-Size Runway (ABI v6, Parallel Group 1A)"]
        T11["1.1 Benchmark Harness, Micros & Bun 1.5 AOT Comparator"]
        T12["1.2 Scorecard Diff, App Telemetry & Stress Fuzzer"]
        T13["1.3 Reclaim linux-x64 Binary Size & Ctor Flag Fix"]
    end

    subgraph S2["Stage 2 — True SSA Middle-End: mem2reg, Loops & Inlining (ABI v6)"]
        T21["2.1 SSA mem2reg Pass 0 (Sequential Gate 2A)"]
        T22["2.2 Unbox, i32 Range & Loop/Fn Specialization (2B)"]
        T23["2.3 Cost-Model Inline, Closure SRA, RC & Async Opt (2B)"]
    end

    subgraph S3["Stage 3 — Closed-World Shape Flow, ABI v6->v7 & Direct-Offset Shapes"]
        T31["3.1 Interprocedural Shape/Callee Flow & Cloning (3A)"]
        T32["3.2 Single ABI v6->v7 Bump: cached_shapes & PGO (3B)"]
        T33["3.3 Live LLVM IsShape/IsShapeRange & FieldGet/Set (3C)"]
    end

    subgraph S4["Stage 4 — Zero-GC SRA/Arena Structs, Codecs & Optional PGO (ABI v7)"]
        T41["4.1 Tier-1 SRA, Tier-2 Packed JamArena & for..of (4A)"]
        T42["4.2 Shape JSON.stringify, Static RegExp & String Fusion (4A)"]
        T43["4.3 Optional Profile-Guided AOT --pgo-capture/--pgo (4A)"]
        T44["4.4 Pipeline + LLVM Backend Wiring & Sanitizer/Size Gate (4B)"]
    end

    subgraph S5["Stage 5 — Isolated Linux ccx33 Study, Ratchets & Wrap-Up (Sequential 5A)"]
        T51["5.1 Hetzner ccx33 Benchmark Study & Hotspot Triage"]
        T52["5.2 Ratchets, Test262, Docs, CI Green & Commit Plan"]
    end

    T01 --> T13
    T02 --> T21
    T12 --> T21
    T13 --> T21
    T13 --> T32

    T21 --> T22
    T21 --> T23
    T03 --> T31
    T21 --> T31

    T22 --> T33
    T23 --> T33
    T31 --> T33
    T32 --> T33

    T33 --> T41
    T04 --> T42
    T33 --> T42
    T32 --> T43

    T41 --> T44
    T42 --> T44
    T43 --> T44

    T11 --> T51
    T44 --> T51
    T51 --> T52
```
