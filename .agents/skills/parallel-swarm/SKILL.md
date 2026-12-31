---
name: parallel-swarm
description: Coordinate multi-agent parallel development in isolated sibling git worktrees using wave-batch landing, fast worktree bootstrapping, right-sized 2-auditor reviews, cross-stage pipelining, early binary-size hygiene, and high-signal main-thread progress updates. Use when executing multi-task checklists, running parallel subagents, or landing a wave of changes onto `main`.
---

# Parallel Swarm & Worktree Workflow

Playbook for running fast, conflict-free parallel subagents across isolated sibling `git worktree`s without sacrificing `AGENTS.md` guardrails, proportional adversarial review, or scoped verification backed by CI.

## 1. Bootstrap Worktrees Only When Needed

Fresh sibling worktrees do **not** inherit `.cache/wpt` or pnpm `node_modules/`. Bootstrap after `git worktree add` when the worktree will run WPT or `make test-apps` (use `--no-pnpm` when only WPT fixtures are needed):

```sh
git fetch origin --prune
git worktree add --no-track -b <topic> ../jam-<topic> origin/main
cd ../jam-<topic>
python3 scripts/worktree_setup.py
# Or for faster WPT-only bootstrap without pnpm install:
# python3 scripts/worktree_setup.py --no-pnpm
```

`scripts/worktree_setup.py`:
- Symlinks `.cache/wpt` to an existing sibling worktree already at the pinned `WPT_REV` (falling back to `scripts/setup_wpt.py` if none exists).
- Runs `pnpm install --frozen-lockfile --ignore-scripts` when `tests/apps/` dependencies are missing.
- Supports `--check` for read-only verification and `--no-pnpm` when only WPT fixtures are needed.

**Shared-checkout hygiene:**
- If a task modifies `scripts/setup_wpt.py` (for example, adding sparse-checkout paths), unlink `.cache/wpt` inside the task worktree before testing `make wpt-fixtures` so you do not mutate the shared checkout unexpectedly — or explicitly verify `git -C <main-repo-dir> status --short` afterwards.
- When fast-forwarding the primary checkout alongside concurrent sessions, always use `git -C <main-repo-dir> pull --ff-only origin main` (never `git checkout --` or `git reset`) and leave unrelated dirty/untracked files or sibling roadmaps untouched.

If you manually run the optional `make verify-full` CI mirror, it runs `python3 tests/harness/run_tests.py --preflight` first so missing worktree dependencies fail in milliseconds.

## 2. Wave-Batch Landing (Coordinator-as-Router, Two-Stage Verification & Warm Reuse)

Running full-workspace suites serially for every single task slows parallel work down and creates cascading rebases. Use scoped verification locally and let CI run the full parallel matrix (cross-platform tests, full sanitizers, E2E apps, and release packaging):

1. **Keep the coordinator read-light (orchestrator, not fixer):** Do not read multi-thousand-line source files (`emit_ops.blood`, `quickjs.c`, `http_host.blood`, etc.) or hand-edit multi-file audit fixes inside the coordinator thread — that bloats coordinator context (300K–500K+ tokens), slows every turn, and burns review checkpoints. Route audit defects and test failures back to the **original worker subagent** via `send_message` (which already holds the relevant files in context and has a warm build cache), have it fix, verify, and commit, then re-cherry-pick.
2. **Inside each worker worktree:** Run fast, scoped checks for the changed area (`make test-pkg PKG="<changed-pkg>"`, plus `make aot-conformance` / filtered `make wpt`, `make check-c` + `make test-pkg-san PKG="jam_runtime"` if C/FFI touched, or `make check-builtins` if builtins touched). Note that `blood test -k <substr>` filters **test titles**, not filenames — confirm `executed > 0` so a mismatched filter never produces a silent false green.
3. **Linux-vs-macOS CI parity checks (runtime/FFI/test tasks):** Local macOS runs do not catch LeakSanitizer (Linux ASan), Linux `seccomp-bpf`, or Linux `epoll` loopback accept ordering. Ensure every test helper constructing `HostServer`/`HostEgressMgr`/`SSL_CTX`/FDs calls shutdown/free on all paths (including pre-reset dummy structs), never call `worker_rt_open`/seccomp-installing entrypoints in-process in tests (spawn via `zygote_start()`/`spawn_verified_worker()`), and never reuse one listening socket across mixed aborted-HTTP and HTTPS subtests without draining or isolating listeners.
4. **Reuse a warm worker worktree for wave integration:** Rather than creating a brand-new cold `../jam-*-wave-*` worktree every wave (which rebuilds `.cache/jam-gen-builtins`, `.cache/jam-aot-conformance`, `.cache/jam-wpt`, and `./jam` from scratch), integrate the wave on a branch inside the largest/heaviest worker's existing worktree so `.cache/` stays warm. Cherry-pick 2–4 cohesive same-wave commits onto that branch (preserving clean per-task commits).
5. **Two-stage fail-fast verification gate:** Never chain `blood check` / unit tests with heavy gates (`make test-pkg-san`, `make aot-conformance`, `make test-apps`, `make package && make check-size`) in one monolithic `&&` command after edits:
   - **Stage 1 (fast fail, seconds):** Run `blood check <changed-pkgs>` + targeted `make test-pkg PKG="<pkg>" TEST_ARGS="-k <changed>"` (plus `make check-c` if C changed or `make gen-builtins && make check-builtins` if builtins changed). Fix compile/test errors before moving on.
   - **Stage 2 (heavy gates):** Only once Stage 1 is green, run full affected `make test-pkg`, `make test-pkg-san PKG="jam_runtime"` (if C/FFI touched), `make aot-conformance` / filtered `make wpt`, `python3 scripts/check_ratchets.py --monotonic-only --base origin/main`, and (only at designated cutover gates) `make test-apps` / `make package && make check-size`. Leave unrelated full-matrix suites to CI.
