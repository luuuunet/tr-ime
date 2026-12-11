import { execFile } from 'node:child_process'
import fs from 'node:fs'
import net from 'node:net'
import os from 'node:os'
import path from 'node:path'
import { fileURLToPath } from 'node:url'
import { phrasePinyin } from '../../src/engine/chars.ts'
import { isPinyinPrefix, isSyllable, splitSyllables } from '../../src/engine/pinyin.ts'
import { correctSentence, grammarEdits } from '../../src/engine/grammar.ts'
import { englishCount, hasEnglishWord, suggestEnglish } from './english.mjs'
import { learnPassage } from '../../src/engine/learn.ts'
import { categoryLabel, detectIndustry } from '../../src/engine/ime.ts'
import { LEXICON_PINYIN } from '../../src/engine/lexicon.ts'
import { loadHotwords } from '../../shared/hotwords.mjs'
import { toSimplifiedText, toTaiwanText, toTraditionalText } from './script.mjs'
import { watchToolbars } from './onebar.mjs'
import { loadWubi, suggestWubi } from './wubi.mjs'
import { attachWordEmojis, emojiForWord } from './word-emoji.mjs'
import { createHabit } from './habit.mjs'
import { loadLM } from '../engine/lm.mjs'
import { buildLexicon } from '../engine/lexicon.mjs'
import { createUserLM } from '../engine/user-lm.mjs'
import { keepImportedWord, readImportFile } from './import-dict.mjs'
import { createPipeline } from './pipeline.mjs'

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..')
const dataDir = path.join(process.env.APPDATA || path.join(os.homedir(), '.trime'), 'TRIME')
const memoryPath = path.join(dataDir, 'memory.json')
const pairsPath = path.join(dataDir, 'pairs.json')
const grammarPath = path.join(dataDir, 'grammar.json')
const grammarOn = {
  de: true, typo: true, punct: true, fluency: true, en: true,
  cnPunct: true, fullWidth: false, predict: false, mixEn: true, custom: true, learn: true, wubiAuto: true,
  fuzzyZ: true, fuzzyC: true, fuzzyS: true, fuzzyN: true,
  fuzzyAng: true, fuzzyEng: true, fuzzyIng: true,
}
let fontSize = 0
let inputScheme = 'py'
const wubiMemory = new Map()
const wubiMemoryPath = path.join(dataDir, 'wubi.json')
function clampFontSize(value) {
  const number = Number(value)
  if (!Number.isFinite(number) || number <= 0) return 0
  return Math.max(12, Math.min(32, Math.round(number)))
}
function loadGrammar() {
  const saved = readJson(grammarPath, {})
  for (const key of Object.keys(grammarOn)) {
    if (typeof saved[key] === 'boolean') grammarOn[key] = saved[key]
  }
  if (saved.size != null) fontSize = clampFontSize(saved.size)
  inputScheme = saved.scheme === 'wb' ? 'wb' : 'py'
  wubiMemory.clear()
  const used = readJson(wubiMemoryPath, {})
  if (used && typeof used === 'object' && !Array.isArray(used)) {
    for (const [word, times] of Object.entries(used)) {
      const count = Number(times)
      if (word && Number.isFinite(count) && count > 0) wubiMemory.set(word, count)
    }
  }
}
function saveSettings() {
  writeJson(grammarPath, { ...grammarOn, size: fontSize, scheme: inputScheme })
}
function grammarStatus() {
  return `${Object.entries(grammarOn).map(([key, value]) => `${key}=${value ? 1 : 0}`).join(',')},size=${fontSize},scheme=${inputScheme}`
}
function noteWubi(word) {
  if (!word || grammarOn.learn === false) return
  wubiMemory.set(word, (wubiMemory.get(word) || 0) + 1)
  if (wubiMemory.size > 400) {
    const ranked = [...wubiMemory.entries()].sort((left, right) => right[1] - left[1]).slice(0, 400)
    wubiMemory.clear()
    for (const [text, times] of ranked) wubiMemory.set(text, times)
  }
  writeJson(wubiMemoryPath, Object.fromEntries(wubiMemory))
}
function toggleGrammar(id) {
  const groups = {
    fuzzy: ['fuzzyZ', 'fuzzyC', 'fuzzyS', 'fuzzyN', 'fuzzyAng', 'fuzzyEng', 'fuzzyIng'],
    fix: ['de', 'typo', 'punct', 'fluency', 'en'],
  }
  const group = groups[id]
  if (group) {
    const next = !group.every((key) => grammarOn[key] !== false)
    for (const key of group) grammarOn[key] = next
    saveSettings()
    return grammarStatus()
  }
  if (Object.prototype.hasOwnProperty.call(grammarOn, id)) {
    grammarOn[id] = !grammarOn[id]
    saveSettings()
  }
  return grammarStatus()
}
function setFontSize(value) {
  fontSize = clampFontSize(value)
  saveSettings()
  return grammarStatus()
}
loadGrammar()
const habit = createHabit({ file: path.join(dataDir, 'habit.json'), enabled: () => grammarOn.learn !== false })
const discoveredPath = path.join(dataDir, 'discovered.json')
const PUNCT = {
  ',': '，',
  '.': '。',
  '!': '！',
  '?': '？',
  ';': '；',
  ':': '：',
  '，': '，',
  '。': '。',
  '！': '！',
  '？': '？',
  '；': '；',
  '：': '：',
}

function readJson(file, fallback) {
  try {
    return JSON.parse(fs.readFileSync(file, 'utf8'))
  } catch {
    return fallback
  }
}

function writeJson(file, value) {
  try {
    fs.mkdirSync(dataDir, { recursive: true })
    const tmp = `${file}.${process.pid}.tmp`
    fs.writeFileSync(tmp, JSON.stringify(value))
    try {
      fs.renameSync(tmp, file)
    } catch {
      fs.writeFileSync(file, JSON.stringify(value))
      try { fs.unlinkSync(tmp) } catch {}
    }
  } catch (error) {
    console.error('TR_WRITE_ERR', file, String(error))
  }
}

const memory = readJson(memoryPath, [])
if (Array.isArray(memory)) habit.seed(memory)
let pairs = readJson(pairsPath, {})
if (!pairs || typeof pairs !== 'object' || Array.isArray(pairs)) pairs = {}
const userLM = createUserLM({ habit, getPairs: () => pairs, enabled: () => grammarOn.learn !== false })
if (Array.isArray(memory)) userLM.seedFromMemory(memory)
let persistPairs = true
const discovered = readJson(discoveredPath, [])
let hotHeat = {}
let hotTimer = null
let lexiconVersion = 0
let lmModel = null
let lexicon = null
let pipeline = null
function lexiconInfo(word) {
  return lexicon?.info(word) || null
}
let emojiIndex = []
const predictMap = new Map()
const customPhrases = new Map()
const simpleEnglish = new Map()
const customPath = path.join(dataDir, 'custom.txt')
const userDictPath = path.join(dataDir, 'user.dict.txt')

function addToMap(target, code, text) {
  const key = String(code || '').trim().toLowerCase()
  const value = String(text || '').trim()
  if (!key || !value) return
  const list = target.get(key) || []
  if (!list.includes(value)) list.push(value)
  target.set(key, list)
}

function addCustom(code, text) {
  addToMap(customPhrases, code, text)
}

function readCustomFile(file, target = customPhrases) {
  let text = ''
  try {
    text = fs.readFileSync(file, 'utf8')
  } catch {
    return
  }
  for (const line of text.split(/\r?\n/)) {
    if (!line || line.startsWith('#')) continue
    const splitAt = line.indexOf('\t')
    if (splitAt < 1) continue
    addToMap(target, line.slice(0, splitAt), line.slice(splitAt + 1))
  }
}

function loadCustom() {
  customPhrases.clear()
  simpleEnglish.clear()
  readCustomFile(path.join(root, 'ime', 'dict', 'simple-english.txt'), simpleEnglish)
  readCustomFile(customPath, customPhrases)
}

function rememberCustom(code, text) {
  const key = String(code || '').trim().toLowerCase()
  const value = String(text || '').trim()
  if (!key || !value || value === key) return
  const before = customPhrases.get(key) || []
  if (before.includes(value)) return
  addCustom(key, value)
  try {
    fs.mkdirSync(dataDir, { recursive: true })
    fs.appendFileSync(customPath, `${key}\t${value}\n`, 'utf8')
  } catch (error) {
    console.error('TR_CUSTOM_ERR', String(error))
  }
}

loadCustom()
let charMap = new Map()
let dailyRank = new Map()
const syllableChars = new Map()

const TONE = {
  ā: 'a', á: 'a', ǎ: 'a', à: 'a',
  ō: 'o', ó: 'o', ǒ: 'o', ò: 'o',
  ē: 'e', é: 'e', ě: 'e', è: 'e',
  ī: 'i', í: 'i', ǐ: 'i', ì: 'i',
  ū: 'u', ú: 'u', ǔ: 'u', ù: 'u',
  ǖ: 'v', ǘ: 'v', ǚ: 'v', ǜ: 'v', ü: 'v',
  ń: 'n', ň: 'n', ǹ: 'n', ḿ: 'm',
}

function untone(text) {
  let out = ''
  for (const char of text) out += TONE[char] || char
  return out.toLowerCase().replace(/[^a-z ]/g, ' ').replace(/\s+/g, ' ').trim()
}

