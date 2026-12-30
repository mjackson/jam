interface Acc {
  tag: string;
  total: number;
}
async function step(v: number): Promise<number> {
  return v * 3 + 1;
}
export default {
  async fetch(req: Request): Promise<Response> {
    const a: Acc = { tag: "run", total: 0 };
    const seen: number[] = [];
    for (let i = 1; i <= 4; i++) {
      const next = await step(i);
      a.total += next;
      seen.push(next);
    }
    return new Response(JSON.stringify({ tag: a.tag, total: a.total, seen }));
  }
};
