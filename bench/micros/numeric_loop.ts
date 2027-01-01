export interface MicroResult {
  micro: string;
  iters: number;
  checksum: number;
  elapsedMs: number;
}

const DEFAULT_ITERS = 2000;

function makeCrcTable(): Uint32Array {
  const table = new Uint32Array(256);
  for (let i = 0; i < 256; i += 1) {
    let c = i >>> 0;
    for (let k = 0; k < 8; k += 1) {
      c = (c & 1) !== 0 ? ((0xedb88320 ^ (c >>> 1)) >>> 0) : (c >>> 1);
    }
    table[i] = c >>> 0;
  }
  return table;
}

const CRC_TABLE = makeCrcTable();

function runNumericLoop(iters: number): number {
  let crc = 0xffffffff;
  let score = 0;
  let fAcc = 0.0;

  // 4x4 row-major matrices updated deterministically in-place.
  const a = new Float64Array([
    1.125, -0.5, 0.25, 0.75,
    0.5, 1.25, -0.125, 0.375,
    -0.25, 0.625, 1.0, -0.5,
    0.875, -0.25, 0.5, 1.125,
  ]);
  const b = new Float64Array([
    0.5, 0.25, -0.75, 0.125,
    -0.375, 1.0, 0.5, 0.25,
    0.75, -0.5, 1.25, -0.25,
    0.125, 0.375, -0.5, 0.875,
  ]);

  for (let it = 0; it < iters; it += 1) {
    // Tight i32 scoring branch loop.
    let localScore = 0;
    for (let j = 1; j <= 64; j += 1) {
      const v = (it + j) | 0;
      const w = (j & 3) === 0 ? 3 : ((j & 1) === 0 ? 2 : 1);
      localScore = (localScore + Math.imul(v, w)) | 0;
      crc = (CRC_TABLE[(crc ^ (v & 0xff)) & 0xff] ^ (crc >>> 8)) >>> 0;
    }
    score = (score + localScore) | 0;

    // 4x4 f64 matrix dot-product accumulation.
    let mSum = 0.0;
    const shift = (it & 7) * 0.03125;
    for (let r = 0; r < 4; r += 1) {
      for (let c = 0; c < 4; c += 1) {
        let cell = 0.0;
        const rOff = r * 4;
        for (let k = 0; k < 4; k += 1) {
          cell += (a[rOff + k] + shift) * (b[k * 4 + c] - shift);
        }
        mSum += cell;
      }
    }
    fAcc += mSum * 0.0625;
  }

  const fBits = Math.floor(fAcc * 1024.0) | 0;
  return (crc ^ (score >>> 0) ^ (fBits >>> 0) ^ 0x9e3779b9) >>> 0;
}

function parseIters(urlStr: string): number {
  const u = new URL(urlStr, "http://127.0.0.1");
  const raw = u.searchParams.get("iters");
  if (raw === null) return DEFAULT_ITERS;
  const n = Number(raw);
  if (!Number.isFinite(n) || n < 1) return DEFAULT_ITERS;
  return Math.min(Math.floor(n), 1_000_000);
}

export function runMicro(iters: number): MicroResult {
  const t0 = performance.now();
  const checksum = runNumericLoop(iters);
  const elapsedMs = performance.now() - t0;
  return { micro: "numeric_loop", iters, checksum, elapsedMs };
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
