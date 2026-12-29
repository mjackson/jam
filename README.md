# jam

Zero-JIT, isolated JavaScript workers in under 1ms.

Pack thousands of OS-sandboxed TypeScript and JavaScript workers onto a single machine—~0.56 ms cold starts, ~960 KB memory footprint, no V8, no JIT, no containers. `jam` compiles `fetch` workers ahead of time into tiny `.jam` binaries via LLVM, with QuickJS-NG as a built-in fallback for dynamic JavaScript.

## Highlights

- **Self-contained `.jam` artifacts:** Pure-AOT workers link directly from `clang -c` object files into self-contained `JAM1` binaries with no dynamic linker, shared-library relocations, or writable global state.
- **Sub-millisecond cold starts:** ~0.56 ms steady-state cold start from a pre-warmed template process.
- **High worker density:** ~960 KB average physical footprint (~1.3 MB RSS) per worker on Apple Silicon macOS.
- **Unified AOT + hybrid pipeline:** Typed single-file workers compile straight to native machine code (`mode=aot`); multi-file ESM/CJS/JSON projects and dynamic JavaScript bundle automatically into a `hybrid` artifact (`mode=hybrid`) with precompiled QuickJS-NG bytecode.
- **Sandboxed loading with no dynamic linker:** Strict `JAM1` header and SHA-256 verification (with optional Ed25519 signatures), in-memory file descriptor transfer, safe module bundling that blocks symlinks outside your project, automatic `package.json` security checks for risky install/build scripts, CPU and wall-clock timeouts, and Linux namespaces + write-or-execute memory protection + `seccomp-bpf` isolation (with `setrlimit` + `MAP_JIT` parity on macOS).

## Install

Run `jam` directly with `npx` or install it globally from npm (prebuilt standalone binaries for `darwin-arm64`, `linux-x64`, and `linux-arm64`, Node.js `>=20`, no Blood toolchain required):

```sh
npx jam --version
npm install -g jam
```

Or download a standalone archive directly from [GitHub Releases](https://github.com/mjackson/jam/releases).

> **Note:** Compiling `.ts`/`.js` workers (`jam serve worker.ts`, `jam build`, or `jam.json` entries pointing to `.ts`/`.js`) invokes your system `clang` to produce a flat `.jam` object image (Xcode Command Line Tools on macOS; `sudo apt-get install clang` on Debian/Ubuntu). Serving prebuilt `.jam` artifacts (`jam serve worker.jam` or `.jam`-only `jam.json`) requires no external toolchain.

## Quick Example

```ts
// worker.ts
export default {
  async fetch(req: Request): Promise<Response> {
    if (req.url === "/health") {
      return new Response("ok", { status: 200 });
    }
    return new Response("Hello from jam! You requested " + req.url);
  },
};
```

Run it directly over HTTP (or pre-build a `.jam` artifact for production with `jam build worker.ts -o worker.jam`):

```sh
jam serve worker.ts --port 8787
```

```sh
curl http://127.0.0.1:8787/health
# ok

curl http://127.0.0.1:8787/world
# Hello from jam! You requested /world
```

See [examples/](examples/) for more runnable apps, including [`hello`](examples/hello/), [`aot-compute`](examples/aot-compute/), [`web-api`](examples/web-api/), and [`multi-file`](examples/multi-file/).

## Documentation

- [User Guide](docs/README.md) — Book-style guide to installing `jam`, writing and serving workers, security/isolation, production `.jam` builds, and the Supported APIs appendix.
- [Benchmarks](bench/README.md) — Latest benchmark summary, raw JSON results, and reproduction instructions.
- [Examples](examples/) — Runnable worker apps covering pure-AOT compute, Web Standards APIs, and multi-file bundling.

## License

Licensed under the [MIT License](LICENSE).
