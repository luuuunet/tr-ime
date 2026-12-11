export type IndustryId =
  | 'general'
  | 'tech'
  | 'medical'
  | 'legal'
  | 'finance'
  | 'edu'
  | 'commerce'
  | 'media'
  | 'manufacture'
  | 'gov'

export interface LexItem {
  w: string
  p: string
  f: number
  i: IndustryId[]
}

export interface Candidate {
  word: string
  pinyin: string
  score: number
  source: 'core' | 'industry' | 'memory' | 'hot' | 'discover' | 'char' | 'sentence'
  leftover: string
  category?: string
  base?: number
  made?: boolean
}

export interface MemoryWord {
  word: string
  pinyin: string
  count: number
  lastUsed: number
  made?: boolean
}

export interface DiscoveredWord {
  word: string
  pinyin: string
  source: string
  at: number
}

export interface HotWord {
  text: string
  pinyin: string
  heat: number
  source: string
  isNew: boolean
}

export interface GrammarIssue {
  id: string
  start: number
  end: number
  original: string
  suggestion: string
  reason: string
}

export interface ImeSnapshot {
  composition: string
  candidates: Candidate[]
  page: number
  industry: IndustryId | 'auto'
  detectedIndustry: IndustryId
}
