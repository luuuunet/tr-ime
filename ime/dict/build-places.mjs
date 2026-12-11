import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)))
const srcDir = path.join(root, 'extra', 'area-src')
const outFile = path.join(root, 'places.dict.yaml')
const pinyinFile = path.join(root, 'extra', 'pinyin.txt')

const TONE = {
  ā: 'a', á: 'a', ǎ: 'a', à: 'a',
  ō: 'o', ó: 'o', ǒ: 'o', ò: 'o',
  ē: 'e', é: 'e', ě: 'e', è: 'e',
  ī: 'i', í: 'i', ǐ: 'i', ì: 'i',
  ū: 'u', ú: 'u', ǔ: 'u', ù: 'u',
  ǖ: 'v', ǘ: 'v', ǚ: 'v', ǜ: 'v', ü: 'v',
  ń: 'n', ň: 'n', ǹ: 'n', ḿ: 'm',
}

const SUFFIXES = [
  '社区居民委员会', '村民委员会', '居民委员会', '村委会', '居委会',
  '街道办事处', '特别行政区', '维吾尔自治区', '壮族自治区', '回族自治区',
  '自治区', '自治州', '自治县', '自治旗', '民族苏木', '民族乡',
  '办事处', '地区', '林区', '矿区', '新区', '城区', '郊区', '盟',
  '街道', '苏木', '嘎查', '社区', '省', '市', '区', '县', '旗', '镇', '乡', '村',
].sort((a, b) => [...b].length - [...a].length)

const SKIP = new Set(['市辖区', '县', '省直辖县级行政区划', '自治区直辖县级行政区划', '直辖县级'])
const BLOCK = new Set('城关 新华 新建 新村 新城 东风 向阳 和平 胜利 前进 团结 民主 光明 红旗 东方 建设 人民 中心 开发区 街道 社区 城区 郊区 矿区 市区'.split(' '))
const LEVEL = { province: 108, city: 100, county: 92, town: 84, village: 76 }

function untone(text) {
  let out = ''
  for (const char of text) out += TONE[char] || char
  return out.toLowerCase().replace(/[^a-z]/g, '')
}

