# Multi-Agent Working Roadmap Template

Use this template when creating `<repo-root>/plans/NNN-<topic-slug>.md`. Replace all `<...>` placeholders with concrete, verified repo paths, task IDs, commands, and constraints. Remove these two instruction lines from the generated file.

> Note: Keep repository-root paths inside backticks (for example, `.agents/skills/parallel-swarm/SKILL.md`). If using Markdown links from inside `plans/`, prefix them with `../`.

```markdown
# <Topic Title> — Multi-Agent Roadmap

> **IN-PROGRESS WORKING ROADMAP — KEEP UNTRACKED WHILE ACTIVE, THEN COMMIT TO `plans/` ON COMPLETION.**
> Do not `git add` or commit `<repo-root>/plans/NNN-<topic-slug>.md` mid-flight during parallel waves (avoid `git add -A` / `git add .` in the primary checkout). This is a **living, writable working document** — not a rigid spec — where agents post notes, feedback, and plan adjustments as work progresses (while respecting `AGENTS.md` guardrails). Once all work lands in Stage <N>, update this banner to `COMPLETED`, record `**Completed:** YYYY-MM-DD`, finalize the wrap-up summary and findings, and commit this file to `main` as a permanent historical log for future agents.
> Related context / research: `<optional path or doc link, or remove this line>`

**Created:** <YYYY-MM-DD> <!-- Add `| **Completed:** <YYYY-MM-DD>` during Stage <N> wrap-up -->
**Goal:** <1–2 sentences describing the concrete outcome and acceptance bar.>
**Non-Goals / Deferred:** <Explicitly list out-of-scope items so agents do not drift.>

---

## Multi-Agent Coordination Protocol (Read First)

### 1. Writable Living Document (Single Canonical Copy)
- While active, there is **one** source of truth for task claims, status, notes, and findings: **`<repo-root>/plans/NNN-<topic-slug>.md`**.
- Always read and update **this exact path** — never edit a copy inside a sibling worktree.
- If a subagent is sandboxed to its own worktree, the **orchestrator** updates this file on its behalf immediately on dispatch and on landing.
- Re-read the relevant lines immediately before editing a checkbox or appending a note/finding so sibling updates are not clobbered.
- **Writable by agents:** Treat this document as a shared workspace, not a read-only spec. Actively write handoff notes, gotchas, review feedback, and plan adjustments into **Agent Notes, Feedback & Plan Evolution** so peer and downstream agents (and future readers once committed to `plans/`) benefit.
- **Evolve the plan as needed:** Tasks, `Touch scope:`, and deliverables are a concrete starting plan, not a prescriptive contract. When live code reveals a cleaner design, missing prerequisite, or obsolete task, update the roadmap in place (split, merge, add, reorder, or mark superseded tasks) and log a short note explaining why under **Agent Notes, Feedback & Plan Evolution**.

### 2. Checkbox & Claim Syntax
- `[ ]` **Open** — Eligible to claim *only* when every task in `Depends on:` is `[x]`.
- `[~]` **Claimed / In Progress** — Flip `[ ]` → `[~]` and append metadata *before* editing code:
  ```text
  - [~] **1.2 <Task title>** (@agent-id, branch: <topic>-1.2-<slug>, worktree: ../jam-<topic>-1.2-<slug>, claimed: YYYY-MM-DDTHH:MMZ)
  ```
- `[x]` **Landed on `origin/main`** — Flip `[~]` → `[x]` *only after* rebase, scoped wave verification, proportional adversarial audit, push to `origin/main`, primary-checkout fast-forward, and worktree cleanup:
  ```text
  - [x] **1.2 <Task title>** (landed: <short-sha>)
  ```
- `[!]` **Blocked** — Flip `[~]` → `[!]` and append a one-line blocker reason + owner so the orchestrator can unblock or re-route.

### 3. Worktree Isolation & Wave-Batch Landing
Follow `.agents/skills/parallel-swarm/SKILL.md` and `.agents/skills/land-changes/SKILL.md`:

```sh
# 1. Maintain a small warm sibling worktree pool (3–4 slots) instead of cold create/delete per wave
git fetch origin --prune
git worktree add --no-track -b <topic>-<id>-<slug> ../jam-<topic>-<id>-<slug> origin/main
cd ../jam-<topic>-<id>-<slug>
python3 scripts/worktree_setup.py
# Recycle a finished slot for the next task without losing `.cache/` or `node_modules/`:
# git fetch origin --prune && git checkout -B <topic>-<next-id>-<slug> origin/main && git clean -fd -e .cache -e node_modules

