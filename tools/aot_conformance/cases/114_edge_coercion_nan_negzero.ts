export default {
  async fetch(_req: Request): Promise<Response> {
    const nz = -0;
    const pz = 0;
    const nan = 0 / 0;
    const pinf = 1 / pz;
    const ninf = 1 / nz;
    return Response.json({
      eqZero: nz === pz,
      objIsZero: Object.is(nz, pz),
      objIsNz: Object.is(nz, -0),
      objIsNan: Object.is(nan, nan),
      nanEq: nan === nan,
      nanNe: nan !== nan,
      strNz: String(nz),
      jsonNz: JSON.stringify(nz),
      signNz: Object.is(Math.sign(nz), -0),
      signPz: Object.is(Math.sign(pz), 0),
      posInf: String(pinf),
      negInf: String(ninf),
      negZeroMul: Object.is(-1 * 0, -0),
      numEmpty: Number(""),
      numWs: Number(" 42 "),
      boolEmpty: !!"",
      boolStr: !!"x",
      concatNz: "" + nz,
    });
  },
};
