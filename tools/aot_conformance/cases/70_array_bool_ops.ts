export default {
  async fetch(_req: Request): Promise<Response> {
    const flags: boolean[] = [true, false, true];
    flags.push(false);
    flags[1] = true;
    let tCount = 0;
    for (const f of flags) {
      if (f) tCount += 1;
    }
    const joined = flags.join(",");
    const sliced = flags.slice(1, 3);
    const idxTrue = flags.indexOf(true);
    const idxFalse = flags.indexOf(false);
    const idxMiss = flags.indexOf(false, 4);
    const hasFalse = flags.includes(false);
    const hasFalseFrom4 = flags.includes(false, 4);
    const rev = flags.slice();
    rev.reverse();
    const extra: Array<boolean> = [false, true];
    const cat = [...sliced, ...flags.concat(extra)];
    const filled = flags.slice();
    filled.fill(false, 1, 3);
    const mapped = flags.map((b) => (b ? 1 : 0));
    const filt = flags.filter((b) => b);
    const reduced = flags.reduce((acc, b) => acc + (b ? 1 : 0), 0);
    const anyTrue = flags.some((b) => b);
    const allTrue = flags.every((b) => b);
    const firstFalse = flags.findIndex((b) => !b);
    const empty: Array<boolean> = [];
    return Response.json({
      flags,
      tCount,
      joined,
      sliced,
      idxTrue,
      idxFalse,
      idxMiss,
      hasFalse,
      hasFalseFrom4,
      rev,
      cat,
      filled,
      mapped,
      filt,
      reduced,
      anyTrue,
      allTrue,
      firstFalse,
      emptyLen: empty.length,
      isArr: Array.isArray(flags),
    });
  },
};
