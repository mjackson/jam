export default {
  async fetch(req: Request): Promise<Response> {
    const a = btoa("");
    const b = atob("");
    const c = btoa("\u00e9\u00ff");
    const d = atob(c);
    const e = atob(" Y Q == ");
    return new Response(JSON.stringify([a, b, c, d, e]));
  }
};
