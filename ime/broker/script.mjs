import fs from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

const dictDir = path.join(path.dirname(fileURLToPath(import.meta.url)), '..', 'dict', 'opencc')

function readTable(name) {
  const rows = []
  let text = ''
  try {
    text = fs.readFileSync(path.join(dictDir, name), 'utf8')
  } catch {
    return rows
  }
  for (const line of text.split(/\r?\n/)) {
    if (!line || line.startsWith('#')) continue
    const splitAt = line.indexOf('\t')
    if (splitAt < 1) continue
    const from = line.slice(0, splitAt)
    const to = line.slice(splitAt + 1).split(/\s+/)[0]
    if (from && to) rows.push([from, to])
  }
  return rows
}

function buildTrie(rows) {
  const root = { c: new Map(), v: '' }
  for (const [from, to] of rows) {
    let node = root
    for (const char of from) {
      let next = node.c.get(char)
      if (!next) {
        next = { c: new Map(), v: '' }
        node.c.set(char, next)
      }
      node = next
    }
    node.v = to
  }
  return root
}

function convertWith(root, text) {
  if (!text) return text
  const chars = [...text]
  let out = ''
  let index = 0
  while (index < chars.length) {
    let node = root
    let value = ''
    let length = 0
    for (let cursor = index; cursor < chars.length; cursor += 1) {
      node = node.c.get(chars[cursor])
      if (!node) break
      if (node.v) {
        value = node.v
        length = cursor - index + 1
      }
    }
    if (length) {
      out += value
      index += length
    } else {
      out += chars[index]
      index += 1
    }
  }
  return out
}

const traditionalRoot = buildTrie([...readTable('STPhrases.txt'), ...readTable('STCharacters.txt')])
const simplifiedRoot = buildTrie([...readTable('TSPhrases.txt'), ...readTable('TSCharacters.txt')])

const taiwanRoot = buildTrie([...readTable('STPhrases.txt'), ...readTable('STCharacters.txt'), ...readTable('TWPhrases.txt')])

export function toTraditionalText(text) {
  return convertWith(traditionalRoot, text)
}

export function toTaiwanText(text) {
  return convertWith(taiwanRoot, text)
}

export function toSimplifiedText(text) {
  return convertWith(simplifiedRoot, text)
}
