# 3. Serving Workers

`jam serve` runs a TypeScript, JavaScript, or prebuilt `.jam` worker inside an isolated OS process and exposes it over HTTP/1.1.

## Command Usage

```sh
jam serve <worker.ts|worker.js|worker.jam> [--port 8787]
```

- `<worker.ts|worker.js|worker.jam>` — Worker entrypoint. You can pass source files directly (`.ts`, `.tsx`, `.mts`, `.cts`, `.js`, `.jsx`, `.mjs`, `.cjs`) or a prebuilt `.jam` (`JAM1`) artifact.
- `--port <1-65535>` — TCP port to bind on loopback (`127.0.0.1`). Defaults to `8787`. May appear before or after the file path.

### Direct Source vs. Prebuilt `.jam`

- **Source files (`.ts`, `.js`, etc.):** Great for local development and quick scripts. `jam serve` bundles, audits `package.json` manifests, compiles, and verifies the worker into a temporary `.jam` image, transfers it via an anonymous sealed file descriptor, and immediately unlinks the temporary file once loaded. Requires system `clang`.
- **Prebuilt `.jam` artifacts:** Best for production deployments. `jam serve` skips compilation completely, verifies the `JAM1` header and SHA-256 digest, and spawns the worker with no external toolchain required. See [5. Building & Packaging for Production (`.jam`)](./05-building-and-packaging.md).

## Startup Output

On startup, `jam serve` prints the listening address along with the worker's OS process ID and initial memory usage:

```text
jam listening on http://127.0.0.1:8787 (worker pid=48210 rss=1232KB footprint=880KB)
```

- **`rss`** — Resident Set Size reported by the OS.
- **`footprint`** — Physical memory footprint of the isolated worker process (on macOS, accounting for 16 KB pages).

## How Request Serving Works

1. **Clean zygote spawning:** `jam serve` starts a clean, self-re-execed copy-on-write zygote process with an empty environment before touching application state.
2. **Verified sealed-FD loading:** The host verifies the `JAM1` header and SHA-256 hash, copies the bytes into an anonymous sealed file descriptor, and passes that descriptor to the forked worker—so workers never open filesystem paths.
3. **Non-blocking multiplexed HTTP/1.1:** The host proxy runs a non-blocking `poll(2)` HTTP/1.1 keep-alive loop that multiplexes the listener, all client sockets, and the worker IPC socket. Slow requests do not head-of-line block fast concurrent requests.
4. **Concurrent capacity:** The host proxy accepts up to **64 concurrent client connections** and **64 concurrent in-flight streams** per worker.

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

---

[← 2. Writing Workers](./02-writing-workers.md) · [Table of Contents](./README.md) · [4. Security & Isolation →](./04-security-and-isolation.md)
