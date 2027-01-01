export interface MicroResult {
  micro: string;
  iters: number;
  checksum: number;
  elapsedMs: number;
}

const DEFAULT_ITERS = 500;

function makePipeline(scale: number, threshold: number): (xs: number[]) => number {
  const adjust = (v: number): number => (Math.imul(v, scale) + (v ^ 0x55)) | 0;
  const keep = (v: number): boolean => (v & 0xff) >= threshold;
  const combine = (acc: number, v: number): number => Math.imul(acc ^ v, 16777619) | 0;
  return (xs: number[]): number => xs.map(adjust).filter(keep).reduce(combine, 2166136261) >>> 0;
}

function runClosureHof(iters: number): number {
  const base: number[] = [];
  for (let i = 0; i < 64; i += 1) {
    base.push(i + 1);
  }

  let checksum = 0x811c9dc5;
  for (let it = 0; it < iters; it += 1) {
    const pipe = makePipeline((it % 7) + 3, (it * 13) & 0x7f);
    const out = pipe(base);
    const shifted = base
      .map((x: number, idx: number): number => ((x + it + idx) & 0x3ff))
      .filter((x: number): boolean => x % 3 !== 0)
      .reduce((acc: number, x: number): number => (acc + Math.imul(x, 17)) | 0, 0);
    checksum = (Math.imul(checksum ^ out, 16777619) ^ shifted) >>> 0;
  }
  return checksum >>> 0;
}

function parseIters(urlStr: string): number {
  const u = new URL(urlStr, "http://127.0.0.1");
  const raw = u.searchParams.get("iters");
  if (raw === null) return DEFAULT_ITERS;
  const n = Number(raw);
  if (!Number.isFinite(n) || n < 1) return DEFAULT_ITERS;
  return Math.min(Math.floor(n), 100_000);
}

export function runMicro(iters: number): MicroResult {
  const t0 = performance.now();
  const checksum = runClosureHof(iters);
  const elapsedMs = performance.now() - t0;
  return { micro: "closure_hof", iters, checksum, elapsedMs };
}

export default {
  async fetch(req: Request): Promise<Response> {
    const res = runMicro(parseIters(req.url));
    return new Response(JSON.stringify(res), {
      status: 200,
      headers: { "content-type": "application/json; charset=utf-8" },
    });
  },
};
