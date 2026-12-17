// Build immutable target lists from the original installed profile export.
// UUIDs tie each target to one camera even after renaming or reordering.
const fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const {crc32}=require('node:zlib');
const records=require('../assets/airliners/installed-calibrations.json');
const depths=require('../assets/airliners/view-depths.json');
const {makeViews}=require('./installed-airliners.cjs');
const {references}=require('./airframe-references.cjs');
const fleet=require('../ui/airliners.js'),plan=require('../ui/camera-plan.js');
const round=n=>Number(n.toFixed(6));
const cabin=new Set(['Cabin windows','Main deck','Upper deck']);
function targets(record,profile,views=makeViews(record)){
  const stream=!!record.aircraftMatch.titles;
  const cameras=profile.cameras;
  const data={profile:profile.profileId,stream,eye:[record.eye[2],-record.eye[0],-record.eye[1]],left:record.pilot[0],targets:[]};
  assert.equal(profile.name,record.name);
  for(const [index,v] of views.entries()){
    if(v.group==='Cockpit'||v.group==='Flight deck'||v.exterior)continue;
    const c=cameras.find(c=>c.viewId===index+1);
    assert.ok(c&&c.mode==='aircraftCockpit'&&v.name===c.name);
    assert.ok(c.positionMetersFRD.every((x,i)=>Math.abs(x-v.position[i])<.00001));
    const window=cabin.has(v.group);
    const hit=depths[record.id]?.[c.viewId];
    const pane=record.windows.find(w=>w[0]===v.name);
    const measured=!!(hit>=.1&&hit<1.6)||!!(window&&pane?.[7]===9);
    const h=v.heading*Math.PI/180,p=v.pitch*Math.PI/180;
    const axis=[Math.cos(h)*Math.cos(p),Math.sin(h)*Math.cos(p),-Math.sin(p)];
    let depth=hit;
    if(window&&!hit){
      // Each ray passes through its own glazing plane, with a shorter standoff
      // on Concorde and the 2707. The final column records the pane ray checks.
      const gap=record.type==='CONC'||record.type==='B273'?.075:
        record.id==='fbw'?.185:record.sim==='MSFS'&&!stream&&!record.id.startsWith('fnx-')?.235:.20;
      depth=gap/Math.max(.5,Math.abs(axis[1]));
    }
    if(!measured&&!window)depth=/keyboard|radio|thrust/i.test(v.name)?.54:/overhead|pedestal/i.test(v.name)?.72:.68;
    assert.ok(depth>0&&depth<2);
    const point=v.position.map((x,i)=>round(x+axis[i]*depth));
    data.targets.push({id:c.id,name:v.name,window,measured,position:v.position,point,h:v.heading,p:v.pitch});
  }
  assert.equal(new Set(data.targets.map(t=>t.id)).size,data.targets.length);
  return data;
}
// A type may be flown through different packages. Its targets use the
// original pilot-relative plan, never a user's edited working profile.
function portableTargets(entry,profile){
  return targets({id:'type-'+entry.id,name:entry.name,type:entry.id,eye:[0,0,0],
    pilot:[entry.eye,0,0],aircraftMatch:{titles:[]},windows:[]},profile,plan.plan(fleet.model(entry)));
}
function envelope(record,profile,data){
  const body=JSON.stringify(data),crc=crc32(Buffer.from(body));
  const views=references(record,data,profile);
  if(!Object.keys(views).length)return {body,crc};
  const airframe=JSON.stringify({schema:1,baseline:crc,views});
  return {body,crc,airframe,airframeCrc:crc32(Buffer.from(airframe))};
}
if(require.main===module){
  const [, ,source='build/studio/Installed Airliner Profiles',out='build/view-targets',portable]=process.argv;
  let count=0,measured=0,windows=0,profiles=0;
  function write(sim,record,profile,data){
    profiles++;
    const dir=path.join(out,sim);
    fs.mkdirSync(dir,{recursive:true});
    fs.writeFileSync(path.join(dir,'fscs-targets-v1-'+data.profile+'.json'),JSON.stringify(envelope(record,profile,data)));
    count+=data.targets.length;
    measured+=data.targets.filter(t=>t.measured).length;
    windows+=data.targets.filter(t=>t.window).length;
  }
  for(const r of records){
    const file=path.join(source,r.sim,r.name+'.json');
    const profile=JSON.parse(fs.readFileSync(file,'utf8'));
    write(r.sim,r,profile,targets(r,profile));
  }
  if(portable){
    const files=fs.readdirSync(portable);
    for(const e of fleet.entries){
      const file=files.find(f=>f.startsWith(e.id+' - ')&&f.endsWith('.json'));
      assert.ok(file,e.id);
      const profile=JSON.parse(fs.readFileSync(path.join(portable,file),'utf8'));
      write('Shared',e,profile,portableTargets(e,profile));
    }
  }
  console.log({profiles,count,windows,measured});
}
module.exports={targets,portableTargets,envelope};

