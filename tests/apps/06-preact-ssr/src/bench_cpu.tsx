/** @jsxRuntime classic */
/** @jsx h */
/** @jsxFrag Fragment */
import { h, Fragment } from "preact";
import render from "preact-render-to-string";

export interface MicroResult {
  micro: string;
  iters: number;
  checksum: number;
  elapsedMs: number;
}

const DEFAULT_ITERS = 30;

interface MetricItem {
  label: string;
  value: string;
  delta: string;
  positive: boolean;
}

interface DeploymentRow {
  id: string;
  service: string;
  region: string;
  rps: number;
  p99Ms: number;
  healthy: boolean;
}

function StatusBadge({ healthy, label }: { healthy: boolean; label: string }) {
  return (
    <span
      class={healthy ? "badge badge-ok" : "badge badge-warn"}
      data-healthy={healthy ? "true" : "false"}
    >
      {label}
    </span>
  );
}

function MetricCard({ item }: { item: MetricItem }) {
  return (
    <article class="metric-card">
      <h3 class="metric-label">{item.label}</h3>
      <p class="metric-value">{item.value}</p>
      <small class={item.positive ? "delta up" : "delta down"}>{item.delta}</small>
    </article>
  );
}

function DeploymentTable({ rows }: { rows: DeploymentRow[] }) {
  return (
    <table class="deploy-table">
      <thead>
        <tr>
          <th>ID</th>
          <th>Service</th>
          <th>Region</th>
          <th>Req/s</th>
          <th>p99</th>
          <th>Status</th>
        </tr>
      </thead>
      <tbody>
        {rows.map((row, idx) => (
          <tr key={row.id} class={idx % 2 === 0 ? "row even" : "row odd"}>
            <td>{row.id}</td>
            <td>{row.service}</td>
            <td>{row.region}</td>
            <td>{row.rps}</td>
            <td>{`${row.p99Ms}ms`}</td>
            <td>
              <StatusBadge
                healthy={row.healthy}
                label={row.healthy ? "healthy" : "degraded"}
              />
            </td>
          </tr>
        ))}
      </tbody>
    </table>
  );
}

function DashboardPage({ seed }: { seed: number }) {
  const regions = ["us-east", "eu-west", "ap-south"];
  const metrics: MetricItem[] = [
    { label: "Throughput", value: `${12400 + seed * 17}/s`, delta: "+4.2%", positive: true },
    { label: "Cold Start", value: `${0.6 + (seed % 5) * 0.1}ms`, delta: "-12.0%", positive: true },
    { label: "Error Rate", value: `${(seed % 3) * 0.01}%`, delta: seed % 2 === 0 ? "-0.1%" : "+0.1%", positive: seed % 2 === 0 },
    { label: "Active Workers", value: `${64 + (seed % 32)}`, delta: "+8", positive: true },
  ];

  const rows: DeploymentRow[] = [];
  for (let i = 0; i < 8; i += 1) {
    rows.push({
      id: `dep-${seed * 10 + i}`,
      service: `edge-svc-${i} <v${(seed + i) % 5 + 1}> & api`,
      region: regions[(seed + i) % 3],
      rps: 1500 + ((seed * 37 + i * 113) % 4000),
      p99Ms: 1 + ((seed + i * 3) % 12),
      healthy: (seed + i) % 4 !== 0,
    });
  }

  return (
    <main class="dashboard" id={`dash-${seed}`}>
      <header class="dash-header">
        <h1>{`Cluster Overview #${seed}`}</h1>
        <>
          <StatusBadge healthy={seed % 3 !== 0} label={seed % 3 !== 0 ? "nominal" : "alert"} />
        </>
      </header>
      <section class="metrics-grid">
        {metrics.map((item) => (
          <MetricCard key={item.label} item={item} />
        ))}
      </section>
      <section class="deployments">
        <h2>Deployments</h2>
        <DeploymentTable rows={rows} />
      </section>
      <footer class="dash-footer">
        <span>{`Rendered revision ${seed}`}</span>
      </footer>
    </main>
  );
}

function fnv1a(text: string, seed: number): number {
  let hVal = seed >>> 0;
  for (let i = 0; i < text.length; i += 1) {
    hVal = Math.imul(hVal ^ text.charCodeAt(i), 16777619) >>> 0;
  }
  return hVal >>> 0;
}

function runPreactBench(iters: number): number {
  let checksum = 2166136261;
  let totalLen = 0;
  for (let i = 0; i < iters; i += 1) {
    const html = render(<DashboardPage seed={i} />);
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
  const checksum = runPreactBench(iters);
  const elapsedMs = performance.now() - t0;
  return { micro: "rw_preact", iters, checksum, elapsedMs };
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
