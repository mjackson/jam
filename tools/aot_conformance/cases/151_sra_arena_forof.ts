function sraNoEscapeLoop(n: number): number {
  let total = 0;
  for (let i = 0; i < n; i++) {
    const pt = { x: i, y: i * 2 };
    const pair = { sum: pt.x + pt.y, diff: pt.y - pt.x };
    total += pair.sum + pair.diff;
  }
  return total;
}

function escapeThroughThrow(flag: boolean): { tag: string; v: number } {
  const box = { tag: flag ? "esc" : "ok", v: flag ? 42 : 7 };
  try {
    if (flag) {
      throw box;
    }
    return { tag: box.tag, v: box.v + 1 };
  } catch (e: any) {
    return { tag: e.tag, v: e.v * 2 };
  }
}

function maybeEscape(keep: boolean, x: number): any {
  const tmp = { k: x, v: x + 10 };
  if (keep) {
    return tmp;
  }
  return tmp.k + tmp.v;
}

function forOfArenaSum(n: number): number {
  const nums = [1, 2, 3, 4, 5, 6, 7, 8];
  let sum = 0;
  for (const v of nums) {
    if (v === 3) continue;
    if (v === 7) break;
    sum += v;
  }
  const ta = new Int32Array(n);
  for (let i = 0; i < n; i++) {
    ta[i] = i + 1;
  }
  let tsum = 0;
  for (const v of ta) {
    tsum += v;
  }
  const built: number[] = [];
  for (let i = 0; i < 6; i++) {
    built.push(i * 3);
  }
  let bsum = 0;
  for (const v of built) {
    bsum += v;
  }
  return sum * 10000 + tsum * 100 + bsum;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    const kept = maybeEscape(true, 5);
    const scalar = maybeEscape(false, 5);
    return Response.json({
      sra: sraNoEscapeLoop(20),
      escT: escapeThroughThrow(true),
      escF: escapeThroughThrow(false),
      kept,
      scalar,
      forOf: forOfArenaSum(10),
    });
  },
};
