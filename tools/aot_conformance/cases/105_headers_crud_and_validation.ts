export default {
  async fetch(_req: Request): Promise<Response> {
    const h = new Headers({ "X-Alpha": "  one  ", "x-beta": "two" });
    h.append("x-alpha", "three");
    const h2 = new Headers([["Accept", "text/plain"], ["accept", "application/json"]]);
    const hCopy = new Headers(h);
    hCopy.set("x-alpha", "replaced");
    hCopy.delete("x-beta");

    let badName = "";
    try {
      h.set("bad header", "v");
    } catch (e) {
      badName = e.name;
    }

    let badVal = "";
    try {
      h.set("x-beta", "line1\r\nline2");
    } catch (e) {
      badVal = e.name;
    }

    return Response.json({
      alpha: h.get("X-ALPHA") ?? "",
      betaAfterBadSet: h.get("x-beta") ?? "",
      hasMissing: h.has("x-none"),
      h2Accept: h2.get("accept") ?? "",
      copyAlpha: hCopy.get("x-alpha") ?? "",
      copyHasBeta: hCopy.has("x-beta"),
      badName,
      badVal,
    });
  },
};
