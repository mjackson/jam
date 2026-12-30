export default {
  async fetch(req: Request): Promise<Response> {
    const data = JSON.parse(req.body || "{}");
    return new Response(String(data.a + data.b));
  }
};
