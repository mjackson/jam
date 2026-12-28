#!/usr/bin/env node
import { spawn } from 'node:child_process'
import { ensureBinary } from './install.mjs'

async function main() {
  const binaryPath = await ensureBinary()
  const child = spawn(binaryPath, process.argv.slice(2), {
    stdio: 'inherit',
  })

  for (const signal of ['SIGINT', 'SIGTERM']) {
    process.on(signal, () => {
      if (child.exitCode === null && child.signalCode === null) {
        child.kill(signal)
      }
    })
  }

  child.on('error', (error) => {
    console.error(`jam: failed to start jam: ${error.message}`)
    process.exit(1)
  })

  child.on('exit', (code, signal) => {
    if (signal) {
      // Remove our forwarding handlers before re-raising so the parent exits
      // with the child's terminating signal instead of swallowing it.
      process.removeAllListeners('SIGINT')
      process.removeAllListeners('SIGTERM')
      process.kill(process.pid, signal)
      return
    }
    process.exit(code ?? 1)
  })
}

main().catch((error) => {
  console.error(`jam: ${error instanceof Error ? error.message : String(error)}`)
  process.exit(1)
})
