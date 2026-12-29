export default {
  async fetch(req: Request): Promise<Response> {
    const a = 42;
    const b = 10;
    const c = (a + b) * 2 - 4;
    const m = c % 7;
    const neg = -m;
    return new Response(c + "," + m + "," + neg);
  }
};
