---
name: land-pr
description: Verify, run a multi-angle independent adversarial audit (at least two subagents), open a PR, pass CI Gate, and cleanly land and clean up a worktree branch on `main`. Use when finishing a feature, fix, WPT suite, AOT increment, or docs change that is ready to review and merge.
---

# Land PR

## Overview

End-to-end procedure for getting a change reviewed and landed cleanly on `main` without bypassing guardrails, skipping adversarial review, or leaving stale worktrees behind.

## When to Use

- Whenever a branch is ready to be verified, reviewed, opened as a PR, and merged onto `main`.
- At the end of every `/goal` loop increment (land one focused PR per increment rather than batching unrelated work).

## Step 1 — Scope & Companion Checks

1. **Confirm isolated sibling worktree:** All edits, builds, tests, commits, and pushes must happen inside `../jam-<topic>` branched off `origin/main` — never in the main repository checkout (`<main-repo-dir>`), which stays clean on `main`.
2. **One focused PR per increment:** Keep each PR scoped to a single feature, bug fix, WPT suite, or AOT compiler step. Split unrelated changes into separate PRs.
3. **Apply companion skills when user-facing:**
   - Run `make-changes` (`.agents/skills/make-changes/SKILL.md`) to add/update `.changes/[major|minor|patch].<short-description>.md` for user-facing changes (skip for internal refactors, test-only, CI, or agent-skill changes).
   - Run `update-docs` (`.agents/skills/update-docs/SKILL.md`) to update affected docs, examples, and Appendices A/B in the same PR.

## Step 2 — Local Mechanical Gates

Run every applicable gate locally before requesting review:

- `make check-c` — strict C allowlist, total/per-file LOC caps, `-Werror`, `nm -u`, and `clang --analyze`
- `make gen-builtins && make check-builtins` — when built-in TS/JS sources or `manifest.json` changed
- `make check` and `make lint` — zero errors, zero lint findings across workspace packages
- `make test` — full Blood test suite passes with zero failures
- `make check-ratchets` and `python3 scripts/check_ratchets.py --monotonic-only --base origin/main` — when ratchet scripts/manifests are present on the branch
- `make test-san` — `--asan` and `--ubsan` pass (required whenever touching `packages/runtime/c/`, FFI, or LLVM codegen)
- `make test-apps` — when touching bundling, module resolution, runtime globals, or Web APIs exercised by test apps
- `make changes-validate` — when `.changes/` files were added or edited

Never suppress warnings, add `xfail`/`skip` entries for regressions, downgrade AOT tiers, or loosen any ceiling/floor to make a gate pass.

## Step 3 — Multi-Angle Independent Adversarial Audit (Required: ≥ 2 Subagents)

Before opening or merging the PR, launch **at least two independent, read-only `research` subagents in parallel** with fresh contexts (do not reuse the author context) to audit `git diff origin/main`. Give each subagent an explicit **adversarial mandate**: actively try to break the code, find bugs, bypass invariants, and report concrete file paths, line numbers, reproduction scenarios, and recommended fixes.

Pick **at least two non-overlapping angles** matching the diff (use **all three** for cross-cutting PRs touching C/FFI, Blood/built-ins, and CI/ratchets):

### Angle A — Systems, Memory Safety & C/FFI Boundary Auditor
- QuickJS `JSValue` refcount leaks, missing `JS_FreeValue` on error/exception paths, dangling pointers, detached `ArrayBuffer`/`TypedArray` bugs, unchecked `JS_IsException`.
- Integer overflows, signed/unsigned truncation, buffer over-reads/over-writes, empty-slice NULL pointer UB, missing bounds checks.
- ABI layout mismatches against `_Static_assert` locks and unnecessary logic creeping into C instead of Blood or precompiled TS.

