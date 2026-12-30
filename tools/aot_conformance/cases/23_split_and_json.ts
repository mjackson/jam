export default {
  async fetch(req: Request): Promise<Response> {
    const segs = req.url.split("/");
    const filtered: string[] = [];
    for (const s of segs) {
      if (s.length > 0) filtered.push(s);
    }
    return new Response(JSON.stringify(filtered));
  }
};
