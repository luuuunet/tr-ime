/**
 * Unified Personal Language Model (User LM).
 *
 * Bridges existing %APPDATA%\TRIME\habit.json (via createHabit) and pairs.json
 * into ONE calibrated log10 probability boost interface for the decoder and ranker.
 * Replaces the old conflict between ime.ts memory ranking and 3x habit.apply passes.
 */

function compactOf(pinyin) {
  return String(pinyin || '').replace(/[^a-z]/gi, '').toLowerCase()
}

function hanChars(text) {
  return [...String(text || '')].filter((ch) => ch >= '\u4e00' && ch <= '\u9fff')
}

export function createUserLM({ habit, getPairs, enabled = () => true }) {
  // Fast inverted index: compact pinyin -> Map<word, { word, pinyin, compact, len }>
  // Maintained incrementally whenever note() or seed() is called.
  const byCode = new Map()

  function indexWord(word, pinyin) {
    const cleanPy = String(pinyin || '').trim().toLowerCase()
    if (!word || !cleanPy || !/^[a-z ]+$/.test(cleanPy)) return
    const len = [...word].length
    if (len < 2 || len > 12) return
    const syls = cleanPy.split(/\s+/).filter(Boolean)
    // Reject corrupted memory rows whose syllable count doesn't match character count
    if (syls.length !== len) return
    const compact = syls.join('')
    if (!compact) return
    let bucket = byCode.get(compact)
    if (!bucket) {
      bucket = new Map()
      byCode.set(compact, bucket)
    }
    bucket.set(word, { word, pinyin: cleanPy, compact, len })
  }

  function seedFromMemory(memoryRows) {
    if (!Array.isArray(memoryRows)) return
    for (const row of memoryRows) {
      if (row?.word && row?.pinyin) indexWord(row.word, row.pinyin)
    }
  }

  function note(word, typed, pinyin) {
    if (!enabled()) return
    habit.note(word, typed, pinyin)
    if (word && pinyin) indexWord(word, pinyin)
  }

  /**
   * 个人习惯加分，和词频、3-gram 用同一把 log10 尺子。
   * 这个读音上选过的字/词必须能盖过「比 / 币」这种读音常用度差距：
   * 选一次只往前靠，选到两三次就要排到没选过的同音字前面。
   * 还没打完的前缀、简拼加分保持较小，避免半截拼音抢走「我想」。
   * 整句里只是见过这个词、并不是这个读音选的，最多 +0.65。
   */
  function wordBoost(word, input = '', lookupCache = null) {
    if (!word || !enabled()) return 0
    let boost = 0
    if (input) {
      const hit = lookupCache?.get(word)
      if (hit) {
        if (hit.kind === 'code' || hit.kind === 'exact') {
          // 读音常用度能拉开 2 分以上（比 184 万 vs 币 10 万）。
          // 只靠 log 加分，选过十几次的「币」仍然压不过也选过的「比」。
          // 选满两次以后，按选择次数再加一档，次数明显更多的同音字排到前面。
          boost = Math.min(5.4, 1.35 + Math.log10(1 + hit.weight) * 2.15)
          if (hit.weight >= 1.5) boost += Math.min(24, hit.weight * 1.6)
        } else if (hit.kind === 'prefix') {
          boost = Math.min(1.4, 0.25 + Math.log10(1 + hit.weight) * 0.85)
        } else if (hit.kind === 'brief') {
          boost = Math.min(1.1, 0.2 + Math.log10(1 + hit.weight) * 0.7)
        }
      }
    }
    if (!boost) {
      const s = habit.strength(word)
      if (s >= 0.6) boost = Math.min(0.65, Math.log10(1 + s) * 0.4)
    }
    return boost
  }

  /**
   * Calibrated log10 bigram boost from user's pairs.json.
   */
  function pairBoost(prevText, word) {
    if (!prevText || !word) return 0
    const pairs = getPairs()
    if (!pairs) return 0
    const chars = hanChars(prevText)
    if (!chars.length) return 0
    const last = chars[chars.length - 1]
    const keys = chars.length >= 2 ? [chars.slice(-2).join(''), last] : [last]
    for (const key of keys) {
      const list = pairs[key]
      if (!Array.isArray(list)) continue
      const hit = list.find((item) => item && item.word === word)
      if (hit && hit.count > 0) {
        return Math.min(1.25, Math.log10(1 + hit.count * 1.5) * 0.75)
      }
    }
    return 0
  }

  /**
   * Lookup habitual candidates for `input` as a Map<word, hit> for O(1) scoring in Ranker.
   */
  function lookupMap(input, { singleOnly = false, limit = 8 } = {}) {
    const map = new Map()
    if (!input || !enabled()) return map
    const hits = habit.lookup(input, { singleOnly, limit })
    for (const hit of hits) {
      map.set(hit.word, hit)
      if (hit.pinyin) indexWord(hit.word, hit.pinyin)
    }
    return map
  }

  /**
   * User-learned multi-char words matching exact compact pinyin (for Viterbi OOV words).
   */
  function userWordsForCode(code) {
    const bucket = byCode.get(code)
    return bucket ? [...bucket.values()] : []
  }

  /**
   * Top learned next words from pairs.json for context prediction.
   */
  function topNext(prevText, limit = 8) {
    const pairs = getPairs()
    if (!pairs || !prevText) return []
    const chars = hanChars(prevText)
    if (!chars.length) return []
    const last = chars[chars.length - 1]
    const keys = chars.length >= 2 ? [chars.slice(-2).join(''), last] : [last]
    const seen = new Set()
    const out = []
    for (const key of keys) {
      const list = pairs[key]
      if (!Array.isArray(list)) continue
      for (const item of list) {
        if (!item?.word || seen.has(item.word)) continue
        seen.add(item.word)
        out.push({ word: item.word, count: item.count || 1 })
        if (out.length >= limit) return out
      }
    }
    return out
  }

  return {
    note,
    seedFromMemory,
    wordBoost,
    pairBoost,
    lookupMap,
    userWordsForCode,
    topNext,
    strength: (word) => habit.strength(word),
    flush: () => habit.flush(),
  }
}
