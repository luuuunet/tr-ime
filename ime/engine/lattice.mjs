import { SYLLABLES, isSyllable, isPinyinPrefix, splitSyllables } from '../../src/engine/pinyin.ts'

export { SYLLABLES, isSyllable, isPinyinPrefix, splitSyllables }

const MAX_SYL_LEN = 6

const QWERTY_NEAR = {
  q: 'wa', w: 'qeas', e: 'wrsd', r: 'etdf', t: 'ryfg', y: 'tugh', u: 'yihj', i: 'uokj', o: 'iplk', p: 'ol',
  a: 'qwsz', s: 'awedxz', d: 'serfcx', f: 'drtgvc', g: 'ftyhbv', h: 'gyujnb', j: 'huiknm', k: 'jiolm', l: 'kop',
  z: 'asx', x: 'zsdc', c: 'xdfv', v: 'cfgb', b: 'vghn', n: 'bhjm', m: 'njk',
}

// Precompute syllable prefix map: prefix -> syllables starting with it
const SYL_BY_PREFIX = new Map()
for (const syl of SYLLABLES) {
  for (let len = 1; len <= syl.length; len += 1) {
    const p = syl.slice(0, len)
    let list = SYL_BY_PREFIX.get(p)
    if (!list) {
      list = []
      SYL_BY_PREFIX.set(p, list)
    }
    list.push(syl)
  }
}

export function syllablesForPrefix(prefix) {
  return SYL_BY_PREFIX.get(prefix) || []
}

/**
 * Static canonical fuzzy key (all fuzzy rules folded) used ONLY as a hash bucket key in Lexicon.
 * Actual toggle filtering is always enforced at query time via fuzzyKey(text, flags).
 */
export function baseFuzzyKey(text) {
  return String(text || '')
    .toLowerCase()
    .replace(/iang/g, 'ian')
    .replace(/uang/g, 'uan')
    .replace(/ang/g, 'an')
    .replace(/eng/g, 'en')
    .replace(/ing/g, 'in')
    .replace(/zh/g, 'z')
    .replace(/ch/g, 'c')
    .replace(/sh/g, 's')
    .replace(/f/g, 'h')
    .replace(/r/g, 'l')
    .replace(/l/g, 'n')
    .replace(/v/g, 'u')
}

/**
 * Toggle-aware fuzzy folding strictly matching settings flags.
 */
export function fuzzyKey(text, flags = {}) {
  let out = String(text || '').toLowerCase()
  if (flags.fuzzyAng !== false) out = out.replace(/iang/g, 'ian').replace(/uang/g, 'uan').replace(/ang/g, 'an')
  if (flags.fuzzyEng !== false) out = out.replace(/eng/g, 'en')
  if (flags.fuzzyIng !== false) out = out.replace(/ing/g, 'in')
  if (flags.fuzzyZ !== false) out = out.replace(/zh/g, 'z')
  if (flags.fuzzyC !== false) out = out.replace(/ch/g, 'c')
  if (flags.fuzzyS !== false) out = out.replace(/sh/g, 's')
  if (flags.fuzzyN !== false) out = out.replace(/f/g, 'h').replace(/r/g, 'l').replace(/l/g, 'n').replace(/v/g, 'u')
  return out
}

export function anyFuzzyOn(flags = {}) {
  return flags.fuzzyZ !== false || flags.fuzzyC !== false || flags.fuzzyS !== false
    || flags.fuzzyN !== false || flags.fuzzyAng !== false || flags.fuzzyEng !== false || flags.fuzzyIng !== false
}

/**
 * Return valid fuzzy sibling syllables for a single syllable under active flags.
 * Each result is { syl, cost } where cost is 1 (one fuzzy rule) or 2 (two rules, e.g. zan -> zhang).
 */
