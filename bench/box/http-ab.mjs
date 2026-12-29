// Run from the unprivileged benchbox home, with a single synced harness.
import assert from 'node:assert/strict';
import { execFile, execFileSync, spawn } from 'node:child_process';
import { createHash } from 'node:crypto';
import { appendFileSync, existsSync, mkdirSync, readdirSync, readFileSync, writeFileSync } from 'node:fs';
import net from 'node:net';
import { cpus, release, totalmem } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { createInterface } from 'node:readline';
import { pathToFileURL } from 'node:url';
import { parseArgs, promisify } from 'node:util';
import { placement, unique } from './http-cpus.mjs';
import { reports, windowStats } from './http-report.mjs';

const workloads = ['hello', 'compute'];
const validName = name => /^[a-zA-Z0-9_-]+$/.test(name);
const sha = bytes => createHash('sha256').update(bytes).digest('hex');
const digest = file => sha(readFileSync(file));
const exec = (cmd, args, opts) => execFileSync(cmd, args, { encoding: 'utf8', ...opts }).trim();
const read = file => readFileSync(file, 'utf8').trim();

function integer(value, max = 1_000_000) {
  assert(/^[1-9]\d*$/.test(value) && Number(value) <= max, `expected 1..${max}, got ${value}`);
  return Number(value);
}

export function options(args, available) {
  const { values } = parseArgs({ args, options: Object.fromEntries(
    ['workloads', 'workers', 'pairs', 'samples', 'duration-ms', 'warmup-ms', 'requests', 'connections']
      .map(key => [key, { type: 'string' }])) });
  const selected = unique(values.workloads?.split(',') ?? workloads);
  for (const w of selected) assert(workloads.includes(w), `unknown workload: ${w}`);
  assert(!('requests' in values && ('duration-ms' in values || 'warmup-ms' in values)),
    'choose timed windows or fixed requests, including warmup');
  const workers = values.workers?.split(',') ?? (available > 1 ? ['1', String(available)] : ['1']);
  return {
    workloads: selected,
    workers: unique(workers.map(w => integer(w, 1024))),
    pairs: integer(values.pairs ?? '6', 100),
    samples: integer(values.samples ?? '5', 100),
    connections: values.connections == null ? null : integer(values.connections, 4096),
    warmupMs: values.requests != null ? null : integer(values['warmup-ms'] ?? '1000', 60000),
    durationMs: values.requests != null ? null : integer(values['duration-ms'] ?? '1000', 60000),
    requests: values.requests != null ? integer(values.requests, 100_000_000) : null,
  };
}

function workloadRoute(id, path, artifact, expect) {
  return { id, path, artifact, expect, memory: '64mb', connections: 32 };
}

function routesForWorkload(name, artifact) {
  if (name === 'hello') {
    return [workloadRoute('hello', '/hello', artifact, text => {
      assert.deepEqual(JSON.parse(text), { ok: true, url: '/hello' });
      return text;
    })];
  }
  if (name === 'compute') {
    return [
      workloadRoute('compute', '/compute', artifact, text => {
        assert.deepEqual(JSON.parse(text), { url: '/compute', sum: 500500, bonus: 1001001 });
        return text;
      }),
      workloadRoute('compute:health', '/health', artifact, text => {
        assert.equal(text, 'ok');
        return text;
      }),
    ];
  }
  throw new Error(`unknown workload: ${name}`);
}

export function pairRouteArtifacts(routesA, routesB, a, b) {
  assert.equal(routesA.length, routesB.length, `route counts must match for ${a} and ${b}`);
  return routesA.map((r, idx) => {
    const rb = routesB[idx];
    assert.equal(rb.id, r.id);
    assert.notEqual(r.artifact, rb.artifact, `${r.id} must compile separate artifacts for ${a} and ${b}`);
    return {
      ...r,
      artifactsByBinary: { [a]: r.artifact, [b]: rb.artifact },
    };
  });
}

export async function prepareWorkloads(selected, binNames, deps = {}) {
  assert.equal(binNames.length, 2, 'expected two distinct builds');
  const [a, b] = binNames;
  assert.notEqual(a, b, 'expected two distinct builds');
  const benchDir = resolve(deps.benchDir ?? 'src/bench');
  const outDir = resolve(deps.outDir ?? join(benchDir, 'results'));
  const compilerFor = deps.compilerFor ?? (binName => resolve('bins', binName));
  const buildSimple = deps.buildSimple ?? ((compiler, entryPath, artifact) => {
    mkdirSync(dirname(artifact), { recursive: true });
    return exec(compiler, ['build', entryPath, '-o', artifact]);
  });

  const routesByBin = { [a]: [], [b]: [] };
  for (const name of selected) {
    assert(workloads.includes(name), `unknown workload: ${name}`);
    const entryPath = join(benchDir, `${name}.ts`);
    for (const binName of [a, b]) {
      const compiler = compilerFor(binName);
      const artifact = join(outDir, `${name}-${binName}-http.jam`);
      buildSimple(compiler, entryPath, artifact);
      routesByBin[binName].push(...routesForWorkload(name, artifact));
    }
  }
  return pairRouteArtifacts(routesByBin[a], routesByBin[b], a, b);
}

