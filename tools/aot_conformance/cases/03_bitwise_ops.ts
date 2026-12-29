export default {
  async fetch(req: Request): Promise<Response> {
    const a = 13;
    const b = 6;
    const r1 = a & b;
    const r2 = a | b;
    const r3 = a ^ b;
    const r4 = b << 2;
    const r5 = (-8) >> 1;
    const r6 = (-1) >>> 28;
    const r7 = ~5;
    return new Response([r1, r2, r3, r4, r5, r6, r7].length + ":" + r1 + "," + r2 + "," + r3 + "," + r4 + "," + r5 + "," + r6 + "," + r7);
  }
};
