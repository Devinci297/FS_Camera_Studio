// Drawing measurements and units are documented in doc/airliner-profiles.md.
// FRD metres, in the unedited profile frame. Never use a working draft as input.
const fleet=require('../ui/airliners.js');
const rad=Math.PI/180;
const round=x=>+x.toFixed(6);
const clamp=(x,low,high)=>Math.max(low,Math.min(high,x));
const add=(a,b)=>a.map((x,i)=>x+b[i]);
const sub=(a,b)=>a.map((x,i)=>x-b[i]);
const mul=(a,k)=>a.map(x=>x*k);
function axis(h,p){
  return [Math.cos(h*rad)*Math.cos(p*rad),Math.sin(h*rad)*Math.cos(p*rad),-Math.sin(p*rad)];
}
// Side elevations. Interpolate only within a visible run, never across
// doors, plugged bays or wing occlusions. Each triple is first, last, count.
function stations(nose,scale,eye,runs){
  return runs.flatMap(([a,b=a,count=1])=>Array.from({length:count},(_,i)=>
    (a+(b-a)*i/Math.max(1,count-1)-nose)*scale-eye));
}
const panes={
  A310:stations(38,21.88/953,2.40,[
    [351,605,12],[651,766,6],[835,1065,11],[1088,1295,10],[1317,1454,7],[1566]]),
  A20N:stations(174,37.57/(1412-174),2.41,[
    [378,395,2],[430,626,12],[699,840,9],[911,1016,7],[1033,1085,4]]),
  A21N:stations(87,44.51/(1538-87),2.41,[
    [290,499,13],[568,672,7],[698],[723],[745,866,8],[955,1214,16]]),
  A333:stations(79,63.67/(1408-79),2.40,[
    [229,418,18],[473,783,29],[806],[906,1119,20]]),
  A332:stations(136,59/(1339-136),2.40,[
    [284,405,12],[460],[482,537,6],[559,767,20],[888,1052,16]]),
  B38M:stations(86,39.12/(1242-86),2.49,[
    [268,472,14],[505],[537,566,3],[628,754,9],[834,971,10]]),
  B78X:stations(85,67.48/(1688-85),5.41-2.64,[
    [281,397,9],[426,556,10],[628,902,20],[1062,1222,12],[1251,1356,8]])
};
function windowLens(t,model){
  const {type,center,width,origin}=model;
  const ray=axis(t.h,t.p),side=Math.sign(ray[1]);
  const y=side*(t.position[1]-center);
  if(y<.4 || Math.abs(ray[1])<.55)return;
  // Keep the specified cabin clearance on a narrower upper deck or a
  // bespoke installation with no published inside width.
  const gap=width && Math.abs(width/2-y-.20)<.10 ? width/2-y : Math.abs(t.point[1]-t.position[1]);
  const offset=gap/Math.abs(ray[1]);
  const aft=origin[0]-t.position[0];
  const projected=aft-offset*ray[0];
  const row=panes[type]?.reduce((a,b)=>Math.abs(b-projected)<Math.abs(a-projected)?b:a);
  const drawn=row!=null && Math.abs(row-projected)<.78;
  // Otherwise use the original seat station as the intended glass centre.
  // Compensate for pitch as well, so the ray passes the sill at eye height.
  const station=drawn?row:aft;
  return {position:[origin[0]-station-offset*ray[0],t.position[1],t.position[2]-offset*ray[2]],
    h:t.h,p:t.p,station:round(station),gap:round(gap),source:drawn?'elevation':'section'};
}
// Airbus A310 flight deck briefing pp. 23–26, 128 and static visibility
// drawing. Map the drawing onto estimated mounting planes, not onto another
// aircraft's cockpit. These are aiming points, not surveyed XYZ positions.
function a310(t,model){
  const n=t.name,side=/^(Left|Captain|Flight instruments)/.test(n)?-1:1;
  const eye=.53,depth=.79,face=.127/47;
  const front=(x,y)=>[depth,eye+(x-446)*face,depth*Math.tan((19+20/60)*rad)+(y-206)*face];
  const consolePoint=(x,y)=>[.601-(y-105)*.38/190,eye+x,.754+clamp((y-105)*.00045,0,.07)];
  const ov=(column,row)=>[.435-(542-row)*(.145*5/363),eye+column*.145,-.435];
  let target;
  if(/primary display/.test(n))target=front(446+side*191,240);
  else if(/PFD & ND|Flight instruments/.test(n))target=front(446+side*191,270);
  else if(/Engine panel|Center panel/.test(n))target=front(446,n.endsWith('upper')?245:n.endsWith('lower')?311:278);
  else if(/side panel/.test(n))target=[.27,eye+side*eye*(446-130)/185,.35];
  else if(/keyboard/.test(n))target=consolePoint(side*.19,160);
  else if(/MCDU/.test(n))target=consolePoint(side*.19,105);
  else if(/radio/.test(n))target=consolePoint(side*.155,403);
  else if(/Thrust/.test(n))target=consolePoint(0,276);
  else if(/pedestal|Lower console/i.test(n))target=consolePoint(0,n.startsWith('Aft')?470:308);
  else if(/overhead|Upper panel/i.test(n))target=ov(/Left|Right/.test(n)?side*1.5:0,
    n.startsWith('Forward')?455:n.startsWith('Aft')?220:338);
  else if(/FCU/.test(n))target=front(446,178);
  else return;
  const focus=add(model.origin,target);
  const pos=t.position.slice();
  if(!model.shared){
    // Maintain a square-on sight line for the overhead bays and CDU keys.
    if(/overhead|keyboard|pedestal|radio/i.test(n)){
      pos[1]=focus[1];
      pos[0]=focus[0]-Math.abs(focus[2]-pos[2])/Math.tan(Math.abs(t.p)*rad);
    }else if(/primary display|Engine panel/.test(n)){
      pos[0]+=.06;
      pos[1]=focus[1];
    }
  }else if(/Lower console|Upper panel/.test(n)){
    pos[1]=.46;
    pos[0]=focus[0]-.28;
  }else {
    pos[0]+=.055;
    if(n==='Center panel')pos[1]=.31;
  }
  const [f,r,d]=sub(focus,pos);
  return {position:pos,h:Math.atan2(r,f)/rad,p:-Math.atan2(d,Math.hypot(f,r))/rad,
    focus:focus.map(round),source:'layout'};
}

