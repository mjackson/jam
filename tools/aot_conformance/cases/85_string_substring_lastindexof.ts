export default {
  async fetch(_req: Request): Promise<Response> {
    const s = "hello world hello";
    const sub1 = s.substring(0, 5);
    const sub2 = s.substring(6);
    const sub3 = s.substring(5, 0);
    const sub4 = s.substring(-4, 5);
    const sub5 = s.substring(2, 100);
    const sub6 = s.substring(0 / 0, 3);

    const li1 = s.lastIndexOf("hello");
    const li2 = s.lastIndexOf("hello", 5);
    const li3 = s.lastIndexOf("xyz");
    const li4 = s.lastIndexOf("", 4);
    const li5 = s.lastIndexOf("");
    const li6 = s.lastIndexOf("o", 4);

    const em = "a\u{1F600}b\u{1F600}c";
    const liEm = em.lastIndexOf("\u{1F600}");

    const sw1 = s.startsWith("world", 6);
    const sw2 = s.startsWith("world", 5);
    const ew1 = s.endsWith("world", 11);
    const ew2 = s.endsWith("hello", 5);
    const ew3 = s.endsWith("hello", 4);
    const inc1 = s.includes("hello", 1);
    const inc2 = s.includes("hello", 13);
    const idx1 = s.indexOf("hello", 1);
    const idx2 = s.indexOf("hello", 13);
    const idx3 = s.indexOf("o", -5);

    return Response.json({
      sub1,
      sub2,
      sub3,
      sub4,
      sub5,
      sub6,
      li1,
      li2,
      li3,
      li4,
      li5,
      li6,
      liEm,
      sw1,
      sw2,
      ew1,
      ew2,
      ew3,
      inc1,
      inc2,
      idx1,
      idx2,
      idx3,
    });
  },
};
