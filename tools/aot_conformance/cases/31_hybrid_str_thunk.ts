function normalize(s: string): string {
  return s.trim().toLowerCase();
}
export default {
  async fetch(req: Request): Promise<Response> {
    const body = JSON.parse(req.body || "{}");
    return new Response(normalize(body.s));
  }
};
