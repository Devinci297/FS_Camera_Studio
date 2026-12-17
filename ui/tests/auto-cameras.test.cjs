const {chromium}=require(process.env.FSCS_PLAYWRIGHT||'playwright');
const assert=require('node:assert/strict'),path=require('node:path'),fs=require('node:fs');
(async()=>{
 const browser=await chromium.launch({channel:'msedge',headless:true});
 try{
  const page=await browser.newPage({viewport:{width:1140,height:880}});
  const errors=[];page.on('pageerror',e=>{errors.push(e.message);console.error(e.message);});
  page.setDefaultTimeout(6500);
  const url='file:///'+path.resolve(process.argv[2]||'ui/index.html').replaceAll('\\','/')+'?surface=main';
  await page.goto(url);await page.waitForFunction(()=>window.FSCApp?.state.snapshot);
  const capture=async name=>{fs.mkdirSync('build/review',{recursive:true});await page.screenshot({path:'build/review/studio-'+name+'.png'});};
  const open=()=>page.click('#mc-generate'),submit=()=>page.click('#mc-dialog-actions .mc-primary');
  const profile=()=>page.evaluate(()=>FSCApp.state.working.profile);
  const original=await profile();
  await capture('editor');
  await open();await capture('planner');
  assert.equal(await page.locator('.mc-plan-pin').count(),7);
  await page.fill('#mc-plan-length','0');assert.ok(await page.locator('#mc-dialog-actions .mc-primary').isDisabled());
  await page.fill('#mc-plan-length','38');
  await page.check('#mc-plan-seat');
  await page.getByLabel('Select Instruments').uncheck();
  await page.selectOption('#mc-plan-destination','append');
  await submit();
  await page.waitForFunction(()=>!FSCApp.state.queue.length&&!FSCApp.state.inflight);
  const p=await profile();
  assert.equal(p.cameras.length,original.cameras.length+12);assert.equal(p.defaultCameraId,original.defaultCameraId);
  assert.deepEqual(p.cameras[original.cameras.length].positionMetersFRD,original.cameras[0].positionMetersFRD);
  assert.deepEqual(p.cameras.slice(0,original.cameras.length),original.cameras);
  assert.ok(p.cameras.find(v=>v.name==='Chase').positionMetersFRD[0]<-19);
  await page.click('[data-library-filter=new]');assert.equal(await page.locator('.mc-camera-row').count(),12);
  await page.click('[data-library-filter=star]');assert.equal(await page.locator('.mc-camera-row .mc-row-star[aria-pressed=false]').count(),0);
  await page.click('[data-library-filter=all]');
  await page.click('#mc-save');await page.waitForFunction(()=>!FSCApp.state.pendingCommit&&!FSCApp.state.working.dirty.profile);
  for(const key of ['bindings','profiles','traffic','settings']){
    await page.click('#mc-nav-'+key);await capture(key);
    if(key==='profiles'){
      await page.fill('#mc-profile-search','cinematic');
      assert.equal(await page.locator('#mc-profiles-list .mc-profile-entry').count(),1);
    }
  }
  await page.fill('#mc-setting-search','precision');await page.press('#mc-setting-search','Enter');
  assert.ok(await page.locator('#mc-setting-precision').isVisible());
  await page.click('#mc-settings-link-appearance');
  await page.click('#mc-setting-theme [data-value=light]');await page.click('#mc-nav-cameras');
  await capture('light');
  await page.goto(url+'&test=2');await page.waitForFunction(()=>window.FSCApp?.state.snapshot);
  await page.evaluate(()=>FSCDemo.loadAircraft('Unknown test model','test-new'));
  await open();assert.equal(await page.locator('#mc-plan-destination option').count(),1);
  await page.evaluate(()=>FSCDemo.loadAircraft('Replacement','test-next'));await submit();
  assert.match(await page.innerText('#mc-dialog-error'),/changed/);await page.click('#mc-dialog-close');
  await open();await submit();await page.waitForFunction(()=>FSCApp.state.working.profile.name==='Auto views');
  const generated=await profile();
  assert.equal(generated.cameras.length,16);
  assert.equal(generated.aircraftMatch.modelKey,'test-next');
  assert.equal(await page.evaluate(()=>FSCApp.state.ownership.state),'Observing');
  assert.ok(generated.categories.every(g=>g.cameraIds.includes(g.defaultCameraId)));
  for(const width of [900,720,560,390]){
    await page.setViewportSize({width,height:780});await capture('editor-'+width);await open();await capture('planner-'+width);
    assert.ok(await page.locator('#mc-dialog-body').evaluate(e=>e.scrollWidth<=e.clientWidth+1));
    await page.click('#mc-dialog-close');
  }
  assert.deepEqual(errors,[]);console.log('Auto cameras creation, draft, filters, limits, aircraft changes and responsive layout passed.');
 }finally{await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1;});
