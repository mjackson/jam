# 5. Building & Packaging for Production (`.jam`)

For local development you can run TypeScript and JavaScript files directly with `jam serve worker.ts`. In production, `jam build` lets you pre-compile a worker ahead of time into a tiny, verified `.jam` binary so runtime hosts:

- Require **no `clang`** or build toolchain at all.
- Skip bundling, `package.json` auditing, and compilation on startup.
- Deploy an immutable, integrity-checked `JAM1` artifact.

## Command Usage

```sh
jam build <worker.ts|worker.js> [-o <out.jam>]
```

- `<worker.ts|worker.js>` — Entry file for your worker (single file or root of a multi-file project).
- `-o <out.jam>` — Output path for the built artifact. If omitted, `jam` writes `<entry>.jam` (for example, `worker.ts` produces `worker.ts.jam`).

> [!NOTE]
> `jam build` requires `clang` on your system to compile generated LLVM IR into an object file. Once built, `.jam` files can be run with `jam serve` without `clang`.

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
| `mode` | Compilation mode: `aot` (pure native LLVM machine code) or `hybrid` (AOT wrapper + precompiled QuickJS-NG bytecode). |
| `modules` | Number of modules bundled into the artifact (`1` for single-file workers). |
| `bytes` | Final size of the verified `JAM1` binary image. |

## Compilation Modes: `aot` vs. `hybrid`

`jam` chooses the fastest valid mode automatically when compiling your worker (whether invoked via `jam build` or `jam serve <worker.ts|worker.js>`):

### `mode=aot` (Pure Native)

Used when the worker (a single file or a static multi-file `.ts`/`.tsx` ES module graph) compiles cleanly to native machine code (including typed interfaces/objects, discriminated unions, sealed single-inheritance classes with getters/setters and default parameters, first-class closures, `number[]`/`string[]` arrays, `for`/`for..of`/`switch`, fused template literals, UTF-16 string methods, `new URL`/`searchParams`, `btoa`/`atob`, `Math.*`, `Date.now()`, `performance.now()`, and single-buffer `JSON.stringify()`). Synchronous `async` handlers skip heap/arena frame allocation completely, non-escaping structs lower to the stack, and the resulting `.jam` image contains native machine code with zero QuickJS-NG runtime overhead, delivering the smallest artifact size, lowest memory footprint, and highest throughput.

### `mode=hybrid` (Bundled + QuickJS-NG Bytecode)

Used transparently whenever a worker:

- Imports dynamic CommonJS/JSON modules outside the static pure-AOT graph,
- Starts from a `.js` entry file, or
- Uses dynamic JavaScript features or Web APIs outside the pure-AOT subset executed via QuickJS-NG.

In hybrid mode, `jam` bundles the module graph, caches compiled `node_modules/` artifacts by content hash under `.cache/jam-nm-cache/` so editing user code skips recompiling unchanged dependencies, precompiles the JavaScript bundle into QuickJS-NG bytecode at build time, binds private guarded native thunks for eligible typed helper functions (`number`, `string`, `boolean`) with automatic fallback to the original JavaScript body on type mismatch, and packages everything inside a verified `.jam` image.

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
