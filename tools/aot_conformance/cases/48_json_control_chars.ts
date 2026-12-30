export default {
  async fetch(req: Request): Promise<Response> {
    const s = "a\bb\fc\nd\re\tf\u0001\u001f\"\\";
    return new Response(JSON.stringify({ s }));
  }
};
