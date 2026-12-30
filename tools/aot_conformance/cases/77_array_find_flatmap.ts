interface User {
  id: number;
  name: string;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    let missCalls = 0;
    const mkFallback = (v: number): number => {
      missCalls += 1;
      return v;
    };

    const nums = [3, 8, 15, 22];
    const hit = nums.find((n) => n > 10) ?? mkFallback(-1);
    const miss = nums.find((n) => n > 100) ?? mkFallback(-9);
    const isUndef = nums.find((n) => n === 999) === undefined;
    const isDef = nums.find((n) => n === 8) !== undefined;
    const revUndef = undefined === nums.find((n) => n < 0);

    const u8 = new Uint8Array([5, 12, 250, 9]);
    const uHit = u8.find((b) => b > 100) ?? 0;
    const uMiss = u8.find((b) => b === 77) ?? 255;

    const doubled = [1, 2, 3].flatMap((n) => (n === 2 ? [] : [n, n * 10]));
    const asStrings = [1, 2, 3].flatMap((n) => [String(n), String(n * 2)]);
    const scalarFlat = [1, 2, 3].flatMap((n) => n * 3);

    const users: User[] = [
      { id: 1, name: "a" },
      { id: 2, name: "b" },
    ];
    const ids = users.flatMap((u) => [u.id, u.id + 100]);
    const foundUser = users.find((u) => u.id === 2) ?? { id: 0, name: "none" };

    return Response.json({
      hit,
      miss,
      missCalls,
      isUndef,
      isDef,
      revUndef,
      uHit,
      uMiss,
      doubled,
      asStrings,
      scalarFlat,
      ids,
      foundUser,
    });
  },
};
