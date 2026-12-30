export default {
  async fetch(req: Request): Promise<Response> {
    const data = JSON.parse((await req.text()) || "{}");
    return new Response(String(data.a + data.b));
  }
};
