export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://localhost");
    if (req.method === "GET" && u.pathname === "/health") {
      return Response.json({ ok: true, path: u.pathname });
    }
    if (req.method === "GET" && u.pathname === "/search") {
      const q = u.searchParams.get("q") ?? "";
      return Response.json({ ok: true, query: q, origin: u.origin });
    }
    if (u.pathname === "/health") {
      return new Response("Method Not Allowed", { status: 405 });
    }
    return Response.json({ ok: false, error: "not_found" }, { status: 404 });
  },
};
