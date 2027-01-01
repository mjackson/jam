export interface MicroResult {
  micro: string;
  iters: number;
  checksum: number;
  elapsedMs: number;
}

const DEFAULT_ITERS = 400;

type VChild = VNode | string | number;

interface VNode {
  tag: string;
  attrs: Record<string, string>;
  children: VChild[];
}

function h(tag: string, attrs: Record<string, string>, children: VChild[]): VNode {
  return { tag, attrs, children };
}

function escapeHtml(value: string): string {
  let out = "";
  for (let i = 0; i < value.length; i += 1) {
    const ch = value.charCodeAt(i);
    if (ch === 38) out += "&amp;";
    else if (ch === 60) out += "&lt;";
    else if (ch === 62) out += "&gt;";
    else if (ch === 34) out += "&quot;";
    else if (ch === 39) out += "&#39;";
    else out += value.charAt(i);
  }
  return out;
}

function renderNode(node: VChild): string {
  if (typeof node === "string") return escapeHtml(node);
  if (typeof node === "number") return String(node);

  let html = "<" + node.tag;
  const keys = Object.keys(node.attrs);
  for (let i = 0; i < keys.length; i += 1) {
    const k = keys[i];
    html += " " + k + '="' + escapeHtml(node.attrs[k]) + '"';
  }
  html += ">";
  for (let i = 0; i < node.children.length; i += 1) {
    html += renderNode(node.children[i]);
  }
  html += "</" + node.tag + ">";
  return html;
}

function fnv1a(text: string, seed: number): number {
  let hVal = seed >>> 0;
  for (let i = 0; i < text.length; i += 1) {
    hVal = Math.imul(hVal ^ text.charCodeAt(i), 16777619) >>> 0;
  }
  return hVal >>> 0;
}

function buildPage(iter: number): VNode {
  const items: VChild[] = [];
  for (let i = 0; i < 6; i += 1) {
    const label = `Item #${iter + i} <tag & "quote">`;
    items.push(
      h("li", { class: i % 2 === 0 ? "row even" : "row odd", "data-id": String(i) }, [
        h("span", { class: "label" }, [label]),
        h("strong", {}, [(iter + i) * 7]),
      ]),
    );
  }
  return h("section", { class: "card", id: `card-${iter}` }, [
    h("header", {}, [h("h1", {}, [`Jam SSR & Benchmarks '${iter}'`])]),
    h("ul", { class: "items" }, items),
  ]);
}

function runSsrString(iters: number): number {
  let checksum = 2166136261;
  let totalLen = 0;
  for (let i = 0; i < iters; i += 1) {
    const html = renderNode(buildPage(i));
    totalLen = (totalLen + html.length) | 0;
    checksum = fnv1a(html, checksum);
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
  const checksum = runSsrString(iters);
  const elapsedMs = performance.now() - t0;
  return { micro: "ssr_string", iters, checksum, elapsedMs };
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
