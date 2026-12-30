Fix `atob()` Latin-1 UTF-8 double-encoding in pure-AOT workers (for example `atob("6f8=")` now returns `"éÿ"` instead of `"Ã©Ã¿"`), match JavaScript `Number()` semantics for `0x`/`0b`/`0o` integer literals in pure-AOT workers (for example `Number("0x10") === 16`, `Number("0b101") === 5`, and `Number("0o10") === 8`), and require hybrid-mode native helper thunks to contain a loop, helper call, or at least 8 IR instructions so trivial one-line helpers avoid crossing the QuickJS-NG boundary unnecessarily.

```ts
export default {
  async fetch(req: Request): Promise<Response> {
    const vals = [Number("0x10"), Number("0b101"), Number("0o10")];
    return new Response(JSON.stringify({ vals, decoded: atob("6f8=") }));
  },
};
```
