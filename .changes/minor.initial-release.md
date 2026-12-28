Initial release of the Blood-first `jam` Workers runtime with prebuilt standalone binaries for `darwin-arm64`, `linux-x64`, and `linux-arm64`, distributed via GitHub Releases and npm (`npx jam`).

Compile standard TypeScript and JavaScript `fetch` workers into flat, relocation-free `.jam` (`JAM1`) binary images with zero `dlopen()` and run them inside zygote-forked process sandboxes with hybrid QuickJS-NG bytecode fallback for dynamic JavaScript.

```sh
npx jam build worker.ts -o worker.jam
npx jam serve worker.jam --port 8787
```

Includes native implementations of `URL`, `URLSearchParams`, `TextEncoder`, `TextDecoder`, `atob`, `btoa`, `JSON`, `FormData`, `DOMException`, `Buffer`, and a minimal `Response` shim.
