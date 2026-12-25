// Fit text to the device font. Montserrat widths, space to tilde, in hundredths of the size.
const widths = [27,27,39,70,62,84,69,21,34,34,40,58,23,38,23,35,67,37,57,57,67,57,62,60,64,62,23,23,58,58,58,57,
  103,73,76,72,83,67,64,77,81,31,51,72,59,96,81,84,72,84,73,62,59,79,71,113,67,65,66,33,35,33,58,50,
  60,60,68,57,68,61,35,69,68,28,28,62,28,106,68,64,68,68,41,50,41,68,56,90,55,56,52,35,30,35,58]
const measure = (s,size) => Math.ceil([...s].reduce((n,c)=>n+widths[c.charCodeAt(0)-32],0)*size/100)

// Break into at most max lines. cut says whether anything was left out.
function wrap(s,size,width,max) {
  const lines=['']
  for (const word of s.split(' ')) {
    const next=lines.at(-1) ? lines.at(-1)+' '+word : word
    if (!lines.at(-1) || measure(next,size)<=width) lines[lines.length-1]=next
    else lines.push(word)
  }
  const shown=lines.slice(0,max)
  let last=shown.at(-1), cut=lines.length>max
  if (cut || measure(last,size)>width) {
    cut=true
    while (last && measure(last+'...',size)>width) last=last.slice(0,-1)
    shown[shown.length-1]=last.trimEnd()+'...'
  }
  return {lines:shown,cut}
}

// The largest [size, lines] choice that shows everything, or the last one.
function fit(s,width,choices) {
  const all=choices.map(([size,max])=>({size,...wrap(s,size,width,max)}))
  return all.find(f=>!f.cut) ?? all.at(-1)
}
// One line, using all the space before cutting.
function clip(s,size,width) {
  if (measure(s,size)<=width) return s
  while (s && measure(s+'...',size)>width) s=s.slice(0,-1)
  return s.trimEnd()+'...'
}
module.exports = {measure,wrap,fit,clip}