function readCharPinyin() {
  const map = new Map()
  const file = path.join(root, 'ime', 'dict', 'extra', 'pinyin.txt')
  let text = ''
  try {
    text = fs.readFileSync(file, 'utf8')
  } catch {
    return map
  }
  for (const line of text.split(/\r?\n/)) {
    const matched = /^U\+([0-9A-F]+):\s*([^,\s#]+)/i.exec(line)
    if (!matched) continue
    const char = String.fromCodePoint(Number.parseInt(matched[1], 16))
    const pinyin = untone(matched[2]).replace(/ /g, '')
    if (pinyin && !map.has(char)) map.set(char, pinyin)
  }
  return map
}

function wordPinyin(word, charMap) {
  const parts = []
  for (const char of word) {
    const pinyin = charMap.get(char)
    if (!pinyin) return ''
    parts.push(pinyin)
  }
  return parts.join(' ')
}

const INDUSTRY_IDS = new Set(['tech', 'medical', 'legal', 'finance', 'edu', 'commerce', 'media', 'manufacture', 'gov'])
const FILE_CATEGORY = {
  THUOCL_IT: 'tech',
  THUOCL_caijing: 'finance',
  THUOCL_chengyu: 'idiom',
  THUOCL_diming: 'place',
  THUOCL_food: 'food',
  THUOCL_law: 'legal',
  THUOCL_lishimingren: 'person',
  THUOCL_medical: 'medical',
  THUOCL_poem: 'poem',
  THUOCL_animal: 'animal',
  THUOCL_car: 'car',
}

function rememberRow(table, word, pinyin, freq, category = 'common') {
  if (!word || !pinyin) return
  const size = [...word].length
  if (size < 1 || size > 16) return
  const prev = table.get(word)
  if (!prev || freq > prev[2]) {
    const industry = INDUSTRY_IDS.has(category) ? category : 'general'
    table.set(word, [word, pinyin, freq, [industry], category])
  }
}

function rankFreq(weight) {
  const value = Math.log2(weight + 2) * 12
  return Math.max(12, Math.min(360, Math.round(value * 100) / 100))
}

function loadCorpusChars(file) {
  let text = ''
  try {
    text = fs.readFileSync(file, 'utf8')
  } catch {
    return 0
  }
  const marker = text.indexOf('\n...')
  if (marker >= 0) text = text.slice(marker + 4)
  let count = 0
  for (const line of text.split(/\r?\n/)) {
    if (!line || line.startsWith('#')) continue
    const parts = line.split('\t')
    if (parts.length < 3) continue
    const word = parts[0].trim()
    if ([...word].length !== 1) continue
    const pinyin = parts[1].trim().toLowerCase().replace(/ü/g, 'v')
    if (!isSyllable(pinyin)) continue
    const weight = Number(parts[2]) || 0
    if (weight < 1) continue
    rememberSyllableChar(word, pinyin, weight)
    count += 1
  }
  return count
}

function loadRimeDict(table, file) {
  let text = ''
  try {
    text = fs.readFileSync(file, 'utf8')
  } catch {
    return 0
  }
  const marker = text.indexOf('\n...')
  if (marker >= 0) text = text.slice(marker + 4)
  let added = 0
  for (const line of text.split(/\r?\n/)) {
    if (!line || line.startsWith('#')) continue
    const parts = line.split('\t')
    if (parts.length < 2) continue
    const word = parts[0].trim()
    const size = [...word].length
    if (size < 2 || size > 12) continue
    const pinyin = parts[1].trim().toLowerCase().replace(/ü/g, 'v')
    const syllables = pinyin.split(/\s+/).filter(Boolean)
    if (syllables.length < 2 || syllables.some((item) => !isSyllable(item))) continue
    const weight = Number(parts[2]) || 0
    if (weight < 30) continue
    const freq = rankFreq(weight)
    const prev = table.get(word)
    if (prev) prev[2] = freq
    else {
      rememberRow(table, word, pinyin, freq, 'phrase')
      added += 1
    }
  }
  return added
}

function loadUserDict(table) {
  let text = ''
  try {
    text = fs.readFileSync(userDictPath, 'utf8')
  } catch {
    return []
  }
  const rows = []
  const seen = new Set()
  for (const raw of text.split(/\r?\n/)) {
    const line = raw.trim()
    if (!line || line.startsWith('#')) continue
    const tab = line.indexOf('\t')
    if (tab < 1) continue
    const word = line.slice(0, tab).trim()
    const pinyin = line.slice(tab + 1).trim().toLowerCase().replace(/ü/g, 'v')
    const syllables = pinyin.split(/\s+/).filter(Boolean)
    const size = [...word].length
    if (!keepImportedWord(word) || syllables.length !== size || syllables.some((item) => !isSyllable(item))) continue
    if (table.has(word) || seen.has(word)) continue
    seen.add(word)
    rows.push({ word, pinyin: syllables.join(' ') })
  }
  return rows
}

function importDictFile(file) {
  const source = String(file || '').trim()
  if (!source || !fs.existsSync(source)) return '找不到这个文件'
  let rows = []
  try {
    rows = readImportFile(source)
  } catch (error) {
    return `没能读这个词库：${error.message || error}`
  }
  const kept = []
  const seen = new Set()
  let existed = ''
  try {
    existed = fs.readFileSync(userDictPath, 'utf8')
  } catch {
    existed = ''
  }
  for (const line of existed.split(/\r?\n/)) {
    const tab = line.indexOf('\t')
    if (tab > 0) seen.add(line.slice(0, tab).trim())
  }
  let added = 0
  let dropped = 0
  for (const row of rows) {
    const word = String(row.word || '').trim()
    if (!keepImportedWord(word)) {
      dropped += 1
      continue
    }
    if (seen.has(word)) continue
    let pinyin = String(row.pinyin || '').trim().toLowerCase().replace(/ü/g, 'v')
    if (!pinyin) pinyin = wordPinyin(word, charMap)
    const syllables = pinyin.split(/\s+/).filter(Boolean)
    if (syllables.length !== [...word].length || syllables.some((item) => !isSyllable(item))) {
      dropped += 1
      continue
    }
    seen.add(word)
    kept.push(`${word}\t${syllables.join(' ')}`)
    added += 1
  }
  if (!added) return `没有新的行话可收。已跳过 ${dropped} 条唱词或过长的词`
  fs.mkdirSync(dataDir, { recursive: true })
  const body = existed && !existed.endsWith('\n') ? `${existed}\n` : existed
  fs.writeFileSync(userDictPath, `${body}${kept.join('\n')}\n`, 'utf8')
  loadDictionary()
  return `已收进 ${added} 条，跳过 ${dropped} 条`
}

function associationList(text) {
  if (grammarOn.predict === false || grammarOn.learn === false) return []
  const chars = [...String(text || '')].filter((ch) => ch >= '\u4e00' && ch <= '\u9fff')
  if (!chars.length) return []
  const whole = chars.join('')
  const last = chars[chars.length - 1]
  const tail = chars.length >= 2 ? chars.slice(-2).join('') : last
  const seen = new Set()
  const out = []
  const push = (word) => {
    const value = String(word || '').trim()
    if (!value || seen.has(value) || isEmojiText(value)) return
    if (chars.length >= 2 && value.startsWith(whole)) return
    seen.add(value)
    const known = lexiconInfo(value)
    out.push({ word: value, pinyin: known?.pinyin || '', category: 'phrase', source: 'memory', leftover: '', lead: true })
  }
  for (const word of learnedNext(tail)) push(word)
  if (tail !== last) for (const word of learnedNext(last)) push(word)
  return out.slice(0, 6)
}

function showAssociation(session, text) {
  const list = associationList(text)
  session.assoc = list.length > 0
  session.full = list
  session.page = 0
  session.grid = false
  session.cursor = 0
  return list
}

function loadDictionary() {
  const table = new Map()
  const base = path.join(root, 'ime', 'dict', 'pinyin_simp.dict.yaml')
  try {
    for (const line of fs.readFileSync(base, 'utf8').split(/\r?\n/)) {
      if (!line || line.startsWith('#') || line.startsWith('---') || line.startsWith('name:') || line.startsWith('version:') || line.startsWith('sort:') || line === '...') continue
      const parts = line.split('\t')
      if (parts.length < 2) continue
      const word = parts[0].trim()
      const pinyin = parts[1].trim().toLowerCase().replace(/ü/g, 'v')
      const weight = Number(parts[2]) || 0
      if ([...word].length === 1) rememberSyllableChar(word, pinyin, weight, 'dict')
      if ([...word].length === 1 && weight < 80) continue
      const freq = Math.max(12, Math.min(130, Math.round(Math.log2(weight + 2) * 7)))
      rememberRow(table, word, pinyin, freq, 'common')
    }
  } catch {
    /* base dictionary is optional */
  }
  const corpusFile = path.join(root, 'ime', 'dict', 'extra', 'rime-ice', '8105.dict.yaml')
  const corpusCount = loadCorpusChars(corpusFile)
  const readingCount = loadReadingChars(path.join(root, 'ime', 'dict', 'extra', 'pinyin.txt'))
  console.log('TR_CORPUS', corpusCount, 'TR_READINGS', readingCount)
  finishSyllableChars()
  const baseCount = table.size
  let phraseCount = 0
  const phraseFile = path.join(root, 'ime', 'dict', 'extra', 'large_pinyin.txt')
  try {
    for (const line of fs.readFileSync(phraseFile, 'utf8').split(/\r?\n/)) {
      if (!line || line.startsWith('#')) continue
      const splitAt = line.indexOf(':')
      if (splitAt < 1) continue
      const word = line.slice(0, splitAt).trim()
      const pinyin = untone(line.slice(splitAt + 1))
      if ([...word].length < 2) continue
      if (table.has(word)) continue
      rememberRow(table, word, pinyin, 36, 'phrase')
      phraseCount += 1
    }
  } catch {
    /* phrase list is optional */
  }
  charMap = readCharPinyin()
  let domainCount = 0
  const extraDir = path.join(root, 'ime', 'dict', 'extra')
  let names = []
  try {
    names = fs.readdirSync(extraDir).filter((name) => name.startsWith('THUOCL_'))
  } catch {
    names = []
  }
  for (const name of names) {
    const text = fs.readFileSync(path.join(extraDir, name), 'utf8')
    for (const line of text.split(/\r?\n/)) {
      const parts = line.trim().split(/\s+/)
      if (parts.length < 2) continue
      const word = parts[0]
      if (table.has(word) || [...word].length < 2) continue
      const pinyin = wordPinyin(word, charMap)
      if (!pinyin) continue
      const weight = Number(parts[1]) || 1
      const freq = Math.max(20, Math.min(110, Math.round(Math.log2(weight + 2) * 6)))
      rememberRow(table, word, pinyin, freq, FILE_CATEGORY[name.replace(/\.txt$/, '')] || 'common')
      domainCount += 1
    }
  }
  let gameCount = 0
  const gameFile = path.join(root, 'ime', 'dict', 'games.dict.yaml')
  try {
    for (const line of fs.readFileSync(gameFile, 'utf8').split(/\r?\n/)) {
      if (!line || line.startsWith('#')) continue
      const parts = line.split('\t')
      if (parts.length < 2) continue
      const before = table.size
      rememberRow(table, parts[0].trim(), parts[1].trim().toLowerCase().replace(/ü/g, 'v'), Number(parts[2]) || 120, 'game')
      if (table.size !== before || (table.get(parts[0].trim()) && Number(parts[2]) >= 120)) gameCount += 1
    }
  } catch {
    /* game list is optional */
  }
  const emojiRows = []
  const emojiFile = path.join(root, 'ime', 'dict', 'emoji.dict.yaml')
  try {
    for (const line of fs.readFileSync(emojiFile, 'utf8').split(/\r?\n/)) {
      if (!line || line.startsWith('#')) continue
      const parts = line.split('\t')
      if (parts.length < 2) continue
      const word = parts[0].trim()
      const pinyin = parts[1].trim().toLowerCase()
      if (!word || !pinyin) continue
      emojiRows.push([word, pinyin, Number(parts[2]) || 126, ['general'], 'emoji'])
    }
  } catch {
    /* emoji list is optional */
  }
  emojiIndex = emojiRows.map((row) => ({ word: row[0], compact: row[1].replace(/\s+/g, '') }))
  predictMap.clear()
  const keepPredict = (key, word, freq) => {
    const list = predictMap.get(key)
    if (!list) {
      predictMap.set(key, [{ word, freq }])
      return
    }
    if (list.some((item) => item.word === word)) return
    if (list.length < 12) {
      list.push({ word, freq })
      return
    }
    let min = 0
    for (let index = 1; index < list.length; index += 1) {
      if (list[index].freq < list[min].freq || (list[index].freq === list[min].freq && [...list[index].word].length > [...list[min].word].length)) min = index
    }
    if (freq > list[min].freq || (freq === list[min].freq && [...word].length < [...list[min].word].length)) list[min] = { word, freq }
  }
  let rimeCount = 0
  const rimeDir = path.join(root, 'ime', 'dict', 'extra', 'rime-ice')
  rimeCount += loadRimeDict(table, path.join(rimeDir, 'base.dict.yaml'))
  rimeCount += loadRimeDict(table, path.join(rimeDir, 'ext.dict.yaml'))
  let spokenCount = 0
  const spokenFile = path.join(root, 'ime', 'dict', 'phrases.dict.yaml')
  try {
    for (const line of fs.readFileSync(spokenFile, 'utf8').split(/\r?\n/)) {
      if (!line || line.startsWith('#')) continue
      const parts = line.split('\t')
      if (parts.length < 2) continue
      const word = parts[0].trim()
      const pinyin = parts[1].trim().toLowerCase().replace(/ü/g, 'v')
      const freq = Math.max(80, Math.min(320, Number(parts[2]) || 220))
      const before = table.get(word)
      rememberRow(table, word, pinyin, freq, 'common')
      if (!before || freq > before[2]) spokenCount += 1
    }
  } catch {
    /* spoken phrases are optional */
  }
  let placeCount = 0
  const placeFile = path.join(root, 'ime', 'dict', 'places.dict.yaml')
  try {
    for (const line of fs.readFileSync(placeFile, 'utf8').split(/\r?\n/)) {
      if (!line || line.startsWith('#')) continue
      const parts = line.split('\t')
      if (parts.length < 2) continue
      const word = parts[0].trim()
      const placeChars = [...word]
      if (!word || table.has(word) || placeChars.length < 2 || placeChars.length > 16) continue
      if (word.includes('村村') || (placeChars.length >= 5 && word.endsWith('村'))) continue
      const pinyin = parts[1].trim().toLowerCase().replace(/ü/g, 'v')
      if (!pinyin) continue
      rememberRow(table, word, pinyin, Number(parts[2]) || 64, 'place')
      placeCount += 1
    }
  } catch {
    /* place names are optional */
  }
  let domainBoost = 0
  const domainFile = path.join(root, 'ime', 'dict', 'domain.dict.yaml')
  try {
    for (const line of fs.readFileSync(domainFile, 'utf8').split(/\r?\n/)) {
      if (!line || line.startsWith('#')) continue
      const parts = line.split('\t')
      if (parts.length < 2) continue
      const word = parts[0].trim()
      const pinyin = parts[1].trim().toLowerCase().replace(/ü/g, 'v')
      const freq = Math.max(80, Math.min(180, Number(parts[2]) || 150))
      const category = (parts[3] || 'common').trim()
      if (!word || !pinyin || [...word].length < 2 || [...word].length > 16) continue
      const prev = table.get(word)
      if (!prev) {
        rememberRow(table, word, pinyin, freq, category)
        domainBoost += 1
      } else if ([...word].length >= 3 && prev[2] < freq) {
        prev[2] = freq
        prev[4] = category
        domainBoost += 1
      }
    }
  } catch {
    /* domain list is optional */
  }
  let dailyCount = 0
  dailyRank = new Map()
  const dailyFile = path.join(root, 'ime', 'dict', 'extra', 'freq', 'common-pinyin.txt')
  try {
    for (const line of fs.readFileSync(dailyFile, 'utf8').split(/\r?\n/)) {
      if (!line || line.startsWith('词语')) continue
      const parts = line.split('\t').map((item) => item.trim()).filter(Boolean)
      if (parts.length < 3) continue
      const word = parts[0]
      const size = [...word].length
      if (size < 2 || size > 8) continue
      const flat = untone(parts[1]).replace(/ /g, '')
      const split = splitSyllables(flat)
      if (!split.parts.length || split.rest) continue
      const pinyin = split.parts.join(' ')
      const rank = Number(parts[2]) || 50000
      if (!dailyRank.has(word) || rank < dailyRank.get(word)) dailyRank.set(word, rank)
      const freq = Math.max(88, Math.min(230, Math.round(250 - Math.log2(rank + 1) * 11)))
      const prev = table.get(word)
      if (!prev) {
        rememberRow(table, word, pinyin, freq, 'common')
        dailyCount += 1
      } else if (size <= 4 && rank <= 20000 && prev[2] < freq) {
        prev[2] = freq
        dailyCount += 1
      }
    }
  } catch {
    /* daily word list is optional */
  }
  const loadPhraseJson = (file, floor) => {
    let text = ''
    try {
      text = fs.readFileSync(file, 'utf8')
    } catch {
      return 0
    }
    let rows = []
    try {
      rows = JSON.parse(text)
    } catch {
      return 0
    }
    let added = 0
    for (const item of rows) {
      const word = String(item?.token || '').trim()
      const reading = item?.encode?.[0]
      if (!word || !Array.isArray(reading) || reading.length < 2) continue
      const size = [...word].length
      if (size < 2 || size > 12) continue
      const pinyin = reading.join(' ').toLowerCase().replace(/ü/g, 'v')
      if (!/^([a-z]+ )+[a-z]+$/.test(pinyin)) continue
      if (table.has(word)) continue
      rememberRow(table, word, pinyin, floor, 'common')
      added += 1
    }
    return added
  }
  const slangCount = loadPhraseJson(path.join(root, 'ime', 'dict', 'extra', 'freq', 'slang.json'), 120)
  const chatCount = loadPhraseJson(path.join(root, 'ime', 'dict', 'extra', 'freq', 'chat.json'), 150)
  const modernBoost = new Map()
  let modernCount = 0
  try {
    let freq = 190
    let rankOverride = null
    const skipped = []
    const unknown = []
    for (const raw of fs.readFileSync(path.join(root, 'ime', 'dict', 'modern.words.txt'), 'utf8').split(/\r?\n/)) {
      const line = raw.trim()
      if (!line || line.startsWith('#')) continue
      const set = /^@freq\s+(\d+)/.exec(line)
      if (set) {
        freq = Math.max(80, Math.min(320, Number(set[1])))
        rankOverride = null
        continue
      }
      // 「@rank 数字」单独给这一段排名（越小越靠前），词频仍用 @freq，不互相牵连。
      const setRank = /^@rank\s+(-?\d+)/.exec(line)
      if (setRank) {
        rankOverride = Number(setRank[1])
        continue
      }
      const bar = line.indexOf('|')
      const word = (bar < 0 ? line : line.slice(0, bar)).trim()
      const given = bar < 0 ? '' : line.slice(bar + 1).trim().toLowerCase().replace(/ü/g, 'v')
      const size = [...word].length
      if (size < 2 || size > 16) continue
      const prev = table.get(word)
      let pinyin = given
      if (!pinyin && prev) pinyin = prev[1]
      if (!pinyin) pinyin = phrasePinyin(word) || wordPinyin(word, charMap)
      if (!pinyin) {
        skipped.push(word)
        continue
      }
      const syllables = pinyin.split(/\s+/).filter(Boolean)
      if (syllables.length < 2 || syllables.some((item) => !isSyllable(item))) {
        skipped.push(word)
        continue
      }
      if (!prev) unknown.push(`${word}:${pinyin}`)
      rememberRow(table, word, syllables.join(' '), size >= 3 ? Math.min(freq, 185) : freq, 'common')
      const rank = rankOverride ?? Math.round(20000 - (freq - 150) * 200)
      if (size <= 3 && (!dailyRank.has(word) || rank < dailyRank.get(word))) dailyRank.set(word, rank)
      const prevMod = modernBoost.get(word)
      if (!prevMod || freq > prevMod.freq || (rankOverride !== null && (prevMod.rank === null || rankOverride < prevMod.rank))) {
        modernBoost.set(word, { freq, rank: rankOverride })
      }
      modernCount += 1
    }
    if (skipped.length) console.log('TR_MODERN_SKIPPED', skipped.join(' '))
    if (process.env.TR_MODERN_NEW) console.log('TR_MODERN_NEW', unknown.join(' '))
  } catch {
    /* modern word list is optional */
  }
  const userRows = loadUserDict(table)
  if (userRows.length) console.log(`TR_USER_DICT added=${userRows.length}`)
  const rows = [...table.values()]
  table.clear()
  const lmPath = path.join(root, 'ime', 'dict', 'lm.bin')
  lmModel = loadLM(lmPath)
  console.log(`TR_LM n1=${lmModel.n1} n2=${lmModel.n2} n3=${lmModel.n3} ms=${lmModel.loadMs}`)
  lexicon = buildLexicon({ rows, userRows, syllableChars, modernBoost, dailyRank, lm: lmModel })
  for (const [word, info] of lexicon.wordInfo) {
    const chars = [...word]
    if (chars.length < 2 || chars.length > 8) continue
    const freq = info.freq || 100
    for (let size = 1; size < chars.length && size <= 2; size += 1) {
      keepPredict(chars.slice(0, size).join(''), word, freq)
    }
  }
  const mem = process.memoryUsage()
  console.log(`TR_LEX words=${lexicon.stats.words} common=${lexicon.stats.commonWords} rareKeys=${lexicon.stats.rareKeys} exact=${lexicon.stats.exactKeys} fuzzy=${lexicon.stats.fuzzyKeys} brief=${lexicon.stats.briefKeys} prefix=${lexicon.stats.prefixKeys} ms=${lexicon.stats.buildMs}`)
  console.log(`TR_MEM heap=${Math.round(mem.heapUsed / 1048576)} rss=${Math.round(mem.rss / 1048576)}`)
  pipeline = createPipeline({
    lm: lmModel,
    lexicon,
    userLM,
    getGrammarOn: () => grammarOn,
    getInputScheme: () => inputScheme,
    getCustomPhrases: () => customPhrases,
    getSimpleEnglish: () => simpleEnglish,
    getHotHeat: () => hotHeat,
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
  })
  lexiconVersion += 1
  console.log(`TR_DICT ${rows.length} base=${baseCount} phrase=${phraseCount} rime=${rimeCount} spoken=${spokenCount} domain=${domainCount} game=${gameCount} place=${placeCount} boost=${domainBoost} daily=${dailyCount} slang=${slangCount} chat=${chatCount} modern=${modernCount} emoji=${emojiRows.length} en=${englishCount}`)
  const wubiRows = loadWubi(path.join(root, 'ime', 'dict', 'wubi86.dict.yaml'))
  console.log('TR_WUBI', wubiRows)
}

function remember(word, pinyin, boost = 1, persist = true, made = false) {
  if (!word || !pinyin || isEmojiText(word)) return
  const found = memory.find((item) => item.word === word)
  if (found) {
    found.count += boost
    found.lastUsed = Date.now()
    const next = String(pinyin || '').replace(/\s+/g, '').toLowerCase()
    const prev = String(found.pinyin || '').replace(/\s+/g, '').toLowerCase()
    if (!(prev.length > next.length && prev.startsWith(next))) found.pinyin = pinyin
    if (made) found.made = true
  } else {
    const row = { word, pinyin, count: boost, lastUsed: Date.now() }
    if (made) row.made = true
    memory.push(row)
  }
  memory.sort((a, b) => b.count - a.count || b.lastUsed - a.lastUsed)
  memory.splice(1200)
  if (persist) writeJson(memoryPath, memory)
}

function noteSpell(session, word, pinyin) {
  const text = String(word || '')
  const chars = [...text]
  const py = String(pinyin || '').trim().toLowerCase()
  const one = chars.length === 1 && chars[0] >= '\u4e00' && chars[0] <= '\u9fff' && /^[a-z]+$/.test(py)
  if (!one) {
    session.spell = null
    return
  }
  const now = Date.now()
  const stopNext = '的了着过呢吗啊呀嘛是有不也就都还又在和与或及被把给从向对我你他她它这那'
  const prev = session.spell
  const gap = prev ? now - prev.at : 0
  if (prev && [...prev.word].length === 1 && gap <= 4000 && !stopNext.includes(chars[0])) {
    const whole = prev.word + text
    const joined = `${prev.pinyin} ${py}`.trim()
    remember(whole, joined, lexiconInfo(whole) ? 1 : 3, true, !lexiconInfo(whole))
    session.spell = null
    return
  }
  session.spell = stopNext.includes(chars[0]) ? null : { word: text, pinyin: py, at: now }
}

function learnText(text) {
  const result = learnPassage(toSimplifiedText(text), (word) => lexiconInfo(word), (word) => wordPinyin(word, charMap) || null)
  const fresh = []
  for (const item of result.words) {
    remember(item.word, item.pinyin, item.boost, false)
    if (item.fresh) fresh.push({ text: item.word, source: item.category })
  }
  if (result.words.length) writeJson(memoryPath, memory)
  if (fresh.length) addDiscovered(fresh)
  return result
}

function addDiscovered(items) {
  const known = new Set(discovered.map((item) => item.word))
  let changed = false
  for (const item of items) {
    if (LEXICON_PINYIN.has(item.text) || known.has(item.text)) continue
    const pinyin = phrasePinyin(item.text) ?? ''
    discovered.unshift({ word: item.text, pinyin, source: item.source, at: Date.now() })
    known.add(item.text)
    changed = true
  }
  if (changed) {
    discovered.splice(240)
    writeJson(discoveredPath, discovered)
  }
}

async function refreshHotwords() {
  try {
    const data = await loadHotwords()
    hotHeat = {}
    for (const item of data.items) hotHeat[item.text] = item.heat || 1
    addDiscovered(data.items)
  } catch {
    /* keep the previous list */
  }
}

function createSession() {
  return { input: '', recent: '', committed: 0, script: 'hans', mode: 'zh', cap: false, page: 0, full: [], assoc: false, url: false, cursor: 0, calc: false }
}

function nearFuzzy(input, other) {
  if (!input || !other || input === other) return false
  const once = [
    (text) => text.replace(/iang/g, 'ian').replace(/uang/g, 'uan').replace(/ang/g, 'an'),
    (text) => text.replace(/eng/g, 'en'),
    (text) => text.replace(/ing/g, 'in'),
    (text) => text.replace(/zh/g, 'z'),
    (text) => text.replace(/ch/g, 'c'),
    (text) => text.replace(/sh/g, 's'),
    (text) => text.replace(/l/g, 'n'),
    (text) => text.replace(/n/g, 'l'),
    (text) => text.replace(/f/g, 'h'),
    (text) => text.replace(/h/g, 'f'),
    (text) => text.replace(/r/g, 'l'),
    (text) => text.replace(/v/g, 'u'),
  ]
  return once.some((apply) => apply(input) === other || apply(other) === input)
}

function fuzzyOf(text, flags = grammarOn) {
  let out = text
  if (flags.fuzzyAng !== false) out = out.replace(/iang/g, 'ian').replace(/uang/g, 'uan').replace(/ang/g, 'an')
  if (flags.fuzzyEng !== false) out = out.replace(/eng/g, 'en')
  if (flags.fuzzyIng !== false) out = out.replace(/ing/g, 'in')
  if (flags.fuzzyZ !== false) out = out.replace(/zh/g, 'z')
  if (flags.fuzzyC !== false) out = out.replace(/ch/g, 'c')
  if (flags.fuzzyS !== false) out = out.replace(/sh/g, 's')
  if (flags.fuzzyN !== false) {
    out = out.replace(/f/g, 'h').replace(/r/g, 'l').replace(/l/g, 'n').replace(/v/g, 'u')
  }
  return out
}

function timedCandidates(input) {
  const now = new Date()
  const pad = (value) => String(value).padStart(2, '0')
  const week = '日一二三四五六'[now.getDay()]
  if (input === 'rq') {
    return [`${now.getFullYear()}年${now.getMonth() + 1}月${now.getDate()}日`, `${now.getFullYear()}-${pad(now.getMonth() + 1)}-${pad(now.getDate())}`]
  }
  if (input === 'sj') return [`${pad(now.getHours())}:${pad(now.getMinutes())}`, `${pad(now.getHours())}:${pad(now.getMinutes())}:${pad(now.getSeconds())}`]
  if (input === 'xq') return [`星期${week}`]
  return []
}

const WEB_HOSTS = [
  'www.baidu.com', 'www.google.com', 'www.bing.com', 'www.qq.com', 'www.taobao.com',
  'www.jd.com', 'www.bilibili.com', 'www.zhihu.com', 'www.weibo.com', 'www.163.com',
  'www.sina.com.cn', 'www.douyin.com', 'www.github.com', 'www.microsoft.com', 'www.apple.com',
  'www.youtube.com', 'www.wikipedia.org', 'www.gov.cn', 'www.126.com', 'www.gmail.com',
  'www.openai.com', 'www.xiaohongshu.com', 'www.meituan.com', 'www.csdn.net', 'www.iqiyi.com',
]
const SITE_STEMS = new Set(['baidu', 'google', 'bing', 'qq', 'taobao', 'jd', 'bilibili', 'zhihu', 'weibo', 'douyin', 'github', 'youtube', 'microsoft', 'apple', 'sina', 'gmail', 'outlook', 'yahoo', 'sohu', 'iqiyi', 'youku', 'tencent', 'alibaba', 'tmall', 'meituan', 'xiaohongshu', 'xhs', 'weixin', 'alipay', 'csdn', 'openai', 'chatgpt', 'wikipedia', 'amazon', 'reddit', 'netflix', 'bilibili', '163', '126'])
const MAIL_HOSTS = ['qq.com', '163.com', '126.com', 'gmail.com', 'outlook.com', 'hotmail.com', 'icloud.com', 'foxmail.com', 'sina.com', 'sohu.com', 'yahoo.com']
const WEB_TLDS = ['com', 'cn', 'net', 'org', 'com.cn', 'edu', 'gov', 'io', 'co', 'app', 'dev', 'ai', 'top', 'xyz', 'vip', 'shop', 'site', 'online', 'tech', 'me', 'tv', 'cc', 'hk', 'tw']

function urlSuggestions(input) {
  const raw = String(input || '')
  const list = []
  const push = (word) => {
    if (!word || list.some((item) => item.word === word)) return
    list.push(asCandidate(word, 'english'))
  }
  if (raw === 'www') {
    push('www.')
    for (const host of WEB_HOSTS) push(host)
    push('www')
    return list
  }
  if (raw === 'http') {
    push('http://')
    push('https://')
    push('http')
    return list
  }
  if (raw === 'https') {
    push('https://')
    push('https')
    return list
  }
  if (raw === 'ftp') {
    push('ftp://')
    push('ftp')
    return list
  }
  const at = raw.indexOf('@')
  if (at >= 0) {
    const name = raw.slice(0, at)
    const host = raw.slice(at + 1)
    for (const mail of MAIL_HOSTS) {
      if (!host || mail.startsWith(host)) push(`${name}@${mail}`)
    }
    push(raw)
    return list.slice(0, 9)
  }
  const matches = WEB_HOSTS.filter((host) => host.startsWith(raw) && host !== raw)
  for (const host of matches) push(host)
  if (/^[a-z0-9.-]+$/i.test(raw) && raw.endsWith('.')) {
    const stem = raw.slice(0, -1).toLowerCase()
    if (SITE_STEMS.has(stem)) push(`www.${stem}.com`)
    for (const tld of WEB_TLDS) push(raw + tld)
  }
  if (/^[a-z0-9-]+$/i.test(raw) && raw.length >= 2 && !/^(www|https?|ftp)$/i.test(raw) && !raw.includes('.')) {
    for (const tld of ['com', 'cn', 'net', 'org']) push(`${raw}.${tld}`)
    push(`www.${raw}.com`)
  }
  push(raw)
  return list.slice(0, 9)
}

function isFullPinyin(input) {
  const { parts, rest } = splitSyllables(input)
  return !rest && parts.join('') === input
}

function shouldStartDomain(input) {
  const raw = String(input || '')
  if (!/^[a-z0-9][a-z0-9-]{0,62}$/i.test(raw)) return false
  if (SITE_STEMS.has(raw.toLowerCase())) return true
  return !isFullPinyin(raw)
}

function preferWeb(input, list) {
  const raw = String(input || '')
  if (/^(www|https?|ftp)$/i.test(raw)) {
    const urls = urlSuggestions(raw)
    const rest = list.filter((item) => !urls.some((url) => url.word === item.word))
    return [...urls, ...rest].slice(0, 36)
  }
  if (SITE_STEMS.has(raw.toLowerCase())) {
    const urls = [asCandidate(`${raw}.com`, 'english'), asCandidate(`www.${raw}.com`, 'english'), asCandidate(`${raw}.cn`, 'english')]
    const rest = list.filter((item) => !urls.some((url) => url.word === item.word))
    const chineseFirst = rest[0] && rest[0].category !== 'english' ? [rest[0]] : []
    const tail = chineseFirst.length ? rest.slice(1) : rest
    return [...chineseFirst, ...urls, ...tail].slice(0, 36)
  }
  return list
}

function keepUrl(input) {
  return /^(www\.|https?:\/\/|ftp:\/\/)/i.test(input)
    || input === 'www' || input === 'http' || input === 'https' || input === 'ftp'
    || input.includes('@')
    || /^\d{1,3}(\.\d{0,3}){0,3}$/.test(input)
    || /^[a-z0-9-]+(\.[a-z0-9-]+)+$/i.test(input)
}

function takeUrlKey(session, key) {
  const input = session.input || ''
  if (!input && !session.url) return false
  if (session.url && /^[a-z0-9./:@_\-?=&%+]$/i.test(key)) return true
  if ((key === '.' || key === '。') && /^(www|https?|ftp)$/i.test(input)) return true
  if ((key === '.' || key === '。') && keepUrl(input)) return true
  if ((key === '.' || key === '。') && shouldStartDomain(input)) return true
  if ((key === '.' || key === '。') && /^\d{1,3}(\.\d{1,3})*$/.test(input)) return true
  if (key === ':' && /^https?$/i.test(input)) return true
  if (key === '/' && /^https?:\/?$/i.test(input)) return true
  if (key === '@' && /^[a-z0-9._+-]+$/i.test(input)) return true
  if (/^\d$/.test(key) && /^\d{1,3}(\.\d{1,3})*$/.test(input)) return true
  return false
}

function pushUrl(session, key) {
  const ch = key === '。' ? '.' : key
  session.url = true
  session.input += ch
  session.grid = false
  session.assoc = false
  session.page = 0
  const list = urlSuggestions(session.input)
  session.full = list
  return response('', session.input, list.slice(0, 9), 0, session)
}

function asCandidate(word, category = 'phrase') {
  return { word, pinyin: '', category, source: 'core', leftover: '' }
}

function rememberSyllableChar(word, pinyin, weight, kind = 'corpus') {
  if (!word || !isSyllable(pinyin) || !isHanChar(word)) return
  const value = Number(weight)
  if (!Number.isFinite(value) || value < 0) return
  const list = syllableChars.get(pinyin)
  const item = { word, weight: value, kind }
  if (list) list.push(item)
  else syllableChars.set(pinyin, [item])
}

function finishSyllableChars() {
  for (const [syllable, list] of syllableChars) {
    const best = new Map()
    for (const item of list) {
      const prev = best.get(item.word) || { word: item.word, dict: -1, corpus: -1, reading: -1 }
      if (item.kind === 'dict') prev.dict = Math.max(prev.dict, item.weight)
      else if (item.kind === 'reading') prev.reading = Math.max(prev.reading, item.weight)
      else prev.corpus = Math.max(prev.corpus, item.weight)
      best.set(item.word, prev)
    }
    const ranked = [...best.values()].sort((a, b) => {
      const tier = (item) => (item.dict >= 0 ? 0 : item.corpus >= 0 ? 1 : 2)
      const at = tier(a)
      const bt = tier(b)
      if (at !== bt) return at - bt
      const aw = at === 0 ? a.dict : at === 1 ? a.corpus : a.reading
      const bw = bt === 0 ? b.dict : bt === 1 ? b.corpus : b.reading
      if (aw !== bw) return bw - aw
      return a.word.localeCompare(b.word, 'zh')
    })
    syllableChars.set(syllable, ranked.slice(0, 360).map((item) => ({
      word: item.word,
      weight: item.dict >= 0 ? item.dict : item.corpus >= 0 ? item.corpus : item.reading,
    })))
  }
}

function untoneReading(text) {
  const marks = {
    ā: 'a', á: 'a', ǎ: 'a', à: 'a',
    ē: 'e', é: 'e', ě: 'e', è: 'e',
    ī: 'i', í: 'i', ǐ: 'i', ì: 'i',
    ō: 'o', ó: 'o', ǒ: 'o', ò: 'o',
    ū: 'u', ú: 'u', ǔ: 'u', ù: 'u',
    ǖ: 'v', ǘ: 'v', ǚ: 'v', ǜ: 'v', ü: 'v',
    ń: 'n', ň: 'n', ǹ: 'n',
  }
  return [...String(text || '').toLowerCase()].map((char) => marks[char] || char).join('').replace(/[^a-z]/g, '')
}

function loadReadingChars(file) {
  let text = ''
  try {
    text = fs.readFileSync(file, 'utf8')
  } catch {
    return 0
  }
  let count = 0
  for (const line of text.split(/\r?\n/)) {
    const matched = /^U\+([0-9A-F]+):\s*([^#]+)/i.exec(line)
    if (!matched) continue
    const code = Number.parseInt(matched[1], 16)
    if (!Number.isFinite(code)) continue
    const word = String.fromCodePoint(code)
    const readings = matched[2].trim().split(/\s+/)[0].split(',')
    readings.forEach((reading, index) => {
      const syllable = untoneReading(reading)
      if (!syllable) return
      rememberSyllableChar(word, syllable, index === 0 ? 1 : 0, 'reading')
      count += 1
    })
  }
  return count
}

function homophoneChars(input) {
  if (!input) return []
  const { parts, rest } = splitSyllables(input)
  if (rest || parts.length !== 1) return []
  const exactName = parts[0]
  const exact = syllableChars.get(exactName) || []
  const merged = new Map()
  for (const item of exact) merged.set(item.word, item.weight)
  const key = fuzzyOf(exactName)
  for (const [name, list] of syllableChars) {
    if (name === exactName || fuzzyOf(name) !== key) continue
    for (const item of list) {
      if (merged.has(item.word)) continue
      merged.set(item.word, item.weight * 0.6)
    }
  }
  return [...merged.entries()]
    .map(([word, weight]) => ({ word, weight }))
    .sort((a, b) => b.weight - a.weight)
    .slice(0, 360)
}

const DAILY_SECOND = new Set('的了吗呢吧啊呀们个下过是要会能'.split(''))

function previewBoost(word) {
  const chars = [...String(word || '')]
  if (chars.length === 2 && chars[0] === chars[1]) return 40
  if (chars.length === 2 && DAILY_SECOND.has(chars[1])) return 32
  return chars.length === 2 ? 6 : 0
}

function syllableLeft(pinyin, input) {
  const parts = String(pinyin || '').split(/\s+/).filter(Boolean)
  let pos = 0
  let full = 0
  for (const part of parts) {
    if (pos >= input.length) return parts.length - full
    if (input.startsWith(part, pos)) {
      pos += part.length
      full += 1
      continue
    }
    if (part.startsWith(input.slice(pos))) return parts.length - full
    return 9
  }
  return Math.max(0, parts.length - full)
}

function rememberedChar(input) {
  const typed = String(input || '').toLowerCase()
  let best = null
  for (const item of memory) {
    if (!item || item.made) continue
    const word = String(item.word || '')
    if ([...word].length !== 1) continue
    const compact = String(item.pinyin || '').replace(/\s+/g, '').toLowerCase()
    if (compact !== typed) continue
    if (!best || item.lastUsed > best.lastUsed || (item.lastUsed === best.lastUsed && (item.count || 0) > (best.count || 0))) best = item
  }
  if (!best) return null
  const fresh = Date.now() - (best.lastUsed || 0) <= 12 * 60 * 60 * 1000
  if ((best.count || 0) >= 2 || fresh) return best
  return null
}

function homophoneCandidates(session, list, tones) {
  const seen = new Set()
  const chars = []
  for (const item of tones) {
    if (!item.word || seen.has(item.word) || !isHanChar(item.word)) continue
    seen.add(item.word)
    chars.push({ word: item.word, pinyin: session.input, category: 'common', source: 'char', leftover: '' })
    if (chars.length >= 360) break
  }
  const chosen = rememberedChar(session.input)
  if (chosen?.word && isHanChar(chosen.word)) {
    const at = chars.findIndex((item) => item.word === chosen.word)
    if (at > 0) {
      const [item] = chars.splice(at, 1)
      chars.unshift(item)
    } else if (at < 0) {
      chars.unshift({ word: chosen.word, pinyin: session.input, category: 'common', source: 'char', leftover: '' })
    }
  }
  if (session.mode !== 'en') {
    const liked = habit.apply(session.input, chars, {
      singleOnly: true,
      make: (word) => ({ word, pinyin: session.input, category: 'common', source: 'char', leftover: '' }),
    })
    chars.splice(0, chars.length, ...liked)
  }
  const raw = String(session.input || '')
  const latin = raw ? raw[0].toUpperCase() + raw.slice(1).toLowerCase() : ''
  if (latin && !chars.some((item) => item.word === latin)) {
    chars.splice(Math.min(11, chars.length), 0, asCandidate(latin, 'english'))
  }
  const picked = (list || []).find((item) => item?.made && isHanChar(item.word))
  if (!picked) return chars
  const rest = chars.filter((item) => item.word !== picked.word)
  return [picked, ...rest]
}

function activeFull(session) {
  if (session.full?.length) return session.full
  if (!session.input) return session.full || []
  const list = candidatesFor(session)
  session.full = list
  return list
}

function pageSize(session) {
  return session?.grid ? 36 : 6
}

function leadItems(list, limit = 6) {
  const out = []
  for (const item of list || []) {
    if (item?.lead === false) continue
    out.push(item)
    if (out.length >= limit) break
  }
  return out
}

function activePage(session) {
  const full = activeFull(session)
  const size = pageSize(session)
  if ((session?.page || 0) === 0 && !session?.grid && full.some((item) => item?.lead === false)) return leadItems(full, size)
  const start = (session.page || 0) * size
  return full.slice(start, start + size)
}

function wubiItems(input, wide) {
  return suggestWubi(input, wubiMemory, wide ? 80 : 48).map((item) => ({
    word: item.word,
    pinyin: '',
    code: item.code,
    category: item.fix ? 'correct' : ([...item.word].length === 1 ? 'char' : 'phrase'),
    source: 'core',
    leftover: '',
    wubi: true,
    fix: Boolean(item.fix),
  }))
}

function showWubi(session, commit, input) {
  session.input = input
  session.url = false
  session.assoc = false
  session.page = 0
  session.grid = false
  const list = input ? wubiItems(input, false) : []
  session.full = list
  return response(commit, input, list.slice(0, pageSize(session)), 0, session)
}

function commitWubi(session, item, nextKey) {
  const word = present(session, item?.word || '')
  if (!word) return showWubi(session, '', nextKey || '')
  noteWubi(item.word)
  if (!nextKey) {
    const ending = /[。！？.!?]$/.test(word)
    const chunkIssue = grammarEdits(word, grammarOn).changes.length > 0
    if (ending || chunkIssue) {
      const fixed = applyAutoGrammar(session, word)
      if (fixed) {
        session.input = ''
        session.url = false
        session.full = []
        session.assoc = false
        session.page = 0
        const payload = response(fixed.text, '', [], fixed.replace, session)
        payload.notice = fixed.notice
        return payload
      }
    }
  }
  session.recent = (session.recent + word).slice(-400)
  session.committed += [...word].length
  return showWubi(session, word, nextKey || '')
}

function pushWubi(session, key) {
  const next = `${session.input || ''}${key}`
  if (next.length > 4) {
    const current = session.full?.length ? session.full : wubiItems(session.input, false)
    if (current.length) return commitWubi(session, current[0], key)
    return showWubi(session, '', key)
  }
  const list = wubiItems(next, session.grid)
  if (!list.length) {
    const current = session.input ? (session.full?.length ? session.full : wubiItems(session.input, false)) : []
    if (current.length) return commitWubi(session, current[0], key)
    return showWubi(session, '', '')
  }
  const exact = list.filter((item) => !item.fix && item.code.length === next.length)
  if (grammarOn.wubiAuto !== false && next.length === 4 && exact.length === 1 && !list[0]?.fix) return commitWubi(session, exact[0], '')
  session.input = next
  session.full = list
  session.url = false
  session.assoc = false
  session.page = 0
  session.grid = false
  return response('', next, list.slice(0, pageSize(session)), 0, session)
}

function isHanChar(word) {
  const chars = [...String(word || '')]
  if (chars.length !== 1) return false
  const code = chars[0].codePointAt(0)
  return (code >= 0x3400 && code <= 0x9fff)
    || (code >= 0xf900 && code <= 0xfaff)
    || (code >= 0x20000 && code <= 0x2ebef)
}

function syllableHan(syllable, limit) {
  return (syllableChars.get(syllable) || []).map((item) => item.word).filter(isHanChar).slice(0, limit)
}

function hanWord(word) {
  const chars = [...String(word || '')]
  return chars.length > 0 && chars.every((ch) => isHanChar(ch))
}

function byFamiliar(a, b) {
  const ra = dailyRank.get(a.word) ?? 1000000
  const rb = dailyRank.get(b.word) ?? 1000000
  if (ra !== rb) return ra - rb
  return (b.score || b.base || 0) - (a.score || a.base || 0)
}

function wordItem(word, pinyin, category = 'phrase') {
  return { word, pinyin, category, source: 'core', leftover: '' }
}

function fillFirstSyllable(session, list) {
  const input = String(session?.input || '').toLowerCase()
  const { parts, rest } = splitSyllables(input)
  if (session?.mode === 'en' || session?.url || rest || parts.length < 2) return list
  const rankOf = (word) => dailyRank.get(word) ?? 1000000
  const exactRows = [...(entryCache?.exact?.get(input) || [])].filter((entry) => hanWord(entry.word))
  for (const item of list || []) {
    const compact = String(item?.pinyin || '').replace(/\s+/g, '').toLowerCase()
    if (!hanWord(item?.word) || [...item.word].length !== parts.length || compact !== input) continue
    if (exactRows.some((entry) => entry.word === item.word)) continue
    exactRows.push(item)
  }
  exactRows.sort(byFamiliar)
  const sameLength = exactRows.filter((entry) => [...entry.word].length === parts.length)
  const otherLength = exactRows.filter((entry) => [...entry.word].length !== parts.length)
  const fuzzyKey = fuzzyOf(input)
  const fuzzyRows = fuzzyKey === input ? [] : [...(entryCache?.fuzzy?.get(fuzzyKey) || []), ...(entryCache?.exact?.get(fuzzyKey) || [])]
    .filter((entry) => hanWord(entry.word) && [...entry.word].length === parts.length && fuzzyOf(String(entry.compact || entry.pinyin || '').replace(/\s+/g, '')) === fuzzyKey)
  for (const item of list || []) {
    const compact = String(item?.pinyin || '').replace(/\s+/g, '').toLowerCase()
    if (!hanWord(item?.word) || [...item.word].length !== parts.length || !compact || compact === input) continue
    if (fuzzyOf(compact) !== fuzzyKey) continue
    if (fuzzyRows.some((entry) => entry.word === item.word)) continue
    fuzzyRows.push(item)
  }
  fuzzyRows.sort(byFamiliar)
  // 第一行只留这个读音的常用词。不造「词的」，不把拼音原文插在词中间，
  // 也不用单字硬拼词典里没有的词。生僻同音词留到翻页。
  const exactCommon = sameLength.filter((entry) => rankOf(entry.word) <= 31100)
  const exactRare = sameLength.filter((entry) => rankOf(entry.word) > 31100)
  const fuzzyGood = fuzzyRows.filter((entry) => rankOf(entry.word) <= 10000 && nearFuzzy(input, String(entry.compact || entry.pinyin || '').replace(/\s+/g, '').toLowerCase()))
  const solidExact = exactCommon.some((entry) => rankOf(entry.word) <= 15000)
  const compactOf = (item) => String(item?.pinyin || item?.compact || '').replace(/\s+/g, '').toLowerCase()
  const repairs = []
  for (const item of list || []) {
    if (!hanWord(item?.word) || (item.category !== 'correct' && item.category !== 'sentence')) continue
    const compact = compactOf(item)
    if (!compact || compact === input) continue
    repairs.push(item)
  }
  const page = []
  const restWords = []
  const seen = new Set()
  const add = (item, onPage) => {
    if (!item?.word || seen.has(item.word)) return
    seen.add(item.word)
    const copy = { ...item, lead: Boolean(onPage) && page.length < 6 }
    if (copy.lead) page.push(copy)
    else restWords.push({ ...copy, lead: false })
  }
  const asWord = (entry, category) => wordItem(entry.word, entry.pinyin || input, category || entry.category || 'phrase')
  const bestExactRank = exactCommon.length ? rankOf(exactCommon[0].word) : 1000000
  let rescued = null
  for (const item of list || []) {
    if (!hanWord(item?.word) || item.category === 'emoji' || item.category === 'english') continue
    const compact = compactOf(item)
    const sameSize = [...item.word].length === parts.length
    const mistype = sameSize && (item.category === 'correct' || item.category === 'sentence' || (compact && compact !== input))
    if (!mistype) continue
    const rank = rankOf(item.word)
    if (rank > 4000 || rank + 1500 >= bestExactRank) continue
    if (!rescued || rank < rankOf(rescued.word)) rescued = item
  }
  if (!rescued) {
    const fuzzyHit = fuzzyGood.find((entry) => rankOf(entry.word) <= 4000 && rankOf(entry.word) + 1500 < bestExactRank)
    if (fuzzyHit) rescued = fuzzyHit
  }
  if (rescued) add(asWord(rescued, rescued.category), true)
  if (parts.length >= 4) {
    const covered = (list || []).find((item) =>
      (item?.category === 'sentence' || item?.category === 'correct') &&
      hanWord(item?.word) &&
      [...item.word].length === parts.length &&
      compactOf(item) === input)
    if (covered) add(asWord(covered, covered.category), true)
  }
  for (const entry of exactCommon) {
    if (rescued && rankOf(entry.word) > 8000) continue
    add(asWord(entry), true)
  }
  const chineseOnPage = () => page.filter((item) => hanWord(item.word)).length
  if (!rescued && !chineseOnPage()) {
    for (const entry of exactRare.slice(0, 2)) add(asWord(entry), true)
  }
  if (!rescued && solidExact) {
    for (const entry of fuzzyGood) add(asWord(entry), chineseOnPage() < 4)
  }
  const headWord = page.find((item) => hanWord(item.word))
  const emoji = emojiForWord(headWord?.word)
  if (emoji && !seen.has(emoji)) {
    seen.add(emoji)
    page.splice(Math.min(1, page.length), 0, { ...wordItem(emoji, input, 'emoji'), lead: true })
    while (page.length > 6) restWords.unshift({ ...page.pop(), lead: false })
  }
  const showRaw = !chineseOnPage() || hasEnglishWord(input)
  if (!seen.has(input) && showRaw && page.length < 6) {
    seen.add(input)
    page.push({ ...wordItem(input, input, 'english'), lead: true })
  }
  for (const entry of exactRare) add(asWord(entry), false)
  for (const entry of fuzzyRows) add(asWord(entry), false)
  for (const entry of otherLength) {
    if (rankOf(entry.word) <= 60000) add(asWord(entry), false)
  }
  for (const item of repairs) add(asWord(item, item.category || 'correct'), false)
  if (!seen.has(input)) restWords.push({ ...wordItem(input, input, 'english'), lead: false })
  const chars = []
  for (const word of syllableHan(parts[0], 80)) {
    if (seen.has(word) || chars.includes(word)) continue
    chars.push(word)
    if (chars.length >= 120) break
  }
  return [...page, ...restWords, ...chars.map((word) => ({ ...wordItem(word, parts[0], 'common'), lead: false }))]
}

function arrangeCandidates(list, input) {
  const typed = String(input || '').toLowerCase()
  const groups = []
  for (const item of list || []) {
    if (!item?.word) continue
    if (item.category === 'emoji' && groups.length) {
      groups[groups.length - 1].push(item)
      continue
    }
    groups.push([item])
  }
  const klass = (item) => {
    if (item.made) return -1
    const compact = String(item.pinyin || '').replace(/\s+/g, '').toLowerCase()
    const size = [...String(item.word)].length
    if (size >= 2 && compact === typed) return 0
    if (size >= 2 && compact && (typed.startsWith(compact) || compact.startsWith(typed))) return 1
    if (size === 1) return 2
    return 3
  }
  groups.sort((a, b) => {
    const left = klass(a[0])
    const right = klass(b[0])
    if (left !== right) return left - right
    if (left >= 2) return 0
    const ra = dailyRank.get(a[0].word) ?? 1000000
    const rb = dailyRank.get(b[0].word) ?? 1000000
    return ra - rb
  })
  return groups.flat()
}

// 繁体：直转之后紧跟一个台湾用语（软件→軟件 | 軟體），序号位置不乱
function taiwanVariants(session, list) {
  if (session?.script !== 'hant' || session.mode === 'en') return list
  const out = []
  const have = new Set((list || []).map((item) => item?.word))
  let scanned = 0
  for (const item of list || []) {
    out.push(item)
    if (!item?.word || scanned >= 14) continue
    if (item.leftover || !/[\u4e00-\u9fff]/.test(item.word) || (item.word.length > 1 && item.word.endsWith('的'))) continue
    if (item.category === 'emoji' || item.category === 'predict' || item.category === 'vraw' || item.category === 'custom' || item.category === 'english') continue
    scanned += 1
    const plain = toTraditionalText(item.word)
    const tw = toTaiwanText(item.word)
    if (!tw || tw === plain || have.has(tw)) continue
    have.add(tw)
    out.push({ ...item, word: tw, base: item.word, category: 'tw', wubi: false })
  }
  return out
}

// 习惯之后：上文语法习惯 → 行业习惯 → 热词，只在拼音对得上的词之间换位；其余保持原来的词频顺序
function personalOrder(session, list, typed) {
  if (!list?.length || !typed || session.mode === 'en' || session.url) return list
  const compactOf = (text) => String(text || '').replace(/\s+/g, '').toLowerCase()
  const groups = []
  for (const item of list) {
    if (!item?.word) continue
    if (item.category === 'emoji' && groups.length) {
      groups[groups.length - 1].push(item)
      continue
    }
    groups.push([item])
  }
  const byWord = new Map(groups.map((group) => [group[0].word, group]))

  // 自己打过的词由 habit.mjs 在 candidatesFor 里提前，这里不再动
  let rest = groups

  // 上文语法习惯 / 行业习惯 / 热词：只在"拼音对得上"的词之间换位置，别的槽位不动
  const prefer = grammarOn.predict === false ? [] : contextNext(session.recent || '')
  const industry = session.detected && session.detected !== 'general' ? session.detected : ''
  const fits = (group) => {
    const item = group[0]
    const word = String(item.word)
    if (item.lead === false) return false
    if (item.category === 'emoji' || item.category === 'english' || item.category === 'custom' || item.made) return false
    if ([...word].length > 1 && word.endsWith('的')) return false
    if (habit.strength(word) >= 0.6) return false
    const compact = compactOf(item.pinyin)
    return Boolean(compact) && compact === typed
  }
  const bonusOf = (group) => {
    const word = group[0].word
    const at = prefer.indexOf(word)
    let bonus = at >= 0 ? 300 - at * 20 : 0
    if (industry && group[0].category === industry) bonus += 150
    bonus += Math.min(100, (hotHeat[word] || 0) * 10)
    return bonus
  }
  if (prefer.length || industry || Object.keys(hotHeat).length) {
    const slots = []
    rest.forEach((group, index) => { if (fits(group)) slots.push(index) })
    if (slots.length >= 2) {
      const order = slots.map((index, rank) => ({ group: rest[index], rank, bonus: bonusOf(rest[index]) }))
        .sort((a, b) => b.bonus - a.bonus || a.rank - b.rank)
      const next = rest.slice()
      slots.forEach((index, at) => { next[index] = order[at].group })
      rest = next
    }
  }

  return rest.flat()
}

function showComposing(session, list) {
  session.full = list
  session.page = 0
  session.cursor = 0
  session.grid = false
  return response('', preeditOf(session), leadItems(list), 0, session)
}

function evalVMath(input) {
  const expr = String(input || '').slice(1)
  if (!/^[\d.+\-*/()]+$/.test(expr) || !/[+\-*/]/.test(expr)) return ''
  let i = 0
  const peek = () => expr[i]
  const number = () => {
    let text = ''
    if (peek() === '+' || peek() === '-') text += expr[i++]
    if (!/[\d.]/.test(peek() || '')) return null
    while (/[\d.]/.test(peek() || '')) text += expr[i++]
    const value = Number(text)
    return Number.isFinite(value) ? value : null
  }
  const factor = () => {
    if (peek() === '(') {
      i += 1
      const value = add()
      if (peek() === ')') i += 1
      return value
    }
    return number()
  }
  const term = () => {
    let value = factor()
    if (value == null) return null
    while (peek() === '*' || peek() === '/') {
      const op = expr[i++]
      const right = factor()
      if (right == null || (op === '/' && right === 0)) return null
      value = op === '*' ? value * right : value / right
    }
    return value
  }
  const add = () => {
    let value = term()
    if (value == null) return null
    while (peek() === '+' || peek() === '-') {
      const op = expr[i++]
      const right = term()
      if (right == null) return null
      value = op === '+' ? value + right : value - right
    }
    return value
  }
  const value = add()
  if (value == null || i !== expr.length || !Number.isFinite(value)) return ''
  const rounded = Math.round(value * 1e10) / 1e10
  return String(rounded)
}

// 设置里「V 模式」写在 hotkey.cfg（vmode=0/1）。每个进程各自缓存，这里按修改时间重读，别的程序改了也能立刻生效。
let vModeStamp = 0
let vModeCheckedAt = 0
let vModeOn = true
function vModeEnabled() {
  const now = Date.now()
  if (now - vModeCheckedAt < 300) return vModeOn
  vModeCheckedAt = now
  const file = path.join(dataDir, 'hotkey.cfg')
  try {
    const stamp = fs.statSync(file).mtimeMs
    if (stamp !== vModeStamp) {
      vModeStamp = stamp
      const hit = /^\s*vmode\s*=\s*(\d+)/m.exec(fs.readFileSync(file, 'utf8'))
      vModeOn = hit ? hit[1] !== '0' : true
    }
  } catch {
    vModeOn = true
  }
  return vModeOn
}

function rawVInput(input) {
  return vModeEnabled() && /^v[a-z0-9+\-*/().]*$/i.test(String(input || ''))
}

function vCandidates(input, session = null) {
  const raw = String(input || '')
  if (raw.toLowerCase() === 'v') {
    return [
      ['计算', 'calc'],
      ['剪贴板', 'clip'],
      ['常用语', 'phrase'],
      ['符号', 'symbol'],
      ['表情', 'emoji'],
      ['设置', 'settings'],
    ].map(([word, id]) => ({ word, pinyin: '', category: `vcmd:${id}`, source: 'core', leftover: '' }))
  }
  const lower = raw.toLowerCase()
  const upper = lower.toUpperCase()
  const body = lower.slice(1)
  const out = []
  const push = (word, category = 'english') => {
    if (!word || out.some((item) => item.word === word)) return
    out.push(asCandidate(word, category))
  }
  push(upper)
  const math = evalVMath(lower)
  if (math) push(math, 'phrase')
  if (body && session) {
    const saved = session.input
    const collect = (typed) => {
      session.input = typed
      const list = candidatesFor(session, true)
      const words = []
      for (const item of list || []) {
        const word = String(item?.word || '')
        if (!word || item.category === 'english' || item.category === 'emoji' || isEmojiText(word)) continue
        if (![...word].some((ch) => ch >= '\u3400' && ch <= '\u9fff')) continue
        const compact = String(item.pinyin || '').replace(/\s+/g, '').toLowerCase()
        const { parts } = splitSyllables(typed)
        if (parts.length <= 1) {
          const exact = new Set((syllableChars.get(parts[0] || '') || []).map((entry) => entry.word))
          if (!exact.has(word)) continue
        } else if (compact && compact !== typed && !typed.startsWith(compact) && !compact.startsWith(typed)) continue
        if (words.some((entry) => entry.word === word)) continue
        words.push(item)
        if (words.length >= 5) break
      }
      return words
    }
    let words = collect(body)
    if (!words.length) {
      const lead = splitSyllables(body).parts.join('')
      if (lead && lead !== body) words = collect(lead)
    }
    session.input = saved
    if (words[0]) push(`V${words[0].word}`, 'vraw')
    for (const item of words) push(item.word, 'vraw')
  }
  push(lower)
  if (body) push(body)
  return out
}

function withRawV(session, list) {
  const input = String(session?.input || '')
  if (!input || session?.mode === 'en' || session?.url || !vModeEnabled() || !/^v[a-z0-9]*$/i.test(input)) return list
  const raw = input.toLowerCase()
  const upper = raw.toUpperCase()
  const rest = (list || []).filter((item) => item && item.word !== raw && item.word !== upper)
  const lead = [asCandidate(raw, 'english')]
  if (upper !== raw) lead.push(asCandidate(upper, 'english'))
  return [...lead, ...rest]
}

function candidatesFor(session, skipRawV = false) {
  if (!pipeline) return []
  return pipeline.run(session, { skipRawV }).list
}

function sentenceHooks(session) {
  const hanOf = (text) => [...String(text || '')].filter((char) => char >= '\u4e00' && char <= '\u9fff')
  const before = hanOf(session.recent)
  const pairFor = (prev, word) => {
    const chars = prev ? hanOf(prev) : before
    if (!chars.length) return 0
    const keys = [chars[chars.length - 1]]
    if (chars.length >= 2) keys.unshift(chars.slice(-2).join(''))
    for (const key of keys) {
      const hit = pairList(key).find((item) => item.word === word)
      if (hit) return Math.min(70, 28 + (hit.count || 1) * 8)
    }
    return 0
  }
  return {
    wordBonus: (word) => {
      let bonus = 0
      const rank = dailyRank.get(word)
      // 《常用词表》里靠前的词，拼整句时优先于冷门同音词。
      if (rank !== undefined) bonus += rank <= 3000 ? 26 : rank <= 12000 ? 14 : rank <= 30000 ? 6 : 0
      const strength = habit.strength(word)
      if (strength >= 0.6) bonus += Math.min(60, Math.round(30 + strength * 10))
      return bonus
    },
    pairBonus: pairFor,
  }
}

function habitCandidate(word, py) {
  return { word, pinyin: py || '', score: 1_000_000, source: 'memory', leftover: '', category: 'phrase', base: 240 }
}

function markedPinyin(input) {
  if (!input) return ''
  const { parts, rest } = splitSyllables(input)
  return [...parts, rest].filter(Boolean).join("'")
}

function preeditOf(session) {
  if (!session?.input) return ''
  if (session.mode !== 'en' && rawVInput(session.input) && session.input.length > 1) {
    const marked = markedPinyin(session.input.slice(1))
    return marked ? `v'${marked}` : session.input
  }
  if (inputScheme === 'wb' && session.mode !== 'en' && !session.url) return session.input
  if (session.mode === 'en' || session.url || /^(www|https?|ftp)$/i.test(session.input)) {
    return session.cap ? session.input.charAt(0).toUpperCase() + session.input.slice(1) : session.input
  }
  return markedPinyin(session.input)
}

function shapeText(text) {
  if (!text || grammarOn.fullWidth !== true) return text
  let out = ''
  for (const char of text) {
    const code = char.codePointAt(0)
    if (code === 0x20) out += '　'
    else if (code >= 0x21 && code <= 0x7e) out += String.fromCodePoint(code + 0xfee0)
    else out += char
  }
  return out
}

function present(session, text) {
  if (!text || session?.script !== 'hant') return text
  if (/^[\u0000-\u007f]+$/.test(text)) return text
  return toTraditionalText(text)
}

function response(commit, preedit, list, replace = 0, session = null) {
  const seen = new Set()
  const words = []
  const labels = []
  for (const item of list) {
    const word = present(session, item.word)
    if (seen.has(word)) continue
    seen.add(word)
    words.push(word)
    labels.push(present(session, categoryLabel(item.category, item.source)))
    if (words.length >= (session?.grid ? 80 : 6)) break
  }
  const cursor = session?.grid ? Math.max(0, Math.min(session.cursor || 0, Math.max(words.length - 1, 0))) : 0
  return {
    commit: shapeText(present(session, commit)),
    preedit: present(session, preedit),
    candidates: words,
    categories: labels,
    replace,
    cursor,
    grid: session?.grid ? 1 : 0,
  }
}

function visibleItems(session, list) {
  const seen = new Set()
  const out = []
  const limit = session?.grid ? 400 : 6
  for (const item of list || []) {
    const word = present(session, item?.word || '')
    if (!word || seen.has(word)) continue
    seen.add(word)
    out.push(item)
    if (out.length >= limit) break
  }
  return out
}

function textUnits(word) {
  let units = 0
  for (const ch of [...String(word || '')]) units += ch.codePointAt(0) <= 0x7f ? 1 : 2
  return units
}

function packPages(items) {
  const rowBudget = 48
  const maxPerRow = 6
  const rowsPerPage = 5
  const rows = []
  let row = []
  let used = 0
  const push = () => {
    if (!row.length) return
    rows.push(row)
    row = []
    used = 0
  }
  for (const item of items || []) {
    const need = 3 + textUnits(item?.word)
    if (row.length && (row.length >= maxPerRow || used + need > rowBudget)) push()
    row.push(item)
    used += need
  }
  push()
  const pages = []
  for (let index = 0; index < rows.length; index += rowsPerPage) pages.push(rows.slice(index, index + rowsPerPage))
  return pages.length ? pages : [[[]]]
}

function gridPages(session) {
  return packPages(visibleItems(session, session.full || []))
}

function gridResponse(session) {
  const pages = gridPages(session)
  if (session.page >= pages.length) session.page = pages.length - 1
  if (session.page < 0) session.page = 0
  const rows = pages[session.page] || [[]]
  const flat = rows.flat()
  if (!flat.length) session.cursor = 0
  else if (session.cursor >= flat.length) session.cursor = flat.length - 1
  else if ((session.cursor || 0) < 0) session.cursor = 0
  const payload = response('', preeditOf(session), flat, 0, session)
  payload.spans = rows.map((line) => line.length).join(',')
  payload.grid = 1
  payload.page = session.page || 0
  payload.pages = pages.length
  return payload
}

function rowPlace(rows, cursor) {
  let offset = 0
  for (let index = 0; index < rows.length; index += 1) {
    const line = rows[index]
    if (cursor < offset + line.length) return { index, offset, col: cursor - offset, line }
    offset += line.length
  }
  const index = Math.max(0, rows.length - 1)
  return { index, offset: 0, col: 0, line: rows[index] || [] }
}

const WEAK_SUFFIX = new Set('的了着过呢吗吧啊呀嘛哦噢而与和或及被把给让从向对在是有不也就都还又里上下中内外后前时'.split(''))

function emojiRank(compact, input) {
  if (!compact) return -1
  if (compact === input) return 0
  if (!input || input.length < 3 || !compact.startsWith(input)) return -1
  const parts = splitSyllables(compact).parts
  if (!parts.length) return -1
  let acc = ''
  for (const part of parts) {
    if (acc === input) return 1
    const next = acc + part
    if (next === input) return 1
    if (next.startsWith(input)) return -1
    if (!input.startsWith(next)) return -1
    acc = next
  }
  return acc === input ? 0 : -1
}

function matchingEmojis(input, limit = 3) {
  if (!input || input.length < 2) return []
  // 单音节（shi、zai、guo）时表情只是按拼音硬配的，会把真正的字挤到第二、三位，不插；多音节完全同音才插。
  if (splitSyllables(input).parts.length < 2) return []
  const hits = []
  const seen = new Set()
  for (const item of emojiIndex) {
    if (!item.compact || seen.has(item.word)) continue
    const rank = emojiRank(item.compact, input)
    if (rank < 0) continue
    seen.add(item.word)
    hits.push({ rank, word: item.word, pinyin: item.compact, length: item.compact.length })
  }
  hits.sort((a, b) => a.rank - b.rank || a.length - b.length)
  return hits.slice(0, limit).map((item) => ({ word: item.word, pinyin: item.pinyin, category: 'emoji', source: 'core', leftover: '' }))
}

function insertEmojis(list, input) {
  const emojis = matchingEmojis(input, 1)
  if (!emojis.length) return list
  const words = list.filter((item) => item.category !== 'emoji' && !emojis.some((emoji) => emoji.word === item.word) && !isEmojiText(item.word))
  const at = words.length ? 1 : 0
  return [...words.slice(0, at), ...emojis, ...words.slice(at)]
}

function isEmojiText(word) {
  return /\p{Extended_Pictographic}/u.test(String(word || ''))
}

function pairList(key) {
  const list = pairs[key]
  return Array.isArray(list) ? list : []
}

function learnedNext(key) {
  return pairList(key)
    .filter((item) => item && item.word)
    .sort((a, b) => (b.count || 0) - (a.count || 0))
    .map((item) => item.word)
}

function rememberPair(prev, next) {
  const word = String(next || '').trim()
  if (!word || ![...word].some((char) => char >= '\u4e00' && char <= '\u9fff')) return
  if ([...word].length > 8) return
  const chars = [...String(prev || '')].filter((char) => char >= '\u4e00' && char <= '\u9fff')
  if (!chars.length) return
  const keys = [chars[chars.length - 1]]
  if (chars.length >= 2) keys.unshift(chars.slice(-2).join(''))
  for (const key of keys) {
    const list = pairList(key)
    const found = list.find((item) => item.word === word)
    if (found) found.count = (found.count || 0) + 1
    else list.push({ word, count: 1 })
    list.sort((a, b) => (b.count || 0) - (a.count || 0))
    pairs[key] = list.slice(0, 8)
  }
  if (persistPairs) writeJson(pairsPath, pairs)
}

function contextNext(text) {
  const chars = [...String(text || '')].filter((char) => char >= '\u4e00' && char <= '\u9fff')
  if (!chars.length) return []
  const last = chars[chars.length - 1]
  const tail = chars.length >= 2 ? chars.slice(-2).join('') : last
  const seen = new Set()
  const out = []
  const push = (word) => {
    const value = String(word || '')
    if (!value || seen.has(value) || isEmojiText(value)) return
    seen.add(value)
    out.push(value)
  }
  for (const word of learnedNext(tail)) push(word)
  if (tail !== last) for (const word of learnedNext(last)) push(word)
  for (const word of followWords(tail)) push(word)
  return out.slice(0, 12)
}

function followWords(word) {
  if (!word || isEmojiText(word)) return []
  const committed = [...word]
  const seen = new Set()
  return (predictMap.get(word) || [])
    .slice()
    .sort((a, b) => {
      const extraA = [...a.word].length - committed.length
      const extraB = [...b.word].length - committed.length
      const shortA = extraA <= 2
      const shortB = extraB <= 2
      if (shortA !== shortB && (shortA ? a.freq + 18 : b.freq + 18) >= (shortA ? b.freq : a.freq)) return shortA ? -1 : 1
      return b.freq - a.freq || extraA - extraB
    })
    .map((item) => [...item.word].slice(committed.length).join(''))
    .filter((extra) => {
      if (!extra || seen.has(extra) || extra.length > 4 || isEmojiText(extra)) return false
      if ([...extra].every((char) => char === committed[committed.length - 1])) return false
      if ([...extra].every((char) => WEAK_SUFFIX.has(char))) return false
      if (extra.length === 1 && !lexiconInfo(extra)) return false
      seen.add(extra)
      return true
    })
    .slice(0, 6)
}

function applyAutoGrammar(session, chunk) {
  const groups = ['de', 'typo', 'punct', 'fluency', 'en']
  if (!chunk || !groups.some((key) => grammarOn[key] !== false)) return null
  const sentence = `${session.recent || ''}${chunk}`
  const edited = grammarEdits(sentence, grammarOn)
  if (!edited.changes.length || edited.text === sentence) return null
  const replace = session.committed || 0
  session.recent = ''
  session.committed = 0
  const notice = edited.changes.slice(0, 3).map((item) => `${item.from} → ${item.to}`).join('\n')
  return { text: edited.text, replace, notice }
}

function expandedWord(session, candidate) {
  if (!candidate?.word) return ''
  let word = candidate.word
  let left = candidate.leftover || ''
  let guard = 0
  while (left && guard < 6) {
    guard += 1
    const saved = session.input
    session.input = left
    const list = candidatesFor(session)
    session.input = saved
    const next = (list || []).find((item) => item?.word && item.category !== 'emoji' && item.category !== 'predict')
    if (!next) break
    word += next.word
    const nextLeft = next.leftover || ''
    if (!nextLeft || nextLeft.length >= left.length) break
    left = nextLeft
  }
  return word
}

function choose(session, candidate, extra = '', force = false) {
  session.grid = false
  session.cursor = 0
  if (String(candidate?.category || '').startsWith('vcmd:')) {
    session.input = ''
    session.full = []
    session.page = 0
    session.assoc = false
    session.calc = candidate.category === 'vcmd:calc'
    const payload = response('', '', [], 0, session)
    payload.notice = candidate.category
    return payload
  }
  const word = candidate?.word ?? ''
  const prevContext = session.recent || ''
  const leftover = candidate && !extra && !force ? candidate.leftover : ''
  const learnWord = candidate?.category === 'tw' ? candidate.base : word
  if (learnWord && prevContext) rememberPair(prevContext, learnWord)
  if (candidate?.wubi) noteWubi(candidate.word)
  else if (candidate && grammarOn.learn !== false && candidate.category !== 'english' && candidate.category !== 'custom' && candidate.category !== 'vraw' && candidate.category !== 'emoji' && candidate.category !== 'predict' && !isEmojiText(candidate.word)) {
    const typed = String(session.input || '').toLowerCase().replace(/[^a-z]/g, '')
    const py = String(candidate.pinyin || '')
    const compact = py.replace(/\s+/g, '').toLowerCase()
    const code = /^[a-z]+$/.test(compact) ? py : typed
    const keep = candidate.category === 'tw' ? candidate.base : candidate.word
    remember(keep, code || typed)
    if (session.mode !== 'en' && !session.url && /[\u3400-\u9fff]/.test(keep)) {
      userLM.note(keep, leftover ? '' : typed, /^[a-z ]+$/.test(py) ? py : '')
    }
    if (session.mode !== 'en') noteSpell(session, keep, (/^[a-z]+$/.test(compact) ? compact : typed))
  }
  if (candidate && session.mode !== 'en' && session.input && (candidate.category === 'english' || candidate.category === 'custom')) {
    rememberCustom(session.input, candidate.word)
  }
  if (leftover) {
    session.recent += word
    session.committed += [...word].length
    session.input = leftover
    const list = candidatesFor(session)
    session.full = list
    session.page = 0
    return response(word, markedPinyin(leftover), leadItems(list), 0, session)
  }
  const chunk = `${word || session.input}${extra}`
  session.input = ''
  session.url = false
  if (!chunk) return response('', '', [], 0, session)
  if (candidate?.category === 'english' || candidate?.category === 'custom' || candidate?.category === 'vraw') {
    session.recent = (session.recent + chunk).slice(-400)
    session.committed += [...chunk].length
    session.full = []
    session.page = 0
    session.assoc = false
    session.grid = false
    session.cursor = 0
    return response(chunk, '', [], 0, session)
  }
  const ending = session.mode === 'en' ? /[.!?]$/ : /[。！？]$/
  const chunkIssue = grammarEdits(chunk, grammarOn).changes.length > 0
  if (ending.test(chunk) || chunkIssue) {
    const fixed = applyAutoGrammar(session, chunk)
    if (fixed) {
      const payload = response(fixed.text, '', [], fixed.replace, session)
      payload.notice = fixed.notice
      return payload
    }
  }
  session.recent = (session.recent + chunk).slice(-400)
  session.committed += [...chunk].length
  if (/[。！？.!?]$/.test(chunk)) {
    session.recent = ''
    session.committed = 0
  }
  session.page = 0
  session.grid = false
  session.cursor = 0
  return response(chunk, '', showAssociation(session, chunk), 0, session)
}

export function handleKey(session, key) {
  if (session.calc) {
    if (key === 'Escape') {
      session.calc = false
      session.input = ''
      session.full = []
      return response('', '', [], 0, session)
    }
    if (key === 'Backspace') session.input = [...session.input].slice(0, -1).join('')
    else if (/^[0-9+\-*/().]$/.test(key)) session.input += key
    else if (key !== 'Space' && key !== 'Enter') return response('', session.input, session.full || [], 0, session)
    if (!session.input) {
      session.calc = false
      session.full = []
      return response('', '', [], 0, session)
    }
    if (key === 'Space' || key === 'Enter') {
      const math = evalVMath('v' + session.input)
      const text = math || session.input
      session.calc = false
      session.input = ''
      session.full = []
      return response(text, '', [], 0, session)
    }
    const math = evalVMath('v' + session.input)
    const list = []
    if (math) list.push(asCandidate(math, 'phrase'))
    list.push(asCandidate(session.input, 'english'))
    session.full = list
    session.page = 0
    return response('', session.input, list, 0, session)
  }
  if (key === 'custom:reload') {
    loadCustom()
    return response('', '', [], 0, session)
  }
  if (key.startsWith('dict:')) {
    const note = importDictFile(key.slice(5))
    return response('', note, [], 0, session)
  }
  if (key === 'english' || key === 'chinese') {
    session.mode = key === 'english' ? 'en' : 'zh'
    session.input = ''
    session.cap = false
    return response('', '', [], 0, session)
  }
  if (key === 'g:get' || key.startsWith('g:')) {
    const id = key === 'g:get' ? '' : key.slice(2)
    if (id.startsWith('size=')) return response('', setFontSize(id.slice(5)), [], 0, session)
    if (id.startsWith('scheme=')) {
      inputScheme = id.slice(7) === 'wb' ? 'wb' : 'py'
      saveSettings()
      session.input = ''
      session.url = false
      session.full = []
      session.assoc = false
      session.page = 0
      return response('', grammarStatus(), [], 0, session)
    }
    return response('', id ? toggleGrammar(id) : grammarStatus(), [], 0, session)
  }
  if (key === 'scheme:wb' || key === 'scheme:py') {
    const next = key === 'scheme:wb' ? 'wb' : 'py'
    if (inputScheme !== next) {
      inputScheme = next
      saveSettings()
    }
    session.mode = 'zh'
    if (next === 'wb') session.script = 'hans'
    session.input = ''
    session.url = false
    session.full = []
    session.assoc = false
    session.page = 0
    session.cap = false
    return response('', '', [], 0, session)
  }
  if (key === 'hant' || key === 'hans' || key === 'script') {
    session.script = key === 'script' ? (session.script === 'hant' ? 'hans' : 'hant') : key
    session.mode = 'zh'
    return response('', session.script, [], 0, session)
  }
  if (key === 'mode:hans' || key === 'mode:hant' || key === 'mode:en') {
    if (key === 'mode:en') session.mode = 'en'
    else {
      session.mode = 'zh'
      session.script = key === 'mode:hant' ? 'hant' : 'hans'
      if (inputScheme !== 'py') {
        inputScheme = 'py'
        session.input = ''
        session.full = []
        session.url = false
        saveSettings()
      }
    }
    if (!session.input) return response('', '', [], 0, session)
    const list = session.mode === 'en' ? suggestEnglish(session.input, session.cap) : candidatesFor(session)
    session.full = list
    session.page = 0
    session.assoc = false
    return response('', preeditOf(session), list.slice(0, 9), 0, session)
  }
  if (key === 'grid' || key === 'ungrid') {
    session.grid = key === 'grid'
    session.page = 0
    session.cursor = 0
    if (session.grid) {
      if (!session.full?.length) session.full = candidatesFor(session)
      return gridResponse(session)
    }
    const page = activePage(session)
    return response('', preeditOf(session), page, 0, session)
  }
  if (session.grid && (key === 'left' || key === 'right' || key === 'up' || key === 'down')) {
    const pages = gridPages(session)
    let page = session.page || 0
    let cursor = session.cursor || 0
    const rowsOf = () => pages[page] || [[]]
    const lengthOf = () => rowsOf().reduce((sum, line) => sum + line.length, 0)
    if (key === 'right') {
      if (cursor < lengthOf() - 1) cursor += 1
      else if (page < pages.length - 1) { page += 1; cursor = 0 }
    } else if (key === 'left') {
      if (cursor > 0) cursor -= 1
      else if (page > 0) { page -= 1; cursor = Math.max(0, lengthOf() - 1) }
    } else if (key === 'down') {
      const place = rowPlace(rowsOf(), cursor)
      if (place.index < rowsOf().length - 1) {
        const next = rowsOf()[place.index + 1]
        cursor = place.offset + place.line.length + Math.min(place.col, next.length - 1)
      } else if (page < pages.length - 1) { page += 1; cursor = 0 }
    } else {
      const place = rowPlace(rowsOf(), cursor)
      if (place.index > 0) {
        const prev = rowsOf()[place.index - 1]
        cursor = place.offset - prev.length + Math.min(place.col, prev.length - 1)
      } else if (page > 0) {
        page -= 1
        const lines = rowsOf()
        const last = lines[lines.length - 1] || []
        let offset = 0
        for (const line of lines) offset += line.length
        cursor = Math.max(0, offset - last.length)
      }
    }
    session.page = page
    session.cursor = cursor
    return gridResponse(session)
  }
  const picked = /^pick:(\d+)$/.exec(key)
  if (picked) {
    const page = session.grid
      ? (gridPages(session)[session.page] || [[]]).flat()
      : visibleItems(session, activePage(session))
    const item = page[Number(picked[1])]
    if (!item) return response('', preeditOf(session), page, 0, session)
    session.grid = false
    session.cursor = 0
    return choose(session, item)
  }
  if (key === '-' || key === '=' || key === 'PageUp' || key === 'PageDown') {
    const nextPage = key === '=' || key === 'PageDown'
    if (nextPage && session.input && !session.grid) {
      session.grid = true
      session.page = 0
      session.cursor = 0
      if (!session.full?.length) session.full = candidatesFor(session)
      return gridResponse(session)
    }
    if (session.grid) {
      const pages = gridPages(session)
      if (!nextPage && !session.page) {
        session.grid = false
        session.page = 0
        session.cursor = 0
        return response('', preeditOf(session), activePage(session), 0, session)
      }
      if (nextPage && session.page < pages.length - 1) session.page += 1
      if (!nextPage && session.page > 0) session.page -= 1
      session.cursor = 0
      return gridResponse(session)
    }
    const full = session.full?.length ? session.full : candidatesFor(session)
    session.full = full
    session.cursor = 0
    const size = pageSize(session)
    const pages = Math.max(1, Math.ceil(full.length / size))
    if (!nextPage) session.page = (session.page + pages - 1) % pages
    else session.page = (session.page + 1) % pages
    return response('', preeditOf(session), full.slice(session.page * size, session.page * size + size), 0, session)
  }
  if (key === 'Escape') {
    session.input = ''
    session.url = false
    session.assoc = false
    session.full = []
    return response('', '', [], 0, session)
  }
  if (key === 'Backspace') {
    if (!session.input) {
      session.assoc = false
      session.url = false
      session.full = []
      return response('', '', [], 0, session)
    }
    session.input = [...session.input].slice(0, -1).join('')
    session.assoc = false
    session.page = 0
    if (session.url && !keepUrl(session.input)) session.url = false
    if (!session.input) {
      session.url = false
      session.full = []
      return response('', '', [], 0, session)
    }
    const list = session.url ? urlSuggestions(session.input) : candidatesFor(session)
    if (session.url) {
      session.full = list
      session.grid = false
      return response('', preeditOf(session), list.slice(0, 9), 0, session)
    }
    return showComposing(session, list)
  }
  if (key === 'refresh') {
    if (!session.input) return response('', '', [], 0, session)
    const list = session.mode === 'en' ? suggestEnglish(session.input, session.cap) : candidatesFor(session)
    if (session.mode === 'en') {
      session.full = list
      session.page = 0
      session.grid = false
      return response('', preeditOf(session), list.slice(0, 9), 0, session)
    }
    return showComposing(session, list)
  }
  if (!session.input && session.assoc && (key === 'Space' || key === 'Enter' || key === 'Escape')) {
    session.assoc = false
    session.full = []
    session.page = 0
    return response(key === 'Space' ? ' ' : '', '', [], 0, session)
  }
  if (key === 'Enter' && session.mode !== 'en' && session.input) {
    const raw = session.input
    session.input = ''
    session.url = false
    session.cap = false
    session.assoc = false
    session.full = []
    session.page = 0
    session.recent = (session.recent + raw).slice(-400)
    session.committed += [...raw].length
    return response(raw, '', [], 0, session)
  }
  if (key === 'Space' || key === 'Enter') {
    const packed = session.grid ? (gridPages(session)[session.page] || [[]]).flat() : []
    const page = packed.length ? packed : visibleItems(session, activePage(session))
    if (!session.input && !page.length) return response(key === 'Space' ? ' ' : '', '', [], 0, session)
    let picked = page[0]
    if (session.grid && page.length) {
      const at = Math.max(0, Math.min(session.cursor || 0, page.length - 1))
      picked = page[at]
    }
    if (key === 'Space' && picked?.leftover) {
      const word = expandedWord(session, picked)
      return choose(session, { ...picked, word: word || picked.word, leftover: '' }, '', true)
    }
    return choose(session, picked, '', true)
  }
  if (session.mode !== 'en' && !session.url && rawVInput(session.input) && session.input.length > 1 && /^[a-z+\-*/().]$/i.test(key)) {
    session.input += key.toLowerCase()
    session.grid = false
    session.assoc = false
    return showComposing(session, vCandidates(session.input, session))
  }
  if (session.mode !== 'en' && !session.url && session.input === 'v' && key === '0' && vModeEnabled()) {
    session.input += key
    session.grid = false
    session.assoc = false
    return showComposing(session, vCandidates(session.input, session))
  }
  if (/^[1-9]$/.test(key) && !session.url) {
    const page = visibleItems(session, activePage(session))
    let index = Number(key) - 1
    if (session.grid) {
      const pages = gridPages(session)
      const rows = pages[session.page] || [[]]
      const place = rowPlace(rows, session.cursor || 0)
      const col = Number(key) - 1
      const picked = place.line[col]
      if (!picked) return gridResponse(session)
      session.grid = false
      session.cursor = 0
      return choose(session, picked)
    }
    const picked = page[index]
    if (!picked) return response('', preeditOf(session), page, 0, session)
    session.grid = false
    session.cursor = 0
    return choose(session, picked)
  }
  if (inputScheme !== 'wb' && takeUrlKey(session, key)) return pushUrl(session, key)
  if (session.mode === 'en' && /^[.,!?;:]$/.test(key)) {
    const page = session.input ? activePage(session) : []
    return choose(session, page[0], key, true)
  }
  if (PUNCT[key]) {
    const page = session.input ? activePage(session) : []
    const mark = grammarOn.cnPunct === false ? key : PUNCT[key]
    return choose(session, page[0], mark, true)
  }
  if (session.mode === 'en' && /^[A-Za-z]$/.test(key)) {
    if (/[A-Z]/.test(key)) session.cap = true
    session.input += key.toLowerCase()
    session.grid = false
    const list = suggestEnglish(session.input, session.cap)
    session.full = list
    session.page = 0
    session.assoc = false
    return response('', preeditOf(session), list.slice(0, 9), 0, session)
  }
  if (/^[a-z]$/.test(key)) {
    if (inputScheme === 'wb' && session.mode !== 'en') return pushWubi(session, key)
    if (session.url) return pushUrl(session, key)
    session.input += key
    session.grid = false
    session.assoc = false
    const list = candidatesFor(session)
    return showComposing(session, list)
  }
  return response('', session.input, candidatesFor(session), 0, session)
}

function selfTest() {
  persistPairs = false
  pairs = {}
  loadDictionary()
  const fuzzy = createSession()
  let fuzzyList = null
  for (const key of 'zongguo') fuzzyList = handleKey(fuzzy, key)
  if (!fuzzyList.candidates.includes('中国')) {
    console.error('fuzzy failed', fuzzyList)
    process.exit(1)
  }
  const gameChecks = [
    ['wangzherongyao', '王者荣耀'],
    ['mingchao', '鸣潮'],
    ['sanjiaozhouxingdong', '三角洲行动'],
    ['heishenhuawukong', '黑神话悟空'],
    ['wuweiqiyue', '无畏契约'],
    ['xiaolian', '😀'],
  ]
  for (const [input, word] of gameChecks) {
    const game = createSession()
    let list = null
    for (const key of input) list = handleKey(game, key)
    if (!list.candidates.includes(word)) {
      console.error('game missing', input, word, list.candidates)
      process.exit(1)
    }
  }
  const session = createSession()
  let last = null
  for (const key of 'nihao') last = handleKey(session, key)
  if (!last.candidates.includes('你好')) {
    console.error('pinyin failed', last)
    process.exit(1)
  }
  const committed = handleKey(session, 'Space')
  if (committed.commit !== '你好') {
    console.error('commit failed', committed)
    process.exit(1)
  }
  const speed = createSession()
  const started = Date.now()
  for (const key of 'jintianwomenquchiwangzherongyao') handleKey(speed, key)
  const elapsed = Date.now() - started
  console.log('TR_TYPE_MS', elapsed)
  if (elapsed > 400) {
    console.error('slow', elapsed)
    process.exit(1)
  }
  const again = createSession()
  for (const key of 'nh') handleKey(again, key)
  const brief = handleKey(again, 'Space')
  if (brief.commit !== '你好') {
    console.error('brief failed', brief)
    process.exit(1)
  }
  const learned = learnText('王者荣耀今天更新了新赛季，打野和辅助都要加强开黑')
  const learnedWords = learned.words.map((item) => item.word)
  for (const word of ['王者荣耀', '打野', '开黑']) {
    if (!learnedWords.includes(word)) {
      console.error('learn missing', word, learnedWords)
      process.exit(1)
    }
  }
  if (learnedWords.includes('今天') || learnedWords.includes('都要')) {
    console.error('learn noise', learnedWords)
    process.exit(1)
  }
  const fresh = learnText('星穹猎手')
  if (!fresh.words.some((item) => item.word === '星穹猎手')) {
    console.error('fresh missing', fresh.words)
    process.exit(1)
  }
  const picked = createSession()
  let pickedList = null
  for (const key of 'xingqionglieshou') pickedList = handleKey(picked, key)
  if (!pickedList.candidates.includes('星穹猎手')) {
    console.error('learn rank', pickedList)
    process.exit(1)
  }
  console.log('TR_LEARN', learned.category, learnedWords.join(' '))
  const traditionalChecks = [
    ['zhongguo', '中國'],
    ['ruanjian', '軟件'],
    ['wangzherongyao', '王者榮耀'],
    ['youxi', '遊戲'],
  ]
  for (const [input, word] of traditionalChecks) {
    const trad = createSession()
    const mode = handleKey(trad, 'hant')
    if (mode.preedit !== 'hant') {
      console.error('script failed', mode)
      process.exit(1)
    }
    let list = null
    for (const key of input) list = handleKey(trad, key)
    if (!list.candidates.includes(word)) {
      console.error('trad missing', input, word, list.candidates)
      process.exit(1)
    }
  }
  console.log('TR_TRAD_OK')
  const english = createSession()
  handleKey(english, 'english')
  let hello = null
  for (const key of 'hello') hello = handleKey(english, key)
  if (!hello.candidates.includes('hello')) {
    console.error('english missing', hello.candidates)
    process.exit(1)
  }
  const thanks = createSession()
  handleKey(thanks, 'english')
  let thank = null
  for (const key of 'thank') thank = handleKey(thanks, key)
  if (!thank.candidates.includes('thank you')) {
    console.error('english phrase', thank.candidates)
    process.exit(1)
  }
  if (!correctSentence('他慢慢的走过去。').includes('慢慢地走')) {
    console.error('grammar de')
    process.exit(1)
  }
  if (correctSentence('必须要完成。', { fluency: false }).includes('必须要') === false) {
    console.error('grammar toggle')
    process.exit(1)
  }
  if (!correctSentence('I recieve the file.').includes('receive')) {
    console.error('grammar en')
    process.exit(1)
  }
  const edited = grammarEdits('他慢慢的走过去，必须要完成，这个方案做的很好。')
  if (!edited.text.includes('慢慢地走') || !edited.text.includes('必须完成') || !edited.text.includes('做得很好') || !edited.changes.length) {
    console.error('grammar edit', edited)
    process.exit(1)
  }
  if (grammarEdits('必须要完成。', { fluency: false, de: false, typo: false, punct: false, en: false }).text !== '必须要完成。') {
    console.error('grammar edit off')
    process.exit(1)
  }
  console.log('TR_FIX_OK', edited.changes.map((item) => `${item.from}>${item.to}`).join(' '))
  const gram = createSession()
  gram.recent = '他慢慢的走'
  gram.committed = [...'他慢慢的走'].length
  const gramOut = applyAutoGrammar(gram, '过去。')
  if (!gramOut || !gramOut.text.includes('慢慢地走') || !gramOut.notice.includes('慢慢的走') || gramOut.replace !== 5) {
    console.error('grammarly', gramOut)
    process.exit(1)
  }
  const lone = createSession()
  const loneOut = applyAutoGrammar(lone, '必须要完成。')
  if (!loneOut || loneOut.text !== '必须完成。' || loneOut.replace !== 0) {
    console.error('grammarly lone', loneOut)
    process.exit(1)
  }
  console.log('TR_GRAMMARLY_OK')
  console.log('TR_EN_OK')
  const date = createSession()
  let dateList = null
  for (const key of 'rq') dateList = handleKey(date, key)
  if (!dateList.candidates.some((word) => word.includes('年') && word.includes('月'))) {
    console.error('date missing', dateList.candidates)
    process.exit(1)
  }
  console.log('TR_MS_OK')
  const mixed = createSession()
  let mixedList = null
  for (const key of 'ok') mixedList = handleKey(mixed, key)
  if (!mixedList.candidates.includes('OK')) {
    console.error('custom english', mixedList.candidates)
    process.exit(1)
  }
  if (!/[\u4e00-\u9fff]/.test(mixedList.candidates[0] || '')) {
    console.error('chinese first', mixedList.candidates)
    process.exit(1)
  }
  const women = createSession()
  let womenList = null
  for (const key of 'women') womenList = handleKey(women, key)
  if (womenList.candidates[0] !== '我们') {
    console.error('women rank', womenList.candidates)
    process.exit(1)
  }
  if (!womenList.candidates.some((word) => word.toLowerCase() === 'women')) {
    console.error('women english', womenList.candidates)
    process.exit(1)
  }
  const typed = createSession()
  let typedList = null
  for (const key of 'iphone') typedList = handleKey(typed, key)
  if (!typedList.candidates.includes('iPhone') && !typedList.candidates.includes('iphone')) {
    console.error('raw english', typedList.candidates)
    process.exit(1)
  }
  console.log('TR_MIX_OK')
  const web = createSession()
  let webList = null
  for (const key of 'www') webList = handleKey(web, key)
  if (webList.candidates[0] !== 'www.') {
    console.error('www first', webList.candidates.slice(0, 5))
    process.exit(1)
  }
  webList = handleKey(web, '.')
  if (webList.commit || webList.preedit !== 'www.') {
    console.error('www dot', webList)
    process.exit(1)
  }
  for (const key of 'baidu') webList = handleKey(web, key)
  if (webList.preedit !== 'www.baidu' || webList.candidates[0] !== 'www.baidu') {
    console.error('www host', webList.preedit, webList.candidates.slice(0, 4))
    process.exit(1)
  }
  webList = handleKey(web, '.')
  if (!webList.candidates.includes('www.baidu.com')) {
    console.error('www tld', webList.candidates.slice(0, 6))
    process.exit(1)
  }
  const https = createSession()
  let httpsList = null
  for (const key of 'https') httpsList = handleKey(https, key)
  if (httpsList.candidates[0] !== 'https://') {
    console.error('https first', httpsList.candidates.slice(0, 4))
    process.exit(1)
  }
  httpsList = handleKey(https, ':')
  httpsList = handleKey(https, '/')
  httpsList = handleKey(https, '/')
  if (httpsList.preedit !== 'https://' || httpsList.commit) {
    console.error('https scheme', httpsList)
    process.exit(1)
  }
  const mail = createSession()
  let mailList = null
  for (const key of 'hello') mailList = handleKey(mail, key)
  mailList = handleKey(mail, '@')
  if (mailList.preedit !== 'hello@' || mailList.commit) {
    console.error('mail at', mailList)
    process.exit(1)
  }
  console.log('TR_URL_OK')
  const typo = createSession()
  let typoList = null
  for (const key of 'nihoa') typoList = handleKey(typo, key)
  if (!typoList.candidates.includes('你好')) {
    console.error('typo missing', typoList.candidates)
    process.exit(1)
  }
  const still = createSession()
  let stillList = null
  for (const key of 'nihao') stillList = handleKey(still, key)
  if (stillList.candidates[0] !== '你好') {
    console.error('exact rank', stillList.candidates)
    process.exit(1)
  }
  for (const [input, word] of [['beijing', '北京'], ['nimen', '你们'], ['keyi', '可以']]) {
    const session = createSession()
    let list = null
    for (const key of input) list = handleKey(session, key)
    if (list.candidates[0] !== word) {
      console.error('finished rank', input, list.candidates)
      process.exit(1)
    }
  }
  console.log('TR_TYPO_OK')
  const repairChecks = [
    ['nihoa', '你好'],
    ['nihap', '你好'],
    ['zhonggou', '中国'],
    ['zhonggu', '中国'],
    ['mingtiam', '明天'],
    ['zongguo', '中国'],
    ['womeb', '我们'],
  ]
  for (const [input, first] of repairChecks) {
    const session = createSession()
    let list = null
    for (const key of input) list = handleKey(session, key)
    if (list.candidates[0] !== first) {
      console.error('repair first', input, first, list.candidates.slice(0, 6))
      process.exit(1)
    }
  }
  console.log('TR_REPAIR_OK')
  const clean = createSession()
  let cleanList = null
  for (const key of 'zhonggou') cleanList = handleKey(clean, key)
  if (cleanList.candidates[0] !== '中国' || cleanList.candidates.slice(0, 5).some((word) => word.includes('冓') || word.includes('垢'))) {
    console.error('clean page', cleanList.candidates.slice(0, 8))
    process.exit(1)
  }
  const fuzzyPage = createSession()
  let fuzzyPageList = null
  for (const key of 'lanjing') fuzzyPageList = handleKey(fuzzyPage, key)
  if (fuzzyPageList.candidates[0] !== '南京' || fuzzyPageList.candidates.slice(0, 3).includes('烂精银')) {
    console.error('clean fuzzy', fuzzyPageList.candidates.slice(0, 6))
    process.exit(1)
  }
  console.log('TR_CLEAN_OK')
  const early = createSession()
  let earlyList = null
  for (const key of 'shibus') earlyList = handleKey(early, key)
  if (earlyList.candidates[0] !== '是不是') {
    console.error('early phrase', earlyList.candidates)
    process.exit(1)
  }
  console.log('TR_EARLY_OK')
  const sooner = createSession()
  let soonerList = null
  for (const key of 'shibu') soonerList = handleKey(sooner, key)
  if (soonerList.candidates[0] !== '是不是') {
    console.error('sooner phrase', soonerList.candidates)
    process.exit(1)
  }
  console.log('TR_SOONER_OK')
  const laugh = createSession()
  let laughList = null
  for (const key of 'haha') laughList = handleKey(laugh, key)
  if (laughList.candidates[0] !== '哈哈' || laughList.candidates.slice(0, 4).includes('哈哈哈') || laughList.candidates.slice(0, 4).includes('哈哈哈哈')) {
    console.error('laugh rank', laughList.candidates)
    process.exit(1)
  }
  const laughed = handleKey(laugh, 'Space')
  if (laughed.commit !== '哈哈' || laughed.candidates.some((item) => item.startsWith('哈哈'))) {
    console.error('laugh follow', laughed.commit, laughed.candidates)
    process.exit(1)
  }
  console.log('TR_LAUGH_OK')
  const phone = createSession()
  let phoneList = null
  for (const key of 'shouji') phoneList = handleKey(phone, key)
  if (phoneList.candidates[0] !== '手机') {
    console.error('phone rank', phoneList.candidates)
    process.exit(1)
  }
  if (phoneList.candidates[0] === '📱') {
    console.error('phone emoji first', phoneList.candidates)
    process.exit(1)
  }
  const phoned = handleKey(phone, 'Space')
  if (phoned.commit !== '手机' || phoned.candidates.some((item) => item.startsWith('手机'))) {
    console.error('phone follow', phoned.commit, phoned.candidates)
    process.exit(1)
  }
  if (phoned.candidates.includes('里') || phoned.candidates.some((item) => item.startsWith('手机') || isEmojiText(item))) {
    console.error('phone noise', phoned.candidates)
    process.exit(1)
  }
  if (phoned.candidates.length && !['号码', '号', '卡', '壳', '游戏', '用户', '品牌'].some((item) => phoned.candidates.includes(item))) {
    console.error('phone suffix', phoned.candidates)
    process.exit(1)
  }
  memory.push({ word: '📱', pinyin: 'shou ji', count: 30, lastUsed: Date.now() })
  const remembered = createSession()
  let rememberedList = null
  for (const key of 'shouji') rememberedList = handleKey(remembered, key)
  memory.pop()
  if (rememberedList.candidates[0] !== '手机') {
    console.error('emoji memory', rememberedList.candidates)
    process.exit(1)
  }
  const spaced = handleKey(phone, 'Space')
  if (spaced.commit !== ' ') {
    console.error('assoc space', spaced.commit, spaced.candidates)
    process.exit(1)
  }
  console.log('TR_PHONE_OK')
  const context = createSession()
  let contextList = null
  for (const key of 'wo') contextList = handleKey(context, key)
  const contextCommit = handleKey(context, 'Space')
  if (contextCommit.commit !== '我' || contextCommit.candidates.length) {
    console.error('context follow', contextCommit.commit, contextCommit.candidates)
    process.exit(1)
  }
  let contextXiang = null
  for (const key of 'xiang') contextXiang = handleKey(context, key)
  if (contextXiang.candidates[0] !== '想') {
    console.error('context rank', contextXiang.candidates.slice(0, 6))
    process.exit(1)
  }
  rememberPair('谢谢', '你')
  const paired = createSession()
  let pairedList = null
  for (const key of 'xiexie') pairedList = handleKey(paired, key)
  const pairedCommit = handleKey(paired, 'Space')
  if (pairedCommit.commit !== '谢谢' || !pairedCommit.candidates.includes('你')) {
    console.error('context learn', pairedCommit.commit, pairedCommit.candidates)
    process.exit(1)
  }
  let pairedNi = null
  for (const key of 'ni') pairedNi = handleKey(paired, key)
  if (pairedNi.candidates[0] !== '你') {
    console.error('context learned rank', pairedNi.candidates.slice(0, 6))
    process.exit(1)
  }
  console.log('TR_CONTEXT_OK')
  const homophoneChecks = [
    ['yi', '一', ['以', '已', '意', '义', '易', '医', '依', '议']],
    ['shi', '是', ['时', '事', '使', '十']],
    ['de', '的', ['得', '地']],
    ['wo', '我', ['窝']],
  ]
  for (const [input, first, more] of homophoneChecks) {
    const tone = createSession()
    let list = null
    for (const key of input) list = handleKey(tone, key)
    if (list.candidates[0] !== first) {
      console.error('homophone first', input, list.candidates)
      process.exit(1)
    }
    const seen = new Set(list.candidates)
    let page = list
    for (let i = 0; i < 16; i += 1) {
      page = handleKey(tone, '=')
      if (page.candidates.join('\n') === list.candidates.join('\n')) break
      for (const item of page.candidates) seen.add(item)
    }
    for (const word of more) {
      if (!seen.has(word)) {
        console.error('homophone missing', input, word)
        process.exit(1)
      }
    }
    if (input === 'yi' && seen.size < 60) {
      console.error('homophone short', seen.size)
      process.exit(1)
    }
  }
  const yiPage = createSession()
  let yiFirst = null
  for (const key of 'yi') yiFirst = handleKey(yiPage, key)
  const yiSecond = handleKey(yiPage, '=')
  if (!yiSecond.candidates.length || yiSecond.candidates[0] === yiFirst.candidates[0]) {
    console.error('homophone page', yiSecond.candidates)
    process.exit(1)
  }
  const yiPicked = handleKey(yiPage, '1')
  if (yiPicked.commit !== yiSecond.candidates[0]) {
    console.error('homophone pick', yiPicked.commit, yiSecond.candidates[0])
    process.exit(1)
  }
  if (yiFirst.candidates.slice(0, 4).join(' ') !== '一 以 已 意') {
    console.error('yi order', yiFirst.candidates.slice(0, 9))
    process.exit(1)
  }
  console.log('TR_HOMOPHONE_OK', yiFirst.candidates.join(' '))
  const grid = createSession()
  for (const key of 'yi') handleKey(grid, key)
  const wide = handleKey(grid, 'grid')
  if (wide.candidates.length < 28 || wide.candidates[0] !== '一') {
    console.error('grid', wide.candidates.length, wide.candidates.slice(0, 4))
    process.exit(1)
  }
  const folded = handleKey(grid, 'ungrid')
  if (folded.candidates.length !== 9 || folded.candidates[0] !== '一') {
    console.error('ungrid', folded.candidates)
    process.exit(1)
  }
  const tradGrid = createSession()
  handleKey(tradGrid, 'hant')
  for (const key of 'yi') handleKey(tradGrid, key)
  const tradWide = handleKey(tradGrid, 'grid')
  if (!tradWide.candidates.includes('億') || tradWide.candidates.length < 28) {
    console.error('trad grid', tradWide.candidates.slice(0, 12))
    process.exit(1)
  }
  const englishGrid = createSession()
  handleKey(englishGrid, 'english')
  for (const key of 'th') handleKey(englishGrid, key)
  const englishWide = handleKey(englishGrid, 'grid')
  if (englishWide.candidates.length < 12) {
    console.error('en grid', englishWide.candidates.slice(0, 8))
    process.exit(1)
  }
  console.log('TR_GRID_OK', wide.candidates.length, tradWide.candidates[3], englishWide.candidates.length)
  const partialChecks = [
    ['haox', '好像'],
    ['zhongg', '中国'],
    ['wox', '我想'],
    ['jint', '今天'],
    ['xih', '喜欢'],
    ['nihao', '你好'],
    ['women', '我们'],
  ]
  for (const [input, first] of partialChecks) {
    const session = createSession()
    let list = null
    for (const key of input) list = handleKey(session, key)
    if (list.candidates[0] !== first) {
      console.error('partial first', input, first, list.candidates.slice(0, 8))
      process.exit(1)
    }
  }
  console.log('TR_PARTIAL_OK')
  const spokenChecks = [
    ['buzhidao', '不知道'],
    ['zaima', '在吗'],
    ['bukeqi', '不客气'],
    ['xinkule', '辛苦了'],
    ['mashangdao', '马上到'],
    ['zhongguo', '中国'],
    ['xiexie', '谢谢'],
    ['budaxing', '不大行'],
    ['butaixing', '不太行'],
    ['shuobutong', '说不通'],
    ['yehaixing', '也还行'],
  ]
  for (const [input, first] of spokenChecks) {
    const session = createSession()
    let list = null
    for (const key of input) list = handleKey(session, key)
    if (list.candidates[0] !== first) {
      console.error('spoken first', input, first, list.candidates.slice(0, 8))
      process.exit(1)
    }
  }
  console.log('TR_SPOKEN_OK')
  const fragments = [
    ['wojuede', '我觉得'],
    ['bushi', '不是'],
    ['zheyangde', '这样的'],
    ['youdeshihou', '有的时候'],
  ]
  for (const [input, first] of fragments) {
    const session = createSession()
    let list = null
    for (const key of input) list = handleKey(session, key)
    if (!list.candidates.includes(first) || (input === 'wojuede' && list.candidates[0] !== first)) {
      console.error('fragment', input, first, list.candidates.slice(0, 6))
      process.exit(1)
    }
  }
  console.log('TR_FRAGMENT_OK')
  const fastChecks = [
    ['danshi', '但是', true],
    ['wojue', '我觉得', true],
    ['zaim', '在吗', true],
    ['dengyi', '等一下', true],
    ['zheyangde', '这样的', true],
    ['nizaima', '你在吗', true],
    ['shenmeyisi', '什么意思', true],
    ['wentibuda', '问题不大', true],
    ['zenmehuishi', '怎么回事', true],
    ['woj', '我觉得', false],
    ['wjd', '我觉得', false],
    ['nizai', '你在吗', false],
    ['wj', '我觉得', false],
    ['nz', '你在吗', false],
    ['bz', '不知道', false],
    ['shenmey', '什么意思', true],
    ['meiw', '没问题', true],
    ['buhaoy', '不好意思', true],
    ['bh', '不好意思', false],
    ['jingdong', '京东', true],
  ]
  for (const [input, word, first] of fastChecks) {
    const session = createSession()
    let list = null
    for (const key of input) list = handleKey(session, key)
    const at = list.candidates.indexOf(word)
    if (first ? list.candidates[0] !== word : at < 0 || at > 2) {
      console.error('fast phrase', input, word, list.candidates.slice(0, 6))
      process.exit(1)
    }
  }
  console.log('TR_FAST_OK')
  const earlyChecks = [
    ['xie', '谢谢'],
    ['hao', '好的'],
    ['wo', '我们'],
    ['bu', '不是'],
    ['yi', '一个'],
    ['zen', '怎么'],
  ]
  const xieSession = createSession()
  let xieList = null
  for (const key of 'xie') xieList = handleKey(xieSession, key)
  if (xieList.candidates.indexOf('谢谢') < 0 || (xieList.candidates.includes('协商') && xieList.candidates.indexOf('谢谢') > xieList.candidates.indexOf('协商'))) {
    console.error('thanks before consult', xieList.candidates)
    process.exit(1)
  }
  const cleanPage = createSession()
  let cleanJing = null
  for (const key of 'yijing') cleanJing = handleKey(cleanPage, key)
  if (cleanJing.candidates.slice(0, 8).includes('遗精')) {
    console.error('rare homophone', cleanJing.candidates.slice(0, 8))
    process.exit(1)
  }
  for (const [input, phrase] of earlyChecks) {
    const session = createSession()
    let list = null
    for (const key of input) list = handleKey(session, key)
    if ([...list.candidates[0]].length !== 1 || !list.candidates.includes(phrase)) {
      console.error('early preview', input, phrase, list.candidates)
      process.exit(1)
    }
  }
  console.log('TR_PREVIEW_OK')
  const rawEnglish = createSession()
  let rawList = null
  for (const key of 'face') rawList = handleKey(rawEnglish, key)
  if (!rawList.candidates.includes('face')) {
    console.error('face candidate', rawList.candidates)
    process.exit(1)
  }
  const rawCommit = handleKey(rawEnglish, 'Enter')
  if (rawCommit.commit !== 'face') {
    console.error('enter raw', rawCommit)
    process.exit(1)
  }
  const spacedEnglish = createSession()
  for (const key of 'face') handleKey(spacedEnglish, key)
  const spacedCommit = handleKey(spacedEnglish, 'Space')
  if (!spacedCommit.commit || spacedCommit.commit === 'face') {
    console.error('space raw', spacedCommit)
    process.exit(1)
  }
  console.log('TR_ENTER_OK', spacedCommit.commit)
  console.log('TR_ENGINE_OK')
}

function ciCheck() {
  loadDictionary()
  const cases = [
    ['shi', '是', true],
    ['beijing', '北京', true],
    ['zhongguo', '中国', true],
    ['woxiang', '我想', false],
    ['woxia', '我想', false],
    ['nihao', '你好', false],
  ]
  for (const [input, want, mustBeFirst] of cases) {
    const session = createSession()
    let last = null
    for (const key of input) last = handleKey(session, key)
    const list = last?.candidates || []
    const ok = mustBeFirst ? list[0] === want : list.includes(want)
    if (!ok) {
      console.error('TR_CI_FAIL', input, list.slice(0, 6))
      process.exit(1)
    }
    console.log('TR_CI_OK', input, list[0])
  }
  console.log('TR_CI_PASS')
}

if (process.argv.includes('--ci')) {
  ciCheck()
} else if (process.argv.includes('--selftest')) {
  selfTest()
} else {
  process.on('uncaughtException', (error) => {
    console.error('TR_UNCAUGHT', error)
  })
  process.on('unhandledRejection', (reason) => {
    console.error('TR_UNHANDLED', reason)
  })
  const sessions = new Map()
  const sessionSeen = new Map()
  const pruneSessions = () => {
    const now = Date.now()
    for (const [pid, ts] of sessionSeen) {
      if (now - ts > 2 * 60 * 60 * 1000) {
        sessionSeen.delete(pid)
        sessions.delete(pid)
      }
    }
    if (sessions.size > 200) {
      const oldest = [...sessionSeen.entries()].sort((a, b) => a[1] - b[1]).slice(0, sessions.size - 200)
      for (const [pid] of oldest) {
        sessionSeen.delete(pid)
        sessions.delete(pid)
      }
    }
  }
  const safeWrite = (socket, payload) => {
    if (!socket.destroyed && socket.writable) {
      try {
        socket.write(`${JSON.stringify(payload)}\n`)
      } catch {
        /* client disconnected mid-write */
      }
    }
  }
  const attachClient = (socket) => {
    let buffer = ''
    socket.setEncoding('utf8')
    socket.on('error', () => {})
    socket.on('data', (chunk) => {
      buffer += chunk
      if (buffer.length > 262144) {
        buffer = ''
        socket.destroy()
        return
      }
      let newline = buffer.indexOf('\n')
      while (newline >= 0) {
        const line = buffer.slice(0, newline).trim()
        buffer = buffer.slice(newline + 1)
        newline = buffer.indexOf('\n')
        if (!line) continue
        try {
          const message = JSON.parse(line)
          const pid = String(message.pid ?? '0')
          if (!sessions.has(pid)) sessions.set(pid, createSession())
          sessionSeen.set(pid, Date.now())
          let result
          if (message.key === 'fix') {
            const edited = grammarEdits(String(message.text ?? ''), grammarOn)
            result = {
              commit: edited.text,
              preedit: edited.changes.length ? '已修正' : '',
              candidates: edited.changes.map((item) => `${item.from} → ${item.to}`),
              categories: edited.changes.map((item) => item.reason),
              replace: edited.changes.length,
            }
          } else if (message.key === 'learn') {
            const learned = learnText(String(message.text ?? ''))
            const session = sessions.get(pid)
            result = {
              commit: '',
              preedit: present(session, categoryLabel(learned.category)),
              candidates: learned.words.map((item) => present(session, item.word)),
              categories: learned.words.map((item) => present(session, categoryLabel(item.category, item.fresh ? 'discover' : 'memory'))),
              replace: 0,
            }
          } else if (message.key === 'dbg' && process.env.TR_DEBUG) {
            const rows = lexicon?.exactFor(String(message.text ?? '')) || []
            result = { commit: '', preedit: '', candidates: rows.slice(0, 14).map((row) => `${row.word}:${row.prior.toFixed(2)}:${row.category}`), replace: 0 }
          } else if (message.key === 'sug' && process.env.TR_DEBUG) {
            const probe = createSession()
            probe.input = String(message.text ?? '')
            const rows = candidatesFor(probe)
            result = { commit: '', preedit: '', candidates: rows.slice(0, 14).map((row) => `${row.word}:${(row.score ?? 0).toFixed(2)}:${row.matchType || row.category}:${JSON.stringify(row.features || {})}`), replace: 0 }
          } else if (message.key === 'reset') {
            sessions.set(pid, createSession())
            result = response('', '', [])
          } else result = handleKey(sessions.get(pid), String(message.key ?? ''))
          safeWrite(socket, result)
        } catch (error) {
          safeWrite(socket, { commit: '', preedit: '', candidates: [], replace: 0, error: String(error) })
        }
      }
    })
  }
  function releaseIdleMemory() {
    if (process.platform !== 'win32') return
    const command = "Add-Type -Name MemTrim -Namespace TR -MemberDefinition '[DllImport(\"psapi.dll\")] public static extern bool EmptyWorkingSet(IntPtr hProcess);'; [TR.MemTrim]::EmptyWorkingSet((Get-Process -Id " + process.pid + ").Handle) | Out-Null"
    execFile('powershell.exe', ['-NoProfile', '-Command', command], { windowsHide: true }, () => {})
  }
  const server = net.createServer(attachClient)
  const pipe = net.createServer(attachClient)
  let pruneTimer = null
  loadDictionary()
  if (typeof global.gc === 'function') global.gc()
  const mem = process.memoryUsage()
  console.log(`TR_MEM2 heap=${Math.round(mem.heapUsed / 1048576)} rss=${Math.round(mem.rss / 1048576)}`)
  releaseIdleMemory()
  candidatesFor(createSession())
  pipe.on('error', (error) => {
    if (error.code !== 'EADDRINUSE') console.error(error)
  })
  server.listen(Number(process.env.TR_PORT) || 47321, '127.0.0.1', () => {
    console.log('TR_BROKER_READY')
    pipe.listen(process.env.TR_PIPE || '\\\\.\\pipe\\TRIME', () => console.log('TR_PIPE_READY'))
    watchToolbars()
    void refreshHotwords()
    hotTimer = setInterval(() => void refreshHotwords(), 180000)
    pruneTimer = setInterval(pruneSessions, 300000)
  })
  server.on('error', (error) => {
    if (error.code === 'EADDRINUSE') {
      console.log('TR_BROKER_ALREADY_RUNNING')
      try { pipe.close() } catch {}
      process.exit(0)
    } else {
      console.error(error)
    }
  })
  process.on('exit', () => habit.flush())
  const shutdown = () => {
    habit.flush()
    if (hotTimer) clearInterval(hotTimer)
    if (pruneTimer) clearInterval(pruneTimer)
    try { pipe.close() } catch {}
    try { server.close() } catch {}
  }
  process.on('SIGTERM', shutdown)
  process.on('SIGINT', shutdown)
}