# 2. Inner-loop checks inside each parallel worker worktree (fast Stage 1 ONLY — seconds)
blood check <changed-pkg>
blood test <path/to/changed_tests.blood>   # or: make test-pkg PKG="<changed-pkg>" TEST_ARGS="-k <area>"
# (Plus fast area checks only: make check-c / make check-builtins / make aot-scorecard / filtered conformance or WPT;
#  leave full make test-pkg, full make aot-conformance, and make test-pkg-san to Wave Integration below.)

# 3. Wave integration (run Stage 2 ONCE per wave inside a warm worker worktree):
#    - Cherry-pick 2–4 cohesive same-wave commits; rebase non-interactively: GIT_EDITOR=true git rebase --continue
#    - Bump ratchets ONCE on the wave integration branch (keep the stricter value)
#    - Run two-stage fail-fast verification:
#      Stage 1: blood check <pkgs> + targeted TEST_ARGS="-k ..." (and make check-c / check-builtins)
#      Stage 2 (once per wave): full affected make test-pkg (direct-scoped to named pkgs),
#               conformance/fuzz suites, monotonic ratchet check, and (when C/FFI or heavy
#               codegen changed) make test-pkg-san / make package && make check-size
#    - Run 2-auditor adversarial review (audit finished workers early while stragglers run;
#      route defect fixes back to the owning worker via send_message rather than hand-patching
#      inside the coordinator thread)
#    - Push directly to main (never force-push):
git push origin HEAD:main

