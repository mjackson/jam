function bump(tag: string): string {
  return tag;
}

function numOr(a: number, b: number): number {
  return a || b;
}

function strAnd(a: string, b: string): string {
  return a && b;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const s1 = "" || "fallback";
    const s2 = "ok" || bump("never");
    const s3 = strAnd("first", "second");
    const s4 = strAnd("", "never");
    const n1 = numOr(0, 42);
    const n2 = numOr(NaN, 7);
    const n3 = 3 && 5;
    const n4 = 0 && 9;
    return Response.json({ s1, s2, s3, s4, n1, n2, n3, n4, b1: true && false, b2: false || true });
  },
};
