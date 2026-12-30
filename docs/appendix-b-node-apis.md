# Appendix B: Node.js API Compatibility

`jam` is a Web Standards–first, OS-sandboxed worker runtime. Direct host filesystem, raw network socket, and process-spawning APIs are intentionally disallowed by the sandbox. Supported Node.js built-in modules (`node:assert`, `node:assert/strict`, `node:buffer`, `node:events`, `node:path`, `node:path/posix`, `node:path/win32`, `node:process`, `node:timers`, `node:timers/promises`, `node:util`, `node:util/types`, and `node:test`) are tested against <!-- node-compat-pin:start -->Node.js `v26.15.1` ("Lithium" Active LTS)<!-- node-compat-pin:end --> with a strict compatibility ratchet in `tools/node_compat/manifest.json` (`0` expected failures across all runnable upstream tests for supported built-ins). Explicit `node:` specifiers always resolve to Jam's native built-ins; bare specifiers (`assert`, `assert/strict`, `buffer`, `events`, `path`, `path/posix`, `path/win32`, `process`, `timers`, `timers/promises`, `util`, `util/types`) automatically fall back to Jam's native built-ins when not installed in `node_modules/` (`node:test` always requires the explicit `node:` prefix).

Every entry below links to its official Node.js documentation.

## Status Legend

