function compute(n: number): number {
  let acc = 0;
  for (let i = 1; i <= n; i++) {
    acc += i * 3;
  }
  return acc;
}
export default {
  async fetch(req: Request): Promise<Response> {
    const body = JSON.parse((await req.text()) || "{}");
    return new Response(compute(body.n) + "," + compute("bad"));
  }
};
