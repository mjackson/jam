# 4. Serving Workers

`jam serve` launches an isolated worker process from a verified `.jam` artifact and exposes it over HTTP/1.1.

## Command Usage

```sh
jam serve <worker.jam> [--port 8787]
```

- `<worker.jam>` — Path to a `.jam` (`JAM1`) artifact produced by `jam build`.
- `--port <1-65535>` — TCP port to bind on loopback (`127.0.0.1`). Defaults to `8787`.

On startup, `jam serve` prints the listening address along with the worker's OS process ID and initial memory usage:

```text
jam listening on http://127.0.0.1:8787 (worker pid=48210 rss=1232KB footprint=880KB)
```

- **`rss`** — Resident Set Size reported by the OS.
- **`footprint`** — Physical memory footprint of the isolated worker process (on macOS, accounting for 16 KB pages).

## How Request Serving Works

1. **Clean zygote spawning:** `jam serve` starts a clean, self-re-execed copy-on-write zygote process with an empty environment before touching application state.
2. **Verified sealed-FD loading:** The host verifies the `.jam` file's `JAM1` header and SHA-256 hash, copies the bytes into an anonymous sealed file descriptor, and passes that descriptor to the forked worker—so workers never open filesystem paths.
3. **Non-blocking multiplexed HTTP/1.1:** The host proxy runs a non-blocking `poll(2)` HTTP/1.1 keep-alive loop that multiplexes the listener, all client sockets, and the worker IPC socket. Slow requests do not head-of-line block fast concurrent requests.
4. **Concurrent capacity:** The current host proxy accepts up to **64 concurrent client connections** and **64 concurrent in-flight streams** per worker.

## Runtime Limits & Error Responses

Each request executes inside its own per-request bump arena (`O(1)` reset after completion) with enforced resource limits:

| Condition | Default limit | Observed HTTP response |
| --- | --- | --- |
| Request execution timeout (CPU/wall-clock preemption) | `5s` CPU / `15s` wall-clock | `408 Request Timeout` (`JamTimeoutError: request execution deadline exceeded`) |
| Per-request bump arena exhausted | `8 MB` | `507 Insufficient Storage` (`JamMemoryLimitError: per-request arena limit exceeded`) |
| Response body exceeds IPC limit | `4 MB` | `507 Insufficient Storage` (`JamMemoryLimitError: response body exceeds IPC limit`) |
| Request exceeds HTTP buffer limit | `64 KB` | Connection closed / rejected |
| Idle keep-alive client connection | `15s` | Connection closed |

Because bump arenas discard all overflow chunks and reset to 4 KB when a request finishes, a single memory-heavy request does not permanently inflate the worker's idle memory footprint.

## What's Next: `jam.json` & Multi-Tenant Pools

Today `jam serve` hosts a single verified `.jam` artifact per invocation with built-in default limits. Declarative `jam.json` configuration (per-worker memory/CPU/wall-time/response limits, `host` bind address, `Host`/path-prefix routing, and sticky per-tenant worker pools with scale-to-zero and LRU eviction) is planned as **Milestone 1** in [ROADMAP.md](../ROADMAP.md).

---

[← 3. Building & Packaging](./03-building-and-packaging.md) · [Table of Contents](./README.md) · [5. Security & Isolation →](./05-security-and-isolation.md)
