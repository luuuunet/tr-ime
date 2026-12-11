import fs from 'node:fs'

const MAGIC = 0x4d4c5254 // "TRLM"
const SCALE = 2000

const align4 = (n) => (n + 3) & ~3

/**
 * Load compiled binary 3-gram ARPA language model (TRLM v1).
 * Flat TypedArray views over a single Buffer: zero GC overhead for 6.8M+ n-grams.
 */
export function loadLM(filePath) {
  const started = Date.now()
  const raw = fs.readFileSync(filePath)
  const buf = raw.buffer
  const base = raw.byteOffset
  const view = new DataView(buf, base, raw.byteLength)

  const magic = view.getUint32(0, true)
  const version = view.getUint32(4, true)
  if (magic !== MAGIC || version !== 1) {
    throw new Error(`Invalid TRLM file: magic=0x${magic.toString(16)} version=${version}`)
  }

  const n1 = view.getUint32(8, true)
  const n2 = view.getUint32(12, true)
  const n2Bow = view.getUint32(16, true)
  const n3 = view.getUint32(20, true)
  const bosId = view.getUint32(24, true)
  const eosId = view.getUint32(28, true)
  const unkId = view.getUint32(32, true)
  const vocabLen = view.getUint32(36, true)
  const offVocab = view.getUint32(40, true)
  const offU1 = view.getUint32(44, true)
  const offBg = view.getUint32(48, true)
  const offTgIdx = view.getUint32(52, true)
  const offTg = view.getUint32(56, true)

  const vocabText = raw.toString('utf8', offVocab, offVocab + vocabLen)
  const words = vocabText.split('\0')
  const wordToId = new Map()
  for (let i = 0; i < n1; i += 1) wordToId.set(words[i], i)

  const u1ProbOff = offU1
  const u1BowOff = offU1 + align4(n1 * 2)
  const bgOffOff = u1BowOff + align4(n1 * 2)
  const u1Prob = new Int16Array(buf, base + u1ProbOff, n1)
  const u1Bow = new Int16Array(buf, base + u1BowOff, n1)
  const bgOff = new Uint32Array(buf, base + bgOffOff, n1 + 1)

  const bgW2 = new Uint8Array(buf, base + offBg, n2 * 3)
  const bgProb = new Int16Array(buf, base + offBg + align4(n2 * 3), n2)

  const tBgIdx = new Uint32Array(buf, base + offTgIdx, n2Bow)
  const tBgBow = new Int16Array(buf, base + offTgIdx + n2Bow * 4, n2Bow)
  const tgOff = new Uint32Array(buf, base + offTgIdx + n2Bow * 4 + align4(n2Bow * 2), n2Bow + 1)

  const tgW3 = new Uint8Array(buf, base + offTg, n3 * 3)
  const tgProb = new Int16Array(buf, base + offTg + align4(n3 * 3), n3)

  const unkProb = unkId < n1 ? u1Prob[unkId] / SCALE : -6.5
  const commaId = wordToId.get('，') ?? -1
  const periodId = wordToId.get('。') ?? -1

  function findBg(w1, w2) {
    let lo = bgOff[w1]
    let hi = bgOff[w1 + 1] - 1
    while (lo <= hi) {
      const mid = (lo + hi) >>> 1
      const o = mid * 3
      const v = bgW2[o] | (bgW2[o + 1] << 8) | (bgW2[o + 2] << 16)
      if (v === w2) return mid
      if (v < w2) lo = mid + 1
      else hi = mid - 1
    }
    return -1
  }

  function findTgSlot(bgIdx) {
    let lo = 0
    let hi = n2Bow - 1
    while (lo <= hi) {
      const mid = (lo + hi) >>> 1
      const v = tBgIdx[mid]
      if (v === bgIdx) return mid
      if (v < bgIdx) lo = mid + 1
      else hi = mid - 1
    }
    return -1
  }

  function findTg(slot, w3) {
    let lo = tgOff[slot]
    let hi = tgOff[slot + 1] - 1
    while (lo <= hi) {
      const mid = (lo + hi) >>> 1
      const o = mid * 3
      const v = tgW3[o] | (tgW3[o + 1] << 8) | (tgW3[o + 2] << 16)
      if (v === w3) return mid
      if (v < w3) lo = mid + 1
      else hi = mid - 1
    }
    return -1
  }

  function unigram(id) {
    return id >= 0 && id < n1 ? u1Prob[id] / SCALE : unkProb
  }

  function bigram(w1, w2) {
    if (w2 < 0 || w2 >= n1) return unkProb + (w1 >= 0 && w1 < n1 ? u1Bow[w1] / SCALE : 0)
    if (w1 < 0 || w1 >= n1) return u1Prob[w2] / SCALE
    const idx = findBg(w1, w2)
    if (idx >= 0) return bgProb[idx] / SCALE
    return (u1Bow[w1] + u1Prob[w2]) / SCALE
  }

  function trigram(w1, w2, w3) {
    if (w1 < 0 || w1 >= n1 || w2 < 0 || w2 >= n1) return bigram(w2, w3)
    const bgIdx = findBg(w1, w2)
    if (bgIdx < 0) return bigram(w2, w3)
    const slot = findTgSlot(bgIdx)
    if (slot < 0) return bigram(w2, w3)
    if (w3 >= 0 && w3 < n1) {
      const tgIdx = findTg(slot, w3)
      if (tgIdx >= 0) return tgProb[tgIdx] / SCALE
    }
    return tBgBow[slot] / SCALE + bigram(w2, w3)
  }

  function topNext(prevWord, limit = 16, prev2Word = '') {
    const w1 = typeof prevWord === 'number' ? prevWord : (wordToId.get(prevWord) ?? -1)
    if (w1 < 0 || w1 >= n1) return []
    const scores = new Map()
    const lo = bgOff[w1]
    const hi = bgOff[w1 + 1]
    for (let i = lo; i < hi; i += 1) {
      const o = i * 3
      const w2 = bgW2[o] | (bgW2[o + 1] << 8) | (bgW2[o + 2] << 16)
      if (w2 === bosId || w2 === eosId || w2 === unkId || w2 === commaId || w2 === periodId) continue
      scores.set(w2, bgProb[i] / SCALE)
    }
    if (prev2Word) {
      const w0 = typeof prev2Word === 'number' ? prev2Word : (wordToId.get(prev2Word) ?? -1)
      if (w0 >= 0 && w0 < n1) {
        const bgIdx = findBg(w0, w1)
        if (bgIdx >= 0) {
          const slot = findTgSlot(bgIdx)
          if (slot >= 0) {
            const tlo = tgOff[slot]
            const thi = tgOff[slot + 1]
            for (let i = tlo; i < thi; i += 1) {
              const o = i * 3
              const w3 = tgW3[o] | (tgW3[o + 1] << 8) | (tgW3[o + 2] << 16)
              if (w3 === bosId || w3 === eosId || w3 === unkId || w3 === commaId || w3 === periodId) continue
              // Trigram match is strictly more specific than raw bigram
              scores.set(w3, tgProb[i] / SCALE + 0.15)
            }
          }
        }
      }
    }
    if (!scores.size) return []
    const top = []
    for (const [id, score] of scores) {
      if (top.length < limit) {
        top.push({ id, word: words[id], score })
        if (top.length === limit) top.sort((a, b) => b.score - a.score)
      } else if (score > top[top.length - 1].score) {
        top[top.length - 1] = { id, word: words[id], score }
        for (let k = top.length - 1; k > 0 && top[k].score > top[k - 1].score; k -= 1) {
          const tmp = top[k]
          top[k] = top[k - 1]
          top[k - 1] = tmp
        }
      }
    }
    top.sort((a, b) => b.score - a.score)
    return top
  }

  return {
    n1,
    n2,
    n3,
    bosId,
    eosId,
    unkId,
    unkProb,
    loadMs: Date.now() - started,
    id: (word) => wordToId.get(word) ?? -1,
    has: (word) => wordToId.has(word),
    word: (id) => (id >= 0 && id < n1 ? words[id] : ''),
    unigram,
    unigramWord: (word) => unigram(wordToId.get(word) ?? -1),
    bigram,
    trigram,
    bigramWord: (a, b) => bigram(wordToId.get(a) ?? -1, wordToId.get(b) ?? -1),
    trigramWord: (a, b, c) => trigram(wordToId.get(a) ?? -1, wordToId.get(b) ?? -1, wordToId.get(c) ?? -1),
    topNext,
  }
}
