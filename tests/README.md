# Jam Test Suite (`tests/`)

This root `tests/` directory hosts Jam's integration and real-world npm compatibility suite, managed with **pnpm workspaces** (`pnpm-workspace.yaml` at the repository root, `ignore-scripts=true`).

## Layout

- `tests/packages/` — Internal workspace packages used to exercise `workspace:*` symlinks and strict non-hoisted pnpm diamond dependencies:
  - `@jam-test/shared-utils` — TypeScript package with conditional `"exports"` (`"."`, `"./math"`).
  - `@jam-test/diamond-a` — depends on `ms@2.0.0`.
  - `@jam-test/diamond-b` — depends on `ms@2.1.3`.
- `tests/apps/` — Realistic Worker apps covering ESM semantics, CJS interop, pnpm diamond isolation, and popular npm packages (`zod`, `jose`, `preact`, `lodash`, `qs`, `cookie`, `ms`, `marked`, `yaml`, `nanoid`, `date-fns`, `superjson`, `ulid`, `hono`).
- `tests/harness/run_tests.py` — Stdlib-only Python 3 runner (invoking Node.js only for Layer 2 ESM execution parity) executing:
  - **Layer 2 (Differential Bundler Verification):** Runs the internal `tools/bundle_test` binary (`.cache/jam-bundle-test <entry> --root . --out <out.mjs>`) and verifies the bundled ESM produces identical responses to Node running the unbundled source (and contains no `globalThis.__jam_entry`).
  - **Layer 3 (Full Jam Runtime + Security E2E):** Runs `jam build <entry> -o <out.jam>`, verifies `jam inspect <out.jam> --json`, serves via `jam serve`, asserts HTTP responses match Node, and runs negative security build checks.

## Running

```sh
pnpm install --frozen-lockfile --ignore-scripts
make test-apps
```

## Adding a New Test App

1. Add a directory under `tests/apps/<name>/` with `package.json`, `src/worker.ts` (or `.tsx`), and `cases.json`.
2. Add any npm dependencies in its `package.json` and run `pnpm install` at the repository root.
3. Run `make test-apps`.
