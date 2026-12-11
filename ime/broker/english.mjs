import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..')

function keep(map, key, item, limit) {
  if (!key) return
  const list = map.get(key)
  if (!list) {
    map.set(key, [item])
    return
  }
  if (list.length < limit) {
    list.push(item)
    return
  }
  let min = 0
  for (let index = 1; index < list.length; index += 1) {
    if (list[index].freq < list[min].freq) min = index
  }
  if (item.freq > list[min].freq) list[min] = item
}

const words = []
const seen = new Set()

function add(text, freq) {
  const display = text.trim().toLowerCase().replace(/\s+/g, ' ')
  const compact = display.replace(/[^a-z']/g, '')
  if (!display || compact.length < 2 || compact.length > 32 || seen.has(display)) return
  seen.add(display)
  words.push({ display, compact, freq, category: display.includes(' ') ? 'phrase' : 'english' })
}

const wordFile = path.join(root, 'ime', 'dict', 'count_1w.txt')
try {
  const lines = fs.readFileSync(wordFile, 'utf8').split(/\r?\n/)
  lines.forEach((line, index) => {
    const parts = line.trim().split(/\s+/)
    const word = (parts[0] || '').toLowerCase()
    if (!/^[a-z][a-z'-]{1,24}$/.test(word)) return
    const count = Number(parts[1])
    const freq = Number.isFinite(count) && count > 0 ? Math.max(20, Math.min(130, Math.round(Math.log2(count + 2) * 4))) : Math.max(24, 120 - Math.floor(index / 80))
    add(word, freq)
  })
} catch {
  /* word list is optional */
}

const phraseFile = path.join(root, 'ime', 'dict', 'english-phrases.txt')
try {
  for (const line of fs.readFileSync(phraseFile, 'utf8').split(/\r?\n/)) {
    if (!line || line.startsWith('#')) continue
    const splitAt = line.lastIndexOf('\t')
    if (splitAt < 1) continue
    add(line.slice(0, splitAt), Number(line.slice(splitAt + 1)) || 80)
  }
} catch {
  /* phrases are optional */
}

const FIXES = new Map([
  ['teh', 'the'], ['recieve', 'receive'], ['seperate', 'separate'], ['definately', 'definitely'],
  ['occured', 'occurred'], ['untill', 'until'], ['wich', 'which'], ['thier', 'their'],
  ['becuase', 'because'], ['adress', 'address'], ['tommorow', 'tomorrow'], ['tommorrow', 'tomorrow'],
  ['wierd', 'weird'], ['freind', 'friend'], ['beleive', 'believe'], ['acheive', 'achieve'],
  ['accomodate', 'accommodate'], ['occassion', 'occasion'], ['goverment', 'government'],
  ['enviroment', 'environment'], ['knowlege', 'knowledge'], ['langauge', 'language'],
  ['realy', 'really'], ['truely', 'truly'], ['sucess', 'success'], ['begining', 'beginning'],
  ['comming', 'coming'], ['runing', 'running'], ['stoped', 'stopped'], ['writting', 'writing'],
  ['alot', 'a lot'], ['aswell', 'as well'], ['infront', 'in front'], ['infact', 'in fact'],
  ['ofcourse', 'of course'], ['atleast', 'at least'], ['eventhough', 'even though'],
  ['dont', "don't"], ['doesnt', "doesn't"], ['didnt', "didn't"], ['cant', "can't"], ['wont', "won't"],
  ['isnt', "isn't"], ['arent', "aren't"], ['wasnt', "wasn't"], ['werent', "weren't"],
  ['hasnt', "hasn't"], ['havent', "haven't"], ['hadnt', "hadn't"], ['wouldnt', "wouldn't"],
  ['couldnt', "couldn't"], ['shouldnt', "shouldn't"], ['mustnt', "mustn't"],
  ['im', "I'm"], ['ive', "I've"], ['youre', "you're"], ['theyre', "they're"], ['theres', "there's"],
  ['hes', "he's"], ['shes', "she's"], ['whats', "what's"], ['thats', "that's"],
])

const prefix = new Map()
const exact = new Map()
const byLetters = new Map()

function lettersOf(text) {
  return String(text || '').toLowerCase().replace(/[^a-z]/g, '')
}

function remember(item, force = false) {
  const key = lettersOf(item.compact || item.display)
  if (!key) return
  const prev = byLetters.get(key)
  const phrase = item.display.includes(' ')
  const prevPhrase = prev?.display.includes(' ')
  if (!prev || force || (phrase && !prevPhrase) || (phrase === prevPhrase && item.freq > prev.freq)) {
    byLetters.set(key, item)
  }
}

for (const item of words) {
  exact.set(item.compact, item.freq > (exact.get(item.compact)?.freq || 0) ? item : exact.get(item.compact) || item)
  remember(item)
  const max = Math.min(item.compact.length, item.display.includes(' ') ? 12 : 6)
  for (let size = 1; size <= max; size += 1) {
    keep(prefix, lettersOf(item.compact).slice(0, size), item, size <= 2 ? 24 : 16)
  }
}
for (const [from, to] of FIXES) {
  remember({ display: to, compact: from, freq: 96, category: 'correct' }, true)
}

function segmentEnglish(input) {
  const n = input.length
  if (n < 4 || n > 48) return ''
  const best = Array(n + 1).fill(null)
  best[0] = { score: 0, words: 0, text: '' }
  for (let at = 0; at < n; at += 1) {
    const state = best[at]
    if (!state) continue
    const limit = Math.min(24, n - at)
    for (let len = 1; len <= limit; len += 1) {
      const slice = input.slice(at, at + len)
      if (len === 1 && slice !== 'a' && slice !== 'i') continue
      const item = byLetters.get(slice)
      if (!item) continue
      const pieces = item.display.includes(' ') ? item.display.split(' ').length : 1
      const short = len <= 2 && !item.display.includes(' ')
      const freq = short ? Math.min(item.freq, 36) : item.freq
      const gain = freq + len * 14 + (len >= 5 ? 40 : 0) + (item.display.includes(' ') ? 80 : 0) - pieces * 46
      const score = state.score + gain
      const nextAt = at + len
      const next = best[nextAt]
      if (next && next.score >= score) continue
      const text = state.text ? `${state.text} ${item.display}` : item.display
      best[nextAt] = { score, words: state.words + pieces, text }
    }
  }
  const end = best[n]
  if (!end || end.words < 2 || !end.text.includes(' ')) return ''
  return end.text.replace(/\bi\b/g, 'I')
}

export const englishCount = words.length

export function hasEnglishWord(input) {
  const raw = String(input || '').toLowerCase().replace(/[^a-z]/g, '')
  const hit = exact.get(raw)
  return Boolean(hit && hit.compact === raw)
}

export function englishFollow(word) {
  const prefix = `${String(word || '').toLowerCase()} `
  const hits = words.filter((item) => item.display.startsWith(prefix)).sort((a, b) => b.freq - a.freq)
  const found = []
  const seenFollow = new Set()
  for (const item of hits) {
    const next = item.display.slice(prefix.length).split(' ')[0]
    if (!next || seenFollow.has(next)) continue
    seenFollow.add(next)
    found.push(next)
    if (found.length >= 6) break
  }
  return found
}

export function suggestEnglish(input, cap = false) {
  const raw = input.toLowerCase().replace(/[^a-z']/g, '')
  const letters = lettersOf(raw)
  if (!letters) return []
  const found = []
  const exactHit = exact.get(raw) || byLetters.get(letters)
  if (exactHit) found.push(exactHit)
  const bucket = prefix.get(letters) || prefix.get(letters.slice(0, Math.min(4, letters.length))) || []
  for (const item of bucket) {
    if (lettersOf(item.compact).startsWith(letters) || lettersOf(item.display).startsWith(letters)) found.push(item)
  }
  found.sort((a, b) => {
    const ae = lettersOf(a.compact) === letters || lettersOf(a.display) === letters ? 1 : 0
    const be = lettersOf(b.compact) === letters || lettersOf(b.display) === letters ? 1 : 0
    return be - ae || b.freq - a.freq || a.display.length - b.display.length
  })
  const whole = byLetters.get(letters)
  const sentence = whole?.display.includes(' ') ? whole.display.replace(/\bi\b/g, 'I') : (whole ? '' : segmentEnglish(letters))
  const used = new Set()
  const list = []
  const show = (text, category) => {
    const fixed = String(text || '').replace(/\bi\b/g, 'I')
    const word = cap && fixed ? fixed.charAt(0).toUpperCase() + fixed.slice(1) : fixed
    if (!word || used.has(word.toLowerCase())) return
    used.add(word.toLowerCase())
    list.push({ word, pinyin: raw, category, source: 'core', leftover: '' })
  }
  if (sentence) show(sentence, 'sentence')
  const corrected = FIXES.get(letters)
  if (corrected) show(corrected, 'correct')
  for (const item of found) show(item.display, item.category === 'correct' ? 'correct' : item.category)
  if (!used.has(raw)) show(raw, 'english')
  return list.slice(0, 36)
}
