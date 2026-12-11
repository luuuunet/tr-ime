import type { GrammarIssue } from './types.ts'

interface Rule {
  id: string
  group: string
  reason: string
  pattern: RegExp
  replace: string
}

const RULES: Rule[] = [
  { id: 'de-adv', group: 'de', reason: '动词后的补语用「得」', pattern: /([跑走说写看听学飞涨掉讲读吃喝打玩用干坐站做])的(很快|很慢|很好|很大|很小|很高|很低|很多|清楚|明白|认真|仔细|流畅|漂亮)/g, replace: '$1得$2' },
  { id: 'di-adv', group: 'de', reason: '状语和动词之间用「地」', pattern: /(慢慢|渐渐|悄悄|好好|认真|仔细|飞快|迅速|安静|顺利|愉快|努力|积极|主动|高兴|轻松)的(走|跑|说|写|做|看|听|学|读|坐|站|完成|过来|过去)/g, replace: '$1地$2' },
  { id: 'dup-de', group: 'fluency', reason: '删去重复的「的」', pattern: /的的/g, replace: '的' },
  { id: 'approx', group: 'fluency', reason: '「大约」和「左右」意思重复', pattern: /大约([^，。！？\n]{0,8})左右/g, replace: '大约$1' },
  { id: 'because', group: 'fluency', reason: '「因为」和「的原因」意思重复', pattern: /因为([^，。！？\n]{1,12})的原因/g, replace: '因为$1' },
  { id: 'must', group: 'fluency', reason: '「必须要」说成「必须」更顺', pattern: /必须要/g, replace: '必须' },
  { id: 'first', group: 'fluency', reason: '「首先」和「第一」意思重复', pattern: /首先第一/g, replace: '首先' },
  { id: 'involve', group: 'fluency', reason: '「涉及到」说成「涉及」更顺', pattern: /涉及到/g, replace: '涉及' },
  { id: 'space', group: 'punct', reason: '中文之间不必留空格', pattern: /([\u4e00-\u9fff])[ \t]+(?=[\u4e00-\u9fff])/g, replace: '$1' },
  { id: 'comma', group: 'punct', reason: '中文之间用全角逗号', pattern: /([\u4e00-\u9fff]),(?=[\u4e00-\u9fff])/g, replace: '$1，' },
  { id: 'period', group: 'punct', reason: '中文之间用句号', pattern: /([\u4e00-\u9fff])\.(?=[\u4e00-\u9fff])/g, replace: '$1。' },
  { id: 'bang', group: 'punct', reason: '中文句子用全角叹号', pattern: /([\u4e00-\u9fff])!(?!!)/g, replace: '$1！' },
  { id: 'question', group: 'punct', reason: '中文句子用全角问号', pattern: /([\u4e00-\u9fff])\?(?!\?)/g, replace: '$1？' },
  { id: 'semi', group: 'punct', reason: '中文之间用全角分号', pattern: /([\u4e00-\u9fff]);/g, replace: '$1；' },
  { id: 'colon', group: 'punct', reason: '中文之间用全角冒号', pattern: /([\u4e00-\u9fff]):/g, replace: '$1：' },
  { id: 'multi-comma', group: 'punct', reason: '合并重复标点', pattern: /，{2,}/g, replace: '，' },
  { id: 'multi-period', group: 'punct', reason: '合并重复标点', pattern: /。{2,}/g, replace: '。' },
  { id: 'en-i', group: 'en', reason: '英语的 I 要大写', pattern: /(^|[^A-Za-z])i([^A-Za-z]|$)/g, replace: '$1I$2' },
  { id: 'en-alot', group: 'en', reason: 'a lot 要分开写', pattern: /\balot\b/gi, replace: 'a lot' },
]

