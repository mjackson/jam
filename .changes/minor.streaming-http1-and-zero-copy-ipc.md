Jam now decodes HTTP/1.1 `Transfer-Encoding: chunked` request bodies incrementally on the host, accepts request uploads larger than 64 KiB up to the worker request-body limit with TCP-to-IPC backpressure, and accelerates HTTP/1.1 header scanning with SIMD. The host IPC layer also uses `writev` for zero-copy framed writes and includes the host-side chunked response streaming and backpressure substrate needed for upcoming `ReadableStream` and SSE support.

```sh
curl -H "Transfer-Encoding: chunked" --data-binary @large-payload.bin http://127.0.0.1:8787/upload
```
