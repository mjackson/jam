export default {
  async fetch(req: Request): Promise<Response> {
    return new Response(req.method + ":" + req.url, { status: 201, headers: { "content-type": "text/plain" } });
  }
};
