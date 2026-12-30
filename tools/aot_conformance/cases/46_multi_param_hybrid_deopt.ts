function combine(n: number, s: string, b: boolean): string {
  let base = s.trim().toLowerCase();
  if (!b) return base + ":off";
  let acc = 0;
  for (let i = 1; i <= n; i++) { acc += i; }
  return base + ":" + acc;
}
export default {
  async fetch(req: Request): Promise<Response> {
    const d = JSON.parse((await req.text()) || "{}");
    return new Response(combine(d.n, d.s, d.b));
  }
};
