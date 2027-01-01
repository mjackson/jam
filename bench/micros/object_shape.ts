export interface MicroResult {
  micro: string;
  iters: number;
  checksum: number;
  elapsedMs: number;
}

const DEFAULT_ITERS = 5000;

interface MonoPoint {
  x: number;
  y: number;
  z: number;
  w: number;
}

interface PolyBase {
  tag: number;
  a: number;
  b: number;
  c?: number;
  d?: number;
  e?: number;
}

function readMono(p: MonoPoint): number {
  return (p.x + Math.imul(p.y, 3) + Math.imul(p.z, 5) + Math.imul(p.w, 7)) | 0;
}

function stepMono(p: MonoPoint, k: number): void {
  p.x = (p.x + k) | 0;
  p.y = (p.y + (k ^ p.x)) | 0;
  p.z = (p.z + Math.imul(k, 3)) | 0;
  p.w = (p.w ^ (p.z + 17)) | 0;
}

function readPoly(obj: PolyBase): number {
  return (Math.imul(obj.tag, 31) + obj.a + Math.imul(obj.b, 3)) | 0;
}

function runObjectShape(iters: number): number {
  const mono: MonoPoint[] = [
    { x: 1, y: 2, z: 3, w: 4 },
    { x: 5, y: 6, z: 7, w: 8 },
    { x: 9, y: 10, z: 11, w: 12 },
    { x: 13, y: 14, z: 15, w: 16 },
  ];

  // 4 distinct shapes triggering polymorphic property access sites.
  const poly: PolyBase[] = [
    { tag: 1, a: 10, b: 20 },
    { a: 11, tag: 2, b: 21, c: 31 },
    { b: 22, a: 12, tag: 3, d: 42 },
    { tag: 4, b: 23, c: 33, d: 43, a: 13, e: 53 },
  ];

  let hash = 2166136261;
  for (let i = 0; i < iters; i += 1) {
    const m = mono[i & 3];
    stepMono(m, i + 1);
    const mv = readMono(m);

    const p = poly[i & 3];
    p.a = (p.a + (i & 15)) | 0;
    p.b = (p.b + (mv & 7)) | 0;
    const pv = readPoly(p);

    hash = Math.imul(hash ^ (mv | 0), 16777619) | 0;
    hash = Math.imul(hash ^ (pv | 0), 16777619) | 0;
  }

  return hash >>> 0;
}

function parseIters(urlStr: string): number {
  const u = new URL(urlStr, "http://127.0.0.1");
  const raw = u.searchParams.get("iters");
  if (raw === null) return DEFAULT_ITERS;
  const n = Number(raw);
  if (!Number.isFinite(n) || n < 1) return DEFAULT_ITERS;
  return Math.min(Math.floor(n), 10_000_000);
}

export function runMicro(iters: number): MicroResult {
  const t0 = performance.now();
  const checksum = runObjectShape(iters);
  const elapsedMs = performance.now() - t0;
  return { micro: "object_shape", iters, checksum, elapsedMs };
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
