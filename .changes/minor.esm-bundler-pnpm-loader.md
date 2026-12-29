Replace the IIFE/CJS bundler with a binder-backed single-file ES module bundler and native QuickJS-NG ES module loader supporting live bindings, top-level await, `export *`, destructured exports, `import.meta.url`, and pnpm workspaces.

Add `jam build` flags `--root <dir>`, `--emit-esm <out.mjs>`, and `--define KEY=VAL`, plus a new `jam inspect <worker.jam> [--json] [--verify]` command for inspecting and verifying `JAM1` artifacts.
