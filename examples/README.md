# Examples

Runnable worker apps demonstrating `jam`'s AOT and hybrid pipelines, built-in Web Standards APIs, and multi-file bundling.

| Example | Mode | What it demonstrates |
| --- | --- | --- |
| [`hello/`](./hello/) | `aot` | Minimal single-file TypeScript worker with a `/health` check route. |
| [`aot-compute/`](./aot-compute/) | `aot` | Typed `async`/`await` computation and route branching compiled directly to native machine code. |
| [`web-api/`](./web-api/) | `hybrid` | Built-in Web APIs (`URL`, `URLSearchParams`, `btoa`, `TextEncoder`, `JSON`) for routing, query params, request bodies, status codes, and headers. |
| [`multi-file/`](./multi-file/) | `hybrid` | ESM TypeScript module and JSON bundling with automatic `package.json` auditing and `JAM1` artifact verification. |

## Prerequisites

Run directly from source with `./bin/jam` (auto-rebuilds into `.cache/jam-dev` on demand; add `bin/` to your `PATH` to invoke it as `jam`), build `./jam` with `make build`, or ensure an installed `jam` is on your `PATH`. Commands below assume `jam` is on your `PATH` (replace `jam` with `./bin/jam` or `./jam` if running from the repository root).

## Running the Examples

### 1. [`hello/`](./hello/)

Minimal single-file worker with a health endpoint.

```sh
jam serve examples/hello/worker.ts --port 8787
```

```sh
curl http://127.0.0.1:8787/health
# ok

curl http://127.0.0.1:8787/world
# Hello from jam! You requested /world
```

### 2. [`aot-compute/`](./aot-compute/)

Typed single-file worker with `async`/`await` computation and route branching compiled directly to native machine code (`mode=aot`).

```sh
jam serve examples/aot-compute/worker.ts --port 8787
```

```sh
curl http://127.0.0.1:8787/health
# ok

curl http://127.0.0.1:8787/
# {"url":"/","sum":500500}
```

### 3. [`web-api/`](./web-api/)

Handles query parameters, JSON responses, Base64 encoding, UTF-8 byte lengths, status codes, and response headers using built-in Web APIs with zero external dependencies.

```sh
jam serve examples/web-api/api.ts --port 8787
```

```sh
curl "http://127.0.0.1:8787/greet?name=Ada"
# {"greeting":"Hello, Ada!","encoded":"QWRh"}

curl -X POST -d "hello jam" http://127.0.0.1:8787/echo
# {"bytes":9,"body":"hello jam"}

curl -i http://127.0.0.1:8787/missing
# HTTP/1.1 404 Not Found
# ...
# Not Found
```

### 4. [`multi-file/`](./multi-file/)

Bundles ESM TypeScript modules (`math.ts`) and JSON imports (`config.json`) automatically. `jam` audits `package.json` for risky lifecycle scripts and verifies the generated `JAM1` image before serving.

```sh
jam serve examples/multi-file/index.ts --port 8787
```

```sh
curl "http://127.0.0.1:8787/quote?amount=25"
# {"service":"pricing","amount":25,"total":27}
```

## Pre-Building for Production

For zero-toolchain production deployments, pre-compile any example into a reusable `.jam` artifact with `jam build` and serve the built file:

```sh
jam build examples/multi-file/index.ts -o pricing.jam
jam serve pricing.jam --port 8787
```
