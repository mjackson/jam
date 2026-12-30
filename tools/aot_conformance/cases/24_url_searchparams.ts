export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://localhost");
    const name = u.searchParams.get("name") ?? "world";
    const missing = u.searchParams.get("nope") ?? "fallback";
    const sp = u.searchParams;
    const n = Number(sp.get("n") ?? "0");
    return new Response(JSON.stringify({ path: u.pathname, search: u.search, name: name, missing: missing, n: n }));
  }
};
