import { SYLLABLE_CHARS } from './chars.ts'
import { INDUSTRY_CUES, LEXICON, type LexRow } from './lexicon.ts'
import { fuzzyCompact, initialsOf, isPinyinPrefix, isSyllable, splitSyllables, unknownSyllables } from './pinyin.ts'
import type { Candidate, DiscoveredWord, IndustryId, MemoryWord } from './types.ts'

export const PAGE_SIZE = 8

export const INDUSTRY_META: { id: IndustryId | 'auto'; name: string; hint: string }[] = [
  { id: 'auto', name: '自动', hint: '按正文识别行业' },
  { id: 'general', name: '通用', hint: '日常表达' },
  { id: 'tech', name: '科技', hint: '试一试 rengongzhineng' },
  { id: 'medical', name: '医疗', hint: '试一试 linchuang' },
  { id: 'legal', name: '法律', hint: '试一试 hetong' },
  { id: 'finance', name: '金融', hint: '试一试 gupiao' },
  { id: 'edu', name: '教育', hint: '试一试 ketang' },
  { id: 'commerce', name: '商业', hint: '试一试 dingdan' },
  { id: 'media', name: '传媒', hint: '试一试 zhibo' },
  { id: 'manufacture', name: '制造', hint: '试一试 gongyinglian' },
  { id: 'gov', name: '政务', hint: '试一试 zhengce' },
]

export const SOURCE_LABEL: Record<Candidate['source'], string> = {
  core: '常用',
  industry: '行业',
  memory: '记忆',
  hot: '热词',
  discover: '新词',
  char: '单字',
  sentence: '整句',
}

const SOURCE_RANK: Record<Candidate['source'], number> = {
  memory: 6,
  discover: 5,
  hot: 4,
  industry: 3,
  sentence: 2,
  core: 1,
  char: 0,
}

export interface EngineEntry {
  word: string
  pinyin: string
  compact: string
  fuzzy: string
  initials: string
  score: number
  source: Candidate['source']
  category: string
}

let extraLexicon: LexRow[] = []

export function setExtraLexicon(rows: LexRow[]) {
  extraLexicon = rows
}

export interface QueryContext {
  industry: IndustryId | 'auto'
  detected: IndustryId
  memory: MemoryWord[]
  discovered: DiscoveredWord[]
  hotHeat: Record<string, number>
}

export function detectIndustry(text: string): IndustryId {
  const tail = text.slice(-500)
  let best: IndustryId = 'general'
  let bestScore = 0
  for (const [id, cues] of Object.entries(INDUSTRY_CUES) as [IndustryId, string[]][]) {
    let score = 0
    for (const cue of cues) {
      if (cue && tail.includes(cue)) score += cue.length
    }
    if (score > bestScore) {
      bestScore = score
      best = id
    }
  }
  return best
}

export function industryName(id: IndustryId | 'auto'): string {
  return INDUSTRY_META.find((item) => item.id === id)?.name ?? '通用'
}

function activeIndustry(ctx: QueryContext): IndustryId {
  return ctx.industry === 'auto' ? ctx.detected : ctx.industry
}

function chooseSource(
  industries: IndustryId[],
  word: string,
  ctx: QueryContext,
  discovered: Set<string>,
): Candidate['source'] {
  if (ctx.memory.some((item) => item.word === word)) return 'memory'
  if (discovered.has(word)) return 'discover'
  if (ctx.hotHeat[word]) return 'hot'
  const active = activeIndustry(ctx)
  if (active !== 'general' && industries.includes(active)) return 'industry'
  if (industries.some((item) => item !== 'general')) return 'industry'
  return 'core'
}

export function buildEntries(ctx: QueryContext): EngineEntry[] {
  const map = new Map<string, EngineEntry>()
  const memoryByWord = new Map(ctx.memory.map((item) => [item.word, item]))
  const discovered = new Set(ctx.discovered.map((item) => item.word))

  const add = (
    word: string,
    pinyin: string,
    freq: number,
    industries: IndustryId[],
    forced?: Candidate['source'],
    category?: string,
  ) => {
    if (unknownSyllables(pinyin).length) return
    const compact = pinyin.replace(/\s+/g, '')
    const initials = initialsOf(pinyin)
    const fuzzy = fuzzyCompact(compact)
    if (!word || !compact) return
    let score = freq
    const memory = memoryByWord.get(word)
    if (memory) score += Math.min(260, memory.count * 30)
    const heat = ctx.hotHeat[word] ?? 0
    if (heat) score += Math.min(150, Math.round(heat / 5000) + 40)
    if (discovered.has(word)) score += 120
    const source = forced ?? chooseSource(industries, word, ctx, discovered)
    const key = `${word}\u0000${compact}`
    const cat = category || industries.find((item) => item !== 'general') || 'general'
    const next: EngineEntry = { word, pinyin, compact, fuzzy, initials, score, source, category: cat }
    const prev = map.get(key)
    if (!prev) {
      map.set(key, next)
      return
    }
    const winner = next.score > prev.score || (next.score === prev.score && SOURCE_RANK[next.source] > SOURCE_RANK[prev.source])
      ? next
      : prev
    const sourceRank = Math.max(SOURCE_RANK[prev.source], SOURCE_RANK[next.source])
    const mergedSource = (Object.keys(SOURCE_RANK) as Candidate['source'][]).find((item) => SOURCE_RANK[item] === sourceRank) ?? winner.source
    map.set(key, {
      ...winner,
      score: Math.max(prev.score, next.score),
      source: mergedSource,
    })
  }

  for (const [word, pinyin, freq, industries] of LEXICON) {
    add(word, pinyin, freq, industries)
  }
  for (const [word, pinyin, freq, industries, category] of extraLexicon) {
    add(word, pinyin, freq, industries, undefined, category)
  }
  for (const item of ctx.memory) add(item.word, item.pinyin, 80, ['general'], 'memory')
  for (const item of ctx.discovered) {
    if (!item.pinyin) continue
    add(item.word, item.pinyin, 72, ['general'], 'discover')
  }
  for (const [syllable, chars] of Object.entries(SYLLABLE_CHARS)) {
    if (!isSyllable(syllable)) continue
    let index = 0
    for (const char of chars) {
      if (index >= 6) break
      add(char, syllable, 28 - index * 3, ['general'], 'char')
      index += 1
    }
  }
  return [...map.values()]
}

