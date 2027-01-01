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
  - `--max-workers <1-4096>` (default: auto-sized up to `4096` within host/cgroup limits)
  - `--max-workers-per-tenant <0-4096>` (default `8` for multi-worker configs, `0` = elastic up to `max_workers` for single-worker deployments)
  - `--max-memory <size>` (default `16mb`; accepts `b`/`kb`/`mb`/`gb`)
  - `--max-cpu <dur>` (default `50ms`; accepts `us`/`ms`/`s`/`m`/`h`)
  - `--max-wall-time <dur>` (default `15s`)
  - `--idle-timeout <dur>` (default `30s`; `0` disables age-based shutdown)
  - `--max-connections <1-65535>` (default: auto-sized up to `16384` within FD headroom)
  - `--pgo-out <profile.json>` (capture branch profiles from `--pgo-capture` workers and merge/write them to the given path on clean shutdown; workers keep zero filesystem access)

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

## Outbound Egress and Custom CA Certificates

Outbound `fetch()` calls to **public internet hosts are allowed by default** (proxied through the host with TLS 1.2+ and SSRF protection blocking private, loopback, and cloud-metadata IPs). Set `"outbound": false` to disable outbound requests completely, `"outbound": { "allow": [] }` to opt out via an empty allowlist, or configure `outbound` and `ca_certs` at the top level (inherited by workers) or per worker in `jam.json`:

```jsonc
{
  "ca_certs": ["certs/internal-ca.pem"],
  "cache": {
    "max_bytes": "16mb",
    "max_entries": 2048
  },
  "outbound": {
    "allow": ["api.example.com", "*.partner.example.com:443"],
    "deny": ["internal.example.com"],
    "allow_private_ips": false,
    "max_redirects": 20,
    "max_concurrent": 16,
    "max_websockets": 16,
    "timeout": "15s",
    "inject_headers": [
      { "host": "api.example.com", "name": "Authorization", "value": "Bearer sk-example" }
    ]
  }
}
```

- `allow` / `deny` — Hostname/port/wildcard rules (up to `256` entries each; deny rules always win). When `allow` is omitted, all public hosts not matching `deny` are allowed. When `allow` is provided, only matching hosts are allowed (so `"allow": []` disables all outbound requests). Set `"outbound": false` to disable outbound `fetch()` directly, or `"outbound": true` on a worker to re-enable public outbound access under a top-level `"outbound": false`.
- `allow_private_ips` — Defaults to `false`, blocking loopback, RFC 1918, CGNAT, link-local / cloud metadata (`169.254.0.0/16`), unspecified, multicast, IPv4-mapped/compatible, and NAT64 targets on every DNS lookup and redirect hop. Set to `true` only for trusted local testing.
- `max_redirects` — Maximum redirects followed (default `20`, range `0`–`20`). Every redirect hop is re-validated against the outbound policy and SSRF classifier.
- `max_concurrent` — Maximum concurrent outbound requests per tenant (default `16`, range `1`–`1024`). When running parallel `SO_REUSEPORT` reactors on Linux, this limit is partitioned across shards (minimum `1` per shard).
- `max_websockets` — Maximum concurrent outbound `WebSocket` connections per tenant (default `16`, range `1`–`256`).
- `timeout` — Per-subfetch deadline (default `15s`, range `1ms`–`10m`). Outbound response bodies are capped at `16mb`.
- `inject_headers` — Host-injected HTTPS-only headers (up to `64` entries). Because injection happens in the host process, raw upstream credentials never enter worker memory, and sensitive headers (`Authorization`, `Proxy-Authorization`, `Cookie`, and injected headers) are stripped automatically on cross-origin redirects.
- `ca_certs` — Optional array of PEM CA certificate bundle paths (up to `32` entries) loaded per tenant for outbound TLS verification (TLS 1.2+ with mandatory hostname verification).
- `cache` — Per-tenant host-backed Cache Storage configuration (inherited top-level or overridden per worker). Set to `false` to disable caching, or pass `{ "max_bytes": "16mb", "max_entries": 2048 }` (defaults `16mb` / `2048` entries; maximum `256mb` / `65536` entries). Exceeding quotas rejects writes with `QuotaExceededError`.

## Sticky Worker Pooling & Runtime Limits

