export default {
  async fetch(req: Request): Promise<Response> {
    const enc = btoa("hello jam");
    const dec = atob(enc);
    return new Response(enc + ":" + dec);
  }
};
