const assert=require('node:assert/strict');
const records=require('../../assets/airliners/installed-calibrations.json');
const {build,makeViews}=require('../../tools/installed-airliners.cjs');
const {targets,portableTargets,envelope}=require('../../tools/build-view-targets.cjs');
const {axis,panes}=require('../../tools/airframe-references.cjs');
const {crc32}=require('node:zlib');
const {profile}=require('../../tools/export-airliners.cjs');
function checkReferences(r,p,data){
  const before=JSON.stringify(p);
  const e=envelope(r,p,data);
  assert.equal(JSON.stringify(p),before);
  assert.equal(e.body,JSON.stringify(data));
  assert.equal(e.crc,crc32(Buffer.from(e.body)));
  assert.ok(Buffer.byteLength(JSON.stringify(e))<128*1024);
  const plan=e.airframe?JSON.parse(e.airframe):{views:{}};
  if(e.airframe){
    assert.equal(e.airframeCrc,crc32(Buffer.from(e.airframe)));
    assert.equal(plan.baseline,e.crc);
  }
  for(const t of data.targets){
    const v=plan.views[t.id];
    if(t.measured||r.adjust?.[t.name]){
      assert.equal(v,undefined);
      continue;
    }
    assert.ok(v,r.id+' '+t.name);
    assert.ok(Math.hypot(...v.d)<=.85);
    assert.ok(Math.hypot(v.h-t.h,v.p-t.p)<=30);
    assert.equal(v.fov,p.cameras.find(c=>c.id===t.id).projection.value);
    const lens=t.position.map((x,i)=>x+v.d[i]),ray=axis(v.h,v.p);
    if(t.window){
      assert.ok(Math.abs(v.h-t.h)<.000001);
      assert.ok(Math.abs(v.p-t.p)<.000001);
      const distance=v.gap/Math.abs(ray[1]);
      assert.ok(distance>0&&distance<.8);
      const station=p.cameras[0].positionMetersFRD[0]-lens[0]-distance*ray[0];
      assert.ok(Math.abs(station-v.station)<.00001);
      assert.ok(Math.abs(lens[2]+distance*ray[2]-t.position[2])<.00001);
      if(v.source==='elevation')assert.ok(panes[r.type||r.id].some(x=>Math.abs(x-station)<.00001));
      if(r.type==='A310')assert.equal(v.source,'elevation');
    }else if(v.focus){
      const diff=v.focus.map((x,i)=>x-lens[i]);
      const depth=Math.hypot(...diff);
      assert.ok(depth>.20&&depth<1.65);
      assert.ok(diff.every((x,i)=>Math.abs(x-depth*ray[i])<.00001));
    }else{
      assert.equal(v.source,'framing');
      assert.ok(v.d.every((x,i)=>Math.abs(x-Math.hypot(...v.d)*ray[i])<.00001));
    }
  }
}
for(const entry of require('../airliners.js').entries){
  const p=profile(entry),data=portableTargets(entry,p);
  checkReferences(entry,p,data);
  assert.equal(data.profile,p.profileId);
  assert.ok(Number.isFinite(data.left));
  assert.equal(data.targets.filter(t=>!t.window).length,4);
  for(const t of data.targets){
    assert.deepEqual(t.position,p.cameras.find(c=>c.id===t.id).positionMetersFRD);
    assert.ok(t.point.every(Number.isFinite));
    assert.ok(!t.measured);
  }
}
const paths=new Set(),titles=new Set();
assert.equal(records.length,new Set(records.map(r=>r.id)).size);
for(const record of records){
  const m=record.aircraftMatch,views=makeViews(record),p=build(record);
  const baseline=JSON.stringify(p);
  const data=targets(record,p);
  checkReferences(record,p,data);
  assert.equal(JSON.stringify(p),baseline);
  assert.equal(data.stream,!!m.titles);
  assert.equal(data.targets.length,views.filter(v=>!v.exterior&&v.group!=='Cockpit').length);
  assert.equal(data.targets.filter(t=>t.window).length,record.design==='ini380'?18:record.windows.length);
  for(const t of data.targets){
    const c=p.cameras.find(c=>c.id===t.id);
    assert.deepEqual(c.positionMetersFRD,t.position);
    const [x,y,z,w]=c.orientationCameraToAnchorXYZW;
    const dir=[1-2*(y*y+z*z),2*(x*y+w*z),2*(x*z-w*y)];
    const offset=t.point.map((v,i)=>v-t.position[i]);
    const distance=Math.hypot(...offset);
    assert.ok(distance>.04&&distance<2);
    assert.ok(dir.every((v,i)=>Math.abs(v-offset[i]/distance)<.0001),record.id+' '+t.name);
    if(t.window)assert.equal(Math.sign(dir[1]),t.name.startsWith('Left')?-1:1);
  }
  if(m.titles){
    assert.equal(record.sim,'MSFS');
    assert.equal(p.calibration.nativePilotOrigin,true);
    assert.equal(m.strategy,'none');
    assert.deepEqual(views[0].position,[0,0,0]);
    for(const title of m.titles){
      assert.ok(title&&!titles.has(title),title);
      titles.add(title);
    }
  }else{
    const key=[record.sim,m.modelKey,m.variantKey].join('/');
    assert.ok(m.modelKey&&!paths.has(key),key);
    paths.add(key);
    assert.equal(m.strategy,'aircraftPath');
    assert.ok(!p.calibration.nativePilotOrigin);
    if(record.sim==='XP')assert.match(m.variantKey,/\.acf$/);
    else {
      assert.deepEqual(p.calibration.factoryPilotFRD,p.cameras[0].positionMetersFRD);
      assert.notEqual(p.calibration.factoryPilotFRD,p.cameras[0].positionMetersFRD);
    }
  }
  assert.equal(p.defaultCameraId,p.cameras[0].id);
  assert.equal(p.cameras[0].name,'Pilot');
  assert.equal(p.cameras.length,views.length);
  assert.ok(views.length>=49,record.id);
  for(const group of ['Cockpit','Instruments','Pedestal','Overhead','Exterior','Wing cameras'])
    assert.ok(views.some(v=>v.group===group),record.id+' '+group);
  for(const [i,c] of p.cameras.entries()){
    assert.equal(c.viewId,i+1);
    assert.ok(c.favorite);
    assert.equal(c.mode,views[i].exterior?'aircraftExterior':'aircraftCockpit');
    assert.ok(Math.abs(Math.hypot(...c.orientationCameraToAnchorXYZW)-1)<1e-6);
    assert.ok(c.projection.value>0&&c.projection.value<Math.PI);
    assert.ok(p.categories.find(g=>g.id===c.categoryId).cameraIds.includes(c.id));
  }
  for(const [name,left,,,heading,,,score] of record.windows){
    assert.ok(name.startsWith('Left')?left>0&&heading<0:left<0&&heading>0,name);
    if(!m.titles)assert.equal(score,9,record.id+' '+name);
  }
  if(record.id.startsWith('fnx-')){
    assert.equal(views.length,61);
    assert.equal(record.windows.length,12);
    for(const name of ['First officer','Captain MCDU','FO MCDU','Autopilot FCU','Aft overhead','Thrust levers','Aft pedestal'])
      assert.ok(views.some(c=>c.name===name),name);
    assert.deepEqual(views[0].position,[-2.450041,-.045291,-.675325]);
  }
  if(record.design==='ini380')assert.equal(views.filter(v=>v.group.endsWith('deck')).length,18);
  if(/No_Cabin|md-11f|p2f/.test(record.id))assert.equal(record.windows.length,0);
}
assert.ok(paths.size>=41&&titles.size>=47);
console.log('Verified',paths.size,'aircraft paths and',titles.size,'streamed titles.');
