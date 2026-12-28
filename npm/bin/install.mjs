#!/usr/bin/env node
// Downloads and SHA-256 verifies the platform-specific jam release archive.
import { execFileSync } from 'node:child_process'
import { createHash } from 'node:crypto'
import {
  accessSync,
  chmodSync,
  constants as fsConstants,
  existsSync,
  lstatSync,
  mkdirSync,
  mkdtempSync,
  readFileSync,
  realpathSync,
  renameSync,
  rmSync,
  writeFileSync,
} from 'node:fs'
import { homedir, tmpdir } from 'node:os'
import { dirname, isAbsolute, join, resolve, sep } from 'node:path'
import { fileURLToPath, pathToFileURL } from 'node:url'

const SUPPORTED_TARGETS = new Set(['darwin-arm64', 'linux-x64', 'linux-arm64'])
const BASELINE_VERSIONS = new Set(['0.0.0', '0.11.1'])
const SEMVER_RE = /^\d+\.\d+\.\d+$/
const REPO_RE = /^[A-Za-z0-9_.-]+\/[A-Za-z0-9_.-]+$/
const FETCH_TIMEOUT_MS = 30_000
const MAX_ARCHIVE_BYTES = 128 * 1024 * 1024
const MAX_CHECKSUMS_BYTES = 1 * 1024 * 1024
const MAX_REDIRECTS = 5

export function getPackageRoot() {
  return resolve(dirname(fileURLToPath(import.meta.url)), '..')
}

export function getPackageVersion(pkgRoot = getPackageRoot()) {
  const pkg = JSON.parse(readFileSync(join(pkgRoot, 'package.json'), 'utf8'))
  if (typeof pkg.version !== 'string' || !SEMVER_RE.test(pkg.version)) {
    throw new Error(`Invalid package version "${pkg.version}" in ${join(pkgRoot, 'package.json')}`)
  }
  return pkg.version
}

export function getPlatformTarget(platform = process.platform, arch = process.arch) {
  const target = `${platform}-${arch}`
  if (!SUPPORTED_TARGETS.has(target)) {
    throw new Error(
      `Unsupported platform "${target}". Prebuilt jam binaries are available for: ${[...SUPPORTED_TARGETS].join(', ')}.`,
    )
  }
  return target
}

function getUserCacheRoot() {
  if (process.env.JAM_CACHE_DIR) {
    return resolve(process.env.JAM_CACHE_DIR)
  }
  if (process.platform === 'darwin') {
    return join(homedir(), 'Library', 'Caches', 'jam')
  }
  const xdg = process.env.XDG_CACHE_HOME
  if (xdg && isAbsolute(xdg)) {
    return join(xdg, 'jam')
  }
  return join(homedir(), '.cache', 'jam')
}

function getTmpCacheRoot() {
  const uid = typeof process.getuid === 'function' ? process.getuid() : 'user'
  return join(tmpdir(), `jam-cache-${uid}`)
}

function isOwnedSafeDir(dir) {
  try {
    const st = lstatSync(dir)
    if (!st.isDirectory()) return false
    if (typeof process.getuid === 'function' && st.uid !== process.getuid()) {
      return false
    }
    if ((st.mode & 0o022) !== 0) {
      return false
    }
    return true
  } catch {
    return false
  }
}

function isWritableDir(dir, { privateMode = false } = {}) {
  try {
    if (!existsSync(dir)) {
      mkdirSync(dir, { recursive: true, ...(privateMode ? { mode: 0o700 } : {}) })
      if (privateMode) chmodSync(dir, 0o700)
    }
    if (privateMode && !isOwnedSafeDir(dir)) {
      return false
    }
    accessSync(dir, fsConstants.W_OK)
    return true
  } catch {
    return false
  }
}

function isExecutableRegularFile(filePath, { checkOwner = false } = {}) {
  try {
    const st = lstatSync(filePath)
    if (!st.isFile()) return false
    if (checkOwner) {
      if (typeof process.getuid === 'function' && st.uid !== process.getuid()) {
        return false
      }
      if ((st.mode & 0o022) !== 0) {
        return false
      }
    }
    accessSync(filePath, fsConstants.X_OK)
    return true
  } catch {
    return false
  }
}

