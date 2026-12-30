export default {
  async fetch(_req: Request): Promise<Response> {
    const r1 = "a1b2c3".replace(/\d+/, "#");
    const r2 = "a1b2c3".replace(/\d+/g, "#");
    const r3 = "a1b2c3".replaceAll(/\d+/g, "#");
    const r4 = "2026-12-29".replace(/(\d{4})-(\d{2})-(\d{2})/, "$3/$2/$1");
    const r5 = "Hello World".replace(/(\w+)\s+(\w+)/, "$2, $1 ($&)");
    const r6 = "abc".replace(/b/, "$$|$`|$'");
    const r7 = "aaba".replace(/a*/g, "X");
    const r8 = "  one   two\tthree ".replace(/\s+/g, "-");
    const r9 = "foo12BAR34".replace(/[a-z]+/gi, "W");
    const r10 = "id:42".replace(/(\w+):(\d+)/, "$1=[$2]");

    return Response.json({ r1, r2, r3, r4, r5, r6, r7, r8, r9, r10 });
  },
};
