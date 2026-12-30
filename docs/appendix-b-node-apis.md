# Appendix B: Node.js API Compatibility

> **Current Status:** `node:*` built-in modules and Node.js globals (`Buffer`, `process`, `setImmediate`) are **explicitly deferred / out of scope** while Jam completes its 3-tier Web Standards APIs ([Appendix A](./appendix-a-web-apis.md)) and AOT compiler ratchets.

`jam` is a Web Standards–first, OS-sandboxed worker runtime. Direct host filesystem, raw network socket, and process-spawning APIs are intentionally disallowed by the worker sandbox.

## Guidance

Use standard Web Platform APIs documented in [Appendix A: Web API Compatibility](./appendix-a-web-apis.md) instead of `node:*` imports:

| Node.js API | Web Standard Alternative |
| --- | --- |
| `node:buffer` (`Buffer`) | `Uint8Array`, `DataView`, `ArrayBuffer`, `TextEncoder`/`TextDecoder`, `atob()`/`btoa()` |
| `node:crypto` | `crypto` (`getRandomValues()`, `randomUUID()`) and `crypto.subtle` (`SubtleCrypto`) |
| `node:events` (`EventEmitter`) | `EventTarget`, `Event`, `CustomEvent`, `AbortController`, `AbortSignal` |
| `node:stream` | `ReadableStream`, `WritableStream`, `TransformStream`, `TextEncoderStream`, `TextDecoderStream` |
| `node:timers` / `node:timers/promises` | `setTimeout()`, `clearTimeout()`, `setInterval()`, `clearInterval()`, `queueMicrotask()`, `AbortSignal.timeout()` |
| `node:url` / `node:querystring` | `URL`, `URLSearchParams`, `URLPattern` |
| `node:zlib` | `CompressionStream`, `DecompressionStream` (`gzip`, `deflate`, `deflate-raw`) |
| `node:util` (`TextEncoder`, `TextDecoder`) | Global `TextEncoder`, `TextDecoder` |
| `node:http` / `node:https` | `export default { fetch(req) }`, `Headers`, `Request`, `Response`, `FormData`, `Blob`, `File` |

## Disallowed by the Worker Sandbox

The following APIs remain permanently disallowed in sandboxed workers:

- `node:child_process` (process spawning)
- `node:net`, `node:tls`, `node:dgram`, `node:dns` (raw network sockets)
- `node:os` (host OS inspection)
- `node:worker_threads`, `node:cluster` (workers are isolated single-threaded processes managed by the `jam` host pool)
- `node:vm`, `node:v8` (`jam` does not use V8)
- Direct host filesystem access (`node:fs` without future VFS sandboxing)

---

[← Appendix A: Web API Compatibility](./appendix-a-web-apis.md) · [Table of Contents](./README.md)
