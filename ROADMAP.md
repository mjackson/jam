# Jam Roadmap

**Goal:** Zero-JIT, isolated JavaScript workers in under 1ms—packing thousands
of OS-sandboxed TypeScript and JavaScript workers onto a single machine via
Blood-first AOT LLVM compilation with a QuickJS-NG fallback. See
[DESIGN.md](DESIGN.md) for system design and
[AGENTS.md](AGENTS.md) for the strict 3-tier architecture and ratchet guardrails.

**Current Reset Scope:** Focus strictly on **Web APIs** (precompiled TypeScript
under `packages/web/builtins/web/` over Blood `@c_fn` primitives and the minimal
`packages/runtime/c/web_ops.c` bridge) and the **AOT Compiler**
(`packages/compiler/` + `packages/web/src/web_aot_ops.blood`). `node:*` built-in
modules are deferred until both Web API and AOT ratchets hit target.

## Shared Invariants

1. **Strict 3-tier boundary:** JS-facing Web APIs live in precompiled TypeScript
   (`packages/web/builtins/web/*.ts` with captured primordials and private `ops`
   closure); untrusted byte parsing, codecs, crypto, ring buffers, opaque handle
   tables (`WebHandleTable`), and AOT helpers live once in pure Blood
   (`packages/web/src/*.blood` as `@c_fn`); C (`packages/runtime/c/`) is strictly
   minimal verified shims (`web_ops.c` has zero `JSClassDef`, zero `JS_Eval`,
   and zero raw libc `malloc`/`calloc`/`realloc`).
2. **Monotonic ratchets:** `scripts/check_c.py` (total & per-file C LOC caps),
   `tools/wpt/ratchet.json`, and `tools/aot_conformance/ratchet.json` only move
   in one direction (verified by `scripts/check_ratchets.py --base origin/main`).
3. **Opaque handles & zero OS syscalls:** Native per-request/per-worker state
   is keyed by generational `WebHandleTable` IDs (never raw pointers in JS), and
   workers have zero direct network/FS syscalls.

---

## Milestone 1 — Clean Web Standards via Precompiled TS + Blood (`tools/wpt/ratchet.json`)

Climb upstream WPT suites in strict dependency order, moving each suite from
`skip` → `pass` in `tools/wpt/manifest.json` and raising `tools/wpt/ratchet.json`:

- [x] `atob` / `btoa` (`html/webappapis/atob/base64.any.js`) passing via
  `packages/web/builtins/web/bootstrap.ts` + `jam_web_btoa_utf16` / `jam_web_atob_utf16`.
- [ ] `webidl` + complete `DOMException` semantics.
- [ ] `encoding` (`TextEncoder`, `TextDecoder`, `encodeInto`, labels, fatal/BOM/streaming).
- [ ] `url` + `urlsearchparams` (all setters, sorting, iteration, `toascii.json`).
- [ ] `events` + `abort` (`Event`, `CustomEvent`, `EventTarget`, `AbortController`, `AbortSignal.timeout`/`any`).
- [ ] `timers` + `microtask-queuing` + `console` (full HTML timer/console spec parity).
- [ ] `structured-clone` + `webcrypto` (JS wrappers over `packages/web/src/web_crypto.blood` + `crypto_shim.c`).
- [ ] `streams` + `encoding-streams` (`ReadableStream`, `WritableStream`, `TransformStream`, `TextEncoderStream`, `TextDecoderStream`, BYOB, `pipeTo`, `tee`, `Response(ReadableStream)` via `__jamStreamPull` + Blood `ByteStreamStore`).
- [ ] Re-enable all `tests/apps/` suites that depend on rebuilt Web APIs (`05-jose-jwt`, `10-hono-router`, etc.).

**Acceptance:** `make check-c`, `make check-builtins`, `make wpt`,
`make check-ratchets`, `make test-apps`, and `make test-san` pass with zero
legacy `web_*_qjs.*` files and zero handle leaks over 1,000+ requests.

---

## Milestone 2 — Fetch (`Headers`, `Request`, `Response`, `Blob`/`FormData`, `fetch()`)

- [ ] Spec-compliant `Headers`, `Request`, `Response`, `Blob`/`File`, and
  `FormData` in `packages/web/builtins/web/` backed by pure-Blood header/URL/body
  validation (`packages/web/src/`).
- [ ] SSRF-safe host egress proxy for outbound `fetch()` over framed IPC
  (`FETCH_*`), with OpenSSL 3 `libssl` (`packages/runtime/c/tls_shim.{h,c}`),
  IP pinning, `outbound` allow/deny policies, `ca_certs`, and `ctx.waitUntil()`.

**Acceptance:** WPT `fetch/api/{headers,request,response,basic,redirect,abort}/`
and adversarial SSRF tests pass cleanly under `--asan`/`--ubsan`.

---

## Milestone 3 — AOT Compiler Depth & Typed Specialization (`tools/aot_conformance/ratchet.json`)

- [ ] Expand `packages/compiler/src/ir/` and `packages/compiler/src/llvm/` to
  lower more TypeScript constructs natively (closures/captures, classes/shapes,
  typed arrays, `try`/`catch`/`finally`, `for`/`for..of`, `switch`, and `async`/`await`
  over timers and host IPC) while keeping runtime helpers in
  `packages/web/src/web_aot_ops.blood`.
- [ ] Emit direct `@c_fn` / `JamHostApi` calls into `packages/web` for hot Web
  APIs (`URL`, `URLSearchParams`, `Headers`, `Response`, `TextEncoder`,
  known-shape `JSON.stringify`, `crypto.randomUUID`).
- [ ] Per-function hybrid AOT so dynamic JS in helper functions never forces a
  full-worker bailout; push `bench/` and real-worker targets to `tier: "aot"`.

**Acceptance:** `make aot-conformance` and `make check-ratchets` pass at 100%
differential parity with monotonically rising `min_aot_cases`, clean under
`make test-san`, with measurable speedup over QuickJS-only execution.

---

## Milestone 4 — Formal Verification, Adversarial Testing & Linux Isolation

- [ ] `pkg/verify` exhaustive state-machine, liveness, conformance, and
  mutation checks across all `packages/web/src/` stateful primitives and
  `web_aot_ops.blood` property fuzzing.
- [ ] Primordial-tampering, `WebHandleTable` flatness (1,000+ request loops),
  and continuous fuzzing of IPC/URL/encoding/JAM1 codecs under `--asan`/`--ubsan`.
- [ ] Complete Linux zero-FS lockdown (`CLONE_NEWNS` + `pivot_root`) and live
  kernel `SIGSYS` / `cgroups v2` adversarial tests + 1,000-worker `smaps_rollup`
  PSS density (>3,000 workers/GiB) soak.

**Acceptance:** All formal models, property tests, adversarial suites, and Linux
isolation gates pass cleanly under `--asan`/`--ubsan`.

---

## Post-Reset Deferred Work

- `node:*` built-in compatibility (using `packages/web/builtins/node/*.ts` +
  Blood `@c_fn` primitives — zero new C built-in files).
- Worker VFS, `node:sqlite`, WebSockets, `Intl`/`Temporal`, and native edge
  host TLS/assets/compression/declarative rules.
