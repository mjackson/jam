// Assemble and smoke-test a relocatable native `jam` release archive for the build host.
// Builds from a clean workspace copy so local caches and dev tools never leak into releases.
import assert from 'node:assert/strict'
import { execFileSync, spawn, spawnSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  accessSync,
  chmodSync,
  constants as fsConstants,
  copyFileSync,
  cpSync,
  existsSync,
  mkdirSync,
  mkdtempSync,
  readdirSync,
  readFileSync,
  realpathSync,
  renameSync,
  rmSync,
  statSync,
  symlinkSync,
  utimesSync,
  writeFileSync,
} from 'node:fs'
import http from 'node:http'
import net from 'node:net'
import { homedir, tmpdir } from 'node:os'
import { basename, delimiter, dirname, join, resolve } from 'node:path'
import { gzipSync } from 'node:zlib'
import { getCurrentVersion } from '../scripts/lib/changes.mjs'

const SUPPORTED_TARGETS = new Set(['darwin-arm64', 'linux-x64', 'linux-arm64'])
const RELEASE_PACKAGES = ['web', 'ts', 'compiler', 'runtime', 'cli']

const version = getCurrentVersion()
assert.match(version, /^\d+\.\d+\.\d+$/)

const target = `${process.platform}-${process.arch}`
if (!SUPPORTED_TARGETS.has(target)) {
  throw new Error(
    `Unsupported host target "${target}". Supported release targets: ${[...SUPPORTED_TARGETS].join(', ')}.`,
  )
}

const workspaceText = readFileSync('workspace.blood', 'utf8')
const toolchainMatch = workspaceText.match(/toolchain:\s*"([^"]+)"/)
assert.ok(toolchainMatch, 'Could not find toolchain version in workspace.blood')
const toolchainVersion = toolchainMatch[1]

function findInPath(executable) {
  const pathEnv = process.env.PATH || ''
  for (const dir of pathEnv.split(delimiter)) {
    if (!dir) continue
    const candidate = join(dir, executable)
    try {
      if (statSync(candidate).isFile()) {
        accessSync(candidate, fsConstants.X_OK)
        return candidate
      }
    } catch {
      // continue searching
    }
  }
  return null
}

function locateBlood() {
  const envBlood = process.env.BLOOD
  if (envBlood) {
    if (envBlood.includes('/')) {
      assert.ok(existsSync(envBlood), `BLOOD binary not found at ${envBlood}`)
      return realpathSync(envBlood)
    }
    const found = findInPath(envBlood)
    if (!found) {
      throw new Error(`BLOOD="${envBlood}" was not found as an executable in PATH.`)
    }
    return realpathSync(found)
  }

  const candidates = [
    findInPath('blood'),
    join(homedir(), '.blood', 'bin', 'blood'),
    join(homedir(), '.blood', 'toolchains', `v${toolchainVersion}`, 'blood'),
  ]
  for (const candidate of candidates) {
    if (candidate && existsSync(candidate)) {
      return realpathSync(candidate)
    }
  }
  throw new Error(
    `Could not locate blood compiler (toolchain ${toolchainVersion}). Set BLOOD=/path/to/blood.`,
  )
}

function locateBloodHome(bloodBin) {
  const required = ['LICENSE', 'THIRD-PARTY-NOTICES.md', 'UNICODE-LICENSE.txt']
  const hasAll = (dir) => dir && required.every((f) => existsSync(join(dir, f)))
  if (process.env.BLOOD_HOME) {
    if (!hasAll(process.env.BLOOD_HOME)) {
      throw new Error(
        `BLOOD_HOME="${process.env.BLOOD_HOME}" is missing one of: ${required.join(', ')}`,
      )
    }
    return process.env.BLOOD_HOME
  }
  const binDir = dirname(bloodBin)
  const candidates = [
    binDir,
    resolve(binDir, '..'),
    join(homedir(), '.blood', 'toolchains', `v${toolchainVersion}`),
  ]
  for (const dir of candidates) {
    if (hasAll(dir)) {
      return dir
    }
  }
  throw new Error(
    `Could not locate Blood ${required.join(', ')} near ${bloodBin}. Set BLOOD_HOME.`,
  )
}

