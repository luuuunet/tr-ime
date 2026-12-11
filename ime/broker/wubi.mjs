import fs from 'node:fs'

const heads = Array.from({ length: 25 }, () => [])
const byCode = new Map()
let count = 0
const LETTERS = 'abcdefghijklmnopqrstuvwxy'
const NEAR = {
  q: 'wa', w: 'qeas', e: 'wrsd', r: 'etdf', t: 'ryfg', y: 'tugh', u: 'yihj', i: 'uokj', o: 'iplk', p: 'ol',
  a: 'qwsz', s: 'awedxz', d: 'serfcx', f: 'drtgvc', g: 'ftyhbv', h: 'gyujnb', j: 'huiknm', k: 'jiolm', l: 'kop',
  z: 'asx', x: 'zsdc', c: 'xdfv', v: 'cfgb', b: 'vghn', n: 'bhjm', m: 'njk',
}

export function loadWubi(file) {
  for (const bucket of heads) bucket.length = 0
  byCode.clear()
  count = 0
  let text = ''
  try {
    text = fs.readFileSync(file, 'utf8')
  } catch {
    return 0
  }
  let started = false
  for (const line of text.split(/\r?\n/)) {
    if (!started) {
      if (line === '...') started = true
      continue
    }
    if (!line || line.charCodeAt(0) === 35) continue
    const tab = line.indexOf('\t')
    if (tab < 1) continue
    const word = line.slice(0, tab).trim()
    if (!word) continue
    const rest = line.slice(tab + 1)
    const tab2 = rest.indexOf('\t')
    const code = (tab2 < 0 ? rest : rest.slice(0, tab2)).trim().toLowerCase()
    if (!/^[a-y]{1,4}$/.test(code)) continue
    const weightText = tab2 < 0 ? '' : rest.slice(tab2 + 1).split('\t')[0]
    const weight = Number(weightText)
    const entry = { word, code, weight: Number.isFinite(weight) ? weight : 0 }
    heads[code.charCodeAt(0) - 97].push(entry)
    const rows = byCode.get(code)
    if (rows) rows.push(entry)
    else byCode.set(code, [entry])
    count += 1
  }
  for (const rows of byCode.values()) rows.sort((left, right) => right.weight - left.weight || left.word.localeCompare(right.word, 'zh'))
  return count
}

export function wubiCount() {
  return count
}

function better(left, right, length, memory) {
  const leftExact = left.code.length === length ? 0 : 1
  const rightExact = right.code.length === length ? 0 : 1
  if (leftExact !== rightExact) return leftExact - rightExact
  if (left.code.length !== right.code.length) return left.code.length - right.code.length
  const leftUsed = memory?.get(left.word) || 0
  const rightUsed = memory?.get(right.word) || 0
  if (leftUsed !== rightUsed) return rightUsed - leftUsed
  if (left.weight !== right.weight) return right.weight - left.weight
  return left.word.localeCompare(right.word, 'zh')
}

function codeLetter(char) {
  return char >= 'a' && char <= 'y'
}

function bestWord(code, floor, memory) {
  const rows = byCode.get(code)
  if (!rows) return null
  let best = null
  let bestRank = -1
  for (const entry of rows) {
    const used = memory?.get(entry.word) || 0
    if (entry.weight < floor && used < 2) continue
    const rank = entry.weight + used * 1e8
    if (rank > bestRank) {
      bestRank = rank
      best = entry
    }
  }
  return best
}

