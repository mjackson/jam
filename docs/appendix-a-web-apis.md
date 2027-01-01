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
| | [`SubtleCrypto`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto) / [`CryptoKey`](https://developer.mozilla.org/en-US/docs/Web/API/CryptoKey) | 🟡 Partial | All 12 operations plus `getPublicKey()` and `SubtleCrypto.supports()`, covering RSA, EC (P-256/P-384/P-521), OKP (Ed25519/X25519/Ed448/X448), AES, ChaCha20-Poly1305, HMAC, SHA/SHA-3, cSHAKE, KMAC, HKDF, PBKDF2, and Argon2 ([details](#subtlecrypto--cryptokey)). |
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
| **Cache Storage** | [`Cache`](https://developer.mozilla.org/en-US/docs/Web/API/Cache) / [`CacheStorage`](https://developer.mozilla.org/en-US/docs/Web/API/CacheStorage) / [`caches`](https://developer.mozilla.org/en-US/docs/Web/API/WorkerGlobalScope/caches) | ✅ Supported | Tenant-scoped, host-backed cache storage supporting `open()`, `has()`, `delete()`, `keys()`, `match()`, `matchAll()`, `add()`, `addAll()`, and `put()`, with `Vary` matching and byte/entry quotas configurable via `cache` in `jam.json`. |
| **Streams & Compression** | [`ReadableStream`](https://developer.mozilla.org/en-US/docs/Web/API/ReadableStream) / [`WritableStream`](https://developer.mozilla.org/en-US/docs/Web/API/WritableStream) / [`TransformStream`](https://developer.mozilla.org/en-US/docs/Web/API/TransformStream) | ✅ Supported | Default and BYOB readers, controllers, `tee()`, `pipeTo()` (with `AbortSignal`), `pipeThrough()`, `values()`/`[Symbol.asyncIterator]`, `ReadableStream.from()`, `autoAllocateChunkSize`, queuing strategies, stream transferability (`structuredClone()` and `MessagePort.postMessage()`), and streaming `new Response(readableStream)`. |
| | [`CompressionStream`](https://developer.mozilla.org/en-US/docs/Web/API/CompressionStream) / [`DecompressionStream`](https://developer.mozilla.org/en-US/docs/Web/API/DecompressionStream) | ✅ Supported | Streaming `gzip` (RFC 1952), `deflate` (RFC 1950 zlib), `deflate-raw` (RFC 1951), and `brotli` (RFC 7932) in pure Blood. Non-final `DecompressionStream("brotli")` chunks use a stateless replay path capped at 1 MiB of accumulated input. |
| **Events & Abort** | [`Event`](https://developer.mozilla.org/en-US/docs/Web/API/Event) / [`CustomEvent`](https://developer.mozilla.org/en-US/docs/Web/API/CustomEvent) / [`ErrorEvent`](https://developer.mozilla.org/en-US/docs/Web/API/ErrorEvent) / [`MessageEvent`](https://developer.mozilla.org/en-US/docs/Web/API/MessageEvent) / [`CloseEvent`](https://developer.mozilla.org/en-US/docs/Web/API/CloseEvent) / [`PromiseRejectionEvent`](https://developer.mozilla.org/en-US/docs/Web/API/PromiseRejectionEvent) / [`EventTarget`](https://developer.mozilla.org/en-US/docs/Web/API/EventTarget) | ✅ Supported | Supports `once`, `passive`, `signal`, `{ handleEvent }`, unforgeable `isTrusted`, `reportError()`, global `onerror` / `onunhandledrejection` / `onrejectionhandled` (`EventHandler` IDL attributes), and `globalThis instanceof EventTarget`. |
| | [`AbortController`](https://developer.mozilla.org/en-US/docs/Web/API/AbortController) / [`AbortSignal`](https://developer.mozilla.org/en-US/docs/Web/API/AbortSignal) | ✅ Supported | Supports `abort()`, `reason`, `onabort`, `throwIfAborted()`, `AbortSignal.abort()`, `AbortSignal.timeout()`, and `AbortSignal.any()`. |
| **Messaging & Cloning** | [`MessageChannel`](https://developer.mozilla.org/en-US/docs/Web/API/MessageChannel) / [`MessagePort`](https://developer.mozilla.org/en-US/docs/Web/API/MessagePort) | ✅ Supported | Entangled `MessagePort` pairs with `postMessage()` (`transfer` list and `StructuredSerializeOptions`), `start()`, `close()`, `onmessage` / `onmessageerror`, task-queued delivery, and `MessagePort` transferability. |
| | [`structuredClone()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/structuredClone) | ✅ Supported | Primitives, circular/sparse objects and arrays, `Date`, `RegExp`, `Map`, `Set`, `Error` subclasses/`AggregateError`, `DOMException`/`QuotaExceededError`, `CryptoKey`, `Blob`, `File`, `ArrayBuffer` (incl. resizable), `TypedArray`, `DataView`, and generic transferables (`ArrayBuffer`, `MessagePort`, `ReadableStream`, `WritableStream`, `TransformStream`). |
| **Utilities & Timing** | [`console`](https://developer.mozilla.org/en-US/docs/Web/API/console) | ✅ Supported | `log`, `info`, `warn`, `error`, `debug`, `dir`, `dirxml`, `table`, `assert`, `count`/`countReset`, `time`/`timeLog`/`timeEnd`, `group`/`groupCollapsed`/`groupEnd`, `trace`, `clear`, and `%s`/`%d`/`%i`/`%f`/`%o`/`%O`/`%c` formatting, streamed over IPC to host stderr. |
| | [`performance`](https://developer.mozilla.org/en-US/docs/Web/API/Performance) / [`Performance`](https://developer.mozilla.org/en-US/docs/Web/API/Performance) | ✅ Supported | Extends `EventTarget`; `performance.now()` (100 µs coarsened monotonic clock), `performance.timeOrigin`, `performance.toJSON()`, User Timing L3 (`mark()`, `clearMarks()`, `measure()`, `clearMeasures()`), and Performance Timeline L2 (`getEntries()`, `getEntriesByType()`, `getEntriesByName()`). |
| | [`PerformanceEntry`](https://developer.mozilla.org/en-US/docs/Web/API/PerformanceEntry) / [`PerformanceMark`](https://developer.mozilla.org/en-US/docs/Web/API/PerformanceMark) / [`PerformanceMeasure`](https://developer.mozilla.org/en-US/docs/Web/API/PerformanceMeasure) / [`PerformanceObserver`](https://developer.mozilla.org/en-US/docs/Web/API/PerformanceObserver) / [`PerformanceObserverEntryList`](https://developer.mozilla.org/en-US/docs/Web/API/PerformanceObserverEntryList) | ✅ Supported | User Timing L3 marks and measures (with structured-cloned `detail`), `PerformanceObserver` (`observe()` with `entryTypes` or `type` + `buffered`, `disconnect()`, `takeRecords()`, `supportedEntryTypes`), and chronological `PerformanceObserverEntryList` filtering. |
| | [`WebSocket`](https://developer.mozilla.org/en-US/docs/Web/API/WebSocket) | 🟡 Partial | Outbound client `WebSocket` (`ws:` / `wss:`) proxied through the host with SSRF pinning, subprotocols, text/binary frames, and `outbound.max_websockets` limits; no inbound server WebSocket upgrade or hibernation yet ([details](#websocket)). |
| | [`EventSource`](https://developer.mozilla.org/en-US/docs/Web/API/EventSource) | ✅ Supported | Outbound Server-Sent Events client over the host proxy with `Last-Event-ID` reconnection, retry timing, named events, and outbound egress/SSRF policy enforcement. |
| **JavaScript Built-Ins** | [`JSON`](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/JSON) & ECMAScript standard library | ✅ Supported | Provided by QuickJS-NG in hybrid and JavaScript workers (`Promise`, `Uint8Array`, `ArrayBuffer`, `DataView`, `Map`, `Set`, `RegExp`, etc.). |
| | [`Intl`](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/Intl) | 🟡 Partial | `Locale` (with Locale Info), `PluralRules`, `Collator`, `Segmenter`, `RelativeTimeFormat`, `ListFormat`, `DisplayNames`, `NumberFormat`, `DateTimeFormat`, `DurationFormat`, `getCanonicalLocales()`, `supportedValuesOf()`, and `.toLocale*`/`.localeCompare()` bridges across 40 built-in CLDR 46.0.0 locales ([details](#intl)). |
| | [`Temporal`](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/Temporal) | 🟡 Partial | `Now`, `Instant`, `Duration`, `PlainDate`, `PlainTime`, `PlainDateTime`, `PlainYearMonth`, `PlainMonthDay`, `ZonedDateTime`, `Date.prototype.toTemporalInstant()`, 598 IANA `tzdata2026f` zones (343 canonical + POSIX tail rules), and 13 algorithmic calendars ([details](#temporal)). |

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
  - All 12 `SubtleCrypto` methods (`digest()`, `sign()`, `verify()`, `encrypt()`, `decrypt()`, `generateKey()`, `importKey()`, `exportKey()`, `deriveBits()`, `deriveKey()`, `wrapKey()`, `unwrapKey()`), plus `getPublicKey()` and `SubtleCrypto.supports()`.
  - Algorithms: SHA-1, SHA-256, SHA-384, SHA-512, SHA3-256, SHA3-384, SHA3-512; cSHAKE128, cSHAKE256; HMAC; KMAC128, KMAC256; AES-GCM, AES-CBC, AES-CTR, AES-KW; ChaCha20-Poly1305; RSA-PSS, RSASSA-PKCS1-v1_5, RSA-OAEP; ECDSA and ECDH (P-256, P-384, P-521); Ed25519, X25519, Ed448, and X448; HKDF, PBKDF2, Argon2d, Argon2i, and Argon2id.
  - Key formats: `raw`, `raw-public`, `raw-secret`, `raw-seed`, `pkcs8`, `spki`, and `jwk`.
- **Not supported:**
  - `Ed448` context strings on OpenSSL `< 3.2.0` (returns `NotSupportedError` rather than ignoring the context string), and remaining algorithms (`AES-OCB`, `ML-KEM`, `ML-DSA`).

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

### WebSocket

Reference: [`WebSocket` (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/WebSocket)

- **Supported:**
  - Outbound client `ws:` and `wss:` connections proxied through the host with TLS 1.2+ certificate/hostname verification, SSRF/DNS pinning, `outbound` allow/deny rules, `outbound.inject_headers`, and per-tenant `outbound.max_websockets` concurrency limits.
  - RFC 6455 framing for text and binary messages (`binaryType` `"blob"` or `"arraybuffer"`), subprotocol negotiation, `bufferedAmount`, `close(code, reason)`, and `open`/`message`/`error`/`close` event handlers.
- **Not supported:**
  - Inbound server-side WebSocket upgrades (`WebSocketPair`) and WebSocket hibernation.

### `Intl`

Reference: [`Intl` (MDN)](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/Intl)

- **Supported:**
  - `Intl.getCanonicalLocales()` and `Intl.supportedValuesOf()` (`"calendar"`, `"collation"`, `"currency"`, `"numberingSystem"`, `"timeZone"`, `"unit"`).
  - `Intl.Locale` (including Locale Info methods `getCalendars()`, `getCollations()`, `getHourCycles()`, `getNumberingSystems()`, `getTextInfo()`, `getTimeZones()`, and `getWeekInfo()`), `Intl.PluralRules`, `Intl.Collator`, `Intl.Segmenter`, `Intl.RelativeTimeFormat`, `Intl.ListFormat`, `Intl.DisplayNames`, `Intl.NumberFormat`, `Intl.DateTimeFormat`, and `Intl.DurationFormat`.
  - Built-in prototype bridges: `Number.prototype.toLocaleString()`, `BigInt.prototype.toLocaleString()`, `Date.prototype.toLocaleString()` / `toLocaleDateString()` / `toLocaleTimeString()`, `String.prototype.localeCompare()` / `toLocaleLowerCase()` / `toLocaleUpperCase()`, and `Temporal.*.prototype.toLocaleString()`.
  - 40 built-in Unicode CLDR `46.0.0` / UCD & UCA `16.0.0` locales compiled directly into immutable tables with BCP 47 parent/likely-subtags fallback and zero runtime filesystem access.
- **Not supported:**
  - Optional external CLDR locale packs beyond the 40 built-in locales (deferred), and lunisolar calendar formatting tables (`chinese`, `dangi`).

### `Temporal`

Reference: [`Temporal` (MDN)](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/Temporal)

- **Supported:**
  - `Temporal.Now` (`timeZoneId()`, `instant()`, `zonedDateTimeISO()`, `plainDateTimeISO()`, `plainDateISO()`, `plainTimeISO()`), `Temporal.Instant`, `Temporal.Duration`, `Temporal.PlainDate`, `Temporal.PlainTime`, `Temporal.PlainDateTime`, `Temporal.PlainYearMonth`, `Temporal.PlainMonthDay`, `Temporal.ZonedDateTime`, and `Date.prototype.toTemporalInstant()`.
  - 598 embedded IANA `tzdata2026f` time zones (343 canonical) with historical transitions and POSIX tail rules, requiring zero runtime filesystem access.
  - 13 algorithmic calendars: `iso8601`, `gregory`, `japanese`, `buddhist`, `roc`, `coptic`, `ethiopic`, `ethioaa`, `islamic-civil`, `islamic-tbla`, `hebrew`, `persian`, and `indian`.
  - Deterministic zero-FS worker default time zone `"UTC"` and coarsened `Temporal.Now` wall clock (preventing ambient host clock/timezone fingerprinting).
- **Not supported:**
  - Table-driven lunisolar calendars (`chinese`, `dangi`) and observational Islamic calendars (deferred).

---

[← 6. CLI Reference](./06-cli-reference.md) · [Table of Contents](./README.md) · [Appendix B: Node.js API Compatibility →](./appendix-b-node-apis.md)
