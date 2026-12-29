Run TypeScript and JavaScript worker files directly with `jam serve` without a separate build step. Supported source extensions (`.ts`, `.tsx`, `.mts`, `.cts`, `.js`, `.jsx`, `.mjs`, and `.cjs`) are bundled, audited, compiled, and verified automatically into a temporary `.jam` image that is removed once loaded into the isolated worker process. `--port` can now appear before or after the worker path. Pre-building reusable artifacts with `jam build` and serving `.jam` files with no external toolchain remains available for production deployments.

```sh
jam serve worker.ts --port 8787
jam serve worker.js --port 8787
```
