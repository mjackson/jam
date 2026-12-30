export default {
  async fetch(req: Request): Promise<Response> {
    let sum = 0;
    for (let i = 0; i < 10; i++) {
      if (i === 3) continue;
      if (i === 8) break;
      sum += i;
    }
    let j = 0;
    for (; j < 5; j++) {
      sum += j;
    }
    let k = 0;
    for (;;) {
      k++;
      if (k === 4) break;
    }
    return new Response("s=" + sum + ",k=" + k);
  }
};
