function invert(b: boolean): boolean {
  return !b;
}
export default {
  async fetch(req: Request): Promise<Response> {
    const body = JSON.parse(req.body || "{}");
    return new Response(String(invert(body.b)));
  }
};
