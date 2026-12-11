const RAW_SYLLABLES = `
a ai an ang ao
ba bai ban bang bao bei ben beng bi bian biao bie bin bing bo bu
ca cai can cang cao ce cei cen ceng cha chai chan chang chao che chen cheng chi chong chou chu chua chuai chuan chuang chui chun chuo ci cong cou cu cuan cui cun cuo
da dai dan dang dao de dei den deng di dia dian diao die ding diu dong dou du duan dui dun duo
e ei en eng er
fa fan fang fei fen feng fo fou fu
ga gai gan gang gao ge gei gen geng gong gou gu gua guai guan guang gui gun guo
ha hai han hang hao he hei hen heng hong hou hu hua huai huan huang hui hun huo
ji jia jian jiang jiao jie jin jing jiong jiu ju juan jue jun
ka kai kan kang kao ke kei ken keng kong kou ku kua kuai kuan kuang kui kun kuo
la lai lan lang lao le lei leng li lia lian liang liao lie lin ling liu lo long lou lu luan lue lun luo lv lve
ma mai man mang mao me mei men meng mi mian miao mie min ming miu mo mou mu
na nai nan nang nao ne nei nen neng ni nia nian niang niao nie nin ning niu nong nou nu nuan nun nuo nv nve
o ou
pa pai pan pang pao pei pen peng pi pian piao pie pin ping po pou pu
qi qia qian qiang qiao qie qin qing qiong qiu qu quan que qun
ran rang rao re ren reng ri rong rou ru rua ruan rui run ruo
sa sai san sang sao se sen seng sha shai shan shang shao she shei shen sheng shi shou shu shua shuai shuan shuang shui shun shuo si song sou su suan sui sun suo
ta tai tan tang tao te tei teng ti tian tiao tie ting tong tou tu tuan tui tun tuo
wa wai wan wang wei wen weng wo wu
xi xia xian xiang xiao xie xin xing xiong xiu xu xuan xue xun
ya yan yang yao ye yi yin ying yo yong you yu yuan yue yun
za zai zan zang zao ze zei zen zeng zha zhai zhan zhang zhao zhe zhei zhen zheng zhi zhong zhou zhu zhua zhuai zhuan zhuang zhui zhun zhuo zi zong zou zu zuan zui zun zuo
`

export const SYLLABLES: string[] = RAW_SYLLABLES.trim().split(/\s+/)

const SYLLABLE_SET = new Set(SYLLABLES)

const PREFIXES = new Set<string>()
for (const syllable of SYLLABLES) {
  for (let size = 1; size <= syllable.length; size += 1) {
    PREFIXES.add(syllable.slice(0, size))
  }
}

const prefixCache = new Map<string, boolean>()

export function isPinyinPrefix(input: string): boolean {
  if (!input) return true
  const cached = prefixCache.get(input)
  if (cached !== undefined) return cached

  const reach: boolean[] = [true]
  for (let index = 0; index < input.length; index += 1) {
    if (!reach[index]) continue
    for (const syllable of SYLLABLES) {
      const next = index + syllable.length
      if (next <= input.length && input.startsWith(syllable, index)) reach[next] = true
    }
  }

  let ok = Boolean(reach[input.length])
  if (!ok) {
    for (let index = 0; index < input.length; index += 1) {
      if (reach[index] && PREFIXES.has(input.slice(index))) {
        ok = true
        break
      }
    }
  }
  prefixCache.set(input, ok)
  return ok
}

export function isSyllable(value: string): boolean {
  return SYLLABLE_SET.has(value)
}

const LONG_SYLLABLES = [...SYLLABLES].sort((a, b) => b.length - a.length)

/** 从左到右按最长音节切开。切不完的尾巴留在 rest。 */
export function splitSyllables(input: string): { parts: string[]; rest: string } {
  const parts: string[] = []
  let index = 0
  while (index < input.length) {
    let found = ''
    for (const syllable of LONG_SYLLABLES) {
      if (input.startsWith(syllable, index)) {
        found = syllable
        break
      }
    }
    if (!found) return { parts, rest: input.slice(index) }
    parts.push(found)
    index += found.length
  }
  return { parts, rest: '' }
}

export function compactPinyin(spaced: string): string {
  return spaced.replace(/\s+/g, '')
}

export function initialsOf(spaced: string): string {
  return spaced
    .split(/\s+/)
    .filter(Boolean)
    .map((part) => part[0] ?? '')
    .join('')
}

export function unknownSyllables(pinyin: string): string[] {
  return pinyin.split(/\s+/).filter((part) => part && !SYLLABLE_SET.has(part))
}

/** 把易混拼音收成同一个键。客户常常分不清的音都收进来。 */
export function fuzzyCompact(input: string): string {
  return input
    .replace(/iang/g, 'ian')
    .replace(/uang/g, 'uan')
    .replace(/ang/g, 'an')
    .replace(/eng/g, 'en')
    .replace(/ing/g, 'in')
    .replace(/zh/g, 'z')
    .replace(/ch/g, 'c')
    .replace(/sh/g, 's')
    .replace(/f/g, 'h')
    .replace(/r/g, 'l')
    .replace(/l/g, 'n')
    .replace(/v/g, 'u')
}
