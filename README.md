# jam

An ahead-of-time (AOT) compiled, ultra-dense TypeScript and JavaScript Workers runtime for untrusted code. `jam` compiles standard `fetch` workers into tiny, relocation-free flat `.jam` (`JAM1`) binary images via LLVM IR—falling back seamlessly to precompiled QuickJS-NG bytecode for dynamic JavaScript—and maps them directly into zygote-forked process sandboxes with zero `dlopen()`.

## Highlights

- **Tiny flat `.jam` artifacts:** Pure-AOT workers link in pure Blood directly from `clang -c` object files into self-contained `JAM1` images with zero relocations, zero writable globals, and zero dynamic linker dependency.
- **Sub-millisecond cold starts:** ~0.44 ms steady-state cold start from a pre-warmed copy-on-write zygote.
- **High worker density:** ~880 KB physical footprint (~24 KB live heap) per worker on Apple Silicon macOS.
- **Unified AOT + hybrid pipeline:** Typed single-file workers lower straight to native LLVM machine code (`mode=aot`); multi-file ESM/CJS/JSON projects and dynamic JavaScript bundle automatically into a `hybrid` artifact (`mode=hybrid`) with precompiled QuickJS-NG bytecode.
- **Zero-`dlopen` sandboxing:** Strict `JAM1` header + SHA-256 verification (with optional Ed25519 signatures), anonymous sealed-FD transfer, symlink-confined bundling with automatic `package.json` lifecycle-script audits, CPU-time/wall-time preemption, and Linux namespaces + `MDWE` + `seccomp-bpf` isolation (with `setrlimit` + `MAP_JIT` parity on macOS).

## Usage Examples

### 1. Pure-AOT TypeScript Worker

Typed single-file workers with `async`/`await` computation and route branching compile directly to native machine code (`mode=aot`).

```ts
// worker.ts
async function sumTo(n: number): Promise<number> {
  let total = 0;
  let i = 1;
  while (i <= n) {
    total += i;
    i += 1;
  }
  return total;
}

export default {
  async fetch(req: Request): Promise<Response> {
    if (req.url === "/health") {
      return new Response("ok", { status: 200 });
    }
    const total = await sumTo(1000);
    return new Response("{\"url\":\"" + req.url + "\",\"sum\":" + total + "}");
  },
};
```

Build and run the worker (pass `--emit-ll` to `jam build` to keep the generated LLVM IR alongside the binary):

```sh
jam build worker.ts -o worker.jam
jam serve worker.jam --port 8787
```

Query both routes:

```sh
curl http://127.0.0.1:8787/health
# ok

curl http://127.0.0.1:8787/
# {"url":"/","sum":500500}
```

### 2. Web Standards Routing & JSON API

Built-in Web APIs like `URL`, `URLSearchParams`, `btoa`, `TextEncoder`, and `JSON` let you handle query parameters, request bodies, status codes, and response headers with zero external dependencies.

```ts
// api.ts
export default {
  async fetch(req: Request): Promise<Response> {
    const url = new URL(req.url, "http://localhost");

    if (url.pathname === "/greet") {
      const name = url.searchParams.get("name") ?? "world";
      const body = JSON.stringify({
        greeting: `Hello, ${name}!`,
        encoded: btoa(name),
      });
      return new Response(body, {
        status: 200,
        headers: { "content-type": "application/json; charset=utf-8" },
      });
    }

    if (req.method === "POST" && url.pathname === "/echo") {
      const bytes = new TextEncoder().encode(req.body);
      return new Response(
        JSON.stringify({ bytes: bytes.byteLength, body: req.body }),
        { status: 200, headers: { "content-type": "application/json; charset=utf-8" } },
      );
    }

    return new Response("Not Found", {
      status: 404,
      headers: { "content-type": "text/plain; charset=utf-8" },
    });
  },
};
```

Build, serve, and test each route:

```sh
jam build api.ts -o api.jam
jam serve api.jam --port 8787
```

