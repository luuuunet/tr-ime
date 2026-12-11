import { app, BrowserWindow, clipboard, globalShortcut, ipcMain, screen } from 'electron'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { loadHotwords } from '../shared/hotwords.mjs'
import { deliverText, foregroundWindow, frontmostAppName, hwndOf, loadNative } from './send.mjs'

const here = path.dirname(fileURLToPath(import.meta.url))
const dev = process.env.TR_DEV === '1'
const HOTKEY = 'Control+Shift+Space'
const OWN_NAMES = new Set(['Electron', 'TR智输入', 'tr-ime'])

let mainWindow = null
let floatWindow = null
let target = null
let hotCache = null
let hotAt = 0

function pageUrl(mode) {
  if (dev) return `http://localhost:5173/?mode=${mode}`
  return path.join(app.getAppPath(), 'dist', 'index.html')
}

function loadPage(win, mode) {
  if (dev) void win.loadURL(pageUrl(mode))
  else void win.loadFile(pageUrl(mode), { query: { mode } })
}

function createMain() {
  mainWindow = new BrowserWindow({
    width: 1180,
    height: 820,
    minWidth: 860,
    minHeight: 640,
    title: 'TR 智输入',
    autoHideMenuBar: true,
    backgroundColor: '#e7e1d4',
    webPreferences: {
      preload: path.join(here, 'preload.cjs'),
      contextIsolation: true,
      nodeIntegration: false,
      sandbox: true,
    },
  })
  loadPage(mainWindow, 'desk')
  mainWindow.webContents.on('did-finish-load', () => console.log('TR_PAGE_READY'))
  mainWindow.webContents.on('preload-error', (_event, preloadPath, error) => {
    console.error('TR_PRELOAD_ERROR', preloadPath, error)
  })
  mainWindow.on('closed', () => {
    mainWindow = null
  })
}

function createFloat() {
  floatWindow = new BrowserWindow({
    width: 640,
    height: 210,
    frame: false,
    show: false,
    resizable: false,
    movable: true,
    alwaysOnTop: true,
    skipTaskbar: true,
    title: 'TR 智输入',
    backgroundColor: '#fbf7f0',
    webPreferences: {
      preload: path.join(here, 'preload.cjs'),
      contextIsolation: true,
      nodeIntegration: false,
      sandbox: true,
    },
  })
  floatWindow.setAlwaysOnTop(true, 'floating')
  loadPage(floatWindow, 'float')
  floatWindow.on('close', (event) => {
    event.preventDefault()
    floatWindow?.hide()
  })
}

function placeFloat() {
  if (!floatWindow) return
  const cursor = screen.getCursorScreenPoint()
  const display = screen.getDisplayNearestPoint(cursor)
  const { width } = floatWindow.getBounds()
  const x = Math.min(Math.max(cursor.x - width / 2, display.workArea.x + 8), display.workArea.x + display.workArea.width - width - 8)
  const y = Math.min(cursor.y + 24, display.workArea.y + display.workArea.height - 230)
  floatWindow.setPosition(Math.round(x), Math.round(y))
}

async function rememberTarget() {
  if (process.platform === 'win32') {
    const hwnd = foregroundWindow()
    const own = new Set([hwndOf(mainWindow?.getNativeWindowHandle()), hwndOf(floatWindow?.getNativeWindowHandle())])
    if (hwnd && !own.has(hwnd)) target = { platform: 'win32', hwnd }
    return
  }
  if (process.platform === 'darwin') {
    try {
      const appName = await frontmostAppName()
      if (appName && !OWN_NAMES.has(appName)) target = { platform: 'darwin', appName }
    } catch {
      /* accessibility permission may be missing until the user allows it */
    }
  }
}

function disableWindowIme(win) {
  if (process.platform !== 'win32' || !win) return
  try {
    const koffi = globalThis.__trKoffi
    if (!koffi) return
    const imm = koffi.load('imm32.dll')
    const associate = imm.func('uintptr_t __stdcall ImmAssociateContext(uint64 hwnd, uintptr_t himc)')
    associate(hwndOf(win.getNativeWindowHandle()), 0)
  } catch (error) {
    console.error('disable ime', error)
  }
}

async function summon() {
  if (!floatWindow) createFloat()
  if (floatWindow.isVisible()) {
    floatWindow.hide()
    return
  }
  await rememberTarget()
  placeFloat()
  floatWindow.show()
  floatWindow.focus()
  disableWindowIme(floatWindow)
  floatWindow.webContents.send('desktop:focus')
}

async function cachedHotwords() {
  if (hotCache && Date.now() - hotAt < 60_000) return hotCache
  hotCache = await loadHotwords()
  hotAt = Date.now()
  return hotCache
}

async function commitText(text) {
  const value = String(text ?? '').slice(0, 500)
  if (!value) return { ok: false, message: '没有可上屏的内容' }
  floatWindow?.hide()
  if (process.platform === 'win32' && target?.hwnd && mainWindow && target.hwnd === hwndOf(mainWindow.getNativeWindowHandle())) {
    mainWindow.webContents.send('desktop:insert', value)
    mainWindow.show()
    return { ok: true }
  }
  if (!target) return { ok: false, message: '没有找到刚才的窗口。先点进其他软件，再按 Ctrl+Shift+Space。' }
  return deliverText({ platform: process.platform, target, text: value, clipboard })
}

app.whenReady().then(async () => {
  await loadNative().catch((error) => console.error(error))
  createMain()
  createFloat()
  const registered = globalShortcut.register(HOTKEY, () => {
    void summon()
  })
  if (!registered) console.error('hotkey busy')
  console.log('TR_DESKTOP_READY')

  ipcMain.handle('desktop:summon', () => summon())
  ipcMain.handle('desktop:hide', () => {
    floatWindow?.hide()
  })
  ipcMain.handle('desktop:commit', (_event, text) => commitText(text))
  ipcMain.handle('desktop:hotwords', () => cachedHotwords())

  app.on('activate', () => {
    if (!mainWindow) createMain()
  })
})

app.on('window-all-closed', () => {
  if (process.platform !== 'darwin') app.quit()
})

app.on('will-quit', () => {
  globalShortcut.unregisterAll()
})
