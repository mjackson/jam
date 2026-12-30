class Leaf {
  value: number;
  constructor(v: number) { this.value = v; }
  doubled(): number { return this.value * 2; }
}

type Node = {
  leaf?: Leaf;
  tag?: string;
};

export default {
  async fetch(_req: Request): Promise<Response> {
    const z: number | null = 0;
    const e: string | null = "";
    const f: boolean | null = false;
    const n: number | null = NaN;
    const miss: string | undefined = undefined;

    let sideCalls = 0;
    const bump = (v: number): number => {
      sideCalls += 1;
      return v;
    };

    const a: Node = { leaf: new Leaf(21), tag: "ok" };
    const b: Node = {};
    const c: Leaf | null = null;

    const aVal = a.leaf?.value ?? bump(99);
    const bVal = b.leaf?.value ?? -1;
    const cVal = c?.value ?? -2;
    const aDbl = a.leaf?.doubled() ?? bump(88);
    const bDbl = b.leaf?.doubled() ?? -1;
    const cDbl = c?.doubled() ?? -3;

    const chained = miss ?? e ?? "fallback";
    const prec = (z ?? 5) || 12;

    let narrowed = "none";
    const tag = a.tag;
    if (tag !== null && tag !== undefined) {
      if (tag.length > 0) {
        narrowed = tag;
      }
    }

    return Response.json({
      z: z ?? 9,
      e: e ?? "fb",
      f: f ?? true,
      n: String(n ?? 7),
      m: miss ?? "def",
      aVal,
      bVal,
      cVal,
      aDbl,
      bDbl,
      cDbl,
      chained,
      prec,
      sideCalls,
      narrowed,
    });
  },
};