export function getEphemeralPort() {
  return new Promise((resolvePort, reject) => {
    const srv = net.createServer();
    srv.unref();
    srv.on('error', reject);
    srv.listen(0, '127.0.0.1', () => {
      const addr = srv.address();
      const port = typeof addr === 'object' && addr ? addr.port : 0;
      srv.close(() => resolvePort(port));
    });
  });
}

const execAsync = promisify(execFile);

async function load(url, connections, options, warmup, signal) {
  const { requests } = options;
  const limit = requests ? ['-n', String(requests)] : ['-w', '-z', (warmup ? options.warmupMs : options.durationMs) + 'ms'];
  const { stdout } = await execAsync('oha', [...limit, '-r', '0', '-c', String(connections), '--no-tui', '--output-format', 'json', url],
    { signal, killSignal: 'SIGKILL', timeout: requests ? 600000 : 90000, maxBuffer: 16 * 1024 * 1024 });
  return windowStats(JSON.parse(stdout), requests);
}

// Spawn Jam on the given command/args and wait for its listening banner on stdout.
export async function withServer(command, args, run) {
  const controller = new AbortController();
  const { signal } = controller;
  const interrupt = () => controller.abort(new Error('benchmark interrupted'));
  const signals = ['SIGINT', 'SIGTERM', 'SIGHUP'];
  const child = spawn(command, args, { stdio: ['ignore', 'pipe', 'pipe'] });
  const closed = new Promise(resolveClose => child.once('close', resolveClose));
  let stderr = '';
  child.stderr.on('data', d => { stderr = (stderr + d).slice(-2000); });
  child.on('error', err => controller.abort(err));
  child.once('exit', (code, sig) => controller.abort(new Error(`Jam exited (${sig ?? code})`)));
  for (const sig of signals) process.on(sig, interrupt);
  const timer = setTimeout(() => controller.abort(new Error('Jam startup timed out')), 30000);
  const lines = createInterface({ input: child.stdout, signal });
  try {
    for await (const line of lines) {
      const address = line.match(/^jam listening on (http:\/\/127\.0\.0\.1:[1-9]\d*)\b/)?.[1];
      if (!address) continue;
      clearTimeout(timer);
      lines.close();
      child.stdout.resume();
      signal.throwIfAborted();
      const result = await run(address, child.pid, signal);
      signal.throwIfAborted();
      return result;
    }
    signal.throwIfAborted();
    throw new Error('Jam closed stdout before reporting its address');
  } catch (cause) {
    throw new Error(`${signal.reason?.message ?? cause.message}: ${stderr}`, { cause });
  } finally {
    clearTimeout(timer);
    lines.close();
    if (child.pid && child.exitCode == null && !child.signalCode) child.kill('SIGKILL');
    await closed;
    for (const sig of signals) process.off(sig, interrupt);
  }
}

// Sum Linux VmRSS across the host server + all live child jailed worker processes via /proc/<pid>/status.
function processTreeRssKb(rootPid) {
  const children = new Map();
  for (const name of readdirSync('/proc')) {
    if (!/^\d+$/.test(name)) continue;
    try {
      const stat = readFileSync(`/proc/${name}/stat`, 'utf8');
      const rparen = stat.lastIndexOf(')');
      if (rparen === -1) continue;
      const ppid = Number(stat.slice(rparen + 2).split(' ')[1]);
      if (!Number.isFinite(ppid)) continue;
      let list = children.get(ppid);
      if (!list) {
        list = [];
        children.set(ppid, list);
      }
      list.push(Number(name));
    } catch {}
  }
  const seen = new Set();
  const stack = [rootPid];
  let totalKb = 0;
  let foundRoot = false;
  while (stack.length > 0) {
    const cur = stack.pop();
    if (seen.has(cur)) continue;
    seen.add(cur);
    try {
      const m = read(`/proc/${cur}/status`).match(/^VmRSS:\s+(\d+) kB/m);
      if (m) {
        if (cur === rootPid) foundRoot = true;
        totalKb += Number(m[1]);
      }
    } catch {}
    const kids = children.get(cur);
    if (kids) stack.push(...kids);
  }
  return foundRoot ? totalKb : 0;
}

