const assert=require('node:assert/strict');
const {entries,byId,detect,model}=require('../airliners.js');
const {profile}=require('../../tools/export-airliners.cjs');
const M=require('../math.js');
assert.equal(entries.length,byId.size);
assert.ok(entries.length>=171);
for(const e of entries){
  for(const key of [e.name,...e.aliases])assert.equal(detect({modelKey:key}),e,key);
  const m=model(e),p=profile(e);
  assert.ok(m.span>=10&&m.span<81&&m.length>=9&&m.length<80,e.name);
  assert.ok(e.gear>=0&&e.gear<m.length*.7,e.id);
  assert.equal(m.cockpit.length,0);
  assert.equal(m.radius,0);
  assert.equal(p.aircraftMatch.strategy,'none');
  assert.equal(p.cameras.length,18+(e.eye?3:0)+(e.width&&e.gear?4:0));
  assert.equal(p.categories.flatMap(g=>g.cameraIds).length,p.cameras.length);
  assert.equal(new Set(p.cameras.map(c=>c.viewId)).size,p.cameras.length);
  for(const c of p.cameras){
    const pos=c.positionMetersFRD;
    assert.ok(pos.every(Number.isFinite)&&c.orientationCameraToAnchorXYZW.every(Number.isFinite));
    if(c.mode==='aircraftExterior'){
      const ray=M.rotateVector(c.orientationCameraToAnchorXYZW,[1,0,0]);
      assert.ok(ray.every((v,i)=>Math.abs(v+pos[i]/Math.hypot(...pos))<1e-6),e.name+' '+c.name);
      if(c.name.includes('wingtip'))assert.ok(Math.abs(pos[1])>m.span/2);
    }
    if(c.name==='First officer')assert.equal(pos[1],e.eye*2);
    if(c.name.includes(' of wing')){
      assert.ok(Math.abs(pos[1]-e.eye)<e.width/2);
      assert.ok(pos[0]<0&&pos[0]>-e.length*.8);
      assert.equal(-pos[0]>e.gear,c.name.includes('aft'));
    }
  }
}
for(const [modelKey,id] of Object.entries({
  'PMDG 737-800':'B738','Boeing 737 MAX 8':'B38M','FlyByWire_A320_neo':'A20N','Fenix A320':'A320',
  'ToLissA346_V1p1p3':'A346','inibuilds-a380':'A388','PMDG 777-300ER':'B77W','A321XLR':'A21N',
  'Laminar Research Boeing 737-800':'B738','FlightFactor777_200ER':'B772','Embraer E195-E2':'E295',
  'ATR 72-600':'AT76','Sikorsky S-76':null,'unknown':null,'Cessna 172':null
}))assert.equal(detect({modelKey}),id?byId.get(id):null,modelKey);
assert.equal(detect({modelKey:'a350',variantKey:'presets/inibuilds/a350-1000_default_cabin/config'}).id,'A35K');
assert.equal(byId.get('A359').length,66.8);
assert.equal(byId.get('A35K').length,73.78);
assert.equal(byId.get('B738').eye,.51);
assert.equal(byId.get('A20N').eye,.53);
// The SDK datum for this variant is under the aircraft. Keep the corrected
// camera set specific to this package and preserve the generic fleet export.
const {plan,encode}=require('../camera-plan.js');
const aircraft={modelKey:'inibuilds-a380',variantKey:'presets/inibuilds/a380-800_rr_basic/config'};
const a380=detect(aircraft);
const fitted=encode(plan(model(a380,aircraft)));
assert.equal(fitted.cameras.length,57);
assert.equal(new Set(fitted.cameras.map(c=>c.viewId)).size,57);
assert.ok(fitted.cameras.every(c=>c.favorite));
assert.deepEqual(fitted.cameras[0].positionMetersFRD,[8.470916,.021189,-5.840405]);
assert.equal(fitted.cameras[8].name,'Overhead overview');
assert.equal(fitted.cameras[16].name,'First officer');
for(const [group,count] of Object.entries({'Main deck':10,'Upper deck':8,Overhead:5,Pedestal:5,FMS:4})){
  const ids=fitted.categories.find(g=>g.name===group).cameraIds;
  assert.equal(ids.length,count);
  assert.ok(ids.every(id=>fitted.cameras.find(c=>c.id===id).mode==='aircraftCockpit'));
}
for(const other of [undefined,{...aircraft,variantKey:''},{...aircraft,modelKey:'different-a380'}]){
  const portable=plan(model(a380,other));
  assert.equal(portable.length,25);
  assert.deepEqual(portable[0].position,[0,0,0]);
}
console.log('Fleet identities, reference dimensions, camera geometry and export checks passed.');
