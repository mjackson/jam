export interface MicroResult {
  micro: string;
  iters: number;
  checksum: number;
  elapsedMs: number;
}

const DEFAULT_ITERS = 200;

interface RawEvent {
  id: string;
  tenant: string;
  region: string;
  status: number;
  latencyMs: number;
  bytes: number;
  tags: string[];
  ok: boolean;
}

interface NormalizedEvent {
  id: string;
  tenant: string;
  region: string;
  latencyMs: number;
  bytes: number;
  bucket: string;
}

interface SummaryPayload {
  batch: number;
  validCount: number;
  totalLatency: number;
  totalBytes: number;
  fastCount: number;
  topIds: string[];
}

function fnv1a(text: string, seed: number): number {
  let h = seed >>> 0;
  for (let i = 0; i < text.length; i += 1) {
    h = Math.imul(h ^ text.charCodeAt(i), 16777619) >>> 0;
  }
  return h >>> 0;
}

function makeBatchJson(iter: number): string {
  const rows: RawEvent[] = [];
  for (let i = 0; i < 8; i += 1) {
    const n = iter * 8 + i;
    const region = i % 3 === 0 ? "us-east" : i % 3 === 1 ? "eu-west" : "ap-south";
    const status = i === 6 && iter % 4 === 0 ? 502 : i === 5 && iter % 3 === 0 ? 404 : 200;
    rows.push({
      id: `evt-${n}`,
      tenant: `t-${n % 5}`,
      region,
      status,
      latencyMs: (n * 17) % 120 + 4,
      bytes: ((n * 251) % 4096) + 128,
      tags: ["edge", region, status === 200 ? "ok" : "err"],
      ok: status >= 200 && status < 400,
    });
  }
  return JSON.stringify({ batch: iter, events: rows });
}

function isValidEvent(ev: RawEvent): boolean {
  if (!ev || typeof ev !== "object") return false;
  if (typeof ev.id !== "string" || ev.id.length === 0) return false;
  if (typeof ev.tenant !== "string" || ev.tenant.length === 0) return false;
  if (typeof ev.region !== "string" || ev.region.length === 0) return false;
  if (typeof ev.status !== "number" || ev.status < 100 || ev.status >= 600) return false;
  if (typeof ev.latencyMs !== "number" || ev.latencyMs < 0) return false;
  if (typeof ev.bytes !== "number" || ev.bytes < 0) return false;
  if (!Array.isArray(ev.tags) || ev.tags.length < 2) return false;
  return ev.ok === true && ev.status === 200;
}

function runApiTransform(iters: number): number {
  let checksum = 2166136261;
  for (let i = 0; i < iters; i += 1) {
    const raw = makeBatchJson(i);
    const parsed = JSON.parse(raw) as { batch: number; events: RawEvent[] };

    const valid: NormalizedEvent[] = parsed.events
      .filter((ev) => isValidEvent(ev))
      .map((ev) => ({
        id: ev.id,
        tenant: ev.tenant,
        region: ev.region,
        latencyMs: ev.latencyMs,
        bytes: ev.bytes,
        bucket: ev.latencyMs < 40 ? "fast" : ev.latencyMs < 85 ? "normal" : "slow",
      }));

    const totalLatency = valid.reduce((acc, ev) => acc + ev.latencyMs, 0);
    const totalBytes = valid.reduce((acc, ev) => acc + ev.bytes, 0);
    const fastCount = valid.reduce(
      (acc, ev) => (ev.bucket === "fast" ? acc + 1 : acc),
      0,
    );
    const topIds = valid.map((ev) => `${ev.id}:${ev.bucket}`);

    const summary: SummaryPayload = {
      batch: parsed.batch,
      validCount: valid.length,
      totalLatency,
      totalBytes,
      fastCount,
      topIds,
    };
    const encoded = JSON.stringify(summary);
    checksum = fnv1a(encoded, checksum);
    checksum = Math.imul(checksum ^ totalLatency ^ totalBytes ^ fastCount, 16777619) >>> 0;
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
  const checksum = runApiTransform(iters);
  const elapsedMs = performance.now() - t0;
  return { micro: "api_transform", iters, checksum, elapsedMs };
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
