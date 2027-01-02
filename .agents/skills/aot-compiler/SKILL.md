---
name: aot-compiler
description: Repo-local pipeline map, soundness and ABI invariants, and fast verification/bisection/IR-telemetry feedback loops for Jam's AOT compiler (`packages/compiler/`, `tools/aot_conformance/`, `packages/runtime/c/aot_abi.*`). Use when modifying compiler passes, lowering, SSA/LLVM emission, ABI structs, or debugging AOT correctness and specialization.
---

# Jam AOT Compiler — Map, Invariants & Fast Feedback Loops

This skill gives you the exact Jam compiler layout, non-negotiable invariants, and fastest local feedback commands. It intentionally avoids prescribing optimization designs — invent the best solution for Jam's zero-JIT architecture and prove it with the oracles below.

## 1. Pipeline & File Map

Every TS/TSX/JS/JSX/ESM/CJS/JSON worker compiles through one total pipeline with zero bailouts:
`graph → sema → ssa → ipa → opt → backend → clang -c → JAM1`

| Stage | Location | Owns |
| --- | --- | --- |
| **Driver** | `packages/compiler/src/driver.blood` | Single/VFS compilation entrypoints, `verify_each_pass` fail-fast gate, `compile_*_scorecard` |
| **Module graph** | `packages/compiler/src/graph/`, `bundler/` | VFS resolution, ESM/CJS binding tables, topological init |
| **Sema** | `packages/compiler/src/sema/` | Type lattice (`Proven` / `Hinted` / `Dynamic`), narrowing, closed-world shapes, `.d.ts` hints, intrinsic catalog (`check.blood`, `check_decl.blood`, `check_stmt.blood`, `check_expr.blood`, `narrow.blood`, `shapes.blood`, `types.blood`, `dts.blood`, `intrinsics.blood`) |
| **SSA IR & verify** | `packages/compiler/src/ssa/` | Block-parameter SSA lowering (`lower_ctx.blood`, `lower_fn.blood`, `lower_fn_expr.blood`, `lower_fn_stmt.blood`, `lower_expr.blood`, `lower_stmt.blood`, `lower_class.blood`, `lower_captures.blood`, `lower_async.blood`, `lower_jsx.blood`) and mandatory dominance/type/RC verifier (`ssa_verify.blood`) |
| **IPA** | `packages/compiler/src/ipa/` | Tarjan-SCC function summaries (`fixpoint.blood`, `summary.blood`) and escape/lifetime analysis (`escape.blood`) |
| **Opt passes** | `packages/compiler/src/opt/pipeline.blood` | 11 pure `SsaModule → SsaModule` passes in order: `mem2reg`, `inline`, `shapes`, `sra`, `collections`, `codecs`, `loop_version`, `unbox`, `tail_call`, `async_opt`, `rc_elide` (shared CFG utilities in `opt/cfg.blood`; arena/collection lowering in `opt/collections_arena.blood`) |
| **LLVM backend** | `packages/compiler/src/backend/` | ABI v7 LLVM IR emission (`emit.blood`, `emit_ir.blood`, `emit_arith.blood`, `emit_ic.blood`, `emit_arena.blood`, `emit_codecs.blood`, `emit_ops.blood`, `emit_coro.blood`, `emit_oracle.blood`, `parallel_emit.blood`) |
| **Linker/Verify** | `packages/compiler/src/security/` | Pure-Blood `JAM1` linker, relocation/global rejection, artifact verifier |
| **ABI & Host API** | `packages/compiler/src/llvm/abi_schema.blood` ↔ `packages/runtime/c/aot_abi.{h,c}` ↔ `packages/runtime/c/qjs_adapter.c` | `JamHostApi` vtable, `JamRequestCtx`, `JamPgoSite`, `JamWorkerDescriptor`, `JamIcSlot`, `JamAotShapeDesc`, `JS_NAN_BOXING_64` value representation (with native `JamArena` tagged pointers alongside QuickJS-NG cold interop), post-init `mod_cell_vals` snapshot/reset, `_Static_assert` layout locks |
| **Diagnostics & PGO** | `packages/compiler/src/diag/` | `--explain-aot` metrics, emitted LLVM IR `JamHostApi` call counters, filtered IR extraction (`explain.blood`), and `--pgo-capture` / `--pgo <profile.json>` profile parsing & digests (`pgo.blood`) |

## 2. Non-Negotiable Jam Compiler Invariants

