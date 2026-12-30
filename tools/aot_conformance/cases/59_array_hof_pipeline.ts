interface Score {
  name: string;
  pts: number;
}

function isHigh(n: number): boolean {
  return n >= 20;
}

export default {
  async fetch(req: Request): Promise<Response> {
    const nums = [1, 2, 3, 4, 5];
    const mult = 10;
    const scaled = nums.map((x: number, i: number) => x * mult + i);
    const high = scaled.filter(isHigh);
    const sum = high.reduce((acc: number, x: number) => acc + x, 0);
    let seen = 0;
    high.forEach((x: number) => {
      seen += x;
    });
    const hasBig = nums.some((x: number) => x === 4);
    const allPos = nums.every((x: number) => x > 0);
    const scores: Score[] = [
      { name: "a", pts: 5 },
      { name: "b", pts: 15 },
      { name: "c", pts: 25 },
    ];
    const topNames = scores
      .filter((s: Score) => s.pts >= 10)
      .map((s: Score) => s.name)
      .join(",");
    const bytes = new Uint8Array([2, 4, 6]);
    const bSum = bytes.reduce((acc: number, b: number) => acc + b, 0);
    return Response.json({ high, sum, seen, hasBig, allPos, topNames, bSum });
  }
};