export function getCandidateBinaryPaths(version, target, pkgRoot = getPackageRoot()) {
  if (!SEMVER_RE.test(version)) {
    throw new Error(`Invalid semver version "${version}"`)
  }
  if (!SUPPORTED_TARGETS.has(target)) {
    throw new Error(`Unsupported platform target "${target}"`)
  }
  const dirName = `jam-${version}-${target}`
  return [
    join(pkgRoot, 'vendor', dirName, 'bin', 'jam'),
    join(getUserCacheRoot(), dirName, 'bin', 'jam'),
    join(getTmpCacheRoot(), dirName, 'bin', 'jam'),
  ]
}

export function findInstalledBinary(version, target, pkgRoot = getPackageRoot()) {
  const candidates = getCandidateBinaryPaths(version, target, pkgRoot)
  const tmpCacheRoot = getTmpCacheRoot()
  for (const candidate of candidates) {
    const inTmpCache = candidate.startsWith(tmpCacheRoot + sep)
    if (inTmpCache && !isOwnedSafeDir(tmpCacheRoot)) {
      continue
    }
    if (isExecutableRegularFile(candidate, { checkOwner: inTmpCache })) {
      return candidate
    }
  }
  return null
}

function resolveInstallParentDir(pkgRoot) {
  const vendorDir = join(pkgRoot, 'vendor')
  if (isWritableDir(vendorDir)) {
    return vendorDir
  }
  const cacheDir = getUserCacheRoot()
  if (isWritableDir(cacheDir)) {
    return cacheDir
  }
  const tmpCacheDir = getTmpCacheRoot()
  if (!isWritableDir(tmpCacheDir, { privateMode: true })) {
    throw new Error(`No safe writable cache directory available (refused ${tmpCacheDir}). Set JAM_CACHE_DIR.`)
  }
  return tmpCacheDir
}

function parseExpectedSha256(checksumsText, archiveName) {
  let found = null
  for (const rawLine of checksumsText.split(/\r?\n/)) {
    const line = rawLine.trim()
    if (!line) continue
    const match = line.match(/^([0-9a-fA-F]{64})\s+\*?(.+)$/)
    if (match && match[2].trim() === archiveName) {
      const digest = match[1].toLowerCase()
      if (found !== null && found !== digest) {
        throw new Error(`Conflicting SHA-256 entries for ${archiveName} in SHA256SUMS.txt`)
      }
      found = digest
    }
  }
  if (found === null) {
    throw new Error(`Checksum for ${archiveName} not found in SHA256SUMS.txt`)
  }
  return found
}

function validateDownloadUrl(rawUrl, allowInsecureHttp) {
  let parsed
  try {
    parsed = new URL(rawUrl)
  } catch {
    throw new Error(`Invalid download URL: "${rawUrl}"`)
  }
  if (parsed.protocol === 'https:') {
    return parsed
  }
  if (parsed.protocol === 'http:' && allowInsecureHttp) {
    return parsed
  }
  throw new Error(
    `Refusing non-HTTPS download URL "${rawUrl}". Set JAM_ALLOW_INSECURE_HTTP=1 only for local testing.`,
  )
}

async function readResponseWithLimit(response, maxBytes, url) {
  const contentLength = response.headers.get('content-length')
  if (contentLength && Number(contentLength) > maxBytes) {
    throw new Error(`Download ${url} exceeds maximum allowed size (${maxBytes} bytes)`)
  }
  if (!response.body) {
    return Buffer.alloc(0)
  }
  const reader = response.body.getReader()
  const chunks = []
  let total = 0
  try {
    while (true) {
      const { done, value } = await reader.read()
      if (done) break
      total += value.byteLength
      if (total > maxBytes) {
        throw new Error(`Download ${url} exceeds maximum allowed size (${maxBytes} bytes)`)
      }
      chunks.push(Buffer.from(value))
    }
  } finally {
    await reader.cancel().catch(() => {})
  }
  return Buffer.concat(chunks, total)
}

