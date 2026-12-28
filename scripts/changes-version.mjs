#!/usr/bin/env node
// Bumps versions in npm/package.json, packages/*/package.blood, and
// packages/cli/src/version.blood, updates CHANGELOG.md, removes consumed
// `.changes/*.md` files, and creates a release commit.
//
// Usage:
//   node scripts/changes-version.mjs [--no-commit]
import { execFileSync } from 'node:child_process'
import { existsSync } from 'node:fs'
import {
  deleteChangeFiles,
  formatValidationErrors,
  generateChangelogSection,
  generateCommitMessage,
  PACKAGE_BLOOD_PATHS,
  parseChangeFiles,
  updateChangelog,
  updatePackageBloodVersions,
  updatePackageJsonVersion,
  updateSourceVersion,
  VERSION_BLOOD_PATH,
} from './lib/changes.mjs'

const skipCommit = process.argv.includes('--no-commit')

const result = parseChangeFiles()

if (!result.valid) {
  console.error('Change file validation failed:\n')
  console.error(formatValidationErrors(result.errors))
  process.exit(1)
}

if (!result.release) {
  console.log('No pending change files to version.')
  process.exit(0)
}

const { release } = result
console.log(`Preparing ${release.packageName} ${release.currentVersion} -> ${release.nextVersion}`)

const changelogSection = generateChangelogSection(release)
updatePackageJsonVersion(release.nextVersion)
console.log(`  - Updated npm/package.json to ${release.nextVersion}`)

updatePackageBloodVersions(release.nextVersion)
console.log(`  - Updated ${PACKAGE_BLOOD_PATHS.join(', ')} to ${release.nextVersion}`)

updateSourceVersion(release.nextVersion)
console.log(`  - Updated ${VERSION_BLOOD_PATH} to ${release.nextVersion}`)

updateChangelog(changelogSection)
console.log('  - Updated CHANGELOG.md')

const removed = deleteChangeFiles()
console.log(`  - Deleted ${removed} change file${removed === 1 ? '' : 's'}`)

if (skipCommit) {
  console.log('\nSkipped git commit (--no-commit).')
  process.exit(0)
}

const commitMessage = generateCommitMessage(release)
const pathsToStage = ['npm/package.json', ...PACKAGE_BLOOD_PATHS, VERSION_BLOOD_PATH, 'CHANGELOG.md']
const trackedChanges = execFileSync('git', ['ls-files', '.changes'], { encoding: 'utf8' }).trim()
if (existsSync('.changes') || trackedChanges.length > 0) {
  pathsToStage.push('.changes')
}
execFileSync('git', ['add', '-A', '--', ...pathsToStage], {
  stdio: 'inherit',
})
execFileSync('git', ['commit', '-m', commitMessage], { stdio: 'inherit' })
console.log(`\nCommitted release v${release.nextVersion}.`)
