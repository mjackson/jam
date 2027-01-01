function loopI32Overflow(base: number, iters: number): number {
  let acc = base;
  for (let i = 0; i < iters; i++) {
    acc = acc + 1;
  }
  return acc;
}

function negI32Overflow(base: number, iters: number): number {
  let acc = base;
  for (let i = 0; i < iters; i++) {
    acc = acc - 1;
  }
  return acc;
}

function mulOverflow(a: number, b: number): number {
  return a * b;
}

function specAdd(x: any, y: any): any {
  return x + y;
}

function specScale(v: number, k: number): number {
  return v * k;
}

function cmpNan(v: number): boolean[] {
  return [
    v < 1,
    v <= 1,
    v > 1,
    v >= 1,
    v === v,
    v !== v,
    !(v < 1),
    v === 0,
  ];
}

function negZeroTag(x: number): string {
  if (Object.is(x, -0)) return "-0";
  if (Object.is(x, 0)) return "+0";
  return String(x);
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const posOv = loopI32Overflow(2147483645, 5);
    const negOv = negI32Overflow(-2147483646, 5);
    const mulOv = mulOverflow(50000, 50000);
    const negZero = 0 * -1;
    const pz = negZero + 0;
    const nz = negZero + -0;
    const negDiv = 1 / negZero;
    const posDiv = 1 / 0;
    const deoptLoop: any[] = [];
    const inputs: any[] = [1, 2.5, "x", NaN, 4];
    for (let i = 0; i < inputs.length; i++) {
      const r = specAdd(inputs[i], 3);
      deoptLoop.push(typeof r === "number" && Number.isNaN(r) ? "NaN" : r);
    }
    const sc = [
      negZeroTag(specScale(-5, 0)),
      negZeroTag(specScale(0, 5)),
      negZeroTag(specScale(0, -0)),
      negZeroTag(negZero),
      negZeroTag(pz),
      negZeroTag(nz),
    ];
    return Response.json({
      posOv,
      negOv,
      mulOv,
      isNegZero: Object.is(negZero, -0),
      isPosZero: Object.is(negZero, 0),
      negInf: negDiv === -Infinity,
      posInf: posDiv === Infinity,
      sc,
      nan: cmpNan(NaN),
      zero: cmpNan(0),
      deoptLoop,
    });
  },
};
