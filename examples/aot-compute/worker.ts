async function sumTo(n: number): Promise<number> {
  let total = 0;
  let i = 1;
  while (i <= n) {
    total += i;
    i += 1;
  }
  return total;
}

export default {
  async fetch(req: Request): Promise<Response> {
    if (req.url === "/health") {
      return new Response("ok", { status: 200 });
    }
    const total = await sumTo(1000);
    return new Response("{\"url\":\"" + req.url + "\",\"sum\":" + total + "}");
  },
};
