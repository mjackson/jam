#!/usr/bin/env node
// Validates change files in `.changes/`.
import { formatValidationErrors, parseChangeFiles } from './lib/changes.mjs'

const result = parseChangeFiles()

if (!result.valid) {
  console.error('Change file validation failed:\n')
  console.error(formatValidationErrors(result.errors))
  process.exit(1)
}

if (!result.release) {
  console.log('No pending change files found.')
  process.exit(0)
}

const { release } = result
console.log(
  `Valid: ${release.changes.length} change file${release.changes.length === 1 ? '' : 's'} (${release.currentVersion} -> ${release.nextVersion})`,
)
