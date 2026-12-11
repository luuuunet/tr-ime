import { useEffect, useMemo, useRef, useState } from 'react'
import type { KeyboardEvent } from 'react'
import { applyGrammar } from './engine/grammar.ts'
import { buildEntries, PAGE_SIZE, suggest } from './engine/ime.ts'
import { loadDiscovered, loadMemory, loadSettings, rememberWord, saveMemory } from './engine/storage.ts'
import type { Candidate } from './engine/types.ts'

const PUNCT: Record<string, string> = {
  ',': '，',
  '.': '。',
  '!': '！',
  '?': '？',
  ';': '；',
  ':': '：',
}

export default function FloatIME() {
  const box = useRef<HTMLInputElement>(null)
  const bufferRef = useRef('')
  const [buffer, setBuffer] = useState('')
  const [composition, setComposition] = useState('')
  const [page, setPage] = useState(0)
  const [active, setActive] = useState(0)
  const [memory, setMemory] = useState(() => loadMemory())
  const [discovered] = useState(() => loadDiscovered())
  const [hotHeat, setHotHeat] = useState<Record<string, number>>({})
  const [note, setNote] = useState('空格上屏并送入刚才的软件，Esc 关闭')

  useEffect(() => {
    box.current?.focus()
    const off = window.trDesktop?.onFocus(() => box.current?.focus())
    return () => off?.()
  }, [])

  useEffect(() => {
    let cancelled = false
    const pull = async () => {
      try {
        const data = window.trDesktop
          ? await window.trDesktop.hotwords()
          : await (await fetch('/api/hotwords')).json()
        if (cancelled) return
        const heat: Record<string, number> = {}
        for (const item of data.items ?? []) heat[item.text] = item.heat || 1
        setHotHeat(heat)
      } catch {
        /* the composer still works from the local lexicon */
      }
    }
    void pull()
    return () => {
      cancelled = true
    }
  }, [])

  const entries = useMemo(
    () =>
      buildEntries({
        industry: 'auto',
        detected: 'general',
        memory,
        discovered,
        hotHeat,
      }),
    [memory, discovered, hotHeat],
  )
  const candidates = useMemo(() => suggest(composition, entries), [composition, entries])
  const pageCount = Math.max(1, Math.ceil(candidates.length / PAGE_SIZE))
  const safePage = Math.min(page, pageCount - 1)
  const pageItems = candidates.slice(safePage * PAGE_SIZE, safePage * PAGE_SIZE + PAGE_SIZE)
  const safeActive = Math.min(active, Math.max(0, pageItems.length - 1))

  function remember(candidate: Candidate) {
    if (!loadSettings().memory) return
    setMemory((prev) => {
      const next = rememberWord(prev, candidate.word, candidate.pinyin)
      saveMemory(next)
      return next
    })
  }

  async function send(text: string) {
    const output = /[。！？]$/.test(text) ? applyGrammar(text) : text
    if (!window.trDesktop) {
      setNote('这是桌面候选条。用 npm run desktop 打开后，才能送进其他软件。')
      return
    }
    const result = await window.trDesktop.commit(output)
    if (!result.ok && result.message) setNote(result.message)
  }

  async function take(candidate: Candidate | undefined, extra = '', forceSend = false) {
    if (!candidate && !composition && !bufferRef.current && !extra) return
    if (candidate) remember(candidate)
    const word = candidate?.word ?? ''
    const pending = `${bufferRef.current}${word}`
    const leftover = candidate && !extra && !forceSend ? candidate.leftover : ''
    setPage(0)
    setActive(0)
    if (leftover) {
      bufferRef.current = pending
      setBuffer(pending)
      setComposition(leftover)
      box.current?.focus()
      return
    }
    const output = `${pending || composition}${extra}`
    bufferRef.current = ''
    setBuffer('')
    setComposition('')
    if (output) await send(output)
  }

  function onKeyDown(event: KeyboardEvent<HTMLInputElement>) {
    if (event.nativeEvent.isComposing || event.ctrlKey || event.metaKey || event.altKey) return
    const punct = PUNCT[event.key]
    if (event.key === 'Escape') {
      event.preventDefault()
      bufferRef.current = ''
      void window.trDesktop?.hide()
      return
    }
    if (event.key === 'Backspace') {
      event.preventDefault()
      if (composition) setComposition((value) => value.slice(0, -1))
      else {
        bufferRef.current = [...bufferRef.current].slice(0, -1).join('')
        setBuffer(bufferRef.current)
      }
      setPage(0)
      setActive(0)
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
      void take(candidates[safePage * PAGE_SIZE + Number(event.key) - 1])
      return
    }
    if (event.key === ' ' || event.key === 'Enter') {
      event.preventDefault()
      const chosen = candidates[safePage * PAGE_SIZE + safeActive]
      void take(chosen, '', event.key === 'Enter')
      return
    }
    if (punct) {
      event.preventDefault()
      const chosen =
        candidates.find((item) => item.leftover === '' && item.source === 'sentence') ??
        candidates.find((item) => item.leftover === '') ??
        candidates[safePage * PAGE_SIZE + safeActive]
      void take(chosen, punct, true)
      return
    }
    if (/^[a-z]$/i.test(event.key)) {
      event.preventDefault()
      setComposition((value) => (value + event.key.toLowerCase()).slice(0, 40))
      setPage(0)
      setActive(0)
    }
  }

  return (
    <div className="float-shell">
      <div className="preedit">
        <span>
          {buffer}
          {composition || '拼音'}
        </span>
        <small>
          {safePage + 1}/{pageCount}
        </small>
      </div>
      <input
        ref={box}
        className="float-key"
        value={composition}
        aria-label="拼音"
        onChange={() => undefined}
        onKeyDown={onKeyDown}
      />
      <div className="cands">
        {pageItems.length === 0 && <span className="empty">继续输入，或空格送出已选文字</span>}
        {pageItems.map((item, index) => (
          <button
            key={`${item.word}-${item.leftover}-${item.source}`}
            type="button"
            className={index === safeActive ? 'cand on' : 'cand'}
            onMouseDown={(event) => event.preventDefault()}
            onClick={() => void take(item)}
          >
            <i>{index + 1}</i>
            <b>{item.word}</b>
            {item.leftover && <em>{item.leftover}</em>}
          </button>
        ))}
      </div>
      <p className="hint">
        {note}
        {window.trDesktop?.platform === 'darwin' ? ' · 请先切到 ABC 英文，并允许辅助功能' : ' · 本窗口会暂时切到英文按键'}
      </p>
    </div>
  )
}
