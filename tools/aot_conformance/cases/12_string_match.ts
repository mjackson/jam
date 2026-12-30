export default {
  async fetch(req: Request): Promise<Response> {
    const u = req.url;
    return new Response(u.length + "," + u.indexOf("users") + "," + u.indexOf("none") + "," + u.startsWith("/api/") + "," + u.endsWith("42") + "," + u.includes("/u"));
  }
};
