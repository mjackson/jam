Jam's ahead-of-time compiler and runtime now deliver major real-world framework and pure-CPU speedups while keeping worker isolation, memory safety, and cold-start density intact.

Counted loops over dynamic limits narrow to native 32-bit integers under guarded preheaders, homogeneous local arrays propagate shape hints across element loads, straight-line shape guards coalesce across pure arithmetic and `Math.*` calls, and string equality, `JS_CLASS_AOT_CELL` closure cell access, `Array.prototype.push`, `globalThis` property lookups, and linearized rope string `charCodeAt`/`charAt` run on compact inline or zero-frame fast paths. Subclassing non-`Array` classes no longer invalidates runtime prototype-epoch optimizations, `Map`/`Set`/`DataView` method calls with initialized local or `this` arguments dispatch directly through the IC bridge, and `jam build --pgo-capture` / `jam serve --pgo-out <profile.json>` / `jam build --pgo <profile.json>` now support end-to-end profile-guided optimization without granting workers filesystem access.

```sh
jam build worker.ts -o worker.cap.jam --pgo-capture
jam serve worker.cap.jam --port 8787 --pgo-out worker.pgo.json
jam build worker.ts -o worker.jam --pgo worker.pgo.json
```

On isolated Linux `ccx33` (AMD EPYC-Milan, 6 pairs vs. pinned Bun 1.5.0 AOT), `zod` HTTP throughput climbed +47.8% (1w, 25,550 to 37,715 req/s) and +40.5% (6w, 53,310 to 74,264 req/s), `preact_ssr` climbed +9.2% (1w) and +8.9% (6w, 65,324 req/s), `scoring` reached 92,850 req/s (6w, 0.76x Bun), `router_json` reached 82,551 req/s (6w, 0.68x Bun), and `rw_preact` improved 2.11x (29.8 ms to 14.1 ms) while `numeric_loop` reached 0.400 ms (0.76x Bun) and `hello`/`compute` 6w beat Bun 1.5.0 AOT at 1.08x.