6. **Serialize ratchet bumps:** Parallel worktrees may add new test cases freely, but bump `tools/aot_conformance/ratchet.json` and `tools/wpt/ratchet.json` floors **once** on the wave integration branch to avoid guaranteed merge conflicts.
7. **Rebase non-interactively:** Always pass `GIT_EDITOR=true git rebase --continue` so git never hangs waiting for an editor.

## 3. Right-Sized Adversarial Audits & Context Hygiene

- **Scale audits to risk** (matching [land-changes](../land-changes/SKILL.md)):
  - **Docs-only, skill-only, `.changes/`-only, or trivial mechanical fixes:** skip subagent audit; self-review the diff and links directly.
  - **Small, focused single-package code changes** (pure Blood/TS, no C/FFI, sandbox, ABI, or ratchet/CI edits): **1 focused** read-only `research` auditor.
  - **Wave batches or non-trivial/high-risk changes** (cross-cutting, C/FFI, sandbox, ABI, ratchet/CI): **2 independent** read-only `research` auditors:
    - **Auditor A (Systems / Memory Safety / ABI / Binary Size):** refcounts, overflows, bounds, `_Static_assert` ABI locks, C boundary hygiene (exercising caution so C does not balloon into Blood/TS territory), cross-platform binary size.
    - **Auditor B (Correctness / Spec / Primordials / Ratchet & Repo Hygiene):** edge cases (`NaN`, `-0`, lone surrogates, OOM), primordial tampering & isolation, ratchet monotonicity, stale refs, docs/`.changes/`.
  - Reserve a **3rd auditor** only for cross-cutting changes touching C/FFI + sandbox + CI/ratchets simultaneously.
- **Audit early instead of waiting for the slowest straggler:** When a wave has uneven task sizes, launch read-only auditors against finished workers *immediately* while slower stragglers are still running, and route any findings back to the owning worker via `send_message`. That overlaps audit/fix cycles with straggler execution and leaves only a quick delta check at final wave integration.
- **Include a short pre-commit soundness checklist in worker briefs:** Front-load recurring defect classes (exception checks after throwing host ops, `INT_MAX` immortal refcount guards, `class_id` + `proto_epoch` guards on JS fast paths, `JAM_DEOPT_SENTINEL` sanitization, Linux LSan free-on-all-paths) so fewer defects survive to integration.
- **Reuse auditors for minor follow-ups:** After fixing small findings, verify mechanically or message the **existing** auditor via `send_message`. Do **not** spawn fresh 3rd/4th re-audit subagents for trivial edits.
- **Terse subagent reply contract (`<= 15` lines):** Ask every worker and auditor to return only: `status`, `commit SHA`, `diff stat`, `checks & bin/jam size`, and `blockers`.
- **Keep coordinator context lean (`< 200K` tokens):** Never dump large source files into the coordinator thread; run `/compact` at wave/stage boundaries (after landing a wave and updating the task board) before context bloat slows every turn.

## 4. Cross-Stage Pipelining, Task Sizing & Shared-File Ownership

- **Right-size tasks to avoid stragglers:** Aim for ~5–8 minute worker slices; split monolithic backend or runtime cutovers into disjoint slices whenever possible so one mega-task does not stall the entire wave.
- **Pipeline disjoint next-stage work aggressively:** Launch next-stage tasks (greenfield modules or disjoint file scopes) *while* the current wave is auditing/verifying rather than waiting for push and worktree cleanup.
- **Assign hotspot ownership upfront:** Before spawning parallel workers, explicitly call out shared files (`packages/compiler/src/llvm/emit.blood`, `packages/runtime/c/aot_abi.{h,c}`, `tools/aot_conformance/manifest.json`) and assign non-overlapping functions or serialize conflicting tasks.
- **Consolidate breaking ABI bumps:** Batch all `JAM_AOT_ABI_VERSION` layout changes into **one** sequential gate rather than bumping the ABI repeatedly across parallel branches.

