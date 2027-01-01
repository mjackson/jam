export default {
  async fetch(_req: Request): Promise<Response> {
    const fn = () => 1;

    // Comma placement: leading, middle, trailing, all omitted
    const leadOmit = { a: undefined, b: fn, c: 3, d: "ok" };
    const midOmit = { a: 1, b: undefined, c: fn, d: 4 };
    const trailOmit = { a: 1, b: "x", c: undefined, d: fn };
    const allOmit = { a: undefined, b: fn, c: undefined };

    // Special numbers: -0, NaN, +/-Infinity
    const nums = {
      negZero: -0,
      posZero: 0,
      nan: NaN,
      inf: Infinity,
      ninf: -Infinity,
      arr: [-0, NaN, Infinity, -Infinity, undefined, fn, 1],
    };

    // Lone surrogates & valid surrogate pair (constructed at runtime so UTF-16 code units are exact)
    const loneHi = String.fromCharCode(0xD800);
    const loneLo = String.fromCharCode(0xDC00);
    const surrogates = {
      hi: loneHi,
      lo: loneLo,
      mid: "a" + String.fromCharCode(0xD83D) + "b",
      pair: JSON.parse('"\\uD83D\\uDE00"'),
    };

    // toJSON methods
    const withToJson = {
      v: 1,
      toJSON() {
        return { replaced: true, n: -0, bad: NaN };
      },
    };
    const nestedToJson = {
      keep: 10,
      drop: {
        toJSON() {
          return undefined;
        },
      },
      child: withToJson,
    };

    // Cyclic fallback
    const cyc: any = { a: 1 };
    cyc.self = cyc;
    let cycErr = "none";
    try {
      JSON.stringify(cyc);
    } catch (e: any) {
      cycErr = e.name;
    }

    return Response.json({
      lead: JSON.stringify(leadOmit),
      mid: JSON.stringify(midOmit),
      trail: JSON.stringify(trailOmit),
      all: JSON.stringify(allOmit),
      nums: JSON.stringify(nums),
      surrogates: JSON.stringify(surrogates),
      nested: JSON.stringify(nestedToJson),
      cycErr,
    });
  },
};
