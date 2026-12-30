export default {
  async fetch(_req: Request): Promise<Response> {
    const b1 = /(?:ab?)+b/.test("ab");
    const b2 = /(?:ab?)+b/.test("abb");
    const b3 = /(a*)*b/.test("aaab");
    const b4 = /(x|xy)+z/.test("xyxz");
    const b5 = /[A-Z]+/i.test("hello");
    const b6 = /[^0-9]+/.test("123abc456");
    const b7 = "123abc456".search(/[^0-9]+/);
    const b8 = "abc".replace(/a|ab/, "X");
    const b9 = "a_b-c".replace(/[_-]+/g, ".");
    const b10 = "hello".replace(/l{2}/, "LL");
    const b11 = "ba".replace(/(a|(b))+/, "$2");
    const b12 = /[Z-a]/i.test("z");
    const b13 = /[\D]/.test("\u00e9");
    const b14 = "hello".substring(0, Infinity);
    const b15 = "hello".substring(Infinity);
    const b16 = "hello".substring(2, 1e20);

    let padErr = "";
    try {
      const _x = "a".padStart(2000000000, "b");
      padErr = _x;
    } catch (e) {
      padErr = e.name;
    }

    const empty1 = "".trimStart();
    const empty2 = "".trimEnd();
    const empty3 = "".replaceAll("a", "b");
    const empty4 = "".padStart(3, "x");
    const empty5 = "".search(/a/);

    return Response.json({
      b1,
      b2,
      b3,
      b4,
      b5,
      b6,
      b7,
      b8,
      b9,
      b10,
      b11,
      b12,
      b13,
      b14,
      b15,
      b16,
      padErr,
      empty1,
      empty2,
      empty3,
      empty4,
      empty5,
    });
  },
};
