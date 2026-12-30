# Development Guide

This guide covers setting up a local development environment, building `jam` from source, running checks/tests/conformance suites, reproducing benchmarks, and contributing changes.

For a high-level overview and usage examples, see [README.md](README.md).

## Prerequisites

### macOS

- Xcode Command Line Tools (`clang`, `nm`, `make`, `git`)
- OpenSSL 3 (`brew install openssl@3` — statically linked into release archives by `make package`)
- `python3`

### Linux

- `clang`, `lld` (`ld.lld`), `binutils`, `libssl-dev` (OpenSSL 3 development headers), `make`, `git`, `python3`

On Debian/Ubuntu:

```sh
sudo apt-get update && sudo apt-get install -y clang lld binutils libssl-dev make git python3
```

### Optional

- **Node.js and Go** — required for running the upstream TypeScript 7.1.2 conformance suites (`make ts-upstream`).
- **Bun** — required for head-to-head comparison benchmarks (`python3 bench/compare.py`).

## Cloning & Installing Dependencies

1. Clone the repository:

   ```sh
   git clone https://github.com/mjackson/jam.git
   cd jam
   ```

2. Install the pinned Blood toolchain declared in `workspace.blood` (currently `0.0.22`):

   ```sh
   BLOOD_VERSION="$(sed -n 's/.*toolchain:[[:space:]]*"\([^"]*\)".*/\1/p' workspace.blood)"
   curl -fsSL "https://raw.githubusercontent.com/anomalyco/blood/v${BLOOD_VERSION}/tools/install/install.sh" | sh -s -- --version "${BLOOD_VERSION}"
   export PATH="$HOME/.blood/bin:$PATH"
   blood --version
   ```

3. Fetch Blood package dependencies:

   ```sh
   blood pkg fetch
   ```

4. Fetch the pinned Web Platform Tests (WPT) and upstream Node.js compatibility fixtures (also fetched automatically by `make test`, `make wpt`, and `make node-compat`):

   ```sh
   make wpt-fixtures
   make node-tests-fixtures
   ```

## Building

```sh
make build        # runs check-c, then builds ./jam
make gen-builtins # compiles packages/web/builtins/ JS/TS modules into packages/web/src/web_builtins_gen.blood
make check-builtins # verifies generated built-in bytecode matches source and resolve.blood exports
make package      # builds a clean relocatable release archive + .sha256 in .cache/dist/ and runs a relocated smoke test
make clean        # removes ./jam, .cache/jam-wpt, .cache/jam-node-compat, .cache/jam-gen-builtins, .cache/jam-bench, and .cache/jam-ts-conformance
```

## Repository Layout

The Blood workspace (`workspace.blood`) contains twelve members:

| Path | Package | Purpose |
| --- | --- | --- |
| `packages/web` | `jam_web` | Pure Blood WinterCG Web Standards implementations (`URL`, `URLSearchParams`, encoding, `Buffer`, WebCrypto `crypto`/`SubtleCrypto`/`CryptoKey`), typed `@c_fn` C-ABI entrypoints, and precompiled JS/TS built-in modules (`packages/web/builtins/` → `packages/web/src/web_builtins_gen.blood`). |
| `packages/ts` | `jam_ts` | Native Blood TypeScript/JavaScript lexer, parser, and binder. |
| `packages/compiler` | `jam_compiler` | Bundler, IR lowering, LLVM IR emitter, pure-Blood flat `.o` → `.jam` linker (`jam_linker.blood`), and `JAM1` artifact verifier. |
| `packages/runtime` | `jam_runtime` | Host HTTP/1.1 proxy, IPC multiplexer, worker event loop, unified build pipeline, native Web API bindings, allowlisted C shims (`packages/runtime/c/`), and vendored QuickJS-NG (`packages/runtime/vendor/quickjs-ng/`). |
| `packages/cli` | `jam` | Public CLI entrypoint (`packages/cli/src/main.blood`). |
| `tools/wpt` | `jam_wpt` | Internal WPT runner (builds to `.cache/jam-wpt`, configured via `tools/wpt/manifest.json`). |
| `tools/node_compat` | `jam_node_compat` | Internal upstream Node.js compatibility runner (builds to `.cache/jam-node-compat`, pinned in `tools/node_compat/pin.json`, configured via `tools/node_compat/manifest.json`). |
| `tools/gen_builtins` | `jam_gen_builtins` | Internal build-time JS/TS built-in bytecode generator (builds to `.cache/jam-gen-builtins`, reads `packages/web/builtins/manifest.json`, outputs `packages/web/src/web_builtins_gen.blood`). |
| `tools/bench` | `jam_bench` | Internal cold-start, worker density, and IPC throughput benchmark runner (builds to `.cache/jam-bench`). |
| `tools/bundle_test` | `jam_bundle_test` | Internal ESM/CJS/JSON bundler test helper (builds to `.cache/jam-bundle-test`). |
| `tools/ts_conformance` | `jam_ts_conformance` | Internal upstream TypeScript conformance CLI and harness (`tools/ts_conformance/harness/`). |
| `tools/aot_conformance` | `jam_aot_conformance` | Internal AOT differential conformance ratchet and bailout profiler (builds to `.cache/jam-aot-conformance`, configured via `tools/aot_conformance/manifest.json`). |

