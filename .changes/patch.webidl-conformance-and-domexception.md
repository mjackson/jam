Fix WebIDL property descriptors, receiver brand checks, and `DOMException`/`QuotaExceededError` error semantics across shipped Web APIs.

Interface globals (`DOMException`, `QuotaExceededError`, `TextEncoder`, `TextDecoder`, `URL`, `URLSearchParams`, `FormData`, `Buffer`, `Response`, `Crypto`, `SubtleCrypto`, `CryptoKey`) are now exposed as standard writable, configurable, non-enumerable own data properties, `atob`/`btoa` as enumerable own data properties, and `crypto` as a read-only `[SameObject]` accessor getter.

`DOMException` and `QuotaExceededError` now inherit their constructor from `Function.prototype`, carry the internal `[[ErrorData]]` slot so `Error.isError(err)` returns `true` without adding an own `stack` property, and store private fields in an internal `WeakMap` so `QuotaExceededError` getters reject plain `DOMException` instances.

`Crypto` and `SubtleCrypto` methods now enforce WebIDL receiver brand checks, use enumerable/writable/configurable method descriptors, and report `SubtleCrypto.prototype.deriveBits.length === 2`.
