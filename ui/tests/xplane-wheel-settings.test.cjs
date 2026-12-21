const {chromium} = require(process.env.FSCS_PLAYWRIGHT || 'playwright');
const assert = require('node:assert/strict');
const path = require('node:path');
const {pathToFileURL} = require('node:url');

(async () => {
  const browser = await chromium.launch({executablePath:process.env.FSCS_BROWSER, headless:true});
  try {
    const file = pathToFileURL(path.resolve(__dirname, '..', 'index.html')).href;
    const demo = await browser.newPage();
    await demo.goto(file + '?surface=main');
    await demo.waitForFunction(() => window.FSCApp && FSCApp.state.snapshot);
    assert.equal(await demo.locator('#mc-wheel-zoom').count(), 0, 'only the X-Plane host offers wheel zoom');
    const snapshot = await demo.evaluate(() => new Promise(resolve => {
      FSCApp.bridge.on('event', m => { if (m.name === 'Snapshot') resolve(m.payload); });
      FSCApp.bridge.send('RequestSnapshot', {});
    }));
    await demo.close();

    const page = await browser.newPage({viewport:{width:1100, height:850}});
    page.setDefaultTimeout(6000);
    const errors = [];
    page.on('pageerror', e => errors.push(e.message));
    await page.addInitScript(() => {
      window.sent = [];
      window.xplane = {fscsPanel:() => true, fscs:frame => {
        window.nativeFrames = window.nativeFrames || new FSCBridge.Assembler();
        const request = nativeFrames.push(frame);
        if (request) {
          sent.push(request);
          setTimeout(() => FSCXPlaneReceive(JSON.stringify({type:'ack', requestId:request.requestId, status:'Completed'})), 0);
        }
        return true;
      }};
    });
    await page.goto(file + '?surface=main&host=xplane');
    await page.waitForFunction(() => window.FSCApp && window.FSCXPlaneReceive);
    await page.evaluate(s => FSCBridge.encodeFrames({type:'event', name:'Snapshot', payload:s}, 'fixture').forEach(FSCXPlaneReceive), snapshot);
    await page.waitForFunction(() => FSCApp.state.working);
    await page.locator('#mc-nav-settings').click();
    await page.locator('#mc-settings-link-movement').click();

    const speed = page.locator('#mc-setting-wheel-speed');
    const smooth = page.locator('#mc-setting-wheel-smoothing');
    const number = page.locator('#mc-setting-wheel-smoothing-value');
    await speed.waitFor({state:'visible'});
    assert.equal(await speed.inputValue(), '12');
    assert.equal(await smooth.inputValue(), '150');
    if (process.env.XPCS_WHEEL_SCREENSHOT) await page.screenshot({path:process.env.XPCS_WHEEL_SCREENSHOT});
    await speed.fill('25');
    assert.equal(await page.locator('#mc-setting-wheel-speed-value').inputValue(), '25');
    await number.fill('0');
    await number.press('Tab');
    assert.equal(await smooth.inputValue(), '0');
    assert.equal(await smooth.getAttribute('aria-valuetext'), 'Instant');
    await page.waitForFunction(() => sent.some(m => m.action === 'UpdateDraft' && m.payload.ops.some(op =>
      op.op === 'setSettings' && op.settings.host.wheelZoomPercent === 25 && op.settings.host.wheelZoomSmoothingMs === 0)));
    await number.fill('999');
    await number.press('Tab');
    assert.equal(await smooth.inputValue(), '500');
    assert.equal(await number.inputValue(), '500');
    const sensitivity = page.locator('#mc-setting-mouse-sensitivity');
    await sensitivity.fill('2');
    await sensitivity.press('Tab');
    await page.locator('#mc-wheel-defaults').click();
    assert.equal(await speed.inputValue(), '12');
    assert.equal(await smooth.inputValue(), '150');
    assert.equal(await sensitivity.inputValue(), '2', 'restoring wheel defaults preserves mouse look');
    await page.waitForFunction(() => sent.some(m => m.action === 'UpdateDraft' && m.payload.ops.some(op =>
      op.op === 'setSettings' && op.settings.host.wheelZoomPercent === 12 && op.settings.host.wheelZoomSmoothingMs === 150 && op.settings.host.mouseSensitivity === 2)));
    await page.locator('#mc-settings-link-appearance').click();
    await page.locator('#mc-setting-search').fill('mouse wheel');
    const results = page.locator('#mc-setting-results button');
    assert.equal(await results.count(), 2);
    await results.filter({hasText:'smoothing'}).click();
    assert.ok(await smooth.evaluate(el => document.activeElement === el), 'search jumps to the requested slider');
    for (const width of [1100, 740, 510]) {
      await page.setViewportSize({width, height:850});
      assert.ok(await page.locator('#mc-wheel-zoom').evaluate(el => el.scrollWidth <= el.clientWidth + 1), 'controls fit at width ' + width);
    }
    assert.deepEqual(errors, []);
    console.log('X-Plane wheel settings passed');
  } finally {
    await browser.close();
  }
})().catch(e => { console.error(e); process.exitCode = 1; });
