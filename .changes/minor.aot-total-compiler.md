BREAKING CHANGE: Upgrade the worker artifact ABI from v4 to v5 and switch to canonical 48-bit pointer 64-bit NaN-boxing for compiled JS values. Deployments serving prebuilt `.jam` artifacts compiled with ABI v4 or earlier must rebuild them with `jam build <worker.ts> -o <worker.jam>` before upgrading.

Jam now compiles all TypeScript, TSX, JavaScript, JSX, ESM, CommonJS, and JSON workers through a single whole-program AOT compiler pipeline (`mode=aot`) with zero subset bailouts, replacing the previous split `aot`/`hybrid` compiler. Whole-program semantic analysis, interprocedural summaries, escape analysis, and modular optimization passes specialize proven scalars, static shape field loads, closure calls, typed collections, loop versions, and async frames while compiling dynamic JavaScript through non-patching inline caches backed by QuickJS-NG.

```sh
jam build worker.ts --explain-aot -o worker.jam
```

The `jam build --explain-aot` command now prints static property access, unboxable operation, and devirtualized call percentages, allocation escape tiers, and per-site fallback hints to help tune hot worker paths. Build times for iterative local development are accelerated by content-addressed object caching under `.cache/jam-aot-obj/` and parallel LLVM IR emission.
