import { z } from "zod";

export interface MicroResult {
  micro: string;
  iters: number;
  checksum: number;
  elapsedMs: number;
}

const DEFAULT_ITERS = 100;

const LineItemSchema = z.object({
  sku: z.string().min(3).max(24),
  qty: z.number().int().positive().max(100),
  unitCents: z.number().int().nonnegative(),
  tags: z.array(z.string().min(1)).default([]),
});

const OrderPayloadSchema = z.object({
  orderId: z.string().min(4),
  customer: z.object({
    name: z.string().min(2).max(64),
    email: z.string().email(),
    tier: z.enum(["free", "pro", "enterprise"]).default("free"),
  }),
  region: z.enum(["us-east", "eu-west", "ap-south"]),
  items: z.array(LineItemSchema).min(1),
  coupon: z.string().startsWith("SAVE").optional(),
  metadata: z
    .record(z.string(), z.union([z.string(), z.number(), z.boolean()]))
    .optional(),
});

function fnv1a(text: string, seed: number): number {
  let h = seed >>> 0;
  for (let i = 0; i < text.length; i += 1) {
    h = Math.imul(h ^ text.charCodeAt(i), 16777619) >>> 0;
  }
  return h >>> 0;
}

const REGIONS = ["us-east", "eu-west", "ap-south"] as const;
const TIERS = ["free", "pro", "enterprise"] as const;

function makePayload(i: number): unknown {
  const mode = i % 5;
  if (mode === 3) {
    // Invalid email + negative qty + invalid region
    return {
      orderId: `ord-${i}`,
      customer: { name: "A", email: "not-an-email", tier: "gold" },
      region: "mars-1",
      items: [{ sku: "X", qty: -2, unitCents: 100 }],
    };
  }
  if (mode === 4) {
    // Empty items + bad coupon prefix
    return {
      orderId: `ord-${i}`,
      customer: { name: "Ada Lovelace", email: `ada${i}@example.com` },
      region: REGIONS[i % 3],
      items: [],
      coupon: "BAD10",
    };
  }
  return {
    orderId: `ord-${1000 + i}`,
    customer: {
      name: `Customer ${i}`,
      email: `user${i}@jam-edge.dev`,
      tier: TIERS[i % 3],
    },
    region: REGIONS[i % 3],
    items: [
      {
        sku: `SKU-${(i * 7) % 900 + 100}`,
        qty: (i % 5) + 1,
        unitCents: 499 + (i % 7) * 100,
        tags: ["digital", REGIONS[i % 3]],
      },
      {
        sku: `ADD-${(i * 11) % 900 + 100}`,
        qty: 1,
        unitCents: 199,
      },
    ],
    coupon: mode === 0 ? `SAVE${(i % 4) * 5 + 5}` : undefined,
    metadata: {
      source: "checkout",
      attempt: (i % 3) + 1,
      express: (i & 1) === 0,
    },
  };
}

function runZodBench(iters: number): number {
  let checksum = 2166136261;
  let validCount = 0;
  let issueCount = 0;

  for (let i = 0; i < iters; i += 1) {
    const res = OrderPayloadSchema.safeParse(makePayload(i));
    if (res.success) {
      validCount += 1;
      let totalCents = 0;
      for (let j = 0; j < res.data.items.length; j += 1) {
        const it = res.data.items[j];
        totalCents = (totalCents + Math.imul(it.qty, it.unitCents)) | 0;
      }
      checksum = fnv1a(res.data.orderId, checksum);
      checksum = fnv1a(res.data.customer.tier, checksum);
      checksum = Math.imul(checksum ^ totalCents ^ res.data.items.length, 16777619) >>> 0;
    } else {
      const issues = res.error.issues;
      issueCount += issues.length;
      for (let j = 0; j < issues.length; j += 1) {
        checksum = fnv1a(issues[j].code, checksum);
        checksum = Math.imul(checksum ^ issues[j].path.length, 16777619) >>> 0;
      }
    }
  }

  return (checksum ^ Math.imul(validCount, 31) ^ Math.imul(issueCount, 131)) >>> 0;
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
  const checksum = runZodBench(iters);
  const elapsedMs = performance.now() - t0;
  return { micro: "rw_zod", iters, checksum, elapsedMs };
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
