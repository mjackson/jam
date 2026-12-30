interface Rec {
  method: string;
  name: string;
  vals: number[];
  path: string;
}
export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://localhost");
    const name = u.searchParams.get("name") ?? "anon";
    const n = Number(u.searchParams.get("n") ?? "1");
    const vals: number[] = [];
    for (let i = 0; i < n; i++) { vals.push(i + 1); }
    const rec: Rec = { method: req.method, name, vals, path: u.pathname };
    return new Response(JSON.stringify(rec));
  }
};
