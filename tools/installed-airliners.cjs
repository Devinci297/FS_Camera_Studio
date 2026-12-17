/* Build editable, aircraft-bound profiles separately from the portable real-aircraft
 * library. Calibration values are for the package and frame named in each record.
 * Input contains numbers only, no aircraft artwork or aircraft configuration files. */
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const fleet=require('../ui/airliners.js'),plan=require('../ui/camera-plan.js');
const {profile}=require('./export-airliners.cjs');
const round=n=>Math.round(n*1e6)/1e6;
const deg=x=>x*180/Math.PI;
function makeViews(record){
  const {type,design,eye,pilot,windows=[],aircraftMatch}=record;
  const typeData=fleet.byId.get(type);
  assert(typeData||record.dimensions,'Missing geometry for '+type);
  const [length,span]=record.dimensions||[typeData.length,typeData.span];
  if(design==='ini380'){
    const model=fleet.model(typeData,{modelKey:'inibuilds-a380',variantKey:'presets/inibuilds/a380-800_rr_basic/config'});
    return plan.plan(model);
  }
  const [left,y,z]=pilot;
  const boeing=design==='777'||design==='737'||design==='boeing';
  const modern=design==='350'||design==='380';
  const classic=design==='classic';
  const compact=design==='regional';
  const size=compact ? .81 : 1;
  const narrow=design==='320',fnx=aircraftMatch.modelKey==='fnx_32x';
  const {panel=[.54,.47,.75],fms=[.19,.74,.52],tablet=[.99,.36,.37],radio=[.18,.78,.14]}=record;
  const [pfd,drop,dist]=panel;
  const views=[];
  // Physical axes here are left, up, forward. Convert once at export.
  function add(group,name,x,u,f,h,p,fov){
    views.push({group,name,position:[z+f-eye[2],eye[0]-x,eye[1]-y-u].map(round),heading:round(h),pitch:round(p),fov,exterior:false,favorite:true});
  }
  function aim(group,name,x,u,f,tx,tu,tf,fov){
    add(group,name,x,u,f,deg(Math.atan2(x-tx,tf-f)),deg(Math.atan2(tu-u,Math.hypot(tf-f,x-tx))),fov);
  }
  const center=record.center||[z+3.25-length*.5,0,1-y];
  function outside(name,bearing,elevation,range,fov=56,group='Exterior'){
    const a=bearing*Math.PI/180,b=elevation*Math.PI/180;
    const dir=[Math.cos(a)*Math.cos(b),Math.sin(a)*Math.cos(b),-Math.sin(b)];
    views.push({group,name,position:dir.map((v,i)=>round(v*range+center[i])),heading:bearing>0?bearing-180:bearing+180,pitch:-elevation,fov,exterior:true,favorite:true});
  }
  const fo=record.fo||-left;
  add('Cockpit','Pilot',left,0,0,0,record.pitch??-11,68);
  add('Cockpit','Approach',left,.045,.115*size,0,-5,51);
  add('Cockpit','Wide cockpit',left*.83,.012,-.07,13,-14,92);
  add('Cockpit','Left window',left,0,0,-83,-5,68);
  add('Cockpit','Right window',fo,0,0,83,-5,68);
  const instrument=classic?'Flight instruments':'PFD & ND';
  const centerName=record.centerName||(classic||compact||design==='737'?'Engine panel':boeing?'EICAS':'ECAM');
  const inst=(s,label)=>aim('Instruments',label+' '+instrument,s*pfd,-.065,.086,s*pfd,-drop,dist,40);
  inst(1,'Captain');
  aim('Instruments',centerName+' overview',0,-.03,-.04,0,-drop-.07,dist-.03,46);
  add('Pedestal','Pedestal overview',0,-.02,-.20*size,0,-72,59);
  const ov=record.ov||[-.23,-.26,68];
  add('Overhead','Overhead overview',0,ov[0],ov[1],0,ov[2],68);
  const r=Math.max(length,span);
  outside('Chase',180,10,r*1.54);outside('Front quarter',-35,12,r*1.65);
  outside('Nose',0,4,r*1.44);outside('Left profile',-90,5,r*1.39);
  outside('Right profile',90,5,r*1.39);outside('Rear quarter',145,16,r*1.6);outside('Top down',180,87,r*1.66);
  add('Cockpit','First officer',fo,0,0,0,record.pitch??-11,68);
  add('Cockpit','Center flight deck',0,.01,-.08,0,-16,87);
  add('Cockpit','Jumpseat',0,.085,-.92*size,0,-12,82);
  function windowView([name,x,up,front,h,p,fov]){
    add('Cabin windows',name,x,up-y,front-z,h,p,fov);
  }
  const chosen=['Left engine','Left aft','Right engine','Right aft'].map(n=>windows.find(w=>w[0]===n)).filter(Boolean);
  chosen.forEach(windowView);
  outside('Left wingtip',-103,6,span*.64,68,'Wing cameras');
  outside('Right wingtip',103,6,span*.64,68,'Wing cameras');
  inst(-1,'FO');
  const ap=record.ap||[drop*.37,dist-.18];
  aim('Instruments',boeing?'Autopilot MCP':classic||compact?'Autopilot':'Autopilot FCU',0,.012,-.065,0,-ap[0],ap[1],39);
  aim('Instruments',centerName+' upper',0,-.115,.09,0,-drop,dist,26);
  aim('Instruments',centerName+' lower',0,-.10,.08,0,-drop-.18,dist-.06,29);
  add('Overhead','Forward overhead',0,ov[0],ov[1]+(fnx ? .102 : .21),0,ov[2]-5,49);
  add('Overhead','Aft overhead',0,ov[0]+.035,ov[1]-(boeing ? .52 : .39),0,ov[2]+3,53);
  add('Pedestal','Thrust levers',0,-.045,narrow ? .047 : -.038,0,-63,40);
  add('Pedestal','Aft pedestal',0,-.08,narrow ? -.205 : -.42*size,0,-78,45);
  for(const s of [1,-1]){
    const role=s>0?'Captain':'FO',label=s>0?'Left':'Right';
    const [ex,ed,ef]=tablet;
    aim('Instruments',role+(record.efb?' EFB':' side panel'),s*left*.94,-.05,-.075,s*ex,-ed,ef,38);
    const [mx,md,mf]=fms;
    const group=classic?'Navigation':'FMS';
    aim(group,role+(classic?' navigation':modern?' FMC / MFD':narrow?' MCDU':compact?' navigation':' FMC'),s*mx,-.13,mf-(modern ? .40 : boeing ? .34 : .16),s*mx,-md,mf,32);
    aim(group,role+(classic||compact?' controls':' keyboard'),s*(modern ? .18 : mx),-.19,mf-.27,s*(modern ? .18 : mx),-md-.036,mf-(modern ? .20 : .125),30);
    aim('Pedestal',role+' radio',s*radio[0],-.205,radio[2]-.08,s*radio[0],-radio[1],radio[2],32);
    add('Overhead',label+' overhead',s*(fnx ? .145 : .194)*size,ov[0]+.05,ov[1]-.025,0,ov[2],47);
    aim('Instruments',role+' '+(classic?'altimeter':'primary display'),s*pfd,-.133,.151,s*pfd,-drop,dist,26);
    add('Cockpit',role+' forward quarter',s*left,0,0,-s*44,-7,67);
    outside(label+' wing',s*-68,8,span*.53,62,'Wing cameras');
    outside(label+' rear quarter',s*-143,9,r*1.21,62);
  }
  windows.filter(w=>!chosen.includes(w)).forEach(windowView);
  if(record.engineer){
    add('Engineer','Flight engineer',-.33,0,-1.03,91,-12,66);
    add('Engineer','Engineer upper panel',-.33,0,-1.03,91,18,54);
    add('Engineer','Engineer lower panel',-.33,0,-1.03,91,-42,54);
  }
  outside('Tail',180,17,r*.84,69);
  outside('Ramp',-38,2,r*.93,75);
  for(const [name,pose] of Object.entries(record.adjust||{})){
    const cam=views.find(c=>!c.exterior&&c.group!=='Cabin windows'&&c.name===name);
    assert.ok(cam,record.id+' unknown cockpit target '+name);
    const [f,r,d,heading,pitch,fov]=pose;
    Object.assign(cam,{position:[f,r,d],heading,pitch,fov:fov??cam.fov});
  }
  return views;
}
function build(record){
  const v=makeViews(record);
  const p=profile(fleet.byId.get(record.type)||fleet.byId.get('A320'));
  const result={...p,name:record.name,aircraftMatch:record.aircraftMatch,...plan.encode(v)};
  if(record.aircraftMatch.titles)result.calibration.nativePilotOrigin=true;
  else if(record.sim==='MSFS')result.calibration.factoryPilotFRD=v[0].position.slice();
  assert.ok(Buffer.byteLength(result.name)<=60);
  assert.ok(new Set(v.map(c=>c.group+'/'+c.name)).size===v.length);
  for(const c of v)assert.ok([...c.position,c.heading,c.pitch,c.fov].every(Number.isFinite),c.name);
  return result;
}
if(require.main===module){
 const [, ,source,dir]=process.argv;
 const records=JSON.parse(fs.readFileSync(source,'utf8'));
 for(const record of records){
    const dest=path.join(dir,record.sim);fs.mkdirSync(dest,{recursive:true});
    const p=build(record);
    fs.writeFileSync(path.join(dest,record.id+'.json'),JSON.stringify(p,null,2)+'\n');
 }
 console.log(records.length+' profiles built');
}
module.exports={build,makeViews};

