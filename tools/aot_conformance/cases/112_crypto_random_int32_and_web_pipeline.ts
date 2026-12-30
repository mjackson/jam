export default {
  async fetch(_req: Request): Promise<Response> {
    const buf = new Int32Array(4);
    crypto.getRandomValues(buf);
    const nonZeroOrLen = buf.length === 4 && buf.byteLength === 16;

    let quotaErr = "";
    try {
      const big = new Int32Array(16385);
      crypto.getRandomValues(big);
    } catch (e) {
      quotaErr = e.name;
    }

    const enc = btoa("jam:aot");
    const dec = atob(enc);
    const t0 = performance.now();
    const okTime = t0 >= 0;
    return Response.json({ nonZeroOrLen, quotaErr, enc, dec, okTime });
  },
};