const PHRASES: [string, string, string, string?][] = [
  ['做为', '作为', '固定写法是「作为」'],
  ['既使', '即使', '让步关系用「即使」'],
  ['即然', '既然', '固定写法是「既然」'],
  ['必竟', '毕竟', '固定写法是「毕竟」'],
  ['决对', '绝对', '固定写法是「绝对」'],
  ['按装', '安装', '固定写法是「安装」'],
  ['布署', '部署', '固定写法是「部署」'],
  ['渡假', '度假', '固定写法是「度假」'],
  ['精采', '精彩', '固定写法是「精彩」'],
  ['好象', '好像', '固定写法是「好像」'],
  ['天那', '天哪', '感叹用「哪」'],
  ['以经', '已经', '固定写法是「已经」'],
  ['已后', '以后', '固定写法是「以后」'],
  ['成份', '成分', '固定写法是「成分」'],
  ['份量', '分量', '固定写法是「分量」'],
  ['帐号', '账号', '计算机里用「账号」'],
  ['登陆网站', '登录网站', '进入系统用「登录」'],
  ['登陆系统', '登录系统', '进入系统用「登录」'],
  ['登陆账号', '登录账号', '进入系统用「登录」'],
  ['登陆平台', '登录平台', '进入系统用「登录」'],
  ['松驰', '松弛', '松弛的「弛」'],
  ['凑和', '凑合', '固定写法是「凑合」'],
  ['震憾', '震撼', '震撼的「撼」'],
  ['震奋', '振奋', '固定写法是「振奋」'],
  ['装祯', '装帧', '装帧的「帧」'],
  ['追朔', '追溯', '追溯的「溯」'],
  ['姿式', '姿势', '固定写法是「姿势」'],
  ['座落', '坐落', '固定写法是「坐落」'],
  ['人才倍出', '人才辈出', '辈出的「辈」'],
  ['旁证博引', '旁征博引', '旁征的「征」'],
  ['脉膊', '脉搏', '固定写法是「脉搏」'],
  ['发韧', '发轫', '发轫的「轫」'],
  ['粗旷', '粗犷', '粗犷的「犷」'],
  ['鞠躬尽粹', '鞠躬尽瘁', '尽瘁的「瘁」'],
  ['烩炙人口', '脍炙人口', '脍炙的「脍」'],
  ['竭泽而鱼', '竭泽而渔', '渔是捕鱼'],
  ['娇揉造作', '矫揉造作', '矫揉的「矫」'],
  ['一股作气', '一鼓作气', '一鼓的「鼓」'],
  ['自立更生', '自力更生', '自力的「力」'],
  ['明辩是非', '明辨是非', '辨别用「辨」'],
  ['题纲', '提纲', '提纲的「提」'],
  ['凭添', '平添', '固定写法是「平添」'],
  ['幅射', '辐射', '固定写法是「辐射」'],
  ['蜂涌', '蜂拥', '蜂拥的「拥」'],
  ['融汇贯通', '融会贯通', '融会的「会」'],
  ['再接再励', '再接再厉', '磨砺的「厉」'],
  ['一愁莫展', '一筹莫展', '计策用「筹」'],
  ['走头无路', '走投无路', '投奔的「投」'],
  ['名符其实', '名副其实', '符合用「副」'],
  ['一如继往', '一如既往', '既往的「既」'],
  ['人情事故', '人情世故', '世故的「世」'],
  ['悬梁刺骨', '悬梁刺股', '刺股的「股」'],
  ['金榜提名', '金榜题名', '题名的「题」'],
  ['世外桃园', '世外桃源', '桃花源的「源」'],
  ['谈笑风声', '谈笑风生', '风生的「生」'],
  ['滥芋充数', '滥竽充数', '竽是乐器'],
  ['黄梁一梦', '黄粱一梦', '黄粱的「粱」'],
  ['迫不急待', '迫不及待', '来得及的「及」'],
  ['一诺千斤', '一诺千金', '千金的「金」'],
  ['穿流不息', '川流不息', '川是河流'],
  ['重蹈复辙', '重蹈覆辙', '覆辙的「覆」'],
  ['美仑美奂', '美轮美奂', '轮奂的「轮」'],
  ['不记其数', '不计其数', '计算的「计」'],
  ['直接了当', '直截了当', '直截的「截」'],
  ['额首称庆', '额手称庆', '额手的「手」'],
  ['甘败下风', '甘拜下风', '拜服的「拜」'],
  ['我们在次', '我们再次', '再次的「再」'],
  ['在次确认', '再次确认', '再次的「再」'],
  ['在次说明', '再次说明', '再次的「再」'],
  ['在次强调', '再次强调', '再次的「再」'],
  ['做的很好', '做得很好', '补语用「得」'],
  ['做的非常', '做得非常', '补语用「得」'],
  ['跑的很快', '跑得很快', '补语用「得」'],
  ['说的清楚', '说得清楚', '补语用「得」'],
  ['听的明白', '听得明白', '补语用「得」'],
  ['慢慢的走', '慢慢地走', '状语后用「地」'],
  ['认真的看', '认真地看', '状语后用「地」'],
  ['仔细的读', '仔细地读', '状语后用「地」'],
  ['飞快的跑', '飞快地跑', '状语后用「地」'],
  ['高兴的说', '高兴地说', '状语后用「地」'],
  ['安静的坐', '安静地坐', '状语后用「地」'],
  ['顺利的完成', '顺利地完成', '状语后用「地」'],
  ['凯旋归来', '凯旋', '凯旋已经包含归来', 'fluency'],
  ['目的是为了', '目的是', '目的和为了意思重复', 'fluency'],
  ['可以能够', '能够', '可以和能够意思重复', 'fluency'],
  ['一起共同', '共同', '一起和共同意思重复', 'fluency'],
  ['teh', 'the', '拼写是 the', 'en'],
  ['recieve', 'receive', '拼写是 receive', 'en'],
  ['seperate', 'separate', '拼写是 separate', 'en'],
  ['definately', 'definitely', '拼写是 definitely', 'en'],
  ['occured', 'occurred', '拼写是 occurred', 'en'],
  ['untill', 'until', '拼写是 until', 'en'],
  ['wich', 'which', '拼写是 which', 'en'],
  ['thier', 'their', '拼写是 their', 'en'],
  ['becuase', 'because', '拼写是 because', 'en'],
  ['adress', 'address', '拼写是 address', 'en'],
  ['tommorow', 'tomorrow', '拼写是 tomorrow', 'en'],
  ['tommorrow', 'tomorrow', '拼写是 tomorrow', 'en'],
  ['wierd', 'weird', '拼写是 weird', 'en'],
  ['freind', 'friend', '拼写是 friend', 'en'],
  ['beleive', 'believe', '拼写是 believe', 'en'],
  ['acheive', 'achieve', '拼写是 achieve', 'en'],
  ['accomodate', 'accommodate', '拼写是 accommodate', 'en'],
  ['occassion', 'occasion', '拼写是 occasion', 'en'],
  ['goverment', 'government', '拼写是 government', 'en'],
  ['enviroment', 'environment', '拼写是 environment', 'en'],
  ['knowlege', 'knowledge', '拼写是 knowledge', 'en'],
  ['langauge', 'language', '拼写是 language', 'en'],
  ['realy', 'really', '拼写是 really', 'en'],
  ['truely', 'truly', '拼写是 truly', 'en'],
  ['sucess', 'success', '拼写是 success', 'en'],
  ['begining', 'beginning', '拼写是 beginning', 'en'],
  ['comming', 'coming', '拼写是 coming', 'en'],
  ['runing', 'running', '拼写是 running', 'en'],
  ['stoped', 'stopped', '拼写是 stopped', 'en'],
  ['writting', 'writing', '拼写是 writing', 'en'],
  ['alot', 'a lot', 'a lot 要分开写', 'en'],
  ['aswell', 'as well', 'as well 要分开写', 'en'],
  ['infront', 'in front', 'in front 要分开写', 'en'],
  ['infact', 'in fact', 'in fact 要分开写', 'en'],
  ['ofcourse', 'of course', 'of course 要分开写', 'en'],
  ['atleast', 'at least', 'at least 要分开写', 'en'],
  ['eventhough', 'even though', 'even though 要分开写', 'en'],
  ['dont', "don't", '缩写要加撇号', 'en'],
  ['doesnt', "doesn't", '缩写要加撇号', 'en'],
  ['didnt', "didn't", '缩写要加撇号', 'en'],
  ['cant', "can't", '缩写要加撇号', 'en'],
  ['wont', "won't", '缩写要加撇号', 'en'],
  ['isnt', "isn't", '缩写要加撇号', 'en'],
  ['arent', "aren't", '缩写要加撇号', 'en'],
  ['wasnt', "wasn't", '缩写要加撇号', 'en'],
  ['werent', "weren't", '缩写要加撇号', 'en'],
  ['hasnt', "hasn't", '缩写要加撇号', 'en'],
  ['havent', "haven't", '缩写要加撇号', 'en'],
  ['hadnt', "hadn't", '缩写要加撇号', 'en'],
  ['wouldnt', "wouldn't", '缩写要加撇号', 'en'],
  ['couldnt', "couldn't", '缩写要加撇号', 'en'],
  ['shouldnt', "shouldn't", '缩写要加撇号', 'en'],
  ['mustnt', "mustn't", '缩写要加撇号', 'en'],
  ['im', "I'm", '缩写要加撇号', 'en'],
  ['ive', "I've", '缩写要加撇号', 'en'],
  ['youre', "you're", '缩写要加撇号', 'en'],
  ['theyre', "they're", '缩写要加撇号', 'en'],
  ['theres', "there's", '缩写要加撇号', 'en'],
  ['hes', "he's", '缩写要加撇号', 'en'],
  ['shes', "she's", '缩写要加撇号', 'en'],
  ['whats', "what's", '缩写要加撇号', 'en'],
  ['thats', "that's", '缩写要加撇号', 'en'],
  ['your welcome', "you're welcome", '这里要用 you\'re', 'en'],
  ['your the', "you're the", '这里要用 you\'re', 'en'],
  ['its a', "it's a", '这里要用 it\'s', 'en'],
  ['its the', "it's the", '这里要用 it\'s', 'en'],
  ['could of', 'could have', 'could have，不是 of', 'en'],
  ['would of', 'would have', 'would have，不是 of', 'en'],
  ['should of', 'should have', 'should have，不是 of', 'en'],
  ['more then', 'more than', '比较用 than', 'en'],
  ['less then', 'less than', '比较用 than', 'en'],
]

