# Jam User Guide

Zero-JIT, isolated JavaScript workers in under 1ms. `jam` compiles TypeScript and JavaScript `fetch` workers ahead of time into tiny, verified `.jam` binaries via LLVM, with QuickJS-NG as a built-in fallback for dynamic JavaScript—no V8, no JIT, no containers.

## Table of Contents

### Getting Started

1. **[Getting Started](./01-getting-started.md)** — Installing `jam`, writing your first TypeScript or JavaScript worker, and running it directly with `jam serve`.
2. **[Writing Workers](./02-writing-workers.md)** — The `fetch(req)` contract, inspecting requests, returning responses, typed `async`/`await`, and multi-file projects.

### Running & Deploying

3. **[Serving Workers](./03-serving-workers.md)** — Running `.ts`, `.js`, and `.jam` workers with `jam serve`, multiplexed HTTP/1.1 execution, resource limits, and HTTP error codes.
4. **[Security & Isolation](./04-security-and-isolation.md)** — Threat model, artifact verification, in-memory loading, and Linux vs. macOS sandboxing.
5. **[Building & Packaging for Production (`.jam`)](./05-building-and-packaging.md)** — Pre-building verified `.jam` artifacts with `jam build` for zero-toolchain production deployments, `mode=aot` vs. `mode=hybrid`, the `JAM1` format, and supply-chain checks.

### Reference

6. **[CLI Reference](./06-cli-reference.md)** — Complete `jam` CLI commands, flags, exit codes, and environment notes.

### Appendices

- **[Appendix A: Web API Compatibility](./appendix-a-web-apis.md)** — Compatibility matrix for Web Platform APIs (supported, partial, and unsupported) with MDN documentation links.
- **[Appendix B: Node.js API Compatibility](./appendix-b-node-apis.md)** — Compatibility matrix for Node.js globals and built-in `node:*` modules with Node.js documentation links.

## Further Reading

- [Examples](../examples/) — Runnable worker apps (`hello`, `aot-compute`, `web-api`, `multi-file`).
- [Benchmarks](../bench/README.md) — Latest benchmark summary, raw results, and reproduction instructions.
- [Architecture Design (DESIGN.md)](../DESIGN.md) — System internals, TypeScript frontend, LLVM IR lowering, memory model, isolation, IPC protocol, and host networking engine.
- [Development Guide](../DEVELOPMENT.md) — Building `jam` from source, running tests, conformance suites, and benchmarks.

---

Next: [1. Getting Started →](./01-getting-started.md)
