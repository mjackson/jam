function side(v: number, log: string[]): number {
  log.push("eval");
  return v;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const a: number | null | undefined = null;
    const b: number | null | undefined = undefined;
    const c: number | null | undefined = 0;
    const d: number | null | undefined = NaN;
    const s: string | null | undefined = "";
    const log: string[] = [];
    const r1 = c ?? side(99, log);
    const r2 = a ?? side(7, log);
    const r3 = d ?? side(55, log);
    return Response.json({
      nEqU: a === b,
      nLooseU: a == b,
      nNeqU: a !== b,
      nLooseNeqU: a != b,
      nNull: a === null,
      bUndef: b === undefined,
      cZero: c === 0,
      tA: typeof a,
      tB: typeof b,
      tC: typeof c,
      tS: typeof s,
      trA: !!a,
      trB: !!b,
      trC: !!c,
      trD: !!d,
      trS: !!s,
      trNan: !!NaN,
      r1,
      r2,
      r3,
      r3IsNan: Number.isNaN(r3),
      evals: log.length,
    });
  },
};
