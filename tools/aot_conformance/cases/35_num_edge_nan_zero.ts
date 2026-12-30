export default {
  async fetch(req: Request): Promise<Response> {
    const nan = 0 / 0;
    const inf = 1 / 0;
    const ninf = -1 / 0;
    const r1 = Math.round(-0.5);
    const r2 = Math.min(nan, 5);
    const r3 = Math.max(nan, 5);
    return new Response(JSON.stringify({ eq: nan === nan, r1, r2, r3, ip: inf > 0, np: ninf < 0 }));
  }
};
