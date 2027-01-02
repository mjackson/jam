# Changelog

## v0.12.0

### Minor Changes

- BREAKING CHANGE: Upgrade the worker artifact ABI from v6 to v7 to add profile-guided optimization counters (`JamPgoSite`, `32B`) and expand `JamRequestCtx` to `592B`. Deployments serving prebuilt `.jam` artifacts compiled with ABI v6 or earlier must rebuild them with `jam build <worker.ts> -o <worker.jam>` before upgrading. ([650efd9](https://github.com/mjackson/jam/commit/650efd962d2fc43491e00c7b188d63a99df8f868))

  Jam's AOT compiler now runs an 11-pass optimization pipeline adding Cytron/SSA local-slot promotion (`mem2reg`), Tier-1 scalar replacement (`sra`), and shape-specialized codecs (`codecs`) alongside interprocedural polymorphic shape ranges, direct-offset field loads and stores with transition guards, request-arena bump allocation for non-escaping objects and arrays, `for..of` iterator elimination, compiled `.rodata` `RegExp` matchers, and fused string builders.

  `jam build` now supports `--pgo-capture` to emit conditional-branch counter instrumentation (`PGO_SITE_KIND_BRANCH`, `JamPgoSite` `32B`) into the compiled artifact (automatic runtime profile allocation and export in `jam serve` is not yet wired), and `--pgo <profile.json>` to attach LLVM `!prof` `branch_weights` metadata on conditional branches from validated profile entries as guarded hints without weakening runtime guards. The two flags are mutually exclusive.

  ```sh
  jam build worker.ts --pgo-capture -o worker-pgo.jam
  jam build worker.ts --pgo profile.json -o worker.jam
  ```

  Differential AOT conformance expands from 146 to 153 pure-AOT cases covering `mem2reg` loop phis and mid-loop `try`/`catch`/`finally`, unboxed `i32` overflow and `-0.0`/`NaN` semantics, interprocedural polymorphic shape ranges, direct-offset field transitions (`delete`, getters/setters, prototype shadowing, reordered literals, frozen properties), scalar replacement and arena escape through `throw`, shape-specialized `JSON.stringify` edge cases, compiled `RegExp` matchers, and fused string builders.

- BREAKING CHANGE: Upgrade the worker artifact ABI from v3 to v4 to carry opaque flat wire headers and outbound `fetch()` outbox records. Deployments serving prebuilt `.jam` artifacts compiled with ABI v3 must rebuild them with `jam build <worker.ts> -o <worker.jam>` before upgrading. ([4c92587](https://github.com/mjackson/jam/commit/4c92587ae59e849c8b422fd6b7a048a8a903abbd))

  Jam's AOT compiler now defaults `jam serve <worker.ts|worker.js>` source compilation to `-O1` for faster local iteration (pass `--release` for `-O3`) and adds `--dev`, `--release`, `--opt <0|1|2|3|z>`, and `--explain-aot` to `jam build` (which continues to default to `-O3`).

  ```sh
  jam build examples/web-api/api.ts --explain-aot -o api.jam
  jam build worker.ts --dev -o worker.jam
  ```

  Pure native `mode=aot` expands to full Unicode `.toUpperCase()` / `.toLowerCase()` case folding matching QuickJS-NG, static `.json` object and array imports, `import * as ns`, `export default <ident>` / `{ fetch: fn }` entry forms (promoting `examples/multi-file/index.ts` and the new `edge_gateway` acceptance worker to pure AOT), incoming `req.headers.get()` / `.has()`, multi-header `new Response(body, { status, headers })`, `await req.text()` / `.json()` / `.arrayBuffer()` with `req.bodyUsed` double-read errors, `await crypto.subtle.digest("SHA-256" | "SHA-384" | "SHA-512", data)`, and outbound `await fetch(url, init?)` over host-enforced egress policies. In `hybrid` mode, typed `fetch(req)` handlers can invoke plain synchronous fallback helpers directly through QuickJS-NG while keeping framework-dominated workers like Hono cleanly in `hybrid`.

  Pure-AOT artifacts now record whether a worker inspects `req.headers` so workers that do not read request headers remain on the shared-memory fast path even when clients send standard headers like `User-Agent` or `Accept`, and the host defers creating outbound TLS contexts until the first HTTPS request when no custom CA certificates are configured so idle and non-HTTPS deployments avoid loading the system CA bundle on startup.

  Differential conformance expands to 138 cases (133 pure AOT) with 500/500 Unicode fuzz trials passing and end-to-end TCP parity verified for `req.headers`, multi-header responses, outbound `await fetch()`, and the multi-file pure-AOT `edge_gateway` worker.

- BREAKING CHANGE: Upgrade the worker artifact ABI from v4 to v5 and switch to canonical 48-bit pointer 64-bit NaN-boxing for compiled JS values. Deployments serving prebuilt `.jam` artifacts compiled with ABI v4 or earlier must rebuild them with `jam build <worker.ts> -o <worker.jam>` before upgrading. ([094d1a4](https://github.com/mjackson/jam/commit/094d1a4432aea01ad50893ae53761f4cee3dc5b2))

  Jam now compiles all TypeScript, TSX, JavaScript, JSX, ESM, CommonJS, and JSON workers through a single whole-program AOT compiler pipeline (`mode=aot`) with zero subset bailouts, replacing the previous split `aot`/`hybrid` compiler. Whole-program semantic analysis, interprocedural summaries, escape analysis, and modular optimization passes specialize proven scalars, static shape field loads, closure calls, typed collections, loop versions, and async frames while compiling dynamic JavaScript through non-patching inline caches backed by QuickJS-NG.

  ```sh
  jam build worker.ts --explain-aot -o worker.jam
  ```

  The `jam build --explain-aot` command now prints static property access, unboxable operation, and devirtualized call percentages, allocation escape tiers, and per-site fallback hints to help tune hot worker paths. Build times for iterative local development are accelerated by content-addressed object caching under `.cache/jam-aot-obj/` and parallel LLVM IR emission.

- BREAKING CHANGE: Upgrade the worker artifact ABI from v5 to v6 with a 560-byte `JamRequestCtx` layout carrying hoisted runtime pointers and 72-byte 4-way non-patching polymorphic inline cache slots (`JamIcSlot`). Deployments serving prebuilt `.jam` artifacts compiled with ABI v5 or earlier must rebuild them with `jam build <worker.ts> -o <worker.jam>` before upgrading. ([746f70d](https://github.com/mjackson/jam/commit/746f70dc182ce5c47140fed0a4866fb9b1e7c7f1))

  Jam improves AOT throughput and HTTP latency across compute, Web API, and JSON routing workers through 0-await `async` synchronous Promise fast paths, ES5 constructor shape inference, entry guard hoisting, guarded fast array operations and higher-order loops, arena-backed non-escaping `URL`/`Headers`/`Response`/`Map`/`Set` allocations, self-tail-call recursion lowered to loops, 4-way polymorphic inline caches, and shared Blood Web API kernels (`packages/web/src/`) behind thin precompiled TypeScript facades.

  ```sh
  jam build worker.ts -o worker.jam
  ```

  On Linux, synchronous HTTP requests and replies now carry wire headers over the per-worker shared-memory fast path instead of falling back to Unix domain sockets: request headers (`req_hdrs_len`) share the `16384`-byte `JAM_SHM_REQ_CAP` budget with method, target, and body, while response headers (`res_hdrs_len`) can reach the full `16384`-byte limit inside the `45056`-byte `JAM_SHM_RES_CAP` budget. Differential AOT conformance expands to 145 pure-AOT cases.

- BREAKING CHANGE: Reset built-in Web APIs and deferred `node:*` built-in modules to focus on a clean precompiled TypeScript and Blood Web Standards layer alongside the AOT compiler. Baseline globals (`DOMException`, `atob`/`btoa`, `TextEncoder`, minimal UTF-8 `TextDecoder`, `URL`/`URLSearchParams`, `Response`, `crypto.randomUUID`/`getRandomValues`, `performance.now`, `setTimeout`/`clearTimeout`/`setInterval`/`clearInterval`/`queueMicrotask`, and `console`) are provided while remaining Web APIs (`EventTarget`, `AbortController`, `structuredClone`, `SubtleCrypto`, WHATWG Streams, full `Headers`/`Request`/`Response`/`FormData`) are rebuilt. ([#73](https://github.com/mjackson/jam/pull/73))

- BREAKING CHANGE: Switch workers to a single active inbound HTTP request per worker process, remove `max_concurrent_requests` from `jam.json` and `--max-concurrent-requests` from `jam serve`, and add startup host/cgroup capacity auto-sizing (up to 4,096 workers and 16,384 connections), Linux FD-table prewarming, an `O(1)` duplicate-first LRU pool with a bounded FIFO checkout waiter queue, an optional pre-forked unassigned spare process, and automatic Linux `SO_REUSEPORT` multi-reactor sharding. ([#52](https://github.com/mjackson/jam/pull/52))

- Jam's AOT LLVM compiler now lowers fixed-shape TypeScript classes (fields, parameter properties, constructors, instance and static methods, and `this`), typed struct arrays (`Array<T>`) with `join()`, `do..while` loops, lexical inline closures and captures with array higher-order methods (`map`, `filter`, `reduce`, `forEach`, `some`, `every`), and `try`/`catch`/`finally` with catch-proof timeout guards. Differential conformance expands from 55 to 63 cases (57 pure AOT). ([#80](https://github.com/mjackson/jam/pull/80))

- Expand pure-AOT compilation (`mode=aot`) to cover TypeScript interfaces and arena-allocated objects, typed `number[]`/`string[]` arrays, `for`/`for..of`/`switch`/`break`/`continue`, `++`/`--`, compound assignments, ternaries, short-circuit `&&`/`||`, bitwise operators, `Math.round`/`floor`/`ceil`/`trunc`/`abs`/`min`/`max`, `Date.now()`, `performance.now()`, template literals, core `String` methods (`.length`, `.indexOf`, `.startsWith`, `.endsWith`, `.includes`, `.slice`, `.trim`, `.toLowerCase`, `.toUpperCase`, `.split`), `new URL()` with `searchParams.get() ?? fallback`, `btoa()`/`atob()`, `Number()`, `String()`, `req.body`, `Response` `content-type` headers, and recursive `JSON.stringify()`, while also compiling multi-type (`number`/`string`/`boolean`) guarded native helper thunks in hybrid mode. ([#70](https://github.com/mjackson/jam/pull/70))

  ```ts
  interface Summary {
    role: string;
    tags: string[];
    total: number;
  }

  export default {
    async fetch(req: Request): Promise<Response> {
      const u = new URL(req.url, "http://localhost");
      const role = u.searchParams.get("role") ?? "guest";
      const tags = u.pathname.split("/").slice(1);
      const out: Summary = { role, tags, total: tags.length };
      return new Response(JSON.stringify(out), {
        status: 200,
        headers: { "content-type": "application/json; charset=utf-8" },
      });
    },
  };
  ```

- Jam's AOT LLVM compiler now supports object and array destructuring defaults with lazy evaluation and non-shadowing semantics, Array.prototype.find with nullish coalescing and undefined equality checks, Array.prototype.flatMap over typed arrays, and native arena-backed Map and Set collections with insertion-order preservation, SameValueZero equality, negative-zero key canonicalization, live-mutation-safe for-of iteration, forEach, and internal-field isolation. It also adds eight differential conformance cases and raises the AOT conformance floors to 83 total cases and 77 pure AOT cases. ([#85](https://github.com/mjackson/jam/pull/85))

- Jam's AOT LLVM compiler now lowers boolean arrays natively with compact byte storage, boolean equality comparisons, object and array destructuring in declarations and for-of loops, stable in-place Array.sort and Uint8Array.sort, String.prototype.repeat and concat, Object.is, Object.assign on known-shape objects, Array.isArray, and standard Number and Math constants. It also adds six differential conformance cases and raises the AOT conformance floors to 75 total cases and 69 pure AOT cases. ([#84](https://github.com/mjackson/jam/pull/84))

- Jam's ahead-of-time compiler and runtime now deliver major real-world framework and pure-CPU speedups while keeping worker isolation, memory safety, and cold-start density intact. ([7be9abe](https://github.com/mjackson/jam/commit/7be9abe60b4da589c4c83ca30d2cc00d5388dc96))

  Counted loops over dynamic limits narrow to native 32-bit integers under guarded preheaders, homogeneous local arrays propagate shape hints across element loads, straight-line shape guards coalesce across pure arithmetic and `Math.*` calls, and string equality, `JS_CLASS_AOT_CELL` closure cell access, `Array.prototype.push`, `globalThis` property lookups, and linearized rope string `charCodeAt`/`charAt` run on compact inline or zero-frame fast paths. Subclassing non-`Array` classes no longer invalidates runtime prototype-epoch optimizations, `Map`/`Set`/`DataView` method calls with initialized local or `this` arguments dispatch directly through the IC bridge, and `jam build --pgo-capture` / `jam serve --pgo-out <profile.json>` / `jam build --pgo <profile.json>` now support end-to-end profile-guided optimization without granting workers filesystem access.

  ```sh
  jam build worker.ts -o worker.cap.jam --pgo-capture
  jam serve worker.cap.jam --port 8787 --pgo-out worker.pgo.json
  jam build worker.ts -o worker.jam --pgo worker.pgo.json
  ```

  On isolated Linux `ccx33` (AMD EPYC-Milan, 6 pairs vs. pinned Bun 1.5.0 AOT), `zod` HTTP throughput climbed +47.8% (1w, 25,550 to 37,715 req/s) and +40.5% (6w, 53,310 to 74,264 req/s), `preact_ssr` climbed +9.2% (1w) and +8.9% (6w, 65,324 req/s), `scoring` reached 92,850 req/s (6w, 0.76x Bun), `router_json` reached 82,551 req/s (6w, 0.68x Bun), and `rw_preact` improved 2.11x (29.8 ms to 14.1 ms) while `numeric_loop` reached 0.400 ms (0.76x Bun) and `hello`/`compute` 6w beat Bun 1.5.0 AOT at 1.08x.

- Modularize the AOT IR lowering module into focused sibling modules under `packages/compiler/src/ir/` and add first-class nullable and optional types (`T | null | undefined`), TypeScript `type` aliases, optional object and class properties, optional chaining (`?.`), sound `if` narrowing, unified nullable returns for `URLSearchParams.get`, `Map.get`, and `Array.find`, `typeof` on nullable values, `NaN`-safe truthiness, `Int32Array`, `Float64Array`, `DataView`, `for..in` over typed structs, `for..of` over UTF-8 strings and typed arrays, boolean `switch` statements with block-scoped clauses, `Promise.all`, `Promise.resolve`, `Promise.reject`, and async exception propagation across `try`/`catch`/`finally`. ([#91](https://github.com/mjackson/jam/pull/91))

- Jam's AOT compiler now lowers workers through a typed SSA HIR pipeline with optimization passes, expanding pure native `mode=aot` support to static multi-file `.ts`/`.tsx` ES module graphs, closed-world discriminated unions with control-flow narrowing, sealed single-inheritance classes (`extends`, `super`, `instanceof`, `get`/`set` accessors, default parameters, and class-id `switch` dispatch), defunctionalized first-class closures with read-only captures, gradual `any` unboxing, native 32-bit loop and bitwise arithmetic, fused multi-part template literals, and exact UTF-16 code-unit string parity for non-ASCII and surrogate pairs. ([2ac7bed](https://github.com/mjackson/jam/commit/2ac7bed799ada153d8987a2ff67270a95e822984))

  ```ts
  type Result = { ok: true; value: number } | { ok: false; error: string };
  const format = (r: Result): string => (r.ok ? `ok:${r.value}` : `err:${r.error}`);
  ```

  Runtime and build efficiency also improve across `JSON.stringify()` (now single-buffer `O(n)` with 64-bit SWAR escaping and direct arena writes), zero-await `async` handlers (stack fast path with no arena frame allocation), leaf shadow-stack elision, hoisted loop preemption with counted-loop strip-mining, stack allocation for non-escaping structs, hot/cold `.text` page packing, and content-addressed `.cache/jam-nm-cache/` caching for unchanged `node_modules/` dependencies. Hybrid mode upgrades to ABI v3 with CFI-safe continuation IDs, private lexical thunk closures that fall back cleanly to JavaScript on type mismatch without touching `globalThis`, and properly uncatchable timeout propagation. Differential conformance expands to 133 cases (128 pure AOT) alongside a deterministic 3-way differential fuzzer (`QuickJS` vs. `-O1` vs. `-O3`).

- The AOT LLVM compiler now lowers `JSON.parse` (into typed shapes, constant-literal inferred shapes, and validated dynamic `JsonVal`), lone-surrogate-safe `JSON.stringify`, exact ECMA-262 shortest `Number.toString()` formatting, and exact IEEE-754 rounding for >53-bit hex, binary, and octal numeric literals through pure-Blood runtime ops. ([#97](https://github.com/mjackson/jam/pull/97))

  Direct Blood-backed AOT fast paths are added for `Headers` (construction, `get`, `set`, `append`, `has`, `delete`, and HTTP token/value validation), `Request` (in-worker construction with WHATWG method normalization and `await` `text()`/`json()`/`arrayBuffer()`), `Response` (status range validation, `statusText`, `ok`, `headers`, `Response.redirect`, and `await` `text()`/`json()`), full `URL` getters and `toString()`, `URLSearchParams` mutations (`set`, `append`, `delete`, `toString`, binary-safe `getAll`), `TextDecoder` (canonical labels, `fatal`, `ignoreBOM`, `decode`), `crypto.getRandomValues` for `Int32Array`, and value-returning same-typed logical `&&` and `||`.

- Jam's AOT LLVM compiler now isolates dead dynamic helpers during reachability analysis, emits per-function hybrid AOT thunks with transitive class and helper closures, fixed-point pruning, uncaught-throw safety checks, and per-module internal name mangling, and raises the hybrid thunk parameter limit to eight. It also adds native AOT lowering for Array and Uint8Array slice, indexOf, includes, reverse, concat, findIndex, and fill methods, typed array and known-shape object spread, Object.keys on structs, Number.isNaN, Number.isFinite, Number.isInteger, Number.isSafeInteger, global isNaN and isFinite, and Math.sign, Math.clz32, and Math.imul. ([#82](https://github.com/mjackson/jam/pull/82))

- Added three multi-module bundled worker targets (`router_app`, `schema_api`, and per-function `hybrid_admin`) to `tools/aot_conformance/manifest.json` with bundler tier-analysis support in `jam-aot-conformance` and end-to-end runtime smoke tests in `emit_e2e_tests.blood`. ([#99](https://github.com/mjackson/jam/pull/99))

  Expanded the AOT differential conformance suite from 113 to 122 cases (117 pure AOT) with edge-case tests covering `-0`/`NaN`/`Infinity`/`Object.is` and primitive coercion, nullish coalescing and optional chaining precedence with strict narrowing, nested loops with `break`/`continue` through `finally` and switch fallthrough, duplicate JSON keys and Unicode control escapes, regex flags and `replaceAll`, `Map`/`Set` SameValueZero keys with mutation during iteration and stable `Array.sort`, `Int32Array`/`Float64Array`/`DataView` bounds, endianness, and `Uint8Array` buffer aliasing, Web API round-trips and atomic header validation, and multi-hop async error propagation.

  Added `pkg/verify` property tests for Blood JSON, ECMA-262 number formatting, Latin-1 base64, and regex ops, structural CFG/SSA/bounds invariants on lowered IR modules, and a 1,024-request sequential AOT memory-footprint leak test verified under ASan and UBSan.

- Add native AOT lowering for String depth methods (trimStart, trimEnd, substring, charCodeAt, charAt, lastIndexOf, padStart, padEnd, replace, replaceAll, search, and positional startsWith, endsWith, includes, indexOf) and a validated ASCII RegExp subset backed by a pure-Blood backtracking NFA engine and the generic web_aot_op host ABI slot. ([#88](https://github.com/mjackson/jam/pull/88))

- Jam's AOT LLVM compiler now lowers `Uint8Array`, `TextEncoder`, `crypto.getRandomValues`, `URLSearchParams` constructors and `.has()`, `Response.json`, runtime-computed `Response` status and `content-type` headers, and `async`/`await` over `setTimeout` promises directly to native code without QuickJS-NG fallback. Differential conformance expands from 48 to 55 cases (49 pure AOT) and upgrades `examples/web-api/api.ts` from hybrid to pure AOT. ([#75](https://github.com/mjackson/jam/pull/75))

- Replace the IIFE/CJS bundler with a binder-backed single-file ES module bundler and native QuickJS-NG ES module loader supporting live bindings, top-level await, `export *`, destructured exports, `import.meta.url`, and pnpm workspaces. ([#21](https://github.com/mjackson/jam/pull/21))

  Add `jam inspect <worker.jam> [--json]` for inspecting and verifying `JAM1` artifacts.

- Implement DOM `Event`, `CustomEvent`, `EventTarget`, `AbortController`, and `AbortSignal` (including `AbortSignal.abort`, `AbortSignal.timeout`, `AbortSignal.any`, `throwIfAborted`, `onabort`, `AddEventListenerOptions` `once`/`passive`/`signal`, and global `EventTarget` methods) in precompiled TypeScript under `packages/web/builtins/web/events.ts` with zero C changes. Raises the WPT ratchet from 43 to 56 passing files (6,527 subtests, 0 xfail). ([#78](https://github.com/mjackson/jam/pull/78))

- Implemented the WHATWG Fetch data types (`Headers` with full validation, sorting, guards, and `getSetCookie()`, `Request` with method/mode/credentials/cache/redirect/referrer/referrerPolicy/duplex/signal/body checks and proxied body transfer, and `Response` with null-body status validation, `clone()`, `Response.error()`, `Response.redirect()`, and `Response.json()`), replaced the temporary `Response` stub in `bootstrap.ts`, wired minimal `Headers` and `__jamRawBody` host support in `qjs_adapter.c`, and re-enabled full Layer2+Layer3 E2E testing for `tests/apps/10-hono-router` (10/10 apps passing). All worker-runnable `fetch/api/headers` (8/8), `fetch/api/request` (12/12), `fetch/api/response` (11/11), and `url` (12/12, including `urlencoded-parser.any.js`) WPT suites now pass at 100%. ([#89](https://github.com/mjackson/jam/pull/89))

- Implemented the W3C File API (`Blob` with `size`, `type`, `slice`, `stream`, `textStream`, `text`, `arrayBuffer`, and `bytes`; `File` extending `Blob` with `name` and `lastModified`), WHATWG `FormData` with full WebIDL pair iteration and `Blob`-to-`File` wrapping, `structuredClone` support for `Blob`, `File`, and native `Error` subclasses, and pure-Blood `multipart/form-data` parsing and serialization helpers in `jam_web`. Enabled `JS_WRITE_OBJ_STRIP_DEBUG` when compiling precompiled Web builtin bytecode to shrink bytecode size by 35.9 KB. All worker-runnable `FileAPI` (14/14), `xhr/formdata` (9/9), `urlsearchparams` (11/11), and `webidl` (10/10) WPT suites now pass at 100%. ([#87](https://github.com/mjackson/jam/pull/87))

- Added the unified `kqueue`/`epoll` HTTP/1.1 host event loop with `jam.json` (JSONC) configuration, multi-tenant `Host` and `path_prefix` routing, sticky per-tenant worker pooling with fair eviction and automatic idle shutdown, RFC 7231 `Date` headers, and full `jam serve` CLI flag overrides. ([#18](https://github.com/mjackson/jam/pull/18))

  ```jsonc
  {
    "host": "127.0.0.1",
    "port": 8787,
    "max_memory": "16mb",
    "max_cpu": "50ms",
    "workers": {
      "api": {
        "main": "workers/api.jam",
        "routes": [{ "host": "api.example.com", "path_prefix": "/v1", "strip_prefix": true }]
      }
    }
  }
  ```

- Added `Performance` extending `EventTarget`, the WHATWG `URLPattern` API, and streaming `CompressionStream` and `DecompressionStream` (`gzip`, `deflate`, and `deflate-raw`) backed by a pure-Blood stateless RFC 1950/1951/1952 codec, along with expanded WPT coverage, adversarial primordial-tampering and handle-leak fixtures, and refreshed Web/Node API compatibility docs. ([#92](https://github.com/mjackson/jam/pull/92))

- Initial release of the Blood-first `jam` Workers runtime with prebuilt standalone binaries for `darwin-arm64`, `linux-x64`, and `linux-arm64`, distributed via GitHub Releases and npm (`npx jam`). ([7c58074](https://github.com/mjackson/jam/commit/7c58074ff2d2a61d5ab83b94c0ec484c4f77a155))

  Compile standard TypeScript and JavaScript `fetch` workers into self-contained `.jam` binary images that load directly without a dynamic linker, and run them inside isolated OS worker processes with hybrid QuickJS-NG bytecode fallback for dynamic JavaScript.

  ```sh
  npx jam build worker.ts -o worker.jam
  npx jam serve worker.jam --port 8787
  ```

  Includes native implementations of `URL`, `URLSearchParams`, `TextEncoder`, `TextDecoder`, `atob`, `btoa`, `FormData`, `DOMException`, `Buffer`, and a minimal `Response` implementation.

- Added built-in `Temporal` and `Intl` (ECMA-402) support backed by embedded IANA `tzdata2026f` time zones (598 zones, 343 canonical with POSIX tail rules), 13 algorithmic calendars, and Unicode CLDR `46.0.0` / UCD & UCA `16.0.0` data across 40 locales with BCP 47 fallback, requiring zero runtime filesystem access and locking 6,779 passing Test262 files with 0 expected failures across 30 suites. ([ef61bd6](https://github.com/mjackson/jam/commit/ef61bd6886686918aa3e6721ceb4408e4d97e009))

  `Temporal` includes `Now`, `Instant`, `Duration`, `PlainDate`, `PlainTime`, `PlainDateTime`, `PlainYearMonth`, `PlainMonthDay`, `ZonedDateTime`, and `Date.prototype.toTemporalInstant()`, defaulting workers to `"UTC"` and reading Jam's coarsened wall clock. `Intl` includes `Locale` (with Locale Info methods), `PluralRules`, `Collator`, `Segmenter`, `RelativeTimeFormat`, `ListFormat`, `DisplayNames`, `NumberFormat`, `DateTimeFormat`, `DurationFormat`, `getCanonicalLocales()`, `supportedValuesOf()`, and `.toLocale*` / `.localeCompare()` prototype bridges. Lunisolar calendar tables (`chinese`, `dangi`) and optional external locale packs remain deferred.

  ```ts
  export default {
    async fetch(req: Request): Promise<Response> {
      const url = new URL(req.url, "http://localhost");
      const tz = url.searchParams.get("tz") ?? "America/New_York";
      const locale = url.searchParams.get("locale") ?? "en-US";
      const local = Temporal.Now.instant().toZonedDateTimeISO(tz);
      const amount = new Intl.NumberFormat(locale, {
        style: "currency",
        currency: "USD",
      }).format(1234.5);
      return Response.json({
        local: local.toLocaleString(locale, { dateStyle: "medium", timeStyle: "short" }),
        amount,
      });
    },
  };
  ```

- Enabled unprivileged Linux zero-filesystem lockdown (`CLONE_NEWNS` + `pivot_root` into an empty read-only `tmpfs`) once at worker-launcher startup so every forked worker inherits an empty read-only `/`, zero capabilities, `NO_NEW_PRIVS`, and non-dumpable locking without per-fork namespace creation overhead. ([64ef1de](https://github.com/mjackson/jam/commit/64ef1dee742a240fa8f88949e758aab7a29016bf))

  When a host kernel or container policy blocks unprivileged user or mount namespaces, `jam` logs a single warning to `stderr` at startup and keeps capability drop, `NO_NEW_PRIVS`, `MDWE`, and `seccomp-bpf` enforced while reporting degraded namespace posture. Removed the unused per-worker cgroup attachment helper in favor of shared host cgroup v2 controls combined with per-worker memory, file, CPU, and syscall limits.

- Added automatic worker pool sizing on Linux with cgroup v2. `jam serve` uses kernel memory stalls and reclaim activity to decide when to retire idle workers, keeps workers warm through brief rises in memory use, and gradually restores capacity as pressure eases. Tenants with one worker now bypass the pool scan. ([#33](https://github.com/mjackson/jam/pull/33))

- Added SSRF-safe outbound `fetch()` and `ctx.waitUntil()` for workers, proxied through the host process with OpenSSL 3 TLS 1.2+ verification, DNS/IP pinning, streaming request and response bodies, redirect handling, abort propagation, and per-worker `outbound` and `ca_certs` configuration in `jam.json`. ([4fede9d](https://github.com/mjackson/jam/commit/4fede9db40f97f4142f02c88d4c8b7fcfa83f46d))

  Outbound requests to public internet hosts are allowed by default. Private, loopback, link-local, cloud-metadata, and mapped/NAT64 IP ranges remain blocked unless `allow_private_ips` is explicitly enabled, and you can opt out with `"outbound": false` or `"outbound": { "allow": [] }`, block specific hosts with `deny`, or restrict access with `allow`. `inject_headers` attaches HTTPS-only credentials in the host process so secrets never enter worker memory and are stripped on cross-origin redirects.

  ```jsonc
  {
    "ca_certs": ["certs/internal-ca.pem"],
    "outbound": {
      "allow": ["api.example.com", "*.partner.example.com:443"],
      "deny": ["internal.example.com"],
      "inject_headers": [
        { "host": "api.example.com", "name": "Authorization", "value": "Bearer token" }
      ]
    }
  }
  ```

  ```ts
  export default {
    async fetch(req: Request, _env: unknown, ctx: { waitUntil(p: Promise<unknown>): void }): Promise<Response> {
      const res = await fetch("https://api.example.com/data", { signal: AbortSignal.timeout(5000) });
      ctx.waitUntil(fetch("https://api.example.com/audit", { method: "POST", body: req.url }));
      return new Response(res.body, { status: res.status, headers: res.headers });
    },
  };
  ```

- Run TypeScript and JavaScript worker files directly with `jam serve` without a separate build step. Supported source extensions (`.ts`, `.tsx`, `.mts`, `.cts`, `.js`, `.jsx`, `.mjs`, and `.cjs`) are bundled, audited, compiled, and verified automatically into a temporary `.jam` image that is removed once loaded into the isolated worker process. `--port` can now appear before or after the worker path. Pre-building reusable artifacts with `jam build` and serving `.jam` files with no external toolchain remains available for production deployments. ([#17](https://github.com/mjackson/jam/pull/17))

  ```sh
  jam serve worker.ts --port 8787
  jam serve worker.js --port 8787
  ```

- Added outbound `WebSocket` and `EventSource` clients, tenant-scoped `Cache` and `CacheStorage` (`caches`), Brotli support in `CompressionStream` and `DecompressionStream`, and WebCrypto Level 2 algorithms (`Argon2d`, `Argon2i`, `Argon2id`, `ChaCha20-Poly1305`, `SHA3-256`, `SHA3-384`, `SHA3-512`, `cSHAKE128`, `cSHAKE256`, `KMAC128`, `KMAC256`, `Ed448`, `X448`, `"raw-public"`/`"raw-secret"`/`"raw-seed"` key formats, `getPublicKey()`, and `SubtleCrypto.supports()`). ([8d812be](https://github.com/mjackson/jam/commit/8d812bead0a73030fc93a5df3f52cca87eb946cc))

  Outbound `WebSocket` (`ws:`/`wss:`) and `EventSource` share the host proxy's SSRF pinning, TLS verification, and `outbound` policy rules, with `EventSource` supporting `Last-Event-ID` reconnection and retry timing. Configure per-tenant limits in `jam.json` using `outbound.max_websockets` (default `16`, range `1`–`256`) and `cache: { max_bytes, max_entries } | false` (default `16mb` / `2048` entries, max `256mb` / `65536`).

  ```jsonc
  {
    "cache": { "max_bytes": "16mb", "max_entries": 2048 },
    "outbound": { "max_websockets": 16 }
  }
  ```

  ```ts
  const cache = await caches.open("api");
  const compressed = new Blob(["hello"]).stream().pipeThrough(new CompressionStream("brotli"));
  const ok = SubtleCrypto.supports("digest", "SHA3-256");
  ```

- Jam now decodes HTTP/1.1 `Transfer-Encoding: chunked` request bodies incrementally on the host, accepts request uploads larger than 64 KiB up to the worker request-body limit with TCP-to-IPC backpressure, and accelerates HTTP/1.1 header scanning with SIMD. The host IPC layer also uses `writev` for zero-copy framed writes and includes the host-side chunked response streaming and backpressure substrate needed for upcoming `ReadableStream` and SSE support. ([#61](https://github.com/mjackson/jam/pull/61))

  ```sh
  curl -H "Transfer-Encoding: chunked" --data-binary @large-payload.bin http://127.0.0.1:8787/upload
  ```

- Implemented the WHATWG Streams Standard (`ReadableStream`, `ReadableStreamDefaultReader`, `ReadableStreamBYOBReader`, `ReadableStreamDefaultController`, `ReadableByteStreamController`, `ReadableStreamBYOBRequest`, `WritableStream`, `WritableStreamDefaultWriter`, `WritableStreamDefaultController`, `TransformStream`, `TransformStreamDefaultController`, `ByteLengthQueuingStrategy`, `CountQueuingStrategy`) and Encoding Streams (`TextEncoderStream`, `TextDecoderStream`) in pure precompiled TypeScript over captured primordials and existing Blood encoding/stream primitives, wired `new Response(readableStream)` through `__jamStreamPull`, and added pure-Blood ISO-8859-2 decoding support in `jam_web`. All tracked `encoding` (16/16), `encoding-streams` (10/10), and `streams` (70/70) WPT suites now pass at 100%. ([#86](https://github.com/mjackson/jam/pull/86))

- Implement HTML `structuredClone(value, options)` in precompiled TypeScript under `packages/web/builtins/web/clone.ts` with transfer list validation, clone-before-transfer semantics, cycle and shared-identity preservation, platform object non-serializable hooks, and extensibility hooks for `CryptoKey`, `Blob`, and `File`. Fix `JS_IsImmutableArrayBuffer` handling in `packages/runtime/c/web_ops.c` so writable `SharedArrayBuffer` views are no longer rejected as immutable `ArrayBuffer`s. Raises the WPT ratchet from 75 to 77 passing files (6,716 subtests, 0 xfail) by enabling `encoding/encodeInto.any.js` and `url/historical.any.js`. ([#81](https://github.com/mjackson/jam/pull/81))

- Implement `ErrorEvent` and `reportError`, HTML timers (`setTimeout`, `setInterval`, `clearTimeout`, `clearInterval`, `queueMicrotask`, and `performance.timeOrigin`/`now()`), and the complete WHATWG `console` namespace object (all 19 standard methods with safe Symbol/BigInt/object formatting, printf substitutions, counting, grouping, and timing) in precompiled TypeScript under `packages/web/builtins/web/` with zero C changes. Raises the WPT ratchet from 56 to 75 passing files (6,598 subtests, 0 xfail). ([#79](https://github.com/mjackson/jam/pull/79))

- Replace C-side fixed timer arrays and per-tick fetch polling with a unified single-threaded Blood `WorkerScheduler` backed by `std.sys.TimerHeap` and `WebHandleTable`. Workers now support up to 4,096 concurrent timers with strict earliest-deadline ordering and deterministic per-stream teardown, pure-AOT LLVM coroutines can suspend on timers and resume across `poll(2)` turns via `JamHostApi.suspend_timer`/`cancel_op`, and `JamHostApi` exposes Spectre-coarsened monotonic (`100 µs`) and wall-clock (`ms`) entrypoints. ([#28](https://github.com/mjackson/jam/pull/28))

- Implement full WHATWG `URL` and `URLSearchParams` (all URL setters, `URL.parse`, `URL.canParse`, live URL-coupled query parameter updates, `set`, `delete`, `size`, `sort`, `forEach`, `entries`, `keys`, `values`, and WebIDL iterator prototype handling) in precompiled TypeScript under `packages/web/builtins/web/url.ts` backed by pure-Blood `@c_fn` primitives in `packages/web/src/web_url.blood` and three flat ops in `packages/runtime/c/web_ops.c`. Adds shared `toUSVString` and `createWebIteratorPrototype` helpers in `webidl.ts` and raises the WPT ratchet from 22 to 43 passing files (6,451 subtests, 0 xfail). ([#77](https://github.com/mjackson/jam/pull/77))

- Implement the W3C Web Cryptography API (`Crypto`, `SubtleCrypto`, `CryptoKey`) in precompiled TypeScript under `packages/web/builtins/web/crypto.ts` over a single Blood-dispatched flat op (`jam_rt_crypto_dispatch` in `packages/runtime/src/web/crypto_dispatch.blood`) bridging existing pure-Blood `packages/web/src/web_crypto.blood` primitives and stateless OpenSSL 3 `CryptoShim` adapters (+40 C LOC total, 11,775 / 12,000 max). Supports all 18 core algorithms (`SHA-1/256/384/512`, `HMAC`, `AES-CBC/CTR/GCM/KW`, `RSASSA-PKCS1-v1_5`, `RSA-PSS`, `RSA-OAEP`, `ECDSA`, `ECDH`, `Ed25519`, `X25519`, `HKDF`, `PBKDF2`), strict ASCII algorithm normalization, `SharedArrayBuffer` rejection, cached `CryptoKey` slots, `CryptoKey` structured cloning, and full `raw`/`spki`/`pkcs8`/`jwk` import/export/wrap/unwrap. Raises the WPT ratchet from 77 to 167 passing files (32,974 subtests, 0 xfail) by enabling all 90 core `WebCryptoAPI` suites, and re-enables Layer 3 HTTP E2E verification for `tests/apps/05-jose-jwt`. ([#83](https://github.com/mjackson/jam/pull/83))

- Implement the shared WebIDL runtime, spec-compliant `DOMException` and `QuotaExceededError`, and the WHATWG Encoding API (`TextEncoder`, `TextEncoder.prototype.encodeInto`, `TextDecoder`, `btoa`, and `atob`) in precompiled TypeScript under `packages/web/builtins/web/` over existing pure-Blood `@c_fn` primitives and three flat ops in `packages/runtime/c/web_ops.c`. This fixes `Error.prototype.stack` setter behavior on `Error.prototype`, adds full UTF-8/UTF-16LE/UTF-16BE/windows-1252 label resolution, BOM, fatal, and streaming decode support, handles zero-length and detached buffers safely, and raises the WPT ratchet from 1 to 22 passing files (4,209 subtests, 0 xfail). ([#76](https://github.com/mjackson/jam/pull/76))

- Added standard Web Platform worker globals, global error and promise-rejection events, channel messaging, transferable streams, and User Timing / Performance Timeline APIs, raising WPT conformance from 332 to 401 passing files (36,527 passing subtests, 0 expected failures across 29 suites). Workers now run in a `DedicatedWorkerGlobalScope` / `WorkerGlobalScope` prototype hierarchy with `self`, `isSecureContext`, replaceable `origin`, and a minimal WinterTC `navigator` (`navigator.userAgent === "Jam"`), alongside `CloseEvent`, `PromiseRejectionEvent`, global `onerror` / `onunhandledrejection` / `onrejectionhandled` handlers, `MessageChannel` / `MessagePort`, generic transferable `structuredClone()` (`ArrayBuffer`, `MessagePort`, `ReadableStream`, `WritableStream`, `TransformStream`), and `performance.mark()` / `measure()` / `getEntries*()` with `PerformanceObserver`. ([ecaa935](https://github.com/mjackson/jam/commit/ecaa9356d893ae7ee537e8c86d51e5a611681baf))

  ```ts
  export default {
    async fetch(): Promise<Response> {
      performance.mark("work:start");
      const { port1, port2 } = new MessageChannel();
      const received = new Promise<string>((resolve) => {
        port2.onmessage = (ev) => resolve(String(ev.data));
      });
      port1.postMessage(`hello from ${navigator.userAgent}`);
      const body = await received;
      const measure = performance.measure("work", "work:start");
      return Response.json({ body, durationMs: measure.duration });
    },
  };
  ```

### Patch Changes

- Fix `atob()` Latin-1 UTF-8 double-encoding in pure-AOT workers (for example `atob("6f8=")` now returns `"éÿ"` instead of `"Ã©Ã¿"`), match JavaScript `Number()` semantics for `0x`/`0b`/`0o` integer literals in pure-AOT workers (for example `Number("0x10") === 16`, `Number("0b101") === 5`, and `Number("0o10") === 8`), and require hybrid-mode native helper thunks to contain a loop, helper call, or at least 8 IR instructions so trivial one-line helpers avoid crossing the QuickJS-NG boundary unnecessarily. ([#71](https://github.com/mjackson/jam/pull/71))

  ```ts
  export default {
    async fetch(req: Request): Promise<Response> {
      const vals = [Number("0x10"), Number("0b101"), Number("0o10")];
      return new Response(JSON.stringify({ vals, decoded: atob("6f8=") }));
    },
  };
  ```

- Fixed latency spikes in `jam serve` when one tenant starts a worker while another tenant is serving requests. Warm workers can now continue responding during cold starts. ([#29](https://github.com/mjackson/jam/pull/29))

- Jam now initializes OpenSSL 3 and timezone data once pre-fork inside QuickJS zygotes, rebases the QuickJS GC threshold above live pre-warmed memory usage, removes the copy-on-write-breaking full GC sweep after the first worker request, lazily allocates per-worker log and payload scratch buffers, and starts the IPC read buffer at 4 KiB before growing lazily to 64 KiB. This eliminates unnecessary per-worker physical memory overhead on lightweight JavaScript workers while preserving post-fork WebCrypto entropy and sandbox isolation. ([#98](https://github.com/mjackson/jam/pull/98))

- Fixed slow and intermittent `crypto.subtle.importKey("jwk", ...)` and large-modulus `crypto.subtle.generateKey(...)` behavior for RSA keys. Private RSA JWK imports now run deterministic algebraic consistency checks (verifying modulus, exponent, CRT parameters, and field bounds) instead of OpenSSL 3's randomized 64-round Miller-Rabin primality tests on every import, making RSA JWK imports ~50–60x faster and deterministic. RSA key generation now pre-sizes output buffers from `modulusLength`, preventing duplicate key generation and intermittent `OperationError` failures for 6144-bit and larger RSA keys. ([85b9504](https://github.com/mjackson/jam/commit/85b9504854bbfcfb3bfcee2d5ce1061fc993bb7d))

- Fixed intermittent `502 Bad Gateway` errors during worker startups on macOS in `jam serve`. The host now keeps each worker's IPC socket peer descriptor open across `SCM_RIGHTS` handoff until the zygote or worker confirms receipt, preventing the macOS kernel from prematurely disconnecting newly spawned workers under concurrent socket closes. ([#56](https://github.com/mjackson/jam/pull/56))

- Reduced request latency in multi-tenant Linux servers by overlapping small response writes and spreading cold starts when tenants slightly outnumber worker slots. ([#53](https://github.com/mjackson/jam/pull/53))

- JavaScript and hybrid worker template processes now eagerly pre-warm all built-in Web APIs and mark pre-fork QuickJS objects immortal before `fork()`, preventing reference-count copy-on-write faults across forked workers so every context runs the same initialization path. On Linux benchmarks this cuts per-worker physical memory (`Pss`) by 23.5% on lightweight JS workers, 53.5% on heavy Web API workers, and 43.9% on mixed fleets while cutting heavy worker cold-start latency nearly in half, with full tenant isolation and tight `max_memory` enforcement preserved. ([d4c2674](https://github.com/mjackson/jam/commit/d4c2674aa200367403f840e45c3ace53b11497c8))

- Use a per-worker shared-memory fast path on Linux for short synchronous HTTP requests and replies, with adaptive host and worker micro-spinning before sleeping and automatic fallback to Unix domain sockets for async handlers, console logs, and large responses. This reduces median request latency and improves single-worker and multi-worker HTTP keep-alive throughput while preserving strict per-worker memory isolation. ([#55](https://github.com/mjackson/jam/pull/55))

- Improved HTTP/1.1 keep-alive throughput, tail latency, memory usage, and worker IPC performance in `jam serve` through zero-allocation request parsing and routing, batched worker IPC writes, single-pass response formatting, and amortized worker timer syscalls. ([#31](https://github.com/mjackson/jam/pull/31))

- Reduced delays on the first requests after a sharp drop in the Linux cgroup memory limit. `jam serve` now releases idle workers before collecting detailed memory statistics. ([#38](https://github.com/mjackson/jam/pull/38))

- Reduced delays when a burst of requests arrives just as the Linux memory limit drops. `jam serve` now sizes the initial idle worker reduction to the new budget and lets memory drain before accepting more work. ([#60](https://github.com/mjackson/jam/pull/60))

- Improved Linux throughput for small HTTP replies by letting the host writer send successive responses completed over shared memory. Jam keeps isolated replies on the host thread. Each worker continues to handle one request at a time. ([#63](https://github.com/mjackson/jam/pull/63))

- Jam now keeps its zygote free of QuickJS for pure-AOT workers by splitting pure-AOT and QuickJS zygote paths. Pure-AOT-only deployments avoid QuickJS initialization and memory overhead altogether, JS-only deployments pre-warm QuickJS in place inside the single zygote, and mixed multi-tenant deployments lazily fork a single QuickJS sub-zygote on the first JavaScript or hybrid worker spawn. ([#96](https://github.com/mjackson/jam/pull/96))

- Retire poisoned worker processes synchronously over AF_UNIX and SHM before returning slots to the idle pool or dispatching pipelined requests, eliminating transient 502 Bad Gateway errors after 408 timeout or 507 out-of-memory faults across multi-shard Linux reactors. Also preserve decoded response chunks preceding malformed chunk framing errors and harden SHM host-wake state transitions. ([30b11bb](https://github.com/mjackson/jam/commit/30b11bb58da94d467f8e78ab79e7b5086fce80f6))

- Improved `jam serve` throughput for hosts serving many tenants by indexing hostnames and batching writes only for workers with pending data. ([#42](https://github.com/mjackson/jam/pull/42))

- Reduced repeated cold starts in `jam serve` when requests cycle through more tenants than the worker pool can hold. Idle workers that have handled only one request since replacing another worker are more likely to be retired first. ([#46](https://github.com/mjackson/jam/pull/46))

- Pre-warm a pristine QuickJS runtime and context in the zygote before `fork()` so JavaScript and hybrid workers share eager Web API state copy-on-write, rebase `max_memory` enforcement against the post-prewarm baseline so tight worker budgets remain fair while still capping user allocations, reseed `Math.random()` from the OS CSPRNG post-fork without modifying vendored QuickJS, and reset `performance.timeOrigin` and `performance.now()` on each forked worker. ([#94](https://github.com/mjackson/jam/pull/94))
