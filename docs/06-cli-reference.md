# 6. CLI Reference

This chapter provides a complete reference for the `jam` CLI. For API compatibility tables, see [Appendix A: Web API Compatibility](./appendix-a-web-apis.md) and [Appendix B: Node.js API Compatibility](./appendix-b-node-apis.md).

## Usage

```text
jam <build <worker.ts|worker.js> [-o <out.jam>] [--dev|--release|--opt <0|1|2|3|z>] [--explain-aot] [--pgo-capture | --pgo <profile.json>] | serve [<jam.json|worker.jam|worker.ts|worker.js>] [--release] [flags] | --version | --help>
```

## Commands

| Command | Description | Exit codes |
| --- | --- | --- |
| `jam serve [<jam.json\|worker.jam\|worker.ts\|worker.js>] [flags]` | Auto-discover `./jam.json` or load the specified config/`.jam`/`.ts`/`.js` worker (`.ts`, `.tsx`, `.mts`, `.cts`, `.js`, `.jsx`, `.mjs`, `.cjs`), defaulting source compilation to `-O1` (pass `--release` for `-O3`), route requests by `Host` and `path_prefix`, and serve via a unified `kqueue`/`epoll` event loop with single-request-per-worker sticky pooling, startup capacity auto-sizing, and CLI overrides (`--host`, `--port`, `--max-workers`, `--max-workers-per-tenant`, `--max-memory`, `--max-cpu`, `--max-wall-time`, `--idle-timeout`, `--max-connections`, `--release`, `--pgo-out <profile.json>`). | `0` clean exit, `1` build/startup/runtime error, `2` usage error |
| `jam build <worker.ts\|worker.js> [-o <out.jam>] [--dev\|--release\|--opt <0\|1\|2\|3\|z>] [--explain-aot] [--pgo-capture \| --pgo <profile.json>]` | Pre-compile (and bundle if multi-file) a TypeScript or JavaScript worker into a verified, self-contained `.jam` (`JAM1`) artifact for production deployment, checking `package.json` manifests automatically. Defaults to `-O3` (`--release`); pass `--dev` for `-O1`, `--opt <level>` for an explicit LLVM level, `--explain-aot` to print compilation mode, function counts, static property/unboxing/devirtualization telemetry, escape allocation tiers, and per-site fallback hints, `--pgo-capture` to emit conditional-branch counter instrumentation (`PGO_SITE_KIND_BRANCH`) exported via `jam serve --pgo-out <profile.json>`, or `--pgo <profile.json>` to attach LLVM `!prof` `branch_weights` metadata on conditional branches as guarded hints (mutually exclusive with `--pgo-capture`). When `-o` is omitted, writes `<input>.jam`. | `0` success, `1` build/audit/I/O error, `2` usage error |
| `jam --version` / `jam -v` | Print the installed `jam` version. | `0` |
| `jam --help` / `jam -h` | Print CLI usage summary. | `0` (also shown with exit code `2` on unknown commands) |

## Environment Notes

- Compiling source files (`jam serve <worker.ts|worker.js>`, `jam build`, or `jam.json` entries pointing to `.ts`/`.js`) invokes `clang` from your `PATH` to compile LLVM IR into an object file.
- Serving prebuilt `.jam` artifacts (`jam serve <worker.jam>` or `.jam`-only `jam.json`) requires no external toolchain.
- Internal developer and conformance tools (`tools/wpt`, `tools/bench`, `tools/ts_conformance`) are intentionally separate from the public `jam` CLI; see the [Development Guide](../DEVELOPMENT.md).

---

[← 5. Building & Packaging for Production](./05-building-and-packaging.md) · [Table of Contents](./README.md) · [Appendix A: Web API Compatibility →](./appendix-a-web-apis.md)
