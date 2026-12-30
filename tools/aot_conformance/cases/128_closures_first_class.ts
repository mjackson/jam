type NumFn = (x: number) => number;

function apply(fn: NumFn, x: number): number {
  return fn(x);
}

function triple(n: number): number {
  return n * 3;
}

function makeLinear(m: number, b: number): NumFn {
  return (x) => x * m + b;
}

export default {
  async fetch(req: Request): Promise<Response> {
    const offset = 10;
    const inc: NumFn = (x) => x + 1;
    const withCap = (x: number): number => x + offset;
    const table: NumFn[] = [inc, triple, makeLinear(2, 5), withCap];
    let sum = 0;
    for (let i = 0; i < table.length; i++) {
      sum += apply(table[i], i + 3);
    }
    const direct = makeLinear(4, 1)(6);
    const localCall = withCap(7);
    return Response.json({ sum, direct, localCall });
  }
};
