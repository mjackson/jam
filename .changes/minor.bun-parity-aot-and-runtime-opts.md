BREAKING CHANGE: Upgrade the worker artifact ABI from v5 to v6 with a 560-byte `JamRequestCtx` layout carrying hoisted runtime pointers and 72-byte 4-way non-patching polymorphic inline cache slots (`JamIcSlot`). Deployments serving prebuilt `.jam` artifacts compiled with ABI v5 or earlier must rebuild them with `jam build <worker.ts> -o <worker.jam>` before upgrading.

Jam improves AOT throughput and HTTP latency across compute, Web API, and JSON routing workers through 0-await `async` synchronous Promise fast paths, ES5 constructor shape inference, entry guard hoisting, guarded fast array operations and higher-order loops, arena-backed non-escaping `URL`/`Headers`/`Response`/`Map`/`Set` allocations, self-tail-call recursion lowered to loops, 4-way polymorphic inline caches, and shared Blood Web API kernels (`packages/web/src/`) behind thin precompiled TypeScript facades.

```sh
jam build worker.ts -o worker.jam
```

On Linux, synchronous HTTP requests and replies now carry wire headers over the per-worker shared-memory fast path instead of falling back to Unix domain sockets: request headers (`req_hdrs_len`) share the `16384`-byte `JAM_SHM_REQ_CAP` budget with method, target, and body, while response headers (`res_hdrs_len`) can reach the full `16384`-byte limit inside the `45056`-byte `JAM_SHM_RES_CAP` budget. Differential AOT conformance expands to 145 pure-AOT cases.
