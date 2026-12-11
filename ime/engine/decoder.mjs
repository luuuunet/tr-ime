import {
  analyzeInput,
  anyFuzzyOn,
  baseFuzzyKey,
  buildSyllableEdges,
  fuzzySyllables,
  isNearFuzzy,
  isSyllable,
  syllablesForPrefix,
  typoEdits,
} from './lattice.mjs'

const BEAM_WIDTH = 14
const K_CHAR_EDGE = 16
const K_WORD_EDGE = 10
const MAX_WORD_SPAN = 18

const FUZZY_WORD_PENALTY = -1.60
const FUZZY_CHAR_PENALTY = -1.75
const SPLIT_BOUNDARY_PENALTY = -1.1

// 声母简拼里，聊天里真正会打的词。新闻 unigram 会把「我想」排在「微信」前面。
const BRIEF_BIAS = {
  wx: { 微信: 1.35, 我想: 0.15 },
  bj: { 北京: 1.15 },
  bz: { 不知道: 1.7 },
  nz: { 你在: 1.25, 你在吗: 0.85 },
  wjd: { 我觉得: 1.8 },
  nh: { 你好: 0.4 },
  sm: { 什么: 0.35 },
  hs: { 还是: 0.4 },
}

function briefBias(input, word) {
  return BRIEF_BIAS[input]?.[word] || 0
}

function extractContext(recentText, lm) {
  const chars = [...String(recentText || '')].filter((ch) => ch >= '\u4e00' && ch <= '\u9fff')
  if (!chars.length) {
    return { prev2Id: -1, prev1Id: lm.bosId, tailText: '' }
  }
  // Match longest trailing 1-3 char LM token as prev1, then preceding 1-2 char token as prev2
  const matchEnd = (end) => {
    for (let len = Math.min(3, end); len >= 1; len -= 1) {
      const w = chars.slice(end - len, end).join('')
      const id = lm.id(w)
      if (id >= 0) return { id, start: end - len, word: w }
    }
    return { id: -1, start: end - 1, word: chars[end - 1] }
  }
  const t1 = matchEnd(chars.length)
  const t2 = t1.start > 0 ? matchEnd(t1.start) : { id: lm.bosId, start: 0, word: '' }
  return {
    prev2Id: t2.id,
    prev1Id: t1.id,
    tailText: chars.slice(-4).join(''),
  }
}

function contextLift(lm, ctx, wordId, baseProb, predict) {
  if (!predict || wordId < 0 || ctx.prev1Id < 0 || ctx.prev1Id === lm.bosId) return 0
  const cond = lm.trigram(ctx.prev2Id, ctx.prev1Id, wordId)
  // Positive lift when strongly predicted by preceding context; mild damping when very unlikely
  const delta = cond - baseProb
  if (delta > 0) return Math.min(1.6, delta * 0.55)
  return Math.max(-0.4, delta * 0.15)
}

/**
 * 3-Gram K-Best Viterbi / Beam Search over the syllable lattice of `input`.
 * Returns full-coverage hypotheses sorted by exact log10 score descending.
 */
