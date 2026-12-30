# Jam Engineering Guardrails (AGENTS.md)

This repository is a **Blood-first** runtime. Memory safety is a first-class invariant, not an afterthought.

## 1. Language Boundary Policy (3-Tier Architecture: Blood, Precompiled JS/TS, Minimal C)

Choose the right layer before writing code:

| Layer | Where | Use it for |
| --- | --- | --- |
| **Blood** | `packages/*/src/` (`jam_ts`, `jam_web`, `jam_compiler`, `jam_runtime`, `jam`) | Default for host/runtime/compiler/frontend code, **all untrusted byte parsing**, hot byte/buffer loops, crypto, encoding/decoding, URL/HTTP/protocol codecs, state machines, build guards, test harnesses, and OS resource ownership. |
| **Precompiled JS/TS** | `packages/web/builtins/` → `packages/web/src/web_builtins_gen.blood` (`make gen-builtins`) | Default for **JS-facing Web and Node built-in modules** (such as `node:path` and future `node:*` built-ins) that primarily manipulate JS objects, prototypes, callbacks, errors, and Promises—delegating untrusted parsing and hot byte loops to Blood `@c_fn` primitives in `packages/web/src/`. |
| **C** | `packages/runtime/c/` | Strictly minimal, verified shims only: OS/syscall/sandbox/AOT glue, C-library adapters (QuickJS-NG, OpenSSL/BoringSSL), and tiny QuickJS internal/FFI bridges JS cannot express directly. |

- **Optimize for clean FFI boundaries, not artificial C line-count minimization:** Prefer a cohesive, `-Werror`/`clang --analyze`/sanitizer-verified C shim with a narrow FFI boundary over fine-grained raw-pointer FFI ping-pong from Blood—while keeping untrusted parsing, protocol state machines, and resource ownership policy in Blood.
- **Strictly forbidden in `packages/runtime/c/*.c`:**
  - Implementing new Web or Node built-in modules (`node_*_qjs.c` / `web_*_qjs.c`) in C. Write new built-ins in `packages/web/builtins/` (precompiled to QuickJS-NG bytecode via `make gen-builtins`), backed by Blood `@c_fn` primitives in `packages/web/src/` whenever parsing untrusted bytes or running hot byte loops.
  - Parsing untrusted bytes (HTTP/1.1, ELF/Mach-O object linking, JAM1 verification, JSON, URLs, IPC payload codecs).
  - Complex multi-stream state machines, schedulers, or routing tables.
  - Embedding large JavaScript source files as C string literals.
  - Unsafe libc functions (`strcpy`, `strcat`, `sprintf`, `vsprintf`, `gets`, `sscanf`).
  - Adding new `.c`/`.h` files without updating the explicit allowlist in `scripts/check_c.py` and justifying why Blood or precompiled JS/TS cannot do it directly.
- **Repository scripting & internal tools policy:**
  - **Internal developer tools (`tools/*`)** are written in Blood as workspace packages (`tools/wpt`, `tools/node_compat`, `tools/gen_builtins`, `tools/bench`, `tools/bundle_test`, `tools/ts_conformance`, `tools/aot_conformance`).
  - **Repository scripts, CI/release automation, and test/benchmark harnesses** (`scripts/`, `bench/`, `tests/harness/`, `tools/ts_conformance/harness/`) use **stdlib-only Python 3** (Node is invoked only where JS execution parity is explicitly tested; `npm/bin/*.mjs` are the published npm package wrappers).
  - **Shell scripts (`.sh`)** are restricted to minimal OS/bootstrap shims (`scripts/blood-cc-macos.sh`, `scripts/blood-ld-macos.sh`, and remote Ubuntu cloud-init/bootstrap payloads under `bench/box/`: `self-destruct.sh`, `build.sh`, `http-prepare.sh`).

## 2. Mechanical Verification Gates

All changes **MUST** pass every gate before landing:

1. `make check` — runs `make check-c` (`scripts/check_c.py`) and `blood check` (note `blood lint` runs under `make lint` and `make test`).
2. `make check-c` (`scripts/check_c.py`) — enforces:
   - Exact allowlist of `packages/runtime/c/*.c` and `packages/runtime/c/*.h` files (new `node_*_qjs.c` / `web_*_qjs.c` built-in files are frozen).
   - **C LOC ratchets** (`MAX_FIRST_PARTY_C_LOC` and `MAX_BUILTIN_QJS_C_LOC`): total first-party C LOC and built-in QJS C LOC may only stay flat or decrease.
   - Zero forbidden unsafe C APIs.
   - Zero warnings under `clang -std=c11 -Wall -Wextra -Wshadow -Wconversion -Wundef -Wformat=2 -Werror` on all first-party `packages/runtime/c/*.c` files (with `-isystem packages/runtime/vendor/quickjs-ng`).
   - Zero warnings from Clang Static Analyzer (`clang --analyze`) on all first-party `packages/runtime/c/*.c` files.
