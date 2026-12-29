# Appendix B: Node.js API Compatibility

`jam` is a Web Standards–first, OS-sandboxed worker runtime. Direct host filesystem, raw network socket, and process-spawning APIs are intentionally disallowed by the sandbox. Supported Node.js built-in modules (`node:events`, `node:util`, and `node:buffer`) require the explicit `node:` prefix; bare specifiers continue resolving via `node_modules/`.

Every entry below links to its official Node.js documentation.

## Status Legend

- **✅ Supported** — Full or spec-compliant support.
- **🟡 Partial** — Partially supported; see [Partial Support Details](#partial-support-details) for what is and is not supported.
- **❌ Not supported** — Not currently implemented.

## Globals

| Global | Support | Notes |
| --- | --- | --- |
| [`Buffer`](https://nodejs.org/api/buffer.html) | 🟡 Partial | Available on `globalThis` and `node:buffer` (inherits `Uint8Array`, native Blood codecs). [Details](#buffer-global-and-nodebuffer) |
| [`process`](https://nodejs.org/api/process.html) | ❌ Not supported | Not currently implemented (`process.env` planned via `jam.json`). |
| [`global`](https://nodejs.org/api/globals.html#global) | ❌ Not supported | Use standard [`globalThis`](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/globalThis). |
| [`__dirname`](https://nodejs.org/api/modules.html#__dirname) / [`__filename`](https://nodejs.org/api/modules.html#__filename) | ❌ Not supported | Workers run from in-memory `.jam` artifacts with no host filesystem paths. |

## Built-In Modules (`node:*`)

| Module | Support | Notes |
| --- | --- | --- |
| [`node:buffer`](https://nodejs.org/api/buffer.html) | 🟡 Partial | Exports `Buffer`, `SlowBuffer`, `INSPECT_MAX_BYTES`, `kMaxLength`, `kStringMaxLength`, `constants`, `atob`, and `btoa` ([details](#buffer-global-and-nodebuffer)). |
| [`node:crypto`](https://nodejs.org/api/crypto.html) | ❌ Not supported | Use Web Crypto ([`crypto` / `SubtleCrypto`](./appendix-a-web-apis.md)) instead. |
| [`node:events`](https://nodejs.org/api/events.html) | 🟡 Partial | `EventEmitter`, `once()`, `listenerCount()`, `getEventListeners()`, `setMaxListeners()`, `addAbortListener()`, `errorMonitor`, `captureRejectionSymbol`, and `defaultMaxListeners` ([details](#nodeevents)). |
| [`node:util`](https://nodejs.org/api/util.html) | 🟡 Partial | `promisify`, `callbackify`, `TextEncoder`, `TextDecoder`, `inspect`, `format`, `formatWithOptions`, `inherits`, `deprecate`, `stripVTControlCharacters`, and `types` ([details](#nodeutil)). |
| [`node:sqlite`](https://nodejs.org/api/sqlite.html) | ❌ Not supported | Planned (sandboxed over per-worker VFS). |
| [`node:url`](https://nodejs.org/api/url.html) | ❌ Not supported | Use Web [`URL` and `URLSearchParams`](./appendix-a-web-apis.md) globals instead. |
| [`node:timers`](https://nodejs.org/api/timers.html) | ❌ Not supported | Use global [`setTimeout()` / `clearTimeout()` / `setInterval()` / `clearInterval()`](./appendix-a-web-apis.md). |
| [`node:stream`](https://nodejs.org/api/stream.html) | ❌ Not supported | Not currently implemented (WHATWG Streams planned). |
| [`node:path`](https://nodejs.org/api/path.html) | ❌ Not supported | Not currently implemented. |
| [`node:assert`](https://nodejs.org/api/assert.html) | ❌ Not supported | Not currently implemented. |
| [`node:querystring`](https://nodejs.org/api/querystring.html) | ❌ Not supported | Use Web [`URLSearchParams`](./appendix-a-web-apis.md) instead. |
| [`node:string_decoder`](https://nodejs.org/api/string_decoder.html) | ❌ Not supported | Use Web [`TextDecoder`](./appendix-a-web-apis.md#textdecoder) instead. |
| [`node:zlib`](https://nodejs.org/api/zlib.html) | ❌ Not supported | Not currently implemented. |
| [`node:async_hooks`](https://nodejs.org/api/async_hooks.html) | ❌ Not supported | Not currently implemented. |
| [`node:http`](https://nodejs.org/api/http.html) / [`node:https`](https://nodejs.org/api/https.html) | ❌ Not supported | Workers handle HTTP via `export default { fetch(req) }`; outbound `fetch()` planned. |
| [`node:process`](https://nodejs.org/api/process.html) | ❌ Not supported | Not currently implemented (`process.env` planned via `jam.json`). |
| [`node:fs`](https://nodejs.org/api/fs.html) | ❌ Not supported | Direct host filesystem access is blocked by the worker sandbox. |
| [`node:child_process`](https://nodejs.org/api/child_process.html) | ❌ Not supported | Process spawning is blocked by the worker sandbox. |
| [`node:net`](https://nodejs.org/api/net.html) / [`node:tls`](https://nodejs.org/api/tls.html) / [`node:dgram`](https://nodejs.org/api/dgram.html) / [`node:dns`](https://nodejs.org/api/dns.html) | ❌ Not supported | Direct raw network sockets are blocked by the worker sandbox. |
| [`node:os`](https://nodejs.org/api/os.html) | ❌ Not supported | Host OS inspection is blocked by the worker sandbox. |
| [`node:worker_threads`](https://nodejs.org/api/worker_threads.html) / [`node:cluster`](https://nodejs.org/api/cluster.html) | ❌ Not supported | Workers are single-threaded sandboxed processes managed by the `jam` host pool. |
| [`node:vm`](https://nodejs.org/api/vm.html) / [`node:v8`](https://nodejs.org/api/v8.html) | ❌ Not supported | `jam` does not use V8. |

## Partial Support Details

### Buffer (global and `node:buffer`)

Reference: [Node.js Buffer API](https://nodejs.org/api/buffer.html)

- **Supported:**
  - Global `Buffer` class and `node:buffer` exports (`Buffer`, `SlowBuffer` as an alias of `Buffer`, `INSPECT_MAX_BYTES`, `kMaxLength`, `kStringMaxLength`, `constants`, `atob`, `btoa`), backed by native Blood codecs.
  - Encodings: `utf8` / `utf-8`, `hex`, `base64`, `base64url`, `latin1` / `binary`, and `ascii`.
  - Static methods: [`Buffer.from()`](https://nodejs.org/api/buffer.html#static-method-bufferfromstring-encoding), [`Buffer.alloc()`](https://nodejs.org/api/buffer.html#static-method-bufferallocsize-fill-encoding), [`Buffer.allocUnsafe()`](https://nodejs.org/api/buffer.html#static-method-bufferallocunsafesize), [`Buffer.isBuffer()`](https://nodejs.org/api/buffer.html#static-method-bufferisbufferobj), [`Buffer.byteLength()`](https://nodejs.org/api/buffer.html#static-method-bufferbytelengthstring-encoding), [`Buffer.concat()`](https://nodejs.org/api/buffer.html#static-method-bufferconcatlist-totallength), and [`Buffer.compare()`](https://nodejs.org/api/buffer.html#static-method-buffercomparebuf1-buf2).
  - Instance methods: [`toString()`](https://nodejs.org/api/buffer.html#buftostringencoding-start-end), [`equals()`](https://nodejs.org/api/buffer.html#bufequalsotherbuffer), [`compare()`](https://nodejs.org/api/buffer.html#bufcomparetarget-targetstart-targetend-sourcestart-sourceend), [`subarray()`](https://nodejs.org/api/buffer.html#bufsubarraystart-end), [`slice()`](https://nodejs.org/api/buffer.html#bufslicestart-end), plus inherited `Uint8Array` methods.
- **Not supported:**
  - Module exports `Blob`, `File`, `transcode`, `isUtf8`, `isAscii`, and `resolveObjectURL`.
  - `utf16le` and `ucs2` encodings.
  - Static methods and properties: `Buffer.isEncoding()`, `Buffer.allocUnsafeSlow()`, `Buffer.copyBytesFrom()`, and `Buffer.poolSize`.
  - Instance methods: numeric readers and writers (`readInt*`, `readUInt*`, `readFloat*`, `readDouble*`, `readBigInt64*`, `writeInt*`, `writeUInt*`, `writeFloat*`, `writeDouble*`, `writeBigInt64*`), `write()`, `copy()`, `fill()`, `indexOf()`, `lastIndexOf()`, `includes()`, `swap16()`, `swap32()`, `swap64()`, and `toJSON()`.

### `node:events`

Reference: [Node.js Events API](https://nodejs.org/api/events.html)

- **Supported:**
  - `EventEmitter` (default and named export, including ES6 subclassing and `util.inherits`) with `on`/`addListener`, `once`, `prependListener`, `prependOnceListener`, `off`/`removeListener`, `removeAllListeners`, `emit`, `eventNames`, `listeners`, `rawListeners`, `listenerCount`, `setMaxListeners`, and `getMaxListeners`, supporting both string and symbol event names, `'newListener'`/`'removeListener'` lifecycle hooks, `'error'` throws, and `errorMonitor`.
  - Named exports: `once(emitter, name, options)` (supports `EventEmitter`, `EventTarget`, and `AbortSignal`), `listenerCount`, `getEventListeners`, `setMaxListeners`, `addAbortListener`, `errorMonitor`, `captureRejectionSymbol`, and `defaultMaxListeners`.
- **Not supported:**
  - `events.on()` async iterator, `captureRejections` automatic promise rejection forwarding, and `EventEmitterAsyncResource`.

### `node:util`

Reference: [Node.js Util API](https://nodejs.org/api/util.html)

- **Supported:**
  - `promisify` (with `promisify.custom`), `callbackify`, `TextEncoder`, `TextDecoder`, `inspect` (cycle-safe with `inspect.custom` and `inspect.defaultOptions`), `format`, `formatWithOptions`, `inherits`, `deprecate`, `stripVTControlCharacters`, and `types` predicates for core JS/Web types (`Date`, `RegExp`, `Map`, `Set`, `Promise`, `ArrayBuffer`, `SharedArrayBuffer`, `DataView`, `TypedArray` variants, errors, proxies, boxed primitives, and `CryptoKey`).
- **Not supported:**
  - `parseArgs`, `styleText`, `debuglog`, `getSystemErrorName`, `isDeepStrictEqual`, `MIMEType`, `MIMEParams`, and `types.isExternal` / `types.isModuleNamespaceObject` / `types.isAsyncFunction` / `types.isGeneratorFunction` / `types.isGeneratorObject` / `types.isWeakMap` / `types.isWeakSet`.

---

[← Appendix A: Web API Compatibility](./appendix-a-web-apis.md) · [Table of Contents](./README.md)
