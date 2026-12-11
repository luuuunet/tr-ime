import { baseFuzzyKey, isSyllable } from './lattice.mjs'

function isHanChar(ch) {
  const code = ch.codePointAt(0)
  return (code >= 0x3400 && code <= 0x9fff)
    || (code >= 0xf900 && code <= 0xfaff)
    || (code >= 0x20000 && code <= 0x2ebef)
}

export function isPureHan(word) {
  const chars = [...String(word || '')]
  return chars.length > 0 && chars.every(isHanChar)
}

/**
 * Build unified Pinyin Lexicon aligned to the 3-gram Language Model.
 *
 * Replaces the old multi-tier score + dailyRank conflict with ONE log10 prior
 * scale, and replaces slow JS prefix maps (~28s) with a sorted prefix array (<1s).
 */
export function buildLexicon({ rows, syllableChars, modernBoost = new Map(), dailyRank = new Map(), lm, userRows = [] }) {
  const started = Date.now()

  // 1. Compute per-character total reading weight across syllables so polyphones
  //    get exact log10 P(syllable | char) reading penalty in Viterbi.
  const charTotalWeight = new Map()
  for (const [, list] of syllableChars) {
    for (const item of list) {
      const w = item.weight > 0 ? item.weight : 0
      if (w > 0) charTotalWeight.set(item.word, (charTotalWeight.get(item.word) || 0) + w)
    }
  }

  const charsBySyl = new Map()
  for (const [syl, list] of syllableChars) {
    const out = []
    const topWeight = list.length && list[0].weight > 0 ? list[0].weight : 1
    for (let i = 0; i < list.length; i += 1) {
      const item = list[i]
      const ch = item.word
      const lmId = lm.id(ch)
      const lmProb = lmId >= 0 ? lm.unigram(lmId) : -6.6
      const w = item.weight > 0 ? item.weight : 0
      const totalW = charTotalWeight.get(ch) || 0
      let readingPenalty = 0
      if (w > 0 && totalW > 0) {
        const ratio = w / totalW
        // Unclamped down to 0.0003 (-3.5 log10) so archaic readings like 说(yue) or 车(ju)
        // never hijack modern sentences like 下个星期再约吧.
        readingPenalty = Math.log10(Math.max(0.0003, ratio))
      } else if (i >= 12) {
        // Unweighted rare/traditional character from pinyin.txt
        readingPenalty = -3.2
      } else {
        readingPenalty = -1.6
      }
      // Reading-weighted rank score for single-syllable sorting (preserves 8105 reading order!)
      const relWeight = w > 0 ? Math.log10((w + 1) / (topWeight + 1)) : -4.5 - i * 0.01
      const common = w >= 200 || (i < 16 && lmProb >= -5.2)
      out.push({
        word: ch,
        pinyin: syl,
        compact: syl,
        lmId,
        lmProb,
        prior: lmProb + readingPenalty,
        readingPenalty,
        readingScore: relWeight,
        weight: w,
        common,
        category: 'common',
      })
    }
    charsBySyl.set(syl, out)
  }

  // 2. Index multi-character words (and single-char fallback rows) with unified log10 prior.
  //    Store per (compactPinyin, word) so multi-reading words keep all valid readings.
  const exact = new Map()
  const fuzzy = new Map()
  const brief = new Map()
  const wordInfo = new Map()

  const charLMScore = (word, len) => {
    if (len < 2 || len > 3) return -99
    let p2 = -1
    let p1 = lm.bosId
    let s = 0
    for (const ch of word) {
      const id = lm.id(ch)
      if (id < 0) return -99
      s += p1 === lm.bosId ? lm.unigram(id) : lm.trigram(p2, p1, id)
      p2 = p1
      p1 = id
    }
    return s
  }

  const computePrior = (word, freq, len) => {
    const lmId = lm.id(word)
    let prior
    if (lmId >= 0) {
      prior = lm.unigram(lmId)
    } else {
      const rank = dailyRank.get(word)
      if (rank !== undefined && rank < 60000) {
        prior = Math.max(-6.2, -2.75 - Math.log10(rank + 1) * 0.92 - Math.max(0, len - 2) * 0.55)
      } else {
        // OOV dictionary entry: scale cost by character length so 3-4 char OOV
        // phrases (e.g. 你们哪边, 我会) never get a free lunch over real 2-word trigrams!
        const freqTerm = Math.max(-0.5, Math.min(0.8, (freq - 100) / 220))
        prior = -5.65 - (len - 1) * 1.15 + freqTerm
      }
    }
    // Modern / everyday chat words floor boost (only raises, never lowers)
    const mod = modernBoost.get(word)
    if (mod) {
      // Map modern @freq (180..235) cleanly onto realistic everyday log10 prior (-4.9..-3.65)
      let floor
      if (mod.rank !== null && mod.rank !== undefined && mod.rank < 0) {
        floor = len <= 2 ? -3.65 : -4.05
      } else if (mod.freq >= 215) {
        floor = len <= 2 ? -4.15 : -4.45
      } else if (mod.freq >= 195) {
        floor = len <= 2 ? -4.55 : -4.8
      } else {
        floor = -5.1
      }
      if (prior < floor) prior = floor
    }
    // Some super-common compositional words (你好, 是不是) are segmented into chars in lm.bin,
    // making their single-token unigram tiny (-6.2) even though P(你,好) / P(是,不,是) is huge.
    // Keep `prior` pure for sentence beamDecode, and compute `lookupPrior` for brief/prefix/typo/omission.
    let lookupPrior = prior
    if (len >= 2 && len <= 3 && prior < -4.4 && (freq >= 120 || mod || dailyRank.has(word))) {
      const cs = charLMScore(word, len)
      if (cs >= -5.35) {
        lookupPrior = Math.max(lookupPrior, cs + 0.98)
      }
    }
    // 词库里很常见、但新闻语料没把它收成一个词的说法（我觉得、不知道），简拼也要能查到。
    if (freq >= 180 && len >= 2 && len <= 4 && lookupPrior < -4.3) {
      lookupPrior = -4.05 - Math.max(0, len - 2) * 0.22
    }
    return { lmId, prior, lookupPrior }
  }

  let wordCount = 0
  let commonCount = 0
  // Rare dictionary and imported words are exact-match only. They stay out of
  // the prefix, brief, and fuzzy indexes so they cannot crowd out 我想 mid-typing,
  // and they are not stored as full candidate objects.
  const rare = new Map()
  const packRare = (word, prior, pinyin, category) => `${word}\t${prior}\t${pinyin}\t${category || 'phrase'}`
  const unpackRare = (packed) => {
    const tab1 = packed.indexOf('\t')
    const tab2 = packed.indexOf('\t', tab1 + 1)
    const tab3 = packed.indexOf('\t', tab2 + 1)
    return {
      pinyin: packed.slice(tab2 + 1, tab3),
      category: packed.slice(tab3 + 1) || 'phrase',
      words: [packed.slice(0, tab1)],
      priors: [Number(packed.slice(tab1 + 1, tab2))],
    }
  }
  const pushRare = (compact, pinyin, word, prior, category) => {
    const prev = rare.get(compact)
    if (prev === undefined) {
      rare.set(compact, packRare(word, prior, pinyin, category))
      wordCount += 1
      return
    }
    let bucket = prev
    if (typeof prev === 'string') {
      bucket = unpackRare(prev)
      rare.set(compact, bucket)
    }
    const at = bucket.words.indexOf(word)
    if (at >= 0) {
      if (prior > bucket.priors[at]) bucket.priors[at] = prior
      return
    }
    bucket.words.push(word)
    bucket.priors.push(prior)
    wordCount += 1
  }
  for (let rowIndex = 0; rowIndex < rows.length; rowIndex += 1) {
    const row = rows[rowIndex]
    rows[rowIndex] = null
    const word = String(row[0] || '').trim()
    const pinyin = String(row[1] || '').trim().toLowerCase()
    const freq = Number(row[2]) || 80
    const category = String(row[4] || 'common')
    const chars = [...word]
    if (chars.length < 2 || chars.length > 16) continue
    if (!isPureHan(word)) continue
    const syls = pinyin.split(/\s+/).filter(Boolean)
    if (syls.length !== chars.length || syls.some((s) => !isSyllable(s))) continue

    const compact = syls.join('')
    const { lmId, prior, lookupPrior } = computePrior(word, freq, chars.length)
    const inLM = lmId >= 0 && prior > -6.15
    const rank = dailyRank.get(word)
    const isModern = modernBoost.has(word)
    const common = isModern || (inLM && prior >= -5.55) || lookupPrior >= -4.6 || (rank !== undefined && rank <= 35000)
    const topWord = isModern || (inLM && prior >= -4.6) || lookupPrior >= -3.1 || (rank !== undefined && rank <= 3000)

    if (!common) {
      pushRare(compact, pinyin, word, prior, category)
      continue
    }
    commonCount += 1
    const entry = {
      word,
      pinyin,
      compact,
      initials: syls.map((s) => s[0]).join(''),
      len: chars.length,
      lmId,
      prior,
      lookupPrior,
      freq,
      common,
      topWord,
      isModern,
      category,
    }

    let list = exact.get(compact)
    if (!list) {
      list = [entry]
      exact.set(compact, list)
      wordCount += 1
    } else {
      const dup = list.findIndex((e) => e.word === word)
      if (dup >= 0) {
        if (entry.lookupPrior > list[dup].lookupPrior) list[dup] = entry
      } else {
        list.push(entry)
        wordCount += 1
      }
    }

    const prevInfo = wordInfo.get(word)
    if (!prevInfo || entry.lookupPrior > prevInfo.lookupPrior) wordInfo.set(word, entry)
  }

  // Sort exact buckets by lookupPrior descending
  for (const list of exact.values()) {
    if (list.length > 1) list.sort((a, b) => b.lookupPrior - a.lookupPrior || b.prior - a.prior || a.len - b.len)
  }

  // Imported jargon stays exact-only. A full pinyin still finds it; a prefix does not.
  for (const row of userRows) {
    const word = String(row.word || '').trim()
    const pinyin = String(row.pinyin || '').trim().toLowerCase()
    if (!word || wordInfo.has(word)) continue
    const chars = [...word]
    if (chars.length < 2 || chars.length > 7) continue
    if (!isPureHan(word)) continue
    const syls = pinyin.split(/\s+/).filter(Boolean)
    if (syls.length !== chars.length || syls.some((s) => !isSyllable(s))) continue
    const freqTerm = Math.max(-0.5, Math.min(0.8, 50 / 220))
    const prior = -5.65 - (chars.length - 1) * 1.15 + freqTerm
    pushRare(syls.join(''), pinyin, word, prior, 'phrase')
  }
  const rareEntries = []
  for (const [compact, bucket] of rare) {
    if (typeof bucket === 'string') {
      rareEntries.push([compact, bucket])
      continue
    }
    const order = bucket.priors.map((_, index) => index)
    order.sort((a, b) => bucket.priors[b] - bucket.priors[a] || a - b)
    const limit = Math.min(12, order.length)
    const fields = []
    for (let i = 0; i < limit; i += 1) {
      fields.push(bucket.words[order[i]], String(bucket.priors[order[i]]))
    }
    fields.push(bucket.pinyin, bucket.category || 'phrase')
    rareEntries.push([compact, fields.join('\t')])
  }
  rare.clear()
  rareEntries.sort((a, b) => (a[0] < b[0] ? -1 : a[0] > b[0] ? 1 : 0))
  const rareOffsets = new Uint32Array(rareEntries.length)
  const rareParts = new Array(rareEntries.length)
  let rarePos = 0
  for (let i = 0; i < rareEntries.length; i += 1) {
    rareOffsets[i] = rarePos
    const record = `${rareEntries[i][0]}\t${rareEntries[i][1]}\n`
    rareParts[i] = record
    rarePos += record.length
  }
  const rareBlob = rareParts.join('')
  rareEntries.length = 0
  rareParts.length = 0
  const parseRare = (payload) => {
    const parts = payload.split('\t')
    const category = parts.pop() || 'phrase'
    const pinyin = parts.pop() || ''
    const words = []
    const priors = []
    for (let i = 0; i + 1 < parts.length; i += 2) {
      words.push(parts[i])
      priors.push(Number(parts[i + 1]))
    }
    return { pinyin, category, words, priors }
  }
  const findRare = (code) => {
    let lo = 0
    let hi = rareOffsets.length
    while (lo < hi) {
      const mid = (lo + hi) >>> 1
      const start = rareOffsets[mid]
      let p = start
      let i = 0
      let cmp = 0
      while (i < code.length && rareBlob[p] !== '\t') {
        if (rareBlob[p] !== code[i]) {
          cmp = rareBlob[p] < code[i] ? -1 : 1
          break
        }
        i += 1
        p += 1
      }
      if (cmp === 0) {
        if (i === code.length && rareBlob[p] === '\t') cmp = 0
        else if (i === code.length) cmp = 1
        else cmp = -1
      }
      if (cmp < 0) lo = mid + 1
      else hi = mid
    }
    if (lo >= rareOffsets.length) return null
    const start = rareOffsets[lo]
    let p = start
    let i = 0
    while (i < code.length && rareBlob[p] === code[i]) {
      i += 1
      p += 1
    }
    if (i !== code.length || rareBlob[p] !== '\t') return null
    const lineEnd = rareBlob.indexOf('\n', p)
    return parseRare(rareBlob.slice(p + 1, lineEnd))
  }

  // 3. Build compact fuzzy, brief, and sorted prefix-key indexes over COMMON words only.
  //    Keeps index build <1s and prevents obscure villages from polluting fuzzy/prefix matches.
  const prefixKeySet = []
  for (const [compact, list] of exact) {
    let hasCommon = false
    for (const entry of list) {
      if (!entry.common && entry.prior < -5.65) continue
      hasCommon = true
      if (entry.len <= 4) {
        const fk = baseFuzzyKey(compact)
        let fl = fuzzy.get(fk)
        if (!fl) {
          fl = []
          fuzzy.set(fk, fl)
        }
        fl.push(entry)
      }
      if (entry.len >= 2 && entry.len <= 6 && (entry.lookupPrior >= -5.35 || entry.isModern)) {
        const bk = entry.initials
        let bl = brief.get(bk)
        if (!bl) {
          bl = []
          brief.set(bk, bl)
        }
        bl.push(entry)
      }
    }
    if (hasCommon && compact.length <= 18) prefixKeySet.push(compact)
  }

  for (const [fk, list] of fuzzy) {
    list.sort((a, b) => b.lookupPrior - a.lookupPrior || b.prior - a.prior || a.len - b.len)
    if (list.length > 32) fuzzy.set(fk, list.slice(0, 32))
  }
  for (const [bk, list] of brief) {
    list.sort((a, b) => b.lookupPrior - a.lookupPrior || b.prior - a.prior || a.len - b.len)
    if (list.length > 24) brief.set(bk, list.slice(0, 24))
  }
  prefixKeySet.sort()

  // O(log N) binary-search prefix lookup over sorted common compact keys
  function prefixEntries(prefix, limit = 60) {
    if (!prefix) return []
    let lo = 0
    let hi = prefixKeySet.length
    while (lo < hi) {
      const mid = (lo + hi) >>> 1
      if (prefixKeySet[mid] < prefix) lo = mid + 1
      else hi = mid
    }
    const out = []
    for (let i = lo; i < prefixKeySet.length; i += 1) {
      const key = prefixKeySet[i]
      if (!key.startsWith(prefix)) break
      const list = exact.get(key)
      if (!list) continue
      for (const entry of list) {
        if (!entry.common && entry.prior < -5.5) break
        out.push(entry)
        if (out.length >= limit * 3) break
      }
      if (out.length >= limit * 3) break
    }
    out.sort((a, b) => b.prior - a.prior || a.len - b.len)
    return out.slice(0, limit)
  }

  const empty = []
  function exactFor(code) {
    const head = exact.get(code)
    const bucket = findRare(code)
    if (!bucket) return head || empty
    const extra = new Array(bucket.words.length)
    for (let i = 0; i < bucket.words.length; i += 1) {
      const prior = bucket.priors[i]
      const word = bucket.words[i]
      extra[i] = {
        word,
        pinyin: bucket.pinyin,
        compact: code,
        len: [...word].length,
        lmId: -1,
        prior,
        lookupPrior: prior,
        common: false,
        topWord: false,
        isModern: false,
        category: bucket.category,
      }
    }
    if (!head || !head.length) return extra
    const merged = head.concat(extra)
    merged.sort((a, b) => b.lookupPrior - a.lookupPrior || b.prior - a.prior || a.len - b.len)
    return merged
  }

  return {
    exact,
    fuzzy,
    brief,
    charsBySyl,
    wordInfo,
    prefixEntries,
    charsFor: (syl) => charsBySyl.get(syl) || [],
    exactFor,
    fuzzyFor: (baseKey) => fuzzy.get(baseKey) || [],
    briefFor: (init) => brief.get(init) || [],
    info: (word) => wordInfo.get(word) || null,
    stats: {
      words: wordCount,
      commonWords: commonCount,
      rareKeys: rareOffsets.length,
      exactKeys: exact.size,
      fuzzyKeys: fuzzy.size,
      briefKeys: brief.size,
      prefixKeys: prefixKeySet.length,
      buildMs: Date.now() - started,
    },
  }
}
