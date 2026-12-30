export default {
  async fetch(req: Request): Promise<Response> {
    const e = "";
    const ws = " \t\n ";
    const sp1 = e.split(",");
    const sp2 = "abc".split("");
    return new Response(JSON.stringify({
      el: e.length,
      idx: e.indexOf("a"),
      sw: e.startsWith(""),
      tr: ws.trim(),
      sl1: "hi".slice(10),
      sl2: "hi".slice(-10, 1),
      sl3: "hi".slice(2, 1),
      sp1,
      sp2
    }));
  }
};
