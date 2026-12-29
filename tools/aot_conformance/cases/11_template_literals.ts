export default {
  async fetch(req: Request): Promise<Response> {
    const n = 7;
    const ok = true;
    const msg = `url=${req.url};n=${n};ok=${ok}\nend`;
    return new Response(msg);
  }
};
