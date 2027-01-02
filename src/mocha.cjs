// What Mocha tells Pitstop: one line for every test, written at once, so that nothing is lost when a test ends the program.
const fs = require('fs')
const out = process.env.PITSTOP_ANSWERS
const say = (x) => fs.appendFileSync(out, JSON.stringify(x) + '\n')
module.exports = function (runner) {
  const path = (t) => (t.titlePath ? t.titlePath() : [t.fullTitle()])
  const file = (t) => { for (let x = t; x; x = x.parent) if (x.file) return x.file; return '' }
  runner.on('test', (t) => say({ begin: path(t), file: file(t) }))
  runner.on('pass', (t) => say({ t: path(t), file: file(t), o: 'passed', s: (t.duration || 0) / 1000 }))
  runner.on('pending', (t) => say({ t: path(t), file: file(t), o: 'skipped', s: 0 }))
  runner.on('fail', (t, e) => say({ t: path(t), file: file(t), o: 'failed', s: (t.duration || 0) / 1000, x: text(e) }))
  runner.on('end', () => say({ done: 1 }))
}
function text(e) {
  if (!e) return ''
  let s = String(e.stack || e.message || e)
  if (e.message && !s.includes(e.message)) s = e.message + '\n' + s
  if (e.actual !== undefined && e.expected !== undefined && s.split('\n    at ')[0].length < 400) s = s.replace(/\n {4}at /, '\nexpected: ' + show(e.expected) + '\n     got: ' + show(e.actual) + '\n    at ')
  return s
}
function show(x) { try { const s = typeof x === 'string' ? JSON.stringify(x) : require('util').inspect(x, { depth: 4, breakLength: 200 }); return s.length > 300 ? s.slice(0, 300) + '...' : s } catch { return String(x) } }
