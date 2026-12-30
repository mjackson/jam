export default {
  async fetch(_req: Request): Promise<Response> {
    const s = new Set([3, 1, 2, 1, -0, NaN, NaN]);
    s.add(4).add(2);
    const sz1 = s.size;
    const hasPosZero = s.has(+0);
    const hasNegZero = s.has(-0);
    const hasNan = s.has(NaN);
    const has99 = s.has(99);

    const del1 = s.delete(1);
    const del1Again = s.delete(1);
    s.add(1);

    const vals: string[] = [];
    const zeroIsPos: boolean[] = [];
    for (const v of s) {
      if (v === 0) zeroIsPos.push(Object.is(v, +0));
      vals.push(String(v));
    }

    let feSum = 0;
    s.forEach((v) => {
      if (Number.isFinite(v)) feSum += v;
    });

    const ks: string[] = [];
    for (const k of s.keys()) ks.push(String(k));
    const vs: string[] = [];
    for (const v of s.values()) vs.push(String(v));

    const jsonS = JSON.stringify(s);
    const keysS = Object.keys(s);
    s.clear();

    const sStr = new Set<string>();
    sStr.add("x").add("y").add("x");

    // Live mutation during iteration: clear() then add() still visits new entry.
    const sLive = new Set(["a", "b"]);
    const sLiveSeen: string[] = [];
    for (const v of sLive) {
      sLiveSeen.push(v);
      if (v === "a") {
        sLive.clear();
        sLive.add("c");
      }
    }

    return Response.json({
      sz1,
      hasPosZero,
      hasNegZero,
      hasNan,
      has99,
      del1,
      del1Again,
      vals,
      zeroIsPos,
      feSum,
      ks,
      vs,
      jsonS,
      keysS,
      afterClear: s.size,
      sStrHasY: sStr.has("y"),
      sStrSz: sStr.size,
      sLiveSeen,
    });
  },
};
