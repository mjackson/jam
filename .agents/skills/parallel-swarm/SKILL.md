---
name: parallel-swarm
description: Coordinate multi-agent parallel development in isolated sibling git worktrees using wave-batch landing, fast worktree bootstrapping, right-sized 2-auditor reviews, cross-stage pipelining, and early binary-size hygiene. Use when executing multi-task checklists, running parallel subagents, or landing a wave of changes onto `main`.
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

If you manually run the optional `make verify-full` CI mirror, it runs `python3 tests/harness/run_tests.py --preflight` first so missing worktree dependencies fail in milliseconds.

## 2. Wave-Batch Landing (Scoped Verification + CI)

Running full-workspace suites serially for every single task slows parallel work down and creates cascading rebases. Use scoped verification locally and let CI run the full parallel matrix (cross-platform tests, full sanitizers, E2E apps, and release packaging):

1. **Inside each worker worktree:** Run fast, scoped checks for the changed area (`make test-pkg PKG="<changed-pkg>"`, plus `make aot-conformance` / filtered `make wpt`, `make check-c` + `make test-pkg-san PKG="jam_runtime"` if C/FFI touched, or `make check-builtins` if builtins touched).
2. **At wave integration:** When 2–4 cohesive same-wave tasks finish, cherry-pick/merge them onto **one wave integration branch** (preserving clean per-task commits), run **one** scoped wave verification covering all touched areas (`make test-pkg PKG="<changed pkgs>"`, affected conformance suites, `make check-c` + `make test-pkg-san PKG="jam_runtime"` if C/FFI touched, `make check-builtins` if builtins touched, and `python3 scripts/check_ratchets.py --monotonic-only --base origin/main`), and run **one** combined 2-auditor adversarial pass against the wave diff. Leave full `make test-san`, `make test-apps`, and `make package` to CI unless the wave directly touches them.
3. **Serialize ratchet bumps:** Parallel worktrees may add new test cases freely, but bump `tools/aot_conformance/ratchet.json` and `tools/wpt/ratchet.json` floors **once** on the wave integration branch to avoid guaranteed merge conflicts.
4. **Rebase non-interactively:** Always pass `GIT_EDITOR=true git rebase --continue` so git never hangs waiting for an editor.

## 3. Right-Sized Adversarial Audits & Context Hygiene

- **Scale audits to risk** (matching [land-changes](../land-changes/SKILL.md)):
  - **Docs-only, skill-only, `.changes/`-only, or trivial mechanical fixes:** skip subagent audit; self-review the diff and links directly.
  - **Small, focused single-package code changes** (pure Blood/TS, no C/FFI, sandbox, ABI, or ratchet/CI edits): **1 focused** read-only `research` auditor.
  - **Wave batches or non-trivial/high-risk changes** (cross-cutting, C/FFI, sandbox, ABI, ratchet/CI): **2 independent** read-only `research` auditors:
    - **Auditor A (Systems / Memory Safety / ABI / Binary Size):** refcounts, overflows, bounds, `_Static_assert` ABI locks, C LOC ceilings, cross-platform binary size.
    - **Auditor B (Correctness / Spec / Primordials / Ratchet & Repo Hygiene):** edge cases (`NaN`, `-0`, lone surrogates, OOM), primordial tampering & isolation, ratchet monotonicity, stale refs, docs/`.changes/`.
  - Reserve a **3rd auditor** only for cross-cutting changes touching C/FFI + sandbox + CI/ratchets simultaneously.
- **Reuse auditors for minor follow-ups:** After fixing small findings, verify mechanically or message the **existing** auditor via `send_message`. Do **not** spawn fresh 3rd/4th re-audit subagents for trivial edits.
- **Terse subagent reply contract (`<= 15` lines):** Ask every worker and auditor to return only: `status`, `commit SHA`, `diff stat`, `checks & bin/jam size`, and `blockers`.
- **Compact at stage boundaries:** Coordinator context bloat (~500K+ tokens) slows every turn. Run `/compact` when switching stages (after landing a wave and updating the task board).

## 4. Cross-Stage Pipelining & Shared-File Ownership

- **Pipeline greenfield work:** Launch next-stage tasks that create brand-new directories/modules with zero file overlap *while* the current wave runs wave verification / adversarial audit.
- **Assign hotspot ownership upfront:** Before spawning parallel workers, explicitly call out shared files (`packages/compiler/src/llvm/emit.blood`, `packages/runtime/c/aot_abi.{h,c}`, `tools/aot_conformance/manifest.json`) and assign non-overlapping functions or serialize conflicting tasks.
- **Consolidate breaking ABI bumps:** Batch all `JAM_AOT_ABI_VERSION` layout changes into **one** sequential gate rather than bumping the ABI repeatedly across parallel branches.

## 5. Cross-Platform Binary-Size Vigilance & Blood Codegen Idiom

- **`linux-x64` (`7,800,000 B` max) has tighter headroom than `darwin-arm64` (`10,400,000 B` max).** `scripts/check_binary_size.py` emits a non-fatal `NOTE:` when `bin/jam` or the release archive reaches `>= 95%` of budget. Treat `>= 95%` local usage or `> +150 KB` wave growth as an early warning to inspect before CI fails.
- **Run `make package && make check-size` as a targeted check only** for heavy compiler/web cutover branches or packaging changes where binary size is at risk (leave routine size verification to CI).
- **Prefer compact non-interpolating Blood helpers in emitters:** Repeated string-interpolated `out.push("...${x}...")` calls inside `packages/compiler/src/llvm/` and `packages/web/src/` bloat generated native code heavily (deduplicating into compact `ir_*` helpers in `44dd7f5` trimmed hundreds of KB on `darwin-arm64`).
- **Refactor in place on cutovers:** Never leave a duplicate parallel IR/lowerer side-by-side when cutting over — delete superseded code in the same wave so release size stays within budget.

## 6. Async CI Monitoring & Temporary Task Boards

- **Do not block the critical path on known-flaky runner logs:** Monitor `gh run` asynchronously after pushing; keep dispatching unblocked worktrees unless a *real* regression breaks `main`. Fixing a broken `main` remains top priority.
- **Untracked canonical board:** For large multi-wave runs, keep one untracked task board in the primary repository root (never `git add` or commit it; delete it when every item is complete) with `[ ]` (open), `[~]` (claimed), `[x]` (landed with SHA), and `[!]` (blocked) states. If subagents are sandboxed to their worktrees, the coordinator updates the canonical board immediately on dispatch and landing.
