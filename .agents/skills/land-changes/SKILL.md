---
name: land-changes
description: Verify locally, run a multi-angle independent adversarial audit (at least two subagents), push directly to `main` (default), or open/merge a PR when requested or required, and clean up any temporary worktree. Use when finishing a feature, fix, WPT suite, AOT increment, or docs change that is ready to land.
---

# Land Changes

## Overview

End-to-end procedure for verifying, adversarially reviewing, and landing a change cleanly on `main`. Pushing directly to `main` is the default workflow; local verification gates and independent adversarial review are the primary safety net, while CI verifies `main`, automated Release PRs, and external contributor PRs.

## When to Use

- Whenever a change is ready to be verified, audited, and pushed to `main` (or opened/merged as a PR when external, a Release PR, or explicitly requested).
- At the end of every `/goal` loop increment (land one focused change per increment rather than batching unrelated work).

## Step 1 — Scope & Companion Checks

1. **Choose checkout style:**
   - For straightforward single-stream changes, you may work directly on `main` in the primary repository checkout.
   - For parallel sessions, multi-agent work, or longer experiments, work in an isolated sibling worktree (`../jam-<topic>`) branched off `origin/main` so concurrent work does not collide, and run `python3 scripts/worktree_setup.py` immediately after creating it (links pinned `.cache/wpt` and installs pnpm workspace deps). See [parallel-swarm](../parallel-swarm/SKILL.md) for wave-batch landing, hotspot ownership, and cross-stage pipelining.
2. **One focused change per increment (or cohesive wave batch):** Keep each commit scoped to a single feature, bug fix, WPT suite, or AOT compiler step. For multi-agent parallel waves, 2–4 cohesive same-wave commits may be integrated onto one wave integration branch (preserving clean per-task commits) to run a single `make verify-full` and combined adversarial audit instead of serializing full verification per commit.
3. **Apply companion skills when user-facing:**
   - Run `make-changes` (`.agents/skills/make-changes/SKILL.md`) to add/update `.changes/[major|minor|patch].<short-description>.md` for user-facing changes (skip for internal refactors, test-only, CI, or agent-skill changes).
   - Run `update-docs` (`.agents/skills/update-docs/SKILL.md`) to update affected docs, examples, and Appendices A/B in the same change.

## Step 2 — Comprehensive Local Mechanical Gates (Required Before Pushing)

Because the main workflow pushes directly to `main` without waiting on PR CI, local gates are the primary safety net. Run `git fetch origin --prune` first so monotonic ratchet checks compare against the latest `origin/main`, and run `make gen-builtins` if `packages/web/builtins/` sources or `manifest.json` changed:

- **All non-docs changes (unconditional):** You **MUST** run `make verify-full` cleanly after your final edit before pushing. It runs the full suite sequentially (safe under `make -j`): `python3 tests/harness/run_tests.py --preflight`, `check_ratchets.py --monotonic-only --base origin/main`, `make changes-validate`, `make test`, `make check-ratchets`, `make test-san`, `make test-apps`, `make package`, and `make check-size`. Do not substitute `make verify` or partial targets as the final pre-push gate (use `make verify` only for fast inner-loop checks while iterating).
- **Strictly docs-only changes** (every modified, deleted, renamed — both old and new paths — and untracked new file matches the `ci.yml` docs-only allowlist and `README.md`, `ROADMAP.md`, `LICENSE`, and `THIRD-PARTY-NOTICES.md` remain present): run `make changes-validate` (if `.changes/` changed) and verify relative links and references.

Never suppress warnings, add `xfail`/`skip` entries for regressions, downgrade AOT tiers, or loosen any ceiling/floor to make a gate pass.

## Step 3 — Multi-Angle Independent Adversarial Audit (Required: ≥ 2 Subagents)

Before pushing to `main` (or opening/merging a PR), launch **at least two independent, read-only `research` subagents in parallel** with fresh contexts (do not reuse the author context) to audit `git diff origin/main` **plus** `git status --short` (reading any untracked new files directly so nothing is missed before committing). Give each subagent an explicit **adversarial mandate**: actively try to break the code, find bugs, bypass invariants, and report concrete file paths, line numbers, reproduction scenarios, and recommended fixes.

Pick **two non-overlapping angles by default** (folding hygiene/ratchets into A/B); add the **third** auditor only for cross-cutting changes touching C/FFI, sandbox, and CI/ratchets simultaneously. Instruct every auditor to return a concise structured report (`<= 15 lines` when clean, citing concrete file:line evidence for defects):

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
- Re-run `make verify-full` after fixes on any non-docs change (or the docs-only checks for strictly docs-only changes).
- If fixes involved substantial logic or architectural changes, message the **existing** auditor via `send_message` for a focused re-check rather than spawning fresh 3rd/4th re-audit subagents. For tiny mechanical fixes, verify directly with the relevant test/gate.

