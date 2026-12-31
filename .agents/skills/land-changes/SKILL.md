---
name: land-changes
description: Verify touched code locally, run a proportional adversarial audit when warranted, push directly to `main` (default), or open/merge a PR when requested or required, and clean up any temporary worktree. Use when finishing a feature, fix, WPT suite, AOT increment, or docs change that is ready to land.
---

# Land Changes

## Overview

End-to-end procedure for verifying touched code, running a proportional adversarial review when warranted, and landing a change cleanly on `main`. Pushing directly to `main` is the default workflow; scoped local verification catches regressions in the code you changed while CI runs the full cross-platform matrix, sanitizers, E2E apps, and packaging in parallel on `main`, automated Release PRs, and external contributor PRs.

## When to Use

- Whenever a change is ready to be verified, audited, and pushed to `main` (or opened/merged as a PR when external, a Release PR, or explicitly requested).
- At the end of every `/goal` loop increment (land one focused change per increment rather than batching unrelated work).

## Step 1 — Scope & Companion Checks

1. **Choose checkout style:**
   - For straightforward single-stream changes, you may work directly on `main` in the primary repository checkout.
   - For parallel sessions, multi-agent work, or longer experiments, work in an isolated sibling worktree (`../jam-<topic>`) branched off `origin/main` so concurrent work does not collide, and run `python3 scripts/worktree_setup.py` immediately after creating it (links pinned `.cache/wpt` and installs pnpm workspace deps). See [parallel-swarm](../parallel-swarm/SKILL.md) for wave-batch landing, hotspot ownership, and cross-stage pipelining.
2. **One focused change per increment (or cohesive wave batch):** Keep each commit scoped to a single feature, bug fix, WPT suite, or AOT compiler step. For multi-agent parallel waves, 2–4 cohesive same-wave commits may be integrated onto one wave integration branch (preserving clean per-task commits) to run a single scoped wave verification (affected `make test-pkg`, area conformance suites, monotonic ratchet check) and combined adversarial audit instead of serializing verification per commit.
3. **Apply companion skills when user-facing:**
   - Run `make-changes` (`.agents/skills/make-changes/SKILL.md`) to add/update `.changes/[major|minor|patch].<short-description>.md` for user-facing changes (skip for internal refactors, test-only, CI, or agent-skill changes).
   - Run `update-docs` (`.agents/skills/update-docs/SKILL.md`) to update affected docs, examples, and Appendices A/B in the same change.

## Step 2 — Scoped Local Verification (Required Before Pushing)

Run the minimum set of checks covering the code you actually changed. **Do NOT run `make verify-full` as a routine pre-push gate** — CI runs the full cross-platform matrix, full-workspace sanitizers (`make test-san`), E2E apps (`make test-apps`), and release packaging (`make package && make check-size`) in parallel on push to `main` and PRs.

Run `git fetch origin --prune` when monotonic ratchet checks apply, and run `make gen-builtins` if `packages/web/builtins/` sources or `manifest.json` changed:

