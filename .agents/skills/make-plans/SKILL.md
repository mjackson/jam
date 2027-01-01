---
name: make-plans
description: >-
  Generate a uniquely named, 3-digit sequentially numbered living multi-agent
  roadmap document under `plans/` (`plans/NNN-<topic-slug>.md`) from a prompt
  or feature idea, capturing initial task ordering, parallelism, dependencies,
  verification gates, and a shared writable space for agent notes, feedback,
  and plan evolution. Keep it untracked while active, then commit it to
  `plans/` on completion as a permanent historical log for future agents.
---

# Make Plans

Turn a prompt or engineering idea into a uniquely named, sequentially numbered **working** Markdown roadmap under `plans/` (`plans/NNN-<topic-slug>.md`) that proposes initial task ordering and hotspot ownership for parallel sibling `git worktree`s, serves as a writable shared notebook where agents post notes, feedback, and plan adjustments as work progresses, and is **committed into `plans/` upon completion** as a permanent historical log of what was built and learned.

Use [references/roadmap-template.md](./references/roadmap-template.md) as the structural template for every generated roadmap.

## Overview

- **Canonical, numbered file:** `<repo-root>/plans/NNN-<topic-slug>.md` — a 3-digit zero-padded sequence number plus a lowercase `kebab-case` topic slug (e.g., `plans/001-aot-performance.md`, `plans/002-outbound-fetch.md`), with `**Created:** YYYY-MM-DD` (and `**Completed:** YYYY-MM-DD` added at wrap-up) in the header so roadmaps sort chronologically by filename while recording exact dates.
- **Living working document (not a rigid spec):**
  1. **Evolvable starting plan:** Proposed stages, parallel groups, sequential gates, `Touch scope:`, concrete deliverables, and scoped `Verify:` commands that agents should refine, split, merge, reorder, or extend as live code and findings warrant (while upholding `AGENTS.md` guardrails).
  2. **Writable shared workspace & historical log:** Live checkbox state (`[ ]`, `[~]`, `[x]`, `[!]`), claim metadata, landed SHAs, agent-to-agent notes and feedback, plan-evolution log, discovered bugs, architectural decisions, and measurements shared across agents and preserved in git history.
- **Untracked while active, committed on completion:** Keep `plans/NNN-<topic-slug>.md` untracked in the primary checkout during active parallel wave execution (preventing merge conflicts across sibling worktrees and `git pull --ff-only origin main`). Once the final stage wraps up, finalize it in place and **commit it to `plans/` on `main`** so future agents can discover past work, findings, and open follow-ups.

---

## Step 1 — Intake, Research & Grounding (Read-Only First)

Restate the user's goal and inspect live repository state before drafting tasks:

1. Read `AGENTS.md` and any design notes or research docs referenced by the user.
2. Skim existing roadmaps in `plans/` (especially recent **Wrap-Up Summary** and **Findings, Decisions & Follow-Ups** sections) so you build on prior work, avoid repeating resolved mistakes, and capture known pitfalls or open follow-ups.
3. Inspect the relevant live source trees under `packages/`, `tools/`, `tests/`, `bench/`, and `scripts/` — never invent paths or assume behavior from memory.
4. Check the active guardrail, budget, and ratchet manifests:
   - `scripts/check_c.py` (C safety/boundary checks and informational C LOC count — no hard line-count cap, but watch C growth as an early warning against layer creep)
   - `scripts/binary_size_budgets.json`
   - `tools/wpt/ratchet.json` and `tools/aot_conformance/ratchet.json`
   - `Makefile` targets for exact `Verify:` commands
