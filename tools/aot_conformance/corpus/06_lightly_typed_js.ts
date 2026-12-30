export default {
  async fetch(req: Request): Promise<Response> {
    const raw = req.body || "{}";
    const data = JSON.parse(raw);
    const label = data.label;
    const out = String(label) + ":" + String(data.a + data.b);
    return new Response(out);
  },
};
