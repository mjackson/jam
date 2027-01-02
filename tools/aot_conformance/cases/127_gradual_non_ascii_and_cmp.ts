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
    const n = dynNeg(JSON.parse("-7"));
    const ok = dynCmp(JSON.parse("12"), 10);
    const s: any = dynAcc(JSON.parse('"héllo "'), JSON.parse('"wörld"'));
    const out: string = s;
    const eq: boolean = out === "héllo wörld";
    const t = ok ? JSON.parse("1") : JSON.parse("2");
    const tv: number = t;
    const len: number = out.length;
    const m1: boolean = JSON.parse('"hi"') === 99;
    const m2: boolean = JSON.parse("null") === 0;
    const m3: boolean = Number("NaN") === 0;
    const m4: boolean = -JSON.parse("0") === 0;
    const m5: boolean = JSON.parse('"hi"') !== 99;
    return new Response(
      String(n) + "|" + String(ok) + "|" + out + "|" + String(eq) + "|" +
      String(tv) + "|" + String(len) + "|" +
      String(m1) + "|" + String(m2) + "|" + String(m3) + "|" + String(m4) + "|" + String(m5)
    );
  }
};
