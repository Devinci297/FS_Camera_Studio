const {chromium}=require(process.env.FSCS_PLAYWRIGHT||'playwright');
const assert=require('node:assert/strict'),path=require('node:path');
// Walkaround, orbit, fly-by and cinematic each get their own icon. Icons stored automatically before that (view-orbit,
// or view-wheel on the generated Walkaround category) follow the name, while an icon the user picked stays.
(async()=>{
 const browser=await chromium.launch({channel:'msedge',headless:true});
 try{
  const url='file:///'+path.resolve(process.argv[2]||'ui/index.html').replaceAll('\\','/')+'?surface=mini';
  const page=await browser.newPage({viewport:{width:1600,height:900}}),errors=[];
  page.on('pageerror',e=>errors.push(e.message));
  await page.goto(url);await page.waitForFunction(()=>window.FSCApp&&FSCApp.state.snapshot);
  // Icon compatibility fixture; the retired walkaround is no longer seeded.
  await page.evaluate(()=>{const p=FSCApp.state.working.profile,g=structuredClone(p.categories.find(g=>g.name==='External'));g.id=crypto.randomUUID();g.name='Walkaround';g.cameraIds=g.cameraIds.map(id=>{const c=structuredClone(p.cameras.find(c=>c.id===id));c.id=crypto.randomUUID();c.categoryId=g.id;p.cameras.push(c);return c.id;});delete g.defaultCameraId;p.categories.push(g);FSCDemo.setOwnership('Observing');});
  await page.evaluate(()=>document.getElementById('mc-mini-pin').click());
  const iconOf=name=>page.locator('#mc-dock-categories button[aria-label="'+name+'"] svg').first().getAttribute('data-icon');
  const shown=async()=>({walk:await iconOf('Walkaround'),orbit:await iconOf('Orbit'),flyby:await iconOf('Fly-by')});
  assert.deepEqual(await shown(),{walk:'view-walkaround',orbit:'view-orbit',flyby:'view-flyby'},'each motion category has its own icon');
  assert.equal(await page.locator('#mc-mouse-look-cinematic svg').getAttribute('data-icon'),'view-cinematic');
  for(const n of ['view-walkaround','view-flyby','view-cinematic','view-spotting'])
   assert.ok(await page.evaluate(n=>FSCIcons.pickerNames.indexOf(n)>=0&&FSCIcons.icon(n).children.length>0,n),n+' can be picked');

  // Older profiles stored the shared icon automatically: the name's own icon is shown instead.
  const setIcons=icons=>page.evaluate(icons=>{const p=FSCApp.state.working.profile;p.categories.forEach(g=>{if(icons[g.name]){Object.assign(g,icons[g.name]);}});FSCDemo.setOwnership('Observing');},icons);
  await setIcons({'Walkaround':{icon:'view-wheel'},'Fly-by':{icon:'view-orbit'},'Orbit':{icon:'view-orbit'}});
  await page.waitForTimeout(200);
  assert.deepEqual(await shown(),{walk:'view-walkaround',orbit:'view-orbit',flyby:'view-flyby'},'legacy automatic icons follow the name');
  // An icon the user chose is kept.
  await setIcons({'Walkaround':{icon:'view-wheel',iconCustomized:true},'Fly-by':{icon:'view-orbit',iconCustomized:true}});
  await page.waitForTimeout(200);
  assert.deepEqual(await shown(),{walk:'view-wheel',orbit:'view-orbit',flyby:'view-orbit'},'chosen icons stay');

  // Every category the app generates has an icon of its own, also when an older profile stored the shared one.
  const generated={'Cockpit':'view-cockpit','Instruments':'view-instrument','Controls':'view-controls','Overhead':'view-overhead','Pedestal':'view-pedestal','FMS':'view-fms',
   'Navigation':'view-navigation','Engineer':'view-engineer','Cabin':'view-seat','Cabin windows':'view-window','Main deck':'view-main-deck','Upper deck':'view-upper-deck',
   'Aircraft presets':'view-presets','Exterior':'plane','Wing cameras':'view-wing','External motion':'view-motion','Walkaround inspection':'view-walkaround','Drones':'view-drone',
   'Landing gear':'view-wheel','Engines':'view-engine','Runways':'view-runway','Spotting':'view-spotting','Gates':'view-gate','Apron':'view-apron','Taxi signs':'view-taxi-sign',
   'Taxiway intersections':'view-taxiway','Tower':'view-tower'};
  assert.equal(new Set(Object.values(generated)).size,Object.keys(generated).length,'no two generated categories share an icon');
  const named=await page.evaluate(names=>names.map(n=>[n,FSCCameraPlan.viewIcon(n,true)]),Object.keys(generated));
  assert.deepEqual(Object.fromEntries(named),generated);
  assert.ok(await page.evaluate(icons=>icons.every(n=>FSCIcons.names.indexOf(n)>=0),Object.values(generated)),'every icon is drawn');
  const stored={'Overhead':'folder-open','Main deck':'folder-open','Cabin windows':'view-seat','Spotting':'view-runway','External motion':'view-orbit','Taxi signs':'view-taxiway'};
  await page.evaluate(stored=>{const p=FSCApp.state.working.profile,from=p.categories.find(g=>g.name==='External');
   Object.keys(stored).forEach(name=>{const g=structuredClone(from);g.id=crypto.randomUUID();g.name=name;g.icon=stored[name];delete g.defaultCameraId;
    g.cameraIds=g.cameraIds.map(id=>{const c=structuredClone(p.cameras.find(c=>c.id===id));c.id=crypto.randomUUID();c.categoryId=g.id;p.cameras.push(c);return c.id;});p.categories.push(g);});
   FSCDemo.setOwnership('Observing');},stored);
  await page.waitForTimeout(200);
  for(const name of Object.keys(stored))assert.equal(await iconOf(name),generated[name],name+' stored with the shared icon');
  // Camera names keep their icons: they also decide which cameras are glance views.
  assert.deepEqual(await page.evaluate(()=>['Overhead','Navigation','FMS'].map(n=>FSCCameraPlan.viewIcon(n,false))),['camera','camera','camera']);
  assert.deepEqual(errors,[]);
  console.log('Category icons: distinct walkaround / orbit / fly-by / cinematic icons, pickable, legacy automatic icons upgraded, chosen icons kept passed.');
 }finally{await browser.close();}
})().catch(e=>{console.error(e);process.exit(1);});
