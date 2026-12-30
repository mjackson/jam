export default {
  async fetch(_req: Request): Promise<Response> {
    const bset = new Set<boolean>();
    bset.add(true).add(false).add(true);
    const bmap = new Map<boolean, number>();
    bmap.set(true, 100).set(false, 200);

    const raw = ["red", "blue", "red", "green", "blue", "yellow"];
    const seen = new Set(raw);
    const unique: string[] = [];
    for (const s of seen) unique.push(s);

    const bytes = new Uint8Array([1, 2, 2, 3, 1]);
    const bUniq = new Set(bytes);

    return Response.json({
      bsetSz: bset.size,
      bsetHasF: bset.has(false),
      bt: bmap.get(true) ?? -1,
      bf: bmap.get(false) ?? -1,
      unique,
      bUniqSz: bUniq.size,
      bUniqHas3: bUniq.has(3),
    });
  },
};
