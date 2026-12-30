interface Pair {
  k: number;
  tag: string;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const pairs: Pair[] = [
      { k: 2, tag: "a" },
      { k: 1, tag: "b" },
      { k: 2, tag: "c" },
      { k: 1, tag: "d" },
      { k: 3, tag: "e" },
      { k: 2, tag: "f" },
    ];
    pairs.sort((p1, p2) => p1.k - p2.k);
    const nums = [5, 1, 4, 2, 3, 2];
    const asc = nums.slice().sort((a, b) => a - b);
    const desc = nums.slice().sort((a, b) => b - a);
    const nanSorted = [3, 1, 2].sort((_a, _b) => NaN);
    const words = ["pear", "fig", "apple", "kiwi", "plum"];
    words.sort((a, b) => a.length - b.length);
    const uDef = new Uint8Array([200, 3, 42, 0, 15, 3]);
    uDef.sort();
    const uDesc = new Uint8Array([200, 3, 42, 0, 15]);
    uDesc.sort((a, b) => b - a);
    const uDefArr: number[] = [];
    for (const b of uDef) uDefArr.push(b);
    const uDescArr: number[] = [];
    for (const b of uDesc) uDescArr.push(b);
    return Response.json({
      pairs,
      asc,
      desc,
      nanSorted,
      words,
      uDef: uDefArr,
      uDesc: uDescArr,
    });
  },
};