export interface LexiconIndex {
  byCompact: Map<string, EngineEntry>
  exact: Map<string, EngineEntry[]>
  prefix: Map<string, EngineEntry[]>
  head: Map<string, EngineEntry[]>
  initials: Map<string, EngineEntry[]>
  fuzzy: Map<string, EngineEntry[]>
  common: Set<string>
}

export interface SuggestContext {
  industry?: IndustryId
  memory?: MemoryWord[]
  discovered?: DiscoveredWord[]
  hotHeat?: Record<string, number>
  prefer?: string[]
  sentence?: SentenceHooks
}

const CATEGORY_NAME: Record<string, string> = {
  common: '常用',
  phrase: '词语',
  general: '常用',
  tech: '科技',
  medical: '医疗',
  legal: '法律',
  finance: '金融',
  edu: '教育',
  commerce: '商业',
  media: '传媒',
  manufacture: '制造',
  gov: '政务',
  game: '游戏',
  emoji: '表情',
  idiom: '成语',
  place: '地名',
  person: '人名',
  poem: '诗词',
  food: '饮食',
  animal: '动物',
  car: '汽车',
  memory: '记忆',
  discover: '新词',
  english: '英文',
  custom: '自定义',
  correct: '纠错',
  sentence: '整句',
}

export function categoryLabel(category?: string, source?: Candidate['source']): string {
  if (category && CATEGORY_NAME[category]) return CATEGORY_NAME[category]
  if (source) return SOURCE_LABEL[source]
  return '常用'
}

function keep(map: Map<string, EngineEntry[]>, key: string, entry: EngineEntry, limit: number, preferShort = false) {
  if (!key) return
  const list = map.get(key)
  if (!list) {
    map.set(key, [entry])
    return
  }
  if (list.includes(entry)) return
  const better = (item: EngineEntry, other: EngineEntry) => {
    if (item.score !== other.score) return item.score > other.score
    const itemLen = [...item.word].length
    const otherLen = [...other.word].length
    return preferShort ? itemLen < otherLen : itemLen > otherLen
  }
  if (list.length < limit) {
    list.push(entry)
    return
  }
  let worst = 0
  for (let index = 1; index < list.length; index += 1) {
    if (better(list[worst], list[index])) worst = index
  }
  if (better(entry, list[worst])) list[worst] = entry
}

export function indexLexicon(entries: EngineEntry[]): LexiconIndex {
  const byCompact = new Map<string, EngineEntry>()
  const exact = new Map<string, EngineEntry[]>()
  const prefix = new Map<string, EngineEntry[]>()
  const head = new Map<string, EngineEntry[]>()
  const initials = new Map<string, EngineEntry[]>()
  const fuzzy = new Map<string, EngineEntry[]>()
  const common = new Set<string>()
  for (const entry of entries) {
    const prev = byCompact.get(entry.compact)
    if (!prev || entry.score > prev.score) byCompact.set(entry.compact, entry)
    keep(exact, entry.compact, entry, 16)
    // 村名只在拼音打全时出现，不进前缀索引，避免每敲一个字母都在几十万地名里翻。
    if (entry.category === 'place' && entry.score < 80) continue
    keep(head, entry.compact[0] ?? '', entry, 48)
    if (entry.compact.length > 1) keep(head, entry.compact.slice(0, 2), entry, 32)
    const syllables = entry.pinyin.split(/\s+/).filter(Boolean)
    let acc = ''
    for (let index = 0; index < syllables.length; index += 1) {
      acc += syllables[index]
      keep(prefix, acc, entry, index === 0 ? 48 : 24)
      const fuzzyKey = fuzzyCompact(acc)
      if (fuzzyKey !== acc) keep(fuzzy, fuzzyKey, entry, 48)
    }
    const maxPrefix = Math.min(entry.compact.length, 12)
    for (let size = 2; size <= maxPrefix; size += 1) {
      const limit = size <= 3 ? 36 : size <= 7 ? 48 : 24
      keep(prefix, entry.compact.slice(0, size), entry, limit)
    }
    if (entry.initials.length >= 2) {
      let brief = ''
      const max = Math.min(entry.initials.length, 4)
      for (let index = 0; index < max; index += 1) {
        brief += entry.initials[index]
        if (index >= 1) keep(initials, brief, entry, 64, true)
      }
    }
    const size = [...entry.word].length
    if ((size > 1 && entry.score >= 64) || (size === 1 && entry.score >= 36)) {
      for (const ch of entry.word) common.add(ch)
    }
  }
  return { byCompact, exact, prefix, head, initials, fuzzy, common }
}

