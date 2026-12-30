export default {
  async fetch(_req: Request): Promise<Response> {
    const multi = "alpha\nbeta\ngamma";
    const reM = /^beta$/m;
    const reS = /alpha.*gamma/s;
    const reI = /BETA/i;
    const reQ = /^[a-z]+-[0-9]{2,4}$/;
    const replaced = "a-b-c".replaceAll("-", "$$$&");
    const rxRepl = "foo12bar34".replace(/[0-9]+/g, "#");
    return Response.json({
      m: reM.test(multi),
      s: reS.test(multi),
      i: reI.test(multi),
      q1: reQ.test("ab-12"),
      q2: reQ.test("ab-12345"),
      replaced,
      rxRepl,
    });
  },
};