5. Consult [design-principles](../design-principles/SKILL.md) (`P1`–`P12` and the strict tie-breaker hierarchy: Security & Memory Safety > Density & Cold Start > Compatibility & DX > Peak Throughput) and [project-goals](../project-goals/SKILL.md) (North-Star targets, hard regression floors, subsystem measurement commands).
6. For non-trivial architectural tradeoffs, new C shims/dependencies, or performance hypotheses, apply [empirical-research](../empirical-research/SKILL.md) first (read live code and run cheap read-only probes rather than guessing).
7. For vertical slices spanning IPC, host proxy, and JS/TS layers, verify end-to-end **wire contracts & harness entrypoints** up front (for example, how `tools/wpt` or test harnesses attach stream IDs, whether IPC response frames carry every field conformance suites assert such as final redirect URLs, and ensuring producer stages include a minimal multi-record round-trip test).
8. Check `git status --short`, `ls plans/` (to see existing tracked and untracked roadmaps and determine the next 3-digit sequence number), and `git worktree list`.

Ask targeted clarifying questions **only** if genuine scope or product ambiguity blocks decomposition (for example, whether a breaking ABI bump or funded Hetzner `benchbox` run is in scope). Otherwise proceed directly and record minor assumptions under **Findings, Decisions & Follow-Ups**.

---

## Step 2 — Choose a Unique Numbered Filename in `plans/`

- Create `plans/` at the repository root if it does not already exist.
- Inspect all existing files in `plans/` (both tracked and untracked), take `max(existing NNN) + 1` zero-padded to 3 digits (starting at `001`), and append a concise lowercase `kebab-case` topic slug: `plans/NNN-<topic-slug>.md` (e.g., `plans/001-aot-performance.md`, `plans/002-outbound-fetch.md`).
- Include `**Created:** YYYY-MM-DD` in the header metadata right above `**Goal:**` (add `**Completed:** YYYY-MM-DD` during the final stage).
- Verify uniqueness against `plans/` before creating the file. If a roadmap for the same topic already exists, ask whether to update/continue it or allocate the next sequence number with a clarifying qualifier (e.g., `003-outbound-fetch-streaming.md`).
- Keep the file **untracked while active**: do not `git add` or commit mid-flight during parallel wave execution, and do not add wildcard rules to `.gitignore` unless explicitly requested. Commit and land it on `origin/main` in the final stage upon completion.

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
- **`Verify:`** fast, scoped inner-loop commands matching `Makefile` / [project-goals](../project-goals/SKILL.md):
  - For tasks inside a **Parallel Group**, put **fast Stage 1 worker checks only** on each task (`blood check <pkg>`, direct test file `blood test <path/to/foo_tests.blood>` or `make test-pkg PKG="<pkg>" TEST_ARGS="-k <mod>"`, `make aot-scorecard`, filtered conformance/WPT, `make check-c` if C changed) — **never** chain Stage 1 (`-k`) and full Stage 2 suites in one monolithic `&&` line, and **never** put full wave suites (`make aot-conformance`, `make test-pkg-san`, `make test-apps`) on every parallel sibling task! Put the shared Stage 2 suite **once** as a **`Wave Verify:`** line on the Parallel Group (run once on the warm wave-integration branch).
  - For a standalone **Sequential Gate**, put Stage 1 and Stage 2 checks clearly separated (or the scoped gate commands).
  - *(Note: `make test-pkg` maps package names to workspace directories so `blood test` runs only `depth 0, Direct` tests in the named package(s); `blood test -k <substr>` filters **test titles**, not filenames — name tests with the module prefix and verify `executed > 0`, or pass a sibling `*_tests.blood` file path directly to `blood test`.)*

Treat the roadmap as a **working document, not a prescriptive script**: tasks, `Touch scope:`, and deliverables provide a concrete starting plan to unblock parallel work, and agents should adapt them in place as discoveries arise (logging adjustments under **Agent Notes, Feedback & Plan Evolution**).

### Mandatory Jam Decomposition Rules

