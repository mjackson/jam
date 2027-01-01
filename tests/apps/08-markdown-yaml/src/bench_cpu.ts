import { marked } from "marked";
import YAML from "yaml";

export interface MicroResult {
  micro: string;
  iters: number;
  checksum: number;
  elapsedMs: number;
}

const DEFAULT_ITERS = 10;

interface FrontmatterDoc {
  title?: string;
  version?: number;
  draft?: boolean;
  tags?: string[];
  limits?: { memoryMb?: number; cpuMs?: number };
}

const DOC_TEMPLATES: Array<{ fm: string; md: string }> = [
  {
    fm: [
      "title: Edge Worker Architecture",
      "version: 2",
      "draft: false",
      "tags:",
      "  - aot",
      "  - llvm",
      "  - sandbox",
      "limits:",
      "  memoryMb: 64",
      "  cpuMs: 5000",
    ].join("\n"),
    md: [
      "# Edge Worker Architecture",
      "",
      "Jam compiles **TypeScript** into *native* AOT modules with `zero` cold-start bloat.",
      "",
      "## Pipeline",
      "",
      "- Parse & bind TypeScript",
      "- Lower typed SSA to LLVM IR",
      "- Enforce seccomp & memory caps",
      "",
      "> Fast cold starts beat warm pools under bursty multi-tenant traffic.",
      "",
      "```ts",
      "export default { fetch: () => new Response('ok') };",
      "```",
    ].join("\n"),
  },
  {
    fm: [
      "title: Benchmark Methodology",
      "version: 4",
      "draft: true",
      "tags:",
      "  - hetzner",
      "  - paired-ab",
      "  - determinism",
      "limits:",
      "  memoryMb: 32",
      "  cpuMs: 1000",
    ].join("\n"),
    md: [
      "# Benchmark Methodology",
      "",
      "Always pair **baseline** and **candidate** on isolated CPU masks.",
      "",
      "| Metric | Target | Notes |",
      "| --- | ---: | --- |",
      "| Cold Start | < 1ms | Process + first response |",
      "| PSS | < 1MiB | Marginal per tenant |",
      "",
      "Read [the harness guide](https://example.com/bench) for full details.",
    ].join("\n"),
  },
];

function fnv1a(text: string, seed: number): number {
  let h = seed >>> 0;
  for (let i = 0; i < text.length; i += 1) {
    h = Math.imul(h ^ text.charCodeAt(i), 16777619) >>> 0;
  }
  return h >>> 0;
}

function runMarkdownYamlBench(iters: number): number {
  let checksum = 2166136261;
  let totalLen = 0;

  for (let i = 0; i < iters; i += 1) {
    const tpl = DOC_TEMPLATES[i & 1];
    const fmSrc = `${tpl.fm}\nrevision: ${i + 1}\n`;
    const mdSrc = `${tpl.md}\n\nRevision **#${i + 1}**.\n`;

    const meta = YAML.parse(fmSrc) as FrontmatterDoc & { revision?: number };
    const html = marked.parse(mdSrc) as string;

    totalLen = (totalLen + html.length) | 0;
    checksum = fnv1a(html, checksum);
    if (meta && typeof meta.title === "string") {
      checksum = fnv1a(meta.title, checksum);
    }
    const tagsLen = Array.isArray(meta?.tags) ? meta.tags.length : 0;
    const memMb = meta?.limits?.memoryMb ?? 0;
    const rev = meta?.revision ?? 0;
    checksum = Math.imul(checksum ^ tagsLen ^ memMb ^ rev, 16777619) >>> 0;
  }

  return (checksum ^ (totalLen >>> 0)) >>> 0;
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
  const checksum = runMarkdownYamlBench(iters);
  const elapsedMs = performance.now() - t0;
  return { micro: "rw_markdown_yaml", iters, checksum, elapsedMs };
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