## Checks, Tests & Sanitizers

All changes must pass the mechanical verification gates before landing:

```sh
make check        # check-c (allowlist, unsafe APIs, clang -Werror, nm -u, clang --analyze) + blood check
make lint         # check-c + blood lint (0 findings)
make test         # check + blood lint + blood test
make test-san     # check + blood test --asan and --ubsan
make check-size   # verify packaged release bin/jam and .tar.gz stay within scripts/binary_size_budgets.json
make changes-validate   # validate pending release notes in .changes/ and 7-file version parity
make changes-preview    # preview the next version and CHANGELOG.md section
```

- `scripts/check_c.py` enforces the exact allowlist of first-party files in `packages/runtime/c/`, enforces C LOC ratchets (`MAX_FIRST_PARTY_C_LOC` and `MAX_BUILTIN_QJS_C_LOC`), rejects forbidden unsafe libc calls (source grep and compiled object `nm -u` audit), forbids diagnostic/analyzer suppression pragmas, compiles with `-std=c11 -Wall -Wextra -Wshadow -Wconversion -Wundef -Wformat=2 -Werror`, and runs `clang --analyze` with zero findings.
- `make test` includes deterministic host fast-path regression assertions (zero `ev_ctl`, zero spawns, zero `tx_spill`, SHM fast-path & fallback recovery, date header caching) and Pure-AOT `.jam` artifact size budgets for `bench/hello.ts` and `bench/compute.ts`.
- `make check-size` runs `scripts/check_binary_size.py` locally; CI invokes `python3 scripts/check_binary_size.py --summary "$GITHUB_STEP_SUMMARY"` after `make package` on `linux-x64`, `linux-arm64`, and `darwin-arm64` to reject unintended binary or archive bloat against `scripts/binary_size_budgets.json`.
- `make test-san` is required before merging any change touching `packages/runtime/c/`, FFI, or LLVM codegen.

## Conformance Suites

### Web Platform Tests (WPT)

`make wpt-fixtures` clones a minimal sparse checkout of upstream WPT at the pinned commit into `.cache/wpt`.

```sh
make wpt                           # run WPT suites listed in tools/wpt/manifest.json
make wpt WPT_ARGS="--filter url"   # pass arguments through to .cache/jam-wpt
make wpt-report                    # print a Markdown coverage summary
```

### Upstream Node.js Compatibility

`make node-tests-fixtures` fetches a minimal sparse checkout of upstream `nodejs/node` tests at the Active LTS release pinned in `tools/node_compat/pin.json` into `.cache/node-tests`.

`make node-compat` enforces a strict monotone compatibility ratchet using per-suite `max_xfail` and `max_skip` budgets in `tools/node_compat/manifest.json` (failing if actual counts exceed or sit below the declared budget). All six supported suites (`assert`, `buffer`, `events`, `process`, `timers`, `util`) currently hold `max_xfail: 0`.

```sh
make node-compat                                  # run suites in tools/node_compat/manifest.json + drift & ratchet check
make node-compat NODE_COMPAT_ARGS="--suite buffer" # run one suite
make node-compat-report                           # print a Markdown coverage summary
make node-compat-update                           # check for a newer Active LTS release and print a diff report
```

### AOT Differential Conformance

`make aot-conformance` compiles every worker case in `tools/aot_conformance/manifest.json` both normally and as a pure QuickJS-NG oracle inside a reused worker launcher, verifying exact `status`, `content-type`, and `body` parity (including sequential multi-request arena resets), enforcing manifest drift checks, locking tracked `bench/` and `examples/` compilation tiers, and enforcing strict monotone tier budgets (`aot` > `hybrid_thunk` > `hybrid`).

```sh
make aot-conformance                                 # run differential conformance ratchet + drift + budgets + tracked targets
make aot-conformance AOT_CONFORMANCE_ARGS="--allow-upgrades"  # permit unrecorded tier upgrades while updating manifest.json
make aot-conformance AOT_CONFORMANCE_ARGS="--no-drift"        # skip case directory drift check
make aot-conformance-report                          # print a Markdown coverage summary
./.cache/jam-aot-conformance --audit-apps            # print bailout leaderboard for examples/ and tests/apps/
```

### Upstream TypeScript 7.1.2 Conformance

Requires Python 3, Go, and Node.js (for JS runtime execution parity in `ts-transpile`). Running these targets caches a bare clone of `microsoft/TypeScript` (`v7.1.2`) and compiled reference binaries under `.cache/`.

