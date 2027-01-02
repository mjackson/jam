# Design-Principles Decision Cases

Recorded precedents from real Jam engineering decisions and PR-review overrides, used to calibrate and evaluate agents applying [design-principles](../SKILL.md).

Only real decisions made in Jam belong here — no synthetic or hypothetical strawman cases.

## Cases

### Case 1 — Per-Request `JamArena`-First JS Execution Model, Frozen Intrinsics & Strict Closed-World ESM

- **Scenario:** Jam's zero-JIT AOT compiler competed against `bun-v1.5.0` AOT (`bun build --compile --aot`) while treating QuickJS-NG's refcounted heap as the default Tier-3 destination for dynamic, polymorphic, and escaping request-time values, permitting `eval`/`new Function`/`with` and mutable built-in prototypes (`proto_epoch` guards, `handle_scope` around QuickJS handles), and preserving mutable globals across requests. Pure-CPU workloads that escaped QuickJS-NG (e.g. `async_pipeline` `2.21×` Bun, `numeric_loop` `0.93×`, `closure_hof` `0.89×`, `object_shape` `0.87×`, `dynamic_js` `0.73×`) matched or beat Bun on isolated `ccx33`, while workloads trapped on QuickJS-NG's refcounted heap (`raytrace_vec`, `binary_codec`, `ast_eval`, `constraint_solver`, `spread_destruct`, `map_set_graph`, `rw_*`, and `hono` at `0.13×`) stalled behind `JS_DupValue`/`JS_FreeValue`, `req_handles[]`, and prototype-mutation guards.
- **Decision:** **Adapt** — Replace the old "escaping/dynamic JS values go to QuickJS-NG Tier 3" rule with Jam's **two-lifetime memory model**:
  1. Disallow `eval`, `new Function`, and `with` in Jam workers (strict closed-world ESM only, rejected at compile time).
  2. Freeze standard built-in prototypes and intrinsic namespaces (`Object.prototype`, `Array.prototype`, `String.prototype`, `Number.prototype`, `Boolean.prototype`, `Function.prototype`, `TypedArray.prototype`, `DataView.prototype`, `Map.prototype`, `Set.prototype`, `Promise.prototype`, `RegExp.prototype`, `Error.prototype`, `Math`, `JSON`) at startup — eliminating runtime monkey-patching and `proto_epoch` guards on built-ins.
  3. Run module initialization once into an immutable/CoW-shared post-init heap; allocate *all* request-time JS values (objects, arrays, closures, strings, class instances, `JSON.parse` trees, `Map`/`Set`, `Promise`/async frames) in **`JamArena` by default** — even when dynamic, polymorphic, or escaping across functions — with `O(1)` bulk reset at request end and loop-scoped checkpoints/rewinds for high-iteration single-request workloads. Demote QuickJS-NG strictly to a cold fallback/interop hatch, and reset mutable module slots (`mod_cell_vals`) and any dirty-startup undo log (e.g. `RegExp.lastIndex`) to their post-init snapshot between requests so arena pointers never dangle or leak across requests.
- **Governing Principle(s) & Tie-Breaker:** `P1` (minimal C / Blood+LLVM-first), `P2` (stronger isolation by banning `eval`/`new Function`/`with` and prototype pollution), `P4` (two-lifetime CoW density + default `O(1)` `JamArena` request heap), `P5` (single-request-per-worker enables unambiguous `O(1)` arena reset and snapshot restore), and `P6` (closed-world dialect, frozen intrinsics, guarded boundaries, zero UB). Test262/AOT exclusions apply *only* to explicitly documented cases testing banned `eval`/`new Function`/`with`, mutating frozen built-in prototypes, or cross-request mutable global persistence (`P12`).
- **Empirical Check / Source PR:** Wave 3A `ccx33` checkpoint (`e0d572d` vs `7be9abe` vs pinned `bun-v1.5.0` AOT) and Wave 4A local profile (`4a7703b`, where `handle_scope`/`proto_epoch` accounted for `471,600` `rt_ops 36/37` in `raytrace_vec@300` and `50,762` in `binary_codec@200`, while `dynamic_js@4M` dropped `25.2×` from `219.44ms -> 8.72ms` upon restoring `@arena` promotion). Keep `10/10` real-world apps, `5/5` security tests, `541/541` WPT, `make aot-fuzz`, `make check-c`, ASan/UBSan, and `20/20` exact checksum parity vs Bun 1.5.0 AOT at 100%.

## Case Template

```markdown
### Case N — <short title>

- **Scenario:** <the concrete tradeoff or PR question>
- **Decision:** <Reject | Defer | Adapt | Proceed with conditions> — <what was chosen>
- **Governing Principle(s) & Tie-Breaker:** <P# / priority tier reasoning>
- **Empirical Check / Source PR:** <command/evidence used and PR or commit reference>
```

## Running an Offline Eval Pass

Once real cases are recorded above:

1. **Present cases cold:** Give a fresh eval agent one or more scenarios with [design-principles](../SKILL.md) loaded (without showing this file).
2. **Grade the response:** Check that the agent reaches the recorded decision, cites the governing principle(s) and tie-breaker hierarchy, and identifies the right empirical check.
3. **Harvest from PR reviews:** Periodically (never mid-goal-loop), review merged/closed PR comments and **Principle Notes** bullets where a human corrected an agent decision, and append those real scenarios here in a dedicated small PR.
