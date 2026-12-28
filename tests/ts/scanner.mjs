// Compare jam_ts's scanner against upstream TypeScript 7.1.2's scanner in isolation.
import assert from 'node:assert/strict'
import { execFileSync } from 'node:child_process'
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs'
import { tmpdir } from 'node:os'
import { join } from 'node:path'
import test from 'node:test'
import { buildDriver } from './driver.mjs'
import { buildReference, inputs, scannerCases, numericCases } from './upstream.mjs'

const reference = buildReference('scanner')
const driver = buildDriver()

function compare(name, sources) {
  test(name, t => {
    const dir = mkdtempSync(join(tmpdir(), 'jam-ts-scan-'))
    t.after(() => rmSync(dir, { recursive: true, force: true }))
    const file = join(dir, 'input.ts')
    for (const source of sources) {
      writeFileSync(file, source)
      const options = { encoding: 'utf8', timeout: 10000 }
      const expected = execFileSync(reference, [file], options)
      const actual = execFileSync(driver, ['--scan', file], options)
      assert.equal(actual, expected)
    }
  })
}

for (const path of [...scannerCases, ...numericCases]) compare(path, inputs(path).map(unit => unit.source))

const words = execFileSync(reference, ['--keywords'], { encoding: 'utf8' }).trim().split('\n')
assert.ok(words.includes('source'))
compare('all upstream keywords and near misses', [words.flatMap(word =>
  [word, word + 's', word.slice(0, -1), word.toUpperCase(), '_' + word]).join(' ')])
compare('surrogates, invalid escapes, conflict markers and non-ASCII line breaks', [
  String.raw`"🦀\ud7ff\ud800\ud801\uD83E\uDD80" "\u{110000}" "\xG" "\u{}" "\08"`,
  'a\u2028<<<<<<< ours\r\nb\n=======\nc\n>>>>>>> theirs\u2029d',
  'á π #name \\u{10400} 🦀 "foo\\',
])

const punctuation = [...'(){}[],;:>@~.+-=*!%&|^?/<']
compare('punctuation lookahead and numeric boundaries', [
  ...punctuation.map(first => punctuation.map(second => first + second).join(' ')),
  'a?.b a?.5 ??= ?= !== === **= &&= ||= <<= >>>= ... .. .0',
  '0 1 09 010 1. 1..x 2.5 3e+4 4e- 0x 0b1010 1_000 1__0 123n 123abc 123π 1\\u005F0',
])
compare('ASCII runs entering Unicode, escapes and comments', [
  String.raw`x_0 $i xπ π2 val\u0075e \u0061sync a\u{62}c a\u00G #field #π`,
  'a\v\fb\t123\u00a0var\ufeffid//中\u2028x/*π\u2029*/y',
  '#!/usr/bin/env node\r\nlet x = "café"; // π\n\'unterminated',
])