3. `make check-builtins` — verifies `packages/web/src/web_builtins_gen.blood` matches `packages/web/builtins/` byte-for-byte and stays in sync with `packages/compiler/src/bundler/resolve.blood` (also checked automatically by `tools/gen_builtins` tests in `make test`).
4. `make test` — runs `check` + `blood lint` + `blood test` (including `jam_gen_builtins` freshness and module-load tests).
5. `make test-san` — runs `blood test --asan` and `blood test --ubsan`. Required before merging any change touching `packages/runtime/c/`, FFI, or LLVM codegen.

## 3. Test Organization & Formal Verification

- **Module-named sibling tests (Blood convention):** Place tests in sibling `*_tests.blood` files beside the module they test (e.g., `packages/runtime/src/host/http_host_tests.blood` for `packages/runtime/src/host/http_host.blood`, `packages/runtime/src/ipc/worker_loop_tests.blood` for `packages/runtime/src/ipc/worker_loop.blood`). This matches Blood's sibling test auto-discovery convention.
- **Never name test files or test titles after ephemeral milestones** (no `milestone*_tests.blood`, no `m0`/`m1`/`m2` prefixes).
- **Explicit state machines & `pkg/verify`:** Model stateful protocol/connection/stream lifecycles as pure Blood structs/enums with `requires` contracts, and verify them with `pkg/verify` (`verify.spec` exhaustive exploration, temporal liveness, SUT conformance, mutation checks, and `verify.property` fuzzing).
- **Deterministic tests only (no sleeps, timers, or wall-clock races):**
  - Never use `sleep`, `usleep`, `time.sleep`, `setTimeout`/`setInterval` delays, or tight fixed poll-iteration loops (`for _ in 0..N`) to coordinate concurrency, ordering, or readiness in tests.
  - Use explicit synchronization seams instead: controlled `socketpair`/IPC peers (holding requests open until assertions observe queued/in-flight state), streaming request bodies (`OP_REQ_HEAD` without `REQ_FLAG_NO_BODY`), channels/barriers, atomic multi-frame writes, or completion callbacks (resolving a Promise once all expected items finish).
  - Use synthetic timestamps or virtual clocks to test timeouts, idle sweeps, and scheduler deadlines (for example `hs_coarse_sweep(mut hs, deadline_ns)`, `hs_drain_waiters(mut hs, deadline_ns)`, and `ws_pop_due(mut ws, virtual_now_ns)`).
  - Never add tight wall-clock latency or elapsed-time assertions (for example `elapsed_ms < 250`/`350`/`500`) in unit or e2e tests; performance gates belong exclusively in `tools/bench` on isolated hardware (§7).
  - **Narrow exception for OS timer preemption tests:** Tests that directly exercise `ITIMER_VIRTUAL`/`ITIMER_REAL`, `setTimeout`/`setInterval`, or `AbortSignal.timeout` must pair preemption budgets with infinite or unresolved work (`while (true) {}` or `new Promise(() => {})`) so outcomes never race a competing timer, and must use generous multi-second safety deadlines (including ASan/UBSan headroom) for all unrelated requests and I/O waits.

## 4. Roadmap, Milestone & Feature Workflow

- **Roadmap (`ROADMAP.md`) conventions:**
  - Track **remaining (unshipped) work only** in `ROADMAP.md` at the repository root. Prune completed milestones rather than keeping a "Current Baseline" or shipped log there (shipped capabilities belong in `README.md`, `DEVELOPMENT.md`, and `CHANGELOG.md`).
  - Always **number milestones sequentially from `Milestone 1`** (`## Milestone 1 — ...`, `## Milestone 2 — ...`, etc.). Never use unnumbered headings like `## Next Milestone`, decimal gaps (`4.5`), or stale historical numbering after pruning earlier milestones.
  - Whenever milestones are added, reordered, or pruned, renumber remaining milestones sequentially from `Milestone 1` and update active cross-references across the repo (especially `DESIGN.md` and `tools/wpt/manifest.json` `"reason"` fields).
  - Format each milestone with `- [ ]` checklists referencing concrete packages/paths and a bold `**Acceptance:**` verification criterion; keep cross-cutting invariants in `## Shared Invariants for Remaining Work`.
- **Before writing code for any new feature or milestone:**
  1. State the exact files to add/modify and the language of each file.
  2. List any new FFI symbol in `packages/runtime/package.blood` and explain why Blood cannot implement it directly.
  3. Keep C shims cohesive with narrow FFI boundaries; keep untrusted byte parsing, protocol state machines, and ownership policy in Blood.

## 5. Git & Worktree Workflow

- **Keep `main` checked out and synced in the main repository directory:** The primary repository checkout (the main worktree, e.g., `jam/`) **MUST always remain on the `main` branch**, clean, and fast-forwarded in sync with `origin/main`. Never switch branches (`git checkout`/`git switch`), edit files, stage changes, or commit directly inside the main repository directory. Sync it before starting new work and immediately after merging any PR:
  ```sh
  git fetch origin --prune && git pull --ff-only origin main
  ```
