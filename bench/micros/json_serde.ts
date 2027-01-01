export interface MicroResult {
  micro: string;
  iters: number;
  checksum: number;
  elapsedMs: number;
}

const DEFAULT_ITERS = 500;

interface Item {
  sku: string;
  qty: number;
  priceCents: number;
  taxable: boolean;
}

interface Payload {
  id: number;
  user: string;
  role: string;
  active: boolean;
  tags: string[];
  metrics: { latencyMs: number; retries: number; region: string };
  items: Item[];
}

function fnv1a(text: string, seed: number): number {
  let h = seed >>> 0;
  for (let i = 0; i < text.length; i += 1) {
    h = Math.imul(h ^ text.charCodeAt(i), 16777619) >>> 0;
  }
  return h >>> 0;
}

function buildPayload(iter: number): Payload {
  return {
    id: 1000 + iter,
    user: iter % 2 === 0 ? "ada-lovelace" : "grace-hopper",
    role: iter % 3 === 0 ? "admin" : "engineer",
    active: (iter & 1) === 0,
    tags: ["edge", "aot", "bench", iter % 5 === 0 ? "canary" : "stable"],
    metrics: {
      latencyMs: (iter % 47) + 1,
      retries: iter % 4,
      region: iter % 2 === 0 ? "us-west" : "eu-central",
    },
    items: [
      { sku: "cpu-small", qty: (iter % 5) + 1, priceCents: 1200, taxable: true },
      { sku: "mem-pack", qty: (iter % 3) + 2, priceCents: 450, taxable: false },
      { sku: "net-egress", qty: (iter % 7) + 1, priceCents: 99, taxable: true },
    ],
  };
}

function runJsonSerde(iters: number): number {
  let checksum = 2166136261;
  for (let i = 0; i < iters; i += 1) {
    const obj = buildPayload(i);
    const encoded = JSON.stringify(obj);
    const decoded = JSON.parse(encoded) as Payload;

    let totalCents = 0;
    for (let j = 0; j < decoded.items.length; j += 1) {
      const it = decoded.items[j];
      totalCents = (totalCents + Math.imul(it.qty, it.priceCents)) | 0;
    }

    checksum = fnv1a(encoded, checksum);
    checksum = Math.imul(checksum ^ decoded.id ^ totalCents ^ decoded.tags.length, 16777619) >>> 0;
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
  const checksum = runJsonSerde(iters);
  const elapsedMs = performance.now() - t0;
  return { micro: "json_serde", iters, checksum, elapsedMs };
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
