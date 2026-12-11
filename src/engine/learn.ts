import { detectIndustry } from './ime.ts'

export interface LexHit {
  pinyin: string
  category: string
  freq: number
}

export interface LearnedWord {
  word: string
  pinyin: string
  category: string
  boost: number
  fresh: boolean
}

const STOP = new Set(
  `的 了 是 我 你 他 她 它 这 那 在 有 和 与 或 及 等 就 也 都 还 很 把 被 让 给 从 到 为 着 过 吗 呢 吧 啊 呀 嘛 不 没 而 但 则 又 所 其 此 个 一个 一种 我们 你们 他们 她们 这个 那个 这些 那些 可以 进行 通过 以及 因为 所以 如果 但是 没有 已经 还是 就是 不是 什么 怎么 自己 时候 现在 需要 开始 使用 目前 其中 对于 关于 同时 然后 或者 而且 为了 之后 之前 以后 这样 那样 一下 一点 一些 一直 一定 一般 不会 不能 不要 今天 明天 昨天 可能 应该 必须 主要 其他 包括 还有 都要 都是 就会 才能 完成 进入 继续 成为 作为 然后 因为 所以 如果 但是 已经 还是 就是`.split(/\s+/),
)

const FUNCTION_CHAR = new Set('的了是我你他她它这那在有和与或及等就也都还很把被让给从到为着过吗呢吧啊呀嘛不没而但则又所其此个')

function isHan(char: string) {
  return /[\u3400-\u9fff]/.test(char)
}

function charsOf(text: string) {
  return [...text]
}

function segment(chars: string[], lookup: (word: string) => LexHit | null) {
  const forward: string[] = []
  let index = 0
  while (index < chars.length) {
    if (!isHan(chars[index])) {
      index += 1
      continue
    }
    let length = 1
    const max = Math.min(8, chars.length - index)
    for (let size = max; size >= 2; size -= 1) {
      if (lookup(chars.slice(index, index + size).join(''))) {
        length = size
        break
      }
    }
    forward.push(chars.slice(index, index + length).join(''))
    index += length
  }
  const backward: string[] = []
  index = chars.length
  while (index > 0) {
    if (!isHan(chars[index - 1])) {
      index -= 1
      continue
    }
    let length = 1
    const max = Math.min(8, index)
    for (let size = max; size >= 2; size -= 1) {
      if (lookup(chars.slice(index - size, index).join(''))) {
        length = size
        break
      }
    }
    backward.push(chars.slice(index - length, index).join(''))
    index -= length
  }
  backward.reverse()
  const score = (words: string[]) => words.reduce((sum, word) => {
    const size = charsOf(word).length
    return lookup(word) && size >= 2 ? sum + size * size : sum - 1
  }, 0)
  return score(forward) >= score(backward) ? forward : backward
}

function dominantCategory(weights: Map<string, number>) {
  let best = 'common'
  let score = 0
  for (const [category, value] of weights) {
    if (value > score) {
      score = value
      best = category
    }
  }
  return best
}

export function learnPassage(
  text: string,
  lookup: (word: string) => LexHit | null,
  pinyinOf: (word: string) => string | null,
): { words: LearnedWord[]; category: string } {
  const source = text.replace(/\s+/g, '').slice(0, 400)
  const hanCount = charsOf(source).filter(isHan).length
  if (hanCount < 2) return { words: [], category: 'common' }
  const industry = detectIndustry(source)
  const votes = new Map<string, number>()
  if (industry !== 'general') votes.set(industry, 6)
  const counts = new Map<string, { fresh: boolean; category: string; pinyin: string; count: number }>()
  const add = (word: string, fresh: boolean, category: string, pinyin: string) => {
    const size = charsOf(word).length
    if (size < 2 || size > 16 || STOP.has(word)) return
    if (!pinyin) return
    const prev = counts.get(word)
    if (prev) {
      prev.count += 1
      if (prev.fresh && !fresh) {
        prev.fresh = false
        prev.category = category
        prev.pinyin = pinyin
      }
      return
    }
    counts.set(word, { fresh, category, pinyin, count: 1 })
  }
  const direct = lookup(source)
  const shortPhrase = charsOf(source).length <= 12 && charsOf(source).every((char) => isHan(char) || /[A-Za-z0-9]/.test(char))
  if (shortPhrase && !STOP.has(source)) {
    const pinyin = direct?.pinyin || pinyinOf(source)
    if (pinyin) add(source, !direct, direct?.category || 'discover', pinyin)
  }
  const clauses = source.split(/[，。！？、；：,.!?;:（）()【】[\]""“”‘’《》<>]/)
  for (const clause of clauses) {
    const chars = charsOf(clause).filter(isHan)
    if (chars.length < 2) continue
    const words = segment(chars, lookup)
    let unknown = ''
    const flush = () => {
      const size = charsOf(unknown).length
      if (size >= 2 && size <= 6 && charsOf(unknown).every((char) => !FUNCTION_CHAR.has(char))) {
        const pinyin = pinyinOf(unknown)
        if (pinyin) add(unknown, true, 'discover', pinyin)
      }
      unknown = ''
    }
    for (const word of words) {
      const hit = lookup(word)
      if (hit && charsOf(word).length >= 2) {
        flush()
        add(word, false, hit.category || 'common', hit.pinyin)
        if (hit.category && hit.category !== 'common' && hit.category !== 'phrase') {
          votes.set(hit.category, (votes.get(hit.category) ?? 0) + charsOf(word).length)
        }
      } else if (charsOf(word).length === 1 && isHan(word) && !FUNCTION_CHAR.has(word)) {
        unknown += word
      } else flush()
    }
    flush()
  }
  const category = dominantCategory(votes)
  const ranked: LearnedWord[] = []
  for (const [word, item] of counts) {
    const specific = item.category !== 'common' && item.category !== 'phrase' && item.category !== 'discover'
    const chosen = item.fresh && category !== 'common' ? category : item.category
    const matches = chosen === category && category !== 'common'
    if (!shortPhrase && !item.fresh && !specific && !matches && charsOf(word).length <= 2) continue
    const boost = Math.min(8, 4 + item.count + (specific || matches || item.fresh ? 2 : 0))
    ranked.push({ word, pinyin: item.pinyin, category: chosen, boost, fresh: item.fresh })
  }
  ranked.sort((a, b) => b.boost - a.boost || charsOf(b.word).length - charsOf(a.word).length)
  return { words: ranked.slice(0, 12), category }
}
