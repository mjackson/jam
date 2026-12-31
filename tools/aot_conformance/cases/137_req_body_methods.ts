interface Payload {
  n: number;
  s: string;
}

export default {
  async fetch(req: Request): Promise<Response> {
    const u = new URL(req.url, "http://localhost");
    const mode = u.searchParams.get("mode") ?? "text";
    if (mode === "text") {
      const usedBefore = req.bodyUsed;
      const body = await req.text();
      const usedAfter = req.bodyUsed;
      let doubleErr = "";
      try {
        const _again = await req.text();
        doubleErr = "no-throw";
      } catch (e) {
        doubleErr = e.name;
      }
      return Response.json({ usedBefore, usedAfter, body, doubleErr });
    }
    if (mode === "json") {
      const parsed: Payload = await req.json();
      return Response.json({ n: parsed.n, s: parsed.s });
    }
    if (mode === "badjson") {
      let errName = "";
      try {
        const _bad = await req.json();
        errName = "no-throw";
      } catch (e) {
        errName = e.name;
      }
      return Response.json({ errName });
    }
    const buf = await req.arrayBuffer();
    const view = new Uint8Array(buf);
    let sum = 0;
    for (let i = 0; i < view.byteLength; i++) {
      sum += view[i];
    }
    return Response.json({ len: view.byteLength, sum });
  },
};
