// Pure aggregation shared by the live runner and offline result verification.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { pathToFileURL } from 'node:url';
import { placement, unique } from './http-cpus.mjs';

export function median(values) {
  assert(values.length && values.every(Number.isFinite), 'missing or invalid samples');
  const sorted = values.toSorted((a, b) => a - b);
  const i = Math.floor(sorted.length / 2);
  return sorted.length % 2 ? sorted[i] : (sorted[i - 1] + sorted[i]) / 2;
}

function validateWindow(w, requests, requireCounts) {
  assert(w && Number.isSafeInteger(w.requests) && w.requests > 0, 'missing or empty window');
  if (requests) assert.equal(w.requests, requests, 'incomplete fixed request window');
  if (requireCounts) {
    assert.deepEqual(w.status, { 200: w.requests }, 'expected only HTTP 200 responses');
    assert.deepEqual(w.errors, {}, 'oha reported request errors');
  }
  assert(Number.isFinite(w.rps) && w.rps > 0 && Number.isFinite(w.p50Ms) && w.p50Ms > 0 &&
    Number.isFinite(w.p99Ms) && w.p99Ms >= w.p50Ms, 'invalid oha metrics');
  return w;
}

export function windowStats(data, requests) {
  const { statusCodeDistribution: status, errorDistribution: errors, summary, latencyPercentiles } = data;
  return validateWindow({
    requests: status[200], status, errors: errors ?? {}, rps: summary.requestsPerSec,
    p50Ms: latencyPercentiles.p50 * 1000, p99Ms: latencyPercentiles.p99 * 1000,
  }, requests, true);
}

const metrics = ['rps', 'p50Ms', 'p99Ms', 'coldMs', 'rssMiB'];
function arm(row, options) {
  assert.equal(row.windows.length, options.samples);
  assert(row.rssMiB > 0 && row.coldMs > 0, 'missing RSS or startup time');
  const result = { rssMiB: row.rssMiB, coldMs: row.coldMs };
  for (const key of metrics.slice(0, 3)) result[key] = median(row.windows.map(w => w[key]));
  return result;
}

export function summarize({ options, binaries, routes, server, client, topology, schema }, rows) {
  assert(schema === undefined || schema === 2, 'unknown HTTP study format');
  placement(topology, server.join(','), client.join(','));
  assert.equal(binaries.length, 2);
  unique(binaries.map(b => b.name));
  unique(routes.map(route => route.id));
  unique(options.workers);
  const hashes = new Map();
  const { pairs, workers, samples } = options;
  assert.equal(rows.length, pairs * 2 * workers.length * routes.length, 'incomplete study');
  const summary = [];
  const expectedMask = server.join(',');
  for (const { id, connections } of routes) for (const count of workers) {
    const group = rows.filter(row => row.route === id && row.workers === count);
    assert.equal(group.length, 2 * pairs, 'missing route or worker count');
    const variants = [[], []];
    let requests = 0;
    for (const [i, row] of group.entries()) {
      const block = Math.floor(i / 2);
      const index = (i % 2) ^ (block % 2);
      assert.equal(row.block, block);
      assert.equal(row.name, binaries[index].name, 'unexpected arm order');
      assert.equal(row.mask, expectedMask, 'unexpected server CPU mask');
      assert.equal(row.connections, connections, 'unexpected connection count');
      if (!hashes.has(id)) hashes.set(id, row.responseHash);
      assert(row.responseHash && row.responseHash === hashes.get(id), 'response mismatch');
      validateWindow(row.warmup, options.requests, schema === 2);
      for (const w of row.windows) requests += validateWindow(w, options.requests, schema === 2).requests;
      variants[index].push(arm(row, options));
    }
    const [a, b] = variants;
    const out = { route: id, workers: count, pairs, samples, requests };
    for (const key of metrics) {
      const delta = a.map((v, i) => (b[i][key] / v[key] - 1) * 100);
      out[key + 'Base'] = median(a.map(v => v[key]));
      out[key + 'Candidate'] = median(b.map(v => v[key]));
      out[key + 'Pct'] = median(delta);
      if (key === 'rps') {
        out.wins = delta.filter(d => d > 0).length;
        out.lowPct = Math.min(...delta);
        out.highPct = Math.max(...delta);
        out.baseFirstPct = median(delta.filter((_, i) => i % 2 === 0));
        out.candidateFirstPct = pairs > 1 ? median(delta.filter((_, i) => i % 2 === 1)) : null;
      }
    }
    summary.push(out);
  }
  return summary;
}

export function reports(meta, rows) {
  const summary = summarize(meta, rows);
  const columns = Object.keys(summary[0]);
  const csv = [columns.join(','), ...summary.map(r => columns.map(k => r[k]).join(','))].join('\n') + '\n';
  const pct = n => n == null ? '—' : (n > 0 ? '+' : '') + n.toFixed(1) + '%';
  const cell = (r, k, places = 2) =>
    r[k + 'Base'].toFixed(places) + ' → ' + r[k + 'Candidate'].toFixed(places) + ' (' + pct(r[k + 'Pct']) + ')';
  const { pairs, samples } = meta.options;
  const md = [
    '# Jam HTTP comparison', '',
    meta.binaries.map(b => b.name + ' (' + b.revision.slice(0, 12) + ')').join(' → '), '',
    meta.cpu + ' · server CPUs ' + meta.server + ' · client CPUs ' + meta.client, '',
    ...(pairs < 6 || samples < 5 ? ['**Exploratory run.** Repeat with six pairs and five windows before drawing conclusions.', ''] : []),
    pairs + ' independent pairs per case, ' + samples + ' windows per process. Changes are medians of within-pair percentages. ' +
      'p50 and p99 are medians of window percentiles. Startup includes process launch and ' +
      (meta.schema === 2 ? 'the first response.' : 'readiness polling.') + ' RSS is measured after load.', '',
    '| Route | Workers | req/s | Wins | Range | Base first / candidate first | p50 ms | p99 ms | First response ms | End RSS MiB |',
    '|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|',
    ...summary.map(r => '| ' + [r.route, r.workers, cell(r, 'rps', 0), r.wins + '/' + pairs,
      pct(r.lowPct) + ' to ' + pct(r.highPct), pct(r.baseFirstPct) + ' / ' + pct(r.candidateFirstPct),
      cell(r, 'p50Ms'), cell(r, 'p99Ms'), cell(r, 'coldMs'), cell(r, 'rssMiB')].join(' | ') + ' |'),
    '', 'Measured HTTP 200 responses across both builds totaled ' + summary.reduce((n, r) => n + r.requests, 0) + '.',
    'The runner checks representative content at startup and status under load. Review both orderings and adverse deltas. This comparison does not set regression budgets.',
    ...(rows.some(r => r.windows.some(w => w.requests < 100)) ?
      ['Some windows have fewer than 100 requests. Use longer windows to assess p99.'] : []), '',
  ].join('\n');
  return { csv, md };
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  const read = file => readFileSync(join(process.argv[2], file), 'utf8');
  const rows = read('raw.jsonl').trim().split('\n').map(line => JSON.parse(line));
  const result = reports(JSON.parse(read('metadata.json')), rows);
  assert.equal(result.csv, read('summary.csv'));
  assert.equal(result.md, read('report.md'));
  console.log(result.md);
}