# 4. Fast-forward the primary checkout (recycle worktrees across waves; remove pool on completion)
git -C <repo-root> fetch origin --prune
git -C <repo-root> pull --ff-only origin main
# When retiring a worktree at roadmap end:
# git -C <repo-root> worktree remove ../jam-<topic>-<id>-<slug> && git -C <repo-root> branch -D <topic>-<id>-<slug>
```

- **Coordinator stays read-light:** Route audit fixes and test failures back to the owning worker via `send_message`, and spawn a dedicated 1-shot worker for red `origin/main` CI fixes rather than reading large source files or logs in the coordinator thread.
- **Dependency-driven pipelining:** Keep 3–4 worker slots busy by launching file-disjoint tasks from upcoming stages as soon as their required interfaces are on `origin/main` (don't wait for an earlier stage to drain; land audited clean subsets early if a slow straggler would block downstream critical-path work).
- **Context hygiene (`< 200K` tokens):** Run `/compact` at wave/stage boundaries after updating this board.
- **Terse worker replies (`<= 15` lines):** Return only `status`, `commit SHA`, `diff stat`, `checks & bin/jam size`, and `blockers`.
- Because `plans/NNN-<topic-slug>.md` stays untracked until Stage `<N>`, `git -C <repo-root> pull --ff-only origin main` leaves it intact as long as nobody commits a file with the same name. Never run `git checkout --` or `git reset` in a shared primary checkout with concurrent sessions, and never touch unrelated untracked roadmaps or dirty files.

---

## Shared-File Conflict Map & Hotspots

| File / Area | Tasks | Serialization / Ownership Rule |
| :--- | :--- | :--- |
| `<e.g. packages/compiler/src/llvm/emit.blood>` | `<e.g. 1.1, 1.2>` | `<Distinct functions; rebase cleanly before wave verification>` |
| `<e.g. packages/runtime/c/aot_abi.{h,c}>` | `<e.g. 2.1>` | `<Serialized; single ABI version bump only in Task X.Y>` |
| `<e.g. tools/aot_conformance/ratchet.json>` | `<All conformance tasks>` | `<Bump floor ONCE on the wave integration branch>` |

`Touch scope:` is the initial ownership boundary to prevent silent merge conflicts. If implementation needs a different split or file, coordinate with any active owner (or mark `[!]`), update `Touch scope:` / the conflict map in place, and log the adjustment under **Agent Notes, Feedback & Plan Evolution**.

---

## Jam Guardrails

- **3-tier layer separation & C-growth vigilance (`AGENTS.md`, `P1`):** Assign work to Blood (`packages/*/src/`), precompiled TS (`packages/web/builtins/web/*.ts`), or C (`packages/runtime/c/`). There is no hard C line-count limit — agents are free to write C when genuinely necessary (OS/syscall/sandbox glue, C-library/engine adapters, AOT ABI shims, or flat op-bridge entries) — but exercise caution, keep C as small as practical, keep JS-API logic and untrusted byte parsing out of C, and note briefly why C is the right layer. Treat substantial C growth as an **early warning** (like binary-size growth) to double-check Blood/TS separation so C does not balloon.
- **Monotonic ratchets (`P12`):** Never lower `tools/wpt/ratchet.json` or `tools/aot_conformance/ratchet.json` floors, never add `xfail`/`skip` for regressions, and never suppress warnings.
- **Binary-size vigilance:** Check `make package && make check-size` early on heavy compiler/web/runtime stages (remember linking a library only shows true size impact once reachable from `packages/cli/src/main.blood`); treat `>= 95%` of `scripts/binary_size_budgets.json` (especially `linux-x64` / `linux-arm64`) or `> +150 KB` wave growth as an early warning. Delete superseded code in the same wave.
- **Deterministic tests, `blood test -k` & Linux-vs-macOS parity (`P8`, `P12`):** No sleeps or tight wall-clock latency assertions in unit/e2e tests; update `pkg/verify` specs for stateful lifecycle changes. Note `blood test -k <substr>` filters **test titles** (not filenames) — name tests with the module prefix and confirm `executed > 0`. Guard against Linux-only CI asymmetries: free every `HostServer`/`HostEgressMgr`/`SSL_CTX` test helper on all paths (LeakSanitizer), never call `worker_rt_open`/seccomp-installing entrypoints in-process (use `zygote_start()`/`spawn_verified_worker()`), and isolate or drain loopback listeners between mixed aborted-HTTP and HTTPS subtests.
- **Pre-push gate:** Run scoped checks covering the changed files per `AGENTS.md §2` after the final rebase; CI runs the full cross-platform matrix, sanitizers, E2E apps, and packaging in parallel on `origin/main`.

---

## Stage 1 — <Stage Name>
*<One-line summary of stage goal and whether an ABI/wire bump occurs.>*

**Parallel Group 1A** *(disjoint files — safe to run concurrently in warm sibling worktrees)*:

- [ ] **1.1 <Imperative Task Title>**
  - **Depends on:** None
  - **Touch scope:** `<path/to/existing.blood>`, `<path/to/new_file.blood>` *(new)*
  - **Deliverables:**
    - <Concrete symbol, invariant, data structure, or behavior change.>
    - <Edge cases, `pkg/verify` spec, or regression tests.>
  - **Verify (worker inner loop):** `<fast Stage 1 command(s) only, e.g., blood check <pkg> && blood test <path/to/file_tests.blood> && make aot-scorecard>`

- [ ] **1.2 <Imperative Task Title>**
  - **Depends on:** None
  - **Touch scope:** `<path/to/other.blood>`
  - **Deliverables:**
    - <Concrete deliverable.>
  - **Verify (worker inner loop):** `<fast Stage 1 command(s) only>`

- **Wave 1A Verify (run once on warm wave-integration branch):** `<full Stage 2 command(s), e.g., make test-pkg PKG="<pkgs>" && make aot-conformance>`

---

## Stage 2 — <Stage Name>
*<One-line summary, noting any cross-stage pipelining opportunities.>*

**Sequential Gate 2A** *(shared hotspot or breaking ABI/wire change — run strictly in order)*:

- [ ] **2.1 <Imperative Task Title>**
  - **Depends on:** `1.1`, `1.2`
  - **Touch scope:** `<path/to/file>`
  - **Deliverables:**
    - <Concrete deliverable; if adding substantial C under packages/runtime/c/, briefly note why C is the right layer and double-check Blood/TS separation.>
  - **Verify:** `<fast scoped command(s)>`

---

## Stage <N> — Final Validation, Ratchet Lock-In & Wrap-Up
*Sequential closing gate after all implementation stages land.*

- [ ] **<N>.1 Lock ratchets, update docs/changelog, verify & commit completed roadmap**
  - **Depends on:** <All prior required task IDs>
  - **Touch scope:** `<ratchet.json if tightening>`, `docs/` *(via `.agents/skills/update-docs/SKILL.md`)*, `.changes/` *(via `.agents/skills/make-changes/SKILL.md` if user-facing)*, `plans/NNN-<topic-slug>.md` *(finalize and commit)*
  - **Deliverables:**
    - Tighten applicable monotonic ratchets (never loosen).
    - Update affected docs and add `.changes/` entry if user-facing.
    - Pass scoped verification covering changed files cleanly after final rebase and confirm every job/test touched by this roadmap passes on `origin/main` CI.
    - Finalize `plans/NNN-<topic-slug>.md` in place: ensure all completed tasks are `[x]` with landed SHAs (and any deferred or superseded tasks are clearly labeled), update the banner to `COMPLETED`, set `**Completed:** <YYYY-MM-DD>`, record final verification/CI status, wrap-up summary, and discovered follow-ups in **Agent Notes, Feedback & Plan Evolution**, and **commit and land `plans/NNN-<topic-slug>.md` on `origin/main`** as a permanent historical log for future agents.
  - **Verify:** `<scoped verification command(s) for final diff>` + confirm `origin/main` CI green

---

## Agent Notes, Feedback & Plan Evolution
*A shared writable space for agents to leave notes for each other, review feedback, and evolve this roadmap as work progresses. Keep entries short, actionable, and tagged with agent/task ID.*

### Cross-Agent Notes & Feedback
- *(Post handoff notes, review feedback, interface caveats, or hints for peer and downstream agents, e.g. `- [2026-12-30 | @agent | 1.1] Note for 2.1: ...`.)*

### Plan Adjustments & Scope Evolution
- *(Log when tasks are added, split, merged, reordered, or superseded, with a brief reason why.)*

### Wrap-Up Summary
- *(Filled in during Stage <N>: final verification and `origin/main` CI status, highlights of what landed, and any remaining follow-ups for the user.)*

---

## Findings, Decisions & Follow-Ups
*Append short, task-tagged notes here so parallel agents share discoveries without duplicating investigation.*

### Architectural Findings & Decisions
- *(Pre-seeded during roadmap creation: note assumptions, verified constraints, or chosen tie-breakers.)*

### Discovered Follow-Ups & Edge Cases
- *(Append out-of-scope bugs, spec gaps, or follow-up tasks discovered during execution.)*

### Measurements & Evidence
- *(Record directional local measurements clearly marked directional, or retrieved isolated Linux `benchbox` results.)*

---

## Dependency Graph

```mermaid
flowchart TD
    subgraph S1["Stage 1 (Parallel Group 1A)"]
        T11["1.1 <Short Label>"]
        T12["1.2 <Short Label>"]
    end

    subgraph S2["Stage 2 (Sequential Gate 2A)"]
        T21["2.1 <Short Label>"]
    end

    T11 --> T21
    T12 --> T21
    T21 --> SN["Stage <N>: Ratchets + Verify + Wrap-Up"]
```
```
