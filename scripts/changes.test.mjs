import assert from 'node:assert/strict'
import { execFileSync, spawn, spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  chmodSync,
  cpSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  rmSync,
  symlinkSync,
  writeFileSync,
} from 'node:fs'
import http from 'node:http'
import { tmpdir } from 'node:os'
import { dirname, join, resolve } from 'node:path'
import { test } from 'node:test'
import { pathToFileURL } from 'node:url'
import { gzipSync } from 'node:zlib'
import {
  deleteChangeFiles,
  findVersionIntroductionCommit,
  generateChangelogSection,
  getChangelogEntry,
  getCurrentVersion,
  incSemver,
  PACKAGE_BLOOD_PATHS,
  parseChangeFiles,
  parsePrNumber,
  parseSemver,
  updateChangelog,
  VERSION_BLOOD_PATH,
} from './lib/changes.mjs'

const REPO_ROOT = resolve(import.meta.dirname, '..')

function makeFixtureRepo(version = '0.11.1') {
  const dir = mkdtempSync(join(tmpdir(), 'jam-changes-test-'))
  mkdirSync(join(dir, 'npm'), { recursive: true })
  writeFileSync(
    join(dir, 'npm', 'package.json'),
    JSON.stringify({ name: 'jam', version }, null, 2) + '\n',
  )
  for (const relPath of PACKAGE_BLOOD_PATHS) {
    const full = join(dir, relPath)
    mkdirSync(dirname(full), { recursive: true })
    writeFileSync(full, `Package {\n    name: "pkg"\n    version: "${version}"\n}\n`)
  }
  const verFull = join(dir, VERSION_BLOOD_PATH)
  mkdirSync(dirname(verFull), { recursive: true })
  writeFileSync(verFull, `namespace jam\n\npub fn jam_version() -> str {\n    "${version}"\n}\n`)
  mkdirSync(join(dir, '.changes'), { recursive: true })
  writeFileSync(join(dir, '.changes', 'README.md'), '# Pending Changes\n')
  return dir
}

function makeMockTarball(dirName, binaryScript, extraSetup) {
  const stage = mkdtempSync(join(tmpdir(), 'jam-mock-tar-'))
  try {
    const binPath = join(stage, dirName, 'bin', 'jam')
    mkdirSync(dirname(binPath), { recursive: true })
    writeFileSync(binPath, binaryScript, { mode: 0o755 })
    chmodSync(binPath, 0o755)
    if (extraSetup) extraSetup(stage, dirName)
    const tarBytes = execFileSync('tar', ['-cf', '-', dirName], {
      cwd: stage,
      env: { ...process.env, COPYFILE_DISABLE: '1' },
    })
    return gzipSync(tarBytes)
  } finally {
    rmSync(stage, { recursive: true, force: true })
  }
}

function spawnAsync(cmd, args, options) {
  return new Promise((resolveRun, rejectRun) => {
    const child = spawn(cmd, args, { ...options, stdio: ['ignore', 'pipe', 'pipe'] })
    let stdout = ''
    let stderr = ''
    child.stdout.on('data', (chunk) => {
      stdout += chunk.toString('utf8')
    })
    child.stderr.on('data', (chunk) => {
      stderr += chunk.toString('utf8')
    })
    child.on('error', rejectRun)
    child.on('close', (code, signal) => {
      resolveRun({ code, signal, stdout, stderr })
    })
  })
}

async function startArtifactServer(files) {
  const server = http.createServer((req, res) => {
    const key = (req.url || '/').replace(/^\/+/, '')
    if (!Object.prototype.hasOwnProperty.call(files, key)) {
      res.writeHead(404)
      res.end('not found')
      return
    }
    res.writeHead(200)
    res.end(files[key])
  })
  await new Promise((resolveListen) => server.listen(0, '127.0.0.1', resolveListen))
  const addr = server.address()
  return {
    baseUrl: `http://127.0.0.1:${addr.port}`,
    close: () =>
      new Promise((resolveClose) => {
        server.closeAllConnections?.()
        server.close(resolveClose)
      }),
  }
}

