export default {
  async fetch(req: Request): Promise<Response> {
    const nanV = Number("nope");
    const infV = 1 / 0;
    const negInfV = -1 / 0;
    const negZero = -0;
    const huge = 9007199254740992; // 2^53
    const maxSafe = 9007199254740991; // 2^53 - 1
    return Response.json({
      nNan: { a: Number.isNaN(nanV), b: Number.isNaN(1), c: Number.isNaN("nope") },
      nFin: { a: Number.isFinite(42), b: Number.isFinite(infV), c: Number.isFinite(nanV), d: Number.isFinite("42") },
      nInt: { a: Number.isInteger(5), b: Number.isInteger(5.5), c: Number.isInteger(huge), d: Number.isInteger(infV), e: Number.isInteger(nanV), f: Number.isInteger("5") },
      nSafe: { a: Number.isSafeInteger(maxSafe), b: Number.isSafeInteger(huge), c: Number.isSafeInteger(-maxSafe), d: Number.isSafeInteger(1.5), e: Number.isSafeInteger(nanV), f: Number.isSafeInteger(true) },
      gNan: { a: isNaN(nanV), b: isNaN(123) },
      gFin: { a: isFinite(123), b: isFinite(negInfV) },
      signs: { a: Math.sign(-5), b: Math.sign(5), c: Math.sign(0), d: 1 / Math.sign(negZero), e: Number.isNaN(Math.sign(nanV)) },
      clz: [Math.clz32(0), Math.clz32(1), Math.clz32(-1), Math.clz32(16), Math.clz32(nanV), Math.clz32(infV), Math.clz32(9007199254740994), Math.clz32(1e20)],
      imul: [Math.imul(2, 4), Math.imul(-1, 8), Math.imul(0xffffffff, 5), Math.imul(nanV, 5), Math.imul(9007199254740994, 3), Math.imul(-9007199254740994, 1), Math.imul(1e20, 1)],
    });
  }
};