### Angle B — Correctness, Edge Cases & Primordial/Isolation Auditor
- Edge-case bugs in Blood codecs/AOT helpers (`NaN`, `-0`, `Infinity`, `INT64_MIN`, huge sizes, lone surrogates, invalid UTF-8/Base64/URLs, malformed input panics).
- Prototype pollution, primordial tampering (`Object.defineProperty`, `Array.prototype`, `String.prototype`, `Promise`, `Uint8Array`, `Error`, `JSON`), internal `ops` leakage to user JS, and handle/arena/heap leaks over repeated requests.
- Exact spec parity against MDN/WPT/QuickJS oracle behavior.

### Angle C — Ratchet Integrity, CI & Repo Hygiene Auditor
- Attempts to bypass or weaken ratchets, `scripts/check_c.py` caps, `scripts/check_ratchets.py --monotonic-only --base`, shallow-checkout `git show` blind spots, or CI job gating.
- Silent test weakening (new `xfail`/`skip` entries, dropped subtests, downgraded AOT tiers, removed assertions, deleted regression tests).
- Stale references to renamed/removed files, unintended deletions, scope creep, and `.changes/` or docs drift.

### Triage & Re-Verification
- Inspect and verify every reported finding directly in the code.
- Fix all real bugs, boundary violations, and ratchet loopholes (never dismiss real defects as "follow-ups" without user approval).
- Re-run affected Step 2 gates after fixes.
- If fixes involved substantial logic or architectural changes, run a quick second audit pass over the updated diff.

## Step 4 — Rebase, Push, Open PR & Watch CI

1. **Sync onto latest `origin/main`:**
   ```sh
   git fetch origin --prune && git rebase origin/main
   ```
   Resolve conflicts cleanly, re-run `make gen-builtins` if `packages/web/builtins/` changed on either side, and re-run affected Step 2 checks.
2. **Commit and push:** Write concise, descriptive commit messages with zero AI/agent attribution. Push with `git push -u origin <topic>` (or `git push --force-with-lease origin <topic>` after rebasing).
3. **Open PR targeting `main`:**
   ```sh
   gh pr create --base main --title "<concise title>" --body "<summary, ratchet/LOC deltas, adversarial audit summary, verification output>"
   ```
4. **Watch CI until completion:**
   ```sh
   gh pr checks <pr> --watch
   ```
5. **On CI failure:** Inspect logs with `gh run view <run-id> --log-failed`, fix the root cause (never skip tests or weaken ratchets), re-verify locally, and push. If the same CI failure repeats twice or appears flaky/environmental, **stop and report to the user** instead of looping.

## Step 5 — Human-Approval Boundary vs. Auto-Merge

### Must stop and ask the user before merging
Pause after CI turns green and ask the user to review/merge if the PR:
- Modifies guardrail or ratchet scripts (`scripts/check_*.py`), CI/release workflows (`.github/`), or `AGENTS.md`.
- Modifies sandbox or seccomp code (`sandbox_*.c`, `seccomp_bpf.c`).
- Adds a new C/H file or a new external dependency.
- Changes any ratchet ceiling/floor downward/upward for a reset or intentional trade-off.
- Introduces a new workflow skill or repository-wide convention (unless the user explicitly instructed to merge it).

### Auto-merge allowed
Routine PRs strictly inside established boundaries (e.g., incremental Web API suites or AOT compiler improvements that only tighten ratchets) may be merged once authorized by the user or `/goal` loop, **only after**:
1. At least two independent adversarial subagents audited the diff and all real findings are fixed.
2. The branch is cleanly rebased onto `origin/main` with no conflicts.
3. `CI Gate` is green across all required checks.

## Step 6 — Squash-Merge, Fast-Forward `main`, and Worktree Cleanup

Once authorized to merge and `CI Gate` is green:

```sh
gh pr merge <pr> --squash --delete-branch
git -C <main-repo-dir> fetch origin --prune
git -C <main-repo-dir> pull --ff-only origin main
git -C <main-repo-dir> worktree remove ../jam-<topic>
git -C <main-repo-dir> branch -D <topic>
```

Confirm `<main-repo-dir>` is clean on `main` and matches `origin/main`. Note the PR URL, merge commit (or open status if awaiting user approval), ratchet deltas, and a concise summary of what the adversarial auditors caught and fixed.
