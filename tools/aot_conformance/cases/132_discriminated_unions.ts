type Result = { ok: true; data: string } | { ok: false; error: string };

type Shape =
  | { kind: "circle"; r: number }
  | { kind: "rect"; w: number; h: number }
  | { kind: "dot"; label: string };

type Mixed = { kind: "num"; v: number } | { kind: "str"; v: string };

function unwrapResult(r: Result): string {
  if (r.ok) {
    return "OK:" + r.data;
  } else {
    return "ERR:" + r.error;
  }
}

function describeShape(s: Shape): string {
  if (s.kind === "circle") {
    return "c=" + String(s.r * s.r);
  }
  switch (s.kind) {
    case "rect":
      return "r=" + String(s.w * s.h);
    default:
      return "d=" + s.label;
  }
}

function readMixed(m: Mixed): string {
  if (m.kind === "num") {
    return String(m.v + 1);
  }
  return m.v.toUpperCase();
}

function formatUnion(x: string | number): string {
  if (typeof x === "string") {
    return "s:" + x + ":" + String(x.length);
  } else {
    return "n:" + String(x * 2);
  }
}

function ternaryUnion(x: string | number): string {
  return typeof x === "string" ? x.toUpperCase() : String(x + 10);
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const r1: Result = { ok: true, data: "🚀ok" };
    const r2: Result = { ok: false, error: "nope" };
    const s1: Shape = { kind: "circle", r: 3 };
    const s2: Shape = { kind: "rect", w: 4, h: 5 };
    const s3: Shape = { kind: "dot", label: "★" };
    const m1: Mixed = { kind: "num", v: 9 };
    const m2: Mixed = { kind: "str", v: "hi" };
    const u1: string | number = "jam";
    const u2: string | number = 21;
    return Response.json({
      r1: unwrapResult(r1),
      r2: unwrapResult(r2),
      s1: describeShape(s1),
      s2: describeShape(s2),
      s3: describeShape(s3),
      m1: readMixed(m1),
      m2: readMixed(m2),
      u1: formatUnion(u1),
      u2: formatUnion(u2),
      t1: ternaryUnion(u1),
      t2: ternaryUnion(u2),
      t3: formatUnion("hi"),
      t4: formatUnion(5),
    });
  },
};
