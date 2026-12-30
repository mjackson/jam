export default {
  async fetch(req: Request): Promise<Response> {
    return new Response("hello world", { status: 200, headers: { "content-type": "text/plain" } });
  }
};
