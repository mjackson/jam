export interface MicroResult {
  micro: string;
  iters: number;
  checksum: number;
  elapsedMs: number;
}

const DEFAULT_ITERS = 15;

type AttrValue = string | number | boolean | null | undefined;
type Attrs = Record<string, AttrValue>;
type Child = ElementNode | string | number | boolean | null | undefined;

interface ElementNode {
  tag: string;
  attrs: Attrs;
  children: Child[];
}

function el(tag: string, attrs: Attrs, children: Child[]): ElementNode {
  return { tag, attrs, children };
}

function escapeHtml(text: string): string {
  let out = "";
  for (let i = 0; i < text.length; i += 1) {
    const ch = text.charCodeAt(i);
    if (ch === 38) out += "&amp;";
    else if (ch === 60) out += "&lt;";
    else if (ch === 62) out += "&gt;";
    else if (ch === 34) out += "&quot;";
    else if (ch === 39) out += "&#39;";
    else out += text.charAt(i);
  }
  return out;
}

function isVoidTag(tag: string): boolean {
  return tag === "input" || tag === "br" || tag === "hr" || tag === "meta";
}

function render(node: Child): string {
  if (node === null || node === undefined || typeof node === "boolean") {
    return "";
  }
  if (typeof node === "string") {
    return escapeHtml(node);
  }
  if (typeof node === "number") {
    return String(node);
  }
  let html = "<" + node.tag;
  const keys = Object.keys(node.attrs);
  for (let i = 0; i < keys.length; i += 1) {
    const key = keys[i];
    const val = node.attrs[key];
    if (val === null || val === undefined || val === false) {
      continue;
    }
    if (val === true) {
      html += " " + key;
    } else {
      html += " " + key + '="' + escapeHtml(String(val)) + '"';
    }
  }
  if (isVoidTag(node.tag)) {
    return html + "/>";
  }
  html += ">";
  for (let i = 0; i < node.children.length; i += 1) {
    html += render(node.children[i]);
  }
  html += "</" + node.tag + ">";
  return html;
}

function renderBadge(label: string, tone: string, active: boolean): ElementNode {
  return el(
    "span",
    {
      class: active ? `badge badge-${tone} is-active` : `badge badge-${tone}`,
      "data-tone": tone,
      hidden: !active,
    },
    [label],
  );
}

function renderTable(iter: number): ElementNode {
  const rows: Child[] = [];
  for (let i = 0; i < 6; i += 1) {
    const isWarn = (iter + i) % 3 === 0;
    const user = `User <${iter}-${i}> & Co`;
    rows.push(
      el(
        "tr",
        {
          class: i % 2 === 0 ? "row even" : "row odd",
          "data-row": i,
          "aria-selected": i === iter % 6,
        },
        [
          el("td", { class: "cell-id" }, [`#${iter * 10 + i}`]),
          el("td", { class: "cell-user" }, [user]),
          el("td", { class: "cell-status" }, [
            renderBadge(isWarn ? "warn" : "ok", isWarn ? "amber" : "green", true),
          ]),
          el("td", { class: "cell-score" }, [(iter + i) * 13]),
        ],
      ),
    );
  }
  return el("table", { class: "data-table" }, [
    el("thead", {}, [
      el("tr", {}, [
        el("th", {}, ["ID"]),
        el("th", {}, ["Account"]),
        el("th", {}, ["Status"]),
        el("th", {}, ["Score"]),
      ]),
    ]),
    el("tbody", {}, rows),
  ]);
}

function renderForm(iter: number): ElementNode {
  const disabled = (iter & 1) === 1;
  return el("form", { method: "post", action: `/items/${iter}/update` }, [
    el("label", { for: `title-${iter}` }, ["Display name"]),
    el("input", {
      id: `title-${iter}`,
      name: "title",
      type: "text",
      value: `Item "${iter}" <v2>`,
      required: true,
      disabled,
    }, []),
    el("button", { type: "submit", class: "btn-primary", disabled }, ["Save"]),
  ]);
}

function renderDashboardCard(iter: number): ElementNode {
  return el("article", { class: "card", id: `card-${iter}` }, [
    el("header", { class: "card-head" }, [
      el("h2", {}, [`Cluster #${iter} — Status & "Health"`]),
      renderBadge(iter % 2 === 0 ? "live" : "standby", "blue", iter % 4 !== 0),
    ]),
    el("div", { class: "card-body" }, [renderTable(iter), renderForm(iter)]),
    el("footer", { class: "card-foot" }, [
      el("small", {}, [`Rendered batch ${iter}`]),
    ]),
  ]);
}

function fnv1a(text: string, seed: number): number {
  let h = seed >>> 0;
  for (let i = 0; i < text.length; i += 1) {
    h = Math.imul(h ^ text.charCodeAt(i), 16777619) >>> 0;
  }
  return h >>> 0;
}

function runComponentSsr(iters: number): number {
  let hash = 2166136261;
  let totalLen = 0;
  for (let i = 0; i < iters; i += 1) {
    const html = render(renderDashboardCard(i));
    totalLen = (totalLen + html.length) | 0;
    hash = fnv1a(html, hash);
  }
  return (hash ^ (totalLen >>> 0)) >>> 0;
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
  const checksum = runComponentSsr(iters);
  const elapsedMs = performance.now() - t0;
  return { micro: "component_ssr", iters, checksum, elapsedMs };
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
