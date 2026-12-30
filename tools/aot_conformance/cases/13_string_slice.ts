export default {
  async fetch(req: Request): Promise<Response> {
    const s = "abcdef";
    return new Response(s.slice(1, 4) + "," + s.slice(2) + "," + s.slice(-2) + "," + s.slice(1, -1) + "," + s.slice(4, 2));
  }
};
