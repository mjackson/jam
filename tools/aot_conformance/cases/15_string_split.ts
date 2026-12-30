export default {
  async fetch(req: Request): Promise<Response> {
    const parts = "a,b,,c".split(",");
    let out = "";
    for (const p of parts) {
      out += "[" + p + "]";
    }
    return new Response(parts.length + ":" + out);
  }
};
