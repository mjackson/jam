async function dbl(x: number): Promise<number> {
  return x * 2;
}

async function delayVal(x: number): Promise<number> {
  await new Promise((resolve) => setTimeout(resolve, 1));
  return x + 10;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const nums = await Promise.all([dbl(3), delayVal(5), Promise.resolve(9), 1]);
    const strs = await Promise.all([Promise.resolve("a"), "b"]);
    const empty: number[] = await Promise.all([]);
    return Response.json({ nums, strs, emptyLen: empty.length });
  },
};
