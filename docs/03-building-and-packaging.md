# 3. Building & Packaging (`.jam`)

`jam build` compiles a TypeScript or JavaScript worker into a self-contained, verified `.jam` binary ready to run with `jam serve`.

## Command Usage

```sh
jam build <worker.ts|worker.js> [-o <out.jam>]
```

- `<worker.ts|worker.js>` — Entry file for your worker (single file or root of a multi-file project).
- `-o <out.jam>` — Output path for the built artifact. If omitted, `jam` writes `<entry>.jam` (for example, `worker.ts` produces `worker.ts.jam`).

> [!NOTE]
> `jam build` requires `clang` on your system to compile generated LLVM IR into an object file. Once built, `.jam` files can be run with `jam serve` without `clang`.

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

`jam build` chooses the fastest valid mode automatically:

### `mode=aot` (Pure Native)

Used when the worker is a single `.ts` or `.tsx` file that lowers cleanly to typed LLVM IR. The resulting `.jam` image contains native machine code with zero QuickJS-NG runtime overhead, delivering the smallest artifact size, lowest memory footprint, and highest throughput.

### `mode=hybrid` (Bundled + QuickJS-NG Bytecode)

Used transparently whenever a worker:

- Imports multiple modules (`.ts`, `.js`, ESM, CommonJS, or `.json`),
- Starts from a `.js` entry file, or
- Uses dynamic JavaScript features or Web APIs not yet lowered directly to pure LLVM IR.

In hybrid mode, `jam` bundles the module graph, precompiles the JavaScript bundle into QuickJS-NG bytecode at build time (avoiding source parsing on cold start), and packages it inside a verified `.jam` image.

## What Is Inside a `.jam` (`JAM1`) Artifact?

Unlike a standalone executable or container image, a `.jam` file is a tiny, flat, relocation-free `JAM1` image:

- **Self-contained:** Linked directly from `clang -c` object output by Jam's pure-Blood linker with zero dynamic linker (`dlopen`) dependencies.
- **Hardened layout:** Zero writable globals, zero relocations, and zero undefined external symbols.
- **Integrity-verified:** Carries a `JAM1` header and SHA-256 digest checked automatically at both build time and load time.

See [DESIGN.md](../DESIGN.md) for the full `JAM1` binary layout and linker specification.

## Automatic Supply-Chain Guardrails

During `jam build`, Jam applies two build-time security checks automatically:

1. **Symlink-confined bundling:** Module resolution refuses to escape the project root through symlinks or unsafe paths.
2. **Fail-closed `package.json` audits:** Jam inspects `package.json` manifests across the bundled graph, ancestor directories above the entry file, and every imported package under `node_modules/`. Builds fail if a manifest is unreadable, contains invalid UTF-8, or defines risky lifecycle scripts.

---

[← 2. Writing Workers](./02-writing-workers.md) · [Table of Contents](./README.md) · [4. Serving Workers →](./04-serving-workers.md)
