export default {
  async fetch(_req: Request): Promise<Response> {
    const userPostRe = /^\/users\/(\d+)\/posts\/([a-z]+)(?:\/(edit))?$/;
    const healthRe = /^\/api\/v([12])\/health$/;
    const bsClassRe = /[\B]/;
    const backrefRe = /([a-z]+)-\1/;

    const m1 = userPostRe.exec("/users/42/posts/hello");
    const m2 = userPostRe.exec("/users/7/posts/world/edit");
    const m3 = userPostRe.exec("/users/abc/posts/hello");

    const h1 = healthRe.test("/api/v1/health");
    const h2 = healthRe.test("/api/v3/health");

    const bsHit = bsClassRe.test("aBb");
    const bsMiss = bsClassRe.test("a\x08b");

    const brHit = backrefRe.exec("foo-foo");
    const brMiss = backrefRe.exec("foo-bar");

    // Chained string-builder fusion: ASCII + UTF-8 + lone surrogate + loop accumulator
    const parts: string[] = ["caf\u00e9", "\uD83D\uDE00", "x"];
    let acc = "start:";
    for (let i = 0; i < 4; i++) {
      acc = acc + parts[i % parts.length] + "-" + String(i) + ";";
    }
    const fused = "[" + acc + "end]";
    const loneStr = "p" + String.fromCharCode(0xD800) + "q" + String.fromCharCode(0xDC00) + "r";
    const loneCodes: number[] = [];
    for (let i = 0; i < loneStr.length; i++) {
      loneCodes.push(loneStr.charCodeAt(i));
    }

    return Response.json({
      m1: m1 ? [m1[0], m1[1], m1[2], m1[3] === undefined ? "undef" : m1[3]] : null,
      m2: m2 ? [m2[0], m2[1], m2[2], m2[3] === undefined ? "undef" : m2[3]] : null,
      m3: m3 === null,
      h: [h1, h2],
      bs: [bsHit, bsMiss],
      br: [brHit ? brHit[0] : null, brMiss === null],
      fused,
      loneLen: loneStr.length,
      loneCodes,
    });
  },
};
