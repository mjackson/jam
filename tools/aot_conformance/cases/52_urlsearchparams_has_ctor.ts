export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://localhost");
    const hasA = u.searchParams.has("a");
    const hasMissing = u.searchParams.has("missing");
    const sp = new URLSearchParams("x=1&y=hello%20jam");
    const hasX = sp.has("x");
    const y = sp.get("y") ?? "";
    const emptyHas = new URLSearchParams("").has("x");
    return Response.json({ hasA, hasMissing, hasX, y, emptyHas });
  }
};
