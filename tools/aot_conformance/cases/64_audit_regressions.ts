class Dual {
  neg = -1;
  pos = +1;
  inv = !false;
  constructor(public n: number) {}
  static tag(): string {
    return "static";
  }
  tag(): string {
    return "inst:" + this.n;
  }
}

class Box {
  constructor(public n: number) {}
}

function failAfter(b: Box): void {
  const _bad = atob("!!!");
  b.n = 999;
}

function throwSyntax(): number {
  throw new SyntaxError("bad syntax");
}

function throwRef(): number {
  throw new ReferenceError("missing ref");
}

function throwMulti(): number {
  throw new Error("line1\nline2");
}

function closureInOuterFinally(): string {
  let trace = "";
  try {
    const nums = [1, 2, 3];
    const mapped = nums.map((x: number): number => {
      if (x === 2) return 20;
      return x;
    });
    const sum = mapped.reduce((a: number, b: number) => a + b, 0);
    trace += sum;
  } finally {
    trace += "|fin";
  }
  return trace;
}

export default {
  async fetch(req: Request): Promise<Response> {
    const d = new Dual(7);
    const dualStatic = Dual.tag();
    const dualInst = d.tag();

    const firstRetInFinally = (x: number): number => {
      try {
        return x + 1;
      } finally {
        x = 0;
      }
    };
    const firstRetVal = firstRetInFinally(41);
    const outerFinTrace = closureInOuterFinally();

    let count = 1;
    const bump = (): number => count++;
    let bumpRes = 0;
    {
      let count = 100;
      bumpRes = bump() + count;
    }

    let blockReuse = "";
    {
      const helper = (v: number): number => v + 1;
      const sp = new URLSearchParams("k=a");
      blockReuse += helper(1) + ":" + (sp.get("k") ?? "");
    }
    {
      const helper = (v: number): number => v * 10;
      const sp = new URLSearchParams("k=b");
      blockReuse += "|" + helper(2) + ":" + (sp.get("k") ?? "");
    }

    let syn = "";
    try { throwSyntax(); } catch (e) { syn = e.name + ":" + e.message; }
    let ref = "";
    try { throwRef(); } catch (e) { ref = e.name + ":" + e.message; }
    let multi = "";
    try { throwMulti(); } catch (e) { multi = e.name + ":" + e.message; }

    const box = new Box(1);
    let aborted = false;
    try { failAfter(box); } catch { aborted = true; }

    const xs = [1, 2, 3];
    let snapSum = 0;
    xs.forEach((v: number) => {
      snapSum += v;
      xs.push(v * 10);
    });

    return Response.json({
      dualStatic,
      dualInst,
      dualFields: { neg: d.neg, pos: d.pos, inv: d.inv },
      firstRetVal,
      outerFinTrace,
      bumpRes,
      outerCount: count,
      blockReuse,
      syn,
      ref,
      multi,
      boxN: box.n,
      aborted,
      snapSum,
      snapLen: xs.length,
    });
  }
};
