export interface MicroResult {
  micro: string;
  iters: number;
  checksum: number;
  elapsedMs: number;
}

const DEFAULT_ITERS = 15;

interface Vec3 {
  x: number;
  y: number;
  z: number;
}

interface Sphere {
  cx: number;
  cy: number;
  cz: number;
  r: number;
  cr: number;
  cg: number;
  cb: number;
}

function vecAdd(a: Vec3, b: Vec3): Vec3 {
  return { x: a.x + b.x, y: a.y + b.y, z: a.z + b.z };
}

function vecSub(a: Vec3, b: Vec3): Vec3 {
  return { x: a.x - b.x, y: a.y - b.y, z: a.z - b.z };
}

function vecScale(a: Vec3, s: number): Vec3 {
  return { x: a.x * s, y: a.y * s, z: a.z * s };
}

function vecDot(a: Vec3, b: Vec3): number {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

function vecNorm(a: Vec3): Vec3 {
  const len = Math.sqrt(vecDot(a, a));
  if (len <= 0.0) return { x: 0.0, y: 0.0, z: 0.0 };
  const inv = 1.0 / len;
  return { x: a.x * inv, y: a.y * inv, z: a.z * inv };
}

function intersectSphere(ro: Vec3, rd: Vec3, s: Sphere): number {
  const ocx = ro.x - s.cx;
  const ocy = ro.y - s.cy;
  const ocz = ro.z - s.cz;
  const b = ocx * rd.x + ocy * rd.y + ocz * rd.z;
  const c = ocx * ocx + ocy * ocy + ocz * ocz - s.r * s.r;
  const disc = b * b - c;
  if (disc < 0.0) return -1.0;
  const t = -b - Math.sqrt(disc);
  return t > 0.001 ? t : -1.0;
}

function clampByte(v: number): number {
  if (v <= 0.0) return 0;
  if (v >= 1.0) return 255;
  return Math.floor(v * 255.0) | 0;
}

function runRaytraceVec(iters: number): number {
  const width = 16;
  const height = 16;
  const fb = new Float64Array(width * height * 3);
  const lightDir = vecNorm({ x: 0.6, y: 0.75, z: 0.45 });
  const origin: Vec3 = { x: 0.0, y: 0.25, z: 0.0 };

  const spheres: Sphere[] = [
    { cx: 0.0, cy: 0.0, cz: -4.2, r: 1.05, cr: 0.9, cg: 0.25, cb: 0.2 },
    { cx: -1.65, cy: -0.25, cz: -4.8, r: 0.75, cr: 0.2, cg: 0.8, cb: 0.35 },
    { cx: 1.55, cy: 0.35, cz: -5.1, r: 0.85, cr: 0.2, cg: 0.45, cb: 0.95 },
    { cx: 0.0, cy: -101.0, cz: -4.0, r: 100.0, cr: 0.65, cg: 0.65, cb: 0.7 },
  ];

  let hash = 2166136261;
  for (let frame = 0; frame < iters; frame += 1) {
    const phase = (frame % 16) * 0.0625;
    spheres[0].cx = -0.5 + phase;
    spheres[1].cy = -0.35 + phase * 0.5;
    spheres[2].cz = -5.4 + phase * 0.8;

    let idx = 0;
    for (let y = 0; y < height; y += 1) {
      const py = 1.0 - (2.0 * (y + 0.5)) / height;
      for (let x = 0; x < width; x += 1) {
        const px = (2.0 * (x + 0.5)) / width - 1.0;
        const dir = vecNorm({ x: px, y: py, z: -1.5 });

        let bestT = 1e9;
        let hitIdx = -1;
        for (let i = 0; i < spheres.length; i += 1) {
          const t = intersectSphere(origin, dir, spheres[i]);
          if (t > 0.0 && t < bestT) {
            bestT = t;
            hitIdx = i;
          }
        }

        let r = 0.08;
        let g = 0.12 + 0.2 * (py * 0.5 + 0.5);
        let b = 0.22 + 0.35 * (py * 0.5 + 0.5);

        if (hitIdx >= 0) {
          const sp = spheres[hitIdx];
          const hit = vecAdd(origin, vecScale(dir, bestT));
          const normal = vecNorm(vecSub(hit, { x: sp.cx, y: sp.cy, z: sp.cz }));
          const ndl = vecDot(normal, lightDir);
          const diff = ndl > 0.0 ? ndl : 0.0;
          const ambient = 0.15;
          const shade = ambient + diff * 0.85;
          r = sp.cr * shade;
          g = sp.cg * shade;
          b = sp.cb * shade;
        }

        fb[idx] = r;
        fb[idx + 1] = g;
        fb[idx + 2] = b;
        idx += 3;
      }
    }

    for (let p = 0; p < fb.length; p += 1) {
      const q = clampByte(fb[p]);
      hash = Math.imul(hash ^ q, 16777619) | 0;
    }
  }

  return hash >>> 0;
}

function parseIters(urlStr: string): number {
  const u = new URL(urlStr, "http://127.0.0.1");
  const raw = u.searchParams.get("iters");
  if (raw === null) return DEFAULT_ITERS;
  const n = Number(raw);
  if (!Number.isFinite(n) || n < 1) return DEFAULT_ITERS;
  return Math.min(Math.floor(n), 10_000);
}

export function runMicro(iters: number): MicroResult {
  const t0 = performance.now();
  const checksum = runRaytraceVec(iters);
  const elapsedMs = performance.now() - t0;
  return { micro: "raytrace_vec", iters, checksum, elapsedMs };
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
