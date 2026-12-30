export default {
  async fetch(req: Request): Promise<Response> {
    const url = new URL(req.url, "http://localhost");

    if (url.pathname === "/greet") {
      const name = url.searchParams.get("name") ?? "world";
      const body = JSON.stringify({
        greeting: `Hello, ${name}!`,
        encoded: btoa(name),
      });
      return new Response(body, {
        status: 200,
        headers: { "content-type": "application/json; charset=utf-8" },
      });
    }

    if (req.method === "POST" && url.pathname === "/echo") {
      const body = await req.text();
      const bytes = new TextEncoder().encode(body);
      return new Response(
        JSON.stringify({ bytes: bytes.byteLength, body }),
        { status: 200, headers: { "content-type": "application/json; charset=utf-8" } },
      );
    }

    return new Response("Not Found", {
      status: 404,
      headers: { "content-type": "text/plain; charset=utf-8" },
    });
  },
};
