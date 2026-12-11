import { readFileSync, writeFileSync } from 'node:fs'

const emoji = JSON.parse(readFileSync(new URL('./extra/emoji-zh.json', import.meta.url), 'utf8'))
const pinyin = new Map()
for (const line of readFileSync(new URL('./extra/pinyin.txt', import.meta.url), 'utf8').split(/\r?\n/)) {
  const match = /^U\+([0-9A-F]+):\s*([^,#]+)/.exec(line)
  if (!match) continue
  const reading = match[2].trim().split(',')[0].normalize('NFD').replace(/\p{M}/gu, '').replace(/ü/g, 'v')
  if (reading) pinyin.set(parseInt(match[1], 16), reading)
}

function syllables(text) {
  const out = []
  for (const ch of text) {
    const code = ch.codePointAt(0)
    if (code >= 0x3400 && pinyin.has(code)) out.push(pinyin.get(code))
  }
  return out
}

function category(item, words) {
  const text = words.join(' ')
  if (item.group === 0 && text.includes('心') && !text.includes('脸')) return 3
  if (item.group === 0) return 1
  if (item.group === 1) return 2
  if (item.group === 3) return 4
  if (item.group === 4) return 5
  if (item.group === 5) return 7
  if (item.group === 6) return 6
  if (item.group === 7) return 8
  if (item.group === 9) return 7
  return 9
}

const lines = []
for (const item of emoji) {
  if (item.group === undefined || item.group === 2) continue
  if (/^1F1[EF][0-9A-F]$/.test(item.hexcode || '')) continue
  const words = []
  const push = (value) => {
    const text = String(value || '').replace(/[\t\r\n]+/g, ' ').trim()
    if (text && !words.includes(text)) words.push(text)
  }
  push(item.label)
  for (const tag of item.tags || []) push(tag)
  const joined = words.join('')
  if (joined.includes('笑')) push('搞笑')
  if (joined.includes('哭')) push('难过')
  if (joined.includes('赞')) push('点赞')
  const reading = syllables(words.join(''))
  if (reading.length) {
    push(reading.join(''))
    for (const part of reading) if (part.length >= 2) push(part)
  }
  lines.push(`${item.unicode}\t${category(item, words)}\t${words.join(' ')}`)
}

writeFileSync(new URL('../windows/emoji/catalog.txt', import.meta.url), lines.join('\n') + '\n', 'utf8')
console.log(`emoji catalog ${lines.length}`)
