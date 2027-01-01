const DEFAULT_ITERS = 5000;

function computeLine(entry, factor) {
  let base = entry.qty * entry.price + entry.id;
  if (entry.kind === "discount") {
    base -= entry.off;
  } else if (entry.kind === "bundle") {
    base += entry.extra * 2;
  } else if (entry.kind === "credit") {
    base = entry.credit - base;
  }
  return (base * factor) | 0;
}

function readTag(entry) {
  return entry.id ^ (entry.qty << 3) ^ entry.price;
}

function runDynamicJs(iters) {
  // Dominant shape (99% of calls) plus 3 rare polymorphic shapes (1% total).
  const dominant = { kind: "item", id: 7, qty: 3, price: 42 };
  const rareDiscount = { off: 5, kind: "discount", price: 40, id: 9, qty: 2 };
  const rareBundle = { price: 55, qty: 4, extra: 11, id: 12, kind: "bundle" };
  const rareCredit = { credit: 100, id: 15, kind: "credit", qty: 1, price: 30 };

  let hash = 2166136261;
  for (let i = 0; i < iters; i += 1) {
    let rec = dominant;
    const mod = i % 100;
    if (mod === 99) {
      const rareKind = Math.floor(i / 100) % 3;
      if (rareKind === 0) rec = rareDiscount;
      else if (rareKind === 1) rec = rareBundle;
      else rec = rareCredit;
    } else {
      rec.qty = (i & 7) + 1;
      rec.price = 30 + (i % 29);
    }

    const v1 = computeLine(rec, (i & 3) + 1);
    const v2 = readTag(rec);
    hash = Math.imul(hash ^ v1 ^ v2, 16777619) | 0;
  }
  return hash >>> 0;
}

function parseIters(urlStr) {
  const u = new URL(urlStr, "http://127.0.0.1");
  const raw = u.searchParams.get("iters");
  if (raw === null) return DEFAULT_ITERS;
  const n = Number(raw);
  if (!Number.isFinite(n) || n < 1) return DEFAULT_ITERS;
  return Math.min(Math.floor(n), 10000000);
}

export function runMicro(iters) {
  const t0 = performance.now();
  const checksum = runDynamicJs(iters);
  const elapsedMs = performance.now() - t0;
  return { micro: "dynamic_js", iters, checksum, elapsedMs };
}

export default {
  async fetch(req) {
    const res = runMicro(parseIters(req.url));
    return new Response(JSON.stringify(res), {
      status: 200,
      headers: { "content-type": "application/json; charset=utf-8" },
    });
  },
};
