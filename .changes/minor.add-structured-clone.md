Add global `structuredClone(value, options)` with support for primitives, `BigInt`, boxed primitives, plain objects and sparse arrays (including circular references), `Date`, `RegExp`, `Map`, `Set`, built-in `Error` types (including `AggregateError` and `cause`), `DOMException`/`QuotaExceededError`, `CryptoKey` (including non-extractable keys), `ArrayBuffer` (including resizable buffers and atomic `transfer` lists), `TypedArray`, and `DataView`.

```ts
const ab = new Uint8Array([1, 2, 3, 4]).buffer;
const cloned = structuredClone({ ab, view: new Uint8Array(ab, 1, 2) }, { transfer: [ab] });
// ab.byteLength === 0, cloned.ab.byteLength === 4, cloned.view.buffer === cloned.ab
```
