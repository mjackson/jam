export default {
  async fetch(_req: Request): Promise<Response> {
    const sp = new URLSearchParams("a=1&b=x%00y&a=2&c=del");
    sp.append("b", "z");
    sp.set("a", "only");
    sp.delete("c");
    const bs = sp.getAll("b");
    return Response.json({
      a: sp.get("a") ?? "",
      hasC: sp.has("c"),
      bCount: bs.length,
      b0Len: bs[0].length,
      b0HasNul: bs[0] === "x\u0000y",
      b1: bs[1],
      ser: sp.toString(),
    });
  },
};
