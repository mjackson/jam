# 6. Web APIs & CLI Reference

This chapter lists the built-in Web Platform APIs available inside `jam` workers today and provides a complete reference for the `jam` CLI.

## Built-In Web APIs

Core Web Standards APIs are implemented in pure Blood (`packages/web`) and exposed lazily on `globalThis` for hybrid/JavaScript workers via thin QuickJS-NG bindings:

| Global | Status | Notes |
| --- | --- | --- |
| `URL` | Available | WHATWG URL parser, getters/setters, `URL.canParse`, and `toJSON`. |
| `URLSearchParams` | Available | Parsing, mutation, iteration, sorting, and serialization. |
| `TextEncoder` | Available | UTF-8 `encode` and `encodeInto`. |
| `TextDecoder` | Available | Encoding label resolution, `fatal`/`ignoreBOM` options, and streaming `decode`. |
| `atob` / `btoa` | Available | Base64 decoding and encoding. |
| `Buffer` | Available | Encoding resolution, `encode`, and `decode`. |
| `FormData` | Minimal | Minimal stub implementation (full `formData()` body parsing planned in Milestone 5). |
| `DOMException` | Available | Error names and legacy numeric codes. |
| `Response` | Minimal | Minimal shim supporting status, body, and headers (full Fetch API planned in Milestone 5). |
| `JSON` | Available | Provided by QuickJS-NG's built-in `JSON` implementation. |

### Quick Examples

#### `URL` & `URLSearchParams`

```ts
const url = new URL("/search?q=jam&sort=asc", "http://localhost");
url.pathname;                    // "/search"
url.searchParams.get("q");       // "jam"
url.searchParams.append("p", "2");
url.toString();                  // "http://localhost/search?q=jam&sort=asc&p=2"
```

#### `TextEncoder` & `TextDecoder`

```ts
const encoder = new TextEncoder();
const bytes = encoder.encode("hello jam");
const text = new TextDecoder().decode(bytes); // "hello jam"
```

#### `btoa` & `atob`

```ts
const encoded = btoa("Ada"); // "QWRh"
const decoded = atob(encoded); // "Ada"
```

> [!NOTE]
> **Upcoming APIs:** WebCrypto (`crypto` / `SubtleCrypto`), Events/`AbortController`/Timers/`console`/`structuredClone`, WHATWG Streams (`ReadableStream`/`WritableStream`/`TransformStream`), and full Fetch (`Headers`, `Request`, `Response`, `Blob`/`File`, outbound `fetch()`) are tracked in [ROADMAP.md](../ROADMAP.md) (Milestones 2–5).

## CLI Reference

```text
jam <build <worker.ts|worker.js> [-o <out.jam>] | serve <worker.jam> [--port 8787] | --version | --help>
```

### Commands

| Command | Description | Exit codes |
| --- | --- | --- |
| `jam build <worker.ts\|worker.js> [-o <out.jam>]` | Compile (and bundle if multi-file) a TypeScript or JavaScript worker into a verified flat `.jam` (`JAM1`) artifact, auditing `package.json` manifests automatically. When `-o` is omitted, writes `<input>.jam`. | `0` success, `1` build/audit/I/O error, `2` usage error |
| `jam serve <worker.jam> [--port 8787]` | Verify a `.jam` artifact, spawn an isolated worker from a clean zygote, and serve it over HTTP/1.1 on `127.0.0.1:<port>` (valid ports: `1`–`65535`, default `8787`). | `0` clean exit, `1` startup/runtime error, `2` usage error |
| `jam --version` / `jam -v` | Print the installed `jam` version. | `0` |
| `jam --help` / `jam -h` | Print CLI usage summary. | `0` (also shown with exit code `2` on unknown commands) |

### Environment Notes

- `jam build` invokes `clang` from your `PATH` to compile LLVM IR into an object file.
- `jam serve` requires no external toolchain.
- Internal developer and conformance tools (`tools/wpt`, `tools/bench`, `tools/ts_conformance`) are intentionally separate from the public `jam` CLI; see the [Development Guide](../DEVELOPMENT.md).

---

[← 5. Security & Isolation](./05-security-and-isolation.md) · [Table of Contents](./README.md)