function locateClangDir(excludedDir) {
  const clangPath = findInPath('clang')
  if (!clangPath) {
    throw new Error('System clang is required for the relocated `jam build` smoke test.')
  }
  const realClangDir = dirname(realpathSync(clangPath))
  const rawClangDir = dirname(clangPath)
  const resolvedExcluded = realpathSync(excludedDir)
  // Avoid leaking the Blood toolchain directory into the smoke test PATH.
  if (realClangDir === resolvedExcluded || rawClangDir === resolvedExcluded) {
    throw new Error('Resolved clang directory unexpectedly matches Blood toolchain directory.')
  }
  return rawClangDir
}

function getEphemeralPort() {
  return new Promise((resolvePort, reject) => {
    const srv = net.createServer()
    srv.unref()
    srv.on('error', reject)
    srv.listen(0, '127.0.0.1', () => {
      const addr = srv.address()
      const port = typeof addr === 'object' && addr ? addr.port : 0
      srv.close(() => resolvePort(port))
    })
  })
}

function httpGet(port, path, headers = {}) {
  return new Promise((resolveResp, reject) => {
    const req = http.get(
      { host: '127.0.0.1', port, path, headers, timeout: 1000 },
      (res) => {
        const chunks = []
        res.on('data', (chunk) => chunks.push(chunk))
        res.on('end', () => {
          resolveResp({
            status: res.statusCode ?? 0,
            headers: res.headers,
            body: Buffer.concat(chunks).toString('utf8'),
          })
        })
      },
    )
    req.on('error', reject)
    req.on('timeout', () => {
      req.destroy(new Error(`HTTP timeout for ${path}`))
    })
  })
}

async function stopChild(child) {
  if (!child || child.exitCode !== null || child.signalCode !== null) {
    return
  }
  await new Promise((resolveStop) => {
    const timer = setTimeout(() => {
      if (child.exitCode === null && child.signalCode === null) {
        child.kill('SIGKILL')
      }
    }, 3000)
    timer.unref?.()
    child.once('exit', () => {
      clearTimeout(timer)
      resolveStop()
    })
    child.kill('SIGTERM')
  })
}

const tool = locateBlood()
const bloodHome = locateBloodHome(tool)
const clangDir = locateClangDir(dirname(tool))

const stageIdx = process.argv.indexOf('--stage')
let stagePath = null
if (stageIdx !== -1) {
  const stageArg = process.argv[stageIdx + 1]
  assert.ok(stageArg && !stageArg.startsWith('-'), 'Missing path argument for --stage')
  stagePath = resolve(stageArg)
}

const name = `jam-${version}-${target}`
const dist = resolve('.cache/dist')
mkdirSync(dist, { recursive: true })
const temp = mkdtempSync(join(dist, '.build-'))
const testDir = mkdtempSync(join(tmpdir(), 'jam-install-'))
const root = join(temp, name)
const bin = join(root, 'bin', 'jam')
const buildOptions = { timeout: 600000, maxBuffer: 64 * 1024 * 1024 }
const smokeOptions = { timeout: 60000, maxBuffer: 128 * 1024 * 1024 }
const files = ['bin/jam']

function put(file, bytes) {
  const path = join(root, file)
  mkdirSync(dirname(path), { recursive: true })
  writeFileSync(path, bytes)
  files.push(file)
}

function shouldCopySource(src) {
  const base = basename(src)
  if (base === '.blood' || base === '.cache' || base === '.DS_Store') return false
  if (base.endsWith('.o') || base.endsWith('.a') || base.endsWith('.jam') || base.endsWith('.ll')) return false
  if (base.endsWith('.dylib') || base.endsWith('.so')) return false
  return true
}

