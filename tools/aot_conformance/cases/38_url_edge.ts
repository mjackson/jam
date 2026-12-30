export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://localhost");
    return new Response(JSON.stringify({
      p: u.pathname,
      s: u.search,
      k: u.searchParams.get("k") ?? "none",
      emp: u.searchParams.get("empty") ?? "none",
      enc: u.searchParams.get("enc") ?? "none",
      miss: u.searchParams.get("missing") ?? "fb"
    }));
  }
};
