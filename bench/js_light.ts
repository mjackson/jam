const cfg = new Proxy(
  { service: "js-light" },
  {
    get(target, key) {
      return Reflect.get(target, key);
    },
  },
);

export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://localhost");
    const name = u.searchParams.get("name") ?? "world";
    const body = JSON.stringify({
      service: cfg.service,
      path: u.pathname,
      name,
    });
    return new Response(body, {
      status: 200,
      headers: { "content-type": "application/json; charset=utf-8" },
    });
  },
};
