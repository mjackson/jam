---
name: make-roadmap
description: >-
  Generate an untracked, uniquely named living multi-agent roadmap document at
  the repository root from a prompt or feature idea, capturing initial task
  ordering, parallelism, dependencies, verification gates, and a shared
  writable space for agent notes, feedback, and plan evolution during
  long-running autonomous execution. Use when planning a multi-step or
  multi-hour engineering effort that an orchestrator agent will execute and
  land.
---

# Make Roadmap

Turn a prompt or engineering idea into an untracked **working** Markdown roadmap at the repository root (`<TOPIC>_ROADMAP.md`) that proposes initial task ordering and hotspot ownership for parallel sibling `git worktree`s, serves as a writable shared notebook where agents post notes, feedback, and plan adjustments as work progresses, and **stays in place** after completion so the user can inspect what was done.

Use [references/roadmap-template.md](./references/roadmap-template.md) as the structural template for every generated roadmap.

## Overview

- **Canonical, untracked file:** `<repo-root>/<TOPIC>_ROADMAP.md` (UPPER_SNAKE_CASE).
- **Living working document (not a rigid spec):**
  1. **Evolvable starting plan:** Proposed stages, parallel groups, sequential gates, `Touch scope:`, concrete deliverables, and scoped `Verify:` commands that agents should refine, split, merge, reorder, or extend as live code and findings warrant (while upholding `AGENTS.md` guardrails).
  2. **Writable shared workspace & history:** Live checkbox state (`[ ]`, `[~]`, `[x]`, `[!]`), claim metadata, landed SHAs, agent-to-agent notes and feedback, plan-evolution log, discovered bugs, architectural decisions, and measurements shared across agents and preserved for the user.
- **Untracked, retained for inspection:** Never `git add` or commit `<TOPIC>_ROADMAP.md`, and **do not delete it** when the swarm finishes. Finalize it in place with landed SHAs, notes, and verification status so the user can inspect the completed work and decide when to remove it.

---

## Step 1 — Intake, Research & Grounding (Read-Only First)

Restate the user's goal and inspect live repository state before drafting tasks:

1. Read `AGENTS.md` and any design notes or research docs referenced by the user.
2. Inspect the relevant live source trees under `packages/`, `tools/`, `tests/`, `bench/`, and `scripts/` — never invent paths or assume behavior from memory.
3. Check the active guardrail, budget, and ratchet manifests:
   - `scripts/check_c.py` (C safety/boundary checks and informational C LOC count — no hard line-count cap, but watch C growth as an early warning against layer creep)
   - `scripts/binary_size_budgets.json`
   - `tools/wpt/ratchet.json` and `tools/aot_conformance/ratchet.json`
   - `Makefile` targets for exact `Verify:` commands
4. Consult [design-principles](../design-principles/SKILL.md) (`P1`–`P12` and the strict tie-breaker hierarchy: Security & Memory Safety > Density & Cold Start > Compatibility & DX > Peak Throughput) and [project-goals](../project-goals/SKILL.md) (North-Star targets, hard regression floors, subsystem measurement commands).
5. For non-trivial architectural tradeoffs, new C shims/dependencies, or performance hypotheses, apply [empirical-research](../empirical-research/SKILL.md) first (read live code and run cheap read-only probes rather than guessing).
6. For vertical slices spanning IPC, host proxy, and JS/TS layers, verify end-to-end **wire contracts & harness entrypoints** up front (for example, how `tools/wpt` or test harnesses attach stream IDs, whether IPC response frames carry every field conformance suites assert such as final redirect URLs, and ensuring producer stages include a minimal multi-record round-trip test).
7. Check `git status --short` and `ls` at the repository root to note any existing untracked roadmaps or active sibling worktrees (`git worktree list`).

Ask targeted clarifying questions **only** if genuine scope or product ambiguity blocks decomposition (for example, whether a breaking ABI bump or funded Hetzner `benchbox` run is in scope). Otherwise proceed directly and record minor assumptions under **Findings, Decisions & Follow-Ups**.

---

## Step 2 — Choose a Unique Untracked Filename

- Name the file `<TOPIC>_ROADMAP.md` in UPPER_SNAKE_CASE at the repository root (e.g., `OUTBOUND_FETCH_ROADMAP.md`, `LINUX_ISOLATION_ROADMAP.md`).
- Verify uniqueness against the repo root directory listing. If a roadmap for the same topic already exists, ask whether to update it or disambiguate with a qualifier or date (e.g., `OUTBOUND_FETCH_V2_ROADMAP.md`).
- Keep the file **untracked**: never `git add`, never commit, and do not add wildcard rules to `.gitignore` unless explicitly requested.