1. **3-tier layer separation & C-growth vigilance (`P1`):** Assign work explicitly to Blood (`packages/*/src/`), precompiled TS (`packages/web/builtins/web/*.ts` → `make gen-builtins`), or C (`packages/runtime/c/`). There is no hard C line-count limit — agents are free to write C when a task genuinely needs it (OS/syscall/sandbox glue, C-library adapters, QuickJS/AOT ABI shims, or flat op-bridge entries) — but exercise caution, write as little C as practical, keep JS-facing API logic and untrusted byte parsing out of C, and briefly note why C is the right layer. Treat noticeable C growth as an **early warning** (like binary-size growth) to check whether parts of the work belong in Blood or TypeScript so C does not balloon.
2. **Consolidate breaking ABI/wire bumps:** Batch breaking `JAM_AOT_ABI_VERSION`, `JAM1`, or IPC framing changes into **one** sequential gate rather than bumping repeatedly across parallel branches.
3. **Shared-file conflict map, right-sized tasks & wave-batch landing:** Call out hotspot files (e.g., `emit.blood`, `aot_abi.{h,c}`, `web_ops.c`, `qjs_adapter.c`, `manifest.json`, `ratchet.json`) in the **Shared-File Conflict Map** table. Aim for balanced ~5–8 minute worker slices (splitting monolithic backend/runtime cutovers into disjoint slices when possible to avoid stragglers). Per [parallel-swarm](../parallel-swarm/SKILL.md), recycle a small pool of warm sibling worktrees across waves (preserving `.cache/` binaries and `node_modules/`), keep per-worker `Verify:` lines to fast Stage 1 checks, integrate 2–4 cohesive same-wave tasks on a branch inside a warm worktree to run Stage 2 heavy gates **once per wave**, route audit fixes back to the owning worker via `send_message` rather than hand-patching in the coordinator thread, and serialize ratchet floor bumps on the wave integration branch.
4. **Dependency-driven pipelining & early per-worker auditing:** Record **true** code/interface dependencies in `Depends on:` (do not add artificial stage-ordering edges between file-disjoint tasks). Explicitly note disjoint next-stage tasks (e.g., independent ABI/C gates, frontend/IPA passes, or harness work) that can launch immediately whenever worker slots open up — rather than waiting for an earlier stage to drain — and audit finished workers early while stragglers run (decoupling clean subsets to land early if a slow straggler would block critical-path dependents).
5. **Binary-size & codegen hygiene:** Add early `make package && make check-size` checks on heavy compiler, web, or runtime stages, keeping **deferred reachability** in mind: linking a new library or module only reflects its true binary-size impact on the first stage that makes it reachable from `packages/cli/src/main.blood` (account for any expected `scripts/binary_size_budgets.json` update in the roadmap up front, apply it once at the reachability stage, and refine after Linux CI numbers arrive). Require in-place cutovers (delete superseded code in the same wave rather than leaving duplicate implementations side by side).
6. **Deterministic tests, formal verification & Linux-vs-macOS CI parity:** Require `pkg/verify` specs for stateful lifecycle changes (`P8`) and deterministic tests (no sleeps or tight wall-clock latency assertions in unit/e2e tests). For runtime tests, host FDs, or C handles, guard against Linux-only CI asymmetries that local macOS runs miss:
   - **LeakSanitizer (Linux ASan):** Every test helper constructing `HostServer`, `HostEgressMgr`, `SSL_CTX`, or similar C/FD handles must pair with explicit shutdown/free on *all* paths (including initial dummy structs created before a `reset` helper).
   - **Linux `seccomp-bpf`:** Never call `worker_rt_open` or other seccomp-installing entrypoints in-process inside tests — spawn isolated workers via `zygote_start()` / `spawn_verified_worker()`.
   - **Loopback `epoll` accept queues:** Never reuse one listening socket across mixed aborted-HTTP and HTTPS subtests without draining pending connections or isolating onto dedicated listeners.
