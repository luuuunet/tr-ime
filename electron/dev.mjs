import { spawn } from 'node:child_process'
import { createRequire } from 'node:module'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { setTimeout as delay } from 'node:timers/promises'

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..')
const require = createRequire(import.meta.url)
const electronPath = require('electron')

async function portOpen() {
  try {
    const response = await fetch('http://localhost:5173/')
    return response.ok
  } catch {
    return false
  }
}

let vite
if (!(await portOpen())) {
  vite = spawn(process.execPath, [path.join(root, 'node_modules', 'vite', 'bin', 'vite.js')], {
    cwd: root,
    stdio: 'inherit',
  })
  for (let attempt = 0; attempt < 40 && !(await portOpen()); attempt += 1) {
    await delay(250)
  }
}

const child = spawn(electronPath, ['.'], {
  cwd: root,
  stdio: 'inherit',
  env: { ...process.env, TR_DEV: '1' },
})

function stop() {
  if (vite && !vite.killed) vite.kill()
}

child.on('exit', (code) => {
  stop()
  process.exit(code ?? 0)
})
process.on('SIGINT', () => {
  child.kill()
  stop()
})