function pushIssue(
  found: GrammarIssue[],
  id: string,
  start: number,
  original: string,
  suggestion: string,
  reason: string,
) {
  if (!original || original === suggestion) return
  found.push({
    id: `${id}:${start}`,
    start,
    end: start + original.length,
    original,
    suggestion,
    reason,
  })
}

export function analyzeGrammar(text: string): GrammarIssue[] {
  const found: GrammarIssue[] = []

  for (const [from, to, reason, group = 'typo'] of PHRASES) {
    if (group === 'en') {
      const escaped = from.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')
      const matcher = new RegExp(`\\b${escaped}\\b`, 'gi')
      let match: RegExpExecArray | null
      while ((match = matcher.exec(text))) {
        pushIssue(found, 'en', match.index, match[0], to, reason)
        if (match.index === matcher.lastIndex) matcher.lastIndex += 1
      }
      continue
    }
    let start = 0
    while (start <= text.length) {
      const index = text.indexOf(from, start)
      if (index < 0) break
      const chosen = group === 'typo' && (reason.includes('「得」') || reason.includes('「地」')) ? 'de' : group
      pushIssue(found, chosen, index, from, to, reason)
      start = index + from.length
    }
  }

  for (const rule of RULES) {
    const matcher = new RegExp(rule.pattern.source, 'g')
    let match: RegExpExecArray | null
    while ((match = matcher.exec(text))) {
      if (!match[0]) {
        matcher.lastIndex += 1
        continue
      }
      const suggestion = match[0].replace(new RegExp(rule.pattern.source), rule.replace)
      pushIssue(found, rule.group, match.index, match[0], suggestion, rule.reason)
    }
  }

  found.sort((a, b) => a.start - b.start || b.end - a.end)
  const kept: GrammarIssue[] = []
  let occupied = -1
  for (const issue of found) {
    if (issue.start < occupied) continue
    kept.push(issue)
    occupied = issue.end
  }
  return kept
}