- **Develop every feature, fix, or docs change in an independent `git worktree`:** Create a dedicated sibling worktree and new branch from `origin/main` for every task so the main checkout stays untouched and concurrent agents never collide:
  ```sh
  git worktree add --no-track -b <topic> ../jam-<topic> origin/main
  ```
  Do all editing, building, testing, committing, and pushing from inside `../jam-<topic>` (never modify or delete sibling worktrees belonging to other tasks).
- **Clean landing via pull request:** `main` is protected by a GitHub ruleset requiring pull requests and the `CI Gate` check (with deletions and force pushes blocked; `v*` release tags are likewise protected from deletion and force-updates). Once local verification gates pass, push the worktree branch (`git push -u origin <topic>`), open a PR targeting `main`, wait for `CI Gate` to pass, merge the PR (squash, rebase, or merge), immediately fast-forward `main` in the main repository directory (`git fetch origin --prune && git pull --ff-only origin main`), and clean up the finished worktree and local branch (`git worktree remove ../jam-<topic>` and `git branch -D <topic>`).
- **Internal developer tools:** Keep internal dev/test CLIs in separate workspace packages under `tools/` (such as `tools/wpt` → `.cache/jam-wpt` using `tools/wpt/manifest.json` and setup via `scripts/setup_wpt.py`, `tools/node_compat` → `.cache/jam-node-compat`, `tools/gen_builtins` → `.cache/jam-gen-builtins`, `tools/bench` → `.cache/jam-bench`, `tools/ts_conformance` → `.cache/jam-ts-conformance` running from `tools/ts_conformance/harness/`, and `tools/aot_conformance` → `.cache/jam-aot-conformance`) rather than exposing them on the public `jam` CLI (`packages/cli/src/main.blood`).

## 6. Release Notes (`.changes/`)

- **Add a change file for user-facing changes:** Place `.changes/[major|minor|patch].<short-description>.md` at the repository root in the same PR/change (for example `.changes/patch.fix-url-setter.md`). Skip change files for purely internal refactors, test-only changes, or CI tweaks with no user-visible impact.
- **Bump rules:** While on `0.x`, use `minor.` for new features and breaking changes (prefixing breaking-change text with `BREAKING CHANGE: `) and `patch.` for bug fixes. On `1.0+`, use standard semver (`major.` for breaking changes prefixed with `BREAKING CHANGE: `, `minor.` for features, `patch.` for fixes).
- **Formatting:** Write concise, plain, user-facing changelog copy. Do not start with `- ` or `* ` bullets, do not manually add PR or issue links (release tooling adds attribution automatically), and only use heading levels 4–6 (`####`–`######`) outside fenced code blocks. Follow `.agents/skills/make-changes/SKILL.md`.
- **No manual version bumps in routine PRs:** Do not manually edit `npm/package.json`, `packages/*/package.blood`, `packages/cli/src/version.blood`, or `CHANGELOG.md` — the automated `Release vX.Y.Z` PR workflow (`release-pr/main` -> `main`) consumes `.changes/*.md` and keeps all 7 version files in lockstep.
- **Verify locally:** Run `make changes-validate` and `make changes-preview` after adding or editing change files.
- **No AI/agent attribution:** Do not include AI or agent branding/attribution (`Generated by`, `Co-authored-by`, etc.) in commits, PRs, `.changes/` entries, or release notes.

## 7. Benchmarking Policy (Dedicated Linux Box)

- **Official benchmarks require an isolated Linux box:** Run all official benchmarks and paired A/B comparisons on a dedicated Hetzner Cloud Linux server (default `ccx33`) using the `jam-bench` project via `bench/box/benchbox` and follow [`.agents/skills/run-benchmark/SKILL.md`](.agents/skills/run-benchmark/SKILL.md).
- **Local benchmarks are directional only:** Light/quick local benchmarks (e.g., `make bench BENCH_ARGS="200 8 3"`, `python3 bench/compare.py`) may be run locally during development to get quick directional numbers, but must never be reported as official benchmark results.
- **Cleanup and secret hygiene:** Always destroy provisioned Hetzner servers (`bench/box/benchbox destroy`) and confirm deletion (`bench/box/benchbox list`) using an `EXIT` trap. Never print or commit `HCLOUD_TOKEN` or `~/.config/jam-bench/hcloud-token`, and never modify shared `jam-bench` project resources (snapshots, firewall, SSH key) or sessions belonging to other repos.

## 8. Documentation Updates (`docs/`)

- **Keep docs updated in the same PR:** Whenever adding a new feature or modifying/removing an existing user-facing feature, do a quick scan through `docs/` (and `README.md`, `examples/`, `DEVELOPMENT.md`, `DESIGN.md`, and `ROADMAP.md` as applicable) and update all affected documentation in the same PR following [`.agents/skills/update-docs/SKILL.md`](.agents/skills/update-docs/SKILL.md).
- **Large features:** Add a new numbered chapter in `docs/` (updating `docs/README.md`, adjacent prev/next footers, and cross-references) when a major subsystem or workflow does not fit cleanly into an existing chapter.
- **Editorial guardrails:** Keep `docs/` and `README.md` focused on current shipped behavior in plain, user-facing language (no internal jargon or milestone numbers), and keep Appendices A and B synchronized with implemented Web and Node.js APIs.
