#!/usr/bin/env node
// Previews the next version and CHANGELOG.md section from `.changes/`.
import {
  formatValidationErrors,
  generateChangelogSection,
  parseChangeFiles,
} from './lib/changes.mjs'

const result = parseChangeFiles()

if (!result.valid) {
  console.error('Change file validation failed:\n')
  console.error(formatValidationErrors(result.errors))
  process.exit(1)
}

if (!result.release) {
  console.log('No pending change files to release.')
  process.exit(0)
}

const { release } = result
console.log(`Next release: ${release.packageName} ${release.currentVersion} -> ${release.nextVersion} (${release.bump})\n`)
console.log('─'.repeat(60))
console.log(generateChangelogSection(release).trimEnd())
console.log('─'.repeat(60))
