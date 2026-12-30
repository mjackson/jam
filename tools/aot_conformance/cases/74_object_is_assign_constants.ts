export default {
  async fetch(_req: Request): Promise<Response> {
    const isPosNegZero = Object.is(+0, -0);
    const isNegNegZero = Object.is(-0, -0);
    const isNanNan = Object.is(NaN, NaN);
    const isStrEq = Object.is("hi", "hi");
    const isStrNe = Object.is("hi", "bye");
    const isBoolEq = Object.is(true, true);
    const isBoolNe = Object.is(true, false);
    const isCross = Object.is(1, "1");
    const bEq = true === true;
    const bNe = true !== false;
    const bLoose = false == false;

    const target = { a: 1, b: 2, c: 3 };
    const merged = Object.assign(target, { b: 20 }, { c: 30, a: 10 });
    const evalT = { a: 1, b: 2 };
    Object.assign(evalT, { a: 10 }, { b: evalT.a });

    const arrN = [1, 2];
    const arrB = [true, false];
    const u8 = new Uint8Array([1, 2]);
    return Response.json({
      isPosNegZero,
      isNegNegZero,
      isNanNan,
      isStrEq,
      isStrNe,
      isBoolEq,
      isBoolNe,
      isCross,
      bEq,
      bNe,
      bLoose,
      target,
      merged,
      evalT,
      arrCheck: [
        Array.isArray(arrN),
        Array.isArray(arrB),
        Array.isArray(u8),
        Array.isArray("str"),
        Array.isArray(42),
        Array.isArray(target),
      ],
      numConsts: [
        Number.MAX_SAFE_INTEGER === 9007199254740991,
        Number.MIN_SAFE_INTEGER === -9007199254740991,
        Number.MAX_SAFE_INTEGER - 9007199254740990 === 1,
        Number.EPSILON === 2.220446049250313e-16,
        1 + Number.EPSILON > 1,
        1 + Number.EPSILON / 2 === 1,
      ],
      numChecks: [
        Number.isFinite(Number.POSITIVE_INFINITY),
        Number.isFinite(Number.NEGATIVE_INFINITY),
        Number.isNaN(Number.NaN),
        Number.MAX_VALUE > 1e300,
        Number.MIN_VALUE > 0,
      ],
      mathConsts: [
        Math.PI === 3.141592653589793,
        Math.E === 2.718281828459045,
        Math.LN2 === 0.6931471805599453,
        Math.LN10 === 2.302585092994046,
        Math.SQRT2 === 1.4142135623730951,
        Math.SQRT1_2 === 0.7071067811865476,
      ],
      mathDigits: [
        Math.round((Math.PI - 3.14159265358979) * 1e15),
        Math.round((Math.E - 2.71828182845904) * 1e14),
        Math.round((Math.SQRT2 - 1.41421356237309) * 1e15),
        Math.round((Math.SQRT1_2 - 0.70710678118654) * 1e15),
      ],
    });
  },
};
