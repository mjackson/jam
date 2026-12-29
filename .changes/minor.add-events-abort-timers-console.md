Add `EventTarget`, `Event`, `CustomEvent`, `ErrorEvent`, `MessageEvent`, `reportError()`, `AbortController`, `AbortSignal` (`abort`, `timeout`, `any`), `setInterval()`/`clearInterval()`, full HTML `setTimeout()`/`clearTimeout()` semantics (string handlers, forwarded arguments, `this === globalThis`, and 4 ms clamping after nesting level 5), `queueMicrotask()`, `performance.now()` (100 µs coarsened monotonic clock), `JamHostApi`-backed `Date.now()` and `Math.random()`, and rate-limited `console` output streamed over worker IPC to host `stderr` (`[<worker>] <level>: <msg>`, 64 messages/s and 4 KiB/message with suppressed-count notices).

```ts
const controller = new AbortController();
const signal = AbortSignal.any([controller.signal, AbortSignal.timeout(500)]);
signal.addEventListener("abort", () => console.warn("aborted:", signal.reason), { once: true });
queueMicrotask(() => console.log("now:", performance.now()));
```
