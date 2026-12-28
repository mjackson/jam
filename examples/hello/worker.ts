export default {
  async fetch(req: Request): Promise<Response> {
    if (req.url === "/health") {
      return new Response("ok", { status: 200 });
    }
    return new Response("Hello from jam! You requested " + req.url);
  },
};
