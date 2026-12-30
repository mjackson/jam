export default {
  async fetch(req: Request): Promise<Response> {
    let n = 0;
    let acc = 0;
    while (n < 5) {
      acc += n++;
      if (n === 4) {
        acc += ++n;
      }
    }
    let d = 5;
    const p = d--;
    const q = --d;
    return new Response(acc + "," + p + "," + q);
  }
};
