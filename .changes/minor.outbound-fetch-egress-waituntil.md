Added SSRF-safe outbound `fetch()` and `ctx.waitUntil()` for workers, proxied through the host process with OpenSSL 3 TLS 1.2+ verification, DNS/IP pinning, streaming request and response bodies, redirect handling, abort propagation, and per-worker `outbound` and `ca_certs` configuration in `jam.json`.

Outbound requests are denied by default until configured in `jam.json`. Private, loopback, link-local, cloud-metadata, and mapped/NAT64 IP ranges are blocked unless `allow_private_ips` is explicitly enabled, and `inject_headers` attaches HTTPS-only credentials in the host process so secrets never enter worker memory and are stripped on cross-origin redirects.

```jsonc
{
  "ca_certs": ["certs/internal-ca.pem"],
  "outbound": {
    "allow": ["api.example.com", "*.partner.example.com:443"],
    "deny": ["internal.example.com"],
    "inject_headers": [
      { "host": "api.example.com", "name": "Authorization", "value": "Bearer token" }
    ]
  }
}
```

```ts
export default {
  async fetch(req: Request, _env: unknown, ctx: { waitUntil(p: Promise<unknown>): void }): Promise<Response> {
    const res = await fetch("https://api.example.com/data", { signal: AbortSignal.timeout(5000) });
    ctx.waitUntil(fetch("https://api.example.com/audit", { method: "POST", body: req.url }));
    return new Response(res.body, { status: res.status, headers: res.headers });
  },
};
```
