# Jam Engineering Guardrails (AGENTS.md)

This repository is a **Blood-first** runtime with a **strict 3-tier architecture**: Blood systems/codecs/compiler, precompiled TypeScript Web APIs, and minimal C shims. Memory safety is a first-class invariant, not an afterthought.

## 1. Current Scope Lock & The 6 Core Guidelines

**Current focus:** **Web APIs** (WPT-ratcheted) and the **AOT Compiler** (`tools/aot_conformance`-ratcheted). `node:*` built-ins are **explicitly deferred / out of scope** until Web APIs and AOT hit target.

| Layer | Where | Use it for |
| --- | --- | --- |
| **Blood** | `packages/*/src/` (`jam_ts`, `jam_web`, `jam_compiler`, `jam_runtime`, `jam`) | Default for host/runtime/compiler/frontend code, **all untrusted byte parsing**, hot byte/buffer loops, crypto, encoding/decoding, URL/HTTP/protocol codecs, AOT runtime helpers (`web_aot_ops.blood`), state machines, handle tables (`WebHandleTable`), build guards, and OS resource ownership. |
| **Precompiled TS** | `packages/web/builtins/web/*.ts` → `packages/web/src/web_builtins_gen.blood` (`make gen-builtins`) | Default for **ALL JS-facing Web APIs** (classes, prototypes, WebIDL coercion, Promises, iterators, `DOMException`, `URL`, `TextEncoder`/`TextDecoder`, `EventTarget`, `AbortSignal`, `ReadableStream`, `Headers`, `Request`, `Response`, `FormData`, `SubtleCrypto`, `structuredClone`, `console`, timers). Delegating untrusted parsing and hot byte loops to Blood `@c_fn` primitives in `packages/web/src/`. |
| **C** | `packages/runtime/c/` | Verified shims kept as small and focused as practical (write C freely when genuinely needed, but exercise caution so C does not balloon into Blood or TypeScript territory): OS/syscall/sandbox glue (`os_shim.c`, `sandbox_*.c`, `seccomp_bpf.c`, `zygote.c`), C-library adapters (`crypto_shim.c`), QuickJS engine adapter (`qjs_adapter.c`), AOT bump arena/vtable (`aot_abi.c`), and the **single flat op-bridge** (`web_ops.c`). |

### Core Guidelines (Non-Negotiable)
1. **Zero JS-API logic in C:** All JS-facing Web APIs live in precompiled TypeScript. `packages/runtime/c/web_ops.c` only exposes flat primitive/byte ops bridging QuickJS to Blood `@c_fn`s — zero custom QuickJS class definitions (`JSClassDef`/`JS_NewClass`/`JS_NewClassID`/`JS_SetOpaque`), zero `JS_Eval`, zero raw libc `malloc`/`calloc`/`realloc`.
2. **Precompiled TS with captured primordials:** Every Web API lives in `packages/web/builtins/web/*.ts` compiled to QuickJS-NG bytecode via `make gen-builtins`. Bootstrap factories receive a private `ops` object (never attached to `globalThis`) and capture intrinsics (`Object`, `Error`, `TypeError`, `Promise`, `Uint8Array`, `Array`, etc.) once at startup before user code runs.
3. **Single source of truth in Blood:** Untrusted byte parsing, codecs, crypto/header validation, ring buffers, opaque handle tables (`WebHandleTable`), and AOT-accelerated string/JSON/number helpers live **once** in `packages/web/src/*.blood` as `@c_fn`s. QuickJS built-ins call them via `web_ops.c`; AOT LLVM code calls the **exact same `@c_fn`** via `JamHostApi`.
4. **Strict diet for `aot_abi.c`:** `aot_abi.c` is strictly `JamArena`, `JamSchedOutbox`, `JamHostApi` vtable wiring, QuickJS deopt/boxing guards, and `_Static_assert` ABI layout locks. Zero byte parsing, string manipulation, UTF-8 decoding, or JSON escaping in C.
5. **Hard scope lock:** Do not add `node:*` built-in modules or unrequested host-networking rewrites while Web API and AOT ratchets are being climbed.
6. **Never weaken a ratchet:** Never lower `tools/wpt/ratchet.json` or `tools/aot_conformance/ratchet.json` floors, never add new WPT `xfail`/`skip` entries for regressing suites, never downgrade an AOT case's tier, and never suppress compiler/analyzer/sanitizer warnings. `python3 scripts/check_ratchets.py --monotonic-only --base origin/main` (included in `make verify`) enforces monotonicity locally before pushing and in CI on both `main` pushes and PRs. Test262/AOT conformance exclusions are permitted *only* for cases that deliberately test banned `eval`/`new Function`/`with`, mutating frozen built-in prototypes, or cross-request mutable global persistence, and every exclusion must be explicitly documented.