- **Docs, skills, markdown, or `.changes/` only** (matching `ci.yml`'s `is_docs_only` allowlist and `README.md`, `LICENSE`, and `THIRD-PARTY-NOTICES.md` remain present): run `make changes-validate` (if `.changes/` changed) and verify relative links and references. Do **not** run any builds, `blood`, `make test`, `make check-c`, or `make verify-full`.
- **Scripts, harnesses, or CI/config only** (`scripts/`, `.github/`, `tests/harness/`, `bench/`): syntax-check/run the modified script(s) directly (e.g., `python3 -m py_compile <file>` plus the affected check such as `make check-c`, `make changes-validate`, or `python3 scripts/check_ratchets.py --monotonic-only --base origin/main`).
- **Code changes — scoped minimum checks by touched area:**
  - Always when relevant (<1s): `python3 scripts/check_ratchets.py --monotonic-only --base origin/main` (if `tools/{wpt,aot_conformance}/{ratchet,manifest}.json` changed) and `make changes-validate` (if `.changes/` or version files changed).
  - `packages/ts/`: `make test-pkg PKG="jam_ts"` (+ `make ts-upstream` if parser/binder/emitter parity changed)
  - `packages/web/src/`: `make test-pkg PKG="jam_web"` (+ `make wpt WPT_ARGS="--filter <area>"` if Web API behavior changed; + `make aot-conformance` if `web_aot_ops.blood` changed)
  - `packages/web/builtins/`: `make gen-builtins && make check-builtins` + `make wpt WPT_ARGS="--filter <area>"` (or full `make wpt` for shared bootstrap/primordials)
  - `packages/compiler/`: `make test-pkg PKG="jam_compiler"` + `make aot-conformance` (may filter with `AOT_CONFORMANCE_ARGS` while iterating; run full `make aot-conformance` before pushing lowering/codegen/ABI changes)
  - `packages/runtime/src/`: `make test-pkg PKG="jam_runtime"` (+ `make test-apps` if bundler/CLI/HTTP E2E behavior changed)
  - `packages/runtime/c/`: `make check-c` + `make test-pkg PKG="jam_runtime"` + `make test-pkg-san PKG="jam_runtime"` (targeted ASan/UBSan on C/FFI edits; no hard C LOC cap, but exercise caution so C does not balloon into Blood/TS territory)
  - `packages/cli/`: `make test-pkg PKG="jam"` + `make build` (+ `make test-apps` if CLI commands/flags/bundling changed)
  - `tools/wpt/`: `make test-pkg PKG="jam_wpt"` (or filtered `make wpt`) + `make check-ratchets` if `ratchet.json` changed
  - `tools/aot_conformance/`: `make test-pkg PKG="jam_aot_conformance"` + `make aot-conformance` (+ `make check-ratchets` if `ratchet.json` changed)
  - Cross-package API/ABI changes: `blood check` across the workspace + `make test-pkg PKG="<changed and direct dependent pkgs>"` + affected conformance suite
  - Packaging / binary-size risk (`scripts/package.py`, `scripts/binary_size_budgets.json`, or large codegen/web cuts): `make package && make check-size`

After small fixes or rebases, re-run **only** the scoped check(s) covering the affected files. **Fail fast in two stages:** run `blood check <changed-pkgs>` + targeted `TEST_ARGS="-k <changed>"` (and `make check-c` for C) *first* before chaining heavy gates (`make test-pkg-san`, `make aot-conformance`, `make test-apps`, `make package && make check-size`) so typos and compile errors surface in seconds rather than minutes.

Never suppress warnings, add `xfail`/`skip` entries for regressions, downgrade AOT tiers, or loosen any ceiling/floor to make a gate pass.

## Step 3 — Proportional Independent Adversarial Audit

Right-size auditing to change risk — do not spin up multiple auditors for docs or trivial edits:

- **Docs-only, skill-only, `.changes/`-only, or trivial mechanical fixes** (typos, comments, formatting): **skip** subagent audit; self-review the diff and links directly.
- **Small, focused single-package code changes** (pure Blood/TS, no C/FFI, sandbox, ABI, or ratchet/CI edits): launch **1 focused** independent, read-only `research` auditor.
- **Non-trivial, cross-cutting, C/FFI, sandbox, ABI, ratchet/CI, or multi-task wave changes**: launch **2 independent**, read-only `research` auditors in parallel with fresh contexts (do not reuse the author context) to audit `git diff origin/main` **plus** `git status --short` (reading any untracked new files directly so nothing is missed before committing). Add a **3rd** auditor only for cross-cutting changes touching C/FFI, sandbox, and CI/ratchets simultaneously.

Give each auditor an explicit **adversarial mandate**: actively try to break the code, find bugs, bypass invariants, and report concrete file paths, line numbers, reproduction scenarios, and recommended fixes. Instruct every auditor to return a concise structured report (`<= 15 lines` when clean, citing concrete file:line evidence for defects).

### Angle A — Systems, Memory Safety & C/FFI Boundary Auditor
- QuickJS `JSValue` refcount leaks, missing `JS_FreeValue` on error/exception paths, dangling pointers, detached `ArrayBuffer`/`TypedArray` bugs, unchecked `JS_IsException`.
- Integer overflows, signed/unsigned truncation, buffer over-reads/over-writes, empty-slice NULL pointer UB, missing bounds checks.
- ABI layout mismatches against `_Static_assert` locks and unnecessary logic ballooning in C instead of Blood or precompiled TS (C is allowed when genuinely needed, but additions should stay small and focused).

### Angle B — Correctness, Edge Cases & Primordial/Isolation Auditor
- Edge-case bugs in Blood codecs/AOT helpers (`NaN`, `-0`, `Infinity`, `INT64_MIN`, huge sizes, lone surrogates, invalid UTF-8/Base64/URLs, malformed input panics).
- Prototype pollution, primordial tampering (`Object.defineProperty`, `Array.prototype`, `String.prototype`, `Promise`, `Uint8Array`, `Error`, `JSON`), internal `ops` leakage to user JS, and handle/arena/heap leaks over repeated requests.
- Exact spec parity against MDN/WPT/QuickJS oracle behavior.

### Angle C — Ratchet Integrity, CI & Repo Hygiene Auditor
- Attempts to bypass or weaken ratchets, `scripts/check_c.py` safety/boundary checks, `scripts/check_ratchets.py --monotonic-only --base`, shallow-checkout `git show` blind spots, or CI job gating.
- Silent test weakening (new `xfail`/`skip` entries, dropped subtests, downgraded AOT tiers, removed assertions, deleted regression tests).
- Stale references to renamed/removed files, unintended deletions, scope creep, and `.changes/` or docs drift.

### Triage & Re-Verification
- Inspect and verify every reported finding directly in the code. In multi-agent wave workflows, route defect fixes back to the **original worker subagent** via `send_message` (which already holds warm context and build caches) rather than reading large files and hand-patching inside the coordinator thread.
- Fix all real bugs, boundary violations, and ratchet loopholes (never dismiss real defects as "follow-ups" without user approval).
- Re-run only the scoped checks covering the fixed code (fail-fast `blood check` + targeted tests before heavy gates; never `make verify-full`).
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
1. Scoped local checks covering the changed files passed cleanly after the final edit (per Step 2).
2. The proportional audit (Step 3) completed — skipped for docs-only/trivial changes, 1 auditor for small single-package fixes, 2+ for non-trivial/high-risk/wave changes — and all real findings are fixed.
3. The branch is cleanly rebased onto `origin/main` with no conflicts.

## Step 5 — Sync & Push Directly to `main` (Default Path)

Write concise, descriptive commit messages with zero AI/agent attribution. Never force-push `main`.

### When working directly on `main`
```sh
git fetch origin --prune && git rebase origin/main
# For non-interactive conflict continuation, use: GIT_EDITOR=true git rebase --continue
# If upstream moved onto overlapping code (or conflicts were resolved), re-run only the scoped checks covering affected files (and make gen-builtins if builtins changed)
git push origin main
```

### When working in a sibling worktree (`../jam-<topic>`)
```sh
git fetch origin --prune && git rebase origin/main
# For non-interactive conflict continuation, use: GIT_EDITOR=true git rebase --continue
# If upstream moved onto overlapping code (or conflicts were resolved), re-run only the scoped checks covering affected files (and make gen-builtins if builtins changed)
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
# If upstream moved onto overlapping code (or conflicts were resolved), re-run only the scoped checks covering affected files (and make gen-builtins if builtins changed)
git push -u origin <topic>   # or --force-with-lease after rebasing
gh pr create --base main --title "<concise title>" --body "<summary, ratchet/LOC deltas, audit summary, verification output>"
gh pr checks <pr> --watch
```

On CI failure, inspect logs with `gh run view <run-id> --log-failed`, fix the root cause (never skip tests or weaken ratchets), re-run only the scoped checks covering the fixed files, and push. If the same CI failure repeats twice or appears flaky/environmental, stop and report to the user.

Once authorized to merge and `CI Gate` is green:

```sh
gh pr merge <pr> --squash --delete-branch
git -C <main-repo-dir> fetch origin --prune
git -C <main-repo-dir> pull --ff-only origin main
# If using a sibling worktree:
git -C <main-repo-dir> worktree remove ../jam-<topic>
git -C <main-repo-dir> branch -D <topic>
```
