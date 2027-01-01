export interface MicroResult {
  micro: string;
  iters: number;
  checksum: number;
  elapsedMs: number;
}

const DEFAULT_ITERS = 300;

async function leafCompute(seed: number, step: number): Promise<number> {
  let acc = (seed ^ Math.imul(step, 2654435761)) | 0;
  for (let i = 0; i < 8; i += 1) {
    acc = (Math.imul(acc ^ (i + step), 16777619) + ((acc >>> 7) | 0)) | 0;
  }
  return acc >>> 0;
}

async function stageLeafSettled(x: number, k: number): Promise<number> {
  const settled = await Promise.resolve((x ^ (k * 31)) >>> 0);
  const leaf = await leafCompute(settled, k);
  return ((leaf ^ settled) + k) >>> 0;
}

async function stageDeepA(x: number, k: number): Promise<number> {
  const v = await stageLeafSettled(x, k);
  return (Math.imul(v ^ 0x5bd1e995, 16777619) ^ (v >>> 13)) >>> 0;
}

async function stageDeepB(x: number, k: number): Promise<number> {
  const a = await stageDeepA(x, k);
  const b = await Promise.resolve((a + Math.imul(k, 97)) >>> 0);
  return (a ^ ((b << 5) | (b >>> 27))) >>> 0;
}

async function stageDeepC(x: number, k: number): Promise<number> {
  const prev = await stageDeepB(x, k);
  const refined = await leafCompute(prev, k + 3);
  return (prev ^ refined ^ 0x9e3779b9) >>> 0;
}

async function fanOutPipeline(iter: number, acc: number): Promise<number> {
  const base = (acc ^ Math.imul(iter + 1, 2246822519)) >>> 0;
  const results = await Promise.all([
    stageDeepC(base, 1),
    stageDeepC(base ^ 0x11111111, 2),
    stageDeepC(base ^ 0x22222222, 3),
    stageDeepC(base ^ 0x33333333, 4),
  ]);

  let folded = acc >>> 0;
  for (let i = 0; i < results.length; i += 1) {
    folded = Math.imul(folded ^ results[i], 16777619) >>> 0;
  }

  // Additional settled-await microtask hops after fan-out join.
  const hop1 = await Promise.resolve((folded ^ (iter << 3)) >>> 0);
  const hop2 = await stageDeepA(hop1, (iter & 7) + 1);
  return (folded ^ hop2) >>> 0;
}

async function runAsyncPipeline(iters: number): Promise<number> {
  let checksum = 2166136261;
  for (let i = 0; i < iters; i += 1) {
    checksum = await fanOutPipeline(i, checksum);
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

export async function runMicro(iters: number): Promise<MicroResult> {
  const t0 = performance.now();
  const checksum = await runAsyncPipeline(iters);
  const elapsedMs = performance.now() - t0;
  return { micro: "async_pipeline", iters, checksum, elapsedMs };
}

export default {
  async fetch(req: Request): Promise<Response> {
    const res = await runMicro(parseIters(req.url));
    return new Response(JSON.stringify(res), {
      status: 200,
      headers: { "content-type": "application/json; charset=utf-8" },
    });
  },
};
