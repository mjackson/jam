export default {
  async fetch(req: Request): Promise<Response> {
    const buf = new Uint8Array(16);
    const ret = crypto.getRandomValues(buf);
    let sum = 0;
    let inRange = true;
    for (const b of ret) {
      if (b < 0 || b > 255) {
        inRange = false;
      }
      sum += b;
    }
    return new Response("ok:" + ret.byteLength + ":" + (inRange && sum > 0));
  }
};
