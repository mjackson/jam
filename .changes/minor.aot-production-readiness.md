BREAKING CHANGE: Upgrade the worker artifact ABI from v3 to v4 to carry opaque flat wire headers and outbound `fetch()` outbox records. Deployments serving prebuilt `.jam` artifacts compiled with ABI v3 must rebuild them with `jam build <worker.ts> -o <worker.jam>` before upgrading.

Jam's AOT compiler now defaults `jam serve <worker.ts|worker.js>` source compilation to `-O1` for faster local iteration (pass `--release` for `-O3`) and adds `--dev`, `--release`, `--opt <0|1|2|3|z>`, and `--explain-aot` to `jam build` (which continues to default to `-O3`).

```sh
jam build examples/web-api/api.ts --explain-aot -o api.jam
jam build worker.ts --dev -o worker.jam
```

Pure native `mode=aot` expands to full Unicode `.toUpperCase()` / `.toLowerCase()` case folding matching QuickJS-NG, static `.json` object and array imports, `import * as ns`, `export default <ident>` / `{ fetch: fn }` entry forms (promoting `examples/multi-file/index.ts` and the new `edge_gateway` acceptance worker to pure AOT), incoming `req.headers.get()` / `.has()`, multi-header `new Response(body, { status, headers })`, `await req.text()` / `.json()` / `.arrayBuffer()` with `req.bodyUsed` double-read errors, `await crypto.subtle.digest("SHA-256" | "SHA-384" | "SHA-512", data)`, and outbound `await fetch(url, init?)` over host-enforced egress policies. In `hybrid` mode, typed `fetch(req)` handlers can invoke plain synchronous fallback helpers directly through QuickJS-NG while keeping framework-dominated workers like Hono cleanly in `hybrid`.

Pure-AOT artifacts now record whether a worker inspects `req.headers` so workers that do not read request headers remain on the shared-memory fast path even when clients send standard headers like `User-Agent` or `Accept`, and the host defers creating outbound TLS contexts until the first HTTPS request when no custom CA certificates are configured so idle and non-HTTPS deployments avoid loading the system CA bundle on startup.

Differential conformance expands to 138 cases (133 pure AOT) with 500/500 Unicode fuzz trials passing and end-to-end TCP parity verified for `req.headers`, multi-header responses, outbound `await fetch()`, and the multi-file pure-AOT `edge_gateway` worker.

