export interface MicroResult {
  micro: string;
  iters: number;
  checksum: number;
  elapsedMs: number;
}

const DEFAULT_ITERS = 2000;

const RE_USER = /^\/api\/(v[12])\/users\/([0-9]+)(?:\/profile)?$/;
const RE_ORDER = /^\/api\/(v[12])\/orgs\/([a-z0-9-]+)\/orders\/([A-Z]{2}-[0-9]{4,8})$/;
const RE_POST = /^\/([a-z]{2})\/blog\/([0-9]{4})\/([a-z0-9-]+)$/;
const RE_ASSET = /^\/static\/(js|css|img)\/([a-zA-Z0-9._-]+)\.([a-z0-9]{2,5})$/;
const RE_TOKEN = /([a-z]+)=([a-zA-Z0-9_-]+)/g;

const PATHS: string[] = [
  "/api/v1/users/42/profile",
  "/api/v2/orgs/jam-edge/orders/US-902104",
  "/en/blog/2026/aot-compiler-benchmarks",
  "/static/js/runtime.bundle.min.js",
  "/api/v2/users/1337",
  "/de/blog/2027/zero-copy-http-routing",
  "/unknown/path/fallback/check",
];

function fnv1a(text: string, seed: number): number {
  let h = seed >>> 0;
  for (let i = 0; i < text.length; i += 1) {
    h = Math.imul(h ^ text.charCodeAt(i), 16777619) >>> 0;
  }
  return h >>> 0;
}

function matchRoute(path: string, seed: number): number {
  let h = seed >>> 0;
  let m = RE_USER.exec(path);
  if (m !== null) {
    h = fnv1a(m[1], h ^ 1);
    h = fnv1a(m[2], h);
    return h;
  }
  m = RE_ORDER.exec(path);
  if (m !== null) {
    h = fnv1a(m[1], h ^ 2);
    h = fnv1a(m[2], h);
    h = fnv1a(m[3], h);
    return h;
  }
  m = RE_POST.exec(path);
  if (m !== null) {
    h = fnv1a(m[1], h ^ 3);
    h = fnv1a(m[2], h);
    h = fnv1a(m[3], h);
    return h;
  }
  m = RE_ASSET.exec(path);
  if (m !== null) {
    h = fnv1a(m[1], h ^ 4);
    h = fnv1a(m[2], h);
    h = fnv1a(m[3], h);
    return h;
  }
  return (h ^ 0x404) >>> 0;
}

function runRegexRoute(iters: number): number {
  let checksum = 2166136261;
  const querySample = "env=prod&tier=edge&region=hil1&ver=150";
  for (let i = 0; i < iters; i += 1) {
    const p = PATHS[i % PATHS.length];
    checksum = matchRoute(p, checksum);
    if ((i & 3) === 0) {
      RE_TOKEN.lastIndex = 0;
      let tok = RE_TOKEN.exec(querySample);
      while (tok !== null) {
        checksum = fnv1a(tok[1], checksum);
        checksum = fnv1a(tok[2], checksum);
        tok = RE_TOKEN.exec(querySample);
      }
    }
  }
  return checksum >>> 0;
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
  const checksum = runRegexRoute(iters);
  const elapsedMs = performance.now() - t0;
  return { micro: "regex_route", iters, checksum, elapsedMs };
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