function resolveIndex(entries: EngineEntry[] | LexiconIndex): LexiconIndex {
  return Array.isArray(entries) ? indexLexicon(entries) : entries
}

const DAILY_CHARS = new Set('我你他她它的了着过很是不没在有和与或也又就都还要会能把被给让从向对这那哪什么吗呢吧啊呀嘛个')

export interface SentenceHooks {
  /** 用户习惯里这个词的强度，0 表示没用过。 */
  wordBonus?: (word: string) => number
  /** 前一个词接这个词的用户习惯加分。prev 为空表示句首（取已上屏文字的末尾）。 */
  pairBonus?: (prev: string, word: string) => number
}

// 每多用一个词要付的代价。词频分高的常用词付得起，冷门短语和乱凑的单字付不起，
// 所以「我 + 今天」比「握紧 + 提案」更划算，「现在」比「先 + 在」更划算。
const SENTENCE_WORD_COST = 118

function spanGain(entry: EngineEntry) {
  const chars = [...entry.word]
  if (chars.length === 1) {
    if (DAILY_CHARS.has(entry.word)) return 112
    return Math.min(entry.score, 78)
  }
  return entry.score + 24 + (chars.length >= 3 ? 16 * (chars.length - 2) : 0)
}

interface SentenceState {
  score: number
  words: string[]
  pinyin: string[]
}

const SENTENCE_BEST = 5

function bestSentences(input: string, index: LexiconIndex, hooks: SentenceHooks = {}, learned?: Map<string, EngineEntry[]>): Candidate[] {
  if (input.length < 4) return []
  const states: SentenceState[][] = Array.from({ length: input.length + 1 }, () => [])
  states[0] = [{ score: 0, words: [], pinyin: [] }]
  const spans = new Map<string, { entry: EngineEntry; gain: number } | null>()
  // 最长音节优先切出来的边界。词的音节边界落在别处（gu+a 对 gua，ti+an 对 tian），要扣分，
  // 否则「挂」会被「股啊」、「天」会被「提案」抢走。
  const natural = new Set<number>()
  {
    const cut = splitSyllables(input)
    if (!cut.rest) {
      let pos = 0
      for (const part of cut.parts) {
        pos += part.length
        natural.add(pos)
      }
    }
  }
  const spanOf = (at: number, end: number) => {
    const key = `${at}:${end}`
    if (spans.has(key)) return spans.get(key) ?? null
    const code = input.slice(at, end)
    const own = index.exact.get(code)
    const extra = learned?.get(code)
    const rows = extra?.length ? [...(own ?? []), ...extra] : own
    let pick: { entry: EngineEntry; gain: number } | null = null
    if (rows?.length) {
      for (const row of rows) {
        let gain = spanGain(row) + (hooks.wordBonus ? hooks.wordBonus(row.word) : 0)
        if (natural.size) {
          let pos = at
          for (const syllable of row.pinyin.split(/\s+/)) {
            if (!syllable) continue
            pos += syllable.length
            if (!natural.has(pos)) gain -= 55
          }
        }
        if (!pick || gain > pick.gain) pick = { entry: row, gain }
      }
    }
    spans.set(key, pick)
    return pick
  }
  for (let at = 0; at < input.length; at += 1) {
    const here = states[at]
    if (!here.length) continue
    const max = Math.min(input.length, at + 16)
    for (let end = at + 1; end <= max; end += 1) {
      const span = spanOf(at, end)
      if (!span) continue
      for (const state of here) {
        const prev = state.words.length ? state.words[state.words.length - 1] : ''
        const pair = hooks.pairBonus ? hooks.pairBonus(prev, span.entry.word) : 0
        const score = state.score + span.gain - SENTENCE_WORD_COST + pair
        const list = states[end]
        if (list.length >= SENTENCE_BEST && score <= list[list.length - 1].score) continue
        const words = [...state.words, span.entry.word]
        const text = words.join('')
        // 同一串字可能有不同切法（「我今天」= 我 + 今天，也是整词「我今天」），只留分高的那种。
        const same = list.findIndex((item) => item.words.join('') === text)
        if (same >= 0) {
          if (list[same].score >= score) continue
          list.splice(same, 1)
        }
        list.push({ score, words, pinyin: [...state.pinyin, span.entry.pinyin] })
        list.sort((a, b) => b.score - a.score)
        if (list.length > SENTENCE_BEST) list.pop()
      }
    }
  }
  const covered = index.exact.get(input) || []
  let known = 0
  for (const entry of covered) {
    if ([...entry.word].length >= 2 && entry.score > known) known = entry.score
  }
  // 整段拼音已经是词库里的短语时，不再拼出「不大型」这种句子盖住「不大行」。
  if (known >= 36) return []
  const out: Candidate[] = []
  for (const end of states[input.length]) {
    if (end.words.length < 2) continue
    const lengths = end.words.map((word) => [...word].length)
    if (lengths.every((size) => size === 1)) continue
    out.push({
      word: end.words.join(''),
      pinyin: end.pinyin.join(' '),
      score: 2800 + input.length * 10 - out.length * 70,
      source: 'sentence',
      leftover: '',
      category: 'sentence',
      base: 240 - out.length * 10,
    })
  }
  return out
}

