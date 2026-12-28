// Differential single-file ESNext & JSX transpile verification against pinned
// TypeScript 7.1.2 (tsgo), plus Node runtime execution parity.
import assert from 'node:assert/strict'
import { execFileSync, spawn } from 'node:child_process'
import { createHash } from 'node:crypto'
import { existsSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, realpathSync, rmSync, statSync, writeFileSync } from 'node:fs'
import { availableParallelism, tmpdir } from 'node:os'
import { dirname, join, relative, resolve } from 'node:path'
import { bounds, buildDriver, sources } from './driver.mjs'
import { buildReference, git, revision, buildTsc } from './upstream.mjs'

const tsgoBin = process.env.TSGO_BIN ? resolve(process.env.TSGO_BIN) : buildTsc()
const cacheRoot = resolve('.cache/ts-transpile-' + revision)
mkdirSync(cacheRoot, { recursive: true })
const details = process.argv.includes('--details')

const root = 'tsc/testdata/tests/cases/'
function listDir(sub, limit) {
  const out = git('ls-tree', '-rz', revision, root + sub)
  const items = out ? out.split('\0').filter(l => /\.tsx?$/.test(l)).map(line => {
    const [meta, file] = line.split('\t')
    return { id: meta.split(' ')[2], path: file.slice(root.length) }
  }) : []
  if (!limit || items.length <= limit) return items
  const picked = []
  for (let i = 0; i < limit; i++) picked.push(items[Math.floor((i * items.length) / limit)])
  return picked
}

const allCases = [
  ...listDir('transpile'),
  ...listDir('conformance/emitter'),
  ...listDir('conformance/jsx'),
  ...listDir('conformance/enums'),
  ...listDir('conformance/constEnums'),
  ...listDir('conformance/internalModules'),
  ...listDir('conformance/es2017'),
  ...listDir('conformance/es2018'),
  ...listDir('conformance/es2019'),
  ...listDir('conformance/es2020'),
  ...listDir('conformance/es2021'),
  ...listDir('conformance/es2022'),
  ...listDir('conformance/es2023'),
  ...listDir('conformance/es2024'),
  ...listDir('conformance/externalModules/typeOnly'),
  ...listDir('conformance/classes', 120),
]

const relevantOptions = [
  'target', 'module', 'jsx', 'jsxFactory', 'jsxFragmentFactory', 'jsxImportSource',
  'useDefineForClassFields', 'experimentalDecorators', 'preserveConstEnums',
  'verbatimModuleSyntax', 'removeComments', 'strict', 'alwaysStrict', 'allowJs',
  'isolatedModules', 'importHelpers', 'esModuleInterop',
]

function parseOptions(settings) {
  const raw = {}
  for (const [k, text] of Object.entries(settings ?? {}).sort()) {
    const name = relevantOptions.find(n => n.toLowerCase() === k.toLowerCase())
    if (!name) continue
    const vals = text.split(',').map(t => t.trim().replace(/;+$/, '')).filter(t => t && !t.startsWith('-') && !t.startsWith('!'))
    if (!vals.length) continue
    raw[name] = vals.at(-1)
  }
  return raw
}

