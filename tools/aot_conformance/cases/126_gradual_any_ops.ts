function dynAdd(a: any, b: any): any {
  return a + b;
}

function dynSub(a: any, b: number): number {
  return a - b;
}

function dynStr(s: any): string {
  const out: string = s;
  return out;
}

function dynBool(b: any): boolean {
  const out: boolean = b;
  return out;
}

function boxNum(n: number): any {
  return n;
}

function boxStr(s: string): any {
  return s;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const a = dynAdd(JSON.parse("20"), JSON.parse("22"));
    const n = dynSub(a, 2);
    const s = dynStr(JSON.parse('"café"'));
    const b = dynBool(JSON.parse("true"));
    const boxed = dynAdd(boxNum(10), boxStr("x"));
    const bstr: string = boxed;
    const eq: boolean = dynSub(JSON.parse("5"), 0) === 5 && s === "café" && b === true;
    return new Response(String(n) + "|" + s + "|" + String(b) + "|" + bstr + "|" + String(eq));
  }
};