```sh
curl "http://127.0.0.1:8787/greet?name=Ada"
# {"greeting":"Hello, Ada!","encoded":"QWRh"}

curl -X POST -d "hello jam" http://127.0.0.1:8787/echo
# {"bytes":9,"body":"hello jam"}

curl -i http://127.0.0.1:8787/missing
# HTTP/1.1 404 Not Found
# ...
# Not Found
```

### 3. Multi-File Bundle, Static Analysis & Verification

`jam build` automatically bundles ESM TypeScript modules and JSON imports into a single verified artifact. You can inspect the bundle and analysis results with `jam analyze`, and verify compiled binaries (or audit `package.json` for risky lifecycle scripts) with `jam verify`.

```json
// config.json
{ "service": "pricing", "taxRate": 0.08 }
```

```ts
// math.ts
export function withTax(amount: number, rate: number): number {
  return Math.round(amount * (1 + rate) * 100) / 100;
}
```

```ts
// index.ts
import config from "./config.json";
import { withTax } from "./math";

export default {
  async fetch(req: Request): Promise<Response> {
    const url = new URL(req.url, "http://localhost");
    const amount = Number(url.searchParams.get("amount") ?? "0");
    const total = withTax(amount, config.taxRate);
    return new Response(
      JSON.stringify({ service: config.service, amount, total }),
      { status: 200, headers: { "content-type": "application/json; charset=utf-8" } },
    );
  },
};
```

Build, inspect, verify, and serve:

```sh
jam build index.ts -o pricing.jam
jam analyze index.ts
jam verify pricing.jam
jam serve pricing.jam --port 8787
```

```sh
curl "http://127.0.0.1:8787/quote?amount=25"
# {"service":"pricing","amount":25,"total":27}
```

You can also audit a project manifest for unsafe lifecycle scripts before bundling:

```sh
jam verify package.json
```

## CLI Reference

| Command | Description |
| --- | --- |
| `jam build <worker.ts\|worker.js> [-o <out.jam>] [--emit-ll]` | Compile (and bundle if multi-file) a worker into a verified flat `.jam` (`JAM1`) artifact. Optionally keep generated LLVM IR with `--emit-ll`. |
| `jam serve <worker.jam> [--port 8787] [--max-requests 0]` | Spawn a sandboxed worker from a zygote and serve it over HTTP/1.1 (`--max-requests 0` runs indefinitely). |
| `jam verify <worker.jam\|package.json>` | Run static `JAM1` header/bounds/SHA-256 verification on a compiled worker artifact, or audit `package.json` for risky lifecycle scripts. |
| `jam analyze <worker.ts>` | Print module count and static analysis summary (shapes, devirtualization targets, captures, escapes, frames). |
| `jam preflight` | Check the local toolchain (Clang/LLVM, QuickJS-NG, arena, sandbox posture, `seccomp-bpf` self-test, TypeScript frontend). |
| `jam bench [reqs] [conc] [density]` | Run built-in cold-start, worker density, and multiplexed IPC throughput benchmarks (defaults: `10000 32 100`). |
| `jam --version` / `-v` | Print the `jam` version. |

## Supported Web APIs

`jam` currently provides built-in native implementations of:

- `URL`, `URLSearchParams`
- `TextEncoder`, `TextDecoder`
- `atob`, `btoa`
- `JSON`
- `FormData`
- `DOMException`
- `Buffer`
- `Response` (minimal shim)

See the [Roadmap](ROADMAP.md) for upcoming WebCrypto, Events/Abort/Timers, Streams, and full Fetch (`Headers`, `Request`, `Response`, outbound `fetch()`).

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

- [Development Guide](DEVELOPMENT.md) — Building `jam` from source, installing dependencies, running tests, conformance suites, benchmarks, and contributing.
- [Architecture Design](docs/architecture.md) — System architecture, TypeScript frontend, LLVM IR lowering, memory model, zygote/seccomp isolation, IPC protocol, and host networking engine.
- [Roadmap](ROADMAP.md) — Upcoming milestones, shared invariants, and acceptance criteria.
