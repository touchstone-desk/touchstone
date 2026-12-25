// Turn a screen design into plain display data. The device never runs a design's code.
const colors = /^#[0-9a-f]{6}$/i
const id = /^[a-z][a-z0-9_-]{0,31}$/
const sizes = [14,18,20,24,32,40,48]
const int = (v, min, max) => Number.isInteger(v) && v >= min && v <= max
function check(ok, message) { if (!ok) throw Error(message) }

module.exports = function compile(design) {
  check(typeof design === 'function', 'Export one function that draws your screen')
  const output = {version:1}
  for (const [orientation,w,h] of [['landscape',800,480],['portrait',480,800]]) {
    const pages = output[orientation] = {}
    let page
    function add(type, x,y,width,height,props) {
      check(page && int(x,0,w-1) && int(y,0,h-1) && int(width,1,w-x) && int(height,1,h-y),
        `${orientation}: ${type} outside the screen at ${x},${y} (${width}x${height})`)
      if (props.color !== undefined || type !== 'hit') check(colors.test(props.color), 'Use #rrggbb colours')
      if (props.when) check(/^!?[a-z][a-z0-9_-]{0,31}$/.test(props.when), 'Invalid condition '+props.when)
      check(page.items.length < 180, 'A page can hold 180 elements')
      page.items.push({type,x,y,w:width,h:height,...props})
    }
    design({
      w,h,portrait:w<h,
      page(name,bg) {
        check(id.test(name) && !Object.hasOwn(pages,name) && colors.test(bg), 'Invalid or repeated page '+name)
        page = pages[name] = {bg,items:[]}
      },
      box(x,y,w,h,color,r=0,when='') {
        check(int(r,0,500),'Invalid radius')
        add('box',x,y,w,h,{color,r,when})
      },
      text(x,y,w,value,size,color,align='left',when='') {
        check(sizes.includes(size) && ['left','center','right'].includes(align), 'Use text size '+sizes.join(', ')+' and left, center or right')
        check(typeof value === 'string' && /^[ -~]{1,160}$/.test(value), 'Use one line of plain characters, 160 at most')
        check(/^\{capture[012]\}$/.test(value) || !value.replace(/\{(total|clock|date|timer|play|check|arrow|back|pause|reset|close)\}/g,'').match(/[{}]/), 'Unknown text token in '+value)
        add('text',x,y,w,Math.ceil(size*1.25),{value,size,color,align,when})
      },
      line(points,color,weight=1) {
        check(Array.isArray(points) && int(points.length,2,128) && points.every(p=>Array.isArray(p) && p.length===2 && int(p[0],0,w-1) && int(p[1],0,h-1)) && int(weight,1,12),'Invalid line')
        add('line',0,0,w,h,{points,color,weight})
      },
      hit(x,y,w,h,action,when='') {
        check(/^(inbox|priorities|older|newer|complete[012]|timer|reset|(?:go|toggle|set|clear|send):[a-z][a-z0-9_-]{0,31})$/.test(action),'Invalid action '+action)
        add('hit',x,y,w,h,{action,when})
      }
    })
    check(Object.hasOwn(pages,'home') && Object.keys(pages).length<=12,'Define a home page and at most 11 more')
    for (const {items} of Object.values(pages)) for (const {action} of items)
      if (action?.startsWith('go:')) check(Object.hasOwn(pages,action.slice(3)),'Missing page '+action.slice(3))
  }
  return output
}
