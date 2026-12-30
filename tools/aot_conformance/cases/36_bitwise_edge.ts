export default {
  async fetch(req: Request): Promise<Response> {
    let x = -1;
    const u = x >>> 0;
    const s = 1 << 33;
    let y = 255;
    y &= 15;
    y |= 48;
    y ^= 7;
    y >>= 1;
    y <<= 2;
    return new Response(JSON.stringify([u, s, y, (-100) >> 3, (-100) >>> 3]));
  }
};
