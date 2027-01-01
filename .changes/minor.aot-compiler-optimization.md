BREAKING CHANGE: Upgrade the worker artifact ABI from v6 to v7 to add profile-guided optimization counters (`JamPgoSite`, `32B`) and expand `JamRequestCtx` to `592B`. Deployments serving prebuilt `.jam` artifacts compiled with ABI v6 or earlier must rebuild them with `jam build <worker.ts> -o <worker.jam>` before upgrading.

Jam's AOT compiler now runs an 11-pass optimization pipeline adding Cytron/SSA local-slot promotion (`mem2reg`), Tier-1 scalar replacement (`sra`), and shape-specialized codecs (`codecs`) alongside interprocedural polymorphic shape ranges, direct-offset field loads and stores with transition guards, request-arena bump allocation for non-escaping objects and arrays, `for..of` iterator elimination, compiled `.rodata` `RegExp` matchers, and fused string builders.

`jam build` now supports `--pgo-capture` to emit an instrumented `.jam` build that records branch and call-site counters, and `--pgo <profile.json>` to feed a captured profile back into LLVM code generation as `!prof` branch weights and hot/cold hints. The two flags are mutually exclusive.

```sh
jam build worker.ts --pgo-capture -o worker-pgo.jam
jam build worker.ts --pgo profile.json -o worker.jam
```

Differential AOT conformance expands from 146 to 153 pure-AOT cases covering `mem2reg` loop phis and mid-loop `try`/`catch`/`finally`, unboxed `i32` overflow and `-0.0`/`NaN` semantics, interprocedural polymorphic shape ranges, direct-offset field transitions (`delete`, getters/setters, prototype shadowing, reordered literals, frozen properties), scalar replacement and arena escape through `throw`, shape-specialized `JSON.stringify` edge cases, compiled `RegExp` matchers, and fused string builders.
