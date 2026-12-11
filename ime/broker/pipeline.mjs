import { decode } from '../engine/decoder.mjs'
import { analyzeInput, isPinyinPrefix } from '../engine/lattice.mjs'

/**
 * Scheduling Layer (调度层):
 *   Stage 1: Router    — mutually exclusive mode selection
 *   Stage 2: Recall    — collect candidates from algorithm layer + auxiliary sources
 *   Stage 3: Ranker    — ONE single unified ranking pass (never overridden downstream)
 *   Stage 4: Presenter — display-only assembly (emojis, Taiwan variants, row-1 slicing)
 */
export function createPipeline({
  lm,
  lexicon,
  userLM,
  getGrammarOn,
  getInputScheme,
  getCustomPhrases,
  getSimpleEnglish = () => new Map(),
  getHotHeat,
  rawVInput,
  vCandidates,
  wubiItems,
  urlSuggestions,
  timedCandidates,
  matchingEmojis,
  attachWordEmojis,
  taiwanVariants,
  hasEnglishWord,
  suggestEnglish,
  preferWeb,
  detectIndustry,
  isEmojiText,
}) {
  const asCandidate = (word, category = 'phrase', extra = {}) => ({
    word,
    pinyin: extra.pinyin || '',
    category,
    source: extra.source || 'core',
    leftover: extra.leftover || '',
    score: extra.score ?? 0,
    lead: extra.lead !== false,
    ...extra,
  })

  // ---------------------------------------------------------------------------
  // Stage 1: Router
  // ---------------------------------------------------------------------------
  function route(session) {
    if (session.mode === 'en') return 'english'
    if (session.url) return 'url'
    if (rawVInput(session.input)) return 'vmode'
    if (getInputScheme() === 'wb') return 'wubi'
    return 'pinyin'
  }

  // ---------------------------------------------------------------------------
  // Stage 2: Recall (for Chinese Pinyin channel)
  // ---------------------------------------------------------------------------
  function recallPinyin(session) {
    const input = String(session.input || '').toLowerCase()
    const grammarOn = getGrammarOn()
    const natural = analyzeInput(input)
    const isSingleSyl = natural.complete && natural.parts.length === 1

    if (session.detectedText !== session.recent) {
      session.detectedText = session.recent
      session.detected = detectIndustry(session.recent || '')
    }

    const decoded = decode(input, {
      lm,
      lexicon,
      userLM,
      recentText: session.recent || '',
      fuzzyFlags: grammarOn,
      predict: grammarOn.predict !== false,
    })

    const specials = timedCandidates(input).map((word) =>
      asCandidate(word, 'phrase', { pinyin: input, matchType: 'special', score: 10, lead: true }))

    // Custom phrases & English mix-in
    const customList = []
    const englishList = []
    const seenLatin = new Set()
    if (/^[a-z][a-z0-9+_.@-]*$/i.test(input)) {
      if (grammarOn.custom !== false) {
        const customPhrases = getCustomPhrases()
        for (const text of customPhrases.get(input) || []) {
          if (!text || text === input || seenLatin.has(text)) continue
          seenLatin.add(text)
          customList.push(asCandidate(text, 'custom', { pinyin: input, matchType: 'custom', score: 12, lead: true }))
        }
        if (!isSingleSyl && input.length >= 3) {
          for (const [code, texts] of customPhrases) {
            if (!code.startsWith(input) || code === input) continue
            for (const text of texts) {
              if (!text || seenLatin.has(text)) continue
              seenLatin.add(text)
              customList.push(asCandidate(text, 'custom', { pinyin: code, matchType: 'custom_prefix', score: 6, lead: true }))
            }
            if (customList.length >= 6) break
          }
        }
      }

      if (!isSingleSyl && grammarOn.mixEn !== false && input.length >= 2) {
        const simpleEnglish = getSimpleEnglish()
        for (const text of simpleEnglish.get(input) || []) {
          if (!text || text === input || seenLatin.has(text)) continue
          seenLatin.add(text)
          englishList.push(asCandidate(text, 'english', { pinyin: input, matchType: 'simple_en', score: -6.2, lead: true }))
        }
        for (const item of suggestEnglish(input, false)) {
          const w = item.word
          if (!w || !w.toLowerCase().startsWith(input) || w.toLowerCase() === input) continue
          if (seenLatin.has(w)) continue
          seenLatin.add(w)
          englishList.push(asCandidate(w, 'english', { pinyin: input, matchType: 'mix_en', score: -6.5, lead: false }))
          if (englishList.length >= 5) break
        }
      }
    }

    return {
      input,
      natural,
      isSingleSyl,
      decoded,
      specials,
      customList,
      englishList,
      industry: session.detected && session.detected !== 'general' ? session.detected : '',
    }
  }

  // ---------------------------------------------------------------------------
  // Stage 3: Unified Ranker (ONE single ranking pass!)
  // ---------------------------------------------------------------------------
  // 整句里只改了一个字、而且改的是开头或句末（可以吗/可以马，我想吃饭/我像吃饭）时，第一行只留最好的一条。
  // 吃完饭 / 吃晚饭这种中间内容不同的切分仍然都留。
  function diversifySentences(list) {
    const light = new Set('的得地吗嘛马妈骂吧呢啊呀哦噢了很狠恨在再'.split(''))
    const anchors = []
    const near = (a, b) => {
      const ca = [...a]
      const cb = [...b]
      if (ca.length !== cb.length || ca.length < 3) return false
      let diff = 0
      let diffAt = -1
      for (let i = 0; i < ca.length; i += 1) {
        if (ca[i] === cb[i]) continue
        diff += 1
        if (diff === 1) diffAt = i
        if (diff > 2) return false
      }
      if (diff === 1) return diffAt <= 1 || diffAt >= ca.length - 2 || (light.has(ca[diffAt]) && light.has(cb[diffAt]))
      return diff === 2 && ca.length >= 5 && diffAt >= ca.length - 2
    }
    const out = []
    for (const cand of list) {
      const word = String(cand?.word || '')
      const comparable = cand && cand.matchType !== 'partial_char' && cand.matchType !== 'partial_word' && cand.matchType !== 'emoji' && [...word].length >= 3
      if (comparable && (anchors.some((prev) => near(prev, word)) || anchors.some((prev) => breaksCommonWord(prev, word)))) continue
      if (comparable) anchors.push(word)
      out.push(cand)
    }
    return out
  }

  function breaksCommonWord(best, other) {
    const a = [...best]
    const b = [...other]
    if (a.length < 3 || a.length !== b.length) return false
    for (let i = 0; i < a.length; i += 1) {
      for (let len = Math.min(4, a.length - i); len >= 2; len -= 1) {
        let changed = false
        for (let k = i; k < i + len; k += 1) {
          if (a[k] !== b[k]) changed = true
        }
        if (!changed) continue
        const host = lexicon.info(a.slice(i, i + len).join(''))
        if (!host?.topWord) continue
        const hostScore = host.lookupPrior ?? host.prior
        if (hostScore < -3.7) continue
        const alt = lexicon.info(b.slice(i, i + len).join(''))
        const altScore = alt ? (alt.lookupPrior ?? alt.prior) : -9
        if (!(alt?.topWord && altScore >= hostScore - 0.75)) return true
      }
    }
    return false
  }

  function rankPinyin(session, rec) {
    const { input, natural, isSingleSyl, decoded, specials, customList, englishList, industry } = rec
    const hotHeat = getHotHeat() || {}
    const grammarOn = getGrammarOn()

    // Case A: Pure English word that is NOT valid pinyin (hello, please, wifi, computer...)
    // English goes first; no fuzzy-Chinese garbage mixed in!
    const isNonPinyinEnglish = input.length >= 3 && !isPinyinPrefix(input) && hasEnglishWord(input)
    if (isNonPinyinEnglish) {
      const rawEn = asCandidate(input, 'english', { pinyin: input, matchType: 'raw_en', score: 5, lead: true })
      const exactZh = decoded.filter((c) => c.matchType === 'exact' || c.matchType === 'habit')
      const out = [...specials, ...customList, rawEn, ...englishList.map((e) => ({ ...e, lead: true })), ...exactZh]
      return preferWeb(input, dedupeCandidates(out))
    }

    // Apply gentle industry & hotword log10 deltas to decoded Chinese candidates ONCE
    const scored = decoded.map((cand) => {
      let delta = 0
      if (industry && cand.category === industry && cand.matchType !== 'partial_char') delta += 0.35
      const heat = hotHeat[cand.word] || 0
      if (heat > 0 && cand.matchType !== 'partial_char') delta += Math.min(0.35, Math.log10(1 + heat) * 0.25)
      if (!delta) return cand
      return {
        ...cand,
        score: cand.score + delta,
        features: { ...(cand.features || {}), indHot: +delta.toFixed(3) },
      }
    })
    scored.sort((a, b) => b.score - a.score)
    const ranked = diversifySentences(scored)

    // Single syllable: strictly characters only (+ exact custom phrases if any)
    if (isSingleSyl) {
      return dedupeCandidates([...customList, ...ranked])
    }

    // Split Chinese candidates into row-1 leads vs paging tail
    const leads = []
    const tail = []
    for (const cand of ranked) {
      if (cand.lead !== false && cand.matchType !== 'partial_char' && cand.matchType !== 'partial_word') {
        leads.push(cand)
      } else {
        tail.push(cand)
      }
    }

    // Build final ordered list:
    //   1. Specials (rq/sj/xq) & exact custom phrases
    //   2. Top Chinese lead candidates
    //   3. Raw pinyin/english & mixEn completions (placed cleanly without displacing top Chinese words)
    //   4. Remaining Chinese words, partial words, and leading-syllable single chars for paging
    const rawLatin = asCandidate(input, 'english', {
      pinyin: input,
      matchType: 'raw',
      score: -8,
      lead: leads.length === 0 || hasEnglishWord(input),
    })

    // If no full Chinese lead exists (e.g. "ok" = syllable "o" + leftover "k"),
    // promote top leading Chinese char/partial word so row 1 stays Chinese-first before English/raw.
    const promotedTail = []
    if (leads.length === 0 && tail.length > 0 && natural.parts.length >= 1) {
      for (const c of tail.slice(0, 2)) promotedTail.push({ ...c, lead: true })
    }

    const simpleEnLeads = grammarOn.mixEn !== false ? englishList.filter((e) => e.lead) : []
    const otherEn = grammarOn.mixEn !== false ? englishList.filter((e) => !e.lead) : []

    // Reserve 1 slot on page 1 (6 items) for real English words / simple-english hits
    // when input is a real English word (e.g. women, can, time, ok) without ever displacing top Chinese!
    const chineseLeadSlice = rawLatin.lead || simpleEnLeads.length > 0 ? 4 : 6
    const combined = [
      ...specials,
      ...customList,
      ...leads.slice(0, chineseLeadSlice),
      ...promotedTail,
      ...simpleEnLeads,
    ]

    if (rawLatin.lead && !combined.some((c) => c.word.toLowerCase() === input)) {
      combined.push(rawLatin)
    }

    combined.push(...leads.slice(chineseLeadSlice))
    for (const en of otherEn) combined.push(en)
    if (!rawLatin.lead && !combined.some((c) => c.word.toLowerCase() === input)) {
      combined.push(rawLatin)
    }
    combined.push(...tail)

    return preferWeb(input, dedupeCandidates(combined))
  }

  function dedupeCandidates(list) {
    const out = []
    const seen = new Set()
    for (const item of list) {
      if (!item?.word) continue
      const key = `${item.word}|${item.leftover || ''}`
      if (seen.has(key)) continue
      seen.add(key)
      out.push(item)
    }
    return out
  }

  // ---------------------------------------------------------------------------
  // Stage 4: Presenter (display-only: emojis, Taiwan variants — NEVER re-sorts!)
  // ---------------------------------------------------------------------------
  function present(session, list, channel) {
    if (channel === 'vmode' || channel === 'url' || channel === 'english') {
      return list
    }
    if (channel === 'wubi') {
      return taiwanVariants(session, attachWordEmojis(list))
    }

    const input = String(session.input || '').toLowerCase()
    const natural = analyzeInput(input)
    const isSingleSyl = natural.complete && natural.parts.length === 1

    let presented = list
    // Multi-syllable exact emoji (e.g. xiaolian -> 笑脸 😀). NEVER on single syllable!
    if (!isSingleSyl && input.length >= 2) {
      const exactEmojis = matchingEmojis(input, 2)
      if (exactEmojis.length && presented.length) {
        const have = new Set(presented.map((c) => c.word))
        const fresh = exactEmojis.filter((e) => !have.has(e.word))
        if (fresh.length) {
          presented = [presented[0], ...fresh.slice(0, 1), ...presented.slice(1)]
        }
      }
      // Attach matching word emojis right behind corresponding words (max 4, never steals #1)
      presented = attachWordEmojis(presented)
    }

    // Traditional mode: insert Taiwan variant right behind direct traditional conversion
    presented = taiwanVariants(session, presented)
    return presented
  }

  // ---------------------------------------------------------------------------
  // Main Entry Point
  // ---------------------------------------------------------------------------
  function run(session, { skipRawV = false } = {}) {
    const channel = skipRawV && route(session) === 'vmode' ? 'pinyin' : route(session)
    let list
    if (channel === 'vmode') {
      list = vCandidates(session.input, session)
    } else if (channel === 'wubi') {
      list = wubiItems(session.input, session.grid)
    } else if (channel === 'url') {
      list = urlSuggestions(session.input)
    } else if (channel === 'english') {
      list = suggestEnglish(session.input, session.cap)
    } else {
      const recalled = recallPinyin(session)
      list = rankPinyin(session, recalled)
    }
    return {
      channel,
      list: present(session, list || [], channel),
    }
  }

  return { run, route }
}
