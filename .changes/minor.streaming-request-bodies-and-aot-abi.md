BREAKING CHANGE: Request bodies (`req.body`) are now a streaming `ReadableStream<Uint8Array>` (or `null` when the request has no body) instead of a buffered string, and `req` now exposes `bodyUsed`, `bytes()`, `arrayBuffer()`, `text()`, and `json()`.

Workers that read `req.body` as a string must migrate to `await req.text()` (or stream it directly with `new Response(req.body)` for full-duplex streaming echo with consumer-driven backpressure):

```diff
-const body = req.body;
+const body = await req.text();
```

Full-duplex request/response streaming now runs over credit-windowed IPC without buffering entire uploads in memory, early responses before upload EOF still close HTTP/1.1 connections per RFC 9112 §9.6 while full-duplex drained echoes preserve keep-alive, and pure-AOT LLVM workers gain streaming host ABI entrypoints (`req_body_read`, `res_stream_open`, `res_stream_write`, `res_stream_close`, and `res_stream_error`).