1. **Strict closed-world ESM & frozen built-in prototypes:** Disallow `eval`, `new Function`, and `with` in worker compilation. Standard built-in prototypes and intrinsic namespaces (`Object.prototype`, `Array.prototype`, `String.prototype`, `Number.prototype`, `Boolean.prototype`, `Function.prototype`, `TypedArray.prototype`, `DataView.prototype`, `Map.prototype`, `Set.prototype`, `Promise.prototype`, `RegExp.prototype`, `Error.prototype`, `Math`, `JSON`) are frozen at startup — do not add new `proto_epoch` or mutable-intrinsic deopt guards for standard built-ins.
2. **Two-lifetime memory model (`JamArena`-first):** Module initialization runs once at startup into an immutable/CoW-shared post-init heap. All request-time JS allocations (objects, arrays, closures, strings, class instances, `JSON.parse` trees, `Map`/`Set`, `Promise`/async frames) live in **`JamArena` by default** — even when dynamic, polymorphic, or escaping across functions — with `O(1)` bulk reset at request end and loop-scoped checkpoints/rewinds for high-iteration single-request workloads. Between requests, mutable module slots (`mod_cell_vals`) and any dirty-startup undo log (e.g. `RegExp.lastIndex`) are reset to their post-init snapshot so request-scoped arena pointers never dangle or leak across requests.
3. **TS annotations are `Hinted`, not trusted:** At dynamic/untrusted boundaries (`any`, `as T`, `JSON.parse`, dynamic callers, exported entries), guard specialized unboxed fast paths with cold checks (`llvm.expect.i1(..., 0)`) and widen cleanly to native NaN-boxed `JamArena` values — bridging lazily to QuickJS-NG only when crossing into an unported cold builtin.
4. **Widen conservatively on caps or ambiguity:** Any fixpoint iteration cap, missing shape, or unknown callee must fall back to the sound conservative tier (`Dynamic` in `JamArena`, or cold QuickJS-NG interop only for unported builtins), never an optimistic unchecked assumption.
5. **Preserve SSA & memory invariants after every pass:** Every pass must satisfy `verify_ssa_module()` (`verify_each_pass = true`), keep multi-request `JamArena` resets and post-init snapshot restores isolated, and preserve `JS_DupValue`/`JS_FreeValue` pairing across throws, `finally`, and timeout unwinds on cold QuickJS-NG interop paths.
6. **Preserve JS edge semantics on native fast paths:** Watch `-0.0` (never copy `double` via `fadd ..., 0.0`), `NaN`, `i32` overflow, user-object getter/`Proxy` side effects (never hoist/elide observable loads on mutable user objects), and loop-backedge `interrupt_flag` preemption checks (strip-mined so inner counted loops stay SIMD-vectorizable while remaining bounded).
7. **Lockstep ABI changes:** Any struct/field change in `JamHostApi`, `JamRequestCtx`, `JamPgoSite`, `JamWorkerDescriptor`, `JamIcSlot`, or `JamAotShapeDesc` must update `abi_schema.blood`, `aot_abi.h`, `aot_abi.c` `_Static_assert`s, and `abi_schema_tests.blood` together.
8. **Keep C minimal:** Shared codecs and AOT string/URL/JSON/RegExp helpers belong in `packages/web/src/web_aot_{ops,json,regex,str}.blood` via `JamHostApi`, not in `packages/runtime/c/aot_abi.c` (`make check-c` + `make test-pkg-san PKG="jam_runtime"` when touching C/FFI).
9. **Portable math & zero unlinked libc:** Never emit `@llvm.{floor,ceil,trunc,round}.f64` (baseline Linux x86-64 SSE2 lowers them to undefined libm symbols rejected by `jam_linker.blood`) or `@memcmp`; use `@__jam_f64_{trunc,floor,ceil}` and inline loops/`host.str_eq`.
10. **Durable runtime invariants:** `JS_CLASS_AOT_CELL == 67` (`u.object_data @ +48`) backs shared `noinline` `@__jam_cell_{get,set}` with `rc <= 1` fallback to `rt_op 28` and `INT32_MAX` immortal guards; `JSStringRope` caches linearized flat strings (`len@0, left@8, right@16`, verified by `_Static_assert`) so `charCodeAt`/`charAt` run inline after iteration 0; `ctx->global_obj` is hashed lazily by `js_aot_ensure_global_shape_hashed` so constant-name `GLOBAL_GET` uses `JS_AotIcGetLen(JS_UNINITIALIZED, ...)`; `jam serve --pgo-out <profile.json>` merges bounded `OP_PGO_DATA` frames on clean shutdown while keeping workers zero-FS. Built-in prototypes are frozen at startup (no `JS_SetPrototypeInternal` `aot_proto_epoch` guard needed for standard intrinsics).

## 3. Fast Feedback Loops (Escalating Order)

Run the cheapest oracle that answers your question first — keep outputs tight and targeted:

