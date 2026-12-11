import type { DiscoveredWord, MemoryWord } from './types.ts'

const MEMORY_KEY = 'tr-ime-memory'
const DISCOVERED_KEY = 'tr-ime-discovered'
const SETTINGS_KEY = 'tr-ime-settings'
const DRAFT_KEY = 'tr-ime-draft'

export interface ImeSettings {
  memory: boolean
  hot: boolean
  autoFix: boolean
  insertFresh: boolean
}

export const DEFAULT_SETTINGS: ImeSettings = {
  memory: true,
  hot: true,
  autoFix: true,
  insertFresh: false,
}

function readJson<T>(key: string, fallback: T): T {
  try {
    const raw = localStorage.getItem(key)
    if (!raw) return fallback
    return JSON.parse(raw) as T
  } catch {
    return fallback
  }
}

function writeJson(key: string, value: unknown) {
  try {
    localStorage.setItem(key, JSON.stringify(value))
  } catch {
    /* ignore quota and private mode */
  }
}

export function loadMemory(): MemoryWord[] {
  const items = readJson<MemoryWord[]>(MEMORY_KEY, [])
  return Array.isArray(items) ? items.filter((item) => item.word && item.pinyin) : []
}

export function saveMemory(items: MemoryWord[]) {
  writeJson(MEMORY_KEY, items.slice(0, 300))
}

export function rememberWord(items: MemoryWord[], word: string, pinyin: string): MemoryWord[] {
  const now = Date.now()
  const next = items.map((item) => ({ ...item }))
  const found = next.find((item) => item.word === word)
  if (found) {
    found.count += 1
    found.lastUsed = now
    found.pinyin = pinyin || found.pinyin
  } else {
    next.push({ word, pinyin, count: 1, lastUsed: now })
  }
  next.sort((a, b) => b.count - a.count || b.lastUsed - a.lastUsed)
  return next.slice(0, 300)
}

export function loadDiscovered(): DiscoveredWord[] {
  const items = readJson<DiscoveredWord[]>(DISCOVERED_KEY, [])
  return Array.isArray(items) ? items.filter((item) => item.word) : []
}

export function saveDiscovered(items: DiscoveredWord[]) {
  writeJson(DISCOVERED_KEY, items.slice(0, 240))
}

export function loadSettings(): ImeSettings {
  const saved = readJson<Partial<ImeSettings>>(SETTINGS_KEY, {})
  return { ...DEFAULT_SETTINGS, ...saved }
}

export function saveSettings(settings: ImeSettings) {
  writeJson(SETTINGS_KEY, settings)
}

export function loadDraft(): string {
  try {
    return localStorage.getItem(DRAFT_KEY) ?? ''
  } catch {
    return ''
  }
}

export function saveDraft(text: string) {
  try {
    localStorage.setItem(DRAFT_KEY, text)
  } catch {
    /* ignore */
  }
}