function asEntry(word: string, pinyin: string, score: number, source: Candidate['source'], category: string): EngineEntry | null {
  if (!word || !pinyin || unknownSyllables(pinyin).length) return null
  const compact = pinyin.replace(/\s+/g, '')
  if (!compact) return null
  return { word, pinyin, compact, fuzzy: fuzzyCompact(compact), initials: initialsOf(pinyin), score, source, category }
}

function alignPinyin(pinyin: string, input: string) {
  const syllables = pinyin.split(/\s+/).filter(Boolean)
  let pos = 0
  let full = 0
  for (const syllable of syllables) {
    if (pos === input.length) {
      const extra = syllables.slice(full)
      const prev = full > 0 ? syllables[full - 1] : ''
      const repeat = Boolean(prev) && extra.length > 0 && extra.every((part) => part === prev)
      return { full, total: syllables.length, partial: false, repeat }
    }
    if (input.startsWith(syllable, pos)) {
      pos += syllable.length
      full += 1
      continue
    }
    if (syllable.startsWith(input.slice(pos))) return { full, total: syllables.length, partial: true, repeat: false }
    return null
  }
  if (pos !== input.length) return null
  return { full, total: syllables.length, partial: false, repeat: false }
}

function matchEntry(entry: EngineEntry, input: string, fuzzyInput: string, bonus: number): Candidate | null {
  const base = entry.score + bonus
  if (entry.compact === input || entry.compact.startsWith(input)) {
    const cover = input.length / entry.compact.length
    const aligned = alignPinyin(entry.pinyin, input)
    const exact = entry.compact === input
    let score = base + 160 + (aligned?.partial ? 0 : Math.round(cover * 90))
    if (exact) score += 780
    else if (aligned?.repeat && aligned.full >= 2) score -= 900
    else if (aligned && aligned.full >= 1 && aligned.total === aligned.full + 1) {
      // 前一个音节已经输完，下一个只打了开头：haox 要先出「好像」，而不是单字「好」。
      let extra = aligned.partial ? (aligned.full >= 2 ? 660 : 560) : 820
      if (aligned.partial && entry.score >= 100) extra += 220
      if (entry.score < 64) extra = aligned.partial ? 140 : 30
      score += extra
    }
    return {
      word: entry.word,
      pinyin: entry.pinyin,
      score,
      source: entry.source,
      leftover: '',
      category: entry.category,
      base: entry.score,
    }
  }
  if (input.startsWith(entry.compact)) {
    const leftover = input.slice(entry.compact.length)
    if (leftover && !isPinyinPrefix(leftover)) return null
    return {
      word: entry.word,
      pinyin: entry.pinyin,
      score: base + 240 + entry.compact.length * 14,
      source: entry.source,
      leftover,
      category: entry.category,
      base: entry.score,
    }
  }
  if (input.length >= 2 && entry.initials.length >= 2 && entry.initials.startsWith(input)) {
    const fullBrief = entry.initials === input
    let extra = 0
    if (fullBrief && entry.score >= 180) extra = [...entry.word].length >= 3 && input.length >= 3 ? 640 : 360
    return {
      word: entry.word,
      pinyin: entry.pinyin,
      score: base + 70 + input.length * 18 + extra,
      source: entry.source,
      leftover: '',
      category: entry.category,
      base: entry.score,
    }
  }
  if (fuzzyInput.length >= 3 && entry.fuzzy.startsWith(fuzzyInput)) {
    const full = entry.fuzzy === fuzzyInput
    const cover = fuzzyInput.length / Math.max(1, entry.fuzzy.length)
    const boost = full ? (entry.score >= 80 ? 1000 : 520) : 40
    return {
      word: entry.word,
      pinyin: entry.pinyin,
      score: base + boost + Math.round(cover * 50),
      source: entry.source,
      leftover: '',
      category: entry.category,
      base: entry.score,
    }
  }
  return null
}

function pushMatch(found: Candidate[], entry: EngineEntry, input: string, fuzzyInput: string, bonus: number) {
  const hit = matchEntry(entry, input, fuzzyInput, bonus)
  if (hit) found.push(hit)
}

