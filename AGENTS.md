# Jam Engineering Guardrails (AGENTS.md)

This repository is a **Blood-first** runtime with a **strict 3-tier architecture**: Blood systems/codecs/compiler, precompiled TypeScript Web APIs, and minimal C shims. Memory safety is a first-class invariant, not an afterthought.

## 1. Current Scope Lock & The 6 Core Guidelines

**Current focus:** **Web APIs** (WPT-ratcheted) and the **AOT Compiler** (`tools/aot_conformance`-ratcheted). `node:*` built-ins are **explicitly deferred / out of scope** until Web APIs and AOT hit target.

| Layer | Where | Use it for |
| --- | --- | --- |
| **Blood** | `packages/*/src/` (`jam_ts`, `jam_web`, `jam_compiler`, `jam_runtime`, `jam`) | Default for host/runtime/compiler/frontend code, **all untrusted byte parsing**, hot byte/buffer loops, crypto, encoding/decoding, URL/HTTP/protocol codecs, AOT runtime helpers (`web_aot_ops.blood`), state machines, handle tables (`WebHandleTable`), build guards, and OS resource ownership. |
| **Precompiled TS** | `packages/web/builtins/web/*.ts` → `packages/web/src/web_builtins_gen.blood` (`make gen-builtins`) | Default for **ALL JS-facing Web APIs** (classes, prototypes, WebIDL coercion, Promises, iterators, `DOMException`, `URL`, `TextEncoder`/`TextDecoder`, `EventTarget`, `AbortSignal`, `ReadableStream`, `Headers`, `Request`, `Response`, `FormData`, `SubtleCrypto`, `structuredClone`, `console`, timers). Delegating untrusted parsing and hot byte loops to Blood `@c_fn` primitives in `packages/web/src/`. |
| **C** | `packages/runtime/c/` | Strictly minimal, verified shims only: OS/syscall/sandbox glue (`os_shim.c`, `sandbox_*.c`, `seccomp_bpf.c`, `zygote.c`), C-library adapters (`crypto_shim.c`), QuickJS engine adapter (`qjs_adapter.c`), AOT bump arena/vtable (`aot_abi.c`), and the **single flat op-bridge** (`web_ops.c`). |

### Core Guidelines (Non-Negotiable)
1. **Zero JS-API logic in C:** All JS-facing Web APIs live in precompiled TypeScript. `packages/runtime/c/web_ops.c` only exposes flat primitive/byte ops bridging QuickJS to Blood `@c_fn`s — zero custom QuickJS class definitions (`JSClassDef`/`JS_NewClass`/`JS_NewClassID`/`JS_SetOpaque`), zero `JS_Eval`, zero raw libc `malloc`/`calloc`/`realloc`.
2. **Precompiled TS with captured primordials:** Every Web API lives in `packages/web/builtins/web/*.ts` compiled to QuickJS-NG bytecode via `make gen-builtins`. Bootstrap factories receive a private `ops` object (never attached to `globalThis`) and capture intrinsics (`Object`, `Error`, `TypeError`, `Promise`, `Uint8Array`, `Array`, etc.) once at startup before user code runs.
3. **Single source of truth in Blood:** Untrusted byte parsing, codecs, crypto/header validation, ring buffers, opaque handle tables (`WebHandleTable`), and AOT-accelerated string/JSON/number helpers live **once** in `packages/web/src/*.blood` as `@c_fn`s. QuickJS built-ins call them via `web_ops.c`; AOT LLVM code calls the **exact same `@c_fn`** via `JamHostApi`.
4. **Strict diet for `aot_abi.c`:** `aot_abi.c` is strictly `JamArena`, `JamSchedOutbox`, `JamHostApi` vtable wiring, QuickJS deopt/boxing guards, and `_Static_assert` ABI layout locks. Zero byte parsing, string manipulation, UTF-8 decoding, or JSON escaping in C.
5. **Hard scope lock:** Do not add `node:*` built-in modules or unrequested host-networking rewrites while Web API and AOT ratchets are being climbed.
6. **Never weaken a ratchet:** Never raise `scripts/check_c.py` LOC ceilings, never lower `tools/wpt/ratchet.json` or `tools/aot_conformance/ratchet.json` floors, never add new WPT `xfail`/`skip` entries for regressing suites, never downgrade an AOT case's tier, and never suppress compiler/analyzer/sanitizer warnings. `python3 scripts/check_ratchets.py --monotonic-only --base origin/main` (included in `make verify`) enforces monotonicity locally before pushing and in CI on both `main` pushes and PRs.

