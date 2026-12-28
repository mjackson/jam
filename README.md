# jam

Zero-JIT, isolated JavaScript workers in under 1ms.

Pack thousands of OS-sandboxed TypeScript and JavaScript workers onto a single machine—~0.44 ms cold starts, ~880 KB memory footprint, no V8, no JIT, no containers. `jam` compiles `fetch` workers ahead of time into tiny `.jam` binaries via LLVM, with QuickJS-NG as a built-in fallback for dynamic JavaScript.

## Highlights

- **Tiny flat `.jam` artifacts:** Pure-AOT workers link in pure Blood directly from `clang -c` object files into self-contained `JAM1` images with zero relocations, zero writable globals, and zero dynamic linker dependency.
- **Sub-millisecond cold starts:** ~0.44 ms steady-state cold start from a pre-warmed copy-on-write zygote.
- **High worker density:** ~880 KB physical footprint (~24 KB live heap) per worker on Apple Silicon macOS.
- **Unified AOT + hybrid pipeline:** Typed single-file workers lower straight to native LLVM machine code (`mode=aot`); multi-file ESM/CJS/JSON projects and dynamic JavaScript bundle automatically into a `hybrid` artifact (`mode=hybrid`) with precompiled QuickJS-NG bytecode.
- **Zero-`dlopen` sandboxing:** Strict `JAM1` header + SHA-256 verification (with optional Ed25519 signatures), anonymous sealed-FD transfer, symlink-confined bundling with automatic `package.json` lifecycle-script audits, CPU-time/wall-time preemption, and Linux namespaces + `MDWE` + `seccomp-bpf` isolation (with `setrlimit` + `MAP_JIT` parity on macOS).

## Install

Run `jam` directly with `npx` or install it globally from npm (prebuilt standalone binaries for `darwin-arm64`, `linux-x64`, and `linux-arm64`, Node.js `>=20`, no Blood toolchain required):

```sh
npx jam --version
npm install -g jam
```

Or download a standalone archive directly from [GitHub Releases](https://github.com/mjackson/jam/releases).

> **Note:** `jam build` invokes your system `clang` to compile LLVM IR into a flat `.jam` object image (Xcode Command Line Tools on macOS; `sudo apt-get install clang` on Debian/Ubuntu). `jam serve` requires no external toolchain.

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

Build and run it as a verified flat `.jam` image:

```sh
jam build worker.ts -o worker.jam
jam serve worker.jam --port 8787
```

```sh
curl http://127.0.0.1:8787/health
# ok

curl http://127.0.0.1:8787/world
# Hello from jam! You requested /world
```

See [examples/](examples/) for more runnable apps, including [`hello`](examples/hello/), [`aot-compute`](examples/aot-compute/), [`web-api`](examples/web-api/), and [`multi-file`](examples/multi-file/).

## CLI Reference

| Command | Description |
| --- | --- |
| `jam build <worker.ts\|worker.js> [-o <out.jam>]` | Compile (and bundle if multi-file) a worker into a verified flat `.jam` (`JAM1`) artifact, auditing any `package.json` manifests automatically. |
| `jam serve <worker.jam> [--port 8787]` | Spawn a sandboxed worker from a zygote and serve it over HTTP/1.1. |
| `jam --version` / `-v` | Print the `jam` version. |
| `jam --help` / `-h` | Print CLI usage information. |

## Supported Web APIs

`jam` currently provides built-in native implementations of:

- `crypto`, `Crypto`, `SubtleCrypto`, `CryptoKey` (WebCrypto: `getRandomValues`, `randomUUID` including pure-AOT, `digest`, `sign`/`verify`, `encrypt`/`decrypt`, `generateKey`, `importKey`/`exportKey`, `deriveBits`/`deriveKey`, `wrapKey`/`unwrapKey` for SHA-1/256/384/512, HMAC, AES-GCM/CBC/CTR/KW, RSA-PSS, RSASSA-PKCS1-v1_5, RSA-OAEP, ECDSA/ECDH P-256/P-384/P-521, HKDF, PBKDF2)
- `URL`, `URLSearchParams`
- `TextEncoder`, `TextDecoder`
- `atob`, `btoa`
- `FormData`
- `DOMException`, `QuotaExceededError`
- `Buffer`
- `Response` (minimal shim)

QuickJS-NG's built-in `JSON` is used directly in hybrid/JS workers. See the [Roadmap](ROADMAP.md) for upcoming Events/Abort/Timers, Streams, and full Fetch (`Headers`, `Request`, `Response`, outbound `fetch()`).

## Benchmarks

Snapshot measured on Apple Silicon macOS (see [DEVELOPMENT.md](DEVELOPMENT.md#benchmarks) to reproduce):

| Metric | **jam** (AOT LLVM IR + Clean Re-exec Zygote) | **Bun 1.5.0** (`--compile --aot`) | **QuickJS-NG** (Interpreted) |
|---|---:|---:|---:|
| Worker artifact size | **8.3 KB** (`.jam`) | 51.1 MB standalone / 606.6 KB module | 1.16 MB |
| Steady-state cold start | **0.44 ms** | 13.48 ms | 2.94 ms |
| Footprint / worker (macOS 16 KB pages) | **880 KB** physical footprint (**24 KB** live heap; **1.2 MB** RSS) | 20.7 MB RSS | 2.35 MB RSS |
| Hello throughput (multiplexed IPC) | **348,310 req/s** | — | — |
| Compute throughput (`computeSum(1000)` + JSON) | **276,533 req/s** (multiplexed IPC) | — | 66,346 req/s (in-proc) |
| HTTP/1.1 keep-alive (single Python client) | **9,449 req/s** (sandboxed + `poll(2)` IPC) | 11,353 req/s (in-proc) | — |

## Documentation & Contributing

- [User Guide](docs/README.md) — Book-style guide to installing `jam`, writing and building workers, serving `.jam` binaries, security/isolation, and built-in Web APIs.
- [Examples](examples/) — Runnable worker apps covering pure-AOT compute, Web Standards APIs, and multi-file bundling.
- [Development Guide](DEVELOPMENT.md) — Building `jam` from source, installing dependencies, running tests, conformance suites, benchmarks, and contributing.
- [Architecture Design](DESIGN.md) — System architecture, TypeScript frontend, LLVM IR lowering, memory model, zygote/seccomp isolation, IPC protocol, and host networking engine.
- [Roadmap](ROADMAP.md) — Upcoming milestones, shared invariants, and acceptance criteria.
- [LICENSE](LICENSE) — MIT License.
- [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) — QuickJS-NG and Blood toolchain notices.
