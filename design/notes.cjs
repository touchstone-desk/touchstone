// Your open notes and agents, ready for a design to draw. Reading only: `touchstone` is provided
// by the Mac app and gives a design no other access to this Mac.
// The device font covers plain ASCII. Braces would be read as tokens such as {clock}.
function plain(text) {
  const swaps = {'‘':"'",'’':"'",'“':'"','”':'"','—':'-','–':'-','·':'-','…':'...','{':'(','}':')'}
  return [...text.replace(/[‘’“”—–·…{}]/g,c=>swaps[c]).normalize('NFKD').replace(/\p{M}/gu,'')]
    .map(c=>/[ -~]/.test(c)?c:'?').join('').replace(/ +/g,' ').trim().slice(0,160) || '?'
}
const midnight = time => new Date(time).setHours(0,0,0,0)

function inbox() {
  const {text,saved} = touchstone.inbox()
  const rows = JSON.parse(text || '[]')
  if (!Array.isArray(rows) || rows.some(r=>typeof r?.text!=='string' || typeof r.done!=='boolean'))
    throw Error('The notes file is not a list of notes')
  // New notes go to the front, so counting from the end gives each one a lasting name.
  return rows.map((row,i)=>({row,place:rows.length-1-i,at:Number.isFinite(row.at)?row.at*1000:saved})).filter(({row})=>!row.done)
}

// [{id, text, days, now}] with the oldest first
function readNotes(now=Date.now()) {
  return inbox().filter(({row})=>!row.slateAgent).map(({row,place,at})=>({id:'note-'+place,place,at,text:plain(row.text),now:row.now===true,
    days:Math.max(0,Math.round((midnight(now)-midnight(at))/864e5))})).sort((a,b)=>a.at-b.at || a.place-b.place)
}

// [{id, name, state, detail, waiting, since}] with any that need you first
function readAgents() {
  return inbox().filter(({row})=>row.slateAgent).map(({row,place,at})=>{
    const [,state='working',...detail] = row.text.split(' · ')
    const time = new Date(at), two = n=>String(n).padStart(2,'0')
    return {id:'note-'+place,name:plain(row.slateAgent),state,detail:plain(detail.join(' - ')),at,
      waiting:state==='waiting'||state==='blocked',since:two(time.getHours())+':'+two(time.getMinutes())}
  }).sort((a,b)=>b.waiting-a.waiting || a.at-b.at)
}

// An untappable action naming this exact version of a design. The app refreshes the device
// only while the version it last sent is the one showing.
const liveMark = file => 'toggle:design-'+touchstone.fingerprint(file).slice(0,8)

// What this display is called, such as Sam's Touchstone
const title = () => plain(touchstone.name())

module.exports = {readNotes,readAgents,title,liveMark,plain}
