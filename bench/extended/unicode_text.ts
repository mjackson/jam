export interface MicroResult {
  micro: string;
  iters: number;
  checksum: number;
  elapsedMs: number;
}

const DEFAULT_ITERS = 500;

const CORPUS: string[] = [
  "  CAFÉ Résumé — NAÏVE Über-Worker 🚀🔥 | key=val,tag=Été  ",
  "ПРИВЕТ Мир! ⚡ Тест-Анализ: Москва, Киев, Минск — 🌍✨",
  "東京エッジ・ランタイム 2027 🧪 日本語トークン分割：高速処理、安全設計",
  "Αθήνα & Ωμέγα — ΚΩΔΙΚΑΣ: αλγόριθμος, ταχύτητα 🎯💡",
  "Español: Piñata, Mañana, Crème Brûlée — 🎉📦 key=año,zone=eu  ",
];

function fnv1aUtf16(text: string, seed: number): number {
  let h = seed >>> 0;
  for (let i = 0; i < text.length; i += 1) {
    h = Math.imul(h ^ text.charCodeAt(i), 16777619) >>> 0;
  }
  return h >>> 0;
}

function normalizeAndTokenize(raw: string, iter: number): number {
  let s = raw.toLowerCase();
  s = s.replace("—", " ").replace("|", " ").replace("：", ":").replace("、", ",");

  const colonIdx = s.indexOf(":");
  const body = colonIdx >= 0 ? s.slice(colonIdx + 1) : s.slice(2, s.length - 2);
  const head = colonIdx >= 0 ? s.slice(0, colonIdx) : s.slice(0, 6);

  const chunks = body.split(",");
  let hash = fnv1aUtf16(head, 2166136261 ^ iter);
  let nonAsciiUnits = 0;
  let surrogateCount = 0;

  for (let i = 0; i < chunks.length; i += 1) {
    const words = chunks[i].split(" ");
    for (let j = 0; j < words.length; j += 1) {
      const w = words[j];
      if (w.length === 0) continue;
      const eqIdx = w.indexOf("=");
      const tok = eqIdx >= 0 ? w.slice(eqIdx + 1) : w;
      hash = fnv1aUtf16(tok, hash);
      for (let k = 0; k < tok.length; k += 1) {
        const cu = tok.charCodeAt(k);
        if (cu >= 0x80) nonAsciiUnits += 1;
        if (cu >= 0xd800 && cu <= 0xdbff) surrogateCount += 1;
      }
    }
  }

  return (
    hash ^
    Math.imul(nonAsciiUnits, 2654435761) ^
    Math.imul(surrogateCount, 31) ^
    s.length
  ) >>> 0;
}

function runUnicodeText(iters: number): number {
  let checksum = 2166136261;
  for (let i = 0; i < iters; i += 1) {
    const doc = CORPUS[i % CORPUS.length];
    const h = normalizeAndTokenize(doc, i);
    checksum = Math.imul(checksum ^ h, 16777619) >>> 0;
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
  const checksum = runUnicodeText(iters);
  const elapsedMs = performance.now() - t0;
  return { micro: "unicode_text", iters, checksum, elapsedMs };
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
