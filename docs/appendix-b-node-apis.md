# Appendix B: Node.js API Compatibility

`jam` is a Web Standards–first, OS-sandboxed worker runtime. Direct host filesystem, raw network socket, and process-spawning APIs are intentionally disallowed by the sandbox. Supported Node.js built-in modules (`node:events`, `node:util`, `node:buffer`, and `node:test`) are tested against <!-- node-compat-pin:start -->Node.js `v26.15.1` ("Lithium" Active LTS)<!-- node-compat-pin:end -->. Explicit `node:` specifiers always resolve to Jam's native built-ins; bare specifiers (`events`, `util`, `buffer`) automatically fall back to Jam's native built-ins when not installed in `node_modules/` (`node:test` always requires the explicit `node:` prefix).

Every entry below links to its official Node.js documentation.

## Status Legend

- **✅ Supported** — Full or spec-compliant support.
- **🟡 Partial** — Partially supported; see [Partial Support Details](#partial-support-details) for what is and is not supported.
- **❌ Not supported** — Not currently implemented.

## Globals

| Global | Support | Notes |
| --- | --- | --- |
| [`Buffer`](https://nodejs.org/api/buffer.html) | 🟡 Partial | Available on `globalThis` and `node:buffer` (inherits `Uint8Array`, native Blood codecs). [Details](#buffer-global-and-nodebuffer) |
| [`process`](https://nodejs.org/api/process.html) | ❌ Not supported | Planned (`process.env` via `jam.json`, `nextTick`, `hrtime.bigint()`, `uptime()`, `versions`, `platform`/`arch`, `cwd()`, and `stdout`/`stderr` log stream). |
| [`global`](https://nodejs.org/api/globals.html#global) | ❌ Not supported | Use standard [`globalThis`](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/globalThis). |
| [`__dirname`](https://nodejs.org/api/modules.html#__dirname) / [`__filename`](https://nodejs.org/api/modules.html#__filename) | ❌ Not supported | Workers run from in-memory `.jam` artifacts with no host filesystem paths. |

## Built-In Modules (`node:*`)

| Module | Support | Notes |
| --- | --- | --- |
| [`node:buffer`](https://nodejs.org/api/buffer.html) | 🟡 Partial | Exports `Buffer`, `SlowBuffer`, `INSPECT_MAX_BYTES`, `kMaxLength`, `kStringMaxLength`, `constants`, `atob`, and `btoa` ([details](#buffer-global-and-nodebuffer)). |
| [`node:crypto`](https://nodejs.org/api/crypto.html) | ❌ Not supported | Planned; use Web Crypto ([`crypto` / `SubtleCrypto`](./appendix-a-web-apis.md)) in the meantime. |
| [`node:events`](https://nodejs.org/api/events.html) | 🟡 Partial | `EventEmitter`, `once()`, `listenerCount()`, `getEventListeners()`, `setMaxListeners()`, `addAbortListener()`, `errorMonitor`, `captureRejectionSymbol`, and `defaultMaxListeners` ([details](#nodeevents)). |
| [`node:util`](https://nodejs.org/api/util.html) | 🟡 Partial | `promisify`, `callbackify`, `TextEncoder`, `TextDecoder`, `inspect`, `format`, `formatWithOptions`, `inherits`, `deprecate`, `stripVTControlCharacters`, and `types` ([details](#nodeutil)). |
| [`node:test`](https://nodejs.org/api/test.html) | 🟡 Partial | `test`, `describe`, `suite`, `it`, lifecycle hooks, `t.assert`, `t.plan`, `mock`, and `run()` ([details](#nodetest)). Requires explicit `node:test` specifier. |
| [`node:sqlite`](https://nodejs.org/api/sqlite.html) | ❌ Not supported | Planned (sandboxed over per-worker VFS). |
| [`node:url`](https://nodejs.org/api/url.html) | ❌ Not supported | Planned; use Web [`URL` and `URLSearchParams`](./appendix-a-web-apis.md) globals in the meantime. |
| [`node:timers`](https://nodejs.org/api/timers.html) | ❌ Not supported | Planned (including `node:timers/promises`); use global [`setTimeout()` / `clearTimeout()` / `setInterval()` / `clearInterval()`](./appendix-a-web-apis.md) in the meantime. |
| [`node:stream`](https://nodejs.org/api/stream.html) | ❌ Not supported | Planned (including `node:stream/promises` and `node:stream/web` backed by WHATWG Streams). |
| [`node:path`](https://nodejs.org/api/path.html) | ❌ Not supported | Planned (`posix` and `win32`). |
| [`node:assert`](https://nodejs.org/api/assert.html) | ❌ Not supported | Planned (including `node:assert/strict`). |
| [`node:querystring`](https://nodejs.org/api/querystring.html) | ❌ Not supported | Planned; use Web [`URLSearchParams`](./appendix-a-web-apis.md) in the meantime. |
| [`node:string_decoder`](https://nodejs.org/api/string_decoder.html) | ❌ Not supported | Planned (`StringDecoder` backed by `TextDecoder`). |
| [`node:zlib`](https://nodejs.org/api/zlib.html) | ❌ Not supported | Planned (`gzip`, `deflate`, `brotli`, and `zstd`). |
| [`node:async_hooks`](https://nodejs.org/api/async_hooks.html) | ❌ Not supported | Planned (`AsyncLocalStorage` and `AsyncResource`). |
| [`node:diagnostics_channel`](https://nodejs.org/api/diagnostics_channel.html) | ❌ Not supported | Planned. |
| [`node:http`](https://nodejs.org/api/http.html) / [`node:https`](https://nodejs.org/api/https.html) | ❌ Not supported | Workers handle HTTP via `export default { fetch(req) }`; outbound `fetch()` planned. |
| [`node:process`](https://nodejs.org/api/process.html) | ❌ Not supported | Planned (`process.env` via `jam.json`, `nextTick`, `hrtime.bigint()`, `uptime()`, `versions`, `platform`/`arch`, `cwd()`, and `stdout`/`stderr` log stream). |
| [`node:fs`](https://nodejs.org/api/fs.html) | ❌ Not supported | Planned sandboxed subset (including `node:fs/promises`) over per-worker VFS (`:memory:` and `fs_mounts`). Direct host filesystem access remains blocked by the worker sandbox. |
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

### `node:test`

Reference: [Node.js Test Runner API](https://nodejs.org/api/test.html)

- **Supported:**
  - Default callable `test` export and named exports `test`, `describe`, `suite`, `it` (with `.skip`, `.todo`, `.only`), `before`, `after`, `beforeEach`, `afterEach`, `mock`, and `run()`.
  - Sequential execution of sync, Promise-returning, and callback-style `(t, done)` tests with auto-scheduled microtask draining and `await run()` returning `{ passed, failed, skipped, todo, total, failures }`.
  - `TestContext` (`t`): `name`, `fullName`, `signal` (`AbortSignal` aborted during teardown), `skip()`, `todo()`, `diagnostic()`, `plan()`, `before`/`after`/`beforeEach`/`afterEach`, nested `t.test()`, built-in `t.assert` (`ok`, `strictEqual`, `notStrictEqual`, `equal`, `notEqual`, `deepStrictEqual`, `notDeepStrictEqual`, `deepEqual`, `notDeepEqual`, `throws`, `doesNotThrow`, `rejects`, `doesNotReject`, `match`, `doesNotMatch`, `ifError`, `fail`), and auto-restored `t.mock`.
  - `MockTracker` (`mock` and `t.mock`): `fn()`, `method()`, `reset()`, `restoreAll()`, `.mock.calls`, `.mock.callCount()`, `.mock.mockImplementation()`, `.mock.mockImplementationOnce()`, `.mock.resetCalls()`, and `.mock.restore()`.
- **Not supported:**
  - Concurrency / worker-thread isolation (`isolation`, `concurrency`), file discovery CLI (`node --test`), reporters (`node:test/reporters`), snapshot testing, and `mock.timers` / `mock.module` / `mock.getter` / `mock.setter`.

---

[← Appendix A: Web API Compatibility](./appendix-a-web-apis.md) · [Table of Contents](./README.md)
