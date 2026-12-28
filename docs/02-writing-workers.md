# 2. Writing Workers

This chapter covers the `fetch` handler contract, reading request data, constructing responses, writing ahead-of-time-friendly TypeScript, and organizing multi-file projects.

## The `fetch` Entrypoint

Every `jam` worker exports a default object with a `fetch(req)` method that returns a `Response` (or `Promise<Response>`):

```ts
export default {
  async fetch(req: Request): Promise<Response> {
    return new Response("Hello from jam!");
  },
};
```

## Inspecting Requests

Inside `fetch(req)`, the incoming request object provides:

- `req.method` — HTTP method string (for example `"GET"` or `"POST"`).
- `req.url` — Request target path and query string (for example `"/greet?name=Ada"`).
- `req.body` — Request body content as a string.

To parse pathnames and query parameters cleanly, pass `req.url` to the built-in `URL` constructor with a base origin:

```ts
export default {
  async fetch(req: Request): Promise<Response> {
    const url = new URL(req.url, "http://localhost");

    if (url.pathname === "/greet") {
      const name = url.searchParams.get("name") ?? "world";
      return new Response(`Hello, ${name}!`);
    }

    if (req.method === "POST" && url.pathname === "/echo") {
      const bytes = new TextEncoder().encode(req.body);
      return new Response(
        JSON.stringify({ bytes: bytes.byteLength, body: req.body }),
        {
          status: 200,
          headers: { "content-type": "application/json; charset=utf-8" },
        },
      );
    }

    return new Response("Not Found", { status: 404 });
  },
};
```

## Returning Responses

Construct responses with `new Response(body, init)`:

```ts
return new Response(JSON.stringify({ ok: true }), {
  status: 200,
  headers: { "content-type": "application/json; charset=utf-8" },
});
```

- `status` defaults to `200` (valid HTTP status codes are `100`–`599`).
- `headers` accepts `"content-type"` (defaults to `"text/plain; charset=utf-8"` when omitted).

> [!NOTE]
> `jam` currently provides a minimal `Response` shim. Full spec-compliant `Headers`, `Request`, `Response`, `Blob`/`File`, and outbound `fetch()` are tracked in [ROADMAP.md](../ROADMAP.md) (Milestone 5).

## Typed `async`/`await` for Pure AOT

Single-file TypeScript workers that use straightforward typed logic compile straight to native machine code via LLVM (`mode=aot`), with zero QuickJS runtime overhead. Here is [`examples/aot-compute/worker.ts`](../examples/aot-compute/worker.ts):

```ts
async function sumTo(n: number): Promise<number> {
  let total = 0;
  let i = 1;
  while (i <= n) {
    total += i;
    i += 1;
  }
  return total;
}

export default {
  async fetch(req: Request): Promise<Response> {
    if (req.url === "/health") {
      return new Response("ok", { status: 200 });
    }
    const total = await sumTo(1000);
    return new Response("{\"url\":\"" + req.url + "\",\"sum\":" + total + "}");
  },
};
```

When a worker uses dynamic JavaScript features, built-in Web APIs like `URL` or `TextEncoder`, or multiple modules, `jam build` automatically compiles it in `hybrid` mode so you never have to opt in or configure a separate compiler target.

## Multi-File Projects

You can split workers across multiple TypeScript/JavaScript ESM modules, CommonJS modules, and `.json` files. `jam build` resolves and bundles the dependency graph into a single `.jam` artifact.

From [`examples/multi-file/`](../examples/multi-file/):

```json
// config.json
{
  "service": "pricing",
  "taxRate": 0.08
}
```

```ts
// math.ts
export function withTax(amount: number, rate: number): number {
  return Math.round(amount * (1 + rate) * 100) / 100;
}
```

```ts
// index.ts
import config from "./config.json";
import { withTax } from "./math";

export default {
  async fetch(req: Request): Promise<Response> {
    const url = new URL(req.url, "http://localhost");
    const amount = Number(url.searchParams.get("amount") ?? "0");
    const total = withTax(amount, config.taxRate);
    return new Response(
      JSON.stringify({ service: config.service, amount, total }),
      { status: 200, headers: { "content-type": "application/json; charset=utf-8" } },
    );
  },
};
```

Build and run it just like a single-file worker:

```sh
jam build examples/multi-file/index.ts -o pricing.jam
jam serve pricing.jam --port 8787
```

---

[← 1. Getting Started](./01-getting-started.md) · [Table of Contents](./README.md) · [3. Building & Packaging →](./03-building-and-packaging.md)
