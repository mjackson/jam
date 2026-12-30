function pickQuery(u: URL, k: string): string | null {
  return u.searchParams.get(k);
}

function lookupScore(m: Map<string, number>, k: string): number | undefined {
  return m.get(k);
}

function findEven(xs: number[]): number | undefined {
  return xs.find((x: number) => x % 2 === 0);
}

export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url);
    const qa = pickQuery(u, "a");
    const qm = pickQuery(u, "missing");
    const m = new Map<string, number>();
    m.set("k1", 10);
    const s1 = lookupScore(m, "k1");
    const s2 = lookupScore(m, "k2");
    const e1 = findEven([1, 3, 4, 7]);
    const e2 = findEven([1, 3, 5]);
    return Response.json({
      qa: qa ?? "def",
      qmNull: qm === null,
      qmUndef: qm === undefined,
      s1: s1 ?? -1,
      s2Undef: s2 === undefined,
      s2Null: s2 === null,
      e1: e1 ?? -1,
      e2Undef: e2 === undefined,
    });
  },
};
