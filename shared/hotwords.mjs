const FALLBACK_HOT = [
  '人工智能',
  '大模型',
  '输入法',
  '智能体',
  '新能源汽车',
  '固态电池',
  '低空经济',
  '具身智能',
  '量子计算',
  '开源模型',
]

function phrasesOf(raw) {
  const found = []
  for (const match of raw.matchAll(/[“"「『《]([^”"」』》]{2,8})[”"」』》]/g)) {
    found.push(match[1].replace(/\s+/g, ''))
  }
  const clauses = raw
    .replace(/[“”"「」『』《》]/g, ' ')
    .split(/[、，。！？：；,!?:;\s]/)
    .map((part) => part.replace(/[^\u4e00-\u9fffA-Za-z0-9]/g, ''))
    .filter((part) => {
      const size = [...part].length
      return size >= 2 && size <= 12
    })
  if (clauses.length <= 1) found.push(...clauses)
  else if (clauses[0]) found.push(clauses[0])
  return found
}

function pushTitle(raw, source, heat, words) {
  for (const text of phrasesOf(raw)) {
    const han = [...text].filter((char) => /[\u4e00-\u9fff]/.test(char)).length
    if (han < 2) continue
    words.push({ text, heat, source })
  }
}

function readHotItems(payload, source, words) {
  const visit = (value, rank) => {
    if (Array.isArray(value)) {
      value.forEach((item, index) => visit(item, index))
      return
    }
    if (!value || typeof value !== 'object') return
    const raw = value.word ?? value.title ?? value.query
    if (typeof raw === 'string') {
      const index = Number(value.index)
      const heat = Number(value.hot ?? value.hotValue ?? value.heat ?? 0) || (Number.isFinite(index) ? 1000 - index : 800 - rank)
      pushTitle(raw, source, Math.max(heat, 1), words)
    }
    for (const child of Object.values(value)) {
      if (child && typeof child === 'object') visit(child, rank)
    }
  }
  visit(payload, 0)
}

export async function loadHotwords() {
  const sources = [
    ['https://top.baidu.com/api/board?platform=wise&tab=realtime', '百度热搜'],
    ['https://api.vvhan.com/api/hotlist/baiduHot', '百度'],
  ]
  const words = []
  for (const [url, source] of sources) {
    try {
      const ctrl = new AbortController()
      const timer = setTimeout(() => ctrl.abort(), 6000)
      const response = await fetch(url, { signal: ctrl.signal })
      clearTimeout(timer)
      if (!response.ok) continue
      readHotItems(await response.json(), source, words)
    } catch {
      /* try the next list */
    }
  }
  const seen = new Set()
  const unique = words.filter((item) => {
    if (seen.has(item.text)) return false
    seen.add(item.text)
    return true
  })
  const items =
    unique.length > 0
      ? unique.slice(0, 40)
      : FALLBACK_HOT.map((text, index) => ({
          text,
          heat: 1000 - index * 17,
          source: '内置趋势',
        }))
  return { items, updatedAt: Date.now() }
}