function corrections(input, memory) {
  const found = new Map()
  const note = (code, penalty, floor) => {
    if (!code || code === input || code.length < 2 || code.length > 4) return
    for (let i = 0; i < code.length; i += 1) if (!codeLetter(code[i])) return
    const best = bestWord(code, floor, memory)
    if (!best) return
    const prev = found.get(best.word)
    if (!prev || penalty < prev.penalty || (penalty === prev.penalty && best.weight > prev.weight)) {
      found.set(best.word, { word: best.word, code: best.code, weight: best.weight, penalty })
    }
  }
  for (let i = 0; i < input.length; i += 1) {
    note(input.slice(0, i) + input.slice(i + 1), 90, 1500000)
    if (i + 1 < input.length) note(input.slice(0, i) + input[i + 1] + input[i] + input.slice(i + 2), 40, 200000)
    const neighbors = NEAR[input[i]] || ''
    for (const ch of neighbors) {
      if (!codeLetter(ch) || ch === input[i]) continue
      note(input.slice(0, i) + ch + input.slice(i + 1), 50, 200000)
    }
    for (const ch of LETTERS) {
      if (ch === input[i]) continue
      if (!neighbors.includes(ch)) note(input.slice(0, i) + ch + input.slice(i + 1), 170, 8000000)
      if (input.length < 4) note(input.slice(0, i) + ch + input.slice(i), neighbors.includes(ch) ? 80 : 110, neighbors.includes(ch) ? 800000 : 2000000)
    }
  }
  if (input.length < 4) {
    for (const ch of LETTERS) note(input + ch, 110, 2000000)
  }
  return [...found.values()].sort((left, right) => left.penalty - right.penalty || right.weight - left.weight)
}

export function suggestWubi(input, memory, limit = 48) {
  const key = String(input || '').toLowerCase()
  if (!count || !/^[a-z]{1,4}$/.test(key)) return []
  const wild = key.includes('z')
  const hits = []
  const accept = (entry) => {
    if (entry.code.length < key.length) return
    for (let i = 0; i < key.length; i += 1) {
      if (key.charCodeAt(i) === 122) continue
      if (entry.code.charCodeAt(i) !== key.charCodeAt(i)) return
    }
    hits.push(entry)
  }
  if (wild) {
    for (const bucket of heads) {
      for (const entry of bucket) accept(entry)
    }
  } else {
    const slot = key.charCodeAt(0) - 97
    if (slot < 0 || slot > 24) return []
    for (const entry of heads[slot]) accept(entry)
  }
  hits.sort((left, right) => better(left, right, key.length, memory))
  const exactWords = new Set(hits.map((item) => item.word))
  const fixes = wild || key.length < 3 ? [] : corrections(key, memory).filter((item) => !exactWords.has(item.word))
  const bestHit = hits.reduce((best, item) => Math.max(best, item.weight), 0)
  const bestExact = hits.reduce((best, item) => item.code.length === key.length ? Math.max(best, item.weight) : best, 0)
  const worthy = fixes.filter((item) => item.weight >= 2000000 && item.penalty <= 110)
  worthy.sort((left, right) => right.weight - left.weight || left.penalty - right.penalty)
  const lead = []
  for (const item of worthy) {
    if (bestExact >= 20000000) continue
    if (bestHit >= 2000000 && item.weight < bestHit * 8) continue
    if (bestExact >= 1000000 && item.code.length < key.length) continue
    if (bestExact >= 1000000 && item.code.length === key.length && item.weight < bestExact * 20) continue
    lead.push(item)
    if (lead.length >= 3) break
  }
  const leadWords = new Set(lead.map((item) => item.word))
  const tail = fixes.filter((item) => item.penalty <= 80 && !leadWords.has(item.word)).slice(0, 2)
  const seen = new Set()
  const out = []
  const push = (item, fix) => {
    if (!item || seen.has(item.word)) return
    seen.add(item.word)
    out.push({ word: item.word, code: item.code, weight: item.weight, fix })
  }
  for (const item of lead.slice(0, 4)) push(item, true)
  for (const item of hits) {
    push(item, false)
    if (out.length >= limit) break
  }
  if (out.length < limit) {
    for (const item of tail.slice(0, 3)) {
      push(item, true)
      if (out.length >= limit) break
    }
  }
  return out
}
