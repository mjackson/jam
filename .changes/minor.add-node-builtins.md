Add native built-in module support for `node:events`, `node:util`, and `node:buffer` in both the bundler and the worker runtime. Imports require the explicit `node:` prefix (bare specifiers continue resolving from `node_modules/`), and unsupported `node:*` modules fail cleanly at bundle and load time.

```ts
import { EventEmitter, once } from "node:events";
import { promisify, format, stripVTControlCharacters } from "node:util";
import { Buffer } from "node:buffer";

const ee = new EventEmitter();
const wait = once(ee, "ready");
queueMicrotask(() => ee.emit("ready", Buffer.from("jam")));
const [buf] = await wait;
format("%s", stripVTControlCharacters(`\x1b[32m${buf.toString("utf8")}\x1b[0m`));
```
