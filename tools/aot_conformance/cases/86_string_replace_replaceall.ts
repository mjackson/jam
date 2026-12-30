export default {
  async fetch(_req: Request): Promise<Response> {
    const s = "foo bar foo baz foo";
    const r1 = s.replace("foo", "QUX");
    const r2 = s.replace("miss", "QUX");
    const r3 = s.replace("bar", "[$&]");
    const r4 = s.replace("bar", "$$1");
    const r5 = "abc".replace("b", "$`-$'");

    const a1 = s.replaceAll("foo", "X");
    const a2 = s.replaceAll("miss", "X");
    const a3 = "aaaa".replaceAll("aa", "b");
    const a4 = "ab".replaceAll("", "-");
    const a5 = "x:y:z".replaceAll(":", "[$&]");

    return Response.json({ r1, r2, r3, r4, r5, a1, a2, a3, a4, a5 });
  },
};
