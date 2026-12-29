Added the unified `kqueue`/`epoll` HTTP/1.1 host event loop with `jam.json` (JSONC) configuration, multi-tenant `Host` and `path_prefix` routing, sticky per-tenant worker pooling with fair eviction and automatic idle shutdown, RFC 7231 `Date` headers, and full `jam serve` CLI flag overrides.

```jsonc
{
  "host": "127.0.0.1",
  "port": 8787,
  "max_memory": "16mb",
  "max_cpu": "50ms",
  "workers": {
    "api": {
      "main": "workers/api.jam",
      "routes": [{ "host": "api.example.com", "path_prefix": "/v1", "strip_prefix": true }]
    }
  }
}
```
