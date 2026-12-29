Added a strict compatibility ratchet for upstream Node.js built-in tests and expanded `node:buffer`, `node:events`, `node:util`, and `node:util/types` to pass all 80 runnable upstream Node.js v26.15.1 tests with zero expected failures. New additions include `events.getMaxListeners()`, `listenerCount(event, listener)`, null-prototype `_events` and leak-warning tracking, trusted `abort` events in `addAbortListener()`, the `node:util/types` subpath module (shared by reference with `util.types`), `util.isDeepStrictEqual()`, `util.isPartialDeepStrictEqual()`, richer `util.inspect()` (`getters`, `showHidden`, `colors`, `styles`, `ArrayBuffer`/`SharedArrayBuffer`/`URL`/`Buffer` formatting, and RegExp highlighting) and `util.format()` parity, `node:buffer` exports (`isAscii`, `isUtf8`, `isLatin1`, and mutable `INSPECT_MAX_BYTES`), `utf16le`/`ucs2` codecs, `Buffer.isEncoding()`, `Buffer.allocUnsafeSlow()`, `Buffer.stringLength()`, `Buffer.poolSize`, `Buffer()` without `new`, `SharedArrayBuffer` views, `toJSON()`, `copy()`, `fill()`, `write()`, `indexOf()`/`lastIndexOf()`/`includes()`, `swap16()`/`swap32()`/`swap64()`, full numeric and `BigInt64` readers and writers, generic `Uint8Array` compatibility, and Node `ERR_*` error codes.

```js
import { Buffer, isUtf8, isAscii, isLatin1 } from 'node:buffer';
import { getMaxListeners, EventEmitter } from 'node:events';
import util from 'node:util';
import types from 'node:util/types';

console.log(types === util.types);
console.log(util.isDeepStrictEqual({ a: 1 }, { a: 1 }));
console.log(isUtf8(Buffer.from('hello')), isAscii(Buffer.from('hi')), isLatin1('café'));
console.log(Buffer.from('hi', 'utf16le').readUInt16LE(0));
console.log(getMaxListeners(new EventEmitter()));
```
