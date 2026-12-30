export default {
  async fetch(_req: Request): Promise<Response> {
    const raw = "  \t hello \r\n ";
    const ts = raw.trimStart();
    const te = raw.trimEnd();
    const tl = raw.trimLeft();
    const tr = raw.trimRight();

    const p1 = "42".padStart(5, "0");
    const p2 = "hi".padStart(6);
    const p3 = "abc".padStart(2, "0");
    const p4 = "ab".padStart(7, "xyz");
    const p5 = "hi".padEnd(6, ".");
    const p6 = "ab".padEnd(7, "123");
    const p7 = "abc".padEnd(5, "");

    const ascii = "Jam!";
    const c0 = ascii.charCodeAt(0);
    const c3 = ascii.charCodeAt(3);
    const cDef = ascii.charCodeAt();
    const cNegHalf = ascii.charCodeAt(-0.5);
    const cOob = Number.isNaN(ascii.charCodeAt(99));
    const cNeg = Number.isNaN(ascii.charCodeAt(-1));

    const emoji = "a\u{1F600}b";
    const e0 = emoji.charCodeAt(0);
    const e1 = emoji.charCodeAt(1);
    const e2 = emoji.charCodeAt(2);
    const e3 = emoji.charCodeAt(3);

    const ch0 = ascii.charAt(0);
    const chDef = ascii.charAt();
    const chNegHalf = ascii.charAt(-0.5);
    const chOob = ascii.charAt(20);
    const chNeg = ascii.charAt(-2);

    return Response.json({
      ts,
      te,
      tl,
      tr,
      p1,
      p2,
      p3,
      p4,
      p5,
      p6,
      p7,
      c0,
      c3,
      cDef,
      cNegHalf,
      cOob,
      cNeg,
      e0,
      e1,
      e2,
      e3,
      ch0,
      chDef,
      chNegHalf,
      chOob,
      chNeg,
    });
  },
};
