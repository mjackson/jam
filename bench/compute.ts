async function computeSum(n: number): Promise<number> {
  let sum = 0;
  let i = 1;
  while (i <= n) {
    sum += i;
    i += 1;
  }
  return sum;
}

function bonus(x: number): number {
  return x * 2 + 1;
}

export default {
  async fetch(req: Request): Promise<Response> {
    if (req.url === "/health") {
      return new Response("ok", { status: 200 });
    }
    const s = await computeSum(1000);
    const b = bonus(s);
    return new Response("{\"url\":\"" + req.url + "\",\"sum\":" + s + ",\"bonus\":" + b + "}");
  }
};
