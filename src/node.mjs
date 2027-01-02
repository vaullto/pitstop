// What `node --test` tells Pitstop: one line for every test.
import { appendFileSync } from 'node:fs'
import { inspect } from 'node:util'
const out = process.env.PITSTOP_ANSWERS
const say = (x) => appendFileSync(out, JSON.stringify(x) + '\n')
const show = (x) => { const s = inspect(x, { depth: 4, breakLength: 200 }); return s.length > 300 ? s.slice(0, 300) + '...' : s }
const text = (e) => {
  const c = e?.cause && typeof e.cause === 'object' ? e.cause : e
  let s = String(c?.stack || c?.message || c || '')
  if (c?.message && !s.includes(c.message)) s = c.message + '\n' + s
  if (c && 'actual' in c && 'expected' in c && s.split('\n    at ')[0].length < 200) s = s.replace(/\n {4}at /, '\nexpected: ' + show(c.expected) + '\n     got: ' + show(c.actual) + '\n    at ')
  return s
}
export default async function * (source) {
  const path = new Map()
  for await (const { type, data } of source) {
    const at = path.get(data?.file) ?? []
    if (type === 'test:start') { at.length = data.nesting; at[data.nesting] = data.name; path.set(data.file, at) }
    if (type !== 'test:pass' && type !== 'test:fail') continue
    const t = [...at.slice(0, data.nesting), data.name], suite = data.details?.type === 'suite', why = data.details?.error
    if (suite && (type === 'test:pass' || why?.failureType === 'subtestsFailed')) continue
    if (why?.failureType === 'subtestsFailed') continue
    say({ t, file: data.file, o: data.skip !== undefined || data.todo !== undefined ? 'skipped' : type === 'test:pass' ? 'passed' : 'failed', s: (data.details?.duration_ms || 0) / 1000, x: type === 'test:fail' ? text(why) : undefined })
  }
  say({ done: 1 })
}
