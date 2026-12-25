// Your screen. Change anything here and the Touchstone app shows it straight away.
// It starts as a dashboard of your real notes and agents.
const {readNotes,readAgents,title: ownName,liveMark} = require('./notes.cjs')
const {fit,clip,measure} = require('./text.cjs')

const short = ({days}) => days ? days+'d' : 'new'
const long = ({days}) => days===0 ? 'Added today' : days===1 ? 'Added yesterday' : 'Waiting '+days+' days'

// Notes arrive oldest first and agents with those that need you first.
const draw = (items,crew=[]) => ({w,h,portrait:p,page,box,text,line,hit}) => {
  const ink='#101216', panel='#202329', raised='#33373d', rule='#36393e', white='#f6f6f2', mute='#b3b7bf'
  const lime='#d0f678', violet='#cdc3ff', coral='#ff9974', blue='#90baff'
  const right=p?20:456, rw=p?440:324, left=p?440:424, total=items.length, room=p?9:7
  const now=items.find(item=>item.now), rest=items.filter(item=>item!==now)
  const oldest=rest.slice(0,3), newest=rest.slice(-3).reverse(), listed=items.slice(0,room)
  const tabs=rest.length>3
  const asking=crew.filter(a=>a.waiting)
  // The device holds twelve pages. Notes on the first screen get theirs first.
  const budget=12-1-(tabs?1:0)-(total?1:0)-(asking.length?1:0)
  const pages=[...new Set([...(now?[now]:[]),...oldest,...(tabs?newest:[]),...listed])].slice(0,budget)
  const open=(x,y,width,height,item)=>pages.includes(item) && hit(x,y,width,height,'go:'+item.id)

  function header(title) {
    if (title) {
      text(22,20,38,'{back}',20,lime)
      text(58,16,w-300,title,24,white)
      hit(0,0,w-280,62,'go:home')
    } else {
      for (let i=0;i<3;i++) line([[24+i*9,39],[31+i*9,22]],lime,5)
      const name=clip(ownName(),24,p?w-190:430)
      text(64,15,p?w-190:430,name,24,white)
      if (!p) text(w-294,21,170,'{date}',18,mute,'right')
    }
    text(w-110,15,90,'{clock}',24,white,'right')
  }

  function row(x,y,width,height,item,label) {
    const mid=y+Math.round(height/2), done=item.id, space=measure(label,18)+4
    const words=clip(item.text,24,width-90-space)
    text(x+width-22-space,mid-11,space,label,18,item.days>1?coral:mute,'right','!'+done)
    box(x+20,mid-13,26,26,mute,8)
    box(x+22,mid-11,22,22,panel,6)
    box(x+20,mid-13,26,26,lime,8,done)
    text(x+20,mid-9,26,'{check}',14,ink,'center',done)
    text(x+60,mid-15,width-82-space,words,24,white,'left','!'+done)
    text(x+60,mid-15,width-82-space,words,24,mute,'left',done)
    open(x,y,width,height,item)
    hit(x,y,56,height,'toggle:'+done)
  }

  function home(name,list) {
    page(name,ink)
    if (name==='home') hit(0,0,1,1,liveMark(__filename),'design')
    header()

    // Focus timer, as designed.
    const fh=p?154:168, playY=64+fh-56
    box(20,64,left,fh,lime,22)
    text(42,80,190,'FOCUS SESSION',18,ink)
    text(40,107,190,'{timer}',48,ink)
    box(42,playY,116,40,ink,20)
    text(42,playY+9,116,'{play}   Focus',18,white,'center')
    hit(20,64,left,fh,'timer')
    text(172,playY+9,40,'{reset}',18,ink)
    hit(160,playY-3,46,46,'reset')
    box(left-89,87,40,40,'#f6ffcf',20)
    for (let i=0;i<17;i++) {
      const points=[]
      for (let j=0;j<=52;j++) {
        const t=j/52, wave=Math.sin(t*6.28-1+i*.115)*19+Math.cos(t*11+i*.09)*5
        points.push([left-198+4*j,Math.round(64+fh-32-i*3.4+wave)])
      }
      line(points,'#466628',1)
    }

    // Notes, in the old Priorities and Inbox panel.
    const ty=p?230:244, th=p?194:216, rh=p?46:52
    box(20,ty,left,th,panel,22)
    const late=name==='newest'
    if (tabs) {
      text(40,ty+15,80,'Oldest',20,late?mute:white)
      text(132,ty+15,90,'Newest',20,late?white:mute)
      box(late?132:40,ty+42,late?78:70,2,lime,1)
      hit(28,ty,92,50,'go:home')
      hit(120,ty,100,50,'go:newest')
    } else text(40,ty+15,200,'Open notes',20,white)
    if (total) {
      text(left-120,ty+16,120,'All '+total+'   {arrow}',18,lime,'right')
      hit(left-130,ty,150,50,'go:all')
    }
    if (!list.length) {
      text(42,ty+82,left-44,total?'Nothing else is waiting.':'No open notes.',24,white)
      text(42,ty+120,left-44,'Press Cmd+D on your Mac to add one.',18,mute)
    }
    list.forEach((item,i)=>{
      if (i) box(42,ty+52+i*rh,left-44,1,rule)
      row(20,ty+52+i*rh,left,rh,item,short(item))
    })

    // The note you chose, in the old meeting panel.
    const my=p?436:64, mh=p?126:144
    box(right,my,rw,mh,violet,22)
    text(right+20,my+15,200,'DOING NOW',18,ink)
    if (now) {
      text(right+rw-52,my+15,32,'{arrow}',18,ink,'right')
      const {size,lines}=fit(now.text,rw-40,p?[[24,1],[20,2]]:[[24,2]])
      lines.forEach((s,i)=>text(right+20,my+43+i*Math.ceil(size*1.25),rw-32,s,size,ink))
      text(right+20,my+mh-32,rw-30,long(now),18,ink,'left','!'+now.id)
      text(right+20,my+mh-32,rw-30,'{check}  Done',18,ink,'left',now.id)
      open(right,my,rw,mh,now)
    } else {
      text(right+20,my+46,rw-32,total?'Pick a note.':'All clear.',24,ink)
      text(right+20,my+mh-32,rw-30,total?'Tap any note to start':'Nothing is waiting',18,ink)
    }

    // Agents that need you come first.
    const ay=p?574:220, ah=p?206:240, dy=ay+ah-64
    box(right,ay,rw,ah,panel,22)
    text(right+20,ay+16,rw-34,'Agents',24,white)
    crew.slice(0,2).forEach((a,i)=>{
      const y=ay+(p?53:61)+i*(p?43:48), state=a.waiting?'Needs you':a.state==='done'?'Done':'Working'
      box(right+21,y+7,10,10,a.waiting?coral:blue,5)
      text(right+43,y,rw-165,clip(a.name,20,rw-165),20,white)
      text(right+rw-121,y+1,100,state,18,a.waiting?coral:blue,'right')
      if (a.waiting) hit(right,y-8,rw,p?42:46,'go:agents')
    })
    if (!crew.length) ['Ask Claude Code to post','to your Touchstone.'].forEach((s,i)=>text(right+20,ay+(p?52:62)+i*28,rw-34,s,20,mute))
    box(right+14,dy,rw-28,50,raised,14)
    if (asking.length) {
      text(right+30,dy+12,rw-80,asking.length===1?'1 needs your reply':asking.length+' need your reply',20,lime)
      text(right+rw-64,dy+13,30,'{arrow}',18,lime,'right')
      hit(right+14,dy,rw-28,50,'go:agents')
    } else text(right+30,dy+12,rw-60,'No one needs you',20,mute)
  }

  home('home',oldest)
  if (tabs) home('newest',newest)

  if (asking.length) {
    const a=asking[0], y=p?124:78, by=y+298
    page('agents',ink)
    header(a.name)
    box(20,y,w-40,284,panel,22)
    text(44,y+22,w-88,a.state.toUpperCase()+' SINCE '+a.since,18,coral)
    const {size,lines}=fit(a.detail||'Needs you.',w-88,p?[[32,4],[24,5]]:[[40,3],[32,4]])
    lines.forEach((s,i)=>text(44,y+58+i*Math.ceil(size*1.25),w-88,s,size,white))
    text(44,y+242,w-88,asking.length>1?clip('Then: '+asking.slice(1).map(b=>b.name).join(', '),18,w-88):'Reply on your Mac.',18,mute)
    box(20,by,w-40,62,coral,18)
    text(20,by+18,w-40,'Back to dashboard',20,ink,'center')
    hit(20,by,w-40,62,'go:home')
  }

  if (total) {
    page('all',ink)
    header(total>room?'Oldest '+room+' of '+total:'All '+total+' notes')
    const rows=Math.min(66,Math.floor((h-84)/listed.length))
    box(20,64,w-40,rows*listed.length,panel,22)
    listed.forEach((item,i)=>{
      if (i) box(42,64+i*rows,w-84,1,rule)
      row(20,64+i*rows,w-40,rows,item,short(item))
    })
  }

  for (const item of pages) {
    page(item.id,ink)
    header('Note')
    const y=p?124:78, by=y+298, half=(w-52)/2
    box(20,y,w-40,284,panel,22)
    text(44,y+22,w-88,long(item).toUpperCase(),18,item.days>1?coral:violet)
    const {size,lines}=fit(item.text,w-88,p?[[32,5],[24,7],[20,8]]:[[40,4],[32,5],[24,6]])
    lines.forEach((s,i)=>text(44,y+58+i*Math.ceil(size*1.25),w-88,s,size,white))
    box(20,by,half,62,lime,18)
    text(20,by+16,half,'{play}   {timer}',24,ink,'center')
    hit(20,by,half,62,'timer')
    box(32+half,by,half,62,violet,18)
    text(32+half,by+16,half,'Done',24,ink,'center','!'+item.id)
    text(32+half,by+18,half,'{check}  Done   /   Undo',20,ink,'center',item.id)
    hit(32+half,by,half,62,'toggle:'+item.id)
  }
}

module.exports = draw(readNotes(),readAgents())
module.exports.draw = draw
