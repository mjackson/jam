import config from "./config.json";
import { verifyBearer, sha256Hex } from "./auth";

interface GatewayBody {
  target: string;
  tag: string;
}

export default {
  async fetch(req: Request): Promise<Response> {
    const auth = req.headers.get("authorization") ?? "";
    const ok = await verifyBearer(auth, config.prefix, config.tokenHash);
    if (!ok) {
      const h = new Headers();
      h.set("content-type", "application/json");
      h.set("cache-control", config.cacheControl);
      h.set("x-gateway", config.gateway);
      return new Response(JSON.stringify({ error: "unauthorized" }), {
        status: 401,
        headers: h,
      });
    }
    const payload: GatewayBody = await req.json();
    const tagHash = await sha256Hex(payload.tag);
    const upstream = await fetch(payload.target);
    const upstreamBody = await upstream.text();
    const h = new Headers();
    h.set("content-type", "application/json");
    h.set("cache-control", config.cacheControl);
    h.set("x-gateway", config.gateway);
    return new Response(
      JSON.stringify({
        gateway: config.gateway,
        status: upstream.status,
        tagHash: tagHash.slice(0, 12),
        upstreamBody,
      }),
      { status: 200, headers: h },
    );
  },
};
