function readTagAndX(o: any): string {
  if (o === null || typeof o !== "object") {
    return "prim:" + String(o);
  }
  return o.tag + "=" + String(o.x);
}

function forwardRead(o: any): string {
  return readTagAndX(o);
}

function sumX(items: any[]): number {
  let s = 0;
  for (let i = 0; i < items.length; i++) {
    const it = items[i];
    if (it && typeof it.x === "number") {
      s += it.x;
    }
  }
  return s;
}

function pickWeight(o: any): number {
  return o.x * 2 + (typeof o.y === "number" ? o.y : 0);
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const s1 = { tag: "s1", x: 1 };
    const s2 = { x: 2, tag: "s2" };
    const s3 = { tag: "s3", x: 3, a: 10 };
    const s4 = { a: 20, tag: "s4", x: 4 };
    const s5 = { tag: "s5", x: 5, y: 1, b: true };
    const s6 = { y: 2, b: false, tag: "s6", x: 6 };
    const s7 = { tag: "s7", x: 7, c: "k", d: 9 };
    const s8 = { d: 8, c: "m", x: 8, tag: "s8", e: 11 };

    const all: any[] = [s1, s2, s3, s4, s5, s6, s7, s8];
    const tags = all.map((it) => forwardRead(it));
    const fallback = [forwardRead(null), forwardRead(42), forwardRead({ tag: "only" })];
    const total = sumX(all);
    const weights = [pickWeight(s1), pickWeight(s2), pickWeight(s5), pickWeight(s6), pickWeight(s8)];
    return Response.json({ tags, fallback, total, weights });
  },
};
