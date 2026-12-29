Add WebCrypto (`globalThis.crypto`, `Crypto`, `SubtleCrypto`, and `CryptoKey`) and `QuotaExceededError`. Workers can now call `crypto.getRandomValues`, `crypto.randomUUID` (including as a pure-AOT intrinsic with zero QuickJS fallback), and `crypto.subtle` (`digest`, `sign`, `verify`, `encrypt`, `decrypt`, `generateKey`, `importKey`, `exportKey`, `deriveBits`, `deriveKey`, `wrapKey`, and `unwrapKey`) for SHA-1/256/384/512, HMAC, AES-GCM/CBC/CTR/KW, RSA-PSS, RSASSA-PKCS1-v1_5, RSA-OAEP, ECDSA/ECDH (P-256, P-384, P-521), Ed25519, X25519, HKDF, and PBKDF2 with raw, SPKI, PKCS#8, and JWK formats.

```ts
const id = crypto.randomUUID();
const digest = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(id));
```
