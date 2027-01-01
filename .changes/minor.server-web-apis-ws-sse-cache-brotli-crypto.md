Added outbound `WebSocket` and `EventSource` clients, tenant-scoped `Cache` and `CacheStorage` (`caches`), Brotli support in `CompressionStream` and `DecompressionStream`, and WebCrypto Level 2 algorithms (`Argon2d`, `Argon2i`, `Argon2id`, `ChaCha20-Poly1305`, `SHA3-256`, `SHA3-384`, `SHA3-512`, `cSHAKE128`, `cSHAKE256`, `KMAC128`, `KMAC256`, `Ed448`, `X448`, `"raw-public"`/`"raw-secret"`/`"raw-seed"` key formats, `getPublicKey()`, and `SubtleCrypto.supports()`).

Outbound `WebSocket` (`ws:`/`wss:`) and `EventSource` share the host proxy's SSRF pinning, TLS verification, and `outbound` policy rules, with `EventSource` supporting `Last-Event-ID` reconnection and retry timing. Configure per-tenant limits in `jam.json` using `outbound.max_websockets` (default `16`, range `1`–`256`) and `cache: { max_bytes, max_entries } | false` (default `16mb` / `2048` entries, max `256mb` / `65536`).

```jsonc
{
  "cache": { "max_bytes": "16mb", "max_entries": 2048 },
  "outbound": { "max_websockets": 16 }
}
```

```ts
const cache = await caches.open("api");
const compressed = new Blob(["hello"]).stream().pipeThrough(new CompressionStream("brotli"));
const ok = SubtleCrypto.supports("digest", "SHA3-256");
```
