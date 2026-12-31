function joinTemplate(a: string, b: string, c: number, d: string): string {
  return `p1=${a}|p2=${b}|p3=${c}|p4=${d}!`;
}

function joinChain(a: string, b: string, c: string, d: string): string {
  return a + b + c + d;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const emp = "";
    const emoji = "🚀";
    const cjk = "日本語";
    const hi = "😀".slice(0, 1);
    const lo = "😀".slice(1, 2);
    const lo2 = "🚀".slice(1, 2);

    const t1 = joinTemplate("alpha", "beta", 42, "gamma");
    const t2 = joinTemplate(emoji, emp, 7, cjk);
    const c1 = joinChain(emp, emp, emp, emp);
    const c2 = joinChain("a", emp, "b", "c");
    const c3 = joinChain("pre-", emoji, "-mid-", cjk);
    const pair1 = `${hi}${emp}${lo}`;
    const pair2 = `${hi}${lo}-${hi}${lo2}`;
    const unpaired = `${hi}x${lo}`;

    return Response.json({
      t1,
      t1_len: t1.length,
      t2,
      t2_len: t2.length,
      c1_len: c1.length,
      c2,
      c3,
      c3_len: c3.length,
      pair1,
      pair1_len: pair1.length,
      pair2,
      pair2_len: pair2.length,
      unpaired_len: unpaired.length,
      unpaired_eq: unpaired === hi + "x" + lo,
    });
  },
};
