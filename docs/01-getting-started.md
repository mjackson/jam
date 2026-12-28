# 1. Getting Started

This chapter walks you through installing `jam` and running your first isolated TypeScript or JavaScript worker over HTTP.

## Installing `jam`

### npm / `npx` (Recommended)

`jam` publishes prebuilt standalone binaries for `darwin-arm64`, `linux-x64`, and `linux-arm64` (Node.js `>=20`, no Blood toolchain required):

```sh
npx jam --version
npm install -g jam
```

### Standalone Archives

Download a prebuilt archive for your platform directly from [GitHub Releases](https://github.com/mjackson/jam/releases) and place the `jam` binary on your `PATH`.

### Building from Source

To build `jam` locally or contribute to the runtime, follow the [Development Guide](../DEVELOPMENT.md).

## Prerequisites

`jam` separates compiling from serving prebuilt artifacts so production runtime environments stay minimal:

| Command | External toolchain required | Notes |
| --- | --- | --- |
| `jam serve <worker.ts\|worker.js>` | `clang` | Compiles your worker automatically before serving (Xcode Command Line Tools on macOS; `sudo apt-get install clang` on Debian/Ubuntu). |
| `jam build <worker.ts\|worker.js>` | `clang` | Pre-builds a reusable `.jam` artifact for production deployments. |
| `jam serve <worker.jam>` | None | Runs a prebuilt `.jam` artifact with no external compiler or linker required. |

## Quickstart

### 1. Create a Worker

Save the following as `worker.ts`:

```ts
export default {
  async fetch(req: Request): Promise<Response> {
    if (req.url === "/health") {
      return new Response("ok", { status: 200 });
    }
    return new Response("Hello from jam! You requested " + req.url);
  },
};
```

### 2. Serve the Worker Directly

Run `worker.ts` (or a `.js` file) directly—`jam` compiles, audits, and verifies it automatically, then launches an isolated worker process on port `8787`:

```sh
jam serve worker.ts --port 8787
```

```text
jam listening on http://127.0.0.1:8787 (worker pid=... rss=...KB footprint=...KB)
```

### 3. Send Requests

In another terminal:

```sh
curl http://127.0.0.1:8787/health
# ok

curl http://127.0.0.1:8787/world
# Hello from jam! You requested /world
```

When you are ready to deploy to production without `clang` or source compilation on startup, see [5. Building & Packaging for Production (`.jam`)](./05-building-and-packaging.md).

## Explore the Examples

The repository includes runnable examples under [examples/](../examples/):

- [`hello/`](../examples/hello/) — Minimal single-file worker with a `/health` route (`mode=aot`).
- [`aot-compute/`](../examples/aot-compute/) — Typed `async`/`await` computation lowered directly to native machine code (`mode=aot`).
- [`web-api/`](../examples/web-api/) — Built-in Web Standards APIs (`URL`, `URLSearchParams`, `btoa`, `TextEncoder`, `JSON`) (`mode=hybrid`).
- [`multi-file/`](../examples/multi-file/) — ESM TypeScript module and JSON bundling (`mode=hybrid`).

---

[Table of Contents](./README.md) · [2. Writing Workers →](./02-writing-workers.md)
