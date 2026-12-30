function invert(b: boolean): boolean {
  let cur = b;
  for (let i = 0; i < 3; i++) {
    cur = !cur;
  }
  return cur;
}
export default {
  async fetch(req: Request): Promise<Response> {
    const body = JSON.parse((await req.text()) || "{}");
    return new Response(String(invert(body.b)));
  }
};
