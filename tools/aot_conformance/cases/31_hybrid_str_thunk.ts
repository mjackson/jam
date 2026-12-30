function normalize(s: string): string {
  let out = s.trim().toLowerCase();
  for (let i = 0; i < 2; i++) {
    out += "!";
  }
  return out;
}
export default {
  async fetch(req: Request): Promise<Response> {
    const body = JSON.parse((await req.text()) || "{}");
    return new Response(normalize(body.s));
  }
};
