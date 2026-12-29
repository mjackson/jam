Initial release of the Blood-first `jam` Workers runtime with prebuilt standalone binaries for `darwin-arm64`, `linux-x64`, and `linux-arm64`, distributed via GitHub Releases and npm (`npx jam`).

Compile standard TypeScript and JavaScript `fetch` workers into self-contained `.jam` binary images that load directly without a dynamic linker, and run them inside isolated OS worker processes with hybrid QuickJS-NG bytecode fallback for dynamic JavaScript.

```sh
npx jam build worker.ts -o worker.jam
npx jam serve worker.jam --port 8787
```

Includes native implementations of `URL`, `URLSearchParams`, `TextEncoder`, `TextDecoder`, `atob`, `btoa`, `FormData`, `DOMException`, `Buffer`, and a minimal `Response` implementation.
