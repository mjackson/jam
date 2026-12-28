# Examples

Runnable worker apps demonstrating `jam`'s AOT and hybrid pipelines, built-in Web Standards APIs, multi-file bundling, static analysis, and artifact verification.

| Example | Mode | What it demonstrates |
| --- | --- | --- |
| [`hello/`](./hello/) | `aot` | Minimal single-file TypeScript worker with a `/health` check route. |
| [`aot-compute/`](./aot-compute/) | `aot` | Typed `async`/`await` computation and route branching lowered directly to native machine code (plus `--emit-ll`). |
| [`web-api/`](./web-api/) | `hybrid` | Built-in Web APIs (`URL`, `URLSearchParams`, `btoa`, `TextEncoder`, `JSON`) for routing, query params, request bodies, status codes, and headers. |
| [`multi-file/`](./multi-file/) | `hybrid` | ESM TypeScript module and JSON bundling, static analysis (`jam analyze`), `JAM1` artifact verification, and `package.json` auditing (`jam verify`). |

## Prerequisites

Build `jam` from the repository root (`make build` produces `./jam`), or ensure `jam` is available on your `PATH`. Commands below assume `jam` is on your `PATH` (replace `jam` with `./jam` if running from the repository root).

## Running the Examples

### 1. [`hello/`](./hello/)

Minimal single-file worker with a health endpoint.

```sh
jam build examples/hello/worker.ts -o examples/hello/worker.jam
jam serve examples/hello/worker.jam --port 8787
```

```sh
curl http://127.0.0.1:8787/health
# ok

curl http://127.0.0.1:8787/world
# Hello from jam! You requested /world
```

### 2. [`aot-compute/`](./aot-compute/)

Typed single-file worker with `async`/`await` computation and route branching compiled directly to native machine code (`mode=aot`). Pass `--emit-ll` to keep the generated LLVM IR alongside the `.jam` image.

```sh
jam build examples/aot-compute/worker.ts -o examples/aot-compute/worker.jam --emit-ll
jam serve examples/aot-compute/worker.jam --port 8787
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
jam build examples/web-api/api.ts -o examples/web-api/api.jam
jam serve examples/web-api/api.jam --port 8787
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

Bundles ESM TypeScript modules (`math.ts`) and JSON imports (`config.json`) into a single verified `.jam` artifact, and demonstrates `jam analyze` and `jam verify` (including auditing `package.json` for risky lifecycle scripts).

```sh
jam build examples/multi-file/index.ts -o examples/multi-file/pricing.jam
jam analyze examples/multi-file/index.ts
jam verify examples/multi-file/pricing.jam
jam verify examples/multi-file/package.json
jam serve examples/multi-file/pricing.jam --port 8787
```

```sh
curl "http://127.0.0.1:8787/quote?amount=25"
# {"service":"pricing","amount":25,"total":27}
```
