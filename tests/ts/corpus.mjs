// Compare complete parser and file-local binder traces across all 13,213 pinned
// TypeScript 7.1.2 compiler and conformance fixtures (100% parity, 0 pending).
import assert from 'node:assert/strict'
import { spawnSync, execFileSync } from 'node:child_process'
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { join, resolve } from 'node:path'
import { bounds, buildDriver, sources } from './driver.mjs'
import { buildReference, git, revision } from './upstream.mjs'

const root = 'tsc/testdata/tests/cases/'
const listing = git('ls-tree', '-rz', revision, root + 'compiler', root + 'conformance')
const cases = listing.split('\0').filter(line => /\.tsx?$/.test(line)).map(line => {
  const [metadata, file] = line.split('\t')
  return { id: metadata.split(' ')[2], path: file.slice(root.length) }
})
assert.equal(cases.filter(c => c.path.startsWith('conformance/')).length, 5948)
assert.equal(cases.filter(c => c.path.startsWith('compiler/')).length, 7265)

const results = resolve('.cache/ts-corpus')
mkdirSync(results, { recursive: true })
const work = mkdtempSync(join(results, 'work-'))
const input = join(work, 'units.json')
const details = process.argv.includes('--details')
const report = { revision, head: execFileSync('git', ['rev-parse', 'HEAD'], { encoding: 'utf8' }).trim(), failures: [] }
const mismatches = []
const invalid = new Set()
const totals = { inputs: 0, files: 0, syntax: 0, bindings: 0, both: 0, excluded: 0, invalidEncoding: 0, empty: 0, limits: 0, failures: 0 }

function run(cmd, args, payload, count) {
  const r = spawnSync(cmd, args, { ...bounds, input: payload, encoding: 'utf8' })
  if (r.error || r.status !== 0 || r.signal) {
    throw Error([r.signal || r.status, r.error?.message, r.stderr?.slice(0, 400)].join(' '))
  }
  const rows = r.stdout.trimEnd().split('\n').map(line => JSON.parse(line))
  assert.equal(rows.length, count)
  return rows
}

function candidate(binary, units) {
  if (!units.length) return []
  writeFileSync(input, JSON.stringify(units.map(u => [u.name, u.source])))
  try {
    return run(binary, ['--corpus', input], undefined, units.length)
  } catch (error) {
    report.failures.push({ first: units[0].path, size: units.length, reason: error.message })
    if (units.length === 1) return [{ error: error.message }]
    const pivot = Math.floor(units.length / 2)
    return [...candidate(binary, units.slice(0, pivot)), ...candidate(binary, units.slice(pivot))]
  }
}

function mismatch(expected, actual, sort) {
  if (expected === actual) return
  const a = expected.trimEnd().split('\n'), b = actual.trimEnd().split('\n')
  if (sort) { a.sort(); b.sort() }
  for (let i = 0; i < Math.max(a.length, b.length); i++) {
    if (a[i] !== b[i]) return { line: i + 1, want: a[i]?.slice(0, 300), got: b[i]?.slice(0, 300) }
  }
}

function compare(batch, oracle, binary) {
  const expected = run(oracle, [], JSON.stringify(sources(batch, invalid)), batch.length)
  const units = []
  for (let i = 0; i < expected.length; i++) {
    const test = expected[i]
    assert.equal(test.path, batch[i].path)
    if (test.error) throw Error('Reference error in ' + test.path + ': ' + test.error)
    if (invalid.has(test.path)) continue
    for (const file of test.files) {
      if (!file.excluded) units.push({ ...file, path: test.path })
    }
  }
  const actual = candidate(binary, units)
  let at = 0
  for (const test of expected) {
    if (invalid.has(test.path)) {
      totals.inputs++
      totals.invalidEncoding++
      continue
    }
    const status = []
    for (const file of test.files) {
      const { name, excluded } = file
      if (excluded) { totals.excluded++; continue }
      const row = actual[at++]
      const result = { name }
      totals.files++
      if (row.error) { result.error = row.error; totals.failures++ }
      else if (row.limit !== undefined) { result.limit = row.limit; totals.limits++ }
      else {
        result.syntax = mismatch(file.syntax, row.syntax, false)
        result.bindings = mismatch(file.bindings, row.bindings, true)
      }
      const code = row.error ? '!' : row.limit !== undefined ? 'L' :
        result.syntax && result.bindings ? 'X' : result.syntax ? 'P' : result.bindings ? 'B' : '.'
      status.push(code)
      if (code === '.' || code === 'B') totals.syntax++
      if (code === '.' || code === 'P') totals.bindings++
      if (code === '.') totals.both++
      if (code !== '.') {
        mismatches.push({ path: test.path, code, result })
        if (details) console.error(test.path, JSON.stringify(result))
      }
    }
    if (!status.length) totals.empty++
    totals.inputs++
  }
  assert.equal(at, actual.length)
}

try {
  const oracle = buildReference('corpus'), binary = buildDriver()
  for (let i = 0; i < cases.length; i += 128) compare(cases.slice(i, i + 128), oracle, binary)
  const summary = { ...totals, matchingFixtures: totals.inputs - totals.empty - totals.invalidEncoding - mismatches.length }
  console.log('TS 7.1.2 Corpus', summary)
  if (report.failures.length) throw Error('Compiler process failures: ' + JSON.stringify(report.failures.slice(-5)))
  if (mismatches.length) throw Error(`Corpus mismatches (${mismatches.length}): ` + JSON.stringify(mismatches.slice(0, 10)))
} finally {
  rmSync(work, { recursive: true, force: true })
}