function activeIssues(text: string, enabled?: Record<string, boolean>): GrammarIssue[] {
  return analyzeGrammar(text).filter((issue) => {
    const group = issue.id.split(':')[0]
    if (group === 'en' && !/[A-Za-z]/.test(text)) return false
    if (!enabled) return true
    return enabled[group] !== false
  })
}

export function correctSentence(text: string, enabled?: Record<string, boolean>): string {
  return applyGrammar(text, activeIssues(text, enabled))
}

export function grammarEdits(text: string, enabled?: Record<string, boolean>): { text: string; changes: { from: string; to: string; reason: string }[] } {
  const issues = activeIssues(text, enabled)
  return {
    text: applyGrammar(text, issues),
    changes: issues.slice(0, 6).map((issue) => ({ from: issue.original, to: issue.suggestion, reason: issue.reason })),
  }
}

export function applyGrammar(text: string, issues: GrammarIssue[] = analyzeGrammar(text)): string {
  let next = text
  for (const issue of [...issues].sort((left, right) => right.start - left.start)) {
    next = next.slice(0, issue.start) + issue.suggestion + next.slice(issue.end)
  }
  return next
}

export function applyGrammarAtCursor(
  text: string,
  cursor: number,
  issues: GrammarIssue[] = analyzeGrammar(text),
): { text: string; cursor: number } {
  const ordered = [...issues].sort((left, right) => left.start - right.start)
  let delta = 0
  let inside: GrammarIssue | null = null
  for (const issue of ordered) {
    if (issue.end <= cursor) delta += issue.suggestion.length - (issue.end - issue.start)
    else if (issue.start < cursor) {
      inside = issue
      break
    }
  }
  const next = applyGrammar(text, ordered)
  if (inside) return { text: next, cursor: inside.start + delta + inside.suggestion.length }
  return { text: next, cursor: Math.max(0, cursor + delta) }
}

export const GRAMMAR_SAMPLE =
  '他慢慢的走过去，这个方案做的很好。我们在次确认一下，这真是一愁莫展、名符其实的难题。请登陆系统查看帐号。'