### Worker JS Dialect & Ephemeral Request Model
1. **Strict closed-world ESM only:** `eval`, `new Function`, and `with` are disallowed in Jam workers and rejected at compile time.
2. **Frozen built-in prototypes at startup:** Standard built-in prototypes and intrinsic namespaces (`Object.prototype`, `Array.prototype`, `String.prototype`, `Number.prototype`, `Boolean.prototype`, `Function.prototype`, `TypedArray.prototype`, `DataView.prototype`, `Map.prototype`, `Set.prototype`, `Promise.prototype`, `RegExp.prototype`, `Error.prototype`, `Math`, `JSON`) are frozen at startup — no runtime monkey-patching of standard intrinsics or `Object.setPrototypeOf` on built-ins.
3. **Two-lifetime memory model & ephemeral request globals:** Module initialization runs once at startup into an immutable/CoW-shared post-init heap. All request-time JS allocations (objects, arrays, closures, strings, class instances, `JSON.parse` trees, `Map`/`Set`, `Promise`/async frames) live in **`JamArena` by default** — even when dynamic, polymorphic, or escaping across functions — with `O(1)` bulk reset at request end (QuickJS-NG is strictly a cold fallback/interop hatch). Between requests, mutable module slots (`mod_cell_vals`) and any dirty-startup undo log (e.g. `RegExp.lastIndex`) are reset to their post-init snapshot so request-scoped arena pointers never dangle or leak across requests.

- **Strictly forbidden in `packages/runtime/c/` (`.c` and `.h`):**
  - `JS_Eval()` anywhere outside `packages/runtime/c/qjs_adapter.c`.
  - `JSClassDef`, `JS_NewClass`, `JS_NewClassID`, or `JS_SetOpaque` anywhere in first-party C/H.
  - `malloc`, `calloc`, or `realloc` inside `packages/runtime/c/web_ops.{c,h}`.
  - Parsing untrusted bytes (HTTP/1.1, ELF/Mach-O object linking, JAM1 verification, JSON, URLs, Base64, UTF-8, IPC payload codecs).
  - Unsafe libc functions (`strcpy`, `strcat`, `sprintf`, `vsprintf`, `gets`, `sscanf`, `system`, `popen`, `mktemp`, `tmpnam`).
  - Adding new `.c`/`.h` files outside `packages/runtime/c/`. (There is no hard line-count cap on first-party C — feel free to write C when genuinely needed, but exercise caution, write as little C as practical, and verify logic does not belong in Blood or precompiled TS so C does not balloon.)
- **Repository scripting & internal tools policy:**
  - **Internal developer tools (`tools/*`)** are written in Blood as workspace packages (`tools/wpt`, `tools/gen_builtins`, `tools/bench`, `tools/bundle_test`, `tools/ts_conformance`, `tools/aot_conformance`).
  - **Repository scripts, CI/release automation, and test/benchmark harnesses** (`scripts/`, `bench/`, `tests/harness/`, `tools/ts_conformance/harness/`) use **stdlib-only Python 3**.
  - **Shell scripts (`.sh`)** are restricted to minimal OS/bootstrap shims (`scripts/blood-cc-macos.sh`, `scripts/blood-ld-macos.sh`, and remote Ubuntu cloud-init payloads under `bench/box/`).

## 2. Mechanical Verification Gates

**Scoped Local Verification:** Run the minimum set of checks covering the code you actually changed; leave the full cross-platform test matrix, full-workspace sanitizers (`make test-san`), release packaging/size (`make package && make check-size`), and unrelated suites to CI (`.github/workflows/ci.yml`), which runs them in parallel on every non-docs push to `main` and PR. **Fail fast in two stages:** run `blood check <pkgs>` + targeted `TEST_ARGS="-k ..."` (and `make check-c` for C) before chaining heavy gates (`make test-pkg-san`, `make aot-conformance`, `make test-apps`, `make package`).

**Do NOT run `make verify-full` as a routine pre-push gate** — it runs every CI job serially on one machine and is slower than CI. Keep `make verify-full` strictly opt-in (e.g., if explicitly requested by the user or before cutting a major release).