test('parseSemver and incSemver follow standard semver rules', () => {
  assert.deepEqual(parseSemver('0.11.1'), { major: 0, minor: 11, patch: 1 })
  assert.throws(() => parseSemver('0.11.1-alpha.1'))
  assert.equal(incSemver('0.11.1', 'patch'), '0.11.2')
  assert.equal(incSemver('0.11.1', 'minor'), '0.12.0')
  assert.equal(incSemver('0.11.1', 'major'), '1.0.0')
  assert.equal(incSemver('1.2.3', 'major'), '2.0.0')
})

test('parseChangeFiles accepts valid change files including code fence comments and h4-h6 headings', () => {
  const dir = makeFixtureRepo('0.11.1')
  try {
    writeFileSync(
      join(dir, '.changes', 'minor.add-feature.md'),
      [
        'Add a new feature.',
        '',
        '#### Usage',
        '',
        '```sh',
        '# this comment is not a markdown heading',
        'jam build worker.ts',
        '```',
        '',
        '~~~sh',
        '## tilde comment is also ignored',
        '~~~',
        '',
      ].join('\n'),
    )
    writeFileSync(join(dir, '.changes', 'patch.fix-bug.md'), 'Fix a crash on empty input.\n')

    const result = parseChangeFiles(dir)
    assert.equal(result.valid, true)
    assert.equal(result.release.currentVersion, '0.11.1')
    assert.equal(result.release.nextVersion, '0.12.0')
    assert.equal(result.release.bump, 'minor')
    assert.equal(result.release.changes.length, 2)
  } finally {
    rmSync(dir, { recursive: true, force: true })
  }
})

test('parseChangeFiles rejects empty files, bad names, leading bullets, h1-h3/h7 headings, and inline-backtick fence bypass', () => {
  const dir = makeFixtureRepo('0.11.1')
  try {
    writeFileSync(join(dir, '.changes', 'bad-name.md'), 'Valid text.\n')
    writeFileSync(join(dir, '.changes', 'patch.empty.md'), '   \n')
    writeFileSync(join(dir, '.changes', 'patch.dash-bullet.md'), '- Leading bullet.\n')
    writeFileSync(join(dir, '.changes', 'patch.star-bullet.md'), '* Leading star.\n')
    writeFileSync(join(dir, '.changes', 'patch.h3-heading.md'), 'Intro.\n\n### Bad heading\n')
    writeFileSync(join(dir, '.changes', 'patch.h7-heading.md'), 'Intro.\n\n####### Too deep\n')
    writeFileSync(
      join(dir, '.changes', 'patch.inline-fence.md'),
      '```inline``` text\n\n# Heading after inline code\n',
    )

    const result = parseChangeFiles(dir)
    assert.equal(result.valid, false)
    assert.equal(result.errors.length, 7)
  } finally {
    rmSync(dir, { recursive: true, force: true })
  }
})

test('parseChangeFiles enforces BREAKING CHANGE prefix rules on 0.x and 1.x+', () => {
  const v0 = makeFixtureRepo('0.11.1')
  const v1 = makeFixtureRepo('1.0.0')
  try {
    writeFileSync(join(v0, '.changes', 'patch.break.md'), 'BREAKING CHANGE: changed flag.\n')
    const res0Bad = parseChangeFiles(v0)
    assert.equal(res0Bad.valid, false)
    assert.match(res0Bad.errors[0].error, /v0\.x must use "minor\."/)

    rmSync(join(v0, '.changes', 'patch.break.md'))
    writeFileSync(join(v0, '.changes', 'minor.break.md'), 'BREAKING CHANGE: changed flag.\n')
    assert.equal(parseChangeFiles(v0).valid, true)

    writeFileSync(join(v1, '.changes', 'minor.break.md'), 'BREAKING CHANGE: removed flag.\n')
    const res1Bad = parseChangeFiles(v1)
    assert.equal(res1Bad.valid, false)
    assert.match(res1Bad.errors[0].error, /v1\+ must use "major\."/)

    rmSync(join(v1, '.changes', 'minor.break.md'))
    writeFileSync(join(v1, '.changes', 'major.break.md'), 'BREAKING CHANGE: removed flag.\n')
    assert.equal(parseChangeFiles(v1).valid, true)
  } finally {
    rmSync(v0, { recursive: true, force: true })
    rmSync(v1, { recursive: true, force: true })
  }
})

