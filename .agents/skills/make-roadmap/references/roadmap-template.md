# Ephemeral Multi-Agent Roadmap Template

Use this template when creating `<repo-root>/<TOPIC>_ROADMAP.md`. Replace all `<...>` placeholders with concrete, verified repo paths, task IDs, commands, and constraints. Remove these two instruction lines from the generated file.

> Note: Links inside the generated `<TOPIC>_ROADMAP.md` are relative to the repository root (for example, `.agents/skills/parallel-swarm/SKILL.md`).

```markdown
# <Topic Title> — Temporary Multi-Agent Roadmap

> **TEMPORARY COORDINATION FILE — DO NOT COMMIT.**
> Never `git add` or commit `<repo-root>/<TOPIC>_ROADMAP.md` (avoid `git add -A` / `git add .` in the primary checkout). Delete this file once every task below is `[x]` on `origin/main`.
> Related context / research: `<optional absolute path or doc link, or remove this line>`

**Goal:** <1–2 sentences describing the concrete outcome and acceptance bar.>
**Non-Goals / Deferred:** <Explicitly list out-of-scope items so agents do not drift.>

---

## Multi-Agent Coordination Protocol (Read First)

### 1. Single Canonical Board
- There is **one** source of truth for task claims, status, and findings: **`<repo-root>/<TOPIC>_ROADMAP.md`**.
- Always read and update **this exact path** — never edit a copy inside a sibling worktree.
- If a subagent is sandboxed to its own worktree, the **orchestrator** updates this file on its behalf immediately on dispatch and on landing.
- Re-read the relevant lines immediately before editing a checkbox or appending a finding so sibling updates are not clobbered.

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
# 1. Create and bootstrap an isolated sibling worktree per task
git fetch origin --prune
git worktree add --no-track -b <topic>-<id>-<slug> ../jam-<topic>-<id>-<slug> origin/main
cd ../jam-<topic>-<id>-<slug>
python3 scripts/worktree_setup.py

# 2. Inner-loop checks inside the task worktree (fast, scoped)
make test-pkg PKG="<changed-pkg>"
# (Plus area-specific checks only when those areas change, e.g. make check-c / make check-builtins / make aot-conformance / filtered make wpt)

# 3. Wave integration (batch 2–4 cohesive same-wave commits onto one wave branch):
#    - Rebase non-interactively: GIT_EDITOR=true git rebase --continue
#    - Bump ratchets ONCE on the wave integration branch (keep the stricter value)
#    - Run ONE scoped wave verification (affected make test-pkg, area conformance suites,
#      monotonic ratchet check, plus make test-pkg-san / make package && make check-size
#      only if C/FFI or heavy codegen changed) and ONE combined 2-auditor adversarial review
#      (Angle A: systems/memory/ABI/size; Angle B: correctness/spec/primordials/hygiene)
#    - Push directly to main (never force-push):
git push origin HEAD:main

# 4. Fast-forward the primary checkout & clean up finished worktrees/branches
git -C <repo-root> fetch origin --prune
git -C <repo-root> pull --ff-only origin main
git -C <repo-root> worktree remove ../jam-<topic>-<id>-<slug>
git -C <repo-root> branch -D <topic>-<id>-<slug>
```

- **Cross-stage pipelining:** Start greenfield next-stage tasks (disjoint new files) while the current wave runs wave verification / adversarial audit.
- **Context hygiene:** Run `/compact` at stage boundaries after updating this board.
- **Terse worker replies (`<= 15` lines):** Return only `status`, `commit SHA`, `diff stat`, `checks & bin/jam size`, and `blockers`.
- Because `<TOPIC>_ROADMAP.md` is untracked, `git -C <repo-root> pull --ff-only origin main` leaves it intact as long as nobody commits a file with the same name. Never run `git checkout --` or `git reset` in a shared primary checkout with concurrent sessions, and never touch unrelated untracked roadmaps or dirty files.

---

## Shared-File Conflict Map & Hotspots

| File / Area | Tasks | Serialization / Ownership Rule |
| :--- | :--- | :--- |
| `<e.g. packages/compiler/src/llvm/emit.blood>` | `<e.g. 1.1, 1.2>` | `<Distinct functions; rebase cleanly before wave verification>` |
| `<e.g. packages/runtime/c/aot_abi.{h,c}>` | `<e.g. 2.1>` | `<Serialized; single ABI version bump only in Task X.Y>` |
| `<e.g. tools/aot_conformance/ratchet.json>` | `<All conformance tasks>` | `<Bump floor ONCE on the wave integration branch>` |

Keep edits strictly inside each task's `Touch scope:`. If a change is needed in another claimed task's file, mark `[!]` or coordinate via the orchestrator first.

---

## Jam Guardrails & Human-Approval Gates