- **Docs, skills, markdown, or `.changes/` only** (matching `ci.yml`'s `is_docs_only` allowlist without deleting `README.md`, `LICENSE`, or `THIRD-PARTY-NOTICES.md`): run `make changes-validate` (if `.changes/` changed) and verify relative links/references. Do **not** run any builds, `blood`, `make test`, `make check-c`, or `make verify-full`.
- **Scripts, harnesses, or CI/config only** (`scripts/`, `.github/`, `tests/harness/`, `bench/`): syntax-check/run the modified script(s) directly (e.g., `python3 -m py_compile <file>` plus the affected check such as `make check-c`, `make changes-validate`, or `python3 scripts/check_ratchets.py --monotonic-only --base origin/main`).
- **Code changes — scoped minimum checks by touched area:**
  - Always when relevant (<1s): `python3 scripts/check_ratchets.py --monotonic-only --base origin/main` (if `tools/{wpt,aot_conformance}/{ratchet,manifest}.json` changed) and `make changes-validate` (if `.changes/` or version files changed).
  - `packages/ts/`: `make test-pkg PKG="jam_ts"` (+ `make ts-upstream` if parser/binder/emitter parity changed)
  - `packages/web/src/`: `make test-pkg PKG="jam_web"` (+ `make wpt WPT_ARGS="--filter <area>"` if Web API behavior changed; + `make aot-conformance` if `web_aot_ops.blood` changed)
  - `packages/web/builtins/`: `make gen-builtins && make check-builtins` + `make wpt WPT_ARGS="--filter <area>"` (or full `make wpt` for shared bootstrap/primordials)
  - `packages/compiler/`: `make test-pkg PKG="jam_compiler"` + `make aot-conformance` (may filter with `AOT_CONFORMANCE_ARGS` while iterating; run full `make aot-conformance` before pushing lowering/codegen/ABI changes)
  - `packages/runtime/src/`: `make test-pkg PKG="jam_runtime"` (+ `make test-apps` if bundler/CLI/HTTP E2E behavior changed)
  - `packages/runtime/c/`: `make check-c` + `make test-pkg PKG="jam_runtime"` + `make test-pkg-san PKG="jam_runtime"` (targeted ASan/UBSan on C/FFI edits)
  - `packages/cli/`: `make test-pkg PKG="jam"` + `make build` (+ `make test-apps` if CLI commands/flags/bundling changed)
  - `tools/wpt/`: `make test-pkg PKG="jam_wpt"` (or filtered `make wpt`) + `make check-ratchets` if `ratchet.json` changed
  - `tools/aot_conformance/`: `make test-pkg PKG="jam_aot_conformance"` + `make aot-conformance` (+ `make check-ratchets` if `ratchet.json` changed)
  - Cross-package API/ABI changes: `blood check` across the workspace + `make test-pkg PKG="<changed and direct dependent pkgs>"` + affected conformance suite
  - Packaging / binary-size risk (`scripts/package.py`, `scripts/binary_size_budgets.json`, or large codegen/web cuts): `make package && make check-size`

Individual gates:

1. `make test-pkg PKG="<pkg>"` — default scoped local gate: runs `blood check`, `blood lint`, and `blood test` for only the specified package(s) (pass `TEST_ARGS="-k ..."` to filter further).
2. `make test-pkg-san PKG="<pkg>"` — targeted ASan and UBSan run for the specified package(s) (use for `packages/runtime/c/` or FFI edits).
3. `make check-c` (`scripts/check_c.py`) — checks and reports:
   - First-party C/H confined to `packages/runtime/c/` (`.c`/`.h` only).
   - Reports total first-party C LOC for visibility (informational only — no hard line-count cap; exercise caution so C does not balloon).
   - Structural bans (`JS_Eval` outside `qjs_adapter.c`, `JSClassDef`/opaque/`malloc` inside `web_ops.c`) and zero diagnostic-suppression pragmas (comment-stripped).
   - Zero warnings under `clang -std=c11 -Wall -Wextra -Wshadow -Wconversion -Wundef -Wformat=2 -Werror`, zero forbidden unsafe libc imports via `nm -u`, and zero `clang --analyze` findings.
4. `make check-builtins` — verifies `packages/web/src/web_builtins_gen.blood` matches `packages/web/builtins/` byte-for-byte and enforces hygiene checks (no `eval()`, `new Function()`, or `node:*` imports).
5. `make check-ratchets` (`scripts/check_ratchets.py`) — verifies `tools/wpt/ratchet.json` and `tools/aot_conformance/ratchet.json` against live `.cache/jam-wpt --json` and `.cache/jam-aot-conformance --json` outputs (and monotonicity vs `--base origin/main` in CI on both `main` pushes and PRs).
6. Full-workspace / CI-mirror targets (not routine local pre-push gates): `make check`, `make test` (`check` + `blood lint` + `blood test --all-reaching`), `make test-san` (full-workspace ASan + UBSan; run by CI via `san_re` in `.github/workflows/ci.yml`), `make verify` (full-workspace tests + ratchets), and `make verify-full` (optional serial mirror of all CI jobs — slow).

## 3. Test Organization & Formal Verification

- **Module-named sibling tests (Blood convention):** Place tests in sibling `*_tests.blood` files beside the module they test.
- **Never name test files or test titles after ephemeral milestones** (no `milestone*_tests.blood`, no `m0`/`m1`/`m2` prefixes).
- **Explicit state machines & `pkg/verify`:** Model stateful protocol/connection/stream/handle lifecycles as pure Blood structs/enums with `requires` contracts, and verify them with `pkg/verify` (`verify.spec` exhaustive exploration, temporal liveness, SUT conformance, mutation checks, and `verify.property` fuzzing).
- **Deterministic tests only (no sleeps, timers, or wall-clock races):**
  - Use explicit synchronization seams, synthetic timestamps, or virtual clocks.
  - Never add tight wall-clock latency assertions in unit/e2e tests; performance gates belong exclusively in `tools/bench` on isolated hardware (§7).
  - Narrow exception for OS timer preemption tests paired with infinite/unresolved work and generous safety deadlines.

## 4. Roadmap & Feature Workflow

- For multi-step or multi-agent efforts, generate a uniquely named, 3-digit sequentially numbered roadmap under `plans/` (`plans/NNN-<topic-slug>.md`) via [`.agents/skills/make-plans/SKILL.md`](.agents/skills/make-plans/SKILL.md). Keep it untracked while active, then finalize and commit it to `plans/` on `main` upon completion as a permanent historical log for future agents.
- **When writing code touching `packages/runtime/c/`:** There is no hard C line-count limit — feel free to write C when genuinely necessary — but exercise caution so C does not balloon: pause to check whether the logic (or part of it) belongs in Blood (`packages/web/` or `packages/runtime/`) or precompiled TypeScript (`packages/web/builtins/web/`), and keep C additions as small and focused as practical.

## 5. Git & Push-to-main Workflow

- **Default workflow — push directly to `main`:** Run the **scoped checks matching the changed files** (re-running only affected checks if rebasing onto `origin/main` touched overlapping code) and complete a **proportional audit** per [`.agents/skills/land-changes/SKILL.md`](.agents/skills/land-changes/SKILL.md) before pushing directly to `origin/main`. Do not run `make verify-full` routinely; CI runs the full cross-platform matrix, sanitizers, E2E apps, and packaging in parallel after push. Never force-push `main`.
- **Working directly on `main` vs. sibling `git worktree`s:**
  - For straightforward single-stream changes, you may edit, verify, commit, and push directly on `main` in the primary repository checkout (rebasing onto `origin/main` first if needed).
  - For parallel sessions, multi-agent work, or longer experiments, use an isolated sibling `git worktree` (`git worktree add --no-track -b <topic> ../jam-<topic> origin/main`), run `python3 scripts/worktree_setup.py` when WPT or `make test-apps` is needed (`--no-pnpm` for WPT-only), and follow [`.agents/skills/parallel-swarm/SKILL.md`](.agents/skills/parallel-swarm/SKILL.md) (keep coordinators read-light by routing audit fixes back to owning workers via `send_message`, reuse a warm worker worktree for wave integration so `.cache/` stays warm, run two-stage fail-fast verification, audit finished workers early, spawn a dedicated worker for red `origin/main` CI fixes, and use compact Blood emitter helpers). When ready to land directly onto `main`, rebase onto `origin/main` (`GIT_EDITOR=true git rebase --continue` for non-interactive conflict resolution), re-run only the scoped checks covering affected files if upstream touched overlapping code (plus `make gen-builtins` if builtins changed), push directly (`git push origin HEAD:main`), fast-forward the primary checkout (`git -C <main-repo-dir> pull --ff-only origin main`), and remove the finished worktree and branch.
- **Post-push CI & Pull Requests:**
  - CI runs on every push to `main`, on the automated Release PR (`release-pr/main` → `main`), and on external/manual PRs. If a direct push breaks `main` CI, fixing or reverting it is top priority. Before merging a Release PR, confirm `main` CI and the Release PR's `CI Gate` are both green.
  - Pull requests remain used for external contributor changes (enforced by GitHub's `Protect main` ruleset), automated Release PRs, and when explicitly requested by the user.

## 6. Release Notes (`.changes/`)

- Add `.changes/[major|minor|patch].<short-description>.md` for user-facing changes (plain prose, no leading bullets, no manual PR/issue links, no manual version bumps, no AI attribution).
- Verify with `make changes-validate` and `make changes-preview`.

## 7. Benchmarking Policy (Dedicated Linux Box)

- Official benchmarks and paired A/B comparisons require a dedicated Hetzner Cloud Linux server via `bench/box/benchbox` following [`.agents/skills/run-benchmark/SKILL.md`](.agents/skills/run-benchmark/SKILL.md).
- Local benchmarks are directional only. Always destroy provisioned servers and never expose `HCLOUD_TOKEN`.

## 8. Documentation Updates (`docs/`)

- Update affected docs in the same change (commit/push or PR) as user-facing feature changes following [`.agents/skills/update-docs/SKILL.md`](.agents/skills/update-docs/SKILL.md).
