const {chromium}=require(process.env.FSCS_PLAYWRIGHT||'playwright');
const assert=require('node:assert/strict'),path=require('node:path'),fs=require('node:fs');
const {profile}=require('../../tools/export-airliners.cjs');
const {byId}=require('../airliners.js');
(async()=>{
 const browser=await chromium.launch({channel:'msedge',headless:true});
 try{
  const page=await browser.newPage({viewport:{width:1220,height:940}});
  const errors=[];page.on('pageerror',e=>{errors.push(e.message);console.error(e.message);});
  page.setDefaultTimeout(6500);
  const url='file:///'+path.resolve(process.argv[2]||'ui/index.html').replaceAll('\\','/')+'?surface=main';
  await page.goto(url);await page.waitForFunction(()=>window.FSCApp?.state.snapshot);
  await page.evaluate(()=>{
    window.FSCAircraftFootprints={'a350|presets/a350-900/config':{lengthMeters:42,spanMeters:22,cockpit:[{name:'Bogus preset'}]}};
    window.FSCCameraPlan.measure=()=>{throw Error('Simulator geometry accessed');};
  });
  fs.mkdirSync('build/review',{recursive:true});
  for(const [variant,id] of [['a350-900','A359'],['a350-1000','A35K']]){
    const key='presets/'+variant+'/config',e=byId.get(id);
    await page.evaluate(key=>FSCDemo.loadAircraft('Airbus A350','a350',key),key);
    await page.waitForFunction(key=>FSCApp.state.aircraft.variantKey===key,key);
    await page.evaluate(()=>{FSCApp.state.aircraft.geometry={eyeRightMeters:10,radiusMeters:95,spanMeters:45};});
    await page.click('#mc-generate');
    assert.equal(await page.inputValue('#mc-fleet-type'),id);
    assert.equal(await page.inputValue('#mc-plan-length'),e.length.toFixed(2));
    assert.equal(await page.inputValue('#mc-plan-span'),e.span.toFixed(2));
    assert.equal(await page.locator('#mc-plan-seat').count(),0);
    assert.ok(await page.locator('#mc-plan-length').evaluate(el=>el.readOnly));
    if(id==='A359'){
      await page.screenshot({path:'build/review/airliner-planner.png'});
      await page.fill('#mc-fleet-search','no such type');assert.ok(await page.locator('#mc-dialog-actions .mc-primary').isDisabled());
      await page.fill('#mc-fleet-search','B738');assert.equal(await page.inputValue('#mc-plan-span'),'35.80');
      await page.fill('#mc-fleet-search','A359');await page.fill('#mc-fleet-search','');
    }
    await page.click('#mc-dialog-actions .mc-primary');
    await page.waitForFunction(name=>FSCApp.state.working.profile.name===name,e.name);
    const p=await page.evaluate(()=>FSCApp.state.working.profile);
    assert.equal(p.aircraftMatch.variantKey,key);
    const poses=p=>p.cameras.map(c=>[c.name,c.positionMetersFRD,c.orientationCameraToAnchorXYZW,c.projection.value].flat());
    const expected=poses(profile(e)),actual=poses(p);
    assert.equal(actual.length,expected.length);
    actual.forEach((row,i)=>row.forEach((v,j)=>assert.ok(v===expected[i][j]||Math.abs(v-expected[i][j])<1e-8)));
  }
  await page.evaluate(()=>FSCDemo.loadAircraft('Airbus A350','a350','presets/a350-900/config'));
  await page.waitForFunction(()=>FSCApp.state.working.profile.name==='Airbus A350-900');
  await page.screenshot({path:'build/review/airliner-editor.png'});
  await page.setViewportSize({width:390,height:740});
  await page.click('#mc-generate');
  assert.ok(await page.locator('#mc-dialog-body').evaluate(el=>el.scrollWidth<=el.clientWidth+1));
  await page.screenshot({path:'build/review/airliner-narrow.png'});
  await page.click('#mc-dialog-actions button:first-child');
  await page.setViewportSize({width:1110,height:1030});
  const key='presets/inibuilds/a380-800_rr_basic/config';
  await page.evaluate(k=>FSCDemo.loadAircraft('A380-800 RR Basic','inibuilds-a380',k),key);
  await page.waitForFunction(k=>FSCApp.state.aircraft.variantKey===k,key);
  await page.click('#mc-generate');
  assert.match(await page.innerText('#mc-dialog-actions'),/Create 57 cameras/);
  await page.click('#mc-dialog-actions .mc-primary');
  await page.waitForFunction(()=>FSCApp.state.working.profile.cameras.length===57);
  await page.evaluate(()=>FSCDemo.loadAircraft('Airbus A350','a350','presets/a350-900/config'));
  await page.waitForFunction(()=>FSCApp.state.working.profile.name==='Airbus A350-900');
  await page.evaluate(k=>FSCDemo.loadAircraft('A380-800 RR Basic','inibuilds-a380',k),key);
  await page.waitForFunction(()=>FSCApp.state.working.profile.name==='iniBuilds A380-800 RR Basic');
  await page.click('#mc-nav-profiles');
  assert.match(await page.innerText('.mc-aircraft-card'),/Loaded.*57 cameras/);
  assert.equal(await page.locator('.mc-aircraft-card').getByText('Generate cameras').count(),0);
  await page.getByRole('button',{name:'View cameras',exact:true}).click();
  assert.ok(await page.locator('#mc-page-cameras').isVisible());
  await page.evaluate(()=>{
    const {aircraft,working}=FSCApp.state;
    aircraft.pilotCalibration='Using saved pilot calibration';
    aircraft.viewCalibration='Views calibrated · 4 native · 8 geometry · 3 inferred · 1 edited views kept';
    aircraft.canRecalibrate=true;
    window.alignmentId=working.profile.profileId;
    window.viewsBefore=JSON.stringify(working.profile.cameras);
    const send=FSCApp.bridge.request.bind(FSCApp.bridge);
    FSCApp.bridge.request=(action,payload)=>{
      if(action!=='RecalibratePilot')return send(action,payload);
      window.chosen=payload.profileId;
      return Promise.resolve({status:'Completed'});
    };
  });
  await page.click('#mc-nav-profiles');
  assert.match(await page.innerText('.mc-aircraft-card'),/Using saved pilot calibration/);
  assert.match(await page.innerText('.mc-aircraft-card'),/4 native.*8 geometry.*edited views kept/);
  assert.match(await page.innerText('.mc-aircraft-card'),/Inferred windows use a nearby native view/);
  await page.getByRole('button',{name:'Recalibrate',exact:true}).click();
  assert.ok(await page.evaluate(()=>window.chosen===window.alignmentId&&window.viewsBefore===JSON.stringify(FSCApp.state.working.profile.cameras)));
  await page.click('#mc-nav-cameras');
  await page.evaluate(()=>{
    Object.assign(FSCApp.state.aircraft,{calibratingViews:true,canRecalibrate:false,viewCalibration:'Calibrating native view 3 of 9'});
    FSCApp.bridge.send=action=>{if(action==='ReleaseCamera')window.stopped=true;};
  });
  await page.click('#mc-nav-profiles');
  await page.getByRole('button',{name:'Stop calibration',exact:true}).click();
  assert.ok(await page.evaluate(()=>window.stopped));
  assert.deepEqual(errors,[]);
  console.log('Airliner search, variant recall, narrow layout and simulator-independent camera poses passed.');
 }finally{await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1;});