async function smoke() {
  const checkout = join(testDir, name)
  const executable = join(checkout, 'bin', 'jam')
  const binDir = dirname(executable)
  const cwd = join(testDir, 'app')
  mkdirSync(cwd, { recursive: true })

  const baseEnv = {
    HOME: testDir,
    TMPDIR: testDir,
    ...(process.env.DEVELOPER_DIR ? { DEVELOPER_DIR: process.env.DEVELOPER_DIR } : {}),
    ...(process.env.SDKROOT ? { SDKROOT: process.env.SDKROOT } : {}),
  }

  function run(args, { expected = 0, envPath = '', viaPath = false } = {}) {
    const env = { ...baseEnv, PATH: envPath }
    const result = spawnSync(viaPath ? 'jam' : executable, args, {
      ...smokeOptions,
      cwd,
      env,
      encoding: 'utf8',
    })
    assert.ifError(result.error)
    assert.equal(result.status, expected, result.stderr || result.stdout)
    return result
  }

  assert.equal(run(['--version']).stdout.trim(), `jam ${version}`)
  assert.equal(run(['--version'], { envPath: binDir, viaPath: true }).stdout.trim(), `jam ${version}`)
  assert.match(run(['--help']).stdout, /usage:\s*jam/)

  const workerPath = join(cwd, 'worker.ts')
  writeFileSync(
    workerPath,
    [
      'export default {',
      '  async fetch(req: Request): Promise<Response> {',
      '    if (req.url === "/health") {',
      '      return new Response("ok", { status: 200 });',
      '    }',
      '    return new Response("hello from relocated jam: " + req.url, { status: 200 });',
      '  },',
      '};',
      '',
    ].join('\n'),
  )

  const resolvedBloodDir = realpathSync(dirname(tool))
  const buildPathEntries = [binDir, clangDir]
  for (const sysDir of ['/usr/bin', '/bin']) {
    if (existsSync(sysDir) && realpathSync(sysDir) !== resolvedBloodDir && !buildPathEntries.includes(sysDir)) {
      buildPathEntries.push(sysDir)
    }
  }
  const buildResult = run(['build', 'worker.ts', '-o', 'worker.jam'], {
    envPath: buildPathEntries.join(delimiter),
    viaPath: true,
  })
  assert.match(buildResult.stdout, /built worker\.jam/)
  assert.ok(existsSync(join(cwd, 'worker.jam')), 'expected worker.jam output')

  const port = await getEphemeralPort()
  const server = spawn('jam', ['serve', 'worker.jam', '--port', String(port)], {
    cwd,
    env: { ...baseEnv, PATH: binDir },
    stdio: ['ignore', 'ignore', 'pipe'],
  })
  let stderr = ''
  server.stderr.on('data', (chunk) => {
    stderr += chunk.toString('utf8')
  })

  try {
    const deadline = Date.now() + 8000
    let health = null
    while (Date.now() < deadline) {
      if (server.exitCode !== null) {
        throw new Error(`relocated jam serve exited early (${server.exitCode}): ${stderr}`)
      }
      try {
        health = await httpGet(port, '/health')
        break
      } catch {
        await new Promise((r) => setTimeout(r, 25))
      }
    }
    assert.ok(health, `relocated jam serve on port ${port} did not respond in time: ${stderr}`)
    assert.equal(health.status, 200)
    assert.equal(health.body, 'ok')

    const smokeResp = await httpGet(port, '/smoke')
    assert.equal(smokeResp.status, 200)
    assert.ok(smokeResp.body.includes('/smoke'), `unexpected body: ${smokeResp.body}`)
    assert.ok(smokeResp.headers.date, 'expected RFC 7231 Date header on response')
  } finally {
    await stopChild(server)
  }

  // Multi-tenant jam.json smoke test with zero clang in PATH (precompiled .jam).
  const cfgPort = await getEphemeralPort()
  writeFileSync(
    join(cwd, 'jam.json'),
    [
      '{',
      '  // Multi-tenant JSONC smoke config',
      `  "port": ${cfgPort},`,
      '  "max_cpu": "100ms",',
      '  "workers": {',
      '    "api": {',
      '      "main": "worker.jam",',
      '      "routes": [{ "host": "api.local", "path_prefix": "/v1", "strip_prefix": true }],',
      '    },',
      '  },',
      '}',
      '',
    ].join('\n'),
  )
  const cfgServer = spawn('jam', ['serve'], {
    cwd,
    env: { ...baseEnv, PATH: binDir },
    stdio: ['ignore', 'ignore', 'pipe'],
  })
  let cfgStderr = ''
  cfgServer.stderr.on('data', (chunk) => {
    cfgStderr += chunk.toString('utf8')
  })
  try {
    const deadline = Date.now() + 8000
    let routed = null
    while (Date.now() < deadline) {
      if (cfgServer.exitCode !== null) {
        throw new Error(`relocated jam serve (jam.json) exited early (${cfgServer.exitCode}): ${cfgStderr}`)
      }
      try {
        routed = await httpGet(cfgPort, '/v1/health', { Host: 'api.local' })
        break
      } catch {
        await new Promise((r) => setTimeout(r, 25))
      }
    }
    assert.ok(routed, `relocated jam serve (jam.json) did not respond in time: ${cfgStderr}`)
    assert.equal(routed.status, 200)
    assert.equal(routed.body, 'ok')
    assert.ok(routed.headers.date, 'expected Date header from jam.json server')

    const miss = await httpGet(cfgPort, '/', { Host: 'unknown.local' })
    assert.equal(miss.status, 404)
  } finally {
    await stopChild(cfgServer)
  }

  console.log('Relocated jam binary passed version, help, PATH lookup, build, single-worker, and jam.json serve smoke tests.')
}

