import koffi from 'koffi'

const user32 = koffi.load('user32.dll')
const enumProc = koffi.proto('bool __stdcall EnumWindowsProc(void *hwnd, intptr_t lparam)')
const EnumWindows = user32.func('bool __stdcall EnumWindows(EnumWindowsProc *cb, intptr_t lparam)')
const GetClassNameW = user32.func('int __stdcall GetClassNameW(void *hwnd, uint16_t *name, int max)')
const IsWindowVisible = user32.func('bool __stdcall IsWindowVisible(void *hwnd)')
const GetWindowThreadProcessId = user32.func('uint32 __stdcall GetWindowThreadProcessId(void *hwnd, _Out_ uint32 *pid)')
const GetForegroundWindow = user32.func('void * __stdcall GetForegroundWindow()')
const ShowWindow = user32.func('bool __stdcall ShowWindow(void *hwnd, int cmd)')
const SW_HIDE = 0

function className(hwnd) {
  const buf = Buffer.alloc(128)
  const count = GetClassNameW(hwnd, buf, 60)
  return buf.toString('utf16le').slice(0, count)
}

export function keepOneToolbar() {
  const foreground = GetForegroundWindow()
  const foregroundPid = [0]
  if (foreground) GetWindowThreadProcessId(foreground, foregroundPid)
  const bars = []
  const callback = koffi.register((hwnd) => {
    if (className(hwnd) !== 'TRIME.Toolbar' || !IsWindowVisible(hwnd)) return true
    const pid = [0]
    GetWindowThreadProcessId(hwnd, pid)
    bars.push({ hwnd, pid: pid[0] })
    return true
  }, koffi.pointer(enumProc))
  try {
    EnumWindows(callback, 0)
  } finally {
    koffi.unregister(callback)
  }
  if (bars.length <= 1) return bars.length
  const keep = bars.find((bar) => bar.pid === foregroundPid[0]) || bars[0]
  for (const bar of bars) {
    if (bar.hwnd !== keep.hwnd) ShowWindow(bar.hwnd, SW_HIDE)
  }
  return bars.length
}

export function watchToolbars() {
  const tick = () => {
    try {
      keepOneToolbar()
    } catch {
      /* the bars can vanish while we look */
    }
  }
  tick()
  return setInterval(tick, 400)
}
