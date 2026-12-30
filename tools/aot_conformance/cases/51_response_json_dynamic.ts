export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://localhost");
    if (u.pathname === "/ok") {
      return Response.json({ ok: true, n: 42 });
    }
    if (u.pathname === "/err") {
      return Response.json(
        { err: "nope" },
        { status: 400, headers: { "Content-Type": "application/problem+json" } },
      );
    }
    const code = u.pathname === "/created" ? 201 : 418;
    const ct = u.pathname === "/created" ? "text/plain; charset=utf-8" : "text/html";
    return new Response("code=" + code, { status: code, headers: { "content-type": ct } });
  }
};