7. **Mandatory final stage:** Every roadmap ends with a sequential final stage covering:
   - Locking monotonic ratchets (if applicable)
   - Running [update-docs](../update-docs/SKILL.md) and [make-changes](../make-changes/SKILL.md) for user-facing changes
   - Passing scoped wave verification after the final rebase and confirming every job/test touched by the roadmap passes on `origin/main` CI
   - Finalizing `plans/NNN-<topic-slug>.md` in place (ensure every completed task is `[x]` with its landed SHA, clearly label any deferred or superseded tasks, update the top banner to `COMPLETED`, set `**Completed:** YYYY-MM-DD`, record final verification/CI status, wrap-up summary, and discovered follow-ups in **Agent Notes, Feedback & Plan Evolution** and **Findings, Decisions & Follow-Ups**), and then **committing and landing `plans/NNN-<topic-slug>.md` on `origin/main`** so it stays in `plans/` as a permanent historical log for future agents

---

## Step 4 — Populate the Template & Self-Check

Write the completed roadmap to `<repo-root>/plans/NNN-<topic-slug>.md` using [references/roadmap-template.md](./references/roadmap-template.md):

1. Fill in the working-document banner with the exact canonical path (`plans/NNN-<topic-slug>.md`) and set `**Created:** YYYY-MM-DD`.
2. Pre-seed **Findings, Decisions & Follow-Ups** with key discoveries, constraints, or assumptions observed during Step 1, and leave **Agent Notes, Feedback & Plan Evolution** ready for agents to write into.
3. Add a Mermaid `flowchart TD` **Dependency Graph** using `subgraph` blocks per stage and quoted node labels (e.g., `T11["1.1 Short Label"]`).

Before finishing, run this self-check:
- `NNN` is strictly `max(existing NNN in plans/) + 1` (zero-padded to 3 digits, starting at `001`) and the filename is unique lowercase `kebab-case`.
- Every `Depends on:` edge matches the Mermaid diagram and the dependency graph is acyclic.
- Every path in `Touch scope:` exists in the repository or is explicitly labeled `*(new)*`.
- No two tasks inside the same Parallel Group silently collide on an uncoordinated hotspot file.
- Every `Verify:` command matches a real `Makefile` target, `blood test`, or built tool under `.cache/`, tasks inside a `Parallel Group` carry fast Stage 1 inner-loop checks only (no duplicated full Stage 2 suites on every sibling and no `-k` + full-suite `&&` chains), and each `Parallel Group` has a single `Wave Verify:` gate.
- `git status --short` shows `?? plans/NNN-<topic-slug>.md` (untracked while active) and zero unintended edits to tracked files.

---

## Step 5 — Deliver Summary & Orchestrator Launch Prompt

Respond concisely with:
1. A clickable `file://` link to `<repo-root>/plans/NNN-<topic-slug>.md`.
2. A short overview: number of stages/tasks, parallel capacity, and critical path.
3. A ready-to-paste launch prompt the user can pass to an orchestrator agent with `/goal`, instructing it to:
   - Read `<repo-root>/plans/NNN-<topic-slug>.md`, `.agents/skills/parallel-swarm/SKILL.md`, and `.agents/skills/land-changes/SKILL.md`.
   - Execute the roadmap wave by wave in bootstrapped sibling `git worktree`s (`python3 scripts/worktree_setup.py`), treating `<repo-root>/plans/NNN-<topic-slug>.md` as a writable living working document — keeping it untracked while active, updating checkboxes, claim tags, and landed SHAs, posting cross-agent notes, feedback, and plan adjustments in **Agent Notes, Feedback & Plan Evolution**, and evolving tasks when discoveries warrant (while respecting `AGENTS.md` guardrails).
   - Land cohesive waves onto `origin/main` after scoped wave verification and a 2-auditor adversarial pass (leaving full-workspace CI checks to `origin/main` CI), posting concise, high-signal milestone updates in the main thread on landed waves, measurable wins, and notable audit catches rather than repetitive waiting or verification chatter.
   - Finalize `<repo-root>/plans/NNN-<topic-slug>.md` on completion (updating the banner to `COMPLETED`, adding `**Completed:** YYYY-MM-DD`, `[x]` statuses, landed SHAs, CI status, wrap-up summary, and discovered findings/follow-ups), then **commit and land it in `plans/` on `origin/main`** as a permanent historical log for future agents.