async function main() {
  try {
    mkdirSync(dirname(bin), { recursive: true })

    // Build from a clean release-only workspace copy so tools/* and local caches
    // never influence object ordering or leak into the packaged binary.
    const buildDir = join(temp, 'source')
    mkdirSync(join(buildDir, 'packages'), { recursive: true })
    const releaseWorkspace = [
      'Workspace {',
      `    toolchain: "${toolchainVersion}"`,
      '    members: [',
      ...RELEASE_PACKAGES.map((pkg) => `        "packages/${pkg}",`),
      '    ]',
      '}',
      '',
    ].join('\n')
    writeFileSync(join(buildDir, 'workspace.blood'), releaseWorkspace)
    if (existsSync('package.lock')) {
      copyFileSync('package.lock', join(buildDir, 'package.lock'))
    }
    for (const pkg of RELEASE_PACKAGES) {
      cpSync(join('packages', pkg), join(buildDir, 'packages', pkg), {
        recursive: true,
        filter: shouldCopySource,
      })
    }

    const buildEnv = { ...process.env }
    if (process.platform === 'darwin') {
      let opensslPrefix = ''
      try {
        opensslPrefix = execFileSync('brew', ['--prefix', 'openssl@3'], { encoding: 'utf8' }).trim()
      } catch {
        // Fallback to standard Homebrew prefixes.
      }
      if (!opensslPrefix || !existsSync(join(opensslPrefix, 'lib', 'libcrypto.a'))) {
        for (const cand of ['/opt/homebrew/opt/openssl@3', '/usr/local/opt/openssl@3']) {
          if (existsSync(join(cand, 'lib', 'libcrypto.a'))) {
            opensslPrefix = cand
            break
          }
        }
      }
      assert.ok(
        opensslPrefix && existsSync(join(opensslPrefix, 'lib', 'libcrypto.a')),
        'Could not locate OpenSSL 3 static libcrypto.a on macOS. Install via `brew install openssl@3`.',
      )
      const staticLibDir = join(temp, 'openssl-static-lib')
      mkdirSync(staticLibDir, { recursive: true })
      symlinkSync(join(opensslPrefix, 'lib', 'libcrypto.a'), join(staticLibDir, 'libcrypto.a'))
      const incDir = join(opensslPrefix, 'include')
      const ccWrap = join(temp, 'blood-cc-static.sh')
      const ldWrap = join(temp, 'blood-ld-static.sh')
      const q = (s) => `'${s.replaceAll("'", "'\\''")}'`
      writeFileSync(
        ccWrap,
        [
          '#!/usr/bin/env bash',
          'set -euo pipefail',
          'REAL_CLANG="/usr/bin/clang"',
          'if [ ! -x "$REAL_CLANG" ]; then REAL_CLANG="$(command -v clang)"; fi',
          'HAS_C=0; HAS_LC=0',
          'for a in "$@"; do',
          '  if [ "$a" = "-c" ]; then HAS_C=1; elif [ "$a" = "-lcrypto" ]; then HAS_LC=1; fi',
          'done',
          'EXTRA=()',
          `if [ "$HAS_C" = "1" ]; then EXTRA+=("-isystem" ${q(incDir)}); fi`,
          `if [ "$HAS_LC" = "1" ]; then EXTRA+=("-L"${q(staticLibDir)}); fi`,
          'if [ "${#EXTRA[@]}" -gt 0 ]; then exec "$REAL_CLANG" "${EXTRA[@]}" "$@"; fi',
          'exec "$REAL_CLANG" "$@"',
          '',
        ].join('\n'),
      )
      writeFileSync(
        ldWrap,
        [
          '#!/usr/bin/env bash',
          'set -euo pipefail',
          'HAS_LC=0',
          'for a in "$@"; do if [ "$a" = "-lcrypto" ]; then HAS_LC=1; break; fi; done',
          `if [ "$HAS_LC" = "1" ]; then exec /usr/bin/ld "-L"${q(staticLibDir)} "$@"; fi`,
          'exec /usr/bin/ld "$@"',
          '',
        ].join('\n'),
      )
      chmodSync(ccWrap, 0o755)
      chmodSync(ldWrap, 0o755)
      delete buildEnv.CPATH
      delete buildEnv.LIBRARY_PATH
      buildEnv.BLOOD_CC = ccWrap
      buildEnv.BLOOD_LD = ldWrap
    }

    execFileSync(
      tool,
      ['build', '--release', '--lto', 'thin', '--opt', '3', 'jam.main', '-o', bin],
      { ...buildOptions, cwd: buildDir, env: buildEnv, stdio: 'inherit' },
    )

    if (process.platform === 'darwin') {
      const otoolOut = execFileSync('otool', ['-L', bin], { encoding: 'utf8' })
      for (const line of otoolOut.split('\n').slice(1)) {
        const trimmed = line.trim()
        if (!trimmed) continue
        if (trimmed.includes('/opt/homebrew/') || trimmed.includes('/usr/local/')) {
          throw new Error(`Packaged macOS binary links non-system library: ${trimmed}`)
        }
      }
    }

    put('share/doc/jam/LICENSE', readFileSync('LICENSE'))
    put('share/doc/jam/README.md', readFileSync('README.md'))
    put('share/doc/jam/THIRD-PARTY-NOTICES.md', readFileSync('THIRD-PARTY-NOTICES.md'))
    put('share/doc/jam/ROADMAP.md', readFileSync('ROADMAP.md'))
    put('share/doc/jam/blood/LICENSE', readFileSync(join(bloodHome, 'LICENSE')))
    put(
      'share/doc/jam/blood/THIRD-PARTY-NOTICES.md',
      readFileSync(join(bloodHome, 'THIRD-PARTY-NOTICES.md')),
    )
    put(
      'share/doc/jam/blood/UNICODE-LICENSE.txt',
      readFileSync(join(bloodHome, 'UNICODE-LICENSE.txt')),
    )
    put(
      'share/doc/jam/quickjs-ng/LICENSE',
      readFileSync('packages/runtime/vendor/quickjs-ng/LICENSE'),
    )

    for (const file of files) {
      chmodSync(join(root, file), file === 'bin/jam' ? 0o755 : 0o644)
      utimesSync(join(root, file), 0, 0)
    }

    const bsd = execFileSync('tar', ['--version'], { encoding: 'utf8' }).includes('bsdtar')
    const tarFlags = bsd
      ? ['--no-xattrs', '--no-mac-metadata', '--uid', '0', '--gid', '0', '--uname', 'root', '--gname', 'root']
      : ['--owner=0', '--group=0', '--numeric-owner']
    const tar = execFileSync(
      'tar',
      ['--format', 'ustar', ...tarFlags, '-cf', '-', ...files.sort().map((f) => `${name}/${f}`)],
      { ...smokeOptions, cwd: temp, env: { ...process.env, COPYFILE_DISABLE: '1' } },
    )
    const archive = `${name}.tar.gz`
    const bytes = gzipSync(tar, { level: 9 })
    writeFileSync(join(temp, archive), bytes)
    execFileSync('tar', ['-xzf', join(temp, archive), '-C', testDir], smokeOptions)
    assert.deepEqual(readdirSync(testDir), [name])

    await smoke()

    if (stagePath) {
      mkdirSync(dirname(stagePath), { recursive: true })
      const stageTmp = `${stagePath}.tmp-${process.pid}`
      copyFileSync(join(testDir, name, 'bin', 'jam'), stageTmp)
      chmodSync(stageTmp, 0o755)
      renameSync(stageTmp, stagePath)
    }

    const digest = createHash('sha256').update(bytes).digest('hex')
    writeFileSync(join(temp, `${archive}.sha256`), `${digest}  ${archive}\n`)
    for (const file of [archive, `${archive}.sha256`]) {
      renameSync(join(temp, file), join(dist, file))
    }
    console.log(digest, join(dist, archive))
  } finally {
    rmSync(temp, { recursive: true, force: true })
    rmSync(testDir, { recursive: true, force: true })
  }
}

main().catch((error) => {
  console.error(error instanceof Error ? error.stack || error.message : String(error))
  process.exit(1)
})