// Select single-file modern ESNext / JSX fixtures inside jam_ts's transpiler scope
// (no downlevel targets, no CommonJS/AMD/UMD/System, no legacy decorators, no `using`,
// no `export =`/`import = require`, no `jsx: preserve`).
function selectUnit(fixture) {
  if (fixture.error || fixture.symlinks) return null
  const emitFiles = (fixture.files ?? []).filter(f => !f.excluded && /\.[cm]?tsx?$/.test(f.name) && !f.name.endsWith('.d.ts'))
  if (emitFiles.length !== 1 || (fixture.files ?? []).length !== 1) return null
  const file = emitFiles[0]
  const name = file.name.replace(/^\//, '')
  if (!name || name.startsWith('/') || name.includes('..') || /\.[cm]ts$/.test(name)) return null
  const src = file.source
  // Skip fixtures requiring multi-file/checker/legacy-module/downlevel transforms.
  if (/\bexport\s*=|\bimport\s+\w+\s*=\s*require\s*\(|^\s*(?:await\s+)?using\s+[\w{[]/m.test(src)) return null
  if (/^\s*@\w+/m.test(src) || /\bimport\s*\.\s*meta\b/.test(src)) return null
  // Skip namespace `export import X = Y` aliases whose elision depends on semantic symbol resolution.
  if (/\bexport\s+import\s+\w+\s*=/.test(src)) return null

  const opts = parseOptions(fixture.options)
  if (opts.module && !/^(esnext|es2022|es2020|es2015|es6|preserve)$/i.test(opts.module)) return null
  if (opts.experimentalDecorators === 'true') return null
  if (opts.useDefineForClassFields === 'false') return null
  if (opts.verbatimModuleSyntax === 'true') return null
  if (opts.preserveConstEnums === 'false') return null

  const isJsx = name.endsWith('.tsx')
  let jsx = (opts.jsx ?? '').toLowerCase()
  if (jsx === 'preserve' || jsx === 'react-native') return null
  if (isJsx && !jsx) jsx = 'react'
  if (jsx && !['react', 'react-jsx', 'react-jsxdev'].includes(jsx)) return null

  // TS 7 (tsgo) always treats scripts as strict (alwaysStrict is always on).
  const strict = true
  const removeComments = opts.removeComments === 'true'
  const tsgoOptions = {
    target: 'esnext',
    module: 'esnext',
    isolatedModules: true,
    preserveConstEnums: true,
    useDefineForClassFields: true,
    skipLibCheck: true,
    strict,
    removeComments,
    ...(jsx ? { jsx } : {}),
    ...(opts.jsxFactory ? { jsxFactory: opts.jsxFactory } : {}),
    ...(opts.jsxFragmentFactory ? { jsxFragmentFactory: opts.jsxFragmentFactory } : {}),
    ...(opts.jsxImportSource ? { jsxImportSource: opts.jsxImportSource } : {}),
  }
  return {
    id: fixture.path,
    name,
    source: src,
    tsgoOptions,
    driverUnit: {
      path: name,
      source: src,
      jsx,
      jsxFactory: opts.jsxFactory ?? '',
      jsxFragmentFactory: opts.jsxFragmentFactory ?? '',
      jsxImportSource: opts.jsxImportSource ?? '',
      removeComments,
      strict,
      preserveConstEnums: true,
      javascript: false,
    },
  }
}

function normalizeTempDir(text, tempDir) {
  let out = text
  if (tempDir) {
    const dirs = new Set([tempDir])
    try { dirs.add(realpathSync(tempDir)) } catch {}
    for (const d of [...dirs].sort((a, b) => b.length - a.length)) {
      out = out.replaceAll(d, '<TEMP>')
    }
  }
  return out
    .replace(/__filename\s*=\s*"[^"]*"/g, '__filename = "<FILE>"')
    .replace(/_jsxFileName\s*=\s*"[^"]*"/g, '_jsxFileName = "<FILE>"')
    .replace(/fileName:\s*"[^"]*"/g, 'fileName: "<FILE>"')
}

function stripComments(text) {
  let out = ''
  let i = 0
  while (i < text.length) {
    const ch = text[i]
    if (ch === '"' || ch === "'" || ch === '`') {
      const q = ch
      out += ch
      i++
      while (i < text.length) {
        const c = text[i]
        out += c
        i++
        if (c === '\\' && i < text.length) { out += text[i++]; continue }
        if (c === q) break
      }
      continue
    }
    if (ch === '/' && text[i + 1] === '/') {
      while (i < text.length && text[i] !== '\n') i++
      continue
    }
    if (ch === '/' && text[i + 1] === '*') {
      i += 2
      while (i + 1 < text.length && !(text[i] === '*' && text[i + 1] === '/')) i++
      i += 2
      out += ' '
      continue
    }
    out += ch
    i++
  }
  return out
}

function normalizeJs(text) {
  return stripComments(text.replaceAll('\r\n', '\n'))
    .replace(/\s+/g, ' ')
    .replace(/\s*([{}();,:=])\s*/g, '$1')
    .replace(/;+}/g, '}')
    .replace(/;+/g, ';')
    .trim()
}

function firstDiff(want, got) {
  let i = 0
  const len = Math.min(want.length, got.length)
  while (i < len && want[i] === got[i]) i++
  const start = Math.max(0, i - 30)
  return {
    at: i,
    want: want.slice(start, i + 120),
    got: got.slice(start, i + 120),
  }
}

function collectJsOutputs(dir, base = dir) {
  const out = {}
  if (!existsSync(dir)) return out
  for (const name of readdirSync(dir).sort()) {
    const full = join(dir, name)
    if (statSync(full).isDirectory()) Object.assign(out, collectJsOutputs(full, base))
    else if (/\.[cm]?jsx?$/.test(name)) out[relative(base, full).replaceAll('\\', '/')] = readFileSync(full, 'utf8')
  }
  return out
}

function runTsgo(cwd) {
  return new Promise(resolvePromise => {
    const child = spawn(tsgoBin, ['-p', 'tsconfig.json', '--pretty', 'false'], { cwd, stdio: ['ignore', 'pipe', 'pipe'] })
    const out = []
    const err = []
    const timer = setTimeout(() => child.kill('SIGKILL'), 20000)
    child.stdout.on('data', d => out.push(d))
    child.stderr.on('data', d => err.push(d))
    child.on('close', (code, signal) => {
      clearTimeout(timer)
      resolvePromise({ code, signal, stdout: Buffer.concat(out).toString('utf8'), stderr: Buffer.concat(err).toString('utf8') })
    })
  })
}

async function runOracleUnit(unit, workRoot) {
  const key = createHash('sha256').update(JSON.stringify({ name: unit.name, source: unit.source, opts: unit.tsgoOptions })).digest('hex')
  const cacheFile = join(cacheRoot, key + '.json')
  if (existsSync(cacheFile)) return JSON.parse(readFileSync(cacheFile, 'utf8'))
  const dir = mkdtempSync(join(workRoot, 'o-'))
  try {
    const full = join(dir, 'src', unit.name)
    mkdirSync(dirname(full), { recursive: true })
    writeFileSync(full, unit.source)
    const config = { compilerOptions: { ...unit.tsgoOptions, rootDir: 'src', outDir: 'out' }, files: ['src/' + unit.name] }
    writeFileSync(join(dir, 'tsconfig.json'), JSON.stringify(config, null, 2))
    const res = await runTsgo(dir)
    const outputs = collectJsOutputs(join(dir, 'out'))
    const keys = Object.keys(outputs)
    const js = keys.length === 1 ? normalizeTempDir(outputs[keys[0]], dir) : null
    const diagText = res.stdout + res.stderr
    // Skip fixtures with syntax/grammar or invalid-isolated-transpile errors.
    const hasSyntaxError = /error TS(?:1\d{3}|2437|2440|2474|2477|2478|2872):/.test(diagText)
    const result = { code: res.code, signal: res.signal, hasSyntaxError, js }
    writeFileSync(cacheFile, JSON.stringify(result))
    return result
  } finally {
    rmSync(dir, { recursive: true, force: true })
  }
}

const work = mkdtempSync(join(tmpdir(), 'jam-ts-transpile-'))
try {
  const split = buildReference('corpus')
  const binary = buildDriver()
  const invalid = new Set()
  const units = []

  for (let i = 0; i < allCases.length; i += 128) {
    const batch = allCases.slice(i, i + 128)
    const pairs = sources(batch, invalid)
    const rows = execFileSync(split, ['--split'], { ...bounds, input: JSON.stringify(pairs), encoding: 'utf8' }).trimEnd().split('\n')
    for (let j = 0; j < rows.length; j++) {
      if (invalid.has(batch[j].path)) continue
      const unit = selectUnit(JSON.parse(rows[j]))
      if (unit) units.push(unit)
    }
  }

  // Run oracle in parallel with caching.
  const oracleResults = new Array(units.length)
  const concurrency = Math.max(1, Math.min(16, availableParallelism()))
  let idx = 0
  async function worker() {
    while (idx < units.length) {
      const i = idx++
      oracleResults[i] = await runOracleUnit(units[i], work)
    }
  }
  await Promise.all(Array.from({ length: concurrency }, () => worker()))

  // Filter out syntax-error or non-emitting fixtures before batching driver.
  const validUnits = []
  const validOracle = []
  let skipped = 0
  for (let i = 0; i < units.length; i++) {
    const o = oracleResults[i]
    if (o.signal || o.hasSyntaxError || o.js === null) {
      skipped++
      continue
    }
    validUnits.push(units[i])
    validOracle.push(o.js)
  }

  // Batch transpile via jam-ts-conformance.
  const inputFile = join(work, 'units.json')
  writeFileSync(inputFile, JSON.stringify(validUnits.map(u => u.driverUnit)))
  const rawDriver = execFileSync(binary, ['--transpile', inputFile], { ...bounds, encoding: 'utf8' })
  const rows = rawDriver.trimEnd().split('\n').map(line => JSON.parse(line))
  assert.equal(rows.length, validUnits.length)

  let exact = 0
  let normalized = 0
  const mismatches = []
  for (let i = 0; i < validUnits.length; i++) {
    const unit = validUnits[i]
    const want = normalizeTempDir(validOracle[i], '').replaceAll('\r\n', '\n').trimEnd()
    const row = rows[i]
    if (row.unsupported !== undefined) {
      mismatches.push({ id: unit.id, kind: 'unsupported', at: row.unsupported })
      if (details) console.error('UNSUPPORTED', unit.id, row.unsupported)
      continue
    }
    const got = normalizeTempDir(row.js, '').replaceAll('\r\n', '\n').trimEnd()
    if (want === got) exact++
    const nw = normalizeJs(want)
    const ng = normalizeJs(got)
    if (nw === ng) {
      normalized++
    } else {
      const d = firstDiff(nw, ng)
      mismatches.push({ id: unit.id, kind: 'diff', ...d })
      if (details) console.error('DIFF', unit.id, `@${d.at}\n  want:`, d.want, '\n  got :', d.got)
    }
  }

  // Part 2: Node runtime execution parity for modern TS & JSX programs.
  const runtimePrograms = [
    {
      name: 'classes-fields-private-static-blocks',
      path: 'main.ts',
      source: `class Counter {
  #value: number;
  static instances = 0;
  static { Counter.instances = 10; }
  constructor(initial = 0) { this.#value = initial; Counter.instances++; }
  get current(): number { return this.#value; }
  add(n: number): this { this.#value += n; return this; }
}
const c = new Counter(5).add(7);
console.log(JSON.stringify({ current: c.current, instances: Counter.instances }));`,
    },
    {
      name: 'enums-const-enums-namespaces',
      path: 'main.ts',
      source: `enum Color { Red = 1, Green = 2, Blue = 4 }
const enum Flags { None = 0, Read = 1, Write = 2 }
namespace Geometry {
  export function area(w: number, h: number): number { return w * h; }
  export namespace Nested { export const scale = 3; }
}
console.log(JSON.stringify({
  c: [Color.Red, Color[2], Color.Blue],
  f: Flags.Read | Flags.Write,
  a: Geometry.area(4, 5) * Geometry.Nested.scale,
}));`,
    },
    {
      name: 'parameter-properties-and-generators',
      path: 'main.ts',
      source: `class Pair {
  constructor(public readonly x: number, public readonly y: number) {}
}
function* range(n: number) {
  for (let i = 0; i < n; i++) yield new Pair(i, i * i);
}
console.log(JSON.stringify([...range(4)].map(({ x, y }) => [x, y])));`,
    },
    {
      name: 'jsx-classic-runtime',
      path: 'main.tsx',
      jsx: 'react',
      jsxFactory: 'h',
      jsxFragmentFactory: 'Frag',
      source: `function h(tag: any, props: any, ...children: any[]) { return { tag, props: props ?? {}, children }; }
const Frag = 'fragment';
const Card = ({ title }: { title: string }) => <section className="card"><h1>{title}</h1><><span>ok</span></></section>;
console.log(JSON.stringify(Card({ title: 'jam' })));`,
    },
    {
      name: 'async-generators-and-for-await',
      path: 'main.ts',
      source: `async function* chunks(n: number) {
  for (let i = 1; i <= n; i++) yield await Promise.resolve(i * 10);
}
const out: number[] = [];
for await (const v of chunks(4)) out.push(v);
console.log(JSON.stringify(out));`,
    },
  ]

  const runtimeUnits = runtimePrograms.map(p => ({
    path: p.path,
    source: p.source,
    jsx: p.jsx ?? '',
    jsxFactory: p.jsxFactory ?? '',
    jsxFragmentFactory: p.jsxFragmentFactory ?? '',
    jsxImportSource: '',
    removeComments: false,
    strict: true,
    preserveConstEnums: true,
    javascript: false,
  }))
  const rtInput = join(work, 'runtime.json')
  writeFileSync(rtInput, JSON.stringify(runtimeUnits))
  const rtRows = execFileSync(binary, ['--transpile', rtInput], { ...bounds, encoding: 'utf8' }).trimEnd().split('\n').map(l => JSON.parse(l))
  let runtimePassed = 0
  for (let i = 0; i < runtimePrograms.length; i++) {
    const p = runtimePrograms[i]
    const dir = mkdtempSync(join(work, 'rt-'))
    try {
      const srcFile = join(dir, 'src', p.path)
      mkdirSync(dirname(srcFile), { recursive: true })
      writeFileSync(srcFile, p.source)
      const tsgoOpts = {
        target: 'esnext', module: 'esnext', rootDir: 'src', outDir: 'oracle',
        skipLibCheck: true, noCheck: true, strict: true, preserveConstEnums: true,
        ...(p.jsx ? { jsx: p.jsx } : {}),
        ...(p.jsxFactory ? { jsxFactory: p.jsxFactory } : {}),
        ...(p.jsxFragmentFactory ? { jsxFragmentFactory: p.jsxFragmentFactory } : {}),
      }
      writeFileSync(join(dir, 'tsconfig.json'), JSON.stringify({ compilerOptions: tsgoOpts, files: ['src/' + p.path] }))
      const res = await runTsgo(dir)
      assert.equal(res.signal, null)
      const oracleOut = collectJsOutputs(join(dir, 'oracle'))
      const oracleJs = Object.values(oracleOut)[0]
      const gotJs = rtRows[i].js
      writeFileSync(join(dir, 'want.mjs'), oracleJs)
      writeFileSync(join(dir, 'got.mjs'), gotJs)
      const wantStdout = execFileSync(process.execPath, [join(dir, 'want.mjs')], { encoding: 'utf8' })
      const gotStdout = execFileSync(process.execPath, [join(dir, 'got.mjs')], { encoding: 'utf8' })
      assert.equal(gotStdout, wantStdout, `runtime mismatch in ${p.name}`)
      runtimePassed++
    } finally {
      rmSync(dir, { recursive: true, force: true })
    }
  }

  console.log('TS 7.1.2 Transpile', {
    selected: units.length,
    checked: validUnits.length,
    skipped,
    exact,
    normalized,
    mismatches: mismatches.length,
    runtime: `${runtimePassed}/${runtimePrograms.length}`,
  })
  if (mismatches.length) {
    throw Error(`Transpile mismatches (${mismatches.length}): ` + JSON.stringify(mismatches.slice(0, 10)))
  }
} finally {
  rmSync(work, { recursive: true, force: true })
}
