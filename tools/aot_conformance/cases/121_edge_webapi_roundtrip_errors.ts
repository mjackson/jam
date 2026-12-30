export default {
  async fetch(_req: Request): Promise<Response> {
    const h = new Headers({ "X-Fold": "  a  " });
    h.append("x-fold", "b");
    let badSetErr = "";
    try {
      h.set("x-fold", "bad\nval");
    } catch (e) {
      badSetErr = e.name;
    }

    const u = new URL("../../b/./c?q=1#top", "https://u:p@example.com:9000/x/y/z");
    const sp = new URLSearchParams("k=a+b&k=c%20d&k=x%00y");
    const ks = sp.getAll("k");

    const td = new TextDecoder("utf-8", { fatal: true });
    let fatalErr = "";
    try {
      fatalErr = td.decode(new Uint8Array([0xC0, 0xAF]));
    } catch (e) {
      fatalErr = e.name;
    }

    return Response.json({
      fold: h.get("X-FOLD") ?? "",
      badSetErr,
      href: u.href,
      user: u.username,
      pass: u.password,
      port: u.port,
      k0: ks[0],
      k1: ks[1],
      k2Ok: ks[2] === "x\u0000y",
      fatalErr,
    });
  },
};
