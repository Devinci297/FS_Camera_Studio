// Build a reproducible factory library without touching any simulator files.
// Only a release host supplies the library. Local profile stores always win.
const fs=require('node:fs'),path=require('node:path'),crypto=require('node:crypto');
const {entries,rank}=require('../ui/airliners.js');
const {profile}=require('./export-airliners.cjs');
const {build}=require('./installed-airliners.cjs');
const records=require('../assets/airliners/installed-calibrations.json');
const {targets,portableTargets,envelope}=require('./build-view-targets.cjs');
const [sim,output,fixtures]=process.argv.slice(2);
if(!['MSFS','XP'].includes(sim)||!output)throw Error('Expected MSFS or XP and header path');
const profiles=[],types={},aliases={},table={};
function stable(doc,key){
  const ids=new Map();
  return JSON.parse(JSON.stringify(doc).replace(/[0-9a-f]{8}-(?:[0-9a-f]{4}-){3}[0-9a-f]{12}/gi,id=>{
    if(!ids.has(id)){
      const x=crypto.createHash('sha256').update('Camera Studio/'+key+'/'+ids.size).digest('hex');
      ids.set(id,[x.slice(0,8),x.slice(8,12),'4'+x.slice(13,16),'a'+x.slice(17,20),x.slice(20,32)].join('-'));
    }
    return ids.get(id);
  }));
}
for(const r of entries){
  const p=stable(profile(r),'fleet/'+r.id);
  profiles.push(p);
  types[p.profileId]=r.id;
  for(const alias of r.aliases)aliases[alias]=[p.profileId,rank(alias)];
  table['fscs-targets-v1-'+p.profileId+'.json']=envelope(r,p,portableTargets(r,p));
}
for(const r of records.filter(r=>r.sim===sim)){
  const p=stable(build(r),sim+'/'+r.id);
  profiles.push(p);
  table['fscs-targets-v1-'+p.profileId+'.json']=envelope(r,p,targets(r,p));
}
table['fscs-factory-v1.json']={profiles,library:{types,aliases}};
const parts=['#pragma once','#include <optional>','#include <string>',
  'inline std::optional<std::string> factoryAsset(const std::string& name) {'];
if(fixtures)fs.mkdirSync(fixtures,{recursive:true});
for(const [name,obj] of Object.entries(table)){
  const bytes=JSON.stringify(obj);
  if(fixtures)fs.writeFileSync(path.join(fixtures,name),bytes);
  if(Buffer.byteLength(bytes)>12*1024*1024)throw Error('Factory data too large');
  parts.push('if(name=="\\\\work\\\\'+name+'"){','static const char* const blocks[]={');
  for(const part of bytes.match(/.{1,7500}/gu))parts.push(JSON.stringify(part)+',');
  parts.push('}; std::string s; s.reserve('+Buffer.byteLength(bytes)+'); for(auto p:blocks)s+=p; return s; }');
}
parts.push('return std::nullopt;','}');
fs.mkdirSync(path.dirname(output),{recursive:true});
fs.writeFileSync(output,parts.join('\n')+'\n');
console.log(sim,profiles.length,'factory profiles');

