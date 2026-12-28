# Jam User Guide

Zero-JIT, isolated JavaScript workers in under 1ms. `jam` compiles TypeScript and JavaScript `fetch` workers ahead of time into tiny, verified `.jam` binaries via LLVM, with QuickJS-NG as a built-in fallback for dynamic JavaScript—no V8, no JIT, no containers.

## Table of Contents

### Getting Started

1. **[Getting Started](./01-getting-started.md)** — Installing `jam`, build vs. runtime prerequisites, and running your first worker.
2. **[Writing Workers](./02-writing-workers.md)** — The `fetch(req)` entrypoint, inspecting requests, returning responses, typed `async`/`await`, and multi-file projects.

### Building & Running

3. **[Building & Packaging (`.jam`)](./03-building-and-packaging.md)** — Using `jam build`, understanding `mode=aot` vs. `mode=hybrid`, the `JAM1` artifact format, and automatic supply-chain audits.
4. **[Serving Workers](./04-serving-workers.md)** — Running workers with `jam serve`, multiplexed HTTP/1.1 execution, resource limits, and HTTP error codes.

### Security & Reference

5. **[Security & Isolation](./05-security-and-isolation.md)** — Threat model, artifact verification, sealed-FD loading, and Linux vs. macOS sandboxing.
6. **[Web APIs & CLI Reference](./06-web-apis-and-cli-reference.md)** — Built-in Web Platform globals, usage examples, upcoming APIs, and the full CLI reference.

## Further Reading

- [Examples](../examples/) — Runnable worker apps (`hello`, `aot-compute`, `web-api`, `multi-file`).
- [Architecture Design (DESIGN.md)](../DESIGN.md) — System internals, TypeScript frontend, LLVM IR lowering, memory model, isolation, IPC protocol, and host networking engine.
- [Development Guide](../DEVELOPMENT.md) — Building `jam` from source, running tests, conformance suites, and benchmarks.
- [Roadmap](../ROADMAP.md) — Planned milestones, including `jam.json` configuration, multi-tenant routing, WebCrypto, Streams, and Fetch.

---

Next: [1. Getting Started →](./01-getting-started.md)