export function suggest(raw: string, entries: EngineEntry[] | LexiconIndex, context?: IndustryId | SuggestContext): Candidate[] {
  const input = raw.toLowerCase().replace(/[^a-z]/g, '')
  if (!input) return []
  const ctx: SuggestContext = typeof context === 'string' ? { industry: context } : context ?? {}
  const index = resolveIndex(entries)
  const fuzzyInput = fuzzyCompact(input)
  const found: Candidate[] = []
  const memEntries: { item: MemoryWord; entry: EngineEntry }[] = []
  for (const item of ctx.memory ?? []) {
    if (isEmojiText(item.word)) continue
    const entry = asEntry(item.word, item.pinyin, 80, 'memory', 'memory')
    if (entry) memEntries.push({ item, entry })
  }
  // 用户自己打过、词库里没有的词，也要能参与整句拼词。
  const learnedRows = new Map<string, EngineEntry[]>()
  if (input.length >= 4) {
    for (const { item, entry } of memEntries) {
      if ([...item.word].length < 2 || !input.includes(entry.compact)) continue
      const row: EngineEntry = { ...entry, score: 80 + Math.min(130, item.count * 22) }
      const list = learnedRows.get(entry.compact)
      if (list) list.push(row)
      else learnedRows.set(entry.compact, [row])
    }
  }
  found.push(...bestSentences(input, index, ctx.sentence, learnedRows))

  const memoryBonus = new Map<string, number>()
  for (const item of ctx.memory ?? []) memoryBonus.set(item.word, Math.min(260, item.count * 30))
  const prefer = new Set(ctx.prefer ?? [])
  const bonusFor = (entry: EngineEntry) => {
    let bonus = memoryBonus.get(entry.word) ?? 0
    const heat = ctx.hotHeat?.[entry.word] ?? 0
    if (heat) bonus += Math.min(150, Math.round(heat / 5000) + 40)
    if (ctx.industry && ctx.industry !== 'general' && entry.category === ctx.industry) bonus += 170
    if (prefer.has(entry.word)) bonus += 460
    return bonus
  }

  const seen = new Set<EngineEntry>()
  const take = (list: EngineEntry[] | undefined) => {
    if (!list) return
    for (const entry of list) {
      if (seen.has(entry)) continue
      const hit = matchEntry(entry, input, fuzzyInput, bonusFor(entry))
      if (!hit) continue
      seen.add(entry)
      found.push(hit)
    }
  }

  take(index.exact.get(input))
  if (input.length <= 2) take(index.head.get(input))
  const { parts, rest } = splitSyllables(input)
  let acc = ''
  for (const part of parts) {
    acc += part
    take(index.prefix.get(acc))
    if (fuzzyInput !== input) take(index.fuzzy.get(fuzzyCompact(acc)))
  }
  if (parts.length === 0) take(index.head.get(input.slice(0, 1)))
  if (rest || input.length >= 4) take(index.prefix.get(input))
  if (input.length >= 2) take(index.initials.get(input))
  if (fuzzyInput.length >= 3 && fuzzyInput !== input) {
    take(index.exact.get(fuzzyInput))
    take(index.prefix.get(fuzzyInput))
  }
  if (fuzzyInput.length >= 3) take(index.fuzzy.get(fuzzyInput))

  for (const { item, entry } of memEntries) pushMatch(found, entry, input, fuzzyInput, Math.min(260, item.count * 30))
  for (const item of ctx.discovered ?? []) {
    if (isEmojiText(item.word)) continue
    const entry = asEntry(item.word, item.pinyin, 72, 'discover', 'discover')
    if (!entry) continue
    const heat = ctx.hotHeat?.[item.word] ?? 0
    pushMatch(found, entry, input, fuzzyInput, 120 + (heat ? Math.min(150, Math.round(heat / 5000) + 40) : 0))
  }

  const typed = splitSyllables(input)
  const finished = typed.parts.length >= 2 && !typed.rest
  const exactReady = found.some((item) => {
    if (item.leftover || item.category === 'correct' || item.category === 'sentence' || item.category === 'emoji') return false
    if ([...item.word].length < 2) return false
    const compact = item.pinyin.replace(/\s+/g, '')
    const base = item.base ?? 0
    // 整段拼音已经能切成音节时，只有够常用的整词才挡住纠错。
    // 否则「zhonggou」会被「中垢」这类生僻词截住，出不了「中国」。
    if (compact === input) return base >= (finished ? 100 : 40)
    if (finished) return false
    return input.length >= 3 && compact.startsWith(input) && base >= 70
  })
  if (!exactReady && input.length >= 3 && input.length <= 8) {
    const near: Record<string, string> = {
      q: 'wa', w: 'qeas', e: 'wrsd', r: 'etdf', t: 'ryfg', y: 'tugh', u: 'yihj', i: 'uokj', o: 'iplk', p: 'ol',
      a: 'qwsz', s: 'awedxz', d: 'serfcx', f: 'drtgvc', g: 'ftyhbv', h: 'gyujnb', j: 'huiknm', k: 'jiolm', l: 'kop',
      z: 'asx', x: 'zsdc', c: 'xdfv', v: 'cfgb', b: 'vghn', n: 'bhjm', m: 'njk',
    }
    const ranked = [...found].sort((a, b) => b.score - a.score)
    const rawBest = ranked.find((item) => item.category !== 'correct')
    const rawCompact = rawBest ? rawBest.pinyin.replace(/\s+/g, '') : ''
    const anchored = Boolean(
      rawBest &&
      rawBest.category !== 'sentence' &&
      [...rawBest.word].length >= 2 &&
      rawCompact.length > input.length &&
      rawCompact.startsWith(input),
    )
    const fixes = new Map<string, { entry: EngineEntry; penalty: number }>()
    const note = (edit: string, penalty: number, minScore = 80) => {
      if (!edit || edit === input || edit.length < 2 || Math.abs(edit.length - input.length) > 1) return
      const rows = index.exact.get(edit)
      if (!rows) return
      let best: EngineEntry | null = null
      for (const entry of rows) {
        if (!best || entry.score > best.score) best = entry
      }
      if (!best || best.score < minScore || [...best.word].length < 2) return
      const prev = fixes.get(best.word)
      if (!prev || penalty < prev.penalty) fixes.set(best.word, { entry: best, penalty })
    }
    for (let i = 0; i <= input.length; i += 1) {
      if (i < input.length) {
        note(input.slice(0, i) + input.slice(i + 1), 90, 80)
        if (i + 1 < input.length) note(input.slice(0, i) + input[i + 1] + input[i] + input.slice(i + 2), 35, 80)
      }
      const neighbors = near[input[Math.min(i, input.length - 1)]] ?? ''
      for (const ch of neighbors) {
        if (i < input.length && ch !== input[i]) note(input.slice(0, i) + ch + input.slice(i + 1), 60, 80)
      }
    }
    const chosen = [...fixes.values()].sort((a, b) => b.entry.score - a.entry.score || a.penalty - b.penalty).slice(0, 8)
    for (const fix of chosen) {
      const compact = fix.entry.compact
      let shared = 0
      while (shared < input.length && shared < compact.length && input[shared] === compact[shared]) shared += 1
      let score = fix.entry.score + bonusFor(fix.entry) + 1080 - fix.penalty + shared * 6
      if (fix.penalty <= 35 && fix.entry.score >= 160) score += 260
      if (compact.startsWith(input)) score += 90
      if (anchored && rawBest && score >= rawBest.score) score = rawBest.score - 1
      found.push({
        word: fix.entry.word,
        pinyin: fix.entry.pinyin,
        score,
        source: fix.entry.source,
        leftover: '',
        category: 'correct',
        base: fix.entry.score,
      })
    }
  }

  found.sort((a, b) => b.score - a.score || (b.base ?? 0) - (a.base ?? 0) || a.word.length - b.word.length)
  const early = pickEarlyPhrases(input, found)
  const used = new Set<string>()
  const unique: Candidate[] = []
  for (const item of found) {
    const key = `${item.word}|${item.leftover}`
    if (used.has(key)) continue
    used.add(key)
    unique.push(item)
    if (unique.length >= 48) break
  }
  const ranked = polishCandidates(input, preferExact(input, preferLiteral(input, preferOmission(input, preferRealWord(input, preferFinishedWord(input, unique))))), index.common)
  const listed = bestListedPhrase(input, ranked, ctx.memory ?? [])
  const whole = ranked.find((item) => item.category === 'sentence' && compactOf(item) === input && [...item.word].length >= 4)
  const ordered = listed
    ? [listed, ...ranked.filter((item) => item !== listed)]
    : whole
      ? [whole, ...ranked.filter((item) => item !== whole)]
      : ranked
  return preferRemembered(input, preferEarlyPhrase(input, ordered, early), ctx.memory ?? [])
}