async function measure(binary, route, workers, meta) {
  const { options, server } = meta;
  const mask = server.join(',');
  const connections = options.connections ?? route.connections;
  const port = await getEphemeralPort();
  const start = performance.now();
  const artifact = route.artifactsByBinary?.[binary.name] ?? route.artifact;
  const args = ['-c', mask, 'bins/' + binary.name, 'serve', artifact,
    '--host', '127.0.0.1', '--port', String(port),
    '--max-workers', String(workers), '--max-memory', route.memory, '--max-cpu', '1s'];
  return withServer('taskset', args, async (address, pid, signal) => {
    const url = address + route.path;
    const response = await fetch(url, {
      signal: AbortSignal.any([signal, AbortSignal.timeout(5000)]), redirect: 'error',
    });
    assert.equal(response.status, 200);
    const body = await response.text();
    const coldMs = performance.now() - start;
    const responseHash = sha(route.expect(body));
    const warmup = await load(url, connections, options, true, signal);
    const windows = [];
    for (let i = 0; i < options.samples; i++) {
      windows.push(await load(url, connections, options, false, signal));
    }
    const totalRssKb = processTreeRssKb(pid);
    assert(totalRssKb > 0, 'server exited or RSS unavailable');
    return {
      name: binary.name, route: route.id, workers, connections, mask, address, coldMs, responseHash,
      rssMiB: totalRssKb / 1024, warmup, windows,
    };
  });
}

async function main([name, a, b, ...args]) {
  assert([name, a, b].every(n => n && validName(n)) && a !== b, 'expected a result and two distinct builds');
  const topology = exec('lscpu', ['-p=CPU,CORE,SOCKET']);
  const { server, client } = placement(topology, process.env.JAM_SERVER_CPUS, process.env.JAM_CLIENT_CPUS);
  const opts = options(args, server.length);
  const binaries = [a, b].map(binName => ({
    name: binName,
    revision: read(`bins/${binName}.rev`),
    sha256: digest('bins/' + binName),
    toolchain: existsSync(`bins/${binName}.toolchain`) ? read(`bins/${binName}.toolchain`) : null,
  }));
  const out = join('results', name);
  mkdirSync(out, { recursive: true });
  const write = (file, data) => writeFileSync(join(out, file), data, { flag: 'wx' });
  const artifactOut = join('results', `${name}-artifacts`);
  mkdirSync(artifactOut, { recursive: true });
  const routes = await prepareWorkloads(opts.workloads, [a, b], { outDir: artifactOut });
  const meta = {
    schema: 2, name, binaries, harness: read('revision'), options: opts, server, client, topology,
    started: new Date().toISOString(), cpu: cpus()[0].model, totalMemory: totalmem(), kernel: release(),
    build: 'blood build --release --lto thin --opt 3 jam.main',
    loaderSha256: digest(exec('which', ['oha'])),
    node: process.version, oha: exec('oha', ['--version']),
    routes: routes.map(r => ({
      id: r.id, path: r.path, memory: r.memory, connections: opts.connections ?? r.connections,
      artifacts: {
        [a]: { path: r.artifactsByBinary[a].slice(process.cwd().length + 1), sha256: digest(r.artifactsByBinary[a]) },
        [b]: { path: r.artifactsByBinary[b].slice(process.cwd().length + 1), sha256: digest(r.artifactsByBinary[b]) },
      },
    })),
    cpuLimit: '1s', command: ['bench/box/benchbox', 'http-ab', a, b, ...args],
  };
  write('metadata.json', JSON.stringify(meta, null, 2) + '\n');
  // The server gets its own mask. The Node client and all oha children inherit this one.
  exec('taskset', ['-apc', client.join(','), String(process.pid)]);
  // Initialize Node's lazy fetch implementation outside the first cold-start measurement.
  await (await fetch('data:,ready')).text();
  const rows = [];
  const hashes = new Map();
  for (let block = 0; block < opts.pairs; block++) {
    for (const route of routes) for (const count of opts.workers) {
      const order = block % 2 ? [binaries[1], binaries[0]] : binaries;
      console.error(`Pair ${block + 1}/${opts.pairs} · ${route.id} · ${count}w`);
      for (const binary of order) {
        const result = await measure(binary, route, count, meta).catch(cause => {
          throw new Error(`${binary.name} ${route.id} ${count}w failed`, { cause });
        });
        const row = { block, ...result };
        if (!hashes.has(route.id)) hashes.set(route.id, row.responseHash);
        assert.equal(row.responseHash, hashes.get(route.id), `${route.id} response mismatch`);
        appendFileSync(join(out, 'raw.jsonl'), JSON.stringify(row) + '\n');
        rows.push(row);
      }
    }
  }
  const { csv, md } = reports(meta, rows);
  write('summary.csv', csv);
  write('report.md', md);
  write('README.md', `# Reproduce ${name}\n\nBuild ${a} and ${b} at their metadata.json revisions with benchbox build, then sync harness ${meta.harness}.\n\n    JAM_SERVER_CPUS=${server} JAM_CLIENT_CPUS=${client} ${meta.command.join(' ')}\n\nCheck topology first. Verify files with shasum -a 256 -c checksums.txt and recompute the report with node bench/box/http-report.mjs <result-directory> from the harness checkout. Keep raw.jsonl with the report.\n`);
  write('checksums.txt', exec('sha256sum', ['README.md', 'metadata.json', 'raw.jsonl', 'summary.csv', 'report.md'], { cwd: out }) + '\n');
  console.log(md);
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  main(process.argv.slice(2)).catch(e => { console.error(e); process.exitCode = 1; });
}