// Keep the original individual aim on installations with a custom panel.
// For generic centre-stack looks, place the lens part-way toward the
// centreline. Solve the new sightline to the same physical target.
function scaled(t,m){
  const {type,origin,entry,shared,panel}=m;
  const dir=axis(t.h,t.p);
  const eye=entry?.eye || m.left;
  const span=entry?.span || m.span;
  const scale=eye?clamp(eye/.53,.7,1.18):clamp(span/36,.68,1);
  const airbus=/^A(31[89]|32[01]|19N|2[01]N|33[23789])$/.test(type);
  const max=/^B3[789X]M$/.test(type),dreamliner=/^B78[89X]$/.test(type);
  const cutoff=airbus?20:max?15:dreamliner?21:0;
  const depth=panel?.[2] || (airbus?.79:clamp(.8*scale,.54,.92));
  const drop=cutoff ? depth*Math.tan(cutoff*rad)+(max?.18:.15) : .46*scale;
  const n=t.name;
  let position,focus;
  if(shared && eye){
    const center=/Center panel/.test(n);
    const main=center || n==='Flight instruments';
    const upper=n==='Upper panel';
    focus=main?[depth,center?eye:0,drop+(center?.08:0)]:
      [upper?.19*scale:.25*scale,eye,upper?-.45*scale:.76*scale];
    position=main?[.06*scale,center?.35*eye:0,.035*scale]:
      [-.07*scale,.73*eye,upper?.10*scale:.04*scale];
  }else if(cutoff && /primary display|PFD & ND|^(ECAM|EICAS|Engine panel) (upper|lower|overview)/.test(n) && m.stream){
    const lower=n.endsWith('lower');
    const side=n.startsWith('Captain')?-1:n.startsWith('FO')?1:0;
    focus=add(origin,[depth-(lower?.06:0),m.left+side*eye,drop+(lower?.18:n.endsWith('overview')?.08:0)]);
    position=add(t.position,mul(dir,.052*scale));
  }else if(cutoff && /overhead/i.test(n) && m.stream){
    // Keep the forward edge above the windscreen sightline. The panel
    // extends aft over the seated pilots. Width and length remain estimates.
    const up=airbus?(/^A33/.test(type)?25:30):max?18:25.4;
    const roof=Math.max(.41*scale,depth*Math.tan(up*rad)+.055);
    const row=n.startsWith('Forward')?.38:n.startsWith('Aft')?-.58:-.10;
    const column=n.startsWith('Left')?-.38:n.startsWith('Right')?.38:0;
    focus=add(origin,[row*eye,m.left+column*eye,-roof]);
    position=[focus[0]-(t.position[2]-focus[2])/Math.tan(t.p*rad),focus[1],t.position[2]];
  }else if(cutoff && /Autopilot/.test(n) && m.stream){
    const glare=depth-.18;
    focus=add(origin,[glare,m.left,glare*Math.tan(cutoff*rad)+.025]);
    position=add(t.position,mul(dir,.035*scale));
  }else{
    // No trustworthy individual panel layout. Use a conservative optical
    // push-in scaled to the available geometry, keeping the ray invariant.
    const detail=/display|upper|lower|keyboard|radio|controls|altimeter/i.test(n);
    const advance=Math.min(.075,depth*(detail?.084:.052),Math.hypot(...sub(t.point,t.position))*.11);
    return {position:add(t.position,mul(dir,advance)),h:t.h,p:t.p,source:'framing'};
  }
  const [x,y,z]=sub(focus,position);
  const h=Math.atan2(y,x)/rad,p=-Math.atan2(z,Math.hypot(x,y))/rad;
  if(Math.hypot(h-t.h,p-t.p)>29)return {position:add(t.position,mul(dir,.05*scale)),h:t.h,p:t.p,source:'framing'};
  return {position,h,p,focus:focus.map(round),source:'scaled'};
}
function references(record,data,profile){
  const shared=!record.type,type=record.type||record.id;
  const entry=fleet.byId.get(type);
  const origin=profile.cameras.find(c=>c.name==='Pilot').positionMetersFRD;
  const model={type,origin,entry,shared,panel:record.panel,span:record.dimensions?.[1],
    width:type==='A310'?5.287:entry?.width,center:origin[1]+data.left,left:data.left,stream:data.stream};
  const views={};
  for(const t of data.targets){
    if(t.measured || record.adjust?.[t.name])continue;
    const result=t.window?windowLens(t,model):(type==='A310'?a310(t,model):null)||scaled(t,model);
    if(!result)continue;
    const {position,h,p,...meta}=result;
    const d=sub(position,t.position).map(round);
    const fov=profile.cameras.find(c=>c.id===t.id).projection.value;
    if(Math.hypot(...d)>.85 || Math.hypot(h-t.h,p-t.p)>30)continue;
    views[t.id]={d,h:round(h),p:round(p),fov,...meta};
  }
  return views;
}
module.exports={references,panes,axis};