- **Scale-to-zero, single-request isolation & sticky reuse:** Workers start from a clean, pre-warmed template process on first request and stay strictly isolated per tenant. Each warm worker executes at most one active inbound HTTP request at a time (sequential warm reuse across requests), while keeping framed IPC multiplexing for within-request async work. Faults (CPU/wall timeout, arena or QuickJS OOM, or leftover microtasks) recycle only the offending worker cleanly.
- **Startup capacity auto-sizing & prewarm:** At startup, `jam serve` raises `RLIMIT_NOFILE`, probes host memory, CPU, `RLIMIT_NPROC`, and Linux cgroup v2/v1 (`memory.max`/`memory.high`, `pids.max`, `cpu.max`, `max_user_namespaces`) limits, deducts one FD per tenant for sealed `memfd`s on Linux, auto-sizes `max_workers` (up to `4096`) and `max_connections` (up to `16384`) when not explicitly configured, and pre-expands the Linux FD table once before serving.
- **Bounded waiter queue & unassigned spare:** When all eligible workers are busy during a micro-burst, requests wait briefly in a bounded per-tenant FIFO checkout queue instead of returning an immediate `503`. While headroom exists after traffic warms the pool, Jam keeps an optional pre-forked unassigned spare process ready to skip `fork()` on the next cold start without evicting any tenant.
- **Parallel HTTP reactors on Linux:** When running on Linux with multiple available CPUs and sufficient worker capacity per tenant, `jam serve` automatically shards accepted connections across parallel `SO_REUSEPORT` `epoll` reactor threads sharing a single zygote launcher. With a single reactor, Jam can overlap small keep-alive response writes using one helper task. This applies on Linux with at least four available CPUs, four worker slots and four connections, when multiple tenants are configured and their count is at most 112.5% of the worker cap. Single-worker servers and more heavily oversubscribed pools keep writes on the reactor. The helper can send completed keep-alive replies of up to 2 KiB from either shared memory or socket IPC. Jam keeps the first isolated shared-memory reply on the reactor and overlaps successive eligible replies. A switch to socket IPC counts only when a reply arrives. The helper uses no worker slot. Each worker still executes one request at a time.
- **Per-worker Linux shared-memory fast path:** On Linux, each worker gets its own private 64 KiB shared-memory slot for short synchronous HTTP requests and responses (up to 16 KiB request and 44 KiB response), with short adaptive spinning before sleeping and strict per-worker memory isolation. Handlers that use async timers or outbound work, write console logs, or return larger responses fall back automatically to the Unix domain socket transport.
- **Fair eviction.** At capacity, Jam retires the least recently used idle duplicate first in `O(1)` time. A tenant that already has a worker cannot displace another tenant's last worker. A tenant with no live workers can take an idle slot even when every tenant has just one worker.
- **Cold starts at capacity.** When a cold tenant displaces a worker, the new worker is usually a preferred eviction candidate until it gets another request. A tenant that returns soon after a cold replacement gets normal priority. This helps a burst of one-off requests leave room for returning tenants. Every eighth cold replacement uses ordinary least-recently-used ordering so older workers still rotate out. Jam never evicts a busy worker to make room for a new request.
- **Linux memory pressure.** On Linux with cgroup v2, Jam watches for time lost waiting on memory and for signs that the kernel is struggling to free pages. Near the soft limit (`memory.high`), Jam can keep idle workers warm through a brief rise in usage if the kernel reports little pressure. For a small overrun accompanied by stalls or reclaim pressure, Jam sizes the reduction to the overrun. If you lower `memory.high` and current usage exceeds the new limit by more than 3.125%, Jam estimates how many idle workers to retire from the size of the cut. While their memory is being released, Jam leaves new connections in the listen queue and defers new worker starts for up to 75 ms. Active requests continue. This pause does not bound the time the kernel may stall the service. Near the hard limit (`memory.max`), Jam still trims at 95% usage to reduce the risk of an out-of-memory kill.
- **Eviction and recovery.** Jam retires idle duplicates first and lets active requests finish. A later request to an evicted tenant starts a new worker. Setting `idle_timeout` to zero disables age-based shutdown only. When memory pressure subsides and visible limits have more than 20% headroom, Jam gradually allows new workers to start up to `max_workers`. The per-worker `max_memory` stays unchanged.
- **Monitoring.** Jam uses Linux change notifications and its regular housekeeping sweep when memory is plentiful. Jam keeps two extra file descriptors open per readable cgroup level for fast limit checks. If notifications are unavailable it polls. If the kernel exposes limits without pressure counters, Jam falls back to usage-based trimming. Leave headroom for bursts, kernel memory and other processes sharing the cgroup.
- **Unified `kqueue`/`epoll` event loop:** Listener sockets, client sockets, and active worker IPC sockets share a single non-blocking event loop with shared 64 KiB read/write buffers (only allocating per-connection buffers on partial reads or writes), a 1-second cached RFC 7231 `Date:` header, and automatic once-per-second cleanup of idle connections, timed-out requests, and idle workers.
- **Enforced limits:**

| Condition | Default limit | Observed HTTP response |
| --- | --- | --- |
| CPU or wall-clock timeout | `50ms` CPU / `15s` wall-clock | `408 Request Timeout` (`JamTimeoutError: request execution deadline exceeded`) |
| Per-request memory limit exceeded | `min(max_memory / 2, 8mb)` | `507 Insufficient Storage` (`JamMemoryLimitError: per-request arena limit exceeded`) |
| Response body exceeds `max_response` | `4mb` (max `64mb`) | `507 Insufficient Storage` (`JamMemoryLimitError: response body exceeds IPC limit`) |
| All eligible workers busy at capacity | Current pool capacity or `max_workers_per_tenant` | `503 Service Unavailable` |
| Worker crash during request | — | `502 Bad Gateway` (next request spawns a fresh worker) |
| Idle keep-alive client connection | `15s` | Connection closed |

---

[← 2. Writing Workers](./02-writing-workers.md) · [Table of Contents](./README.md) · [4. Security & Isolation →](./04-security-and-isolation.md)