- **Strictly forbidden in `packages/runtime/c/` (`.c` and `.h`):**
  - `JS_Eval()` anywhere outside `packages/runtime/c/qjs_adapter.c`.
  - `JSClassDef`, `JS_NewClass`, `JS_NewClassID`, or `JS_SetOpaque` anywhere in first-party C/H.
  - `malloc`, `calloc`, or `realloc` inside `packages/runtime/c/web_ops.{c,h}`.
  - Parsing untrusted bytes (HTTP/1.1, ELF/Mach-O object linking, JAM1 verification, JSON, URLs, Base64, UTF-8, IPC payload codecs).
  - Unsafe libc functions (`strcpy`, `strcat`, `sprintf`, `vsprintf`, `gets`, `sscanf`, `system`, `popen`, `mktemp`, `tmpnam`).
  - Adding new `.c`/`.h` files without updating the explicit allowlist in `scripts/check_c.py` and justifying why Blood or precompiled TS cannot do it directly.
- **Repository scripting & internal tools policy:**
  - **Internal developer tools (`tools/*`)** are written in Blood as workspace packages (`tools/wpt`, `tools/gen_builtins`, `tools/bench`, `tools/bundle_test`, `tools/ts_conformance`, `tools/aot_conformance`).
  - **Repository scripts, CI/release automation, and test/benchmark harnesses** (`scripts/`, `bench/`, `tests/harness/`, `tools/ts_conformance/harness/`) use **stdlib-only Python 3**.
  - **Shell scripts (`.sh`)** are restricted to minimal OS/bootstrap shims (`scripts/blood-cc-macos.sh`, `scripts/blood-ld-macos.sh`, and remote Ubuntu cloud-init payloads under `bench/box/`).

## 2. Mechanical Verification Gates

Every non-docs change **MUST** pass `make verify-full` locally before pushing to `main` (or opening/merging a PR). Strictly docs-only changes (matching the `ci.yml` docs-only allowlist without deleting `README.md`, `LICENSE`, or `THIRD-PARTY-NOTICES.md`) only need `make changes-validate` (if `.changes/` changed) plus link/reference checks.

- `make verify-full` — **required pre-push gate for all non-docs changes**; runs `make verify`, `make test-san`, `make test-apps`, `make package`, and `make check-size` sequentially.
- `make verify` — fast inner-loop check while iterating (runs `check_ratchets.py --monotonic-only --base origin/main`, `make changes-validate`, `make test`, and `make check-ratchets`); never a substitute for `make verify-full` before pushing.

Individual gates:

1. `make check` — runs `make check-c`, `make check-builtins`, and `blood check`.
2. `make check-c` (`scripts/check_c.py`) — enforces:
   - Exact allowlist of `packages/runtime/c/*.c` and `packages/runtime/c/*.h` files (`ALLOWED_FILES`).
   - **Total AND per-file C LOC ratchets** (`MAX_FIRST_PARTY_C_LOC` and `PER_FILE_MAX_LOC`).
   - Structural bans (`JS_Eval` outside `qjs_adapter.c`, `JSClassDef`/opaque/`malloc` inside `web_ops.c`).
   - Zero forbidden unsafe C APIs and zero diagnostic-suppression pragmas.
   - Zero warnings under `clang -std=c11 -Wall -Wextra -Wshadow -Wconversion -Wundef -Wformat=2 -Werror` and `clang --analyze`.
