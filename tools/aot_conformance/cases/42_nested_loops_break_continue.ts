export default {
  async fetch(req: Request): Promise<Response> {
    const rows: number[] = [1, 2, 3, 4];
    let acc = 0;
    for (const r of rows) {
      if (r === 2) continue;
      for (let i = 0; i < 5; i++) {
        if (i === 4) break;
        switch (i) {
          case 0:
            acc += r;
            break;
          case 1:
          case 2:
            acc += r * 2;
            break;
          default:
            acc += 1;
        }
      }
    }
    return new Response(String(acc));
  }
};
