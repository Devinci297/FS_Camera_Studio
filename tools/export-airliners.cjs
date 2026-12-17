/* Generate portable Camera Studio JSONs. Requires only Node and the checked-in
 * real aircraft data. No simulator, profile storage, or aircraft scan is used. */
const fs=require('node:fs'),path=require('node:path');
const fleet=require('../ui/airliners.js'),plan=require('../ui/camera-plan.js'),math=require('../ui/math.js');
function profile(e){
  return {
    schemaVersion:4,profileId:math.uuid(),name:e.name,
    aircraftMatch:{strategy:'none',modelKey:null,variantKey:null,displayName:e.name,confirmed:false},
    calibration:{frameContract:'FRD-camera-to-anchor-xyzw-v1',
      anchor:{kind:'sdkPilotEyepoint',seedDefinitionName:null,correctionMetersFRD:[0,0,0],correctionRotationXYZW:[0,0,0,1]},
      adapterContract:'pending-qualification',simulatorBuild:null},
    requiredSchemaFeatures:[],sequences:[],
    ...plan.encode(plan.plan(fleet.model(e))),
  };
}
if(require.main===module){
  const dir=path.resolve(process.argv[2]||'build/airliner-profiles');
  fs.mkdirSync(dir,{recursive:true});
  const table=['Key,Aircraft,Length m,Span m,Dimension source,Cockpit to main gear m,Pilot lateral offset m,Cabin width m,Views,File'];
  let count=0;
  for(const e of fleet.entries){
    const p=profile(e),file=e.id+' - '+e.name.replace(/[^A-Za-z0-9 -]/g,'-')+'.json';
    fs.writeFileSync(path.join(dir,file),JSON.stringify(p,null,2)+'\n');
    count+=p.cameras.length;
    table.push([e.id,e.name,e.length,e.span,e.source,e.gear||'',e.eye||'',e.width||'',p.cameras.length,file].join(','));
  }
  fs.writeFileSync(path.join(dir,'Fleet.csv'),table.join('\r\n')+'\r\n');
  fs.copyFileSync(path.join(__dirname,'../doc/airliner-profiles.md'),path.join(dir,'README.md'));
  console.log(fleet.entries.length+' airliner profiles · '+count+' views');
}
module.exports={profile};
