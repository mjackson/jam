type Order = {
  sku: string;
  qty: number;
  note?: string;
};

export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://localhost");
    if (req.method === "GET" && u.pathname === "/health") {
      return Response.json({ ok: true, origin: u.origin });
    }
    if (req.method === "POST" && u.pathname === "/orders") {
      let order: Order = { sku: "", qty: 0 };
      try {
        order = JSON.parse(req.body);
      } catch (e) {
        return Response.json({ error: e.name }, { status: 400 });
      }
      const sp = new URLSearchParams(u.search);
      const region = sp.get("region") ?? "us";
      const h = new Headers({ "x-sku": order.sku });
      h.append("x-sku", region);
      return Response.json({
        sku: order.sku,
        qty: order.qty,
        note: order.note ?? "none",
        tag: h.get("X-SKU") ?? "",
      }, { status: 201 });
    }
    const redir = Response.redirect("https://example.com/fallback", 302);
    return Response.json({ status: redir.status, location: redir.headers.get("location") ?? "" }, { status: 404 });
  },
};
