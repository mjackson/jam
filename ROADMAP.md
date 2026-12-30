# Jam Roadmap

**Goal:** Zero-JIT, isolated JavaScript workers in under 1ms—packing thousands
of OS-sandboxed TypeScript and JavaScript workers onto a single machine via
Blood-first AOT LLVM compilation with a QuickJS-NG fallback. See
[AGENTS.md](AGENTS.md) for the strict 3-tier architecture and ratchet guardrails,
and [design-principles](.agents/skills/design-principles/SKILL.md) /
[project-goals](.agents/skills/project-goals/SKILL.md) for durable principles
and subsystem targets.

**Current Reset Scope:** Focus strictly on **Web APIs** (WPT-ratcheted) and the
**AOT Compiler** (`tools/aot_conformance`-ratcheted). `node:*` built-in modules
are deferred until both ratchets hit target.

---

## Milestone 1 — Outbound `fetch()`, Host TLS Egress & `ctx.waitUntil()`

- [ ] SSRF-safe host egress proxy for outbound `fetch()` over framed IPC
  (`FETCH_*`), with OpenSSL 3 `libssl` (`packages/runtime/c/tls_shim.{h,c}`),
  IP pinning, `outbound` allow/deny policies, `ca_certs`, and `ctx.waitUntil()`.

**Acceptance:** WPT `fetch/api/{basic,redirect,abort}/` and adversarial SSRF
tests pass cleanly under `--asan`/`--ubsan`.

---

## Milestone 2 — AOT Compiler Depth & Typed Specialization (`tools/aot_conformance/ratchet.json`)

- [ ] Expand `packages/compiler/src/ir/` and `packages/compiler/src/llvm/` to
  lower more TypeScript constructs natively while keeping runtime helpers in
  `packages/web/src/web_aot_ops.blood`.
- [ ] Emit direct `@c_fn` / `JamHostApi` calls into `packages/web` for hot Web
  APIs (`URL`, `URLSearchParams`, `Headers`, `Response`, `TextEncoder`,
  known-shape `JSON.stringify`, `crypto.randomUUID`).
- [ ] Deepen per-function hybrid AOT so dynamic JS in helper functions never
  forces a full-worker bailout; push `bench/` and real-worker targets to
  `tier: "aot"`.

**Acceptance:** `make aot-conformance` and `make check-ratchets` pass at 100%
differential parity with monotonically rising `min_aot_cases`, clean under
`make test-san`, with measurable speedup over QuickJS-only execution.

---

## Milestone 3 — Formal Verification, Adversarial Testing & Linux Isolation

- [ ] `pkg/verify` exhaustive state-machine, liveness, conformance, and
  mutation checks across all `packages/web/src/` stateful primitives and
  `web_aot_ops.blood` property fuzzing.
- [ ] Primordial-tampering, `WebHandleTable` flatness (1,000+ request loops),
  and continuous fuzzing of IPC/URL/encoding/JAM1 codecs under `--asan`/`--ubsan`.
- [ ] Complete Linux zero-FS lockdown (`CLONE_NEWNS` + `pivot_root`) and live
  kernel `SIGSYS` / `cgroups v2` adversarial tests + 1,000-worker `smaps_rollup`
  PSS density (`> 3,000 workers/GiB`) soak.

**Acceptance:** All formal models, property tests, adversarial suites, and Linux
isolation gates pass cleanly under `--asan`/`--ubsan`.

---

## Post-Reset Deferred Work

- `node:*` built-in compatibility (`packages/web/builtins/node/*.ts` + Blood
  `@c_fn` primitives — zero new C built-in files).
- Worker VFS, `node:sqlite`, WebSockets, `Intl`/`Temporal`, and native edge
  host TLS/assets/compression/declarative rules.
