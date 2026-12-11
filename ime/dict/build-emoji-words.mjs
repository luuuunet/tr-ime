import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

const here = path.dirname(fileURLToPath(import.meta.url))
const root = path.resolve(here, '..', '..')
const dataFile = path.join(root, 'ime', 'dict', 'extra', 'emoji-zh.json')
const handFile = path.join(root, 'ime', 'broker', 'word-emoji.mjs')
const dictFile = path.join(root, 'ime', 'dict', 'emoji.dict.yaml')
const outFile = path.join(root, 'ime', 'broker', 'emoji-words.json')
const pinyinFile = path.join(root, 'ime', 'dict', 'extra', 'pinyin.txt')

const BLOCK = new Set('可以 没有 不是 我们 你们 他们 她们 自己 现在 今天 明天 昨天 时候 地方 东西 知道 觉得 因为 所以 如果 但是 然后 已经 什么 怎么 这个 那个 这里 那里 一个 一下 一起 还是 就是 可能 应该 需要 希望 工作 生活 问题 开始 结束 完成 继续 大家 别人 时间 孩子 女人 男人 朋友 喜欢 开心 高兴 哈哈 呵呵 谢谢 对不起 没关系 你好 再见 加油 厉害 漂亮 好看 地板 液体 溶解 消失 符号 标志 按钮 箭头 方形 圆形 肤色'.split(' '))
const TONE = { ā: 'a', á: 'a', ǎ: 'a', à: 'a', ē: 'e', é: 'e', ě: 'e', è: 'e', ī: 'i', í: 'i', ǐ: 'i', ì: 'i', ō: 'o', ó: 'o', ǒ: 'o', ò: 'o', ū: 'u', ú: 'u', ǔ: 'u', ù: 'u', ǖ: 'v', ǘ: 'v', ǚ: 'v', ǜ: 'v', ü: 'v', ń: 'n', ň: 'n' }

const PHRASES = {
  新年快乐: '🎉', 恭喜发财: '🧧', 万事如意: '🧧', 身体健康: '💪', 工作顺利: '💼',
  节日快乐: '🎉', 中秋快乐: '🌕', 教师节快乐: '🍎', 母亲节快乐: '💐', 父亲节快乐: '👔',
  儿童节快乐: '🧒', 国庆节快乐: '🇨🇳', 元旦快乐: '🎉', 七夕快乐: '🌌', 情人节快乐: '💝',
  端午安康: '🐲', 重阳节快乐: '🌼', 除夕快乐: '🧧', 元宵快乐: '🏮', 圣诞快乐: '🎄',
  我爱你: '❤️', 想你了: '😘', 太棒了: '🤩', 好耶: '😆', 冲鸭: '🦆', 摸鱼: '🐟',
  下班了: '🏃', 上班了: '💼', 开会了: '📅', 加班中: '💻', 放假了: '🏖️',
  午安: '☀️', 晚安安: '🌙', 早安安: '🌅', 收到啦: '👌', 在吗: '👋',
  笑死了: '🤣', 破防了: '😭', 爱了爱了: '😍', 绝绝子: '👍', 无语了: '😑',
  生日快乐: '🎂', 新婚快乐: '💒', 一路顺风: '✈️', 新年快乐呀: '🎉',
}

function untone(text) {
  let out = ''
  for (const char of text) out += TONE[char] || char
  return out.toLowerCase().replace(/[^a-z]/g, '')
}

function loadPinyin() {
  const map = new Map()
  for (const line of fs.readFileSync(pinyinFile, 'utf8').split(/\r?\n/)) {
    const matched = /^U\+([0-9A-F]+):\s*([^,\s#]+)/i.exec(line)
    if (!matched) continue
    const char = String.fromCodePoint(Number.parseInt(matched[1], 16))
    const pinyin = untone(matched[2])
    if (pinyin && !map.has(char)) map.set(char, pinyin)
  }
  return map
}

function wordPinyin(word, chars) {
  const parts = []
  for (const char of word) {
    const pinyin = chars.get(char)
    if (!pinyin) return ''
    parts.push(pinyin)
  }
  return parts.join(' ')
}

function isHan(word, min, max) {
  const size = [...word].length
  if (size < min || size > max) return false
  for (const char of word) {
    const code = char.codePointAt(0)
    if (!((code >= 0x4e00 && code <= 0x9fff) || (code >= 0x3400 && code <= 0x4dbf))) return false
  }
  return !word.includes('的') && !word.includes('肤')
}

function cleanLabel(label) {
  const text = String(label || '').trim()
  if (/区域指标|键帽|肤色|变体选择|组合键/.test(text)) return ''
  const flag = /^旗\s*[:：]\s*(.+)$/.exec(text)
  return (flag ? flag[1] : text).replace(/\s+/g, '')
}

const hand = new Set()
for (const matched of fs.readFileSync(handFile, 'utf8').matchAll(/^\s+([^/\s][^:]{0,24}):\s*'/gm)) hand.add(matched[1])

const existingPinyin = new Set()
for (const line of fs.readFileSync(dictFile, 'utf8').split(/\r?\n/)) {
  const parts = line.split('\t')
  if (parts.length < 2 || parts[0].startsWith('#')) continue
  existingPinyin.add(parts[0] + '\t' + parts[1].replace(/\s+/g, ''))
}

const chars = loadPinyin()
const added = {}
const dictLines = []

function take(word, emoji) {
  if (!word || !emoji || BLOCK.has(word) || hand.has(word) || added[word]) return false
  added[word] = emoji
  return true
}

function addPinyin(word, emoji) {
  const pinyin = wordPinyin(word, chars)
  if (!pinyin) return
  const key = emoji + '\t' + pinyin.replace(/\s+/g, '')
  if (existingPinyin.has(key)) return
  existingPinyin.add(key)
  dictLines.push(`${emoji}\t${pinyin}\t92`)
}

for (const [word, emoji] of Object.entries(PHRASES)) {
  if (take(word, emoji)) addPinyin(word, emoji)
}

for (const item of JSON.parse(fs.readFileSync(dataFile, 'utf8'))) {
  const emoji = item.unicode
  if (!emoji) continue
  const words = []
  const label = cleanLabel(item.label)
  if (isHan(label, 2, 8)) words.push(label)
  for (const tag of item.tags || []) {
    const word = String(tag).trim()
    if (isHan(word, 2, 4)) words.push(word)
  }
  const unique = []
  for (const word of words) {
    if (unique.includes(word)) continue
    unique.push(word)
    if (unique.length >= 4) break
  }
  const stored = []
  for (const word of unique) if (take(word, emoji)) stored.push(word)
  let kept = 0
  for (const word of stored.sort((a, b) => [...a].length - [...b].length)) {
    if (kept >= 2) break
    const pinyin = wordPinyin(word, chars)
    if (!pinyin) continue
    const key = emoji + '\t' + pinyin.replace(/\s+/g, '')
    if (existingPinyin.has(key)) continue
    existingPinyin.add(key)
    dictLines.push(`${emoji}\t${pinyin}\t90`)
    kept += 1
  }
}

fs.writeFileSync(outFile, JSON.stringify(added))
fs.appendFileSync(dictFile, (dictLines.length ? '\n' : '') + dictLines.join('\n') + (dictLines.length ? '\n' : ''))
const phrases = Object.keys(added).filter((word) => [...word].length >= 4).length
console.log('words', Object.keys(added).length, 'phrases', phrases, 'pinyin', dictLines.length)
