function computeScore(n: number): number {
  let acc = 0;
  for (let i = 1; i <= n; i++) {
    const weight = i % 3 === 0 ? 2 : 1;
    acc += i * weight;
  }
  return Math.round(acc / 10);
}

export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://localhost");
    const user = u.searchParams.get("name") ?? "anon";
    const n = Number(u.searchParams.get("n") ?? "500");
    const score = computeScore(n);
    const tier = (score > 100 && n >= 10) || score > 500 ? "gold" : "std";
    const out = { user, n, score, tier };
    return new Response(JSON.stringify(out), {
      status: 200,
      headers: { "content-type": "application/json; charset=utf-8" },
    });
  },
};
