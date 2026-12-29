# jam

Zero-JIT, isolated JavaScript workers in under 1ms.

`jam` runs TypeScript and JavaScript `fetch` workers in lightweight, OS-sandboxed processes—no V8, no JIT, no containers. Workers compile ahead of time into tiny `.jam` binaries via LLVM, with QuickJS-NG built in for dynamic JavaScript and multi-file projects.

## Highlights

- **Sub-millisecond cold starts:** ~0.56 ms steady-state startup from a pre-warmed worker launcher.
- **High density:** ~960 KB average footprint per worker (~1,000+ workers per GiB).
- **Tiny `.jam` artifacts:** Self-contained binaries (~8 KB for simple workers) with no runtime dependencies.
- **TypeScript and JavaScript out of the box:** Run single-file TypeScript natively or bundle multi-file ESM/CJS/JSON projects automatically.
- **Strong isolation:** Dedicated OS processes, integrity verification, CPU/memory/wall-time limits, and built-in supply-chain checks.

## Install

Run `jam` directly with `npx` or install it globally:

```sh
npx jam --version
npm install -g jam
```

Prebuilt binaries are also available on [GitHub Releases](https://github.com/mjackson/jam/releases).

## Quick Example

```ts
// worker.ts
export default {
  async fetch(req: Request): Promise<Response> {
    if (req.url === "/health") {
      return new Response("ok", { status: 200 });
    }
    return new Response("Hello from jam! You requested " + req.url);
  },
};
```

Serve it directly over HTTP:

```sh
jam serve worker.ts --port 8787
```

```sh
curl http://127.0.0.1:8787/health
# ok

curl http://127.0.0.1:8787/world
# Hello from jam! You requested /world
```

When you are ready to deploy, pre-build a standalone artifact with `jam build worker.ts -o worker.jam`. See [examples/](examples/) for more runnable apps.

## Documentation

- [User Guide](docs/README.md) — Installing `jam`, writing and serving workers, security, production builds, CLI reference, and Web & Node.js API compatibility.
- [Benchmarks](bench/README.md) — Latest benchmark summary, raw JSON results, and reproduction instructions.
- [Examples](examples/) — Runnable worker apps (`hello`, `aot-compute`, `web-api`, `multi-file`).

## License

Licensed under the [MIT License](LICENSE).
