import assert from 'node:assert/strict';
import test from 'node:test';
import { once } from 'node:events';
import { chmodSync, mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { isAbsolute, join, relative } from 'node:path';
import { placement } from './http-cpus.mjs';
import { getEphemeralPort, options, pairRouteArtifacts, prepareWorkloads, withServer } from './http-ab.mjs';
import { median, reports, summarize, windowStats } from './http-report.mjs';

const topology = '# CPU,Core,Socket\n0,0,0\n2,0,0\n1,1,0\n3,1,0';

test('defaults reserve a physical core and reject overlapping sibling threads', () => {
  assert.deepEqual(placement(topology), { client: [1, 3], server: [0, 2] });
  assert.deepEqual(placement(topology, '1,3', '0'), { server: [1, 3], client: [0] });
  assert.throws(() => placement(topology, '0', '2'), /share a physical core/);
  assert.throws(() => placement(topology, '0-1', '3'));
  assert.throws(() => placement(topology, '4', '0'));
  assert.throws(() => placement(topology, '0'));
  assert.throws(() => placement('0,0,0\n1,0,0'));
});

test('defaults, fixed work and validation', () => {
  assert.deepEqual(options([], 6).workers, [1, 6]);
  assert.deepEqual(options([], 6).workloads, ['hello', 'compute']);
  assert.deepEqual(options(['--workers', '1,3'], 6).workers, [1, 3]);
  assert.equal(options(['--requests', '700'], 6).durationMs, null);
  for (const args of [
    ['--workers', '0'], ['--workers', '1025'], ['--pairs', '0'], ['--samples', '2.4'],
    ['--workloads', 'foo'], ['--workloads', 'hello,hello'],
    ['--requests', '500', '--duration-ms', '1000'], ['--requests', '500', '--warmup-ms', '500'],
  ]) assert.throws(() => options(args, 6));
});

const response = {
  summary: { requestsPerSec: 1234 }, latencyPercentiles: { p50: 0.001, p99: 0.01 },
  statusCodeDistribution: { 200: 40 }, errorDistribution: {},
};

test('validate every warmup and load window, including transport errors and short runs', () => {
  assert.deepEqual(windowStats(response, 40), { requests: 40, status: { 200: 40 }, errors: {}, rps: 1234, p50Ms: 1, p99Ms: 10 });
  for (const statusCodeDistribution of [{}, { 200: 0 }, { 200: 40, 500: 1 }]) {
    assert.throws(() => windowStats({ ...response, statusCodeDistribution }));
  }
  assert.throws(() => windowStats({ ...response, errorDistribution: { timeout: 1 } }));
  assert.throws(() => windowStats({ ...response, latencyPercentiles: {} }));
  assert.throws(() => windowStats(response, 41));
});

const meta = {
  schema: 2, server: [0, 2], client: [1, 3], topology,
  options: { pairs: 2, samples: 3, workers: [1] }, binaries: [{ name: 'a', revision: 'abc' }, { name: 'b', revision: 'def' }],
  routes: [{ id: 'hello', connections: 32 }],
};

function trial(block, name, rps) {
  return {
    block, name, workers: 1, mask: '0,2', warmup: windowStats(response), connections: 32, route: 'hello', coldMs: 12, rssMiB: 18, responseHash: 'body',
    windows: [1, rps, 9999].map(rate => ({ ...windowStats(response), rps: rate })),
  };
}

const rows = [trial(0, 'a', 100), trial(0, 'b', 200), trial(1, 'b', 450), trial(1, 'a', 300)];

test('use per-process medians then within-pair ratios, retaining both orderings', () => {
  const [r] = summarize(meta, rows);
  assert.equal(median([1, 900, 50, 20]), 35);
  assert.equal(r.rpsBase, 200);
  assert.equal(r.rpsCandidate, 325);
  assert.equal(r.rpsPct, 75);
  assert.equal(r.baseFirstPct, 100);
  assert.equal(r.candidateFirstPct, 50);
  assert.equal(r.requests, 480);
  const { md, csv } = reports(meta, rows);
  assert.match(md, /\| Route \| Workers \|/);
  assert.match(md, /75\.0%/);
  assert.match(csv, /hello,1,2,3,480,200,325,75/);
});

test('refuse incomplete, mismatched or incorrectly ordered studies', () => {
  assert.throws(() => summarize(meta, rows.slice(1)));
  assert.throws(() => summarize(meta, rows.with(1, { ...rows[1], windows: [] })));
  assert.throws(() => summarize(meta, rows.with(3, { ...rows[3], responseHash: 'wrong' })));
  assert.throws(() => summarize(meta, rows.with(2, rows[3])));
});

test('fixed work includes the warmup and identical client settings', () => {
  const fixed = { ...meta, options: { ...meta.options, requests: 40 } };
  assert.equal(summarize(fixed, rows)[0].requests, 480);
  assert.throws(() => summarize(fixed, rows.with(2, { ...rows[2], warmup: { requests: 41 } })));
  assert.throws(() => summarize(fixed, rows.with(0, { ...rows[0], connections: 1 })));
});

test('recheck masks, contents and raw window invariants across worker counts', () => {
  const both = { ...meta, options: { ...meta.options, workers: [1, 2] } };
  const multi = rows.map(r => ({ ...r, workers: 2, mask: '0,2' }));
  assert.equal(summarize(both, [...rows, ...multi]).length, 2);
  assert.throws(() => summarize(both, [...rows, ...multi.map(r => ({ ...r, responseHash: 'other' }))]), /response mismatch/);
  assert.throws(() => summarize({ ...meta, client: [2] }, rows), /physical core/);
  for (const change of [{ mask: '1,3' }, { warmup: undefined }, { warmup: { ...rows[0].warmup, requests: 0 } }]) {
    assert.throws(() => summarize(meta, rows.with(0, { ...rows[0], ...change })));
  }
  for (const patch of [{ p50Ms: 99 }, { rps: -1 }, { errors: { timeout: 1 } }, { status: { 200: 39, 503: 1 } }]) {
    const windows = rows[0].windows.with(0, { ...rows[0].windows[0], ...patch });
    assert.throws(() => summarize(meta, rows.with(0, { ...rows[0], windows })));
  }
});

// Exercise the actual subprocess lifetime, including cancellation and a pipe
// larger than the OS buffer. No live benchbox or Jam build is needed.
const fixture = `
  const http = require('node:http');
  const port = Number(process.argv[1]);
  const server = http.createServer((req, res) => {
    process.stderr.write('x'.repeat(1024 * 1024), () => res.end(String(process.pid)));
  });
  server.listen(port, '127.0.0.1', () => {
    console.log('unrelated admin=http://127.0.0.1:1');
    console.log('jam listening on http://127.0.0.1:' + server.address().port + ' (workers=1 max_workers=1 max_cpu=1000ms)');
  });
`;
const serve = async fn => {
  const port = await getEphemeralPort();
  return withServer(process.execPath, ['-e', fixture, String(port)], fn);
};

test('two live arms use their own listener and drain large stderr writes', async () => {
  const check = async (address, pid) => {
    const response = await fetch(address, { signal: AbortSignal.timeout(5000) });
    assert.equal(await response.text(), String(pid));
  };
  await serve(async (a, pid) => {
    await serve(async (b, other) => {
      assert.notEqual(a, b);
      await check(b, other);
      await check(a, pid);
    });
  });
});

test('a startup failure rejects without running a measurement', async () => {
  await assert.rejects(withServer(process.execPath, ['-e', 'process.exit(1)'], assert.fail), /Jam (exited|closed)/);
  await assert.rejects(withServer('/nonexistent-jam-runner', [], assert.fail), /ENOENT/);
});

test('interruption aborts the active operation and reaps its server', async () => {
  let pid;
  await assert.rejects(serve(async (_, childPid, signal) => {
    pid = childPid;
    const aborted = once(signal, 'abort');
    process.emit('SIGTERM');
    await aborted;
  }), /interrupted/);
  assert.throws(() => process.kill(pid, 0), { code: 'ESRCH' });
});

test('pairRouteArtifacts enforces distinct per-binary artifact paths', () => {
  const paired = pairRouteArtifacts(
    [{ id: 'hello', artifact: 'results/hello-a.jam' }],
    [{ id: 'hello', artifact: 'results/hello-b.jam' }],
    'a',
    'b',
  );
  assert.deepEqual(paired[0].artifactsByBinary, {
    a: 'results/hello-a.jam',
    b: 'results/hello-b.jam',
  });
  assert.throws(() =>
    pairRouteArtifacts(
      [{ id: 'hello', artifact: 'results/hello.jam' }],
      [{ id: 'hello', artifact: 'results/hello.jam' }],
      'a',
      'b',
    ),
  );
  assert.throws(() =>
    pairRouteArtifacts(
      [{ id: 'hello', artifact: 'results/hello-a.jam' }],
      [
        { id: 'hello', artifact: 'results/hello-b.jam' },
        { id: 'compute', artifact: 'results/compute-b.jam' },
      ],
      'a',
      'b',
    ),
  );
});

test('prepareWorkloads compiles separate artifacts per binary and validates responses', async () => {
  const root = mkdtempSync(join(tmpdir(), 'jam-bench-workloads-'));
  try {
    const benchDir = join(root, 'bench');
    const outDir = join(root, 'out');
    mkdirSync(benchDir, { recursive: true });
    writeFileSync(join(benchDir, 'hello.ts'), 'export default {};');
    writeFileSync(join(benchDir, 'compute.ts'), 'export default {};');
    const stubBin = join(root, 'stub-jam');
    writeFileSync(
      stubBin,
      `#!${process.execPath}\nconst fs = require('node:fs');\nconst args = process.argv.slice(2);\nconst out = args[args.indexOf('-o') + 1];\nfs.writeFileSync(out, args.join(' '));\n`,
    );
    chmodSync(stubBin, 0o755);

    const routes = await prepareWorkloads(['hello', 'compute'], ['base', 'cand'], {
      benchDir: relative(process.cwd(), benchDir),
      outDir: relative(process.cwd(), outDir),
      compilerFor: () => stubBin,
    });
    assert.deepEqual(routes.map(r => r.id), ['hello', 'compute', 'compute:health']);
    for (const r of routes) {
      assert.equal(isAbsolute(r.artifactsByBinary.base), true);
      assert.equal(isAbsolute(r.artifactsByBinary.cand), true);
      assert.notEqual(r.artifactsByBinary.base, r.artifactsByBinary.cand);
    }
    assert.match(readFileSync(routes[0].artifactsByBinary.base, 'utf8'), /^build .*hello\.ts -o .*hello-base-http\.jam$/);
    assert.match(readFileSync(routes[1].artifactsByBinary.cand, 'utf8'), /^build .*compute\.ts -o .*compute-cand-http\.jam$/);
    assert.equal(routes[0].expect('{"ok":true,"url":"/hello"}'), '{"ok":true,"url":"/hello"}');
    assert.equal(routes[1].expect('{"url":"/compute","sum":500500,"bonus":1001001}'), '{"url":"/compute","sum":500500,"bonus":1001001}');
    assert.equal(routes[2].expect('ok'), 'ok');
    assert.throws(() => routes[0].expect('{"ok":false,"url":"/hello"}'));
  } finally {
    rmSync(root, { recursive: true, force: true });
  }
});