- **3-tier boundary (`AGENTS.md`, `P1`):** Blood (`packages/*/src/`), precompiled TS (`packages/web/builtins/web/*.ts`), minimal C (`packages/runtime/c/`). Zero JS-API logic or untrusted byte parsing in C; justify any C edit per `AGENTS.md §4`.
- **Monotonic ratchets (`P12`):** Never raise `scripts/check_c.py` `MAX_FIRST_PARTY_C_LOC`, never lower `tools/wpt/ratchet.json` or `tools/aot_conformance/ratchet.json` floors, never add `xfail`/`skip` for regressions, and never suppress warnings.
- **Binary-size vigilance:** Check `make package && make check-size` early on heavy compiler/web/runtime stages (remember linking a library only shows true size impact once reachable from `packages/cli/src/main.blood`); treat `>= 95%` of `scripts/binary_size_budgets.json` (especially `linux-x64` / `linux-arm64`) or `> +150 KB` wave growth as an early warning. Delete superseded code in the same wave.
- **Deterministic tests, `blood test -k` & Linux-vs-macOS parity (`P8`, `P12`):** No sleeps or tight wall-clock latency assertions in unit/e2e tests; update `pkg/verify` specs for stateful lifecycle changes. Note `blood test -k <substr>` filters **test titles** (not filenames) — name tests with the module prefix and confirm `executed > 0`. Guard against Linux-only CI asymmetries: free every `HostServer`/`HostEgressMgr`/`SSL_CTX` test helper on all paths (LeakSanitizer), never call `worker_rt_open`/seccomp-installing entrypoints in-process (use `zygote_start()`/`spawn_verified_worker()`), and isolate or drain loopback listeners between mixed aborted-HTTP and HTTPS subtests.
- **Pre-push gate:** Run scoped checks covering the changed files per `AGENTS.md §2` after the final rebase; CI runs the full cross-platform matrix, sanitizers, E2E apps, and packaging in parallel on `origin/main`.
- **Human-approval gates for this roadmap (`.agents/skills/land-changes/SKILL.md` Step 4):**
  - `<List specific tasks touching scripts/check_*.py, .github/, AGENTS.md, sandbox_*.c/seccomp_bpf.c, new C/H files or dependencies, ratchet resets, new workflow skills or repo-wide conventions, or paid bench/box/benchbox runs — or write "None anticipated; pause if scope expands into Step 4 territory.">`

---

## Stage 1 — <Stage Name>
*<One-line summary of stage goal and whether an ABI/wire bump occurs.>*

**Parallel Group 1A** *(disjoint files — safe to run concurrently in sibling worktrees)*:

- [ ] **1.1 <Imperative Task Title>**
  - **Depends on:** None
  - **Touch scope:** `<path/to/existing.blood>`, `<path/to/new_file.blood>` *(new)*
  - **Deliverables:**
    - <Concrete symbol, invariant, data structure, or behavior change.>
    - <Edge cases, `pkg/verify` spec, or regression tests.>
  - **Verify:** `<fast scoped command(s), e.g., blood test <pkg> && make aot-conformance>`

- [ ] **1.2 <Imperative Task Title>**
  - **Depends on:** None
  - **Touch scope:** `<path/to/other.blood>`
  - **Deliverables:**
    - <Concrete deliverable.>
  - **Verify:** `<fast scoped command(s)>`

---

## Stage 2 — <Stage Name>
*<One-line summary, noting any cross-stage pipelining opportunities.>*

**Sequential Gate 2A** *(shared hotspot or breaking ABI/wire change — run strictly in order)*:

- [ ] **2.1 <Imperative Task Title>**
  - **Depends on:** `1.1`, `1.2`
  - **Touch scope:** `<path/to/file>`
  - **Deliverables:**
    - <Concrete deliverable; include AGENTS.md §4 justification if touching packages/runtime/c/.>
  - **Verify:** `<fast scoped command(s)>`

---

## Stage <N> — Final Validation, Ratchet Lock-In & Cleanup
*Sequential closing gate after all implementation stages land.*

- [ ] **<N>.1 Lock ratchets, update docs/changelog, verify & delete roadmap**
  - **Depends on:** <All prior required task IDs>
  - **Touch scope:** `<ratchet.json if tightening>`, `docs/` *(via `.agents/skills/update-docs/SKILL.md`)*, `.changes/` *(via `.agents/skills/make-changes/SKILL.md` if user-facing)*
  - **Deliverables:**
    - Tighten applicable monotonic ratchets (never loosen).
    - Update affected docs and add `.changes/` entry if user-facing.
    - Pass scoped verification covering changed files cleanly after final rebase and confirm every job/test touched by this roadmap passes on `origin/main` CI.
    - Delete `<repo-root>/<TOPIC>_ROADMAP.md` once every task above is `[x]` and `origin/main` CI is green (if `CI Gate` is red solely due to a verified pre-existing/unrelated failure on `main`, report the exact failing job(s) and ask the user before deleting).
  - **Verify:** `<scoped verification command(s) for final diff>` + confirm `origin/main` CI green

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
    T21 --> SN["Stage <N>: Ratchets + Verify + Cleanup"]
```
```
