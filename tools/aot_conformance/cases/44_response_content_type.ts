export default {
  async fetch(req: Request): Promise<Response> {
    if (req.url === "/plain") {
      return new Response("hello", { status: 200, headers: { "content-type": "text/plain; charset=utf-8" } });
    }
    if (req.url === "/html") {
      return new Response("<h1>hi</h1>", { status: 201, headers: { "Content-Type": "text/html; charset=utf-8" } });
    }
    return new Response("{\"ok\":true}");
  }
};
