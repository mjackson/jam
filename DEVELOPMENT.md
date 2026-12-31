# Development Guide

Local setup and common commands for working on `jam`. For user docs, see [README.md](README.md) and [docs/README.md](docs/README.md).

## Prerequisites

- **macOS:** Xcode Command Line Tools (`clang`, `nm`, `make`, `git`), OpenSSL 3 (`brew install openssl@3`), `python3`.
- **Linux:** `clang`, `lld`, `binutils`, `libssl-dev`, `make`, `git`, `python3`:
  ```sh
  sudo apt-get update && sudo apt-get install -y clang lld binutils libssl-dev make git python3
  ```
- **Optional (for `make test-apps` E2E suite):** `pnpm` and Node.js.
- **Optional:** Go (for `make ts-upstream`), Bun (for `python3 bench/compare.py`).

## Setup

```sh
git clone https://github.com/mjackson/jam.git
cd jam

BLOOD_VERSION="$(sed -n 's/.*toolchain:[[:space:]]*"\([^"]*\)".*/\1/p' workspace.blood)"
curl -fsSL "https://raw.githubusercontent.com/anomalyco/blood/v${BLOOD_VERSION}/tools/install/install.sh" | sh -s -- --version "${BLOOD_VERSION}"
export PATH="$HOME/.blood/bin:$PATH"
blood --version

blood pkg fetch
make wpt-fixtures
```

## Common Commands

### Build & Built-ins

```sh
./bin/jam ...         # run jam from source (auto-regenerates built-ins & rebuilds into .cache/jam-dev or .cache/jam-release; supports JAM_RELEASE=1 and JAM_REBUILD=1)
make build            # run check-c, then build ./jam
make gen-builtins     # compile packages/web/builtins/ into web_builtins_gen.blood
make check-builtins   # verify generated built-in bytecode matches source
make package          # build relocatable release archive in .cache/dist/ and smoke-test
make check-size       # verify release binary/archive sizes against budgets
make clean            # remove ./jam and .cache/jam-* artifacts
```

You can invoke `./bin/jam` from any directory (or add `bin/` to your `PATH`) to run examples, ad-hoc scripts, or external projects directly from source.

### Verification Gates

```sh
make test-pkg PKG="jam_compiler"      # fast scoped default: check + lint + test for touched package(s)
make test-pkg-san PKG="jam_runtime"   # targeted ASan and UBSan for touched package(s) (e.g., C/FFI edits)
make check-c                          # C allowlist, LOC ratchets, -Werror, nm -u, clang --analyze
make check-builtins                   # verify generated built-in bytecode matches source
make check-ratchets                   # verify WPT and AOT conformance ratchets against live runners
make changes-validate                 # validate .changes/ notes and version parity
make changes-preview                  # preview next version and CHANGELOG.md section
make check                            # full-workspace check-c + check-builtins + blood check
make lint                             # full-workspace check-c + blood lint
make test                             # full-workspace check + blood lint + blood test --all-reaching
make test-san                         # full-workspace ASan + UBSan (CI runs on Linux x64/arm64; use test-pkg-san locally for C/FFI)
make verify                           # full-workspace test + ratchet sweep (not a fast inner-loop check)
make verify-full                      # optional full local CI mirror (slow: runs all CI jobs serially; CI runs them in parallel)
```

### Conformance & E2E Tests

```sh
make wpt                                # run WPT suites in tools/wpt/manifest.json
make wpt WPT_ARGS="--filter url"        # filter suites passed to .cache/jam-wpt
make wpt-report                         # Markdown WPT coverage summary
make aot-conformance                    # differential AOT conformance + tier ratchet (138 cases / 133 pure AOT, incl. multi-file edge_gateway)
make aot-conformance-report             # Markdown AOT coverage summary
./.cache/jam-aot-conformance --audit-apps  # bundle-aware bailout leaderboard for examples/ & tests/apps/
./.cache/jam-aot-conformance --fuzz-trials 500 --seed 1 --fuzz-unicode  # 3-way differential fuzzer (QuickJS vs -O1 vs -O3, Unicode strings)
make ts-upstream                        # TS 7.1.2 suites (ts-scanner, ts-corpus, ts-transpile)
make test-apps                          # end-to-end tests (requires pnpm install --frozen-lockfile --ignore-scripts)
```

### Local Benchmarks (Directional Only)

```sh
make bench BENCH_ARGS="200 8 3"   # quick local smoke run (reqs concurrency density)
python3 bench/compare.py          # local comparison vs. Bun and QuickJS-NG
```

For official isolated Linux benchmarks on Hetzner (`bench/box/benchbox`), see [bench/README.md](bench/README.md) and [run-benchmark](.agents/skills/run-benchmark/SKILL.md).

## Workspace Layout

See [`workspace.blood`](workspace.blood) for the exact member list:

- **`packages/*`** — Public CLI (`jam`), pure-Blood Web APIs + precompiled TS built-ins (`jam_web`), TypeScript frontend (`jam_ts`), compiler/linker/verifier (`jam_compiler`), and runtime/sandbox/C shims (`jam_runtime`).
- **`tools/*`** — Internal dev, generator, conformance, and benchmark binaries (`wpt`, `gen_builtins`, `bench`, `bundle_test`, `ts_conformance`, `aot_conformance`).

## Further Reading

- [README.md](README.md) · [User Guide](docs/README.md) · [Test Suite](tests/README.md) · [Benchmarks](bench/README.md)
- [AGENTS.md](AGENTS.md) — Guardrails, 3-tier boundary, and git/push-to-main workflow
- [Design Principles](.agents/skills/design-principles/SKILL.md) & [Project Goals](.agents/skills/project-goals/SKILL.md) — Durable principles, targets, and subsystem verification commands
