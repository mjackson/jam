Add native built-in module support for `node:test` in both the bundler and the worker runtime, exporting `test`, `describe`, `suite`, `it`, lifecycle hooks (`before`, `after`, `beforeEach`, `afterEach`), `t.assert`, `t.plan`, `t.signal`, `mock`, and `run()`. Imports require the explicit `node:test` specifier so bare `test` packages are unaffected.

```js
import { describe, it, run } from "node:test";

describe("math", () => {
  it("adds", (t) => {
    t.assert.strictEqual(1 + 2, 3);
  });
});

const summary = await run();
```