async function fetchBuffer(rawUrl, { maxBytes, allowInsecureHttp }) {
  let currentUrl = validateDownloadUrl(rawUrl, allowInsecureHttp)
  let sawHttps = currentUrl.protocol === 'https:'

  for (let hop = 0; hop <= MAX_REDIRECTS; hop++) {
    const response = await fetch(currentUrl.toString(), {
      redirect: 'manual',
      headers: { 'User-Agent': 'jam-installer' },
      signal: AbortSignal.timeout(FETCH_TIMEOUT_MS),
    })

    if (response.status >= 300 && response.status < 400) {
      const location = response.headers.get('location')
      if (!location) {
        throw new Error(`Redirect response (${response.status}) missing Location header for ${currentUrl}`)
      }
      const nextUrl = new URL(location, currentUrl)
      if (sawHttps && nextUrl.protocol !== 'https:') {
        throw new Error(`Refusing insecure HTTPS-to-${nextUrl.protocol} redirect from ${currentUrl} to ${nextUrl}`)
      }
      currentUrl = validateDownloadUrl(nextUrl.toString(), allowInsecureHttp)
      sawHttps = sawHttps || currentUrl.protocol === 'https:'
      continue
    }

    if (!response.ok) {
      throw new Error(`Failed to download ${currentUrl}: HTTP ${response.status} ${response.statusText}`)
    }
    return readResponseWithLimit(response, maxBytes, currentUrl.toString())
  }

  throw new Error(`Too many redirects while downloading ${rawUrl}`)
}

function validateTarArchive(archivePath, dirName) {
  const namesOut = execFileSync('tar', ['-tzf', archivePath], {
    encoding: 'utf8',
    maxBuffer: 16 * 1024 * 1024,
  })
  const entries = namesOut.split(/\r?\n/).filter((line) => line.length > 0)
  if (entries.length === 0) {
    throw new Error(`Archive ${archivePath} is empty`)
  }
  for (const entry of entries) {
    if (entry.startsWith('/') || entry.includes('\\')) {
      throw new Error(`Unsafe path in archive: "${entry}"`)
    }
    const normalized = entry.replace(/\/+$/, '')
    const parts = normalized.split('/')
    if (parts.some((p) => p === '..' || p === '' || p === '.')) {
      throw new Error(`Unsafe path segment in archive: "${entry}"`)
    }
    if (parts[0] !== dirName) {
      throw new Error(`Unexpected top-level entry in archive: "${entry}" (expected "${dirName}/...")`)
    }
  }

  const verboseOut = execFileSync('tar', ['-tvzf', archivePath], {
    encoding: 'utf8',
    maxBuffer: 16 * 1024 * 1024,
  })
  for (const rawLine of verboseOut.split(/\r?\n/)) {
    if (!rawLine.trim()) continue
    const typeChar = rawLine[0]
    if (typeChar !== '-' && typeChar !== 'd') {
      throw new Error(`Refusing non-regular entry in archive: "${rawLine}"`)
    }
  }
}

