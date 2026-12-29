# 3. Serving Workers

`jam serve` runs a unified non-blocking `kqueue` (macOS) / `epoll` (Linux) HTTP/1.1 host proxy with multi-tenant routing, sticky per-tenant worker pooling, and enforced resource limits.

## Command Usage

```sh
jam serve [<jam.json|worker.jam|worker.ts|worker.js>] [flags]
```

- With no positional argument, `jam serve` auto-discovers `./jam.json`.
- Pass a `.json`/`.jsonc` file to load a declarative config, a `.jam` artifact to serve with zero external toolchain, or a `.ts`/`.js` source file (`.ts`, `.tsx`, `.mts`, `.cts`, `.js`, `.jsx`, `.mjs`, `.cjs`) to compile on demand via `clang`.
- CLI flags override values from `jam.json`:
  - `--host <addr>` (default `127.0.0.1`)
  - `--port <1-65535>` (default `8787`)
  - `--max-workers <1-1024>` (default `64`)
  - `--max-workers-per-tenant <0-1024>` (default `8`; `0` = elastic up to `max_workers`)
  - `--max-concurrent-requests <1-64>` (default `16`)
  - `--max-memory <size>` (default `16mb`; accepts `b`/`kb`/`mb`/`gb`)
  - `--max-cpu <dur>` (default `50ms`; accepts `us`/`ms`/`s`/`m`/`h`)
  - `--max-wall-time <dur>` (default `15s`)
  - `--idle-timeout <dur>` (default `30s`; `0` disables idle worker reaping)
  - `--max-connections <1-65535>` (default `1024`)

## `jam.json` (JSONC) Configuration

`jam.json` supports `//` line comments, `/* ... */` block comments, trailing commas, and strict `snake_case` schema validation (unknown and duplicate keys fail fast). `"main"` and `"workers"` are mutually exclusive.

```jsonc
{
  // Top-level defaults inherited by every worker
  "host": "127.0.0.1",
  "port": 8787,
  "max_memory": "16mb",
  "max_cpu": "50ms",
  "max_wall_time": "15s",
  "max_response": "4mb",
  "max_workers": 64,
  "max_workers_per_tenant": 8,
  "max_concurrent_requests": 16,
  "idle_timeout": "30s",
  "max_connections": 1024,
  "workers": {
    "api": {
      "main": "workers/api.jam",
      "routes": [
        { "host": "api.example.com", "path_prefix": "/v1", "strip_prefix": true }
      ],
      "max_cpu": "100ms"
    },
    "wildcard": {
      "main": "workers/tenant.ts",
      "routes": [{ "host": "*.example.com", "path_prefix": "/" }]
    },
    "fallback": {
      "main": "workers/default.jam",
      "default": true
    }
  }
}
```

## Multi-Tenant Routing

Incoming requests are routed by normalized `Host` header (case-insensitive, port stripped, IPv6 bracket-safe) and segment-boundary `path_prefix`:

1. **Exact hostname** beats **`*.example.com` suffix wildcard** (longest suffix wins), which beats **`*`**.
2. Within equal host specificity, the **longest `path_prefix`** wins.
3. If `strip_prefix: true` is set on the matched route, the prefix is stripped before forwarding (preserving the query string and guaranteeing a leading `/`).
4. Unmatched requests fall back to the worker marked `"default": true`, or return `404 Not Found`.

## Sticky Worker Pooling & Runtime Limits

- **Scale-to-zero & sticky reuse:** Workers spawn from a clean copy-on-write zygote on first request and stay strictly isolated per tenant. Requests reuse a warm worker up to `max_concurrent_requests` before scaling out to `max_workers_per_tenant`.
- **Fair eviction at `max_workers`:** Duplicate idle workers from multi-worker tenants are evicted LRU-first. A tenant with live workers never evicts another tenant's sole remaining warm worker; cold tenants may evict the global LRU idle worker to avoid starvation.
- **Unified `kqueue`/`epoll` event loop:** Listener sockets, client sockets, and active worker IPC sockets share a single event loop with generational `ConnToken` slots, shared 64 KiB `rx` scratch and `tx` cork buffers (spilling to per-connection buffers only on partial reads or `EAGAIN`), a 1-second cached RFC 7231 `Date:` header, and a 1-second coarse sweep for idle clients, request deadlines, and idle workers.
- **Enforced limits:**

| Condition | Default limit | Observed HTTP response |
| --- | --- | --- |
| Request execution timeout (CPU/wall-clock preemption) | `50ms` CPU / `15s` wall-clock | `408 Request Timeout` (`JamTimeoutError: request execution deadline exceeded`) |
| Per-request bump arena exhausted | `min(max_memory / 2, 8mb)` | `507 Insufficient Storage` (`JamMemoryLimitError: per-request arena limit exceeded`) |
| Response body exceeds `max_response` | `4mb` (max `64mb`) | `507 Insufficient Storage` (`JamMemoryLimitError: response body exceeds IPC limit`) |
| All workers busy at capacity | `max_workers` / `max_workers_per_tenant` | `503 Service Unavailable` |
| Worker crash during request | — | `502 Bad Gateway` (next request spawns a fresh worker) |
| Idle keep-alive client connection | `15s` | Connection closed |

---

[← 2. Writing Workers](./02-writing-workers.md) · [Table of Contents](./README.md) · [4. Security & Isolation →](./04-security-and-isolation.md)
