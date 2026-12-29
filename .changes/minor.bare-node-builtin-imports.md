Supported Node.js built-in modules (`events`, `util`, and `buffer`) now fall back to Jam's native `node:*` implementations when referenced with bare specifiers and not provided by `node_modules/`. Explicit `node:` specifiers continue resolving strictly to Jam's built-ins, while installed polyfill packages in `node_modules/` continue taking precedence for bare names.

```js
const { EventEmitter } = require("events");
import { Buffer } from "buffer";
```