test('getCurrentVersion rejects a mismatch in any of the 7 version files and ignores Dep versions', () => {
  for (const target of ['npm/package.json', ...PACKAGE_BLOOD_PATHS, VERSION_BLOOD_PATH]) {
    const dir = makeFixtureRepo('0.11.1')
    try {
      const file = join(dir, target)
      writeFileSync(file, readFileSync(file, 'utf8').replace('0.11.1', '0.99.0'))
      assert.throws(() => getCurrentVersion(dir), /Version mismatch/, `expected mismatch for ${target}`)
    } finally {
      rmSync(dir, { recursive: true, force: true })
    }
  }

  const dir = makeFixtureRepo('0.11.1')
  try {
    const runtimeManifest = join(dir, 'packages/runtime/package.blood')
    writeFileSync(
      runtimeManifest,
      'Package {\n    name: "jam_runtime"\n    version: "0.11.1"\n    deps: [\n        Dep { name: "x", version: "9.9.9" }\n    ]\n}\n',
    )
    assert.equal(getCurrentVersion(dir), '0.11.1')
  } finally {
    rmSync(dir, { recursive: true, force: true })
  }
})

test('generateChangelogSection handles CRLF, breaking sorting, PR attribution, updateChangelog prepend, and deleteChangeFiles', () => {
  const dir = makeFixtureRepo('0.11.1')
  try {
    assert.equal(parsePrNumber('Fix bug (#42)'), 42)
    assert.equal(parsePrNumber('Merge pull request #7 from branch'), 7)
    assert.equal(parsePrNumber('Plain commit'), null)

    const section = generateChangelogSection(
      {
        packageName: 'jam',
        currentVersion: '0.11.1',
        nextVersion: '0.12.0',
        bump: 'minor',
        changes: [
          { file: 'minor.zeta.md', bump: 'minor', content: 'Line one.\r\n\r\nLine two.\r\n', prNumber: 10 },
          { file: 'minor.alpha.md', bump: 'minor', content: 'BREAKING CHANGE: drop old flag.', gitSha: 'abcdef1234567890' },
        ],
      },
      dir,
    )
    assert.ok(!section.includes('\r'), 'CRLF must be normalized out of CHANGELOG')
    assert.ok(section.indexOf('BREAKING CHANGE') < section.indexOf('Line one.'), 'breaking changes sort first')
    assert.match(section, /\[#10\]\(https:\/\/github\.com\/mjackson\/jam\/pull\/10\)/)
    assert.match(section, /\[abcdef1\]\(https:\/\/github\.com\/mjackson\/jam\/commit\/abcdef1234567890\)/)

    updateChangelog('## v0.11.1\n\n### Patch Changes\n\n- Old release.\n', dir)
    updateChangelog(section, dir)
    const full = readFileSync(join(dir, 'CHANGELOG.md'), 'utf8')
    assert.ok(full.indexOf('## v0.12.0') < full.indexOf('## v0.11.1'), 'new entry prepends before older entry')

    rmSync(join(dir, '.changes', 'README.md'))
    writeFileSync(join(dir, '.changes', 'patch.one.md'), 'One.\n')
    assert.equal(deleteChangeFiles(dir), 1)
    assert.equal(existsSync(join(dir, '.changes')), false)
  } finally {
    rmSync(dir, { recursive: true, force: true })
  }
})

test('changes-version.mjs --no-commit updates all 7 version files, CHANGELOG.md, and deletes change files', () => {
  const dir = makeFixtureRepo('0.11.1')
  try {
    writeFileSync(join(dir, '.changes', 'minor.initial.md'), 'Initial Blood runtime release.\n')
    writeFileSync(join(dir, '.changes', 'patch.fix-typo.md'), 'Fix CLI help typo.\n')

    execFileSync(process.execPath, [join(REPO_ROOT, 'scripts', 'changes-validate.mjs')], {
      cwd: dir,
      stdio: 'pipe',
    })
    execFileSync(process.execPath, [join(REPO_ROOT, 'scripts', 'changes-preview.mjs')], {
      cwd: dir,
      stdio: 'pipe',
    })
    execFileSync(process.execPath, [join(REPO_ROOT, 'scripts', 'release-pr.mjs'), '--preview'], {
      cwd: dir,
      stdio: 'pipe',
    })
    execFileSync(process.execPath, [join(REPO_ROOT, 'scripts', 'changes-version.mjs'), '--no-commit'], {
      cwd: dir,
      stdio: 'pipe',
    })

    assert.equal(getCurrentVersion(dir), '0.12.0')
    assert.deepEqual(readdirSync(join(dir, '.changes')), ['README.md'])
    const entry = getChangelogEntry('0.12.0', dir)
    assert.ok(entry, 'expected 0.12.0 entry in CHANGELOG.md')
    assert.match(entry.body, /### Minor Changes/)
    assert.match(entry.body, /Initial Blood runtime release\./)
    assert.match(entry.body, /### Patch Changes/)
    assert.match(entry.body, /Fix CLI help typo\./)

    const outFile = join(dir, 'release-notes.md')
    execFileSync(
      process.execPath,
      [join(REPO_ROOT, 'scripts', 'publish.mjs'), '--release-notes', '--out', outFile],
      { cwd: dir, stdio: 'pipe' },
    )
    assert.match(readFileSync(outFile, 'utf8'), /Initial Blood runtime release\./)

    const missingOutArg = spawnSync(
      process.execPath,
      [join(REPO_ROOT, 'scripts', 'publish.mjs'), '--release-notes', '--out'],
      { cwd: dir, encoding: 'utf8' },
    )
    assert.notEqual(missingOutArg.status, 0)
  } finally {
    rmSync(dir, { recursive: true, force: true })
  }
})

test('findVersionIntroductionCommit follows --first-parent merge commits', () => {
  const dir = makeFixtureRepo('0.11.1')
  const git = (...args) =>
    execFileSync('git', args, {
      cwd: dir,
      env: {
        ...process.env,
        GIT_AUTHOR_NAME: 'Test',
        GIT_AUTHOR_EMAIL: 'test@example.com',
        GIT_COMMITTER_NAME: 'Test',
        GIT_COMMITTER_EMAIL: 'test@example.com',
      },
      encoding: 'utf8',
    }).trim()
  try {
    git('init', '-b', 'main')
    git('add', '.')
    git('commit', '-m', 'baseline')
    git('checkout', '-b', 'release-pr/main')
    const pkgPath = join(dir, 'npm', 'package.json')
    writeFileSync(pkgPath, JSON.stringify({ name: 'jam', version: '0.12.0' }, null, 2) + '\n')
    git('add', 'npm/package.json')
    git('commit', '-m', 'Release v0.12.0')
    git('checkout', 'main')
    git('merge', '--no-ff', 'release-pr/main', '-m', 'Merge release PR')
    const mergeSha = git('rev-parse', 'HEAD')
    assert.equal(findVersionIntroductionCommit('0.12.0', dir), mergeSha)
  } finally {
    rmSync(dir, { recursive: true, force: true })
  }
})

test('publish.mjs --check skips baseline 0.11.1 and fails closed without GITHUB_TOKEN on release version', () => {
  const baseDir = makeFixtureRepo('0.11.1')
  const relDir = makeFixtureRepo('0.12.0')
  const outputFile = join(baseDir, 'github_output.txt')
  try {
    execFileSync(process.execPath, [join(REPO_ROOT, 'scripts', 'publish.mjs'), '--check'], {
      cwd: baseDir,
      env: { ...process.env, GITHUB_OUTPUT: outputFile },
      stdio: 'pipe',
    })
    const out = readFileSync(outputFile, 'utf8')
    assert.match(out, /^version=0\.11\.1$/m)
    assert.match(out, /^should_release=false$/m)
    assert.match(out, /^should_publish_npm=false$/m)

    // Non-baseline with pending .changes skips publish even without GITHUB_TOKEN.
    writeFileSync(join(relDir, '.changes', 'patch.pending.md'), 'Pending fix.\n')
    const pendingOut = join(relDir, 'pending_output.txt')
    const pendingEnv = { ...process.env, GITHUB_OUTPUT: pendingOut }
    delete pendingEnv.GITHUB_TOKEN
    execFileSync(process.execPath, [join(REPO_ROOT, 'scripts', 'publish.mjs'), '--check'], {
      cwd: relDir,
      env: pendingEnv,
      stdio: 'pipe',
    })
    assert.match(readFileSync(pendingOut, 'utf8'), /^has_change_files=true$/m)
    assert.match(readFileSync(pendingOut, 'utf8'), /^should_release=false$/m)

    // Non-baseline without pending .changes fails closed when GITHUB_TOKEN is missing.
    rmSync(join(relDir, '.changes', 'patch.pending.md'))
    const failEnv = { ...process.env }
    delete failEnv.GITHUB_TOKEN
    const failRes = spawnSync(
      process.execPath,
      [join(REPO_ROOT, 'scripts', 'publish.mjs'), '--check'],
      { cwd: relDir, env: failEnv, encoding: 'utf8' },
    )
    assert.notEqual(failRes.status, 0)
    assert.match(failRes.stderr, /GITHUB_TOKEN/)
  } finally {
    rmSync(baseDir, { recursive: true, force: true })
    rmSync(relDir, { recursive: true, force: true })
  }
})

test('npm installer verifies SHA-256, rejects tampering/symlinks/HTTP, recovers corrupt dirs, and forwards signals cleanly', async () => {
  const version = '0.12.0'
  const target = `${process.platform}-${process.arch}`
  const dirName = `jam-${version}-${target}`
  const archiveName = `${dirName}.tar.gz`
  const mockBin = [
    '#!/usr/bin/env node',
    'if (process.argv.includes("--wait-sigterm")) {',
    '  console.log("ready");',
    '  setInterval(() => {}, 1000);',
    '} else {',
    '  console.log("mock-jam", process.argv.slice(2).join(" "));',
    '  if (process.argv.includes("--fail")) process.exit(7);',
    '}',
    '',
  ].join('\n')
  const archiveBytes = makeMockTarball(dirName, mockBin)
  const goodSha = createHash('sha256').update(archiveBytes).digest('hex')
  const symlinkArchive = makeMockTarball(dirName, mockBin, (stage, d) => {
    symlinkSync('/etc/hosts', join(stage, d, 'evil-link'))
  })
  const symlinkSha = createHash('sha256').update(symlinkArchive).digest('hex')

  const work = mkdtempSync(join(tmpdir(), 'jam-npm-test-'))
  const baseNpm = join(work, 'npm-base')
  const roNpm = join(work, 'npm-ro')
  const rwNpm = join(work, 'npm-rw')
  const cacheDir = join(work, 'cache')
  cpSync(join(REPO_ROOT, 'npm'), baseNpm, { recursive: true })
  cpSync(join(REPO_ROOT, 'npm'), roNpm, { recursive: true })
  cpSync(join(REPO_ROOT, 'npm'), rwNpm, { recursive: true })
  const basePkgPath = join(baseNpm, 'package.json')
  const basePkg = JSON.parse(readFileSync(basePkgPath, 'utf8'))
  basePkg.version = '0.11.1'
  writeFileSync(basePkgPath, JSON.stringify(basePkg, null, 2) + '\n')
  for (const dir of [roNpm, rwNpm]) {
    const pkgPath = join(dir, 'package.json')
    const pkg = JSON.parse(readFileSync(pkgPath, 'utf8'))
    pkg.version = version
    writeFileSync(pkgPath, JSON.stringify(pkg, null, 2) + '\n')
  }

  const badServer = await startArtifactServer({
    [archiveName]: archiveBytes,
    'SHA256SUMS.txt': `${'0'.repeat(64)}  ${archiveName}\n`,
  })
  const dupServer = await startArtifactServer({
    [archiveName]: archiveBytes,
    'SHA256SUMS.txt': `${goodSha}  ${archiveName}\n${'1'.repeat(64)}  ${archiveName}\n`,
  })
  const symlinkServer = await startArtifactServer({
    [archiveName]: symlinkArchive,
    'SHA256SUMS.txt': `${symlinkSha}  ${archiveName}\n`,
  })
  const goodServer = await startArtifactServer({
    [archiveName]: archiveBytes,
    'SHA256SUMS.txt': `${goodSha}  ${archiveName}\n`,
  })

  try {
    // 1. JAM_SKIP_DOWNLOAD=1 and baseline 0.11.1 skip postinstall download.
    const skipRes = spawnSync(process.execPath, [join(roNpm, 'bin', 'install.mjs')], {
      env: { ...process.env, JAM_SKIP_DOWNLOAD: '1', JAM_DOWNLOAD_BASE_URL: 'http://127.0.0.1:1', JAM_CACHE_DIR: cacheDir },
      encoding: 'utf8',
    })
    assert.equal(skipRes.status, 0, skipRes.stderr)

    const baselineRes = spawnSync(process.execPath, [join(baseNpm, 'bin', 'install.mjs')], {
      env: { ...process.env, JAM_DOWNLOAD_BASE_URL: 'http://127.0.0.1:1', JAM_CACHE_DIR: cacheDir },
      encoding: 'utf8',
    })
    assert.equal(baselineRes.status, 0, baselineRes.stderr)

    // 2. Make npm/ read-only and verify security rejections.
    chmodSync(roNpm, 0o555)
    const installMod = await import(pathToFileURL(join(roNpm, 'bin', 'install.mjs')).href)
    const savedEnv = {
      JAM_DOWNLOAD_BASE_URL: process.env.JAM_DOWNLOAD_BASE_URL,
      JAM_ALLOW_INSECURE_HTTP: process.env.JAM_ALLOW_INSECURE_HTTP,
      JAM_CACHE_DIR: process.env.JAM_CACHE_DIR,
      JAM_REPO: process.env.JAM_REPO,
    }
    try {
      process.env.JAM_CACHE_DIR = cacheDir

      // Rejects insecure http:// without explicit opt-in.
      process.env.JAM_DOWNLOAD_BASE_URL = badServer.baseUrl
      delete process.env.JAM_ALLOW_INSECURE_HTTP
      await assert.rejects(
        () => installMod.ensureBinary({ version, pkgRoot: roNpm, silent: true }),
        /non-HTTPS/,
      )

      // Rejects invalid JAM_REPO.
      process.env.JAM_ALLOW_INSECURE_HTTP = '1'
      process.env.JAM_REPO = 'bad/repo/extra'
      await assert.rejects(
        () => installMod.ensureBinary({ version, pkgRoot: roNpm, silent: true }),
        /Invalid JAM_REPO/,
      )
      delete process.env.JAM_REPO

      // Rejects SHA-256 mismatch.
      process.env.JAM_DOWNLOAD_BASE_URL = badServer.baseUrl
      await assert.rejects(
        () => installMod.ensureBinary({ version, pkgRoot: roNpm, silent: true }),
        /SHA-256 mismatch/,
      )

      // Rejects conflicting duplicate checksum entries.
      process.env.JAM_DOWNLOAD_BASE_URL = dupServer.baseUrl
      await assert.rejects(
        () => installMod.ensureBinary({ version, pkgRoot: roNpm, silent: true }),
        /Conflicting SHA-256/,
      )

      // Rejects symlink entries inside tarball.
      process.env.JAM_DOWNLOAD_BASE_URL = symlinkServer.baseUrl
      await assert.rejects(
        () => installMod.ensureBinary({ version, pkgRoot: roNpm, silent: true }),
        /non-regular entry/,
      )

      // Ignores non-executable / corrupt partial dir and recovers on install.
      const corruptDir = join(cacheDir, dirName)
      mkdirSync(join(corruptDir, 'bin'), { recursive: true })
      writeFileSync(join(corruptDir, 'bin', 'jam'), 'not-exec', { mode: 0o644 })
      assert.equal(installMod.findInstalledBinary(version, target, roNpm), null)
    } finally {
      for (const [k, v] of Object.entries(savedEnv)) {
        if (v === undefined) delete process.env[k]
        else process.env[k] = v
      }
    }

    // 3. Lazy download through npm/bin/jam.mjs recovers corrupt cache dir & runs binary.
    const run1 = await spawnAsync(process.execPath, [join(roNpm, 'bin', 'jam.mjs'), '--version'], {
      env: {
        ...process.env,
        JAM_ALLOW_INSECURE_HTTP: '1',
        JAM_DOWNLOAD_BASE_URL: goodServer.baseUrl,
        JAM_CACHE_DIR: cacheDir,
      },
    })
    assert.equal(run1.code, 0, run1.stderr)
    assert.equal(run1.stdout.trim(), 'mock-jam --version')
    assert.ok(existsSync(join(cacheDir, dirName, 'bin', 'jam')))

    // 4. Second run reuses cached binary offline and forwards exit code.
    const run2 = await spawnAsync(process.execPath, [join(roNpm, 'bin', 'jam.mjs'), '--fail'], {
      env: { ...process.env, JAM_DOWNLOAD_BASE_URL: 'http://127.0.0.1:1', JAM_CACHE_DIR: cacheDir },
    })
    assert.equal(run2.code, 7)
    assert.equal(run2.stdout.trim(), 'mock-jam --fail')

    // 5. Writable npm/vendor/ happy path.
    const runVendor = await spawnAsync(process.execPath, [join(rwNpm, 'bin', 'jam.mjs'), '--ok'], {
      env: {
        ...process.env,
        JAM_ALLOW_INSECURE_HTTP: '1',
        JAM_DOWNLOAD_BASE_URL: goodServer.baseUrl,
        JAM_CACHE_DIR: join(work, 'unused-cache'),
      },
    })
    assert.equal(runVendor.code, 0, runVendor.stderr)
    assert.ok(existsSync(join(rwNpm, 'vendor', dirName, 'bin', 'jam')))

    // 6. Signal forwarding terminates wrapper with SIGTERM (never exits 0).
    const sigChild = spawn(process.execPath, [join(roNpm, 'bin', 'jam.mjs'), '--wait-sigterm'], {
      env: { ...process.env, JAM_CACHE_DIR: cacheDir },
      stdio: ['ignore', 'pipe', 'pipe'],
    })
    await new Promise((resolveReady, rejectReady) => {
      sigChild.stdout.on('data', (chunk) => {
        if (chunk.toString('utf8').includes('ready')) resolveReady()
      })
      sigChild.once('error', rejectReady)
      sigChild.once('exit', (code) => rejectReady(new Error(`child exited early with ${code}`)))
    })
    const sigResult = await new Promise((resolveExit) => {
      sigChild.once('exit', (code, signal) => resolveExit({ code, signal }))
      sigChild.kill('SIGTERM')
    })
    assert.equal(sigResult.signal, 'SIGTERM', `expected SIGTERM exit, got code=${sigResult.code} signal=${sigResult.signal}`)
  } finally {
    chmodSync(roNpm, 0o755)
    await badServer.close()
    await dupServer.close()
    await symlinkServer.close()
    await goodServer.close()
    rmSync(work, { recursive: true, force: true })
  }
})
