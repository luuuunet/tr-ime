import { execFile } from 'node:child_process'
import { promisify } from 'node:util'
import { setTimeout as delay } from 'node:timers/promises'

const execFileAsync = promisify(execFile)

const KEY_UP = 0x0002
const VK_MENU = 0x12
const VK_CONTROL = 0x11
const VK_V = 0x56

let user32

function windowsApi() {
  if (user32) return user32
  const koffi = globalThis.__trKoffi
  if (!koffi) throw new Error('系统输入组件没有载入')
  const lib = koffi.load('user32.dll')
  user32 = {
    GetForegroundWindow: lib.func('uint64 __stdcall GetForegroundWindow()'),
    SetForegroundWindow: lib.func('bool __stdcall SetForegroundWindow(uint64 hWnd)'),
    ShowWindow: lib.func('bool __stdcall ShowWindow(uint64 hWnd, int nCmdShow)'),
    IsIconic: lib.func('bool __stdcall IsIconic(uint64 hWnd)'),
    keybd_event: lib.func('void __stdcall keybd_event(uint8 bVk, uint8 bScan, uint32 dwFlags, uintptr_t dwExtraInfo)'),
  }
  return user32
}

export async function loadNative() {
  if (process.platform !== 'win32') return
  const koffi = await import('koffi')
  globalThis.__trKoffi = koffi.default ?? koffi
  windowsApi()
}

export function foregroundWindow() {
  if (process.platform !== 'win32') return 0n
  const hwnd = windowsApi().GetForegroundWindow()
  return typeof hwnd === 'bigint' ? hwnd : BigInt(hwnd)
}

export function hwndOf(buffer) {
  if (!buffer || buffer.length < 4) return 0n
  if (buffer.length >= 8) return buffer.readBigUInt64LE(0)
  return BigInt(buffer.readUInt32LE(0))
}

export async function frontmostAppName() {
  const { stdout } = await execFileAsync('osascript', [
    '-e',
    'tell application "System Events" to get name of first application process whose frontmost is true',
  ])
  return stdout.trim()
}

async function pasteWithKeys() {
  const api = windowsApi()
  api.keybd_event(VK_CONTROL, 0, 0, 0)
  api.keybd_event(VK_V, 0, 0, 0)
  api.keybd_event(VK_V, 0, KEY_UP, 0)
  api.keybd_event(VK_CONTROL, 0, KEY_UP, 0)
}

export async function focusAndPasteWindows(hwnd) {
  const api = windowsApi()
  if (api.IsIconic(hwnd)) api.ShowWindow(hwnd, 9)
  api.keybd_event(VK_MENU, 0, 0, 0)
  const focused = api.SetForegroundWindow(hwnd)
  api.keybd_event(VK_MENU, 0, KEY_UP, 0)
  await delay(90)
  await pasteWithKeys()
  return Boolean(focused)
}

export async function focusAndPasteMac(appName) {
  const name = appName.replace(/\\/g, '\\\\').replace(/"/g, '\\"')
  const script = `tell application "System Events"
set frontmost of process "${name}" to true
delay 0.15
keystroke "v" using command down
end tell`
  await execFileAsync('osascript', ['-e', script])
}

export async function deliverText({ platform, target, text, clipboard }) {
  const previous = clipboard.readText()
  clipboard.writeText(text)
  try {
    if (platform === 'win32') {
      const ok = await focusAndPasteWindows(target.hwnd)
      if (!ok) return { ok: false, message: '上一个窗口没有回到前台，文字已留在剪贴板' }
    } else if (platform === 'darwin') {
      await focusAndPasteMac(target.appName)
    } else {
      return { ok: false, message: '这个系统还不能把文字送进其他软件' }
    }
    return { ok: true }
  } catch (error) {
    const message = error instanceof Error ? error.message : '送字失败'
    return { ok: false, message }
  } finally {
    setTimeout(() => {
      if (clipboard.readText() === text) clipboard.writeText(previous)
    }, 500)
  }
}
