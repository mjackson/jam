export default {
  async fetch(_req: Request): Promise<Response> {
    const s = "aé😀b";
    const chars: string[] = [];
    for (const ch of s) {
      if (ch === "b") break;
      chars.push(ch);
    }
    const i32 = new Int32Array([10, -2, 30, 40]);
    let sumI = 0;
    for (const v of i32) {
      if (v < 0) continue;
      sumI += v;
    }
    const f64 = new Float64Array([1.5, 2.25, 0.25]);
    let sumF = 0;
    for (const v of f64) {
      sumF += v;
    }
    return Response.json({ chars, count: chars.length, sumI, sumF });
  },
};
