# 6. Web APIs & CLI Reference

This chapter lists the built-in Web Platform APIs available inside `jam` workers and provides a complete reference for the `jam` CLI.

## Built-In Web APIs

Core Web Standards APIs are implemented in pure Blood (`packages/web`) and loaded on demand on `globalThis` for hybrid/JavaScript workers via thin QuickJS-NG bindings:

| Global | Status | Notes |
| --- | --- | --- |
| `crypto`, `Crypto`, `SubtleCrypto`, `CryptoKey` | Available | WebCrypto: `getRandomValues`, `randomUUID` (including pure-AOT), `digest`, `sign`/`verify`, `encrypt`/`decrypt`, `generateKey`, `importKey`/`exportKey`, `deriveBits`/`deriveKey`, `wrapKey`/`unwrapKey` for SHA-1/256/384/512, HMAC, AES-GCM/CBC/CTR/KW, RSA-PSS, RSASSA-PKCS1-v1_5, RSA-OAEP, ECDSA/ECDH (P-256/P-384/P-521), HKDF, and PBKDF2. |
| `URL` | Available | WHATWG URL parser, getters/setters, `URL.canParse`, and `toJSON`. |
| `URLSearchParams` | Available | Parsing, mutation, iteration, sorting, and serialization. |
| `TextEncoder` | Available | UTF-8 `encode` and `encodeInto`. |
| `TextDecoder` | Available | Encoding label resolution, `fatal`/`ignoreBOM` options, and streaming `decode`. |
| `atob` / `btoa` | Available | Base64 decoding and encoding. |
| `Buffer` | Available | Encoding resolution, `encode`, and `decode`. |
| `FormData` | Minimal | Minimal stub implementation. |
| `DOMException`, `QuotaExceededError` | Available | Error names and legacy numeric codes. |
| `Response` | Minimal | Minimal implementation supporting status, body, and headers. |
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

#### WebCrypto (`crypto`)

```ts
const id = crypto.randomUUID();
const hash = await crypto.subtle.digest(
  "SHA-256",
  new TextEncoder().encode("hello jam"),
);
```

#### `btoa` & `atob`

```ts
const encoded = btoa("Ada"); // "QWRh"
const decoded = atob(encoded); // "Ada"
```

## CLI Reference

```text
jam <build <worker.ts|worker.js> [-o <out.jam>] | serve [<jam.json|worker.jam|worker.ts|worker.js>] [flags] | --version | --help>
```

### Commands

| Command | Description | Exit codes |
| --- | --- | --- |
| `jam serve [<jam.json\|worker.jam\|worker.ts\|worker.js>] [flags]` | Auto-discover `./jam.json` or load the specified config/`.jam`/`.ts`/`.js` worker (`.ts`, `.tsx`, `.mts`, `.cts`, `.js`, `.jsx`, `.mjs`, `.cjs`), route requests by `Host` and `path_prefix`, and serve via a unified `kqueue`/`epoll` event loop with sticky per-tenant worker pooling and CLI overrides (`--host`, `--port`, `--max-workers`, `--max-workers-per-tenant`, `--max-concurrent-requests`, `--max-memory`, `--max-cpu`, `--max-wall-time`, `--idle-timeout`, `--max-connections`). | `0` clean exit, `1` build/startup/runtime error, `2` usage error |
| `jam build <worker.ts\|worker.js> [-o <out.jam>]` | Pre-compile (and bundle if multi-file) a TypeScript or JavaScript worker into a verified, self-contained `.jam` (`JAM1`) artifact for production deployment, checking `package.json` manifests automatically. When `-o` is omitted, writes `<input>.jam`. | `0` success, `1` build/audit/I/O error, `2` usage error |
| `jam --version` / `jam -v` | Print the installed `jam` version. | `0` |
| `jam --help` / `jam -h` | Print CLI usage summary. | `0` (also shown with exit code `2` on unknown commands) |

### Environment Notes

- Compiling source files (`jam serve <worker.ts|worker.js>`, `jam build`, or `jam.json` entries pointing to `.ts`/`.js`) invokes `clang` from your `PATH` to compile LLVM IR into an object file.
- Serving prebuilt `.jam` artifacts (`jam serve <worker.jam>` or `.jam`-only `jam.json`) requires no external toolchain.
- Internal developer and conformance tools (`tools/wpt`, `tools/bench`, `tools/ts_conformance`) are intentionally separate from the public `jam` CLI; see the [Development Guide](../DEVELOPMENT.md).

---

[← 5. Building & Packaging for Production](./05-building-and-packaging.md) · [Table of Contents](./README.md)
