import fs from 'node:fs'

function utf16(buf, start, bytes) {
  let out = ''
  for (let i = 0; i + 1 < bytes; i += 2) {
    const code = buf.readUInt16LE(start + i)
    if (code) out += String.fromCharCode(code)
  }
  return out
}

export function parseScel(file) {
  const data = fs.readFileSync(file)
  if (data.length < 0x2628 || data.readUInt16LE(0) !== 0x1540) throw new Error('不是搜狗词库')
  const count = data.readUInt16LE(0x1540)
  let pos = 0x1544
  const table = new Map()
  for (let n = 0; n < count; n += 1) {
    if (pos + 4 > data.length) break
    const index = data.readUInt16LE(pos)
    const len = data.readUInt16LE(pos + 2)
    pos += 4
    if (pos + len > data.length) break
    table.set(index, utf16(data, pos, len))
    pos += len
  }
  // 词条紧跟拼音表。老词库表尾刚好在 0x2628，新词库会再往后。
  const rows = []
  while (pos + 4 <= data.length) {
    const same = data.readUInt16LE(pos)
    const pyLen = data.readUInt16LE(pos + 2)
    pos += 4
    if (!same || !pyLen || pyLen % 2 || pos + pyLen > data.length) break
    const syllables = []
    for (let i = 0; i < pyLen / 2; i += 1) {
      syllables.push(table.get(data.readUInt16LE(pos)) || '')
      pos += 2
    }
    for (let i = 0; i < same; i += 1) {
      if (pos + 2 > data.length) break
      const wlen = data.readUInt16LE(pos)
      pos += 2
      if (pos + wlen > data.length) break
      const word = utf16(data, pos, wlen)
      pos += wlen
      if (pos + 2 > data.length) break
      const ext = data.readUInt16LE(pos)
      pos += 2
      if (pos + ext > data.length) break
      pos += ext
      if (word && syllables.every(Boolean)) rows.push({ word, pinyin: syllables.join(' ') })
    }
  }
  return rows
}

const BOOK_TAIL = ['选集', '作品选', '资料', '丛书', '史志', '曲调', '音乐', '文集', '介绍', '讨论集', '现状', '集成', '选刊']
const LYRIC_HEAD = '把将被让从向往给用在到去来上下唱坐看说'
const FUNCTION_CHAR = '的了着过吗呢吧啊呀'

// 日常词库里的术语常常有 5、6 个字（面向接口编程、日志文件系统）。
// 唱词碎片多半以「把、唱、坐」开头，或句中夹着「的、了、吗」。
export function keepImportedWord(word) {
  const chars = [...String(word || '')]
  if (chars.length < 2 || chars.length > 7) return false
  if (!chars.every((ch) => ch >= '\u3400' && ch <= '\u9fff')) return false
  if (BOOK_TAIL.some((tail) => word.endsWith(tail))) return false
  if (chars.length >= 4 && word.endsWith('选')) return false
  if (chars.length >= 3 && LYRIC_HEAD.includes(chars[0])) return false
  const functionCount = chars.filter((ch) => FUNCTION_CHAR.includes(ch)).length
  if (functionCount >= 2) return false
  if (chars.length >= 6 && functionCount >= 1) return false
  return true
}

export function parseTextDict(file) {
  const text = fs.readFileSync(file, 'utf8')
  const rows = []
  for (const raw of text.split(/\r?\n/)) {
    const line = raw.trim()
    if (!line || line.startsWith('#') || line.startsWith('---') || line === '...') continue
    const bar = line.indexOf('|')
    const tab = line.indexOf('\t')
    const splitAt = bar >= 0 ? bar : tab
    const word = (splitAt < 0 ? line : line.slice(0, splitAt)).trim()
    const pinyin = splitAt < 0 ? '' : line.slice(splitAt + 1).trim().toLowerCase()
    if (word) rows.push({ word, pinyin })
  }
  return rows
}

export function readImportFile(file) {
  const lower = String(file || '').toLowerCase()
  if (lower.endsWith('.scel')) return parseScel(file)
  return parseTextDict(file)
}