## Step 4 — Human-Approval Boundary

### Must stop and ask the user before pushing to `main` (or merging a PR)
Pause after local verification and adversarial review and ask the user to review/approve if the change:
- Modifies guardrail or ratchet scripts (`scripts/check_*.py`), CI/release workflows (`.github/`), or `AGENTS.md`.
- Modifies sandbox or seccomp code (`sandbox_*.c`, `seccomp_bpf.c`).
- Adds a new C/H file or a new external dependency.
- Changes any ratchet ceiling/floor downward/upward for a reset or intentional trade-off.
- Introduces a new workflow skill or repository-wide convention (unless the user explicitly instructed to push/merge it).

### Direct push allowed
Routine changes strictly inside established boundaries (e.g., incremental Web API suites, AOT compiler improvements that only tighten ratchets, bug fixes, or docs updates) may be pushed directly to `main` once authorized by the user or `/goal` loop, **only after**:
1. `make verify-full` passed cleanly after the final edit (or the docs-only checks for strictly docs-only changes).
2. At least two independent adversarial subagents audited the diff and all real findings are fixed.
3. The branch is cleanly rebased onto `origin/main` with no conflicts.

## Step 5 — Sync & Push Directly to `main` (Default Path)

Write concise, descriptive commit messages with zero AI/agent attribution. Never force-push `main`.

### When working directly on `main`
```sh
git fetch origin --prune && git rebase origin/main
# For non-interactive conflict continuation, use: GIT_EDITOR=true git rebase --continue
# If upstream moved (or conflicts were resolved) and this is a non-docs change, re-run make gen-builtins (if builtins changed) and make verify-full
git push origin main
```

### When working in a sibling worktree (`../jam-<topic>`)
```sh
git fetch origin --prune && git rebase origin/main
# For non-interactive conflict continuation, use: GIT_EDITOR=true git rebase --continue
# If upstream moved (or conflicts were resolved) and this is a non-docs change, re-run make gen-builtins (if builtins changed) and make verify-full
git push origin HEAD:main
git -C <main-repo-dir> fetch origin --prune
git -C <main-repo-dir> pull --ff-only origin main
git -C <main-repo-dir> worktree remove ../jam-<topic>
git -C <main-repo-dir> branch -D <topic>
```

Confirm `<main-repo-dir>` is clean on `main` and matches `origin/main` (note any pre-existing untracked files without touching them).

**Post-push CI:** CI runs asynchronously on `main` after pushing. Routine pushes do not need to block waiting on CI, **but** if `main` CI turns red, fixing or reverting the offending commit is top priority. Before merging a Release PR, confirm both `main` CI and the Release PR's `CI Gate` are green.

Note the pushed commit SHA, ratchet deltas, and a concise summary of what the adversarial auditors caught and fixed.

## Step 6 — Pull Request Path (External Contributors, Release PRs, or Explicitly Requested PRs)

Use a PR when contributing from a fork/external account (enforced by GitHub's `Protect main` ruleset), for the automated Release PR (`release-pr/main` → `main`), or when the user explicitly requests a PR:

```sh
git fetch origin --prune && git rebase origin/main
# For non-interactive conflict continuation, use: GIT_EDITOR=true git rebase --continue
# If upstream moved (or conflicts were resolved) and this is a non-docs change, re-run make gen-builtins (if builtins changed) and make verify-full
git push -u origin <topic>   # or --force-with-lease after rebasing
gh pr create --base main --title "<concise title>" --body "<summary, ratchet/LOC deltas, adversarial audit summary, verification output>"
gh pr checks <pr> --watch
```

On CI failure, inspect logs with `gh run view <run-id> --log-failed`, fix the root cause (never skip tests or weaken ratchets), re-run `make verify-full` on any non-docs change (or the docs-only checks for strictly docs-only changes), and push. If the same CI failure repeats twice or appears flaky/environmental, stop and report to the user.

Once authorized to merge and `CI Gate` is green:

```sh
gh pr merge <pr> --squash --delete-branch
git -C <main-repo-dir> fetch origin --prune
git -C <main-repo-dir> pull --ff-only origin main
# If using a sibling worktree:
git -C <main-repo-dir> worktree remove ../jam-<topic>
git -C <main-repo-dir> branch -D <topic>
```
