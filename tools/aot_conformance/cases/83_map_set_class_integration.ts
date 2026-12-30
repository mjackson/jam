class Counter {
  counts: Map<string, number>;
  seen: Set<string>;
  constructor() {
    this.counts = new Map<string, number>();
    this.seen = new Set<string>();
  }
  hit(key: string): number {
    const cur = this.counts.get(key) ?? 0;
    const next = cur + 1;
    this.counts.set(key, next);
    this.seen.add(key);
    return next;
  }
  uniqueCount(): number {
    return this.seen.size;
  }
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const c = new Counter();
    const r1 = c.hit("home");
    const r2 = c.hit("about");
    const r3 = c.hit("home");
    const r4 = c.hit("home");
    const entries: string[] = [];
    for (const [k, v] of c.counts) {
      entries.push(`${k}:${v}`);
    }
    return Response.json({
      r1,
      r2,
      r3,
      r4,
      unique: c.uniqueCount(),
      entries,
    });
  },
};
