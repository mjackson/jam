export default {
  async fetch(req: Request): Promise<Response> {
    return new Response(req.method + ":" + req.body, { status: 201, headers: { "content-type": "text/plain" } });
  }
};
