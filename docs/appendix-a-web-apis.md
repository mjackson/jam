# Appendix A: Web API Compatibility

`jam` uses a strict 3-tier architecture for Web Platform APIs: untrusted byte parsing, codecs, crypto/header validation, and handle tables live in pure Blood (`packages/web/src/`); all JS-facing classes, prototypes, WebIDL coercion, Promises, and iterators live in precompiled TypeScript (`packages/web/builtins/web/`) with captured primordials and a private `ops` closure; and `packages/runtime/c/web_ops.c` exposes only flat primitive/byte ops bridging QuickJS-NG to Blood `@c_fn` entrypoints. In pure-AOT workers (`mode=aot`), core primitives (`crypto.randomUUID()`, `performance.now()`, `URL`, `URLSearchParams`, `atob`/`btoa`, `Response`) are also lowered natively.

Every API below links to its MDN Web Docs reference. For Node.js compatibility status, see [Appendix B: Node.js API Compatibility](./appendix-b-node-apis.md).

## Status Legend

- **✅ Supported** — Full or spec-compliant support (WPT-ratcheted with `0` expected failures across runnable suites).
- **🟡 Partial** — Partially supported; see [Partial Support Details](#partial-support-details) for what is and is not supported.
- **❌ Not supported** — Not currently implemented.

## Compatibility Matrix

| Category | API | Support | Notes |
| --- | --- | --- | --- |
| **Worker Global Scope** | [`WorkerGlobalScope`](https://developer.mozilla.org/en-US/docs/Web/API/WorkerGlobalScope) / [`DedicatedWorkerGlobalScope`](https://developer.mozilla.org/en-US/docs/Web/API/DedicatedWorkerGlobalScope) | ✅ Supported | Standard worker prototype chain (`globalThis instanceof DedicatedWorkerGlobalScope` / `WorkerGlobalScope` / `EventTarget`), `self`, `isSecureContext` (`true`), replaceable `origin` (`"null"`), `btoa()`/`atob()`, `reportError()`, and global `onerror` / `onunhandledrejection` / `onrejectionhandled` (`EventHandler` IDL attributes). |
| | [`navigator`](https://developer.mozilla.org/en-US/docs/Web/API/WorkerGlobalScope/navigator) / [`Navigator`](https://developer.mozilla.org/en-US/docs/Web/API/Navigator) | 🟡 Partial | Minimal WinterTC ECMA-429 `navigator` exposing `navigator.userAgent` (`"Jam"`) only ([details](#navigator)). |
| **Web Crypto** | [`crypto`](https://developer.mozilla.org/en-US/docs/Web/API/Crypto) / [`Crypto`](https://developer.mozilla.org/en-US/docs/Web/API/Crypto) | ✅ Supported | `getRandomValues()` and `randomUUID()` (including pure-AOT `mode=aot`). |
| | [`SubtleCrypto`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto) / [`CryptoKey`](https://developer.mozilla.org/en-US/docs/Web/API/CryptoKey) | 🟡 Partial | All 12 operations for RSA, EC (P-256/P-384/P-521), OKP (Ed25519/X25519), AES, HMAC, SHA, HKDF, and PBKDF2 ([details](#subtlecrypto--cryptokey)). |
| **URL** | [`URL`](https://developer.mozilla.org/en-US/docs/Web/API/URL) | 🟡 Partial | WHATWG parser, setters, `URL.canParse()`, `URL.parse()`, `toJSON()`, `urlencoded-parser` ([details](#url)). |
| | [`URLSearchParams`](https://developer.mozilla.org/en-US/docs/Web/API/URLSearchParams) | ✅ Supported | Full parsing, mutation, lookup, `size`, iteration, `sort()`, and serialization. |
| | [`URLPattern`](https://developer.mozilla.org/en-US/docs/Web/API/URLPattern) | ✅ Supported | Full pattern parser, component matching, `test()`, `exec()`, `hasRegExpGroups`, and `ignoreCase`. |
| **Encoding** | [`TextEncoder`](https://developer.mozilla.org/en-US/docs/Web/API/TextEncoder) | ✅ Supported | UTF-8 `encode()` and `encodeInto()`. |
| | [`TextDecoder`](https://developer.mozilla.org/en-US/docs/Web/API/TextDecoder) | 🟡 Partial | UTF-8, UTF-16LE/BE, Windows-1252, ISO-8859-2, and replacement labels with `fatal`, `ignoreBOM`, and streaming `decode()` ([details](#textdecoder--textdecoderstream)). |
| | [`TextEncoderStream`](https://developer.mozilla.org/en-US/docs/Web/API/TextEncoderStream) / [`TextDecoderStream`](https://developer.mozilla.org/en-US/docs/Web/API/TextDecoderStream) | 🟡 Partial | Streaming UTF-8 encoding and UTF-8 / UTF-16LE/BE / Windows-1252 / ISO-8859-2 / replacement decoding ([details](#textdecoder--textdecoderstream)). |
| **Base64** | [`atob()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/atob) / [`btoa()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/btoa) | ✅ Supported | Base64 decoding and encoding. |
| **Errors** | [`DOMException`](https://developer.mozilla.org/en-US/docs/Web/API/DOMException) / [`QuotaExceededError`](https://developer.mozilla.org/en-US/docs/Web/API/QuotaExceededError) | ✅ Supported | Standard error names, legacy numeric codes, and quota error subclass. |
| **Timers & Scheduling** | [`setTimeout()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/setTimeout) / [`clearTimeout()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/clearTimeout) | ✅ Supported | HTML timer semantics (string handlers, forwarded args, `this === globalThis`, nested >5 4 ms clamping), request-scoped and bounded by worker CPU/wall limits. |
| | [`setInterval()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/setInterval) / [`clearInterval()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/clearInterval) | ✅ Supported | Rescheduling interval timers with HTML clamping and safe in-callback cancellation. |
| | [`queueMicrotask()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/queueMicrotask) | ✅ Supported | Enqueues microtasks on the ECMAScript job queue and reports thrown exceptions via `error` events. |
| **Fetch & HTTP** | [`Headers`](https://developer.mozilla.org/en-US/docs/Web/API/Headers) | ✅ Supported | Full WHATWG `Headers` with guards, `getSetCookie()`, sorted iteration, `forEach()`, and WebIDL record/sequence coercion. |
| | [`Request`](https://developer.mozilla.org/en-US/docs/Web/API/Request) | ✅ Supported | Full WHATWG `Request` with `headers`, `method`, `url`, `duplex`, `signal`, `clone()`, proxied body transfer, and `Body` consumers (`text`, `json`, `arrayBuffer`, `bytes`, `blob`, `formData`). |
| | [`Response`](https://developer.mozilla.org/en-US/docs/Web/API/Response) | ✅ Supported | Full WHATWG `Response` with lazy body streams, `headers`, `ok`, `status`, `statusText`, `url`, `redirected`, `type`, `clone()`, `Response.json()`, `Response.redirect()`, `Response.error()`, and streaming `ReadableStream` bodies. |
| | [`Blob`](https://developer.mozilla.org/en-US/docs/Web/API/Blob) / [`File`](https://developer.mozilla.org/en-US/docs/Web/API/File) | ✅ Supported | `Blob`/`File` with `slice()`, `stream()` (byte stream + BYOB), `textStream()`, `text()`, `arrayBuffer()`, `bytes()`, `lastModified`, and `structuredClone()` support. |
| | [`FormData`](https://developer.mozilla.org/en-US/docs/Web/API/FormData) | ✅ Supported | Full `FormData` supporting string and `Blob`/`File` entries, `multipart/form-data` (pure-Blood codec) and `application/x-www-form-urlencoded` serialization/parsing, and `Request`/`Response` `.formData()`. |
| | [`fetch()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/fetch) | 🟡 Partial | Host-proxied outbound HTTP/1.1 & HTTPS with SSRF pinning, TLS 1.2+, streaming bodies, redirects, `data:` URLs, `AbortSignal`, and `ctx.waitUntil()` ([details](#fetch)). |
| **Streams & Compression** | [`ReadableStream`](https://developer.mozilla.org/en-US/docs/Web/API/ReadableStream) / [`WritableStream`](https://developer.mozilla.org/en-US/docs/Web/API/WritableStream) / [`TransformStream`](https://developer.mozilla.org/en-US/docs/Web/API/TransformStream) | ✅ Supported | Default and BYOB readers, controllers, `tee()`, `pipeTo()` (with `AbortSignal`), `pipeThrough()`, `values()`/`[Symbol.asyncIterator]`, `ReadableStream.from()`, `autoAllocateChunkSize`, queuing strategies, stream transferability (`structuredClone()` and `MessagePort.postMessage()`), and streaming `new Response(readableStream)`. |
| | [`CompressionStream`](https://developer.mozilla.org/en-US/docs/Web/API/CompressionStream) / [`DecompressionStream`](https://developer.mozilla.org/en-US/docs/Web/API/DecompressionStream) | 🟡 Partial | Streaming `gzip` (RFC 1952), `deflate` (RFC 1950 zlib), and `deflate-raw` (RFC 1951) in pure Blood; `brotli` (RFC 7932) not yet implemented ([details](#compressionstream--decompressionstream)). |
| **Events & Abort** | [`Event`](https://developer.mozilla.org/en-US/docs/Web/API/Event) / [`CustomEvent`](https://developer.mozilla.org/en-US/docs/Web/API/CustomEvent) / [`ErrorEvent`](https://developer.mozilla.org/en-US/docs/Web/API/ErrorEvent) / [`MessageEvent`](https://developer.mozilla.org/en-US/docs/Web/API/MessageEvent) / [`CloseEvent`](https://developer.mozilla.org/en-US/docs/Web/API/CloseEvent) / [`PromiseRejectionEvent`](https://developer.mozilla.org/en-US/docs/Web/API/PromiseRejectionEvent) / [`EventTarget`](https://developer.mozilla.org/en-US/docs/Web/API/EventTarget) | ✅ Supported | Supports `once`, `passive`, `signal`, `{ handleEvent }`, unforgeable `isTrusted`, `reportError()`, global `onerror` / `onunhandledrejection` / `onrejectionhandled` (`EventHandler` IDL attributes), and `globalThis instanceof EventTarget`. |
| | [`AbortController`](https://developer.mozilla.org/en-US/docs/Web/API/AbortController) / [`AbortSignal`](https://developer.mozilla.org/en-US/docs/Web/API/AbortSignal) | ✅ Supported | Supports `abort()`, `reason`, `onabort`, `throwIfAborted()`, `AbortSignal.abort()`, `AbortSignal.timeout()`, and `AbortSignal.any()`. |
| **Messaging & Cloning** | [`MessageChannel`](https://developer.mozilla.org/en-US/docs/Web/API/MessageChannel) / [`MessagePort`](https://developer.mozilla.org/en-US/docs/Web/API/MessagePort) | ✅ Supported | Entangled `MessagePort` pairs with `postMessage()` (`transfer` list and `StructuredSerializeOptions`), `start()`, `close()`, `onmessage` / `onmessageerror`, task-queued delivery, and `MessagePort` transferability. |
| | [`structuredClone()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/structuredClone) | ✅ Supported | Primitives, circular/sparse objects and arrays, `Date`, `RegExp`, `Map`, `Set`, `Error` subclasses/`AggregateError`, `DOMException`/`QuotaExceededError`, `CryptoKey`, `Blob`, `File`, `ArrayBuffer` (incl. resizable), `TypedArray`, `DataView`, and generic transferables (`ArrayBuffer`, `MessagePort`, `ReadableStream`, `WritableStream`, `TransformStream`). |
| **Utilities & Timing** | [`console`](https://developer.mozilla.org/en-US/docs/Web/API/console) | ✅ Supported | `log`, `info`, `warn`, `error`, `debug`, `dir`, `dirxml`, `table`, `assert`, `count`/`countReset`, `time`/`timeLog`/`timeEnd`, `group`/`groupCollapsed`/`groupEnd`, `trace`, `clear`, and `%s`/`%d`/`%i`/`%f`/`%o`/`%O`/`%c` formatting, streamed over IPC to host stderr. |
| | [`performance`](https://developer.mozilla.org/en-US/docs/Web/API/Performance) / [`Performance`](https://developer.mozilla.org/en-US/docs/Web/API/Performance) | ✅ Supported | Extends `EventTarget`; `performance.now()` (100 µs coarsened monotonic clock), `performance.timeOrigin`, `performance.toJSON()`, User Timing L3 (`mark()`, `clearMarks()`, `measure()`, `clearMeasures()`), and Performance Timeline L2 (`getEntries()`, `getEntriesByType()`, `getEntriesByName()`). |
| | [`PerformanceEntry`](https://developer.mozilla.org/en-US/docs/Web/API/PerformanceEntry) / [`PerformanceMark`](https://developer.mozilla.org/en-US/docs/Web/API/PerformanceMark) / [`PerformanceMeasure`](https://developer.mozilla.org/en-US/docs/Web/API/PerformanceMeasure) / [`PerformanceObserver`](https://developer.mozilla.org/en-US/docs/Web/API/PerformanceObserver) / [`PerformanceObserverEntryList`](https://developer.mozilla.org/en-US/docs/Web/API/PerformanceObserverEntryList) | ✅ Supported | User Timing L3 marks and measures (with structured-cloned `detail`), `PerformanceObserver` (`observe()` with `entryTypes` or `type` + `buffered`, `disconnect()`, `takeRecords()`, `supportedEntryTypes`), and chronological `PerformanceObserverEntryList` filtering. |
| | [`WebSocket`](https://developer.mozilla.org/en-US/docs/Web/API/WebSocket) | ❌ Not supported | Planned. |
| **JavaScript Built-Ins** | [`JSON`](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/JSON) & ECMAScript standard library | ✅ Supported | Provided by QuickJS-NG in hybrid and JavaScript workers (`Promise`, `Uint8Array`, `ArrayBuffer`, `DataView`, `Map`, `Set`, `RegExp`, etc.). |
| | [`Intl`](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/Intl) | ❌ Not supported | Planned (ECMA-402 internationalization). |
| | [`Temporal`](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/Temporal) | ❌ Not supported | Planned. |

## Partial Support Details

### `navigator`

Reference: [`WorkerGlobalScope.navigator` (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/WorkerGlobalScope/navigator), [`Navigator` (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/Navigator)

- **Supported:**
  - Minimal WinterTC ECMA-429 `navigator` singleton exposing `navigator.userAgent` (`"Jam"`).
- **Not supported:**
  - Browser-specific `Navigator` properties and APIs (such as `hardwareConcurrency`, `language`/`languages`, `permissions`, `locks`, `storage`, `clipboard`, and `serviceWorker`).

### `fetch()`

Reference: [`fetch()` (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/Window/fetch)

- **Supported:**
  - Outbound HTTP/1.1 and HTTPS proxied through the host with TLS 1.2+, mandatory certificate/hostname verification, custom per-tenant `ca_certs`, DNS/IP SSRF pinning (public hosts allowed by default; opt out via `"outbound": false` or `"outbound": { "allow": [] }`), `outbound` allow/deny policies, and HTTPS-only host-injected headers (`outbound.inject_headers`).
  - Backpressure-driven streaming `Response.body` and `Request.body` (`duplex: "half"`), `data:` URLs, `redirect` modes (`"follow"`, `"manual"` returning `opaqueredirect`, `"error"`), `Response.url` / `Response.redirected` / `Response.type`, immediate and live `AbortSignal`, client-disconnect abort propagation, and `ctx.waitUntil(promise)` post-response drain.
- **Not supported:**
  - Outbound HTTP/2 or HTTP/3, cross-tenant connection pooling, browser CORS/CSP/SRI/referrer/cookie jar semantics, `blob:` URLs, and non-UTF-8/VT/FF control bytes in outbound HTTP headers (intentionally rejected for security).

### SubtleCrypto & CryptoKey

Reference: [`SubtleCrypto` (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto), [`CryptoKey` (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/CryptoKey)

- **Supported:**
  - All 12 `SubtleCrypto` methods: `digest()`, `sign()`, `verify()`, `encrypt()`, `decrypt()`, `generateKey()`, `importKey()`, `exportKey()`, `deriveBits()`, `deriveKey()`, `wrapKey()`, and `unwrapKey()`.
  - Algorithms: SHA-1, SHA-256, SHA-384, SHA-512; HMAC; AES-GCM, AES-CBC, AES-CTR, AES-KW; RSA-PSS, RSASSA-PKCS1-v1_5, RSA-OAEP; ECDSA and ECDH (P-256, P-384, P-521); Ed25519 and X25519; HKDF; and PBKDF2.
  - Key formats: `raw`, `pkcs8`, `spki`, and `jwk`.
- **Not supported:**
  - Ed448 and X448 curves, and WebCrypto Level 2 algorithms (`Argon2`, `ChaCha20-Poly1305`, `AES-OCB`, `SHA-3`, `cSHAKE`, `KMAC`, `ML-KEM`, `ML-DSA`).

### URL

Reference: [`URL` (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/URL)

- **Supported:**
  - WHATWG URL parsing and serialization, relative URL resolution, all getters/setters, `URL.canParse()`, `URL.parse()`, `toJSON()`, and `urlencoded-parser`.
- **Not supported:**
  - Full UTS #46 IDNA internationalized domain name mapping table, and `URL.createObjectURL()` / `URL.revokeObjectURL()`.

### TextDecoder & TextDecoderStream

Reference: [`TextDecoder` (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/TextDecoder), [`TextDecoderStream` (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/TextDecoderStream)

- **Supported:**
  - `utf-8`, `utf-16le`, `utf-16be`, `windows-1252`, `iso-8859-2`, and `replacement` labels with `fatal`, `ignoreBOM`, and streaming `decode(input, { stream: true })`.
- **Not supported:**
  - Other legacy single-byte encodings (`IBM866`, `windows-1250`–`1258` other than `1252`) and legacy multi-byte encodings (`GBK`, `gb18030`, `Big5`, `Shift_JIS`, `EUC-JP`, `EUC-KR`, `ISO-2022-JP`).

### CompressionStream & DecompressionStream

Reference: [`CompressionStream` (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/CompressionStream), [`DecompressionStream` (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/DecompressionStream)

- **Supported:**
  - Pure-Blood stateless streaming RFC 1951 deflate/inflate (stored, fixed Huffman, and dynamic Huffman decoding with LZ77 hash-table compression), RFC 1950 zlib (`deflate` + Adler-32), and RFC 1952 `gzip` (`FEXTRA`/`FNAME`/`FCOMMENT`/`FHCRC` + CRC32 + ISIZE), including split-chunk decoding and strict trailing-byte error reporting.
- **Not supported:**
  - `brotli` (RFC 7932, requires the ~120 KB static dictionary table); throws `TypeError`.

---

[← 6. CLI Reference](./06-cli-reference.md) · [Table of Contents](./README.md) · [Appendix B: Node.js API Compatibility →](./appendix-b-node-apis.md)