## 5. Cross-Platform Binary-Size Vigilance & Blood Codegen Idiom

- **Release targets have different link curves (`linux-x64` / `linux-arm64` dynamic vs. `darwin-arm64` static `libssl.a`).** `scripts/check_binary_size.py` checks per-target caps in `scripts/binary_size_budgets.json` and emits a non-fatal `NOTE:` when `bin/jam` or the release archive reaches `>= 95%` of budget. Treat `>= 95%` local usage or `> +150 KB` wave growth as an early warning to inspect before CI fails.
- **Watch deferred reachability:** Linking a new library or module only reveals its true binary-size impact on the **first stage that makes it reachable from `packages/cli/src/main.blood`** (dead-code elimination hides most of the growth during earlier shim-only stages). Pre-authorize expected `scripts/binary_size_budgets.json` updates at the dependency approval gate, apply them once at the reachability stage, and refine after Linux CI reports actual numbers.
- **Run `make package && make check-size` as a targeted check only** for heavy compiler/web cutover branches or packaging changes where binary size is at risk (leave routine size verification to CI).
- **Prefer compact non-interpolating Blood helpers in emitters:** Repeated string-interpolated `out.push("...${x}...")` calls inside `packages/compiler/src/llvm/` and `packages/web/src/` bloat generated native code heavily (deduplicating into compact `ir_*` helpers in `44dd7f5` trimmed hundreds of KB on `darwin-arm64`).
- **Refactor in place on cutovers:** Never leave a duplicate parallel IR/lowerer side-by-side when cutting over — delete superseded code in the same wave so release size stays within budget.

## 6. Async CI Monitoring & Temporary Task Boards

- **Do not block the critical path on known-flaky runner logs:** Monitor `gh run` asynchronously after pushing using untruncated JSON IDs from the primary checkout:
  ```sh
  gh run list --workflow CI --branch main --limit 5 --json databaseId,headSha,status,conclusion
  ```
  Keep dispatching unblocked worktrees unless a *real* regression breaks `main`. Fixing a broken `main` remains top priority — spawn a dedicated, focused 1-shot worker subagent to diagnose and fix red `origin/main` CI jobs (especially Linux-only failures) rather than reading logs and patching files inside the coordinator thread.
- **Canonical numbered roadmap:** For large multi-wave runs, keep one canonical numbered roadmap under `plans/NNN-<topic-slug>.md` (created via `.agents/skills/make-plans/SKILL.md`) with `[ ]` (open), `[~]` (claimed), `[x]` (landed with SHA), and `[!]` (blocked) states. Keep it untracked while active during parallel waves so sibling worktrees and `git pull --ff-only origin main` do not collide; if subagents are sandboxed to their worktrees, the coordinator updates it immediately on dispatch and landing. Once every task is `[x]` and `origin/main` CI is verified, finalize it in place and commit it to `plans/` on `main` as a permanent historical log for future agents (if `CI Gate` is red solely due to a verified pre-existing/unrelated failure on `main`, note the exact failing job(s) in the wrap-up summary).

## 7. High-Signal Progress Updates in the Main Thread

Treat messages posted to the user in the main thread as a **concise, human-readable progress feed** — not a raw log of shell plumbing, waiting loops, or verification boilerplate.

- **Post regular milestone updates on meaningful outcomes:** Share a short, scannable update (3–6 plain-language bullets) whenever something genuinely worth seeing happens:
  - **A wave or stage lands on `main`:** summarize what actually shipped in plain terms, overall progress (e.g., `14/20 tasks`), and what the next wave is tackling.
  - **Notable wins or measurable results:** highlight concrete numbers when they move (benchmark/throughput gains, AOT specialization/scorecard jumps, WPT/conformance wins, binary-size reductions, C LOC reclaimed, or PSS/cold-start metrics).
  - **Real catches & course corrections:** call out interesting bugs caught by adversarial auditors or CI, non-obvious root causes, or material plan/design pivots.
- **Cut repetitive plumbing noise:** Avoid filling the main thread with "still waiting on worker X/Y", raw test-command listings, cherry-pick/rebase play-by-play, or routine per-worker check-ins that carry no new user-facing insight. Use `update_focus` / `update_steps` for live background status, and if an interim turn has no milestone yet, keep the reply to a single brief sentence at most.
