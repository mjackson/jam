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
- `req.headers` — Incoming request headers supporting `.get(name)` and `.has(name)` (case-insensitive lookup) in both pure AOT and `hybrid` modes.
- `req.body` — Request body content as a string.
- `await req.text()`, `await req.json()`, `await req.arrayBuffer()`, and `req.bodyUsed` — Spec-compliant request body readers (rejecting/throwing `TypeError` on a second read and `SyntaxError` on invalid JSON).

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
- `headers` accepts `"content-type"` (defaults to `"application/json; charset=utf-8"` for string bodies and `"application/octet-stream"` for `ReadableStream` bodies), plus custom and multi-value response headers (such as `"cache-control"` and `"x-gateway"`) serialized end-to-end across HTTP/1.1 in both pure AOT and `hybrid` modes.

## Streaming Responses

You can pass a `ReadableStream` directly to `new Response()` to stream chunked HTTP/1.1 responses such as Server-Sent Events (SSE), and compose transforms with `TextEncoderStream`, `TextDecoderStream`, or `TransformStream`:

```ts
export default {
  async fetch(): Promise<Response> {
    const text = new ReadableStream<string>({
      start(controller) {
        controller.enqueue("data: hello\n\n");
        controller.enqueue("data: world\n\n");
        controller.close();
      },
    });
    return new Response(text.pipeThrough(new TextEncoderStream()), {
      status: 200,
      headers: { "content-type": "text/event-stream" },
    });
  },
};
```

`TextEncoderStream` handles UTF-16 surrogate pairs split across chunks, and `TextDecoderStream` handles multi-byte UTF-8/UTF-16 sequences split across chunks. Passing a locked `ReadableStream` to `new Response()` fails the request without poisoning the worker.

## Outbound `fetch()` and `ctx.waitUntil()`

