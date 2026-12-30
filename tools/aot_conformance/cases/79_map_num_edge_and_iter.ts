function sumValues(m: Map<number, string>): number {
  let count = 0;
  for (const [, v] of m.entries()) {
    count += v.length;
  }
  return count;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const m = new Map<number, string>();
    m.set(-0, "zero");
    m.set(NaN, "nan");
    m.set(1, "one");
    m.set(2, "two");
    const hasPosZero = m.has(+0);
    const gotPosZero = m.get(+0) ?? "missing";
    const gotNan = m.get(NaN) ?? "missing";
    const isCanonPosZero: boolean[] = [];
    const pairs: string[] = [];
    for (const [k, v] of m) {
      if (k === 0) isCanonPosZero.push(Object.is(k, +0));
      pairs.push(`${k}=${v}`);
    }

    const fe: string[] = [];
    m.forEach((v, k) => {
      fe.push(`${k}:${v}`);
    });

    // Live mutation during iteration: deleting a later entry skips it, adding visits it.
    const live = new Map<string, number>();
    live.set("a", 1).set("b", 2).set("c", 3);
    const seen: string[] = [];
    for (const [k, v] of live) {
      seen.push(`${k}${v}`);
      if (k === "a") {
        live.delete("b");
        live.set("d", 4);
      }
    }

    // Live mutation during iteration: clear() then set() still visits new entry.
    const cleared = new Map([["a", 1], ["b", 2]]);
    const afterClearSeen: string[] = [];
    for (const [k, v] of cleared) {
      afterClearSeen.push(`${k}${v}`);
      if (k === "a") {
        cleared.clear();
        cleared.set("c", 3);
      }
    }

    return Response.json({
      hasPosZero,
      gotPosZero,
      gotNan,
      isCanonPosZero,
      pairs,
      fe,
      seen,
      afterClearSeen,
      helperLen: sumValues(m),
      sz: m.size,
      liveSz: live.size,
    });
  },
};