```sh
make ts-upstream    # runs ts-scanner, ts-corpus, and ts-transpile
make ts-scanner     # scanner conformance tests
make ts-corpus      # syntax/binder corpus tests
make ts-transpile   # transpilation tests
```

## Benchmarks

See [bench/README.md](bench/README.md) for the latest benchmark summary and [bench/results.json](bench/results.json) for the raw JSON results from the last run.

All **official** benchmarks must run on a dedicated, isolated Linux server provisioned via the Hetzner `jam-bench` project (`bench/box/benchbox`) so numbers are not skewed by local desktop noise. See [`.agents/skills/run-benchmark/SKILL.md`](.agents/skills/run-benchmark/SKILL.md) for prerequisites, CPU pinning, paired HTTP A/B comparisons, and mandatory cleanup procedures.

```sh
# Quick local directional checks only (not official results)
make bench BENCH_ARGS="200 8 3"
python3 bench/compare.py   # requires `make build bench-build` first (vs. Bun and QuickJS-NG)
```

For full isolated Linux runs on Hetzner (`ccx33`, `jam-bench` project), use `bench/box/benchbox` with an `EXIT` trap that destroys the server and verifies deletion:

```sh
box=bench/box/benchbox
"$box" create
trap '"$box" destroy && "$box" list' EXIT
"$box" sync HEAD
"$box" build candidate
"$box" prepare
"$box" bench smoke candidate 10000 32 100
```

Running `bench/compare.py` writes raw results to `bench/results.json` (pass `--output <path>` to write elsewhere or `--no-write` to skip saving).

## Engineering Guardrails & Git Workflow

See [AGENTS.md](AGENTS.md) for the full set of engineering rules. Highlights:

- **Blood-first language boundary:** Parsers, verifiers, protocol codecs, multiplexers, schedulers, HTTP proxy, compiler, and Web Standards must be written in Blood. First-party C in `packages/runtime/c/` is restricted to cohesive, verified OS/sandbox, C-library, and `aot_abi` shims listed in `scripts/check_c.py`.
- **Test organization:** Place tests in sibling `*_tests.blood` files next to the module under test, and verify stateful protocols with `pkg/verify`. Never name tests after ephemeral milestones.
- **Git worktrees:** Keep the main repository directory checked out on `main`, clean, and in sync with `origin/main` at all times—never switch branches or edit files directly there. Sync `main`, then develop each change in an independent sibling worktree and branch:

  ```sh
  git fetch origin --prune && git pull --ff-only origin main
  git worktree add --no-track -b <topic> ../jam-<topic> origin/main
  ```

  Once local checks pass, push the branch (`git push -u origin <topic>`), open a PR targeting `main`, wait for the required `CI Gate` check to pass, merge the PR, sync `main` in the main repository directory (`git fetch origin --prune && git pull --ff-only origin main`), and remove the finished worktree and local branch (`git worktree remove ../jam-<topic>` and `git branch -D <topic>`).
- **Internal developer tools:** Keep internal dev and conformance CLIs under `tools/` rather than exposing them on the public `jam` CLI.

## Further Reading

- [User Guide](docs/README.md) — End-user guide covering installation, authoring workers, building, serving, security, and Web APIs.
- [Architecture Design](DESIGN.md) — Full system architecture, TypeScript frontend, LLVM IR lowering, memory model, isolation, IPC, and host networking engine.
- [Roadmap](ROADMAP.md) — Planned milestones, shared invariants, and acceptance criteria.
- [Engineering Guardrails](AGENTS.md) — Language boundary policy, mechanical gates, and workflow requirements.

### Warm HTTP latency during worker acquisition

Build with `make build bench-build`. Run `./jam serve bench/churn.json --max-workers 3`
in one terminal and `./.cache/jam-bench churn 8787 375` in another. Restart the
server with `--max-workers 2` and repeat the same client command. Use a fresh
server per run and alternate revisions when comparing builds.

Two keep-alive connections issue 12,000 timed requests to the AOT health
handler and 375 alternating requests to two hybrid pricing tenants. Each round
starts a pricing request, times 31 health requests, reads the pricing response,
then times one more health request to keep that worker most recently used.
Three slots fit all tenants. With two slots each pricing request forces a cold
start. The client rejects incomplete or unexpected responses. Compare hot
p50 and p99 (nanoseconds) and total elapsed time for the same work. A jump in
hot p99 toward cold-start latency indicates that startup is stalling other tenants.

The HTTP host stages one immutable artifact descriptor per configured tenant
before accepting requests. Include those descriptors in the host's open-file
budget alongside the listener, launcher, clients, and live worker IPC sockets.
The launcher accepts one fork request at a time because PID replies are
untagged. Worker initialization and the limits handshake can overlap other
forks and HTTP traffic. Requests share the reserved slot up to its concurrency
limit and stay queued until the limits acknowledgement arrives.
