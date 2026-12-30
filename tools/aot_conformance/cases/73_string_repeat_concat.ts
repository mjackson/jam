export default {
  async fetch(_req: Request): Promise<Response> {
    const s = "ab";
    const r0 = s.repeat(0);
    const rNegZero = s.repeat(-0.0);
    const rNegFrac = s.repeat(-0.5);
    const rEmptyNegFrac = "".repeat(-0.5);
    const r3 = s.repeat(3);
    const rNan = s.repeat(NaN);
    const rFrac = s.repeat(2.9);
    const rEmptyBig = "".repeat(100000);
    let negErr = "";
    try {
      "a".repeat(-1);
    } catch (e) {
      negErr = e.name;
    }
    let emptyNegErr = "";
    try {
      "".repeat(-1);
    } catch (e) {
      emptyNegErr = e.name;
    }
    let infErr = "";
    try {
      "a".repeat(Infinity);
    } catch (e) {
      infErr = e.name;
    }
    const joined = s.concat("-", "c", 1, true);
    const emptyCat = "".concat();
    return Response.json({
      r0,
      rNegZero,
      rNegFrac,
      rEmptyNegFrac,
      r3,
      rNan,
      rFrac,
      rEmptyBigLen: rEmptyBig.length,
      negErr,
      emptyNegErr,
      infErr,
      joined,
      emptyCat,
    });
  },
};
