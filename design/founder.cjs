// Both orientations use the same controls and state keys.
const {title: ownName} = require('./notes.cjs')
const {clip} = require('./text.cjs')
module.exports = ({w,h,portrait:p,page,box,text,line,hit}) => {
  const ink='#101216', panel='#202329', white='#f6f6f2', mute='#b3b7bf'
  const lime='#d0f678', violet='#cdc3ff', coral='#ff9974', blue='#90baff'
  const right=p?20:456, rw=p?440:324, left=p?440:424
  const tag=(x,y,width,s,c=ink)=>text(x,y,width,s,14,c)
  const dot=(x,y,d,c)=>box(x,y,d,d,c,d/2)
  function header(title) {
    if (title) {
      text(22,20,38,'{back}',20,lime)
      text(58,16,w-176,title,24,white)
      hit(0,0,w-110,62,'go:home')
    } else {
      for (let i=0;i<3;i++) line([[24+i*9,39],[31+i*9,22]],lime,5)
      const name=clip(ownName(),24,p?w-190:430)
      text(64,15,p?w-190:430,name,24,white)
      if (!p) text(w-294,21,170,'{date}',18,mute,'right')
    }
    text(w-110,15,90,'{clock}',24,white,'right')
  }
  page('home',ink)
  header()
  // A line drawing of a landscape, generated in the same display list as the type.
  const fh=p?154:168
  box(20,64,left,fh,lime,22)
  tag(42,84,160,'FOCUS SESSION')
  text(40,107,190,'{timer}',48,ink)
  const playY=64+fh-56
  box(42,playY,116,40,ink,20)
  text(42,playY+9,116,'{play}   Focus',18,white,'center')
  hit(20,64,left,fh,'timer')
  text(172,playY+9,40,'{reset}',18,ink)
  hit(160,playY-3,46,46,'reset')
  dot(left-89,87,40,'#f6ffcf')
  for(let i=0;i<17;i++) {
    const points=[]
    for(let j=0;j<=52;j++) {
      const t=j/52
      const wave=Math.sin(t*6.28-1+i*.115)*19+Math.cos(t*11+i*.09)*5
      points.push([left-198+4*j,Math.round(64+fh-32-i*3.4+wave)])
    }
    line(points,'#466628',1)
  }

  const ty=p?230:244, th=p?194:216
  box(20,ty,left,th,panel,22)
  for (const selected of [true,false]) {
    const when=selected?'inbox':'!inbox'
    text(40,ty+16,118,'Priorities',20,selected?mute:white,'left',when)
    text(164,ty+16,114,'Inbox  {total}',20,selected?lime:mute,'left',when)
    box(selected?164:40,ty+44,selected?56:88,2,lime,1,when)
  }
  hit(28,ty+4,124,46,'priorities')
  hit(154,ty+4,128,46,'inbox')
  text(left-82,ty+16,44,'{back}',18,lime,'center','newer')
  text(left-36,ty+16,44,'{arrow}',18,lime,'center','older')
  hit(left-82,ty+4,44,46,'newer','newer')
  hit(left-36,ty+4,44,46,'older','older')
  text(42,ty+91,left-44,'Your inbox is empty.',20,white,'left','emptyinbox')
  text(42,ty+124,left-44,'Use Quick Capture on your Mac.',18,mute,'left','emptyinbox')
  const tasks=['Call a customer','Ship the landing page','Review the hiring plan']
  tasks.forEach((task,i)=>{
    const y=ty+52+i*(p?44:50), key='task'+i
    const done='done'+i, row='row'+i
    if (i) box(42,y,left-44,1,'#36393e',0,row)
    box(42,y+12,22,22,mute,7,row)
    box(44,y+14,18,18,panel,5,row)
    box(42,y+12,22,22,lime,7,done)
    text(42,y+14,22,'{check}',14,ink,'center',done)
    text(78,y+10,left-82,task,20,white,'left','!inbox')
    text(78,y+10,left-82,'{capture'+i+'}',20,white,'left','inbox')
    hit(20,y,left,p?44:50,'toggle:'+key,'!inbox')
    hit(20,y,left,p?44:50,'complete'+i,'inbox')
  })
  const my=p?436:64, mh=p?126:144
  box(right,my,rw,mh,violet,22)
  tag(right+20,my+18,160,'NEXT MEETING')
  text(right+rw-52,my+16,32,'{arrow}',18,ink,'right')
  text(right+20,my+46,rw-32,'Product strategy',24,ink)
  text(right+20,my+mh-39,rw-30,'11:00 - 11:30   /   Briefing',18,ink)
  hit(right,my,rw,mh,'go:meeting')

  const ay=p?574:220, ah=p?206:240
  box(right,ay,rw,ah,panel,22)
  text(right+20,ay+16,rw-34,'Agents',24,white)
  const agents=['Claude Code','Gemini']
  agents.forEach((name,i)=>{
    const y=ay+(p?53:61)+i*(p?43:48)
    dot(right+21,y+8,10,i?blue:coral)
    text(right+43,y+1,144,name,18,white)
    text(right+rw-141,y+2,120,i?'Report ready':'Building',18,i?blue:coral,'right')
    hit(right,y-8,rw,p?42:46,'go:'+(i?'research':'claude'))
  })
  const dy=ay+ah-64
  box(right+14,dy,rw-28,50,'#33373d',14)
  text(right+30,dy+13,rw-80,'Decision needed',18,lime,'left','!review')
  text(right+30,dy+13,rw-80,'{check}  Decision saved',18,lime,'left','review')
  text(right+rw-64,dy+13,30,'{arrow}',18,lime,'right')
  hit(right+14,dy,rw-28,50,'go:decision')

  function detail(name,title,category,heading,lines,accent,button,target) {
    page(name,ink)
    header(title)
    const y=p?124:78
    box(20,y,w-40,284,panel,22)
    tag(44,y+24,w-88,category,accent)
    text(44,y+62,w-88,heading,24,white)
    lines.forEach((s,i)=>text(44,y+119+i*40,w-88,s,18,mute))
    const by=y+298
    box(20,by,w-40,62,accent,18)
    if (button) text(20,by+18,w-40,button,20,ink,'center')
    hit(20,by,w-40,62,target)
    return by
  }
  detail('meeting','Meeting brief','11:00 - 11:30   /   PRODUCT','Product strategy',
    ['Decide how to onboard new teams.','Review the signup experiment.','Agree who owns the next release.'],
    violet,'Read Gemini research   {arrow}','go:research')
  detail('research','Gemini','RESEARCH   /   SAMPLE REPORT','Team onboarding',
    ['Three competitors invite teammates','during setup. Try a short invitation','step before the first project.'],
    blue,'Review decision   {arrow}','go:decision')
  detail('claude','Claude Code','ENGINEERING   /   SAMPLE SESSION','Building the landing page',
    ['Updating the signup form.','Next up is the mobile layout.','No input needed right now.'],
    coral,'Back to dashboard','go:home')
  const by=detail('decision','Decision','PRODUCT   /   SIMULATION','Investigate team invites?',
    ['Should the next experiment include','an invitation step during signup?','This choice stays in the preview.'],
    lime,'','toggle:review')
  text(20,by+18,w-40,'Save for review',20,ink,'center','!review')
  text(20,by+18,w-40,'{check}  Saved for review   /   Undo',20,ink,'center','review')
}
