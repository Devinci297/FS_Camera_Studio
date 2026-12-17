const assert=require('node:assert/strict'),fs=require('node:fs'),path=require('node:path');
const {plan,measure}=require('../camera-plan.js');
const {ini,cockpit}=require('../msfs-study.js');
const A=require('../aircraft-study.js');
const math=require('../math.js');

function check(model){
  const views=plan(model);
  assert.equal(views.filter(v=>v.exterior).length,7);
  for(const v of views){
    assert.ok(v.position.every(Number.isFinite));
    if(!v.exterior)continue;
    const delta=model.center.map((x,i)=>x-v.position[i]);
    const forward=math.rotateVector(math.quatFromHpb(v.heading,v.pitch,0),[1,0,0]);
    assert.ok(forward.every((x,i)=>Math.abs(x-delta[i]/Math.hypot(...delta))<1e-6));
    assert.ok(Math.hypot(...delta)>model.radius);
  }
  return views;
}
const fallback=measure({modelKey:'unknown',geometry:{spanMeters:NaN,radiusMeters:-1}});
assert.equal(fallback.spanKnown,false);assert.equal(fallback.lengthKnown,false);
check(fallback);
assert.throws(()=>plan({...fallback,span:0}));
const wide=measure({modelKey:'unknown',geometry:{spanMeters:60,radiusMeters:40,eyeRightMeters:-.55}});
const views=check(wide);
assert.ok(views.find(v=>v.name==='Center panel').heading>0);
assert.ok(views.find(v=>v.name==='Chase').position[0]<-70);
const config=ini(`[CAMERADEFINITION.0]
Title="Radio stack"
Category=Cockpit
SubCategory=Instrument
InitialXyz=.2, -.12, .31
InitialPbh=30,0,18
[CAMERADEFINITION.1]
Category=Aircraft
SubCategory=Pilot
InitialXyz=1,2,3
InitialPbh=0,0,0
[CAMERADEFINITION.2]
Category=Cockpit
SubCategory=Pilot
InitialXyz=1,2,9999
InitialPbh=0,0,0`);
assert.deepEqual(cockpit(config),[{name:'Radio stack',position:[.31,.2,.12],heading:18,pitch:-30,instrument:true}]);
const catalog={'test|variant':{lengthMeters:28,spanMeters:33,cockpit:cockpit(config),landmarks:[{name:'Nose',point:[16,0,1]},{name:'Tail',point:[-12,0,1]}]}};
const study=measure({modelKey:'Test',variantKey:'Variant'},catalog);
assert.deepEqual(study.center,[2,0,1]);assert.equal(check(study).length,17);
assert.equal(measure({modelKey:'Test'},catalog).lengthKnown,false);
for(const filename of process.argv.slice(2)){
  const acfProperties=A.parseAcf(fs.readFileSync(filename,'utf8'));
  const model=measure({modelKey:'aircraft',geometry:{acfProperties}});
  check(model);
  console.log(path.basename(filename),model.source,model.length.toFixed(1),model.span.toFixed(1),model.eye.toFixed(2));
}
console.log('Aircraft view scaling, aim, offsets, presets and fallback checks passed.');