function beamDecode(input, { lm, lexicon, userLM, ctx, fuzzyFlags, predict, habitMap, natural }) {
  const n = input.length
  const sylEdges = buildSyllableEdges(input)
  const allowFuzzy = anyFuzzyOn(fuzzyFlags)

  // Quick reachability check so we only run beam search when `input` can be tiled by syllables
  const reach = new Uint8Array(n + 1)
  reach[0] = 1
  for (let i = 0; i < n; i += 1) {
    if (!reach[i]) continue
    for (const e of sylEdges[i]) reach[e.end] = 1
  }
  if (!reach[n]) return []

  // Prebuild lattice edges per start position
  const lattice = Array.from({ length: n }, () => [])
  for (let i = 0; i < n; i += 1) {
    if (!reach[i]) continue
    const out = lattice[i]

    // 1. Single-syllable character edges
    for (const se of sylEdges[i]) {
      const end = se.end
      if (!reach[end]) continue
      const splitPen = (natural.cuts.has(i) && natural.cuts.has(end)) ? 0 : SPLIT_BOUNDARY_PENALTY
      const chars = lexicon.charsFor(se.syl)
      let added = 0
      for (const ch of chars) {
        if (added >= K_CHAR_EDGE) break
        if (added >= 4 && ch.weight === 0) break
        const particle = '的了吗呢吧啊呀嘛哦噢'
        const weakPenalty = added >= 3 && !particle.includes(ch.word) ? -1.5 : 0
        out.push({
          end,
          word: ch.word,
          pinyin: se.syl,
          len: 1,
          lmId: ch.lmId,
          prior: ch.prior,
          readingPenalty: ch.readingPenalty,
          fuzzyPenalty: 0,
          splitPenalty: splitPen,
          weakPenalty,
          common: ch.common,
          isModern: false,
          category: 'common',
        })
        added += 1
      }
    }

    // 2. Multi-syllable word edges (exact + user-learned + fallback fuzzy)
    const maxEnd = Math.min(n, i + MAX_WORD_SPAN)
    for (let j = i + 2; j <= maxEnd; j += 1) {
      if (!reach[j]) continue
      const code = input.slice(i, j)
      const exactRows = lexicon.exactFor(code)
      const userRows = userLM ? userLM.userWordsForCode(code) : []

      let strongExact = false
      if (exactRows.length) {
        let added = 0
        for (const entry of exactRows) {
          if (added >= K_WORD_EDGE) break
          // Compute internal syllable boundary split penalty against natural cuts
          let splitPen = 0
          if (natural.cuts.size) {
            let pos = i
            for (const s of entry.pinyin.split(' ')) {
              pos += s.length
              if (!natural.cuts.has(pos)) splitPen += SPLIT_BOUNDARY_PENALTY
            }
          }
          if (entry.prior >= -4.7 && splitPen === 0) strongExact = true
          const bestLp = exactRows[0].lookupPrior ?? exactRows[0].prior
          const lp = entry.lookupPrior ?? entry.prior
          const weakPenalty = added > 0 && exactRows[0].topWord && !entry.topWord && bestLp - lp > 0.8 ? -1.7 : 0
          out.push({
            end: j,
            word: entry.word,
            pinyin: entry.pinyin,
            len: entry.len,
            lmId: entry.lmId,
            prior: entry.prior,
            readingPenalty: 0,
            fuzzyPenalty: 0,
            splitPenalty: splitPen,
            weakPenalty,
            common: entry.common,
            isModern: entry.isModern,
            category: entry.category,
          })
          added += 1
        }
      }

      // User-learned multi-char words (even if OOV in dictionary)
      if (userRows.length) {
        for (const u of userRows) {
          if (exactRows.some((e) => e.word === u.word)) continue
          const lmId = lm.id(u.word)
          out.push({
            end: j,
            word: u.word,
            pinyin: u.pinyin,
            len: u.len,
            lmId,
            prior: lmId >= 0 ? lm.unigram(lmId) : -4.2,
            readingPenalty: 0,
            fuzzyPenalty: 0,
            splitPenalty: 0,
            common: true,
            isModern: true,
            category: 'phrase',
          })
        }
      }

      // Fuzzy multi-syllable edge ONLY when no strong exact word covers this span
      if (allowFuzzy && !strongExact && j - i <= 12 && natural.cuts.has(i) && natural.cuts.has(j)) {
        const fuzzyRows = lexicon.fuzzyFor(baseFuzzyKey(code))
        let fAdded = 0
        for (const entry of fuzzyRows) {
          if (fAdded >= 3) break
          if (entry.compact === code) continue
          if (entry.prior < -4.6) break
          if (!isNearFuzzy(code, entry.compact, fuzzyFlags)) continue
          out.push({
            end: j,
            word: entry.word,
            pinyin: entry.pinyin,
            len: entry.len,
            lmId: entry.lmId,
            prior: entry.prior,
            readingPenalty: 0,
            fuzzyPenalty: FUZZY_WORD_PENALTY,
            splitPenalty: 0,
            common: entry.common,
            isModern: entry.isModern,
            category: entry.category,
          })
          fAdded += 1
        }
      }
    }
  }

  // Beam states per offset
  const beams = Array.from({ length: n + 1 }, () => [])
  beams[0] = [{
    score: 0,
    prev2Id: predict ? ctx.prev2Id : -1,
    prev1Id: predict ? ctx.prev1Id : lm.bosId,
    words: [],
    pinyins: [],
    fuzzyCount: 0,
    hasUser: false,
  }]

  for (let i = 0; i < n; i += 1) {
    const states = beams[i]
    if (!states.length) continue
    const edges = lattice[i]
    if (!edges.length) continue

    for (const st of states) {
      const prevWord = st.words.length ? st.words[st.words.length - 1] : (predict ? ctx.tailText : '')
      for (const edge of edges) {
        // Limit fuzzy hops inside a sentence so fuzzy noise never snowballs
        const nextFuzzy = st.fuzzyCount + (edge.fuzzyPenalty < 0 ? 1 : 0)
        if (nextFuzzy > 2) continue

        const isWhole = i === 0 && edge.end === n
        let lmStep
        if (edge.lmId >= 0) {
          // Standalone single word with no prior sentence context: use clean unigram prior
          // instead of news sentence-initial bos->word bias; multi-word paths use full 3-gram!
          if (isWhole && (!predict || ctx.prev1Id === lm.bosId)) {
            lmStep = lm.unigram(edge.lmId)
          } else {
            lmStep = lm.trigram(st.prev2Id, st.prev1Id, edge.lmId)
          }
          if (edge.isModern && isWhole && edge.prior > lmStep) {
            lmStep = edge.prior
          }
        } else {
          // OOV modern/domain/user word
          lmStep = edge.prior - 0.35
        }

        const uWord = userLM ? userLM.wordBoost(edge.word, isWhole ? input : '', habitMap) : 0
        const uPair = (userLM && prevWord) ? userLM.pairBoost(prevWord, edge.word) : 0
        // Slight natural cohesion bonus for real IN-LM common multi-char words
        const segBonus = (edge.len >= 2 && edge.common && (edge.lmId >= 0 || edge.isModern))
          ? Math.min(0.36, (edge.len - 1) * 0.12)
          : 0
        // Sentence-final EOS transition for multi-word hypotheses (distinguishes 吧/把, 吗/马, 呢/哪!)
        const eosBonus = (edge.end === n && st.words.length >= 1 && edge.lmId >= 0 && lm.eosId < lm.n1)
          ? lm.bigram(edge.lmId, lm.eosId) * 0.55
          : 0

        const nextScore = st.score + lmStep + uWord + uPair + segBonus + eosBonus
          + edge.readingPenalty + edge.fuzzyPenalty + edge.splitPenalty + (edge.weakPenalty || 0)

        const dest = beams[edge.end]
        if (dest.length >= BEAM_WIDTH && nextScore <= dest[dest.length - 1].score) continue

        const nextPrev2 = st.prev1Id
        const nextPrev1 = edge.lmId >= 0 ? edge.lmId : lm.unkId
        const nextWords = [...st.words, edge.word]

        // Dedupe by LM state (prev2, prev1) at intermediate positions, or by exact text at end
        let dup = -1
        if (edge.end === n) {
          const text = nextWords.join('')
          dup = dest.findIndex((s) => s.words.join('') === text)
        } else {
          dup = dest.findIndex((s) => s.prev2Id === nextPrev2 && s.prev1Id === nextPrev1)
        }
        if (dup >= 0) {
          if (dest[dup].score >= nextScore) continue
          dest.splice(dup, 1)
        }

        dest.push({
          score: nextScore,
          prev2Id: nextPrev2,
          prev1Id: nextPrev1,
          words: nextWords,
          pinyins: [...st.pinyins, edge.pinyin],
          fuzzyCount: nextFuzzy,
          hasUser: st.hasUser || uWord > 0 || uPair > 0,
        })
        dest.sort((a, b) => b.score - a.score)
        if (dest.length > BEAM_WIDTH) dest.length = BEAM_WIDTH
      }
    }
  }

  return beams[n].slice(0, 8).map((st) => ({
    word: st.words.join(''),
    pinyin: st.pinyins.join(' '),
    score: st.score,
    category: st.words.length === 1 ? 'phrase' : 'sentence',
    matchType: st.fuzzyCount > 0 ? 'fuzzy' : (st.words.length === 1 ? 'exact' : 'sentence'),
    leftover: '',
    lead: true,
    features: { lm: +st.score.toFixed(3), words: st.words.length, fuzzy: st.fuzzyCount },
  }))
}

