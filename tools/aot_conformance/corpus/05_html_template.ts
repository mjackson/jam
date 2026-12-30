function escapeHtml(s: string): string {
  return s
    .replaceAll("&", "&amp;")
    .replaceAll("<", "&lt;")
    .replaceAll(">", "&gt;")
    .replaceAll('"', "&quot;");
}

export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://localhost");
    const name = u.searchParams.get("name") ?? "world";
    const safe = escapeHtml(name);
    const html = `<!doctype html><html><body><h1>Hello, ${safe}!</h1></body></html>`;
    const headers = new Headers({ "content-type": "text/html; charset=utf-8" });
    return new Response(html, { status: 200, headers });
  },
};
