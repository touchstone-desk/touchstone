// Draw a screen an agent described as data. It cannot supply code or read notes.
const bounds = {page:[2,2],box:[5,7],text:[6,8],line:[2,3],hit:[5,6]}
const strings = {page:[0,1],box:[4,6],text:[3,5,6,7],line:[1],hit:[4,5]}
module.exports = ({landscape,portrait}) => api => {
  const commands = api.portrait ? portrait : landscape
  if (api.portrait && !Array.isArray(commands)) {
    api.page('home','#101216')
    api.text(20,380,440,'This screen is landscape.',20,'#ffffff','center')
    return
  }
  if (!Array.isArray(commands) || commands.length>2172) throw Error('Send a list of drawing commands')
  for (const [op,...args] of commands) {
    if (typeof op!=='string' || !Object.hasOwn(bounds,op) || args.length<bounds[op][0] || args.length>bounds[op][1]) throw Error('Unknown command or wrong number of values: '+op)
    if (strings[op].some(i=>i<args.length && typeof args[i]!=='string')) throw Error('Expected text in '+op)
    if (op==='hit' && (!/^(timer|reset|(?:go|toggle|set|clear|send):.+)$/.test(args[4]) || /:(note-|design-)/.test(args[4]))) throw Error('Use go, toggle, set, clear, send, timer or reset')
    if (op==='text' && /\{(capture|total)/.test(args[3])) throw Error('Notes are private')
    api[op](...args)
  }
}
