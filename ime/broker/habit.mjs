// 用户习惯：只在用户打字并选中候选时记一笔，越常用、越近用，下次越靠前。
// 数据在 %APPDATA%\TRIME\habit.json。不看剪贴板，不看鼠标选中的字。
import fs from 'node:fs'
import path from 'node:path'

const DAY = 24 * 60 * 60 * 1000
const HALF_LIFE = 30 * DAY
const KEEP_WORDS = 8000
const KEEP_CODES = 8
const PROMOTE_AT = 0.78

function decay(score, from, now) {
  if (!score) return 0
  const span = Math.max(0, now - from)
  return score * Math.pow(0.5, span / HALF_LIFE)
}

function compactOf(pinyin) {
  return String(pinyin || '').replace(/[^a-z]/gi, '').toLowerCase()
}

function initialsOf(pinyin) {
  return String(pinyin || '').trim().split(/\s+/).filter(Boolean).map((part) => part[0]).join('').toLowerCase()
}

export function createHabit({ file, enabled = () => true, hanOnly = true }) {
  /** @type {Map<string, {s:number,t:number,n:number,py:string,codes:Record<string,{s:number,t:number}>}>} */
  const words = new Map()
  let timer = null
  let dirty = false

  try {
    const saved = JSON.parse(fs.readFileSync(file, 'utf8'))
    for (const [word, row] of Object.entries(saved?.words || {})) {
      if (!word || !row || !(row.s > 0)) continue
      words.set(word, { s: row.s, t: row.t || Date.now(), n: row.n || 1, py: row.py || '', codes: row.codes || {} })
    }
  } catch {
    /* first run */
  }

  function save() {
    timer = null
    if (!dirty) return
    dirty = false
    try {
      fs.mkdirSync(path.dirname(file), { recursive: true })
      const body = {}
      for (const [word, row] of words) body[word] = row
      fs.writeFileSync(file, JSON.stringify({ v: 1, words: body }))
    } catch {
      /* keep running without persistence */
    }
  }

  function later() {
    dirty = true
    if (timer) return
    timer = setTimeout(save, 700)
    timer.unref?.()
  }

  function prune(now) {
    if (words.size <= KEEP_WORDS) return
    const ranked = [...words.entries()].map(([word, row]) => [word, decay(row.s, row.t, now)]).sort((a, b) => a[1] - b[1])
    const drop = Math.ceil(words.size * 0.2)
    for (let index = 0; index < drop; index += 1) words.delete(ranked[index][0])
  }

  function validPy(word, py) {
    const clean = String(py || '').trim().toLowerCase()
    if (!clean || !/^[a-z ]+$/.test(clean)) return false
    const han = [...String(word || '')].every((ch) => ch >= '\u3400' && ch <= '\u9fff')
    if (!han) return true
    return clean.split(/\s+/).filter(Boolean).length === [...String(word || '')].length
  }

  /** 选中一个候选时记录。typed 是用户实际敲的字母，pinyin 是候选自己的拼音（可带空格）。 */
  function note(word, typed, pinyin) {
    if (!word || !enabled()) return
    if (hanOnly && !/[\u3400-\u9fff]/.test(word)) return
    if ([...word].length > 12) return
    const now = Date.now()
    const row = words.get(word) || { s: 0, t: now, n: 0, py: '', codes: {} }
    row.s = decay(row.s, row.t, now) + 1
    row.t = now
    row.n += 1
    const spaced = String(pinyin || '').trim().toLowerCase()
    if (validPy(word, spaced)) row.py = spaced
    else if (row.py && !validPy(word, row.py)) row.py = ''
    const code = compactOf(typed)
    if (code && code !== compactOf(row.py)) {
      const prev = row.codes[code]
      row.codes[code] = { s: (prev ? decay(prev.s, prev.t, now) : 0) + 1, t: now }
      const keys = Object.keys(row.codes)
      if (keys.length > KEEP_CODES) {
        keys.sort((a, b) => decay(row.codes[a].s, row.codes[a].t, now) - decay(row.codes[b].s, row.codes[b].t, now))
        for (const key of keys.slice(0, keys.length - KEEP_CODES)) delete row.codes[key]
      }
    }
    words.set(word, row)
    prune(now)
    later()
  }

  /** 某个输入下，用户习惯里值得提前的词。返回按习惯分排好的列表。 */
  function lookup(input, { singleOnly = false, limit = 4 } = {}) {
    const typed = compactOf(input)
    if (!typed || !words.size) return []
    const now = Date.now()
    const hits = []
    for (const [word, row] of words) {
      const size = [...word].length
      if (singleOnly && size !== 1) continue
      const safePy = validPy(word, row.py) ? row.py : ''
      const py = compactOf(safePy)
      let weight = 0
      let kind = ''
      const coded = row.codes[typed]
      if (coded) {
        weight = decay(coded.s, coded.t, now) * 1.25
        kind = 'code'
      }
      if (py && py === typed) {
        const exact = decay(row.s, row.t, now)
        if (exact > weight) {
          weight = exact
          kind = 'exact'
        }
      }
      if (!weight && !singleOnly && typed.length >= 2 && size >= 2) {
        if (py && py.startsWith(typed)) {
          weight = decay(row.s, row.t, now) * 0.62
          kind = 'prefix'
        } else {
          for (const key of Object.keys(row.codes)) {
            if (key.length > typed.length && key.startsWith(typed)) {
              weight = Math.max(weight, decay(row.codes[key].s, row.codes[key].t, now) * 0.62)
              kind = 'prefix'
            }
          }
          if (!weight) {
            const brief = initialsOf(safePy)
            if (typed.length >= 2 && brief.length > typed.length && brief.startsWith(typed)) {
              weight = decay(row.s, row.t, now) * 0.4
              kind = 'brief'
            }
          }
        }
      }
      if (weight >= PROMOTE_AT) hits.push({ word, weight, kind, py: row.py })
    }
    hits.sort((a, b) => b.weight - a.weight)
    return hits.slice(0, limit)
  }

  /** 某个词当前的习惯分（不分输入），给整句拼词用。 */
  function strength(word) {
    const row = words.get(word)
    return row ? decay(row.s, row.t, Date.now()) : 0
  }

  /**
   * 把习惯词提到候选最前面。list 是引擎排好的候选；habit 词若不在列表里，补进去。
   * make(word, py) 负责造一个候选对象。
   */
  function apply(input, list, { singleOnly = false, make, limit = 3 } = {}) {
    if (!enabled()) return list
    const hits = lookup(input, { singleOnly, limit })
    if (!hits.length) return list
    const out = list.slice()
    const front = []
    for (const hit of hits) {
      const at = out.findIndex((item) => item.word === hit.word && !item.leftover)
      if (at >= 0) {
        front.push(out.splice(at, 1)[0])
        // 紧跟在这个词后面的表情一起带到前面，表情仍跟着对应的词。
        if (out[at] && out[at].category === 'emoji') front.push(out.splice(at, 1)[0])
        // 「词」后面的「词的」也跟上，保持原来的先后。
        const withDe = out.findIndex((item) => item.word === `${hit.word}的`)
        if (!singleOnly && withDe >= 0 && hit === hits[0]) front.push(out.splice(withDe, 1)[0])
      } else if (make) front.push(make(hit.word, hit.py))
    }
    return front.length ? [...front, ...out] : list
  }

  /** 第一次启用时，用旧的记忆表（memory.json）垫个底，不用从零开始学。 */
  function seed(rows) {
    if (words.size) return
    const now = Date.now()
    for (const item of rows || []) {
      const word = String(item?.word || '')
      if (!word || !/[\u3400-\u9fff]/.test(word) || !(item.count > 0)) continue
      const spaced = String(item.pinyin || '').trim().toLowerCase()
      words.set(word, {
        s: Math.min(10, item.count),
        t: Math.min(now, item.lastUsed || now),
        n: item.count,
        py: /^[a-z ]+$/.test(spaced) ? spaced : '',
        codes: {},
      })
    }
    if (words.size) later()
  }

  function flush() {
    if (timer) clearTimeout(timer)
    save()
  }

  return { note, lookup, apply, strength, seed, flush, size: () => words.size }
}
