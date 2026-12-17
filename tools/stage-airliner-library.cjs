/* Stage a clean fleet in a NEW directory using an archived Camera Studio store.
 * This never opens an installed library for writing. Node 22.2+ (zlib.crc32).
 * Usage: node tools/stage-airliner-library.cjs <backup-dir> <export-dir> <new-dir> */
const fs=require('node:fs'),path=require('node:path'),{crc32}=require('node:zlib');
const assert=require('node:assert/strict');
const {entries,rank}=require('../ui/airliners.js');
const [backup,source,output]=process.argv.slice(2);
const crc=s=>crc32(Buffer.from(s)).toString(16).padStart(8,'0');
const format='fs-camera-studio-store';
function readSlot(file){
  const raw=fs.readFileSync(file,'utf8'),env=JSON.parse(raw);
  assert.equal(env.format,format);assert.equal(env.version,1);
  const marker=',"payload":';
  assert.ok(raw.includes(marker)&&raw.endsWith('}'));
  assert.equal(env.crc,crc(raw.slice(raw.indexOf(marker)+marker.length,-1)));
  assert.ok(Number.isSafeInteger(env.payload.txn)&&env.payload.txn>0);
  return env.payload;
}
const slots=['a','b'].map(letter=>readSlot(path.join(backup,'fscs-store-'+letter+'.json')));
const old=slots.sort((a,b)=>b.txn-a.txn)[0];
const files=fs.readdirSync(source).filter(f=>f.endsWith('.json'));
const types={},aliases={},ids=new Map();
const profiles=entries.map(e=>{
  const name=files.find(f=>f.startsWith(e.id+' - '));
  const current=JSON.parse(fs.readFileSync(path.join(source,name),'utf8'));
  assert.equal(current.name,e.name);
  assert.equal(current.aircraftMatch.strategy,'none');
  const id=current.profileId;
  assert.ok(!types[id]);
  types[id]=e.id;ids.set(e.id,id);
  for(const alias of e.aliases){
    assert.ok(!Object.hasOwn(aliases,alias),'Duplicate alias '+alias);
    aliases[alias]=[id,rank(alias)];
  }
  current.revision=1;
  return {current,backups:[]};
});
const last=old.profiles.find(r=>r.current.profileId===old.navigation.lastProfileId);
const match=last?.current.aircraftMatch;
const suggested=require('../ui/airliners.js').detect({...match,title:match?.displayName});
const navigation={...old.navigation,lastCamera:{},lastByModel:{},lastProfileId:ids.get(suggested?.id||'A20N'),
  airlinerLibrary:{aliases,types}};
const settings=structuredClone(old.settings);
settings.host.airportAutoGenerate=false;
const payload={...old,miniFavoritesInitialized:true,profiles,settings,navigation,recentRequestIds:[]};
fs.mkdirSync(output);
for(const letter of ['a','b']){
  payload.txn++;
  const body=JSON.stringify(payload);
  const raw='{"format":"'+format+'","version":1,"crc":"'+crc(body)+'","payload":'+body+'}';
  assert.ok(Buffer.byteLength(raw)<24*1024*1024);
  const file=path.join(output,'fscs-store-'+letter+'.json');
  fs.writeFileSync(file,raw,{flag:'wx'});
  const verified=readSlot(file);
  assert.deepEqual(verified,payload);
  assert.deepEqual(verified.bindings,old.bindings);
  assert.deepEqual(verified.navigation.qualification,old.navigation.qualification);
}
console.log('Replaced '+old.profiles.length+' staged records with '+profiles.length+' editable profiles. Last type '+types[navigation.lastProfileId]+'.');