function rememberedCandidate(item: MemoryWord, list: Candidate[]): Candidate {
  const found = list.find((row) => row.word === item.word && !row.leftover)
  return {
    word: item.word,
    pinyin: item.pinyin,
    score: found?.score ?? 1_000_000,
    source: found?.source ?? 'memory',
    leftover: '',
    category: item.made ? 'phrase' : (found?.category && found.category !== 'memory' ? found.category : 'phrase'),
    base: found?.base ?? 240,
    made: Boolean(item.made),
  }
}

function preferRemembered(input: string, list: Candidate[], memory: MemoryWord[]) {
  if (!input || !memory.length) return list
  const { parts, rest } = splitSyllables(input)
  const first = parts[0] || ''
  const syllableOn = Boolean(first) && input.length >= first.length
  const onlyFirst = parts.length === 1 && rest.length === 0
  const typingOn = parts.length >= 1 && rest.length > 0 && input.length >= 3
  let singleUsed = 0
  for (const item of memory) {
    const compact = String(item.pinyin || '').replace(/\s+/g, '').toLowerCase()
    if (compact === input && [...item.word].length === 1 && item.lastUsed > singleUsed) singleUsed = item.lastUsed
  }
  let best: MemoryWord | null = null
  let rank = 0
  let runner: MemoryWord | null = null
  for (const item of memory) {
    const compact = String(item.pinyin || '').replace(/\s+/g, '').toLowerCase()
    const chars = [...item.word].length
    if (!compact || !chars) continue
    const exactWord = compact === input && chars >= 2
    const madePrefix = Boolean(item.made) && chars >= 2 && syllableOn && compact.startsWith(input)
    const typingPrefix = typingOn && chars >= 2 && compact.startsWith(input)
    const newerThan = (prev: MemoryWord | null) => !prev || item.lastUsed > prev.lastUsed || (item.lastUsed === prev.lastUsed && item.count > prev.count)
    if (exactWord || typingPrefix || (madePrefix && !(onlyFirst && item.lastUsed < singleUsed))) {
      const kind = exactWord ? 3 : 2
      if (!best || kind > rank || (kind === rank && newerThan(best))) {
        best = item
        rank = kind
      }
    } else if (madePrefix && onlyFirst && newerThan(runner)) runner = item
  }
  const chosen = best ? rememberedCandidate(best, list) : null
  const placed = chosen ? [chosen, ...list.filter((item) => item.word !== chosen.word)] : list.slice()
  if (!runner || runner.word === chosen?.word) return placed
  const extra = rememberedCandidate(runner, placed)
  const followed = placed.filter((item) => item.word !== extra.word)
  followed.splice(Math.min(1, followed.length), 0, extra)
  return followed
}