function readCharPinyin() {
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

function hanOf(name) {
  return [...String(name || '')].filter((char) => {
    const code = char.codePointAt(0)
    return code >= 0x3400 && code <= 0x9fff
  }).join('')
}

function stripOnce(name) {
  for (const suffix of SUFFIXES) {
    if (name.endsWith(suffix) && [...name].length > [...suffix].length) return name.slice(0, name.length - suffix.length)
  }
  return ''
}

function formsOf(name) {
  const forms = new Set()
  if (name) forms.add(name)
  const villageAt = name.lastIndexOf('村')
  if (villageAt >= 2) forms.add(name.slice(0, villageAt + 1))
  let current = name
  for (let i = 0; i < 3; i += 1) {
    const next = stripOnce(current)
    if (!next || next === current) break
    forms.add(next)
    current = next
  }
  return [...forms].filter((item) => {
    const size = [...item].length
    return size >= 2 && size <= 16 && !BLOCK.has(item) && !SKIP.has(item)
  })
}

function readingOf(name, chars) {
  const out = []
  for (let i = 0; i < name.length; i += 1) {
    const char = name[i]
    const next = name[i + 1] || ''
    const prev = name[i - 1] || ''
    let pinyin = ''
    if (char === '重' && next === '庆') pinyin = 'chong'
    else if (char === '藏' && (name.includes('西藏') || name.includes('藏族'))) pinyin = 'zang'
    else if (char === '厦' && next === '门') pinyin = 'xia'
    else if (char === '乐' && next === '清') pinyin = 'yue'
    else if (char === '六' && (next === '安' || next === '合')) pinyin = 'lu'
    else if (char === '番' && next === '禺') pinyin = 'pan'
    else if (char === '单' && name.includes('单县')) pinyin = 'shan'
    else if (char === '蚌' && next === '埠') pinyin = 'beng'
    else if (char === '洞' && prev === '洪') pinyin = 'tong'
    else if (char === '浚' && next === '县') pinyin = 'xun'
    else if (char === '铅' && next === '山') pinyin = 'yan'
    else if (char === '陂' && prev === '黄') pinyin = 'pi'
    else if (char === '峙' && prev === '繁') pinyin = 'shi'
    else if (char === '百' && next === '色') pinyin = 'bo'
    else if (char === '埔' && prev === '大') pinyin = 'bu'
    else if (char === '堡' && prev === '吴') pinyin = 'bu'
    else if (char === '泌' && next === '阳') pinyin = 'bi'
    else if (char === '尉' && next === '犁') pinyin = 'yu'
    else if (char === '牟' && next === '平') pinyin = 'mu'
    else if (char === '什' && next === '邡') pinyin = 'shi'
    else if (char === '邡' && prev === '什') pinyin = 'fang'
    else pinyin = chars.get(char) || ''
    if (!pinyin) return ''
    out.push(pinyin)
  }
  return out.join(' ')
}

function villageForm(name) {
  const at = name.lastIndexOf('村')
  const gacha = name.lastIndexOf('嘎查')
  if (at >= 2) return name.slice(0, at + 1)
  if (gacha >= 2) return name.slice(0, gacha + 2)
  return ''
}

function add(table, name, level) {
  const clean = hanOf(name)
  if (!clean || SKIP.has(clean)) return
  const freq = LEVEL[level]
  const forms = level === 'village' ? [villageForm(clean)].filter(Boolean) : formsOf(clean)
  for (const form of forms) {
    const size = [...form].length
    if (level === 'village' && (size < 3 || size > 8 || BLOCK.has(form))) continue
    const shorter = [...form].length < [...clean].length
    const score = shorter ? Math.max(64, freq - 8) : freq
    const prev = table.get(form)
    if (!prev || score > prev.freq) table.set(form, { freq: score, level })
  }
}

function isVillage(name) {
  return name.includes('村') || name.includes('嘎查')
}

const chars = readCharPinyin()
const table = new Map()
for (const item of JSON.parse(fs.readFileSync(path.join(srcDir, 'provinces.json'), 'utf8'))) add(table, item.name, 'province')
for (const item of JSON.parse(fs.readFileSync(path.join(srcDir, 'cities.json'), 'utf8'))) add(table, item.name, 'city')
for (const item of JSON.parse(fs.readFileSync(path.join(srcDir, 'areas.json'), 'utf8'))) add(table, item.name, 'county')
for (const item of JSON.parse(fs.readFileSync(path.join(srcDir, 'streets.json'), 'utf8'))) add(table, item.name, 'town')

let villageRows = 0
const villageFile = path.join(srcDir, 'villages.csv')
if (fs.existsSync(villageFile) && fs.statSync(villageFile).size > 1000) {
  const text = fs.readFileSync(villageFile, 'utf8')
  let field = ''
  let quoted = false
  let column = 0
  let name = ''
  for (let i = 0; i < text.length; i += 1) {
    const char = text[i]
    if (quoted) {
      if (char === '"') {
        if (text[i + 1] === '"') {
          field += '"'
          i += 1
        } else quoted = false
      } else field += char
      continue
    }
    if (char === '"') {
      quoted = true
      continue
    }
    if (char === ',') {
      if (column === 1) name = field
      column += 1
      field = ''
      continue
    }
    if (char === '\n') {
      if (column === 1) name = field
      if (name && name !== 'name' && isVillage(name)) {
        add(table, name, 'village')
        villageRows += 1
      }
      name = ''
      field = ''
      column = 0
      continue
    }
    if (char !== '\r') field += char
  }
}

const lines = ['# 中国地名：省、市、县、乡镇街道，以及村、嘎查。已有常用词不会被覆盖。']
let missing = 0
const levelCount = {}
const words = [...table.keys()].sort((a, b) => a.localeCompare(b, 'zh'))
for (const word of words) {
  const row = table.get(word)
  levelCount[row.level] = (levelCount[row.level] || 0) + 1
  const pinyin = readingOf(word, chars)
  if (!pinyin) {
    missing += 1
    continue
  }
  lines.push(`${word}\t${pinyin}\t${table.get(word).freq}`)
}
fs.writeFileSync(outFile, `${lines.join('\n')}\n`)
console.log(`TR_PLACES words=${lines.length - 1} villages=${villageRows} missing=${missing} bytes=${fs.statSync(outFile).size} levels=${JSON.stringify(levelCount)}`)
