type Pair = { k: string; rank: number };

export default {
  async fetch(_req: Request): Promise<Response> {
    const m = new Map<number, string>();
    m.set(NaN, "nan-val");
    m.set(-0, "zero-val");
    m.set(1, "one");
    m.delete(1);
    m.set(1, "one-new");
    const mKeys: number[] = [];
    for (const [k, _v] of m) {
      mKeys.push(k);
    }

    const mutMap = new Map<number, number>();
    mutMap.set(1, 10);
    mutMap.set(2, 20);
    mutMap.set(3, 30);
    let mutSum = 0;
    for (const [k, v] of mutMap) {
      mutSum += v;
      if (k === 1) {
        mutMap.delete(2);
        mutMap.set(4, 40);
      }
    }

    const s = new Set<number>();
    s.add(NaN);
    s.add(NaN);
    s.add(-0);
    s.add(0);

    const items: Pair[] = [
      { k: "a", rank: 2 },
      { k: "b", rank: 1 },
      { k: "c", rank: 2 },
      { k: "d", rank: 1 },
      { k: "e", rank: 3 },
      { k: "f", rank: 2 },
      { k: "g", rank: 1 },
    ];
    items.sort((x: Pair, y: Pair) => x.rank - y.rank);
    const order = items.map((p: Pair) => p.k).join(",");

    return Response.json({
      hasNan: m.has(NaN),
      nanVal: m.get(NaN) ?? "",
      zeroVal: m.get(0) ?? "",
      zeroKeyIsPos: Object.is(mKeys[1], 0),
      mSize: m.size,
      mLastKey: mKeys[mKeys.length - 1],
      mutSum,
      mutSize: mutMap.size,
      sSize: s.size,
      order,
    });
  },
};