function bestListedPhrase(input: string, list: Candidate[], memory: { word: string; pinyin: string; count: number; lastUsed: number }[] = []) {
  const learned = new Map<string, { count: number; lastUsed: number }>()
  for (const item of memory) {
    const compact = String(item.pinyin || '').replace(/\s+/g, '')
    if (compact !== input) continue
    const prev = learned.get(item.word)
    if (!prev || item.lastUsed > prev.lastUsed || (item.lastUsed === prev.lastUsed && item.count > prev.count)) {
      learned.set(item.word, { count: item.count, lastUsed: item.lastUsed })
    }
  }
  let best: Candidate | null = null
  let bestLearn: { count: number; lastUsed: number } | null = null
  for (const item of list) {
    if (item.leftover || item.category === 'sentence' || item.category === 'correct' || item.category === 'emoji') continue
    if (compactOf(item) !== input) continue
    const known = learned.get(item.word)
    if ([...item.word].length < 2 && !known) continue
    if (known) {
      if (!bestLearn || known.lastUsed > bestLearn.lastUsed || (known.lastUsed === bestLearn.lastUsed && known.count > bestLearn.count)) {
        best = item
        bestLearn = known
      }
      continue
    }
    if (bestLearn) continue
    if ((item.base ?? 0) < 30) continue
    if (!best || (item.base ?? 0) > (best.base ?? 0) || ((item.base ?? 0) === (best.base ?? 0) && item.score > best.score)) best = item
  }
  return best
}

function nearlyDone(item: Candidate, input: string) {
  const compact = compactOf(item)
  if (!compact.startsWith(input) || compact === input) return false
  const aligned = alignPinyin(item.pinyin, input)
  if (!aligned || aligned.repeat) return false
  const left = aligned.total - aligned.full
  return left >= 1 && left <= 1
}

function pickEarlyPhrases(input: string, list: Candidate[]) {
  if (input.length < 2) return []
  const picked: { item: Candidate; base: number }[] = []
  const seen = new Set<string>()
  for (const item of list) {
    if (item.category === 'correct' || item.category === 'sentence' || item.category === 'emoji') continue
    const size = [...item.word].length
    if (size < 3 || size > 8 || seen.has(item.word)) continue
    const base = item.base ?? 0
    if (base < 190) continue
    const compact = compactOf(item)
    const initials = item.pinyin.split(/\s+/).filter(Boolean).map((part) => part[0] || '').join('')
    const aligned = compact.startsWith(input) ? alignPinyin(item.pinyin, input) : null
    const byPinyin = Boolean(aligned && aligned.full >= 1 && aligned.total > aligned.full && !aligned.repeat)
    const byBrief = input.length <= 4 && initials.startsWith(input) && initials.length > input.length && base >= 210
    if (!byPinyin && !byBrief) continue
    seen.add(item.word)
    picked.push({ item, base })
  }
  picked.sort((a, b) => b.base - a.base || [...a.item.word].length - [...b.item.word].length)
  return picked.slice(0, 2).map((row) => row.item)
}

function preferEarlyPhrase(input: string, unique: Candidate[], picked: Candidate[]) {
  if (!picked.length) return unique
  const pending = picked.slice(0, 2).filter((item) => {
    const at = unique.findIndex((row) => row.word === item.word && row.pinyin === item.pinyin)
    return at < 0 || at > 2
  })
  if (!pending.length) return unique
  const rest = unique.filter((item) => !pending.some((chosen) => chosen.word === item.word && chosen.pinyin === item.pinyin))
  const leader = rest[0]
  const best = pending[0]
  const leaderExact = Boolean(leader && compactOf(leader) === input && [...leader.word].length >= 2 && (leader.base ?? 0) >= 30)
  let slot = 1
  if (
    leader &&
    best &&
    !leaderExact &&
    compactOf(best).startsWith(input) &&
    [...best.word].length >= [...leader.word].length &&
    (leader.base ?? 0) < 220 &&
    (best.base ?? 0) >= (leader.base ?? 0) + 24
  ) {
    slot = 0
  }
  rest.splice(Math.min(slot, rest.length), 0, ...pending)
  return rest
}

function preferExact(input: string, unique: Candidate[]) {
  let exact: Candidate | null = null
  for (const item of unique) {
    if (item.category === 'correct' || item.category === 'sentence') continue
    if (compactOf(item) !== input || [...item.word].length < 2 || (item.base ?? 0) < 80) continue
    if (!exact || (item.base ?? 0) > (exact.base ?? 0)) exact = item
  }
  if (!exact) return unique
  const leader = unique[0]
  if (!leader || leader === exact || leader.category === 'correct') return unique
  const leaderCompact = compactOf(leader)
  if (leaderCompact === input || leaderCompact.startsWith(input) || input.startsWith(leaderCompact)) return unique
  if ((exact.base ?? 0) + 24 < (leader.base ?? 0)) return unique
  return [exact, ...unique.filter((item) => item !== exact)]
}

function preferLiteral(input: string, unique: Candidate[]) {
  const literal = unique.find((item) => item.category !== 'correct' && item.category !== 'sentence' && compactOf(item) === input && [...item.word].length >= 2 && (item.base ?? 0) >= 80)
  if (!literal) return unique
  const leader = unique[0]
  if (!leader || leader === literal || leader.category !== 'correct') return unique
  const leaderCompact = compactOf(leader)
  const omittedOne = leaderCompact.startsWith(input) && leaderCompact.length === input.length + 1 && (leader.base ?? 0) >= (literal.base ?? 0) + 40
  if (omittedOne) return unique
  return [literal, ...unique.filter((item) => item !== literal)]
}

