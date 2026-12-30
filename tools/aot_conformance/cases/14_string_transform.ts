export default {
  async fetch(req: Request): Promise<Response> {
    const s = "  Hello World\t\n";
    const t = s.trim();
    return new Response(t + "|" + t.toLowerCase() + "|" + t.toUpperCase());
  }
};
