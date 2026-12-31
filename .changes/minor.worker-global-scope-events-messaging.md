Added standard Web Platform worker globals, global error and promise-rejection events, channel messaging, transferable streams, and User Timing / Performance Timeline APIs, raising WPT conformance from 332 to 401 passing files (36,527 passing subtests, 0 expected failures across 29 suites). Workers now run in a `DedicatedWorkerGlobalScope` / `WorkerGlobalScope` prototype hierarchy with `self`, `isSecureContext`, replaceable `origin`, and a minimal WinterTC `navigator` (`navigator.userAgent === "Jam"`), alongside `CloseEvent`, `PromiseRejectionEvent`, global `onerror` / `onunhandledrejection` / `onrejectionhandled` handlers, `MessageChannel` / `MessagePort`, generic transferable `structuredClone()` (`ArrayBuffer`, `MessagePort`, `ReadableStream`, `WritableStream`, `TransformStream`), and `performance.mark()` / `measure()` / `getEntries*()` with `PerformanceObserver`.

```ts
export default {
  async fetch(): Promise<Response> {
    performance.mark("work:start");
    const { port1, port2 } = new MessageChannel();
    const received = new Promise<string>((resolve) => {
      port2.onmessage = (ev) => resolve(String(ev.data));
    });
    port1.postMessage(`hello from ${navigator.userAgent}`);
    const body = await received;
    const measure = performance.measure("work", "work:start");
    return Response.json({ body, durationMs: measure.duration });
  },
};
```
