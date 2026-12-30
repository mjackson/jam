---
name: parallel-swarm
description: Coordinate multi-agent parallel development in isolated sibling git worktrees using wave-batch landing, fast worktree bootstrapping, right-sized 2-auditor reviews, cross-stage pipelining, and early binary-size hygiene. Use when executing multi-task checklists, running parallel subagents, or landing a wave of changes onto `main`.
---

# Parallel Swarm & Worktree Workflow

Playbook for running fast, conflict-free parallel subagents across isolated sibling `git worktree`s without sacrificing `AGENTS.md` guardrails, adversarial review rigor, or `make verify-full`.

## 1. Bootstrap Every Worktree First (Mandatory)

Fresh sibling worktrees do **not** inherit `.cache/wpt` or pnpm `node_modules/`. Always bootstrap immediately after `git worktree add` so `make verify-full` does not fail late at `make test-apps`:

```sh
git fetch origin --prune
git worktree add --no-track -b <topic> ../jam-<topic> origin/main
cd ../jam-<topic>
python3 scripts/worktree_setup.py
```

`scripts/worktree_setup.py`:
- Symlinks `.cache/wpt` to an existing sibling worktree already at the pinned `WPT_REV` (falling back to `scripts/setup_wpt.py` if none exists).
- Runs `pnpm install --frozen-lockfile --ignore-scripts` when `tests/apps/` dependencies are missing.
- Supports `--check` for read-only verification and `--no-pnpm` when only WPT fixtures are needed.

`make verify-full` also runs `python3 tests/harness/run_tests.py --preflight` as its first line so forgotten worktree dependencies fail in milliseconds instead of after ~10 minutes.

## 2. Wave-Batch Landing (Eliminate Serial `verify-full` Cascades)

Running `make verify-full` (~7–10 minutes) serially for every single task turns 15 minutes of parallel coding into 90+ minutes of landing overhead and cascading rebases:

1. **Inside each worker worktree:** Run fast, scoped inner-loop checks (`make check-c`, `make check-builtins`, `blood test <pkg>`, `make aot-conformance`, and `blood test <pkg> --asan` / `--ubsan` for changed packages; `make test-san` runs the full sanitizer set).
2. **At wave integration:** When 2–4 cohesive same-wave tasks finish, cherry-pick/merge them onto **one wave integration branch** (preserving clean per-task commits), run **one** `make verify-full`, and run **one** combined 2-auditor adversarial pass against the wave diff.
3. **Serialize ratchet bumps:** Parallel worktrees may add new test cases freely, but bump `tools/aot_conformance/ratchet.json` and `tools/wpt/ratchet.json` floors **once** on the wave integration branch to avoid guaranteed merge conflicts.
4. **Rebase non-interactively:** Always pass `GIT_EDITOR=true git rebase --continue` so git never hangs waiting for an editor.

## 3. Right-Sized Adversarial Audits & Context Hygiene

- **Default to 2 independent read-only `research` auditors per land batch** (matching [land-changes](../land-changes/SKILL.md)):
  - **Auditor A (Systems / Memory Safety / ABI / Binary Size):** refcounts, overflows, bounds, `_Static_assert` ABI locks, C LOC ceilings, cross-platform binary size.
  - **Auditor B (Correctness / Spec / Primordials / Ratchet & Repo Hygiene):** edge cases (`NaN`, `-0`, lone surrogates, OOM), primordial tampering & isolation, ratchet monotonicity, stale refs, docs/`.changes/`.
  - Reserve a **3rd auditor** only for cross-cutting changes touching C/FFI + sandbox + CI/ratchets simultaneously.
- **Reuse auditors for minor follow-ups:** After fixing small findings, verify mechanically or message the **existing** auditor via `send_message`. Do **not** spawn fresh 3rd/4th re-audit subagents for trivial edits.
- **Terse subagent reply contract (`<= 15` lines):** Ask every worker and auditor to return only: `status`, `commit SHA`, `diff stat`, `checks & bin/jam size`, and `blockers`.
- **Compact at stage boundaries:** Coordinator context bloat (~500K+ tokens) slows every turn. Run `/compact` when switching stages (after landing a wave and updating the task board).

## 4. Cross-Stage Pipelining & Shared-File Ownership

- **Pipeline greenfield work:** Launch next-stage tasks that create brand-new directories/modules with zero file overlap *while* the current wave is queued in `make verify-full`.
- **Assign hotspot ownership upfront:** Before spawning parallel workers, explicitly call out shared files (`packages/compiler/src/llvm/emit.blood`, `packages/runtime/c/aot_abi.{h,c}`, `tools/aot_conformance/manifest.json`) and assign non-overlapping functions or serialize conflicting tasks.
- **Consolidate breaking ABI bumps:** Batch all `JAM_AOT_ABI_VERSION` layout changes into **one** sequential gate rather than bumping the ABI repeatedly across parallel branches.

## 5. Cross-Platform Binary-Size Vigilance & Blood Codegen Idiom

- **`linux-x64` (`7,800,000 B` max) has tighter headroom than `darwin-arm64` (`10,400,000 B` max).** `scripts/check_binary_size.py` emits a non-fatal `NOTE:` when `bin/jam` or the release archive reaches `>= 95%` of budget. Treat `>= 95%` local usage or `> +150 KB` wave growth as an early warning to inspect before CI fails.
- **Run `make package && make check-size` early** inside heavy compiler/web cutover branches rather than discovering a budget overflow at wave end.
- **Prefer compact non-interpolating Blood helpers in emitters:** Repeated string-interpolated `out.push("...${x}...")` calls inside `packages/compiler/src/llvm/` and `packages/web/src/` bloat generated native code heavily (deduplicating into compact `ir_*` helpers in `44dd7f5` trimmed hundreds of KB on `darwin-arm64`).
- **Refactor in place on cutovers:** Never leave a duplicate parallel IR/lowerer side-by-side when cutting over — delete superseded code in the same wave so release size stays within budget.

## 6. Async CI Monitoring & Temporary Task Boards

- **Do not block the critical path on known-flaky runner logs:** Monitor `gh run` asynchronously after pushing; keep dispatching unblocked worktrees unless a *real* regression breaks `main`. Fixing a broken `main` remains top priority.
- **Untracked canonical board:** For large multi-wave runs, keep one untracked task board in the primary repository root (never `git add` or commit it; delete it when every item is complete) with `[ ]` (open), `[~]` (claimed), `[x]` (landed with SHA), and `[!]` (blocked) states. If subagents are sandboxed to their worktrees, the coordinator updates the canonical board immediately on dispatch and landing.