- **✅ Supported** — Full or spec-compliant support.
- **🟡 Partial** — Partially supported; see [Partial Support Details](#partial-support-details) for what is and is not supported.
- **❌ Not supported** — Not currently implemented.

## Globals

| Global | Support | Notes |
| --- | --- | --- |
| [`Buffer`](https://nodejs.org/api/buffer.html) | 🟡 Partial | Available on `globalThis` and `node:buffer` (inherits `Uint8Array`, native Blood codecs). [Details](#buffer-global-and-nodebuffer) |
| [`process`](https://nodejs.org/api/process.html) | 🟡 Partial | Available on `globalThis` and `node:process` (`EventEmitter` subclass with `nextTick`, `emitWarning`, `env`, `versions`, `cwd()`, `uptime()`, `hrtime`, `exitCode`). [Details](#nodeprocess) |
| [`setImmediate()`](https://nodejs.org/api/timers.html#setimmediatecallback-args) / [`clearImmediate()`](https://nodejs.org/api/timers.html#clearimmediateimmediate) | 🟡 Partial | Available on `globalThis` and `node:timers` (returns `Immediate` object with `ref()`, `unref()`, `hasRef()`, `[Symbol.dispose]()`). [Details](#nodetimers) |
| [`global`](https://nodejs.org/api/globals.html#global) | ❌ Not supported | Use standard [`globalThis`](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/globalThis). |
| [`__dirname`](https://nodejs.org/api/modules.html#__dirname) / [`__filename`](https://nodejs.org/api/modules.html#__filename) | ❌ Not supported | Workers run from in-memory `.jam` artifacts with no host filesystem paths. |

## Built-In Modules (`node:*`)

| Module | Support | Notes |
| --- | --- | --- |
| [`node:buffer`](https://nodejs.org/api/buffer.html) | 🟡 Partial | Exports `Buffer`, `SlowBuffer`, `INSPECT_MAX_BYTES` (mutable getter/setter), `kMaxLength`, `kStringMaxLength`, `constants`, `atob`, `btoa`, `isAscii`, `isUtf8`, and `isLatin1` ([details](#buffer-global-and-nodebuffer)). |
| [`node:crypto`](https://nodejs.org/api/crypto.html) | ❌ Not supported | Planned; use Web Crypto ([`crypto` / `SubtleCrypto`](./appendix-a-web-apis.md)) in the meantime. |
| [`node:events`](https://nodejs.org/api/events.html) | 🟡 Partial | `EventEmitter`, `once()`, `listenerCount()`, `getEventListeners()`, `setMaxListeners()`, `getMaxListeners()`, `addAbortListener()`, `errorMonitor`, `captureRejectionSymbol`, and `defaultMaxListeners` ([details](#nodeevents)). |
| [`node:util`](https://nodejs.org/api/util.html) | 🟡 Partial | `promisify`, `callbackify`, `TextEncoder`, `TextDecoder`, `inspect`, `format`, `formatWithOptions`, `inherits`, `deprecate`, `stripVTControlCharacters`, `isDeepStrictEqual`, `isPartialDeepStrictEqual`, and `types` ([details](#nodeutil)). |
| [`node:util/types`](https://nodejs.org/api/util.html#utiltypes) | 🟡 Partial | Exports the same `types` singleton object and predicate functions as `node:util`'s `types` export ([details](#nodeutil)). |
| [`node:test`](https://nodejs.org/api/test.html) | 🟡 Partial | `test`, `describe`, `suite`, `it`, lifecycle hooks, `t.assert`, `t.plan`, `mock`, and `run()` ([details](#nodetest)). Requires explicit `node:test` specifier. |
| [`node:sqlite`](https://nodejs.org/api/sqlite.html) | ❌ Not supported | Planned (sandboxed over per-worker VFS). |
| [`node:url`](https://nodejs.org/api/url.html) | ❌ Not supported | Planned; use Web [`URL` and `URLSearchParams`](./appendix-a-web-apis.md) globals in the meantime. |
| [`node:timers`](https://nodejs.org/api/timers.html) | 🟡 Partial | Exports `setTimeout`, `clearTimeout`, `setInterval`, `clearInterval`, `setImmediate`, `clearImmediate`, and `promises` (`Timeout`/`Immediate` objects with `ref()`, `unref()`, `hasRef()`, `refresh()`, `[Symbol.dispose]()`, `[Symbol.toPrimitive]()`). `globalThis.setTimeout`/`setInterval` continue returning numeric HTML timer IDs for Web compatibility ([details](#nodetimers)). |
| [`node:timers/promises`](https://nodejs.org/api/timers.html#timers-promises-api) | 🟡 Partial | Exports `setTimeout`, `setImmediate`, `setInterval` (async iterator), and `scheduler` (`wait`, `yield`) with `AbortSignal` support ([details](#nodetimers)). |
| [`node:stream`](https://nodejs.org/api/stream.html) | ❌ Not supported | Planned (including `node:stream/promises` and `node:stream/web` backed by WHATWG Streams). |
| [`node:path`](https://nodejs.org/api/path.html) | ✅ Supported | Full `posix` and `win32` path APIs (`resolve`, `normalize`, `isAbsolute`, `join`, `relative`, `toNamespacedPath`, `dirname`, `basename`, `extname`, `format`, `parse`, `matchesGlob`, `sep`, `delimiter`, `posix`, `win32`, `_makeLong`) with Node `ERR_INVALID_ARG_TYPE` validation. Default export matches `posix`. |
| [`node:path/posix`](https://nodejs.org/api/path.html#pathposix) | ✅ Supported | Shares the same singleton object as `node:path`'s `posix` export (`path.posix === posix`). |
| [`node:path/win32`](https://nodejs.org/api/path.html#pathwin32) | ✅ Supported | Shares the same singleton object as `node:path`'s `win32` export (`path.win32 === win32`). |
| [`node:assert`](https://nodejs.org/api/assert.html) | 🟡 Partial | Callable `assert`/`ok`, `equal`/`notEqual`, `strictEqual`/`notStrictEqual`, `deepEqual`/`notDeepEqual`, `deepStrictEqual`/`notDeepStrictEqual`, `partialDeepStrictEqual`, `throws`/`doesNotThrow`, `rejects`/`doesNotReject`, `ifError`, `fail`, `match`/`doesNotMatch`, `AssertionError`, `Assert`, and `strict` ([details](#nodeassert)). |
| [`node:assert/strict`](https://nodejs.org/api/assert.html#strict-assertion-mode) | 🟡 Partial | Shares the same singleton object as `node:assert`'s `strict` export (`strict.strict === strict`) ([details](#nodeassert)). |
| [`node:querystring`](https://nodejs.org/api/querystring.html) | ❌ Not supported | Planned; use Web [`URLSearchParams`](./appendix-a-web-apis.md) in the meantime. |
| [`node:string_decoder`](https://nodejs.org/api/string_decoder.html) | ❌ Not supported | Planned (`StringDecoder` backed by `TextDecoder`). |
| [`node:zlib`](https://nodejs.org/api/zlib.html) | ❌ Not supported | Planned (`gzip`, `deflate`, `brotli`, and `zstd`). |
| [`node:async_hooks`](https://nodejs.org/api/async_hooks.html) | ❌ Not supported | Planned (`AsyncLocalStorage` and `AsyncResource`). |
| [`node:diagnostics_channel`](https://nodejs.org/api/diagnostics_channel.html) | ❌ Not supported | Planned. |
| [`node:http`](https://nodejs.org/api/http.html) / [`node:https`](https://nodejs.org/api/https.html) | ❌ Not supported | Workers handle HTTP via `export default { fetch(req) }`; outbound `fetch()` planned. |
| [`node:process`](https://nodejs.org/api/process.html) | 🟡 Partial | Exports the `globalThis.process` `EventEmitter` singleton and bound methods ([details](#nodeprocess)). |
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
  - Global `Buffer` class (callable with or without `new`) and `node:buffer` exports (`Buffer`, `SlowBuffer` as an alias of `Buffer`, mutable `INSPECT_MAX_BYTES` getter/setter, `kMaxLength`, `kStringMaxLength`, `constants`, `atob`, `btoa`, `isAscii`, `isUtf8`, and `isLatin1`), backed by native Blood codecs and validators.
  - Encodings: `utf8` / `utf-8`, `utf16le` / `utf-16le`, `ucs2` / `ucs-2`, `hex`, `base64`, `base64url`, `latin1` / `binary`, and `ascii`.
  - Static methods and properties: [`Buffer.from()`](https://nodejs.org/api/buffer.html#static-method-bufferfromstring-encoding) (including `ArrayBuffer`, `SharedArrayBuffer`, views, array-likes, and `{ type: 'Buffer', data }`), [`Buffer.alloc()`](https://nodejs.org/api/buffer.html#static-method-bufferallocsize-fill-encoding), [`Buffer.allocUnsafe()`](https://nodejs.org/api/buffer.html#static-method-bufferallocunsafesize), [`Buffer.allocUnsafeSlow()`](https://nodejs.org/api/buffer.html#static-method-bufferallocunsafeslowsize), [`Buffer.isBuffer()`](https://nodejs.org/api/buffer.html#static-method-bufferisbufferobj), [`Buffer.isEncoding()`](https://nodejs.org/api/buffer.html#static-method-bufferisencodingencoding), [`Buffer.byteLength()`](https://nodejs.org/api/buffer.html#static-method-bufferbytelengthstring-encoding), [`Buffer.stringLength()`](https://nodejs.org/api/buffer.html), [`Buffer.concat()`](https://nodejs.org/api/buffer.html#static-method-bufferconcatlist-totallength), [`Buffer.compare()`](https://nodejs.org/api/buffer.html#static-method-buffercomparebuf1-buf2), and `Buffer.poolSize`.
  - Instance methods and properties (generic on `Uint8Array`): `parent`, `offset`, `toString()`, `toLocaleString()`, `toJSON()`, `inspect()` / `[util.inspect.custom]()`, `equals()`, `compare()`, `copy()`, `fill()`, `write()`, `subarray()`, `slice()`, `indexOf()`, `lastIndexOf()`, `includes()` (including optional `end` parameter), `swap16()`, `swap32()`, `swap64()`, encoding slice/write helpers (`utf8*`, `hex*`, `base64*`, `base64url*`, `latin1*`, `ascii*`, `ucs2*`), and full numeric readers/writers (`readInt8`/`writeInt8`, `readUInt8`/`writeUInt8`, `readInt16LE/BE`/`writeInt16LE/BE`, `readUInt16LE/BE`/`writeUInt16LE/BE`, `readInt32LE/BE`/`writeInt32LE/BE`, `readUInt32LE/BE`/`writeUInt32LE/BE`, `readIntLE/BE`/`writeIntLE/BE`, `readUIntLE/BE`/`writeUIntLE/BE`, `readFloatLE/BE`/`writeFloatLE/BE`, `readDoubleLE/BE`/`writeDoubleLE/BE`, `readBigInt64LE/BE`/`writeBigInt64LE/BE`, `readBigUInt64LE/BE`/`writeBigUInt64LE/BE`, with exact `Uint` aliases), plus Node `ERR_*` error codes (`ERR_INVALID_ARG_TYPE`, `ERR_OUT_OF_RANGE`, `ERR_UNKNOWN_ENCODING`, `ERR_BUFFER_OUT_OF_BOUNDS`, `ERR_INVALID_BUFFER_SIZE`, `ERR_INVALID_ARG_VALUE`).
- **Not supported:**
  - Module exports `Blob`, `File`, `transcode`, and `resolveObjectURL`.
  - Static method `Buffer.copyBytesFrom()`.

### `node:events`

Reference: [Node.js Events API](https://nodejs.org/api/events.html)

- **Supported:**
  - `EventEmitter` (default and named export, including ES6 subclassing and `util.inherits`) with `on`/`addListener` (identical function references), `once`, `prependListener`, `prependOnceListener`, `off`/`removeListener` (identical function references), `removeAllListeners`, `emit`, `eventNames`, `listeners`, `rawListeners`, `listenerCount(event, listener?)`, `setMaxListeners`, `getMaxListeners`, null-prototype `_events` mirror with `.warned` leak tracking, string and symbol event names, `'newListener'`/`'removeListener'` lifecycle hooks, `'error'` throws with `ERR_UNHANDLED_ERROR` (and `.context`), and `errorMonitor`.
  - Named exports: `once(emitter, name, options)` (supports `EventEmitter`, `EventTarget`, and `AbortSignal`), `listenerCount`, `getEventListeners`, `setMaxListeners`, `getMaxListeners`, `addAbortListener` (passes a trusted `abort` `Event`), `errorMonitor`, `captureRejectionSymbol`, and `defaultMaxListeners`, with Node `ERR_INVALID_ARG_TYPE` and `ERR_OUT_OF_RANGE` error codes.
- **Not supported:**
  - `events.on()` async iterator, `captureRejections` automatic promise rejection forwarding, and `EventEmitterAsyncResource`.

### `node:util`

Reference: [Node.js Util API](https://nodejs.org/api/util.html)

- **Supported:**
  - `promisify` (with `promisify.custom`), `callbackify`, `TextEncoder`, `TextDecoder`, `inspect` (cycle-safe with `<ref *N>` markers, `inspect.custom`, `inspect.defaultOptions`, `inspect.colors`, `inspect.styles`, `getters`, `showHidden`, `colors`, `numericSeparator`, direct `ArrayBuffer`/`SharedArrayBuffer`/`Buffer`/`URL` formatting, `null`-prototype constructor tracking, and RegExp syntax highlighting), `format`, `formatWithOptions` (including `inspectOptions` validation), `inherits` (with `ERR_INVALID_ARG_TYPE` checks), `deprecate` (validating optional `code` strings), `stripVTControlCharacters`, `isDeepStrictEqual` (including optional `skipPrototype`), `isPartialDeepStrictEqual`, and `types` (also available via `node:util/types` and bare `util/types` with identical object identity) covering core JS/Web types (`Date`, `RegExp`, `Map`, `Set`, `Promise`, `ArrayBuffer`, `SharedArrayBuffer`, `DataView`, `TypedArray` variants, errors, proxies, boxed primitives, and `CryptoKey`).
- **Not supported:**
  - `parseArgs`, `styleText`, `debuglog`, `getSystemErrorName`, `getCallSites`, `MIMEType`, `MIMEParams`, and `types.isExternal` / `types.isModuleNamespaceObject` / `types.isAsyncFunction` / `types.isGeneratorFunction` / `types.isGeneratorObject` / `types.isWeakMap` / `types.isWeakSet`.

### `node:assert`

Reference: [Node.js Assert API](https://nodejs.org/api/assert.html)

- **Supported:**
  - Callable `assert`/`ok`, `equal`, `notEqual`, `strictEqual`, `notStrictEqual`, `deepEqual`, `notDeepEqual`, `deepStrictEqual`, `notDeepStrictEqual`, `partialDeepStrictEqual`, `throws`, `doesNotThrow`, `rejects`, `doesNotReject`, `ifError`, `fail`, `match`, `doesNotMatch`, `AssertionError` (with `code: 'ERR_ASSERTION'`, `generatedMessage`, `actual`, `expected`, `operator`, `diff`, and V8-compatible stack header), `Assert` class, and `strict` namespace (`node:assert/strict` and bare `assert/strict` share identical object identity).
  - Reuses Jam's cycle-safe deep equality engine across objects, arrays, `Date`, `RegExp`, `Map`, `Set`, `ArrayBuffer`, `SharedArrayBuffer`, `TypedArray` (including `Float16Array` loose `+0`/`-0` equality), and boxed primitives.
- **Not supported:**
  - Myers diff output, `CallTracker` (deprecated), and `stderr`/`stdout` diff streaming options.

### `node:process`

Reference: [Node.js Process API](https://nodejs.org/api/process.html)

- **Supported:**
  - `globalThis.process` and `node:process` (bare `process` fallback) sharing one `EventEmitter` singleton with `nextTick()`, `emitWarning()`, `env`, `version`, `versions`, `platform`, `arch`, `argv`, `argv0`, `execArgv`, `execPath`, `pid`, `ppid`, `title`, validated mutable `exitCode`, `cwd()` (returns `'/'`), `uptime()`, `hrtime()` / `hrtime.bigint()`, `features`, `allowedNodeEnvironmentFlags`, `setUncaughtExceptionCaptureCallback()`, and `hasUncaughtExceptionCaptureCallback()`.
- **Not supported:**
  - OS signals (`process.kill`), `process.exit()`, `process.abort()`, `process.chdir()`, `process.umask()`, POSIX uid/gid APIs, `dlopen`, `stdio` streams, `memoryUsage`/`cpuUsage`/`threadCpuUsage`/`getActiveResourcesInfo`, `report`, `permission`, `loadEnvFile`, `process.binding`, and C++ `process.env` string-coercion interceptors.

### `node:timers`

Reference: [Node.js Timers API](https://nodejs.org/api/timers.html)

- **Supported:**
  - `globalThis.setImmediate()` / `clearImmediate()` returning `Immediate` objects with `ref()`, `unref()`, `hasRef()`, `[Symbol.dispose]()`, and `[Symbol.toPrimitive]()`.
  - `node:timers` (`setTimeout`, `clearTimeout`, `setInterval`, `clearInterval`, `setImmediate`, `clearImmediate`, `promises`) returning `Timeout`/`Immediate` objects with `refresh()` and `[util.promisify.custom]`. `globalThis.setTimeout`/`setInterval` intentionally remain Web-spec numeric timer IDs for HTML/WPT compatibility, while `clearTimeout`/`clearInterval` accept both numeric IDs and `Timeout`/`Immediate` objects.
  - `node:timers/promises` (`setTimeout`, `setImmediate`, `setInterval` async iterator, and `scheduler.wait`/`scheduler.yield`) with `AbortSignal` support (`ABORT_ERR`).
- **Not supported:**
  - `TimeoutOverflowWarning` / NaN-duration warnings, `unref()` early worker exit semantics, and `> 64` timer callback arguments.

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
