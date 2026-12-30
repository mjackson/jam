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
    const n = Number(u.searchParams.get("n") ?? "500");
    const cfg = JSON.parse('{"mult":3}');
    const score = computeScore(n);
    return new Response(
      JSON.stringify({ ...cfg, n, score, total: score * cfg.mult }),
      { status: 200, headers: { "content-type": "application/json; charset=utf-8" } },
    );
  },
};
