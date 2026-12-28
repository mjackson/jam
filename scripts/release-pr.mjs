#!/usr/bin/env node
// Opens or updates the release PR (`release-pr/main` -> `main`).
//
// Usage:
//   node scripts/release-pr.mjs [--preview]
//
// Environment:
//   GITHUB_TOKEN - Required unless `--preview` is passed.
import { execFileSync } from 'node:child_process'
import {
  formatValidationErrors,
  generateCommitMessage,
  generatePrBody,
  generatePrTitle,
  parseChangeFiles,
} from './lib/changes.mjs'
import { closePr, createPr, findOpenPr, updatePr } from './lib/github.mjs'

const preview = process.argv.includes('--preview')
const baseBranch = 'main'
const prBranch = 'release-pr/main'

function run(cmd, args) {
  console.log(`$ ${cmd} ${args.join(' ')}`)
  execFileSync(cmd, args, { stdio: 'inherit' })
}

async function main() {
  if (preview) {
    console.log('PREVIEW MODE\n')
  }

  const result = parseChangeFiles()
  if (!result.valid) {
    console.error('Change file validation failed:\n')
    console.error(formatValidationErrors(result.errors))
    process.exit(1)
  }

  const { release } = result
  if (!release) {
    console.log('No pending changes to release.')
    if (!preview && process.env.GITHUB_TOKEN) {
      const existingPr = await findOpenPr(prBranch, baseBranch)
      if (existingPr) {
        console.log(`Closing stale release PR #${existingPr.number}...`)
        await closePr(
          existingPr.number,
          'Closing automatically — all change files have been removed or released.',
        )
        console.log(`Closed PR: ${existingPr.html_url}`)
      }
    }
    return
  }

  const commitMessage = generateCommitMessage(release)
  const prTitle = generatePrTitle(release)
  const prBody = generatePrBody(release)

  if (preview) {
    console.log(`Branch: ${prBranch}`)
    console.log(`Title:  ${prTitle}`)
    console.log(`Commit: ${commitMessage.split('\n')[0]}\n`)
    console.log('─'.repeat(60))
    console.log(prBody)
    console.log('─'.repeat(60))
    return
  }

  if (!process.env.GITHUB_TOKEN) {
    console.error('GITHUB_TOKEN environment variable is required')
    process.exit(1)
  }

  run('git', ['config', 'user.name', 'github-actions[bot]'])
  run('git', ['config', 'user.email', '41898282+github-actions[bot]@users.noreply.github.com'])
  run('git', ['checkout', '-B', prBranch])
  run('node', ['scripts/changes-version.mjs'])
  run('git', ['push', 'origin', prBranch, '--force'])

  const existingPr = await findOpenPr(prBranch, baseBranch)
  if (existingPr) {
    console.log(`Updating existing PR #${existingPr.number}...`)
    await updatePr(existingPr.number, { title: prTitle, body: prBody })
    console.log(`Updated PR: ${existingPr.html_url}`)
  } else {
    console.log('Creating new release PR...')
    const created = await createPr({
      title: prTitle,
      body: prBody,
      head: prBranch,
      base: baseBranch,
    })
    console.log(`Created PR #${created.number}: ${created.html_url}`)
  }
}

main().catch((error) => {
  console.error(error instanceof Error ? error.message : String(error))
  process.exit(1)
})