3. `make check-builtins` — verifies `packages/web/src/web_builtins_gen.blood` matches `packages/web/builtins/` byte-for-byte and enforces hygiene checks (no `eval()`, `new Function()`, or `node:*` imports).
4. `make check-ratchets` (`scripts/check_ratchets.py`) — verifies `tools/wpt/ratchet.json` and `tools/aot_conformance/ratchet.json` against live `.cache/jam-wpt --json` and `.cache/jam-aot-conformance --json` outputs (and monotonicity vs `--base origin/main` locally via `make verify` and in CI on both `main` pushes and PRs).
5. `make test` — runs `check` + `blood lint` + `blood test`.
6. `make test-san` — runs `blood test --asan` and `blood test --ubsan`. Always run locally via `make verify-full` for every non-docs change; CI gates its `sanitizers` job on the `san_re` path filter in `.github/workflows/ci.yml`.

## 3. Test Organization & Formal Verification

- **Module-named sibling tests (Blood convention):** Place tests in sibling `*_tests.blood` files beside the module they test.
- **Never name test files or test titles after ephemeral milestones** (no `milestone*_tests.blood`, no `m0`/`m1`/`m2` prefixes).
- **Explicit state machines & `pkg/verify`:** Model stateful protocol/connection/stream/handle lifecycles as pure Blood structs/enums with `requires` contracts, and verify them with `pkg/verify` (`verify.spec` exhaustive exploration, temporal liveness, SUT conformance, mutation checks, and `verify.property` fuzzing).
- **Deterministic tests only (no sleeps, timers, or wall-clock races):**
  - Use explicit synchronization seams, synthetic timestamps, or virtual clocks.
  - Never add tight wall-clock latency assertions in unit/e2e tests; performance gates belong exclusively in `tools/bench` on isolated hardware (§7).
  - Narrow exception for OS timer preemption tests paired with infinite/unresolved work and generous safety deadlines.

## 4. Roadmap & Feature Workflow

- For multi-step or multi-agent efforts, generate an ephemeral, untracked `<TOPIC>_ROADMAP.md` at the repository root via [`.agents/skills/make-roadmap/SKILL.md`](.agents/skills/make-roadmap/SKILL.md) and delete it once every item lands on `origin/main` (never commit roadmap files).
- **Before writing code touching `packages/runtime/c/`:** Answer explicitly: *"Why can't this live in Blood (`packages/web/` or `packages/runtime/`) or TypeScript (`packages/web/builtins/web/`)?"*

## 5. Git & Push-to-main Workflow

- **Default workflow — push directly to `main`:** For every non-docs change, run `make verify-full` cleanly after the final edit (and again after rebasing if `origin/main` moved) and complete the multi-angle adversarial audit ([`.agents/skills/land-changes/SKILL.md`](.agents/skills/land-changes/SKILL.md)) before pushing directly to `origin/main`. Strictly docs-only changes only need `make changes-validate` (if `.changes/` changed) and link/reference checks. Never force-push `main`.
- **Working directly on `main` vs. sibling `git worktree`s:**
  - For straightforward single-stream changes, you may edit, verify, commit, and push directly on `main` in the primary repository checkout (rebasing onto `origin/main` first if needed).
  - For parallel sessions, multi-agent work, or longer experiments, use an isolated sibling `git worktree` (`git worktree add --no-track -b <topic> ../jam-<topic> origin/main`), run `python3 scripts/worktree_setup.py` immediately after creating it, and follow [`.agents/skills/parallel-swarm/SKILL.md`](.agents/skills/parallel-swarm/SKILL.md) (wave-batch landing, 2-auditor right-sizing, early binary-size checks, and compact Blood emitter helpers). When ready to land directly onto `main`, rebase onto `origin/main` (`GIT_EDITOR=true git rebase --continue` for non-interactive conflict resolution), re-run `make verify-full` for non-docs changes (plus `make gen-builtins` if builtins changed) or the docs-only checks for strictly docs-only changes, push directly (`git push origin HEAD:main`), fast-forward the primary checkout (`git -C <main-repo-dir> pull --ff-only origin main`), and remove the finished worktree and branch.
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
