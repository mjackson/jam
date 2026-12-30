function dynNeg(x: any): number {
  return -x;
}

function dynCmp(a: any, b: number): boolean {
  return a > b && a !== 99;
}

function dynAcc(start: any, step: any): any {
  let acc: any = start;
  acc += step;
  return acc;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const n = dynNeg(eval("-7"));
    const ok = dynCmp(eval("12"), 10);
    const s: any = dynAcc(eval("'héllo '"), eval("'wörld'"));
    const out: string = s;
    const eq: boolean = out === "héllo wörld";
    const t = ok ? eval("1") : eval("2");
    const tv: number = t;
    const len: number = out.length;
    const m1: boolean = eval("'hi'") === 99;
    const m2: boolean = eval("null") === 0;
    const m3: boolean = eval("NaN") === 0;
    const m4: boolean = eval("-0") === 0;
    const m5: boolean = eval("'hi'") !== 99;
    return new Response(
      String(n) + "|" + String(ok) + "|" + out + "|" + String(eq) + "|" +
      String(tv) + "|" + String(len) + "|" +
      String(m1) + "|" + String(m2) + "|" + String(m3) + "|" + String(m4) + "|" + String(m5)
    );
  }
};
