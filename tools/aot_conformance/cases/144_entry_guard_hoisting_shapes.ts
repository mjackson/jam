interface Vec2 {
  x: number;
  y: number;
}

function dot(a: Vec2, b: Vec2): number {
  return a.x * b.x + a.y * b.y;
}

function readX(o: any): number {
  return typeof o === "object" && o !== null && "x" in o ? Number(o.x) : -1;
}

function scaleNum(v: any, k: number): number {
  if (typeof v === "number") {
    return v * k;
  }
  return Number(v) + k;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const a: Vec2 = { x: 3, y: 4 };
    const b: Vec2 = { x: 5, y: 6 };
    let monoSum = 0;
    for (let i = 0; i < 5; i++) {
      monoSum += dot(a, b);
    }
    const mismatchDot = dot({ y: 2, x: 1 } as Vec2, { x: 3, y: 4 });

    const polyInputs: any[] = [
      { x: 1, y: 2 },
      { y: 20, x: 10 },
      { z: 9, x: 30 },
      { noX: 99 },
      null,
    ];
    const polyOut = polyInputs.map((item) => readX(item));

    const numOut = [
      scaleNum(4, 3),
      scaleNum(2.5, 2),
      scaleNum("7", 3),
      scaleNum(NaN, 1),
    ].map((n) => (Number.isNaN(n) ? "NaN" : String(n)));

    return Response.json({ monoSum, mismatchDot, polyOut, numOut });
  },
};
