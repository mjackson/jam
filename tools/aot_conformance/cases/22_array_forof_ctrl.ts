export default {
  async fetch(req: Request): Promise<Response> {
    const vals: number[] = [1, 2, 3, 4, 5, 6];
    let total = 0;
    for (const v of vals) {
      if (v === 2) continue;
      if (v === 5) break;
      total += v;
    }
    return new Response("t=" + total);
  }
};
