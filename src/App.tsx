import { useEffect, useMemo, useRef, useState } from 'react'
import type { KeyboardEvent } from 'react'
import { phrasePinyin } from './engine/chars.ts'
import { analyzeGrammar, applyGrammarAtCursor, GRAMMAR_SAMPLE } from './engine/grammar.ts'
import {
  buildEntries,
  detectIndustry,
  INDUSTRY_META,
  industryName,
  PAGE_SIZE,
  SOURCE_LABEL,
  suggest,
} from './engine/ime.ts'
import type { QueryContext } from './engine/ime.ts'
import { LEXICON, LEXICON_PINYIN } from './engine/lexicon.ts'
import {
  loadDiscovered,
  loadDraft,
  loadMemory,
  loadSettings,
  rememberWord,
  saveDiscovered,
  saveDraft,
  saveMemory,
  saveSettings,
} from './engine/storage.ts'
import type { ImeSettings } from './engine/storage.ts'
import type { Candidate, DiscoveredWord, HotWord, IndustryId } from './engine/types.ts'

interface HotItem {
  text: string
  heat: number
  source: string
}

const PUNCT: Record<string, string> = {
  ',': '，',
  '.': '。',
  '!': '！',
  '?': '？',
  ';': '；',
  ':': '：',
  '，': '，',
  '。': '。',
  '！': '！',
  '？': '？',
  '；': '；',
  '：': '：',
}

function freshFrom(prev: DiscoveredWord[], items: HotItem[]) {
  const known = new Set(prev.map((item) => item.word))
  const fresh: DiscoveredWord[] = []
  const next = [...prev]
  for (const item of items) {
    if (LEXICON_PINYIN.has(item.text) || known.has(item.text)) continue
    known.add(item.text)
    fresh.push({
      word: item.text,
      pinyin: phrasePinyin(item.text) ?? '',
      source: item.source,
      at: Date.now(),
    })
    next.unshift(fresh[fresh.length - 1]!)
  }
  return { next: next.slice(0, 240), fresh }
}

function useChinesePunct(text: string, cursor: number) {
  const prev = text[cursor - 1] ?? ''
  if (!prev) return true
  return /[\u4e00-\u9fff，。！？、；：]/.test(prev)
}

