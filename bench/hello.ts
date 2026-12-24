export default {
  async fetch(req: Request): Promise<Response> {
    return new Response("{\"ok\":true,\"url\":\"" + req.url + "\"}");
  }
};
