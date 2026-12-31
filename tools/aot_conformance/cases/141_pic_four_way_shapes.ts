function readVal(o: any): number {
  return o.val;
}

function writeVal(o: any, v: number): number {
  o.val = v;
  return o.val;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const s0 = { val: 1 };
    const s1 = { a: 10, val: 2 };
    const s2 = { a: 10, b: 20, val: 3 };
    const s3 = { a: 10, b: 20, c: 30, val: 4 };
    const s4 = { x: 99, y: 88, z: 77, w: 66, val: 5 };
    const items: any[] = [s0, s1, s2, s3, s4];

    const before: number[] = [];
    const after: number[] = [];
    let total = 0;

    for (let round = 0; round < 3; round++) {
      for (let i = 0; i < items.length; i++) {
        const cur = readVal(items[i]);
        if (round === 0) before.push(cur);
        const next = writeVal(items[i], cur + (i + 1) * 10);
        if (round === 2) after.push(next);
        total += next;
      }
    }

    return Response.json({ before, after, total });
  },
};
