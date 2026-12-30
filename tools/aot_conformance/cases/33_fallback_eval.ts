export default {
  async fetch(req: Request): Promise<Response> {
    const src = "2 + 40";
    return new Response(String(eval(src)));
  }
};