---

## Step 3 — Decompose into Stages, Parallel Groups & Sequential Gates

Organize work into numbered **Stages** (`Stage 1`, `Stage 2`, ..., final validation and wrap-up stage) using hierarchical task IDs (`1.1`, `1.2`, `2.1`, ...).

Inside every stage, explicitly distinguish:
- **Parallel Group `<stage>A` / `<stage>B`** — tasks with disjoint `Touch scope:` that can run concurrently in isolated sibling `git worktree`s.
- **Sequential Gate / Chain `<stage>A`** — tasks that share hotspot files, introduce breaking ABI/wire changes, or strictly depend on prior tasks.

Every task item must include all five fields:
- **Checkbox & title:** `- [ ] **<id> <Imperative Title>**`
- **`Depends on:`** exact task IDs or `None`
- **`Touch scope:`** real repo paths verified to exist, marking brand-new files `*(new)*`, with explicit coordination notes for any shared file
- **`Deliverables:`** concrete symbols, data structures, invariants, `pkg/verify` specs, edge cases, and tests (avoid vague bullets like "improve X")
- **`Verify:`** fast, scoped inner-loop commands matching `Makefile` / [project-goals](../project-goals/SKILL.md) *(note: `blood test -k <substr>` filters **test titles**, not filenames — name tests with the module prefix and verify `executed > 0` to prevent silent false-green checks)*

Treat the roadmap as a **working document, not a prescriptive script**: tasks, `Touch scope:`, and deliverables provide a concrete starting plan to unblock parallel work, and agents should adapt them in place as discoveries arise (logging adjustments under **Agent Notes, Feedback & Plan Evolution**).

### Mandatory Jam Decomposition Rules

1. **3-tier layer separation & C-growth vigilance (`P1`):** Assign work explicitly to Blood (`packages/*/src/`), precompiled TS (`packages/web/builtins/web/*.ts` → `make gen-builtins`), or C (`packages/runtime/c/`). There is no hard C line-count limit — agents are free to write C when a task genuinely needs it (OS/syscall/sandbox glue, C-library adapters, QuickJS/AOT ABI shims, or flat op-bridge entries) — but exercise caution, write as little C as practical, keep JS-facing API logic and untrusted byte parsing out of C, and briefly note why C is the right layer. Treat noticeable C growth as an **early warning** (like binary-size growth) to check whether parts of the work belong in Blood or TypeScript so C does not balloon.
2. **Consolidate breaking ABI/wire bumps:** Batch breaking `JAM_AOT_ABI_VERSION`, `JAM1`, or IPC framing changes into **one** sequential gate rather than bumping repeatedly across parallel branches.
3. **Shared-file conflict map, right-sized tasks & wave-batch landing:** Call out hotspot files (e.g., `emit.blood`, `aot_abi.{h,c}`, `web_ops.c`, `qjs_adapter.c`, `manifest.json`, `ratchet.json`) in the **Shared-File Conflict Map** table. Aim for balanced ~5–8 minute worker slices (splitting monolithic backend/runtime cutovers into disjoint slices when possible to avoid stragglers). Per [parallel-swarm](../parallel-swarm/SKILL.md), integrate 2–4 cohesive same-wave tasks on a branch inside the heaviest worker's **existing warm worktree** (preserving `.cache/` binaries and clean per-task commits), run two-stage fail-fast verification (`blood check` + targeted `-k` before heavy gates), route audit fixes back to the owning worker via `send_message` rather than hand-patching in the coordinator thread, and serialize ratchet floor bumps on the wave integration branch.
4. **Cross-stage pipelining & early per-worker auditing:** Explicitly note greenfield or disjoint next-stage tasks that can launch while the current wave is auditing/verifying, and encourage auditing finished workers immediately when wave task sizes are uneven so fixes overlap with stragglers.
5. **Binary-size & codegen hygiene:** Add early `make package && make check-size` checks on heavy compiler, web, or runtime stages, keeping **deferred reachability** in mind: linking a new library or module only reflects its true binary-size impact on the first stage that makes it reachable from `packages/cli/src/main.blood` (account for any expected `scripts/binary_size_budgets.json` update in the roadmap up front, apply it once at the reachability stage, and refine after Linux CI numbers arrive). Require in-place cutovers (delete superseded code in the same wave rather than leaving duplicate implementations side by side).
6. **Deterministic tests, formal verification & Linux-vs-macOS CI parity:** Require `pkg/verify` specs for stateful lifecycle changes (`P8`) and deterministic tests (no sleeps or tight wall-clock latency assertions in unit/e2e tests). For runtime tests, host FDs, or C handles, guard against Linux-only CI asymmetries that local macOS runs miss:
   - **LeakSanitizer (Linux ASan):** Every test helper constructing `HostServer`, `HostEgressMgr`, `SSL_CTX`, or similar C/FD handles must pair with explicit shutdown/free on *all* paths (including initial dummy structs created before a `reset` helper).
   - **Linux `seccomp-bpf`:** Never call `worker_rt_open` or other seccomp-installing entrypoints in-process inside tests — spawn isolated workers via `zygote_start()` / `spawn_verified_worker()`.
   - **Loopback `epoll` accept queues:** Never reuse one listening socket across mixed aborted-HTTP and HTTPS subtests without draining pending connections or isolating onto dedicated listeners.