const fuzzySylCache = new Map()
export function fuzzySyllables(syl, flags = {}) {
  if (!syl || !anyFuzzyOn(flags)) return []
  const mask =
    (flags.fuzzyZ !== false ? 1 : 0) |
    (flags.fuzzyC !== false ? 2 : 0) |
    (flags.fuzzyS !== false ? 4 : 0) |
    (flags.fuzzyN !== false ? 8 : 0) |
    (flags.fuzzyAng !== false ? 16 : 0) |
    (flags.fuzzyEng !== false ? 32 : 0) |
    (flags.fuzzyIng !== false ? 64 : 0)
  const ckey = `${mask}:${syl}`
  const hit = fuzzySylCache.get(ckey)
  if (hit) return hit

  // Step 1: initial variants
  const initVars = [[syl, 0]]
  const addInit = (alt, cost) => {
    if (alt !== syl && !initVars.some((x) => x[0] === alt)) initVars.push([alt, cost])
  }
  if (flags.fuzzyZ !== false) {
    if (syl.startsWith('zh')) addInit('z' + syl.slice(2), 1)
    else if (syl.startsWith('z')) addInit('zh' + syl.slice(1), 1)
  }
  if (flags.fuzzyC !== false) {
    if (syl.startsWith('ch')) addInit('c' + syl.slice(2), 1)
    else if (syl.startsWith('c')) addInit('ch' + syl.slice(1), 1)
  }
  if (flags.fuzzyS !== false) {
    if (syl.startsWith('sh')) addInit('s' + syl.slice(2), 1)
    else if (syl.startsWith('s')) addInit('sh' + syl.slice(1), 1)
  }
  if (flags.fuzzyN !== false) {
    if (syl.startsWith('n')) addInit('l' + syl.slice(1), 1)
    else if (syl.startsWith('l')) {
      addInit('n' + syl.slice(1), 1)
      addInit('r' + syl.slice(1), 1)
    } else if (syl.startsWith('r')) addInit('l' + syl.slice(1), 1)
    else if (syl.startsWith('f')) addInit('h' + syl.slice(1), 1)
    else if (syl.startsWith('h')) addInit('f' + syl.slice(1), 1)
  }

  // Step 2: final variants on each initial variant
  const outMap = new Map()
  const record = (cand, cost) => {
    if (cand === syl || !isSyllable(cand)) return
    const prev = outMap.get(cand)
    if (prev === undefined || cost < prev) outMap.set(cand, cost)
  }
  for (const [v, baseCost] of initVars) {
    record(v, baseCost)
    if (flags.fuzzyAng !== false) {
      if (v.endsWith('ang')) record(v.slice(0, -1), baseCost + 1)
      else if (v.endsWith('an')) record(v + 'g', baseCost + 1)
    }
    if (flags.fuzzyEng !== false) {
      if (v.endsWith('eng')) record(v.slice(0, -1), baseCost + 1)
      else if (v.endsWith('en')) record(v + 'g', baseCost + 1)
    }
    if (flags.fuzzyIng !== false) {
      if (v.endsWith('ing')) record(v.slice(0, -1), baseCost + 1)
      else if (v.endsWith('in')) record(v + 'g', baseCost + 1)
    }
    if (flags.fuzzyN !== false) {
      if (v.includes('v')) record(v.replace(/v/g, 'u'), baseCost + 1)
      else if (v.endsWith('u') || v.endsWith('ue')) record(v.replace(/u/g, 'v'), baseCost + 1)
    }
  }
  const res = [...outMap.entries()].map(([s, cost]) => ({ syl: s, cost })).sort((a, b) => a.cost - b.cost)
  fuzzySylCache.set(ckey, res)
  return res
}

/**
 * Check if two multi-syllable compact strings are near-fuzzy equivalents under active flags.
 */
export function isNearFuzzy(input, other, flags = {}) {
  if (!input || !other || input === other || !anyFuzzyOn(flags)) return false
  return fuzzyKey(input, flags) === fuzzyKey(other, flags)
}

/**
 * Longest-syllable segmentation and natural boundary positions.
 */
export function analyzeInput(input) {
  const { parts, rest } = splitSyllables(input)
  const cuts = new Set([0])
  let pos = 0
  for (const part of parts) {
    pos += part.length
    cuts.add(pos)
  }
  return { parts, rest, cuts, complete: !rest && parts.length > 0 }
}

/**
 * Build all valid exact syllable edges per start offset: edges[i] = [{ end, syl }].
 */
export function buildSyllableEdges(input) {
  const n = input.length
  const edges = Array.from({ length: n }, () => [])
  for (let i = 0; i < n; i += 1) {
    const maxEnd = Math.min(n, i + MAX_SYL_LEN)
    for (let j = i + 1; j <= maxEnd; j += 1) {
      const sub = input.slice(i, j)
      if (isSyllable(sub)) edges[i].push({ end: j, syl: sub })
    }
  }
  return edges
}

/**
 * Generate 1-edit typo corrections (transposition, QWERTY neighbor substitution, single deletion).
 * Returned as [{ code, penalty }] where penalty is negative log10 penalty.
 */
export function typoEdits(input) {
  const n = input.length
  if (n < 3 || n > 12) return []
  const map = new Map()
  const put = (code, penalty) => {
    if (!code || code === input) return
    const prev = map.get(code)
    if (prev === undefined || penalty > prev) map.set(code, penalty)
  }
  for (let i = 0; i < n; i += 1) {
    // Adjacent transposition: nihoa -> nihao, zhonggou -> zhongguo (very common fast-typing slip)
    if (i + 1 < n && input[i] !== input[i + 1]) {
      put(input.slice(0, i) + input[i + 1] + input[i] + input.slice(i + 2), -1.1)
    }
    // Single QWERTY neighbor substitution: nihap -> nihao, mingtiam -> mingtian, womeb -> women
    const near = QWERTY_NEAR[input[i]] || ''
    for (const ch of near) {
      put(input.slice(0, i) + ch + input.slice(i + 1), -1.45)
    }
    // Single extra key deletion: nihaoo -> nihao
    put(input.slice(0, i) + input.slice(i + 1), -1.75)
  }
  return [...map.entries()].map(([code, penalty]) => ({ code, penalty }))
}
