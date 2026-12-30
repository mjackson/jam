# Development Guide

Local setup and common commands for working on `jam`. For user docs, see [README.md](README.md) and [docs/README.md](docs/README.md).

## Prerequisites

- **macOS:** Xcode Command Line Tools (`clang`, `nm`, `make`, `git`), OpenSSL 3 (`brew install openssl@3`), `python3`.
- **Linux:** `clang`, `lld`, `binutils`, `libssl-dev`, `make`, `git`, `python3`:
  ```sh
  sudo apt-get update && sudo apt-get install -y clang lld binutils libssl-dev make git python3
  ```
- **Required for non-docs verification (`make verify-full`):** `pnpm` and Node.js (for `make test-apps`).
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
make build            # run check-c, then build ./jam
make gen-builtins     # compile packages/web/builtins/ into web_builtins_gen.blood
make check-builtins   # verify generated built-in bytecode matches source
make package          # build relocatable release archive in .cache/dist/ and smoke-test
make check-size       # verify release binary/archive sizes against budgets
make clean            # remove ./jam and .cache/jam-* binaries
```

### Verification Gates

```sh
make verify-full       # required pre-push gate for all non-docs changes (verify + test-san + test-apps + package + check-size)
make verify            # fast inner-loop check while iterating (changes-validate + test + check-ratchets + monotonic checks)
make check             # check-c + check-builtins + blood check
make check-c           # C allowlist, LOC ratchets, -Werror, nm -u, clang --analyze
make lint              # check-c + blood lint
make test              # check + blood lint + blood test --all-reaching
make test-san          # blood test --asan and --ubsan (included in make verify-full; CI gates on ci.yml san_re)
make check-ratchets    # verify WPT and AOT conformance ratchets against live runners
make changes-validate  # validate .changes/ notes and version parity
make changes-preview   # preview next version and CHANGELOG.md section
```

### Conformance & E2E Tests

```sh
make wpt                                # run WPT suites in tools/wpt/manifest.json
make wpt WPT_ARGS="--filter url"        # filter suites passed to .cache/jam-wpt
make wpt-report                         # Markdown WPT coverage summary
make aot-conformance                    # differential AOT conformance + tier ratchet
make aot-conformance-report             # Markdown AOT coverage summary
./.cache/jam-aot-conformance --audit-apps  # bailout leaderboard for examples/ & tests/apps/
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
- [ROADMAP.md](ROADMAP.md) — Unshipped milestones
- [Design Principles](.agents/skills/design-principles/SKILL.md) & [Project Goals](.agents/skills/project-goals/SKILL.md) — Durable principles, targets, and subsystem verification commands
