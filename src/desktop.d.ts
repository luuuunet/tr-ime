export interface DesktopCommitResult {
  ok: boolean
  message?: string
}

export interface DesktopHotword {
  text: string
  heat: number
  source: string
}

export interface DesktopBridge {
  platform: string
  hotkey: string
  commit: (text: string) => Promise<DesktopCommitResult>
  hide: () => Promise<void>
  summon: () => Promise<void>
  hotwords: () => Promise<{ items: DesktopHotword[]; updatedAt: number }>
  onInsert: (handler: (text: string) => void) => () => void
  onFocus: (handler: () => void) => () => void
}

declare global {
  interface Window {
    trDesktop?: DesktopBridge
  }
}
