# Appendix A: Supported APIs

`jam` implements core Web Platform APIs (and Node.js `Buffer` codecs) in pure Blood (`packages/web`) and exposes them on `globalThis` for hybrid and JavaScript workers via thin QuickJS-NG bindings. In pure-AOT workers (`mode=aot`), `crypto.randomUUID()` is also available as a native intrinsic.

Every API below links to its MDN Web Docs or Node.js reference so you can look up full signatures, options, and usage guides.

## Web Platform APIs

### Web Crypto API

Reference: [Web Crypto API (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/Web_Crypto_API)

| API | Status | Supported surface |
| --- | --- | --- |
| [`crypto`](https://developer.mozilla.org/en-US/docs/Web/API/Crypto) / [`Crypto`](https://developer.mozilla.org/en-US/docs/Web/API/Crypto) | Available | [`getRandomValues()`](https://developer.mozilla.org/en-US/docs/Web/API/Crypto/getRandomValues), [`randomUUID()`](https://developer.mozilla.org/en-US/docs/Web/API/Crypto/randomUUID) (including pure-AOT `mode=aot`). |
| [`SubtleCrypto`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto) | Available | [`digest()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/digest), [`sign()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/sign), [`verify()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/verify), [`encrypt()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/encrypt), [`decrypt()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/decrypt), [`generateKey()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/generateKey), [`importKey()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/importKey), [`exportKey()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/exportKey), [`deriveBits()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/deriveBits), [`deriveKey()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/deriveKey), [`wrapKey()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/wrapKey), [`unwrapKey()`](https://developer.mozilla.org/en-US/docs/Web/API/SubtleCrypto/unwrapKey). |
| [`CryptoKey`](https://developer.mozilla.org/en-US/docs/Web/API/CryptoKey) | Available | Key handle returned by `SubtleCrypto` key generation, import, and derivation operations. |

Supported algorithms: SHA-1, SHA-256, SHA-384, SHA-512; HMAC; AES-GCM, AES-CBC, AES-CTR, AES-KW; RSA-PSS, RSASSA-PKCS1-v1_5, RSA-OAEP; ECDSA and ECDH (P-256, P-384, P-521); HKDF; and PBKDF2.

### URL API

Reference: [URL API (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/URL_API)

| API | Status | Supported surface |
| --- | --- | --- |
| [`URL`](https://developer.mozilla.org/en-US/docs/Web/API/URL) | Available | WHATWG URL parser, getters/setters, [`URL.canParse()`](https://developer.mozilla.org/en-US/docs/Web/API/URL/canParse_static), [`URL.parse()`](https://developer.mozilla.org/en-US/docs/Web/API/URL/parse_static), and [`toJSON()`](https://developer.mozilla.org/en-US/docs/Web/API/URL/toJSON). |
| [`URLSearchParams`](https://developer.mozilla.org/en-US/docs/Web/API/URLSearchParams) | Available | Parsing, mutation (`append`, `delete`, `set`), lookup (`get`, `getAll`, `has`, `size`), iteration (`entries`, `keys`, `values`, `forEach`, `Symbol.iterator`), [`sort()`](https://developer.mozilla.org/en-US/docs/Web/API/URLSearchParams/sort), and serialization. |

### Encoding API

Reference: [Encoding API (MDN)](https://developer.mozilla.org/en-US/docs/Web/API/Encoding_API)

| API | Status | Supported surface |
| --- | --- | --- |
| [`TextEncoder`](https://developer.mozilla.org/en-US/docs/Web/API/TextEncoder) | Available | UTF-8 [`encode()`](https://developer.mozilla.org/en-US/docs/Web/API/TextEncoder/encode) and [`encodeInto()`](https://developer.mozilla.org/en-US/docs/Web/API/TextEncoder/encodeInto). |
| [`TextDecoder`](https://developer.mozilla.org/en-US/docs/Web/API/TextDecoder) | Available | UTF-8, UTF-16LE, and UTF-16BE label resolution, `fatal` and `ignoreBOM` options, and streaming [`decode()`](https://developer.mozilla.org/en-US/docs/Web/API/TextDecoder/decode). |

### Base64 Utilities

| API | Status | Notes |
| --- | --- | --- |
| [`atob()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/atob) | Available | Base64 decoding. |
| [`btoa()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/btoa) | Available | Base64 encoding. |

### Timers

| API | Status | Notes |
| --- | --- | --- |
| [`setTimeout()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/setTimeout) | Available | Request-scoped timers bounded by worker CPU and wall-clock limits. |
| [`clearTimeout()`](https://developer.mozilla.org/en-US/docs/Web/API/Window/clearTimeout) | Available | Cancels a timer scheduled in the current request. |

### Fetch & Form Data

| API | Status | Notes |
| --- | --- | --- |
| [`Response`](https://developer.mozilla.org/en-US/docs/Web/API/Response) | Minimal | Minimal implementation supporting string `body`, HTTP `status` (`200`–`599`), and `headers` (`content-type`). |
| [`FormData`](https://developer.mozilla.org/en-US/docs/Web/API/FormData) | Minimal | Minimal string-entry implementation (`append`, `delete`, `get`, `getAll`, `has`, `set`, `entries`, `keys`, `values`, `forEach`, `Symbol.iterator`). |

### Error Types

| API | Status | Notes |
| --- | --- | --- |
| [`DOMException`](https://developer.mozilla.org/en-US/docs/Web/API/DOMException) | Available | Standard error names and legacy numeric codes. |
| [`QuotaExceededError`](https://developer.mozilla.org/en-US/docs/Web/API/QuotaExceededError) | Available | `DOMException` subclass thrown when quota limits are exceeded (for example, `crypto.getRandomValues()` over 65,536 bytes). |

### JavaScript Built-Ins

| API | Status | Notes |
| --- | --- | --- |
| [`JSON`](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/JSON) | Available | Provided directly by QuickJS-NG in hybrid and JavaScript workers, along with standard ECMAScript built-ins such as [`Promise`](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/Promise), [`Uint8Array`](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/Uint8Array), [`ArrayBuffer`](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/ArrayBuffer), [`Map`](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/Map), and [`Set`](https://developer.mozilla.org/en-US/docs/Web/JavaScript/Reference/Global_Objects/Set). |

## Node.js Compatibility APIs

| API | Status | Reference & supported surface |
| --- | --- | --- |
| [`Buffer`](https://nodejs.org/api/buffer.html) | Minimal | Inherits from `Uint8Array` with native Blood codecs for `utf8`/`utf-8`, `hex`, `base64`, `base64url`, `latin1`/`binary`, and `ascii`. Supports [`Buffer.from()`](https://nodejs.org/api/buffer.html#static-method-bufferfromstring-encoding), [`Buffer.alloc()`](https://nodejs.org/api/buffer.html#static-method-bufferallocsize-fill-encoding), [`Buffer.allocUnsafe()`](https://nodejs.org/api/buffer.html#static-method-bufferallocunsafesize), [`Buffer.isBuffer()`](https://nodejs.org/api/buffer.html#static-method-bufferisbufferobj), [`Buffer.byteLength()`](https://nodejs.org/api/buffer.html#static-method-bufferbytelengthstring-encoding), [`Buffer.concat()`](https://nodejs.org/api/buffer.html#static-method-bufferconcatlist-totallength), [`Buffer.compare()`](https://nodejs.org/api/buffer.html#static-method-buffercomparebuf1-buf2), and instance methods [`toString()`](https://nodejs.org/api/buffer.html#buftostringencoding-start-end), [`equals()`](https://nodejs.org/api/buffer.html#bufequalsotherbuffer), [`compare()`](https://nodejs.org/api/buffer.html#bufcomparetarget-targetstart-targetend-sourcestart-sourceend), [`subarray()`](https://nodejs.org/api/buffer.html#bufsubarraystart-end), and [`slice()`](https://nodejs.org/api/buffer.html#bufslicestart-end). |

## Quick Examples

### `URL` & `URLSearchParams`

```ts
const url = new URL("/search?q=jam&sort=asc", "http://localhost");
url.pathname;                    // "/search"
url.searchParams.get("q");       // "jam"
url.searchParams.append("p", "2");
url.toString();                  // "http://localhost/search?q=jam&sort=asc&p=2"
```

### `TextEncoder` & `TextDecoder`

```ts
const encoder = new TextEncoder();
const bytes = encoder.encode("hello jam");
const text = new TextDecoder().decode(bytes); // "hello jam"
```

### WebCrypto (`crypto`)

```ts
const id = crypto.randomUUID();
const hash = await crypto.subtle.digest(
  "SHA-256",
  new TextEncoder().encode("hello jam"),
);
```

### `btoa` & `atob`

```ts
const encoded = btoa("Ada"); // "QWRh"
const decoded = atob(encoded); // "Ada"
```

### `Buffer`

```ts
const buf = Buffer.from("hello jam", "utf8");
buf.toString("base64"); // "aGVsbG8gamFt"
buf.toString("hex");    // "68656c6c6f206a616d"
```

---

[← 6. CLI Reference](./06-cli-reference.md) · [Table of Contents](./README.md)
