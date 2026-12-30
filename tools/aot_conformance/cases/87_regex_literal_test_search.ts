export default {
  async fetch(_req: Request): Promise<Response> {
    const emailRe = /^[a-z0-9._-]+@[a-z0-9.-]+\.[a-z]{2,}$/i;
    const t1 = emailRe.test("User.One@Example.COM");
    const t2 = emailRe.test("bad address");
    const t3 = /\bcat\b/.test("the cat sat");
    const t4 = /\bcat\b/.test("concatenate");
    const t5 = /foo\Bbar/.test("foobar");
    const t6 = /foo\Bbar/.test("foo bar");
    const t7 = /\d{2,4}-[a-z]+/.test("id=123-abc");
    const t8 = /\d{2,4}-[a-z]+/.test("id=1-abc");
    const t9 = /(a|ab)+b/.test("aab");
    const t10 = /(?:foo|bar)+!/.test("barfoo!");
    const t11 = /a.b/s.test("a\nb");
    const t12 = /a.b/.test("a\nb");
    const t13 = /^line2$/m.test("line1\nline2\nline3");
    const t14 = /^line2$/.test("line1\nline2\nline3");

    const s1 = "abc 42 xyz".search(/\d+/);
    const s2 = "abc xyz".search(/\d+/);
    const s3 = "Hello World".search(/world/i);
    const s4 = "foo bar".search(/a+?r/);

    return Response.json({
      t1,
      t2,
      t3,
      t4,
      t5,
      t6,
      t7,
      t8,
      t9,
      t10,
      t11,
      t12,
      t13,
      t14,
      s1,
      s2,
      s3,
      s4,
    });
  },
};
