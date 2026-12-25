module.exports = ({w,h,portrait:p,page,box,text,hit,line}) => {
  const paper='#f7efdc', ink='#27231f', orange='#ed5628'
  page('home',paper)
  const top=p?86:42, cx=p?240:588, cy=p?500:240
  text(36,top,w-72,'{date}',20,ink)
  text(36,top+56,w-72,'{clock}',48,ink)
  text(36,top+148,w-72,'One thing.',40,ink)
  text(36,top+204,w-72,'Finish the launch brief.',24,ink)
  box(cx-140,cy-140,280,280,orange,140)
  text(cx-120,cy-48,240,'{timer}',48,paper,'center')
  text(cx-120,cy+26,240,'{play}',24,paper,'center')
  hit(cx-140,cy-140,280,280,'timer')
  line([[36,h-82],[w-36,h-82]],ink,2)
  text(36,h-56,200,'FOCUS   /   01',18,ink)
  text(w-206,h-56,170,'{reset}   Reset',18,ink,'right')
  hit(w-206,h-75,180,68,'reset')
}