function preferOmission(input: string, unique: Candidate[]) {
  const leader = unique[0]
  if (!leader || compactOf(leader) !== input) return unique
  const leaderBase = leader.base ?? 0
  const better = unique.find((item) => {
    const compact = compactOf(item)
    return compact.startsWith(input) && compact.length === input.length + 1 && (item.base ?? 0) >= leaderBase + 40
  })
  if (!better) return unique
  return [better, ...unique.filter((item) => item !== better)]
}

function polishCandidates(input: string, unique: Candidate[], common: Set<string>) {
  const familiar = (word: string) => {
    for (const ch of word) if (!common.has(ch)) return false
    return true
  }
  const normal: Candidate[] = []
  const rare: Candidate[] = []
  for (const item of unique) {
    if (item.category === 'emoji' || familiar(item.word)) normal.push(item)
    else rare.push(item)
  }
  let pool = normal.length ? normal : unique.slice()
  const solid = pool.find((item) => item.category !== 'memory' && item.category !== 'sentence' && [...item.word].length >= 2)
  if (solid) {
    pool = pool.filter((item) => item.category !== 'memory' || !item.pinyin.split(/\s+/).some((part) => part.length < 2))
  }
  const weak: Candidate[] = []
  const bestExact = pool.find((item) => item.pinyin.replace(/\s+/g, '') === input && [...item.word].length >= 2 && (item.base ?? 0) >= 160)
  if (bestExact) {
    const keep: Candidate[] = []
    const floor = (bestExact.base ?? 0) - 40
    for (const item of pool) {
      const compact = item.pinyin.replace(/\s+/g, '')
      if (item !== bestExact && item.category !== 'game' && compact === input && [...item.word].length >= 2 && (item.base ?? 0) <= floor) weak.push(item)
      else keep.push(item)
    }
    pool = keep
  }
  const top = pool[0]
  const topCompact = top ? top.pinyin.replace(/\s+/g, '') : ''
  if (!top || topCompact !== input || [...top.word].length < 2) return [...pool, ...rare, ...weak]
  const head: Candidate[] = []
  const fixes: Candidate[] = []
  for (const item of pool) {
    const compact = item.pinyin.replace(/\s+/g, '')
    if (item !== top && item.category === 'correct' && compact !== input) fixes.push(item)
    else head.push(item)
  }
  return [...head, ...fixes, ...rare, ...weak]
}

function preferRealWord(input: string, unique: Candidate[]) {
  const leader = unique[0]
  if (!leader || (leader.category !== 'memory' && leader.category !== 'sentence')) return unique
  if (leader.category === 'sentence' && compactOf(leader) === input && [...leader.word].length >= 4) return unique
  const real = unique.find((item) => item.category !== 'memory' && item.category !== 'sentence')
  if (!real || real.score + 50 < leader.score) return unique
  return [real, ...unique.filter((item) => item !== real)]
}

function isEmojiText(word: string) {
  return /\p{Extended_Pictographic}/u.test(word)
}

function compactOf(item: Candidate) {
  return item.pinyin.replace(/\s+/g, '')
}

function repeatsFinishedWord(item: Candidate, input: string) {
  const aligned = alignPinyin(item.pinyin, input)
  return Boolean(aligned?.repeat)
}

function preferFinishedWord(input: string, unique: Candidate[]) {
  const phrases = unique.filter((item) => !item.leftover && compactOf(item) === input && [...item.word].length >= 2)
  phrases.sort((a, b) => b.score - a.score)
  const finished = phrases[0]
  const leader = unique[0]
  const leaderCompact = leader ? compactOf(leader) : ''
  const leaderExtends = Boolean(finished && leader && leader !== finished && leaderCompact.startsWith(input) && leaderCompact.length > input.length)
  const extra = leaderExtends ? leaderCompact.slice(input.length) : ''
  const particle = /^(de|le|zhe|guo|ne|ma|ba|a|ya|la)+$/.test(extra)
  const finishedBase = finished?.base ?? 0
  const leaderBase = leader?.base ?? 0
  const extensionMuchCommoner = leaderBase >= finishedBase + 36
  if (finished && leaderExtends && !extensionMuchCommoner && (finished.score + 24 >= (leader?.score ?? 0) || particle || finishedBase >= leaderBase)) {
    const chosen = new Set([finished])
    const extensions: Candidate[] = []
    const others: Candidate[] = []
    for (const item of unique) {
      if (chosen.has(item)) continue
      const compact = compactOf(item)
      if (compact.length > input.length && compact.startsWith(input)) {
        if (repeatsFinishedWord(item, input) || extensions.length >= 2) continue
        extensions.push(item)
        continue
      }
      others.push(item)
    }
    return [finished, ...others, ...extensions]
  }
  const best = unique[0]?.score ?? 0
  const exact = unique.filter((item) => compactOf(item) === input && item.score >= best)
  if (!exact.length) return unique
  const chosen = new Set(exact)
  const extensions: Candidate[] = []
  const others: Candidate[] = []
  for (const item of unique) {
    if (chosen.has(item)) continue
    const compact = compactOf(item)
    if (compact.length > input.length && compact.startsWith(input)) {
      if (repeatsFinishedWord(item, input) || extensions.length >= 2) continue
      extensions.push(item)
      continue
    }
    others.push(item)
  }
  return [...exact, ...others, ...extensions]
}
