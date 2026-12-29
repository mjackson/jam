Added native support for `node:process` (`globalThis.process`), `node:timers` and `node:timers/promises` (`globalThis.setImmediate` and `globalThis.clearImmediate`), and `node:assert` / `node:assert/strict` (also supported via bare fallback specifiers when not installed in `node_modules/`). `globalThis.setTimeout` and `globalThis.setInterval` continue returning numeric HTML timer IDs for Web compatibility while `clearTimeout` and `clearInterval` accept both numeric IDs and `node:timers` handle objects.

```js
import process, { nextTick, hrtime } from 'node:process';
import { setTimeout as delay, scheduler } from 'node:timers/promises';
import assert from 'node:assert/strict';

await new Promise((resolve) => nextTick(resolve));
await delay(1);
await scheduler.yield();
assert.deepStrictEqual(typeof hrtime.bigint(), 'bigint');
assert.strictEqual(process.cwd(), '/');
```

Expanded upstream Node.js `v26.15.1` compatibility testing to cover `assert`, `process`, and `timers` alongside `buffer`, `events`, and `util` (with `max_xfail: 0` across all six suites and zero virtual `assert` shims in the test harness), unlocking 12 previously skipped `events` and `buffer` tests and adding `events.EventEmitter` `MaxListenersExceededWarning` emission and `AbortSignal` `stopImmediatePropagation` resilience for `events.once` and `events.addAbortListener`.
