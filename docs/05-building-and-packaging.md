# 5. Building & Packaging for Production (`.jam`)

For local development you can run TypeScript and JavaScript files directly with `jam serve worker.ts`. In production, `jam build` lets you pre-compile a worker ahead of time into a tiny, verified `.jam` binary so runtime hosts:

- Require **no `clang`** or build toolchain at all.
- Skip bundling, `package.json` auditing, and compilation on startup.
- Deploy an immutable, integrity-checked `JAM1` artifact.

## Command Usage

```sh
jam build <worker.ts|worker.js> [-o <out.jam>] [--dev|--release|--opt <0|1|2|3|z>] [--explain-aot]
```

- `<worker.ts|worker.js>` — Entry file for your worker (single file or root of a multi-file project).
- `-o <out.jam>` — Output path for the built artifact. If omitted, `jam` writes `<entry>.jam` (for example, `worker.ts` produces `worker.ts.jam`).
- `--release` — Optimize at `-O3` (default for `jam build`).
- `--dev` — Optimize at `-O1` for faster local rebuilds (default for `jam serve <worker.ts|worker.js>`).
- `--opt <0|1|2|3|z>` — Explicitly select LLVM optimization level (`0`, `1`, `2`, `3`, or `z`).
- `--explain-aot` — Print the chosen compilation mode, optimization tier, pure-AOT vs. thunked function counts, static property access, unboxable operation, and devirtualized call percentages, allocation escape tiers, and per-site generic fallback diagnostics.

> [!NOTE]
> `jam build` requires `clang` on your system to compile generated LLVM IR into an object file. Once built, `.jam` files can be run with `jam serve` without `clang`. Prebuilt `.jam` artifacts from ABI v4 or earlier must be rebuilt for ABI v5.

### Deploy & Run

```sh
# In CI / build stage (requires clang)
jam build worker.ts -o worker.jam

# In production (no clang required)
jam serve worker.jam --port 8787
```

## Understanding Build Output

On success, `jam build` prints a single summary line:

```text
built pricing.jam (mode=hybrid, modules=3, 12345 bytes)
```

| Field | Meaning |
| --- | --- |
| `out_path` | Path to the written `.jam` artifact. |
| `mode` | Compilation mode: `aot` (native LLVM machine code via Jam's total SSA AOT compiler). |
| `modules` | Number of modules bundled into the artifact (`1` for single-file workers). |
| `bytes` | Final size of the verified `JAM1` binary image. |

## How Compilation Works (`mode=aot`)

Jam compiles every TypeScript, TSX, JavaScript, JSX, ESM, CommonJS, and JSON worker through a single whole-program AOT compiler pipeline (`graph -> sema -> ipa -> ssa -> opt -> LLVM -> JAM1`) with zero bailouts:

- **Total native compilation:** Every function in the module graph lowers through Block-Parameter SSA IR and compiles to native machine code using canonical 48-bit pointer 64-bit NaN-boxing (`JSValue`), unified shapes, and non-patching inline caches (100% W^X-safe) backed by the embedded QuickJS-NG object/built-in runtime.
- **Type-guided specialization:** Whole-program semantic analysis (`sema`) and interprocedural summaries (`ipa`) specialize proven scalars, static shape field loads, monomorphic/closure calls, typed collections, loop versions, and async coroutine frames. Run `jam build --explain-aot` to inspect per-site fallback hints and specialization percentages.
- **Fast incremental rebuilds:** Compiled objects are cached by content hash under `.cache/jam-aot-obj/`, and `node_modules/` packages remain cached under `.cache/jam-nm-cache/`.

## What Is Inside a `.jam` (`JAM1`) Artifact?

Unlike a standalone executable or container image, a `.jam` file is a tiny, self-contained `.jam` (`JAM1`) binary image:

- **Self-contained:** Linked directly from `clang -c` object output by Jam's pure-Blood linker with zero dynamic linker (`dlopen`) dependencies.
- **Hardened layout:** Zero writable globals, zero relocations, and zero undefined external symbols.
- **Integrity-verified:** Carries a `JAM1` header and SHA-256 digest checked automatically at both build time and load time.

## Automatic Supply-Chain Guardrails

Whenever Jam compiles source files (via `jam build` or direct `jam serve`), it applies two build-time security checks automatically:

1. **Safe module resolution:** Module resolution refuses to escape the project root through symlinks or unsafe paths.
2. **Automatic `package.json` security checks:** Jam inspects `package.json` manifests across the bundled graph, ancestor directories above the entry file, and every imported package under `node_modules/`. Builds fail if a manifest is unreadable, contains invalid UTF-8, or defines risky install/build scripts.

---

[← 4. Security & Isolation](./04-security-and-isolation.md) · [Table of Contents](./README.md) · [6. CLI Reference →](./06-cli-reference.md)
