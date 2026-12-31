function readAt(x: any, idx: number): number {
  return x[idx];
}

function sumLen(x: any): number {
  return x.length;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const arr: number[] = [];
    for (let i = 1; i <= 12; i++) {
      arr.push(i);
    }
    arr[0] = 100;
    arr[5] = arr[5] + 20;
    const origLen = arr.length;
    arr.length = 8;
    const truncatedLen = arr.length;

    const mapped = arr.map((n) => n * 2);
    const filtered = mapped.filter((n) => n >= 10);
    const reduced = filtered.reduce((acc, n) => acc + n, 0);
    const joined = filtered.join("-");

    // Non-array fallback hitting the same indexing/length helpers.
    const arrayLike: any = { 0: 7, 1: 8, 2: 9, length: 3 };
    const fallbackSum =
      readAt(arr, 1) +
      readAt(arrayLike, 0) +
      readAt(arrayLike, 2) +
      sumLen(arr) +
      sumLen(arrayLike);

    return Response.json({
      origLen,
      truncatedLen,
      reduced,
      joined,
      fallbackSum,
    });
  },
};