7. **Mandatory final stage:** Every roadmap ends with a sequential final stage covering:
   - Locking monotonic ratchets (if applicable)
   - Running [update-docs](../update-docs/SKILL.md) and [make-changes](../make-changes/SKILL.md) for user-facing changes
   - Passing scoped wave verification after the final rebase and confirming every job/test touched by the roadmap passes on `origin/main` CI
   - Finalizing `<TOPIC>_ROADMAP.md` in place (**never deleting it**): ensure every completed task is `[x]` with its landed SHA (and any deferred or superseded tasks are clearly marked), record final verification/CI status and a brief wrap-up summary in **Agent Notes, Feedback & Plan Evolution**, and leave the file at the repo root for the user to inspect (noting any pre-existing/unrelated CI failure if `CI Gate` is red)

---

## Step 4 — Populate the Template & Self-Check

Write the completed roadmap to `<repo-root>/<TOPIC>_ROADMAP.md` using [references/roadmap-template.md](./references/roadmap-template.md):

1. Fill in the untracked working-document banner with the exact canonical absolute path.
2. Pre-seed **Findings, Decisions & Follow-Ups** with key discoveries, constraints, or assumptions observed during Step 1, and leave **Agent Notes, Feedback & Plan Evolution** ready for agents to write into.
3. Add a Mermaid `flowchart TD` **Dependency Graph** using `subgraph` blocks per stage and quoted node labels (e.g., `T11["1.1 Short Label"]`).

Before finishing, run this self-check:
- Every `Depends on:` edge matches the Mermaid diagram and the dependency graph is acyclic.
- Every path in `Touch scope:` exists in the repository or is explicitly labeled `*(new)*`.
- No two tasks inside the same Parallel Group silently collide on an uncoordinated hotspot file.
- Every `Verify:` command matches a real `Makefile` target, `blood test`, or built tool under `.cache/`.
- `git status --short` shows `?? <TOPIC>_ROADMAP.md` (untracked) and zero unintended edits to tracked files.

---

## Step 5 — Deliver Summary & Orchestrator Launch Prompt

Respond concisely with:
1. A clickable `file://` link to `<repo-root>/<TOPIC>_ROADMAP.md`.
2. A short overview: number of stages/tasks, parallel capacity, and critical path.
3. A ready-to-paste launch prompt the user can pass to an orchestrator agent with `/goal`, instructing it to:
   - Read `<repo-root>/<TOPIC>_ROADMAP.md`, `.agents/skills/parallel-swarm/SKILL.md`, and `.agents/skills/land-changes/SKILL.md`.
   - Execute the roadmap wave by wave in bootstrapped sibling `git worktree`s (`python3 scripts/worktree_setup.py`), treating `<repo-root>/<TOPIC>_ROADMAP.md` as a writable living working document — updating checkboxes, claim tags, and landed SHAs, posting cross-agent notes, feedback, and plan adjustments in **Agent Notes, Feedback & Plan Evolution**, and evolving tasks when discoveries warrant (while respecting `AGENTS.md` guardrails).
   - Land cohesive waves onto `origin/main` after scoped wave verification and a 2-auditor adversarial pass (leaving full-workspace CI checks to `origin/main` CI), posting concise, high-signal milestone updates in the main thread on landed waves, measurable wins, and notable audit catches rather than repetitive waiting or verification chatter.
   - Leave `<repo-root>/<TOPIC>_ROADMAP.md` in place when finished (**do not delete it**), finalized with `[x]` statuses, landed SHAs, CI status, and a wrap-up summary so the user can inspect what was done.
