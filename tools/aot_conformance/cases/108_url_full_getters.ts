export default {
  async fetch(_req: Request): Promise<Response> {
    const u = new URL("https://user:pass@example.com:8443/a/b?k=1&v=2#frag");
    const rel = new URL("../other?z=9", "https://api.example.com/v1/items/1");

    let badUrl = "";
    try {
      const _b = new URL("not a url");
      badUrl = _b.href;
    } catch (e) {
      badUrl = e.name;
    }

    return Response.json({
      href: u.href,
      str: u.toString(),
      origin: u.origin,
      protocol: u.protocol,
      username: u.username,
      password: u.password,
      host: u.host,
      hostname: u.hostname,
      port: u.port,
      pathname: u.pathname,
      search: u.search,
      hash: u.hash,
      relHref: rel.href,
      badUrl,
    });
  },
};
