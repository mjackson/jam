import { basename, join, resolve } from 'node:path'
import assert from 'node:assert/strict'
import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import { copyFileSync, existsSync, mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'

export const version = '7.1.2'
export const revision = '715a8bf8d11b6ffac48be74167ea8caefa09e7a7'
export const repo = '.cache/typescript.git'

if (!existsSync(repo)) {
  mkdirSync('.cache', { recursive: true })
  execFileSync('git', ['clone', '--bare', '--depth=1', '--branch', 'v' + version,
    'https://github.com/microsoft/TypeScript.git', repo], { stdio: 'inherit' })
}

export function git(...args) {
  return execFileSync('git', ['--git-dir', repo, ...args], { encoding: 'utf8', maxBuffer: 16 * 1024 * 1024 })
}
assert.equal(git('rev-parse', 'HEAD').trim(), revision, 'unexpected TypeScript checkout')

export function read(path) {
  return git('show', revision + ':tsc/testdata/' + path).replaceAll('\r\n', '\n')
}

function cases(...dirs) {
  const root = 'tsc/testdata/tests/cases/'
  return git('ls-tree', '-r', '--name-only', revision, ...dirs.map(dir => root + dir))
    .trim().split('\n').filter(path => path.endsWith('.ts')).map(path => path.slice(root.length))
}

export const scannerCases = cases('conformance/scanner')
export const numericCases = cases('conformance/es6/binaryAndOctalIntegerLiteral',
  'conformance/parser/ecmascript2021/numericSeparators')
assert.equal(scannerCases.length, 35, 'review scanner fixture set when changing TypeScript versions')
assert.equal(numericCases.length, 16, 'review numeric fixture set when changing TypeScript versions')

export function buildReference(name) {
  const root = resolve('.cache', 'ts-reference-' + revision)
  const cwd = join(root, 'tsc')
  const binary = join(root, 'ts-' + name)
  const adapters = [name + '.go']
  if (name === 'corpus') adapters.push('traces.go')
  const h = createHash('sha256')
  h.update(`${process.platform}:${process.arch}:${revision}:${cwd}\n`)
  for (const source of adapters) {
    h.update(source + '\0')
    h.update(readFileSync(join('tools', 'ts_conformance', 'harness', source)))
  }
  const digest = h.digest('hex')
  const stamp = binary + '.sha256'
  if (existsSync(binary) && existsSync(stamp) && readFileSync(stamp, 'utf8').trim() === digest) {
    if (!existsSync(join(cwd, 'go.mod'))) {
      mkdirSync(cwd, { recursive: true })
      writeFileSync(join(cwd, 'go.mod'), git('show', revision + ':tsc/go.mod'))
    }
    return binary
  }
  if (!existsSync(join(cwd, 'internal')) || !existsSync(join(cwd, 'cmd', 'tsc'))) {
    mkdirSync(root, { recursive: true })
    const archive = join(root, 'reference.tar')
    git('archive', '--output=' + archive, revision, 'tsc/internal', 'tsc/cmd', 'tsc/go.mod', 'tsc/go.sum',
      'LICENSE.txt', 'NOTICE.txt')
    execFileSync('tar', ['-xf', archive, '-C', root])
    rmSync(archive)
  }
  for (const source of adapters) copyFileSync(join('tools', 'ts_conformance', 'harness', source), join(cwd, source))
  execFileSync('go', ['build', '-o', binary, ...adapters], { cwd, stdio: 'inherit' })
  writeFileSync(stamp, digest + '\n')
  return binary
}

export function buildTsc() {
  const root = resolve('.cache', 'ts-reference-' + revision)
  const cwd = join(root, 'tsc')
  const binary = join(root, 'ts-tsc')
  if (!existsSync(join(cwd, 'internal')) || !existsSync(join(cwd, 'cmd', 'tsc'))) {
    mkdirSync(root, { recursive: true })
    const archive = join(root, 'reference.tar')
    git('archive', '--output=' + archive, revision, 'tsc/internal', 'tsc/cmd', 'tsc/go.mod', 'tsc/go.sum',
      'LICENSE.txt', 'NOTICE.txt')
    execFileSync('tar', ['-xf', archive, '-C', root])
    rmSync(archive)
  }
  const h = createHash('sha256')
  h.update(`${process.platform}:${process.arch}:${revision}:${cwd}\ntsc-binary\n`)
  const digest = h.digest('hex')
  const stamp = binary + '.sha256'
  if (existsSync(binary) && existsSync(stamp) && readFileSync(stamp, 'utf8').trim() === digest) {
    return binary
  }
  execFileSync('go', ['build', '-o', binary, './cmd/tsc'], { cwd, stdio: 'inherit' })
  writeFileSync(stamp, digest + '\n')
  return binary
}

export function inputs(path, raw = read('tests/cases/' + path)) {
  const units = []
  let name = basename(path)
  let source = ''
  let virtual = false
  for (const line of raw.replace(/^\uFEFF/, '').split('\n')) {
    const option = line.match(/^\/\/\s*@(\w+)\s*:\s*(.*)/)
    if (option) {
      if (option[1].toLowerCase() === 'filename') {
        if (virtual || source) units.push({ name, source })
        name = basename(option[2].trim())
        virtual = true
        source = ''
      }
    } else {
      if (source) source += '\n'
      source += line
    }
  }
  return [...units, { name, source }]
}