Workers can call global `fetch(input, init)` to make outbound HTTP/1.1 and HTTPS requests proxied safely through the host process, including streaming request/response bodies (`duplex: "half"`), `data:` URLs, `AbortSignal`, and `redirect` modes (`"follow"`, `"manual"`, `"error"`). Outbound requests to **public internet hosts are allowed by default** (with SSRF protection blocking private, loopback, and cloud-metadata IPs unless opted in). You can disable outbound `fetch()` entirely with `"outbound": false` or restrict hosts with `"allow"`/`"deny"` in `jam.json` (see [Serving Workers](./03-serving-workers.md#outbound-egress-and-custom-ca-certificates)).

The optional third parameter `ctx` provides `ctx.waitUntil(promise)` to run background work (such as logging or webhook delivery) after the HTTP response is sent to the client, bounded by `max_wall_time` (plus a 2 s host shutdown grace period):

```ts
export default {
  async fetch(req: Request, _env: unknown, ctx: { waitUntil(p: Promise<unknown>): void }): Promise<Response> {
    const upstream = await fetch("https://api.example.com/data", {
      signal: AbortSignal.timeout(5000),
    });

    ctx.waitUntil(
      fetch("https://audit.example.com/log", {
        method: "POST",
        body: JSON.stringify({ path: new URL(req.url, "http://localhost").pathname, status: upstream.status }),
      }),
    );

    return new Response(upstream.body, {
      status: upstream.status,
      headers: upstream.headers,
    });
  },
};
```

## Outbound WebSocket, Server-Sent Events, Caching, and Brotli

Outbound `WebSocket` and `EventSource` connections share the same host proxy, SSRF pinning, TLS verification, and `outbound` policy rules as `fetch()`. Inbound server WebSocket upgrades are not supported yet.

```ts
// Outbound WebSocket client
export default {
  async fetch(): Promise<Response> {
    const reply = await new Promise<string>((resolve, reject) => {
      const ws = new WebSocket("wss://echo.example.com/ws");
      ws.addEventListener("open", () => ws.send("ping"));
      ws.addEventListener("message", (ev) => {
        resolve(String(ev.data));
        ws.close(1000, "done");
      });
      ws.addEventListener("error", () => reject(new Error("WebSocket failed")));
    });
    return new Response(reply);
  },
};
```

```ts
// Outbound EventSource (Server-Sent Events) client
export default {
  async fetch(): Promise<Response> {
    const data = await new Promise<string>((resolve, reject) => {
      const es = new EventSource("https://events.example.com/stream");
      es.addEventListener("message", (ev) => {
        resolve(String(ev.data));
        es.close();
      });
      es.addEventListener("error", () => {
        es.close();
        reject(new Error("EventSource failed"));
      });
    });
    return new Response(data);
  },
};
```

`caches` provides tenant-scoped, host-backed Cache Storage (`caches.open()`, `match()`, `put()`, `delete()`, `keys()`, `has()`), bounded by `cache.max_bytes` and `cache.max_entries` in `jam.json`:

```ts
export default {
  async fetch(req: Request): Promise<Response> {
    const cache = await caches.open("responses");
    const hit = await cache.match(req);
    if (hit) return hit;

    const res = new Response(JSON.stringify({ cached: true }), {
      headers: { "content-type": "application/json; charset=utf-8" },
    });
    await cache.put(req, res.clone());
    return res;
  },
};
```

`CompressionStream` and `DecompressionStream` support `"gzip"`, `"deflate"`, `"deflate-raw"`, and `"brotli"`:

```ts
export default {
  async fetch(): Promise<Response> {
    const input = new Blob(["Hello from Brotli compression!"]);
    const compressed = input.stream().pipeThrough(new CompressionStream("brotli"));
    return new Response(compressed, {
      headers: { "content-encoding": "br", "content-type": "text/plain; charset=utf-8" },
    });
  },
};
```

## Worker Globals, Error Handling, and Timing

Workers run inside a standard `DedicatedWorkerGlobalScope` (inheriting from `WorkerGlobalScope` and `EventTarget`), exposing `self`, `isSecureContext` (`true`), `origin` (`"null"`), and a minimal WinterTC `navigator` (`navigator.userAgent === "Jam"`).

- **Global errors and unhandled rejections:** Listen for `error`, `unhandledrejection`, and `rejectionhandled` via `self.addEventListener(...)` or the global `self.onerror` / `self.onunhandledrejection` / `self.onrejectionhandled` handlers, or emit an `ErrorEvent` explicitly with `reportError(err)`.
- **Channel messaging and transferables:** Use `MessageChannel` / `MessagePort` for decoupled async messaging within a worker, and transfer `ArrayBuffer`, `MessagePort`, `ReadableStream`, `WritableStream`, or `TransformStream` instances via `structuredClone(value, { transfer })` or `port.postMessage(value, transfer)`.
- **Performance timing:** Record custom spans with `performance.mark()` and `performance.measure()`, query entries via `performance.getEntries()` / `getEntriesByType()` / `getEntriesByName()`, or subscribe asynchronously with `PerformanceObserver`.

See [Appendix A: Web API Compatibility](./appendix-a-web-apis.md) for the complete compatibility matrix.

## Dates, Time Zones, and Internationalization (`Temporal` & `Intl`)

Workers include built-in `Temporal` and `Intl` APIs backed by embedded IANA `tzdata2026f` time zone data (598 zones, 343 canonical) and Unicode CLDR `46.0.0` / UCD & UCA `16.0.0` tables (40 locales with BCP 47 fallback), requiring zero runtime filesystem access. For determinism and isolation, workers default to `"UTC"` and `Temporal.Now` reads Jam's coarsened wall clock.

```ts
export default {
  async fetch(req: Request): Promise<Response> {
    const url = new URL(req.url, "http://localhost");
    const tz = url.searchParams.get("tz") ?? "America/New_York";
    const locale = url.searchParams.get("locale") ?? "en-US";

    const instant = Temporal.Now.instant();
    const local = instant.toZonedDateTimeISO(tz);
    const amount = new Intl.NumberFormat(locale, {
      style: "currency",
      currency: "USD",
    }).format(1234.5);

    return Response.json({
      utc: instant.toString(),
      local: local.toLocaleString(locale, { dateStyle: "medium", timeStyle: "short" }),
      amount,
    });
  },
};
```

## Worker Dialect, Frozen Built-ins, and Ephemeral Request State

Jam runs workers under a strict, closed-world edge-worker JavaScript model designed for fast ahead-of-time compilation, strong isolation, and predictable `O(1)` per-request memory cleanup:

- **Strict closed-world ESM only:** `eval`, `new Function`, and `with` are disallowed and rejected at build time.
- **Frozen built-in prototypes at startup:** Standard built-in prototypes and intrinsic namespaces (`Object.prototype`, `Array.prototype`, `String.prototype`, `Number.prototype`, `Boolean.prototype`, `Function.prototype`, `TypedArray.prototype`, `DataView.prototype`, `Map.prototype`, `Set.prototype`, `Promise.prototype`, `RegExp.prototype`, `Error.prototype`, `Math`, and `JSON`) are frozen before user requests execute. Attempts to monkey-patch standard intrinsics or call `Object.setPrototypeOf` on built-ins throw a `TypeError`.
- **Immutable startup heap & ephemeral request state:** Module initialization (for example `const app = new Hono()`, Zod schemas, lookup tables, and compiled regexes) runs once at startup into an immutable, Copy-on-Write-shared post-init heap. All request-time allocations live in a per-request bump arena (`JamArena`) reset in `O(1)` when the request and `ctx.waitUntil()` complete. Between requests, mutable module bindings and dirty startup fields (such as `RegExp.lastIndex`) are reset to their post-init snapshot. Do not rely on mutable globals persisting across requests — use `caches` or external storage instead.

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

When a worker stays within typed AOT-supported TypeScript, `jam` compiles it directly to `mode=aot` (including static multi-file `.ts`/`.tsx` ES module graphs). In addition to typed arithmetic, `if`/`else`, `while`, and `async`/`await`, pure AOT now supports:

- `interface` named shapes, inline object literals, closed-world discriminated unions (with narrowing across `if (x.ok)`, `typeof`, and `switch (x.kind)`), and gradual `any` unboxing on guarded fast paths,
- sealed single-inheritance classes (`extends`, `super(...)`, `super.method()`, `instanceof`, `get`/`set` accessors, default parameter values, and class-id `switch` dispatch),
- lexical inline closures for immediate array higher-order methods and defunctionalized first-class closures with read-only value captures (for middleware and route handler tables),
- typed `number[]` and `string[]` arrays (`.length`, indexing, `.push`, `for..of`),
- `for` (including omitted clauses), `for..of`, `switch` (numeric and string with fallthrough), `break`/`continue`, `++`/`--`, compound assignments, `?:`, short-circuit `&&`/`||`, and native 32-bit bitwise/loop arithmetic (`&`, `|`, `^`, `<<`, `>>`, `>>>`, `~`),
- fused multi-part template literals and core string methods with exact UTF-16 code-unit semantics for non-ASCII and surrogate pairs (`.length`, `.indexOf`, `.startsWith`, `.endsWith`, `.includes`, `.slice`, `.trim`, `.toLowerCase`, `.toUpperCase`, `.split`), including full Unicode case folding tables matching QuickJS-NG (`café` → `CAFÉ`, `αβγ` → `ΑΒΓ`, `ß` → `SS`),
- single-buffer `O(n)` `JSON.stringify()` (escaping quotes/control characters with 64-bit SWAR fast scanning, `NaN`/`Infinity` as `null`, nested objects and arrays),
- `Math.round`/`floor`/`ceil`/`trunc`/`abs`/`min`/`max`, `Date.now()`, `performance.now()`, `crypto.randomUUID()`, `await crypto.subtle.digest("SHA-256" | "SHA-384" | "SHA-512", data)`,
- `new URL(input, base?)`, `u.pathname`, `u.search`, `u.searchParams.get(key) ?? fallback`, `btoa()`, `atob()`, `Number()`, `String()`, `req.method`, `req.url`, `req.headers.get(name)` / `.has(name)`, `req.body`, `await req.text()` / `.json()` / `.arrayBuffer()` (`req.bodyUsed`), outbound `await fetch(url, init?)` (with `res.status`, `res.ok`, `res.headers.get()`, `await res.text()`, `await res.json()`), and multi-header `new Response(body, { status, headers })`,
- static `.json` object/array imports, `import * as ns from "./mod"`, and `export default <ident>` / `{ fetch: fn }` entry forms in multi-file pure-AOT bundles.

Every TypeScript, TSX, JavaScript, JSX, ESM, CommonJS, and JSON worker compiles natively to `mode=aot` through Jam's single whole-program AOT compiler pipeline, with zero subset bailouts. Strong TypeScript types, `interface` shapes, closed-world discriminated unions, sealed classes, and typed arrays let the compiler specialize arithmetic, property loads, closure calls, collections, and async frames to unboxed native code. Dynamic JavaScript features run on the per-request `JamArena` runtime with inline caches, using QuickJS-NG only as a cold interop layer for unported built-ins. Use `jam build <worker.ts> --explain-aot` to inspect static property access, unboxing, and devirtualization ratios alongside per-site fallback hints.

You can also inspect [`examples/multi-file/`](../examples/multi-file/) and [`tools/aot_conformance/workers/edge_gateway/`](../tools/aot_conformance/workers/edge_gateway/) (which combines static JSON config, `Authorization` header lookup, `crypto.subtle.digest("SHA-256", ...)`, `await req.json()`, outbound `await fetch()`, and multi-header responses — all in pure `mode=aot`).

## Multi-File Projects

You can split workers across multiple TypeScript/JavaScript ESM modules, CommonJS modules, and `.json` files. `jam` resolves and bundles the dependency graph automatically when serving or building.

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

Run it directly just like a single-file worker:

```sh
jam serve examples/multi-file/index.ts --port 8787
```

---

[← 1. Getting Started](./01-getting-started.md) · [Table of Contents](./README.md) · [3. Serving Workers →](./03-serving-workers.md)