/**
 * Decode a pinyin input into scored candidates using the unified 3-gram LM + Lexicon + User LM.
 */
export function decode(rawInput, { lm, lexicon, userLM = null, recentText = '', fuzzyFlags = {}, predict = true }) {
  const input = String(rawInput || '').trim().toLowerCase()
  if (!input) return []

  const ctx = extractContext(recentText, lm)
  const natural = analyzeInput(input)
  const isSingleSyl = natural.complete && natural.parts.length === 1
  const habitMap = userLM ? userLM.lookupMap(input, { singleOnly: isSingleSyl, limit: 8 }) : new Map()

  const out = []
  const byWord = new Map()
  const add = (cand) => {
    if (!cand?.word) return
    const key = `${cand.word}|${cand.leftover || ''}`
    const prev = byWord.get(key)
    if (prev) {
      const keepLead = prev.lead === true || cand.lead === true
      if (cand.score > prev.score) {
        Object.assign(prev, cand)
      }
      prev.lead = keepLead
      return
    }
    byWord.set(key, cand)
    out.push(cand)
  }

  // =========================================================================
  // CASE 1: Single complete syllable (wo, ni, shi, zai, kai, za, zan...)
  // Strict rule: ONLY single characters; reading order first; fuzzy chars
  // included when fuzzy ON without burying strong exact chars; all rare &
  // traditional chars preserved at the back for paging.
  // =========================================================================
  if (isSingleSyl) {
    const exactChars = lexicon.charsFor(input)
    for (let i = 0; i < exactChars.length; i += 1) {
      const ch = exactChars[i]
      // Reading-weighted base preserves 8105 polyphone reading order cleanly
      const base = ch.readingScore * 1.15 + ch.lmProb * 0.45
      const ctxBoost = i < 24 ? contextLift(lm, ctx, ch.lmId, ch.lmProb, predict) : 0
      const uBoost = userLM
        ? userLM.wordBoost(ch.word, input, habitMap) + (predict ? userLM.pairBoost(ctx.tailText, ch.word) : 0)
        : 0
      add({
        word: ch.word,
        pinyin: input,
        score: base + ctxBoost + uBoost,
        category: 'common',
        matchType: 'exact_char',
        leftover: '',
        lead: true,
        features: { base: +base.toFixed(3), ctx: +ctxBoost.toFixed(3), user: +uBoost.toFixed(3) },
      })
    }

    // Fuzzy sibling syllables (ONLY when enabled in settings)
    if (anyFuzzyOn(fuzzyFlags)) {
      const topExact = out[0]?.score ?? -4
      for (const { syl, cost } of fuzzySyllables(input, fuzzyFlags)) {
        const fChars = lexicon.charsFor(syl)
        let added = 0
        for (const ch of fChars) {
          if (added >= 4 || ch.weight < 8000) break
          const base = ch.readingScore * 1.15 + ch.lmProb * 0.45
          const pen = FUZZY_CHAR_PENALTY * cost
          const ctxBoost = contextLift(lm, ctx, ch.lmId, ch.lmProb, predict)
          const uBoost = userLM ? userLM.wordBoost(ch.word, input, habitMap) : 0
          // Never let a fuzzy single char beat the #1 exact char unless user explicitly habituated it
          let score = base + pen + ctxBoost + uBoost
          if (!uBoost && exactChars.length && exactChars[0].weight >= 1000 && score >= topExact - 0.05) {
            score = topExact - 0.08 - added * 0.05
          }
          add({
            word: ch.word,
            pinyin: syl,
            score,
            category: 'common',
            matchType: 'fuzzy_char',
            leftover: '',
            lead: true,
            features: { base: +base.toFixed(3), fuzzy: pen, ctx: +ctxBoost.toFixed(3), user: +uBoost.toFixed(3) },
          })
          added += 1
        }
      }
    }

    out.sort((a, b) => b.score - a.score)
    return out
  }

  // =========================================================================
  // CASE 2: Single consonant / incomplete first syllable (w, n, j, zh, sh...)
  // =========================================================================
  if (natural.parts.length === 0 && input.length <= 3) {
    // 2a. Context next-word prediction matching this prefix (fast typing!)
    if (predict && ctx.prev1Id >= 0 && ctx.prev1Id !== lm.bosId) {
      const nexts = lm.topNext(ctx.prev1Id, 32, ctx.prev2Id >= 0 ? ctx.prev2Id : '')
      for (const nx of nexts) {
        const info = lexicon.info(nx.word)
        if (!info || !info.compact.startsWith(input)) continue
        const uBoost = userLM ? userLM.wordBoost(nx.word, input, habitMap) : 0
        add({
          word: nx.word,
          pinyin: info.pinyin,
          score: nx.score + 0.6 + uBoost,
          category: 'phrase',
          matchType: 'context_prefix',
          leftover: '',
          lead: true,
          features: { ctxNext: +nx.score.toFixed(3), user: +uBoost.toFixed(3) },
        })
      }
    }
    // 2b. Brief acronyms if length >= 2 (nh, wx, sm, bj, jt, mt, xx, wmg...)
    if (input.length >= 2) {
      const seenBrief = new Set()
      const pushBrief = (entry, bonus = 0) => {
        if (!entry?.word || seenBrief.has(entry.word)) return
        seenBrief.add(entry.word)
        const lp = entry.lookupPrior ?? entry.prior
        const ctxBoost = contextLift(lm, ctx, entry.lmId, lp, predict)
        const uBoost = userLM ? userLM.wordBoost(entry.word, input, habitMap) + (predict ? userLM.pairBoost(ctx.tailText, entry.word) : 0) : 0
        const lenPen = Math.max(0, entry.len - input.length) * 0.2
        add({
          word: entry.word,
          pinyin: entry.pinyin,
          score: lp + ctxBoost + uBoost - lenPen + bonus,
          category: entry.category || 'phrase',
          matchType: 'brief',
          leftover: '',
          lead: true,
          features: { prior: +lp.toFixed(3), ctx: +ctxBoost.toFixed(3), user: +uBoost.toFixed(3), brief: bonus },
        })
      }
      for (const entry of lexicon.briefFor(input)) pushBrief(entry, briefBias(input, entry.word))
      const prefer = BRIEF_BIAS[input]
      if (prefer) {
        for (const word of Object.keys(prefer)) {
          if (seenBrief.has(word)) continue
          const info = lexicon.info(word)
          if (!info) continue
          const initials = info.initials || ''
          if (initials !== input && !(initials.startsWith(input) && initials.length === input.length + 1)) continue
          pushBrief(info, prefer[word])
        }
      }
      // Habitual words for this brief/prefix code
      for (const [word, hit] of habitMap) {
        const info = lexicon.info(word)
        const base = info ? (info.lookupPrior ?? info.prior) : -4.2
        const uBoost = userLM.wordBoost(word, input, habitMap)
        add({
          word,
          pinyin: hit.pinyin || info?.pinyin || '',
          score: base + uBoost,
          category: 'phrase',
          matchType: 'habit',
          leftover: '',
          lead: true,
          features: { prior: +base.toFixed(3), user: +uBoost.toFixed(3) },
        })
      }
    }
    // 2c. Top single chars whose syllable starts with input (w -> 我 为 无 问)
    const syls = syllablesForPrefix(input)
    for (const syl of syls) {
      const chars = lexicon.charsFor(syl)
      for (let i = 0; i < Math.min(4, chars.length); i += 1) {
        const ch = chars[i]
        if (ch.weight < 2000 && i > 0) break
        const ctxBoost = contextLift(lm, ctx, ch.lmId, ch.lmProb, predict)
        const uBoost = userLM ? userLM.wordBoost(ch.word, input, habitMap) : 0
        const charPen = input.length >= 2 && out.length >= 3 ? -0.9 : -0.15
        add({
          word: ch.word,
          pinyin: syl,
          score: ch.prior + ctxBoost + uBoost + charPen,
          category: 'common',
          matchType: 'prefix_char',
          leftover: '',
          lead: true,
          features: { prior: +ch.prior.toFixed(3), ctx: +ctxBoost.toFixed(3), user: +uBoost.toFixed(3) },
        })
      }
    }
    out.sort((a, b) => b.score - a.score)
    return out.slice(0, 48)
  }

  // =========================================================================
  // CASE 3: Multi-syllable complete OR incomplete prefix / brief / typo
  // =========================================================================

  // 3a. 3-Gram Viterbi Beam Search (covers complete multi-syllable words & full sentences!)
  const beamHits = beamDecode(input, { lm, lexicon, userLM, ctx, fuzzyFlags, predict, habitMap, natural })
  for (const h of beamHits) add(h)

  // 3b. Exact dictionary words (ensures all homophones for `input` appear in ranked order)
  const exactRows = lexicon.exactFor(input)
  let bestExactPrior = -99
  for (let i = 0; i < Math.min(48, exactRows.length); i += 1) {
    const entry = exactRows[i]
    const ep = entry.topWord ? Math.max(entry.prior, entry.lookupPrior ?? -99) : entry.prior
    if (ep > bestExactPrior) bestExactPrior = ep
    const ctxBoost = contextLift(lm, ctx, entry.lmId, entry.prior, predict)
    const uBoost = userLM
      ? userLM.wordBoost(entry.word, input, habitMap) + (predict ? userLM.pairBoost(ctx.tailText, entry.word) : 0)
      : 0
    const segBonus = entry.common ? Math.min(0.42, (entry.len - 1) * 0.14) : 0
    add({
      word: entry.word,
      pinyin: entry.pinyin,
      score: entry.prior + segBonus + ctxBoost + uBoost,
      category: entry.category,
      matchType: 'exact',
      leftover: '',
      lead: entry.common || (i < 2 && entry.prior >= -5.6),
      features: { prior: +entry.prior.toFixed(3), ctx: +ctxBoost.toFixed(3), user: +uBoost.toFixed(3) },
    })
  }

  // 3c. Fuzzy exact-length words (strictly gated by active fuzzyFlags)
  if (anyFuzzyOn(fuzzyFlags) && input.length <= 14) {
    const fuzzyRows = lexicon.fuzzyFor(baseFuzzyKey(input))
    let fAdded = 0
    for (const entry of fuzzyRows) {
      if (fAdded >= 12) break
      if (entry.compact === input) continue
      if (natural.complete && entry.len !== natural.parts.length) continue
      if (!isNearFuzzy(input, entry.compact, fuzzyFlags)) continue
      const ctxBoost = contextLift(lm, ctx, entry.lmId, entry.prior, predict)
      const uBoost = userLM ? userLM.wordBoost(entry.word, input, habitMap) : 0
      add({
        word: entry.word,
        pinyin: entry.pinyin,
        score: entry.prior + FUZZY_WORD_PENALTY + ctxBoost + uBoost,
        category: entry.category,
        matchType: 'fuzzy',
        leftover: '',
        lead: entry.prior >= -4.5,
        features: { prior: +entry.prior.toFixed(3), fuzzy: FUZZY_WORD_PENALTY, ctx: +ctxBoost.toFixed(3), user: +uBoost.toFixed(3) },
      })
      fAdded += 1
    }
  }

  // 3d. Prefix completions & brief acronyms
  if (!natural.complete) {
    // Incomplete typing (wom, jint, nih, zaij, tianq, shibus, wmg, bhys...)
    const prefRows = lexicon.prefixEntries(input, 48)
    for (const entry of prefRows) {
      if (entry.compact === input) continue
      // Check syllable alignment with natural.parts so `tianq` doesn't let `提案` beat `天气`
      const syls = entry.pinyin.split(' ')
      let aligned = true
      for (let k = 0; k < natural.parts.length; k += 1) {
        if (syls[k] !== natural.parts[k]) { aligned = false; break }
      }
      if (aligned && natural.rest && syls[natural.parts.length] && !syls[natural.parts.length].startsWith(natural.rest)) {
        aligned = false
      }
      const alignPen = aligned ? 0 : -1.85
      const lenPen = Math.max(0, entry.len - Math.max(2, natural.parts.length + 1)) * 0.28
      const ctxBoost = contextLift(lm, ctx, entry.lmId, entry.prior, predict)
      const uBoost = userLM
        ? userLM.wordBoost(entry.word, input, habitMap) + (predict ? userLM.pairBoost(ctx.tailText, entry.word) : 0)
        : 0
      add({
        word: entry.word,
        pinyin: entry.pinyin,
        score: entry.prior + alignPen - lenPen + ctxBoost + uBoost,
        category: entry.category,
        matchType: 'prefix',
        leftover: '',
        lead: aligned,
        features: { prior: +entry.prior.toFixed(3), align: alignPen, ctx: +ctxBoost.toFixed(3), user: +uBoost.toFixed(3) },
      })
    }

    // Brief acronyms (nh, wx, sm, bhys, zgr...)
    if (input.length >= 2 && input.length <= 6) {
      for (const entry of lexicon.briefFor(input)) {
        const lp = entry.lookupPrior ?? entry.prior
        const ctxBoost = contextLift(lm, ctx, entry.lmId, lp, predict)
        const uBoost = userLM ? userLM.wordBoost(entry.word, input, habitMap) : 0
        const lenPen = Math.max(0, entry.len - 2) * 0.22
        add({
          word: entry.word,
          pinyin: entry.pinyin,
          score: lp - 0.35 - lenPen + ctxBoost + uBoost,
          category: entry.category,
          matchType: 'brief',
          leftover: '',
          lead: true,
          features: { prior: +lp.toFixed(3), ctx: +ctxBoost.toFixed(3), user: +uBoost.toFixed(3) },
        })
      }
    }
  } else if (natural.parts.length >= 2 && input.length <= 10) {
    // Complete input, but check if a super-common short continuation exists
    // (e.g. zhonggu -> 中国, shibu -> 是不是) without EVER letting junk like `怎么一下` steal `怎么`!
    const bestFull = out.length ? Math.max(...out.map((c) => c.score)) : -99
    if (bestExactPrior < -4.6 && bestFull < -4.5) {
      const prefRows = lexicon.prefixEntries(input, 16)
      for (const entry of prefRows) {
        if (entry.compact === input) continue
        if (entry.compact.length > input.length + 3) continue
        if (entry.len > natural.parts.length + 1) continue
        const lp = entry.lookupPrior ?? entry.prior
        if (lp < -4.15) continue
        const ctxBoost = contextLift(lm, ctx, entry.lmId, lp, predict)
        const uBoost = userLM ? userLM.wordBoost(entry.word, input, habitMap) : 0
        add({
          word: entry.word,
          pinyin: entry.pinyin,
          score: lp - 0.55 + ctxBoost + uBoost,
          category: entry.category,
          matchType: 'omission',
          leftover: '',
          lead: true,
          features: { prior: +lp.toFixed(3), omission: -0.55, ctx: +ctxBoost.toFixed(3), user: +uBoost.toFixed(3) },
        })
      }
    }
  }

  // 3e. Habitual candidates for this exact/code/prefix input (guarantees learned words appear!)
  for (const [word, hit] of habitMap) {
    const info = lexicon.info(word)
    const base = info ? info.prior : -4.8
    const uBoost = userLM.wordBoost(word, input, habitMap)
    const kindPen = natural.complete && hit.kind !== 'exact' && hit.kind !== 'code' ? -2.2 : 0
    add({
      word,
      pinyin: hit.pinyin || info?.pinyin || '',
      score: base + uBoost + kindPen,
      category: 'phrase',
      matchType: 'habit',
      leftover: '',
      lead: kindPen === 0,
      features: { prior: +base.toFixed(3), user: +uBoost.toFixed(3), kindPen },
    })
  }

  // 3f. 1-Edit Typo Rescue (nihoa -> 你好, nihap -> 你好, zhonggou -> 中国, mingtiam -> 明天, womeb -> 我们)
  const topNow = out.length ? Math.max(...out.map((c) => c.score)) : -99
  if (input.length >= 3 && input.length <= 12 && (!natural.complete || (bestExactPrior < -5.5 && topNow < -5.4))) {
    for (const { code, penalty } of typoEdits(input)) {
      const hits = lexicon.exactFor(code)
      if (!hits.length) continue
      const entry = hits[0]
      const lp = entry.lookupPrior ?? entry.prior
      if (lp < -4.4 || entry.len < 2) continue
      const ctxBoost = contextLift(lm, ctx, entry.lmId, lp, predict)
      const uBoost = userLM ? userLM.wordBoost(entry.word, input, habitMap) : 0
      add({
        word: entry.word,
        pinyin: entry.pinyin,
        score: lp + penalty + ctxBoost + uBoost,
        category: 'correct',
        matchType: 'typo',
        leftover: '',
        lead: true,
        features: { prior: +lp.toFixed(3), typo: penalty, ctx: +ctxBoost.toFixed(3), user: +uBoost.toFixed(3) },
      })
    }
  }

  // 3g. Partial prefix words & leading-syllable single chars (for partial commit & paging)
  // Always placed AFTER full-coverage words (`lead: false` when full-coverage words exist).
  const hasLead = out.some((c) => c.lead !== false)
  if (natural.parts.length >= 1) {
    // Multi-syllable leading chunks (e.g. typing `wojintian` allows picking `我今天` or `我们` via paging)
    for (let k = Math.min(natural.parts.length - (natural.complete ? 1 : 0), 4); k >= 2; k -= 1) {
      const subCode = natural.parts.slice(0, k).join('')
      const leftover = input.slice(subCode.length)
      if (!leftover) continue
      const subRows = lexicon.exactFor(subCode)
      for (let i = 0; i < Math.min(4, subRows.length); i += 1) {
        const entry = subRows[i]
        if (!entry.common && i > 0) break
        add({
          word: entry.word,
          pinyin: entry.pinyin,
          score: entry.prior - 6.0 + k * 0.3,
          category: entry.category,
          matchType: 'partial_word',
          leftover,
          lead: !hasLead,
          features: { prior: +entry.prior.toFixed(3), partial: -6.0 },
        })
      }
    }
    // Single characters of the first syllable (always at the back for paging, never row 1 of multi-syl!)
    const firstSyl = natural.parts[0]
    const leftover = input.slice(firstSyl.length)
    if (leftover) {
      const chars = lexicon.charsFor(firstSyl)
      for (let i = 0; i < Math.min(60, chars.length); i += 1) {
        const ch = chars[i]
        add({
          word: ch.word,
          pinyin: firstSyl,
          score: -15.0 + ch.readingScore - i * 0.01,
          category: 'common',
          matchType: 'partial_char',
          leftover,
          lead: false,
          features: { partialChar: true },
        })
      }
    }
  }

  if (natural.complete && natural.parts.length >= 3) {
    const best = out.reduce((max, cand) => (cand.score > max ? cand.score : max), -99)
    for (const hit of phraseCompletions(input, lexicon, natural)) {
      if (hit.score < best - 0.3 && best > -6.5) continue
      add({
        word: hit.entry.word,
        pinyin: hit.entry.pinyin,
        score: hit.score,
        category: hit.entry.category || 'phrase',
        matchType: 'omission',
        leftover: '',
        lead: true,
        features: { prior: +((hit.entry.lookupPrior ?? hit.entry.prior).toFixed(3)), omission: true },
      })
    }
  }

  out.sort((a, b) => b.score - a.score)
  return out
}

function phraseCompletions(input, lexicon, natural) {
  if (!natural.complete || natural.parts.length < 3 || input.length > 16) return []
  const codes = [input]
  if (input.length <= 12) {
    for (let i = 1; i < input.length; i += 1) {
      for (const ch of 'ing') codes.push(input.slice(0, i) + ch + input.slice(i))
    }
  }
  const tails = ['', 'xia', 'yixia', 'le', 'de', 'ma']
  const found = []
  const seen = new Set()
  for (const code of codes) {
    const inserted = code.length !== input.length
    for (const tail of tails) {
      const full = code + tail
      if (full === input) continue
      const rows = lexicon.exactFor(full)
      if (!rows.length) continue
      const entry = rows[0]
      if (entry.len < 3 || seen.has(entry.word)) continue
      const lp = entry.lookupPrior ?? entry.prior
      if (!entry.topWord && !entry.isModern && lp < -4.3) continue
      seen.add(entry.word)
      const pen = (inserted ? -0.9 : 0) + (tail ? -0.3 : 0)
      found.push({ entry, score: Math.max(lp, entry.isModern || entry.topWord ? -4.05 : lp) + pen })
    }
  }
  found.sort((a, b) => b.score - a.score)
  return found.slice(0, 2)
}
