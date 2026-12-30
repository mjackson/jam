export default {
  async fetch(req: Request): Promise<Response> {
    const nan = 0 / 0;
    const inf = 1 / 0;
    const ninf = -1 / 0;
    return new Response(JSON.stringify({ a: nan, b: inf, c: ninf, d: 1.5 }));
  }
};
