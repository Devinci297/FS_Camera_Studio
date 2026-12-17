// Generate new IDs for each replay. Reference angles are the three raw MSFS
// readback fields, preserved in their observed order (pitch, heading, roll).
const fs=require('node:fs'),path=require('node:path');
const {build}=require('./installed-airliners.cjs');
const {targets,envelope}=require('./build-view-targets.cjs');
const record=require('../assets/airliners/installed-calibrations.json').find(r=>r.id==='msfs-a310-300');
const profile=build(record);
const dir=process.argv[2]||'build/tests/a310';
fs.mkdirSync(dir,{recursive:true});
function write(name,data){fs.writeFileSync(path.join(dir,name),JSON.stringify(data));}
write('profile.json',profile);
write('targets.json',envelope(record,profile,targets(record,profile)));
write('references.json',require('../tests/a310-reference.json'));