export default function App() {
  const box = useRef<HTMLTextAreaElement>(null)
  const insertRef = useRef<(fragment: string, fix: boolean) => void>(() => {})
  const settingsRef = useRef<ImeSettings>(loadSettings())
  const discoveredRef = useRef<DiscoveredWord[]>(loadDiscovered())
  const [text, setText] = useState(() => loadDraft())
  const [composition, setComposition] = useState('')
  const [page, setPage] = useState(0)
  const [active, setActive] = useState(0)
  const [industry, setIndustry] = useState<IndustryId | 'auto'>('auto')
  const [memory, setMemory] = useState(() => loadMemory())
  const [discovered, setDiscovered] = useState<DiscoveredWord[]>(() => discoveredRef.current)
  const [feed, setFeed] = useState<string[]>(() =>
    [...discoveredRef.current].sort((a, b) => b.at - a.at).slice(0, 12).map((item) => item.word),
  )
  const [hot, setHot] = useState<HotWord[]>([])
  const [hotHeat, setHotHeat] = useState<Record<string, number>>({})
  const [hotAt, setHotAt] = useState<number | null>(null)
  const [settings, setSettings] = useState<ImeSettings>(() => settingsRef.current)
  const [toast, setToast] = useState('')
  const [custom, setCustom] = useState('')

  useEffect(() => {
    settingsRef.current = settings
    saveSettings(settings)
  }, [settings])

  useEffect(() => {
    const timer = window.setTimeout(() => saveDraft(text), 250)
    return () => window.clearTimeout(timer)
  }, [text])

  useEffect(() => {
    if (!toast) return
    const timer = window.setTimeout(() => setToast(''), 3600)
    return () => window.clearTimeout(timer)
  }, [toast])

  useEffect(() => {
    let cancelled = false
    const pull = async () => {
      try {
        const data = window.trDesktop
          ? await window.trDesktop.hotwords()
          : await (async () => {
              const response = await fetch('/api/hotwords')
              if (!response.ok) throw new Error('hot')
              return (await response.json()) as { items?: HotItem[]; updatedAt?: number }
            })()
        if (cancelled) return
        if (cancelled) return
        const items = data.items ?? []
        const heat: Record<string, number> = {}
        const view: HotWord[] = items.map((item) => {
          heat[item.text] = item.heat || 1
          return {
            text: item.text,
            pinyin: LEXICON_PINYIN.get(item.text) ?? phrasePinyin(item.text) ?? '',
            heat: item.heat || 1,
            source: item.source,
            isNew: !LEXICON_PINYIN.has(item.text),
          }
        })
        setHot(view)
        setHotHeat(heat)
        setHotAt(data.updatedAt ?? Date.now())
        if (!settingsRef.current.hot) return
        const { next, fresh } = freshFrom(discoveredRef.current, items)
        if (!fresh.length) return
        discoveredRef.current = next
        saveDiscovered(next)
        setDiscovered(next)
        setFeed((current) => [...fresh.map((item) => item.word), ...current].slice(0, 24))
        setToast(`发现新词：${fresh.slice(0, 3).map((item) => item.word).join('、')}`)
        if (settingsRef.current.insertFresh) {
          setText((draft) => {
            const line = fresh.map((item) => item.word).join('、')
            return draft && !draft.endsWith('\n') ? `${draft}\n${line}` : `${draft}${line}`
          })
        }
      } catch {
        if (!cancelled) setToast('热词列表暂时没有连上')
      }
    }
    void pull()
    const timer = window.setInterval(() => void pull(), 90_000)
    return () => {
      cancelled = true
      window.clearInterval(timer)
    }
  }, [])

  const detected = useMemo(() => detectIndustry(text), [text])
  const issues = useMemo(() => analyzeGrammar(text), [text])
  const ctx = useMemo<QueryContext>(
    () => ({
      industry,
      detected,
      memory: settings.memory ? memory : [],
      discovered: settings.hot ? discovered : [],
      hotHeat: settings.hot ? hotHeat : {},
    }),
    [industry, detected, memory, discovered, hotHeat, settings.memory, settings.hot],
  )
  const entries = useMemo(() => buildEntries(ctx), [ctx])
  const candidates = useMemo(() => suggest(composition, entries), [composition, entries])
  const pageCount = Math.max(1, Math.ceil(candidates.length / PAGE_SIZE))
  const safePage = Math.min(page, pageCount - 1)
  const pageItems = candidates.slice(safePage * PAGE_SIZE, safePage * PAGE_SIZE + PAGE_SIZE)
  const safeActive = Math.min(active, Math.max(0, pageItems.length - 1))
  const activeIndustry = industry === 'auto' ? detected : industry
  const samples = LEXICON.filter((row) => row[3].includes(activeIndustry) && row[0].length >= 2).slice(0, 8)

  function place(next: string, cursor: number) {
    setText(next)
    requestAnimationFrame(() => {
      const el = box.current
      if (!el) return
      el.focus()
      const point = Math.max(0, Math.min(cursor, next.length))
      el.selectionStart = point
      el.selectionEnd = point
    })
  }

  function remember(candidate: Candidate) {
    if (!settingsRef.current.memory) return
    setMemory((prev) => {
      const next = rememberWord(prev, candidate.word, candidate.pinyin)
      saveMemory(next)
      return next
    })
  }

  function commit(candidate: Candidate | undefined, extra = '', keepLeftover = true) {
    const el = box.current
    const start = el?.selectionStart ?? text.length
    const end = el?.selectionEnd ?? text.length
    const insert = `${candidate?.word ?? composition}${extra}`
    const next = text.slice(0, start) + insert + text.slice(end)
    let cursor = start + insert.length
    if (candidate) remember(candidate)
    if (settings.autoFix && /[。！？\n]$/.test(next.slice(0, cursor))) {
      const before = next
      const fixed = applyGrammarAtCursor(before, cursor)
      if (fixed.text !== before) setToast(`已自动修正 ${analyzeGrammar(before).length} 处`)
      place(fixed.text, fixed.cursor)
    } else {
      place(next, cursor)
    }
    setComposition(keepLeftover ? (candidate?.leftover ?? '') : '')
    setPage(0)
    setActive(0)
  }

  function commitIndex(index: number, extra = '') {
    const candidate = candidates[index]
    if (!candidate && !composition) return
    commit(candidate, extra, !extra)
  }

  function insertPlain(fragment: string, fix: boolean) {
    const el = box.current
    const start = el?.selectionStart ?? text.length
    const end = el?.selectionEnd ?? text.length
    const next = text.slice(0, start) + fragment + text.slice(end)
    let cursor = start + fragment.length
    if (fix && settings.autoFix && /[。！？\n]$/.test(fragment)) {
      const fixed = applyGrammarAtCursor(next, cursor)
      if (fixed.text !== next) setToast(`已自动修正 ${analyzeGrammar(next).length} 处`)
      place(fixed.text, fixed.cursor)
      return
    }
    place(next, cursor)
  }

  insertRef.current = insertPlain

  useEffect(() => {
    return window.trDesktop?.onInsert((chunk) => insertRef.current(chunk, true))
  }, [])

  function onKeyDown(event: KeyboardEvent<HTMLTextAreaElement>) {
    if (event.nativeEvent.isComposing || event.ctrlKey || event.metaKey || event.altKey) return
    const punct = PUNCT[event.key]
    if (composition) {
      if (event.key === 'Backspace') {
        event.preventDefault()
        setComposition((value) => value.slice(0, -1))
        setPage(0)
        setActive(0)
        return
      }
      if (event.key === 'Escape') {
        event.preventDefault()
        setComposition('')
        return
      }
      if (event.key === 'ArrowLeft' || event.key === 'PageUp') {
        event.preventDefault()
        setPage((value) => Math.max(0, value - 1))
        setActive(0)
        return
      }
      if (event.key === 'ArrowRight' || event.key === 'PageDown') {
        event.preventDefault()
        setPage((value) => value + 1)
        setActive(0)
        return
      }
      if (event.key === 'ArrowDown') {
        event.preventDefault()
        setActive((value) => Math.min(PAGE_SIZE - 1, value + 1))
        return
      }
      if (event.key === 'ArrowUp') {
        event.preventDefault()
        setActive((value) => Math.max(0, value - 1))
        return
      }
      if (/^[1-8]$/.test(event.key)) {
        event.preventDefault()
        commitIndex(safePage * PAGE_SIZE + Number(event.key) - 1)
        return
      }
      if (event.key === ' ' || event.key === 'Enter') {
        event.preventDefault()
        commitIndex(safePage * PAGE_SIZE + safeActive)
        return
      }
      if (punct) {
        event.preventDefault()
        const chosen =
          candidates.find((item) => item.leftover === '' && item.source === 'sentence') ??
          candidates.find((item) => item.leftover === '') ??
          candidates[safePage * PAGE_SIZE + safeActive]
        commit(chosen, punct, false)
        return
      }
      if (/^[a-z]$/i.test(event.key)) {
        event.preventDefault()
        setComposition((value) => (value + event.key.toLowerCase()).slice(0, 40))
        setPage(0)
        setActive(0)
      }
      return
    }

    if (/^[a-z]$/i.test(event.key)) {
      event.preventDefault()
      setComposition(event.key.toLowerCase())
      setPage(0)
      setActive(0)
      return
    }
    if (punct && useChinesePunct(text, box.current?.selectionStart ?? text.length)) {
      event.preventDefault()
      insertPlain(punct, true)
    }
  }

  function addCustom() {
    const word = custom.trim()
    if (!word) return
    const pinyin = LEXICON_PINYIN.get(word) ?? phrasePinyin(word)
    if (!pinyin) {
      setToast('这个词里有还不认识的字，暂时注不了音')
      return
    }
    setMemory((prev) => {
      const next = rememberWord(prev, word, pinyin)
      saveMemory(next)
      return next
    })
    if (!LEXICON_PINYIN.has(word)) {
      const found: DiscoveredWord = { word, pinyin, source: '手动', at: Date.now() }
      const next = [found, ...discoveredRef.current.filter((item) => item.word !== word)].slice(0, 240)
      discoveredRef.current = next
      saveDiscovered(next)
      setDiscovered(next)
      setFeed((current) => [word, ...current.filter((item) => item !== word)].slice(0, 24))
    }
    setCustom('')
    setToast(`已记住「${word}」`)
    box.current?.focus()
  }

  function fixAll() {
    if (!issues.length) return
    const cursor = box.current?.selectionStart ?? text.length
    const fixed = applyGrammarAtCursor(text, cursor, issues)
    place(fixed.text, fixed.cursor)
    setToast(`已修正 ${issues.length} 处`)
  }

  const topMemory = [...memory].sort((a, b) => b.count - a.count).slice(0, 8)

  return (
    <div className="app">
      <header className="top">
        <div className="brand">
          <span className="seal">TR</span>
          <div>
            <strong>智输入</strong>
            <em>全行业词库 · 个人记忆 · 热词自适应 · 语法修正</em>
          </div>
        </div>
        <div className="industries" role="tablist" aria-label="行业">
          {INDUSTRY_META.map((item) => (
            <button
              key={item.id}
              type="button"
              role="tab"
              aria-selected={industry === item.id}
              className={industry === item.id ? 'on' : ''}
              onClick={() => setIndustry(item.id)}
            >
              {item.name}
            </button>
          ))}
        </div>
      </header>
      {window.trDesktop && (
        <div className="sysbar">
          <span>
            Windows 和 Mac 通用。在其他软件里按 {window.trDesktop.hotkey} 唤出候选条，上屏后文字进入那个软件。
            {window.trDesktop.platform === 'darwin'
              ? ' 首次使用时，在系统设置的辅助功能里允许 TR 智输入，并先切到 ABC 英文。'
              : ''}
          </span>
          <button type="button" onClick={() => void window.trDesktop?.summon()}>
            现在唤出
          </button>
        </div>
      )}

      <div className="workspace">
        <section className="sheet">
          <div className="sheet-bar">
            <span>文稿</span>
            <span className="detect">
              行业{industry === 'auto' ? '自动' : '锁定'} · {industryName(activeIndustry)}
            </span>
            <button type="button" onClick={() => place(GRAMMAR_SAMPLE, GRAMMAR_SAMPLE.length)}>
              填入语病示例
            </button>
            <button type="button" onClick={fixAll} disabled={!issues.length}>
              修正全部{issues.length ? ` · ${issues.length}` : ''}
            </button>
          </div>
          <div className="editor-wrap">
            <textarea
              ref={box}
              data-testid="draft"
              value={text}
              spellCheck={false}
              placeholder="直接打拼音。例如 nihao、nh、rengongzhineng。空格上屏，句号后会自动改语法。"
              onChange={(event) => setText(event.target.value)}
              onKeyDown={onKeyDown}
            />
            {composition && (
              <div className="ime" data-testid="ime">
                <div className="preedit">
                  <span>{composition}</span>
                  <small>
                    {safePage + 1}/{pageCount}
                  </small>
                </div>
                <div className="cands">
                  {pageItems.length === 0 && <span className="empty">没有匹配，空格会直接输出拼音</span>}
                  {pageItems.map((item, index) => (
                    <button
                      key={`${item.word}-${item.leftover}-${item.source}`}
                      type="button"
                      data-testid="candidate"
                      className={index === safeActive ? 'cand on' : 'cand'}
                      onMouseDown={(event) => event.preventDefault()}
                      onClick={() => commit(item)}
                    >
                      <i>{index + 1}</i>
                      <b>{item.word}</b>
                      {item.leftover && <em>{item.leftover}</em>}
                      <small>{SOURCE_LABEL[item.source]}</small>
                    </button>
                  ))}
                </div>
                <p className="hint">空格上屏 · 1-8 选择 · ← → 翻页 · Esc 取消</p>
              </div>
            )}
          </div>
          <div className="samples">
            {samples.map((row) => (
              <button
                key={row[0]}
                type="button"
                onClick={() => {
                  setComposition(row[1].replace(/\s+/g, ''))
                  setPage(0)
                  setActive(0)
                  box.current?.focus()
                }}
              >
                {row[0]}
              </button>
            ))}
          </div>
        </section>

        <aside>
          <section>
            <header>
              <h2>语法</h2>
              <label>
                <input
                  type="checkbox"
                  checked={settings.autoFix}
                  onChange={(event) => setSettings((prev) => ({ ...prev, autoFix: event.target.checked }))}
                />
                句末自动改
              </label>
            </header>
            {issues.length === 0 ? (
              <p className="quiet">目前没有抓住明确的语病。</p>
            ) : (
              <ul className="issues">
                {issues.slice(0, 8).map((issue) => (
                  <li key={issue.id}>
                    <button type="button" data-testid="grammar-issue" onClick={() => {
                      const cursor = box.current?.selectionStart ?? text.length
                      const delta = issue.suggestion.length - issue.original.length
                      const next = text.slice(0, issue.start) + issue.suggestion + text.slice(issue.end)
                      const point = cursor >= issue.end ? cursor + delta : cursor <= issue.start ? cursor : issue.start + issue.suggestion.length
                      place(next, point)
                    }}>
                      <b>{issue.original}</b>
                      <span>→ {issue.suggestion}</span>
                      <small>{issue.reason}</small>
                    </button>
                  </li>
                ))}
              </ul>
            )}
          </section>

          <section>
            <header>
              <h2>新词输出</h2>
              <label>
                <input
                  type="checkbox"
                  checked={settings.insertFresh}
                  onChange={(event) => setSettings((prev) => ({ ...prev, insertFresh: event.target.checked }))}
                />
                写入文稿
              </label>
            </header>
            {feed.length === 0 ? (
              <p className="quiet">联网后，词库里没有的热词会自动出现在这里，并能直接打出来。</p>
            ) : (
              <div className="chips">
                {feed.map((word) => (
                  <button
                    key={word}
                    type="button"
                    data-testid="fresh-word"
                    onClick={() => insertPlain(word, false)}
                  >
                    {word}
                  </button>
                ))}
              </div>
            )}
          </section>

          <section>
            <header>
              <h2>热词</h2>
              <label>
                <input
                  type="checkbox"
                  checked={settings.hot}
                  onChange={(event) => setSettings((prev) => ({ ...prev, hot: event.target.checked }))}
                />
                参与候选
              </label>
            </header>
            <p className="quiet">{hotAt ? `更新于 ${new Date(hotAt).toLocaleTimeString()}` : '正在读取热词'}</p>
            <ul className="hot">
              {hot.slice(0, 10).map((item) => (
                <li key={`${item.source}-${item.text}`}>
                  <button type="button" onClick={() => insertPlain(item.text, false)}>
                    <b>{item.text}</b>
                    <small>{item.isNew ? '新词' : item.source}</small>
                  </button>
                </li>
              ))}
            </ul>
          </section>

          <section>
            <header>
              <h2>记忆</h2>
              <label>
                <input
                  type="checkbox"
                  checked={settings.memory}
                  onChange={(event) => setSettings((prev) => ({ ...prev, memory: event.target.checked }))}
                />
                记住所选
              </label>
            </header>
            <form
              className="teach"
              onSubmit={(event) => {
                event.preventDefault()
                addCustom()
              }}
            >
              <input
                value={custom}
                placeholder="教一个新词"
                onChange={(event) => setCustom(event.target.value)}
              />
              <button type="submit">记住</button>
            </form>
            {topMemory.length === 0 ? (
              <p className="quiet">选过的词会按次数提前。</p>
            ) : (
              <div className="chips">
                {topMemory.map((item) => (
                  <button key={item.word} type="button" onClick={() => insertPlain(item.word, false)}>
                    {item.word}
                    <small>{item.count}</small>
                  </button>
                ))}
              </div>
            )}
          </section>
        </aside>
      </div>
      {toast && (
        <div className="toast" role="status">
          {toast}
        </div>
      )}
    </div>
  )
}
