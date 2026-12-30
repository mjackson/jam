export default {
  async fetch(req: Request): Promise<Response> {
    const r1 = Math.round(2.5);
    const r2 = Math.floor(-2.2);
    const r3 = Math.ceil(2.1);
    const r4 = Math.trunc(-2.9);
    const r5 = Math.abs(-42);
    const r6 = Math.min(9, 3, 7);
    const r7 = Math.max(9, 3, 7);
    return new Response(r1 + "," + r2 + "," + r3 + "," + r4 + "," + r5 + "," + r6 + "," + r7);
  }
};