| Goal | Command | Typical Time |
| --- | --- | --- |
| **Measure specialization, compile time & IR quality** (zero `clang`, per-pass SSA verify, emitted `JamHostApi` slow-call counts, opt-pass win counters, compile ms) | `make aot-scorecard` (filter: `AOT_SCORECARD_ARGS="--filter compute"`, `--apps`, `--json-out`, or `--compare <base.json>`) | **< 1 s** |
| **Inspect typed SSA IR after any pass** (`lower`, `mem2reg`, `inline`, `shapes`, `sra`, `collections`, `codecs`, `loop_version`, `unbox`, `tail_call`, `async_opt`, `rc_elide`, `all`) | `./.cache/jam-aot-conformance --case <file.ts> --dump-ssa [pass] [--fn <substr\|all>]` | **< 1 s** |
| **Inspect emitted LLVM IR without dumping whole module** | `./.cache/jam-aot-conformance --case <file.ts> --dump-ir` (lists signatures + scorecard), then add `--fn <substr>` (or `--opt 0` / `--disable-pass <name>`) | **< 1 s** |
| **Inspect post-LLVM `-O3` IR or target assembly** | `./.cache/jam-aot-conformance --case <file.ts> --dump-opt-ir [--fn <substr>]` or `--dump-asm [--fn <substr>]` | **< 1 s** |
| **In-process timing + dynamic runtime host-call/handle/arena profiler** (zero `./jam` rebuild; emits `__JAM_AOT_PROF__` exact `JamHostApi`/`rt_ops`/`web_ops`/`req_handles_peak`/`arena_used` counts) | `./.cache/jam-aot-conformance --case <file.ts> --bench-case [--url /run] [--runs 5] [--profile]` (or `JAM_AOT_PROFILE=1 ./jam serve ...`) | **1–3 s** |
| **Targeted compiler unit tests** | `make test-pkg PKG="jam_compiler" TEST_ARGS="-k <pattern>"` | **2–6 s** |
| **Single-case 3-way parity + automatic pass bisection** (QuickJS vs `-O0` vs `-O3` + solo-disable & prefix-enable across all 11 opt passes) | `./.cache/jam-aot-conformance --case <file.ts> --bisect` (add `--bundle` for multi-file, `--url`/`--method`/`--body` as needed) | **1–3 s** |
| **Single-case parity with custom flags** | `./.cache/jam-aot-conformance --case <file.ts> --opt 3 --disable-pass <name>` (`verify_passes` is on by default) | **< 1 s** |
| **3-way differential fuzzing** (typed boundary math/strings/arrays + dynamic closures/classes/unwind/multi-await/getters, 3 warm requests/worker, `verify_passes=on`) | `make aot-fuzz` (more trials/seeds: `AOT_FUZZ_TRIALS=30 AOT_FUZZ_SEED=7 AOT_FUZZ_ARGS="--fuzz-unicode"`) | **3–8 s** |
| **Full conformance suite + per-pass SSA verify** | `make aot-conformance` (filter while iterating: `AOT_CONFORMANCE_ARGS="--filter <substr>"`) | **~10 s** |
| **Real-world app specialization telemetry** | `./.cache/jam-aot-conformance --aot-diff --filter <app>` | **2–5 s** |
| **Upstream Test262 spec sweeps** (Tier 1 CI 560 cases / Tier 2 stress 1,600 cases) | `make aot-test262` (`~15–35 s`) and `make aot-test262-extended` (`~40 s`) | **15–40 s** |
| **Local directional micros vs. cached Bun 1.5 AOT** (`core`, `holdout`, `extended`, `realworld`, `all`; resilient to errors; reports compile ms & `.jam` size) | `python3 bench/compare.py --micros --suite <suite> [--filter <substr>] --no-write` | **3–30 s** |
| **Isolated Linux `ccx33` profiling & Bun AOT framework A/B** | `bench/box/benchbox perf <build> <workload> [--profile]` and `bench/box/benchbox http-ab <base> <cand> --comparator bun-aot` | **ccx33** |

### Debugging Playbook for Miscompilations

1. Reproduce minimally in a scratch `.ts` worker and run `--case <file.ts> --bisect`.
2. If `culprit=lower_or_backend`, inspect with `--case <file.ts> --dump-ir --opt 0 --fn <name>`.
3. If `culprit=<pass>`, compare `--dump-ir --fn <name>` with and without `--disable-pass <pass>`.
4. Fix the root cause, add a focused sibling `*_tests.blood` unit test, verify with `make test-pkg PKG="jam_compiler"`, `make aot-fuzz`, and `make aot-conformance`, and check `make aot-scorecard` to confirm specialization didn't regress.
