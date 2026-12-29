# Appendix A: Web API Compatibility

`jam` implements core Web Platform APIs in pure Blood (`packages/web`) and exposes them on `globalThis` for hybrid and JavaScript workers via thin QuickJS-NG bindings. In pure-AOT workers (`mode=aot`), `crypto.randomUUID()` is also available as a native intrinsic. Standard ECMAScript built-ins are provided by QuickJS-NG.

Every API below links to its MDN Web Docs reference. For Node.js globals and `node:*` modules, see [Appendix B: Node.js API Compatibility](./appendix-b-node-apis.md).

## Status Legend

- **✅ Supported** — Full or spec-compliant support.
- **🟡 Partial** — Partially supported; see [Partial Support Details](#partial-support-details) for what is and is not supported.
- **❌ Not supported** — Not currently implemented.

## Compatibility Matrix

| Category | API | Support | Notes |
| --- | --- | --- | --- |
| **Web Crypto** | [`crypto`](https://developer.mozilla.org/en-US/docs/Web/API/Crypto) / [`Crypto`](https://developer.mozilla.org/en-US/docs/Web/API/Crypto) | ✅ Supported | `getRandomValues()` and `randomUUID()` (including pure-AOT `mode=aot`). |
| | [`SubtleCrypto`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto) / [`CryptoKey`](https://developer.mozilla.org/en-US/docs/Web/API/CryptoKey) | 🟡 Partial | All 12 operations for RSA, EC (P-256/P-384/P-521), OKP (Ed25519/X25519), AES, HMAC, SHA, HKDF, and PBKDF2 ([details](#subtlecrypto--cryptokey)). |
| **URL** | [`URL`](https://developer.mozilla.org/en-US/docs/Web/API/URL) | 🟡 Partial | WHATWG parser, setters, `URL.canParse()`, `URL.parse()`, `toJSON()`; full UTS #46 IDNA table not yet supported ([details](#url)). |
| | [`URLSearchParams`](https://developer.mozilla.org/en-US/docs/Web/API/URLSearchParams) | ✅ Supported | Parsing, mutation, lookup, `size`, iteration, `sort()`, and serialization. |
| **Encoding** | [`TextEncoder`](https://developer.mozilla.org/en-US/docs/Web/API/TextEncoder) | ✅ Supported | UTF-8 `encode()` and `encodeInto()`. |
| | [`TextDecoder`](https://developer.mozilla.org/en-US/docs/Web/API/TextDecoder) | 🟡 Partial | UTF-8, UTF-16LE/BE, Windows-1252, and replacement labels with `fatal`, `ignoreBOM`, and streaming `decode()` ([details](#textdecoder)). |
| | [`TextEncoderStream`](https://developer.mozilla.org/en-US/docs/Web/API/TextEncoderStream) / [`TextDecoderStream`](https://developer.mozilla.org/en-US/docs/Web/API/TextDecoderStream) | ❌ Not supported | Requires WHATWG Streams (planned). |
| **Base64** | [`atob()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/atob) / [`btoa()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/btoa) | ✅ Supported | Base64 decoding and encoding. |
| **Errors** | [`DOMException`](https://developer.mozilla.org/en-US/docs/Web/API/DOMException) / [`QuotaExceededError`](https://developer.mozilla.org/en-US/docs/Web/API/QuotaExceededError) | ✅ Supported | Standard error names, legacy numeric codes, and quota error subclass. |
| **Timers & Scheduling** | [`setTimeout()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/setTimeout) / [`clearTimeout()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/clearTimeout) | 🟡 Partial | Request-scoped timers bounded by worker CPU and wall-clock limits ([details](#settimeout--cleartimeout)). |
| | [`setInterval()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/setInterval) / [`clearInterval()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/clearInterval) | ❌ Not supported | Planned. |
| | [`queueMicrotask()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/queueMicrotask) | ❌ Not supported | Planned. |
| **Fetch & HTTP** | [`Response`](https://developer.mozilla.org/en-US/docs/Web/API/Response) | 🟡 Partial | Minimal string-body, status, and `content-type` implementation ([details](#response)). |
| | [`FormData`](https://developer.mozilla.org/en-US/docs/Web/API/FormData) | 🟡 Partial | Minimal string-entry key/value store and iteration ([details](#formdata)). |
| | [`fetch()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/fetch) | ❌ Not supported | Outbound `fetch()` planned. |
| | [`Request`](https://developer.mozilla.org/en-US/docs/Web/API/Request) | ❌ Not supported | Handler `req` is currently a plain object (`method`, `url`, `body`); full `Request` class planned. |
| | [`Headers`](https://developer.mozilla.org/en-US/docs/Web/API/Headers) | ❌ Not supported | Planned. |
| | [`Blob`](https://developer.mozilla.org/en-US/docs/Web/API/Blob) / [`File`](https://developer.mozilla.org/en-US/docs/Web/API/File) | ❌ Not supported | Planned. |
| **Streams & Compression** | [`ReadableStream`](https://developer.mozilla.org/en-US/docs/Web/API/ReadableStream) / [`WritableStream`](https://developer.mozilla.org/en-US/docs/Web/API/WritableStream) / [`TransformStream`](https://developer.mozilla.org/en-US/docs/Web/API/TransformStream) | ❌ Not supported | Planned. |
| | [`CompressionStream`](https://developer.mozilla.org/en-US/docs/Web/API/CompressionStream) / [`DecompressionStream`](https://developer.mozilla.org/en-US/docs/Web/API/DecompressionStream) | ❌ Not supported | Not currently implemented. |
| **Events & Abort** | [`Event`](https://developer.mozilla.org/en-US/docs/Web/API/Event) / [`EventTarget`](https://developer.mozilla.org/en-US/docs/Web/API/EventTarget) | ❌ Not supported | Planned. |
| | [`AbortController`](https://developer.mozilla.org/en-US/docs/Web/API/AbortController) / [`AbortSignal`](https://developer.mozilla.org/en-US/docs/Web/API/AbortSignal) | ❌ Not supported | Planned. |
| **Utilities & Networking** | [`console`](https://developer.mozilla.org/en-US/docs/Web/API/console) | ❌ Not supported | Rate-limited IPC `console` planned. |
| | [`structuredClone()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/structuredClone) | ✅ Supported | Supports primitives, plain objects/arrays (including circular references and sparse arrays), `Date`, `RegExp`, `Map`, `Set`, `Error`/`AggregateError`, `DOMException`/`QuotaExceededError`, `CryptoKey` (including non-extractable), `ArrayBuffer` (including resizable and `transfer` lists), `TypedArray`, and `DataView`. |
| | [`performance`](https://developer.mozilla.org/en-US/docs/Web/API/Performance) | ❌ Not supported | `performance.now()` planned. |
| | [`WebSocket`](https://developer.mozilla.org/en-US/docs/Web/API/WebSocket) | ❌ Not supported | Planned. |
| **JavaScript Built-Ins** | [`JSON`](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/JSON) & ECMAScript standard library | ✅ Supported | Provided by QuickJS-NG in hybrid and JavaScript workers (`Promise`, `Uint8Array`, `ArrayBuffer`, `DataView`, `Map`, `Set`, `RegExp`, etc.). |

## Partial Support Details

### SubtleCrypto & CryptoKey

Reference: [`SubtleCrypto` (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto), [`CryptoKey` (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/CryptoKey)

- **Supported:**
  - All 12 `SubtleCrypto` methods: [`digest()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/digest), [`sign()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/sign), [`verify()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/verify), [`encrypt()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/encrypt), [`decrypt()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/decrypt), [`generateKey()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/generateKey), [`importKey()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/importKey), [`exportKey()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/exportKey), [`deriveBits()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/deriveBits), [`deriveKey()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/deriveKey), [`wrapKey()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/wrapKey), and [`unwrapKey()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/unwrapKey).
  - Algorithms: SHA-1, SHA-256, SHA-384, SHA-512; HMAC; AES-GCM, AES-CBC, AES-CTR, AES-KW; RSA-PSS, RSASSA-PKCS1-v1_5, RSA-OAEP; ECDSA and ECDH (P-256, P-384, P-521); Ed25519 and X25519; HKDF; and PBKDF2.
  - Key formats: `raw`, `pkcs8`, `spki`, and `jwk`.
- **Not supported:**
  - Ed448 and X448 curves.
  - WebCrypto Level 2 modern algorithms (`Argon2`, `ChaCha20-Poly1305`, `AES-OCB`, `SHA-3`, `cSHAKE`, `KMAC`, `ML-KEM`, `ML-DSA`).

### URL

Reference: [`URL` (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/URL)

- **Supported:**
  - WHATWG URL parsing and serialization, relative URL resolution, all getters/setters (`href`, `origin`, `protocol`, `username`, `password`, `host`, `hostname`, `port`, `pathname`, `search`, `searchParams`, `hash`), [`URL.canParse()`](https://developer.mozilla.org/en-US/docs/Web/API/URL/canParse_static), [`URL.parse()`](https://developer.mozilla.org/en-US/docs/Web/API/URL/parse_static), and [`toJSON()`](https://developer.mozilla.org/en-US/docs/Web/API/URL/toJSON).
- **Not supported:**
  - Full UTS #46 IDNA internationalized domain name mapping table.
  - `URL.createObjectURL()` and `URL.revokeObjectURL()`.

### TextDecoder

Reference: [`TextDecoder` (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/TextDecoder)

- **Supported:**
  - `utf-8`, `utf-16le`, `utf-16be`, `windows-1252`, and `replacement` labels.
  - `fatal` and `ignoreBOM` options.
  - Streaming [`decode(input, { stream: true })`](https://developer.mozilla.org/en-US/docs/Web/API/TextDecoder/decode).
- **Not supported:**
  - Legacy single-byte encodings (`ISO-8859-*`, `IBM866`, `windows-1250`–`windows-1258` other than `windows-1252`).
  - Legacy multi-byte encodings (`GBK`, `gb18030`, `Big5`, `Shift_JIS`, `EUC-JP`, `EUC-KR`, `ISO-2022-JP`).

### setTimeout() / clearTimeout()

Reference: [`setTimeout()` (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/Window/setTimeout), [`clearTimeout()` (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/Window/clearTimeout)

- **Supported:**
  - Scheduling a callback function with a millisecond delay and cancelling it with `clearTimeout()`, scoped to the active request and bounded by worker CPU and wall-clock limits.
- **Not supported:**
  - Evaluating string code arguments.
  - Forwarding extra callback arguments (`setTimeout(fn, delay, ...args)`).
  - HTML nested-timer 4 ms clamping semantics.

### Response

Reference: [`Response` (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/Response)

- **Supported:**
  - `new Response(body, init)` with string `body`, integer `status` (`200`–`599`), and plain-object `headers` with `content-type`.
  - Instance properties: `body`, `status`, and `contentType`.
- **Not supported:**
  - Arbitrary response headers (`Headers`).
  - Metadata properties: `ok`, `statusText`, `url`, `redirected`, and `type`.
  - Static helpers: `Response.json()`, `Response.redirect()`, and `Response.error()`.
  - `clone()` and body readers (`text()`, `json()`, `arrayBuffer()`, `bytes()`, `blob()`, `formData()`, streaming `ReadableStream` bodies).

### FormData

Reference: [`FormData` (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/FormData)

- **Supported:**
  - `new FormData()` with string entries via `append()`, `delete()`, `get()`, `getAll()`, `has()`, `set()`, `entries()`, `keys()`, `values()`, `forEach()`, and `[Symbol.iterator]`.
- **Not supported:**
  - `Blob`/`File` entries (including filename parameter).
  - `multipart/form-data` parsing and serialization.
  - `Request.formData()` / `Response.formData()` integration.

---

[← 6. CLI Reference](./06-cli-reference.md) · [Table of Contents](./README.md) · [Appendix B: Node.js API Compatibility →](./appendix-b-node-apis.md)
