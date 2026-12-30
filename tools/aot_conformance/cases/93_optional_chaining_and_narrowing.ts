class Box {
  val: number;
  label?: string;
  constructor(v: number, l?: string) {
    this.val = v;
    this.label = l;
  }
  scale(k: number): number {
    return this.val * k;
  }
}

function getBox(flag: boolean): Box | null | undefined {
  if (flag) {
    return new Box(6, "hi");
  }
  return null;
}

async function getOptNum(flag: boolean): Promise<number | undefined> {
  if (flag) {
    return 21;
  }
  return undefined;
}

function describe(x: string | null | undefined): string {
  if (x != null) {
    return "val:" + x;
  }
  return "none";
}

function strictDescribe(x: string | null | undefined): string {
  if (x !== null && x !== undefined) {
    return "ok:" + x;
  }
  return "empty";
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const b1 = getBox(true);
    const b2 = getBox(false);
    const s1 = b1?.label;
    const s2 = b2?.label;
    const len1 = s1?.length ?? -1;
    const len2 = s2?.length ?? -1;
    const sc1 = b1?.scale(7) ?? -1;
    const sc2 = b2?.scale(7) ?? -1;
    const n1 = await getOptNum(true);
    const n2 = await getOptNum(false);
    return Response.json({
      len1,
      len2,
      sc1,
      sc2,
      n1: n1 ?? -1,
      n2: n2 ?? -1,
      d1: describe(s1),
      d2: describe(s2),
      d3: strictDescribe(s1),
      d4: strictDescribe(null),
      b1v: b1?.val ?? -1,
      b2v: b2?.val ?? -1,
    });
  },
};