export async function ensureBinary({
  version = getPackageVersion(),
  pkgRoot = getPackageRoot(),
  silent = false,
} = {}) {
  if (!SEMVER_RE.test(version)) {
    throw new Error(`Invalid semver version "${version}"`)
  }
  const target = getPlatformTarget()
  const existing = findInstalledBinary(version, target, pkgRoot)
  if (existing) {
    return existing
  }

  const customBaseUrl = process.env.JAM_DOWNLOAD_BASE_URL
  if (!customBaseUrl && BASELINE_VERSIONS.has(version)) {
    throw new Error(
      `jam ${version} is an unreleased baseline version; prebuilt release binaries are not published for it.`,
    )
  }

  const repo = process.env.JAM_REPO || 'mjackson/jam'
  if (!REPO_RE.test(repo)) {
    throw new Error(`Invalid JAM_REPO "${repo}" (expected "owner/repo")`)
  }

  const allowInsecureHttp = process.env.JAM_ALLOW_INSECURE_HTTP === '1'
  const baseUrl = (
    customBaseUrl || `https://github.com/${repo}/releases/download/v${version}`
  ).replace(/\/+$/, '')

  const dirName = `jam-${version}-${target}`
  const archiveName = `${dirName}.tar.gz`
  const archiveUrl = `${baseUrl}/${archiveName}`
  const sumsUrl = `${baseUrl}/SHA256SUMS.txt`

  validateDownloadUrl(archiveUrl, allowInsecureHttp)
  validateDownloadUrl(sumsUrl, allowInsecureHttp)

  if (!silent) {
    process.stderr.write(`Downloading ${archiveName}...\n`)
  }

  const [archiveBytes, sumsBytes] = await Promise.all([
    fetchBuffer(archiveUrl, { maxBytes: MAX_ARCHIVE_BYTES, allowInsecureHttp }),
    fetchBuffer(sumsUrl, { maxBytes: MAX_CHECKSUMS_BYTES, allowInsecureHttp }),
  ])

  const expectedHash = parseExpectedSha256(sumsBytes.toString('utf8'), archiveName)
  const actualHash = createHash('sha256').update(archiveBytes).digest('hex')
  if (actualHash !== expectedHash) {
    throw new Error(
      `SHA-256 mismatch for ${archiveName}: expected ${expectedHash}, got ${actualHash}`,
    )
  }

  const installParent = resolveInstallParentDir(pkgRoot)
  const finalDir = join(installParent, dirName)
  const finalBin = join(finalDir, 'bin', 'jam')
  const workDir = mkdtempSync(join(installParent, '.jam-extract-'))

  try {
    const archivePath = join(workDir, archiveName)
    writeFileSync(archivePath, archiveBytes)

    validateTarArchive(archivePath, dirName)

    const extractDir = join(workDir, 'out')
    mkdirSync(extractDir, { recursive: true })
    execFileSync(
      'tar',
      ['--no-same-owner', '--no-same-permissions', '-xzf', archivePath, '-C', extractDir],
      { stdio: 'pipe' },
    )

    const stagedDir = join(extractDir, dirName)
    const stagedBinDir = join(stagedDir, 'bin')
    const stagedBin = join(stagedBinDir, 'jam')
    if (
      !lstatSync(stagedDir).isDirectory() ||
      !lstatSync(stagedBinDir).isDirectory() ||
      !lstatSync(stagedBin).isFile()
    ) {
      throw new Error(`Downloaded archive ${archiveName} did not contain regular file ${dirName}/bin/jam`)
    }
    const realExtractRoot = realpathSync(extractDir)
    const realStagedBin = realpathSync(stagedBin)
    if (!realStagedBin.startsWith(realExtractRoot + sep)) {
      throw new Error(`Extracted binary escaped extraction root: ${realStagedBin}`)
    }
    chmodSync(stagedBin, 0o755)

    if (!isExecutableRegularFile(finalBin)) {
      try {
        renameSync(stagedDir, finalDir)
      } catch (error) {
        if (error && (error.code === 'ENOTEMPTY' || error.code === 'EEXIST')) {
          if (!isExecutableRegularFile(finalBin)) {
            rmSync(finalDir, { recursive: true, force: true })
            renameSync(stagedDir, finalDir)
          }
        } else if (!isExecutableRegularFile(finalBin)) {
          throw error
        }
      }
    }
  } finally {
    rmSync(workDir, { recursive: true, force: true })
  }

  return finalBin
}

async function runPostinstall() {
  if (process.env.JAM_SKIP_DOWNLOAD === '1') {
    return
  }

  const version = getPackageVersion()
  if (BASELINE_VERSIONS.has(version)) {
    return
  }

  await ensureBinary({ version })
}

const isMain = process.argv[1] && import.meta.url === pathToFileURL(resolve(process.argv[1])).href
if (isMain) {
  runPostinstall().catch((error) => {
    console.error(`jam: ${error instanceof Error ? error.message : String(error)}`)
    process.exit(1)
  })
}
