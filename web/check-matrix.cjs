// Usage: node web/check-matrix.cjs path/to/matrix.html [preview-directory]
const { chromium } = require('playwright');
const { pathToFileURL } = require('node:url');
const assert = require('node:assert/strict');
const fs = require('node:fs');
(async () => {
  const browser = await chromium.launch({ executablePath: process.env.CHROME_PATH });
  try {
    const p = await browser.newPage({viewport: { width: 1440, height: 900 }});
    const errors = [];
    p.on('pageerror', e => errors.push(e.message));
    await p.goto(pathToFileURL(process.argv[2]).href);
    const ready = () => p.waitForSelector('#loading[hidden]', {state: 'attached', timeout: 5000});
    await ready();
    const move = async (x,y) => {
      const box = await p.locator('#panel').boundingBox();
      await p.mouse.move(box.x + x*box.width/466, box.y + y*box.height/466);
    };
    const tap = async (x,y) => { await move(x,y); await p.mouse.down(); await p.mouse.up() };
    const check = async (n) => assert.equal(await p.evaluate(()=>s.page), n);
    const hold = async () => {
      await move(233,233);
      await p.mouse.down();
      await p.waitForFunction(()=>s.page === 34, null, {timeout: 3000});
      await p.mouse.up();
      await check(34);
    };
    const snap = async name => {
      if (!process.argv[3]) return;
      const data = await p.locator('#panel').evaluate(c=>c.toDataURL().split(',')[1]);
      fs.writeFileSync(process.argv[3]+'/'+name+'.png',Buffer.from(data,'base64'));
    };
    const color = () => p.evaluate(()=>wasm.faceColor(s.faceIndex));
    const current = () => p.evaluate(()=>[library[s.faceIndex].id,s.rangeMode,s.page]);
    assert.deepEqual(await current(),['studio.matrix',0,6]);
    await snap('matrix-88');
    await tap(85,210);
    assert.deepEqual(await current(),['studio.matrix',1,6]);
    await snap('matrix-range');
    await tap(174,318);
    assert.deepEqual(await current(),['studio.matrix',0,6]);
    for (const [speed,gear,soc] of [[0,0,8],[4,1,-9999],[108,3,72],[123,3,54],[180,3,72],[240,3,100],[-9999,3,0]]) {
      await p.evaluate(([speed,gear,soc])=>{
        Object.assign(s,{speed,gear,soc});
        render(1);
      },[speed,gear,soc]);
      await snap('matrix-'+speed);
    }
    await p.evaluate(()=>choose(0));
    await hold();
    await tap(257,259);
    await tap(233,382);
    await check(35);
    await snap('matrix-color-preview');
    await tap(233,233);
    await tap(333,382);
    await check(6);
    assert.equal(await color(),0x00dbff);
    await p.reload();
    await ready();
    assert.deepEqual(await current(),['studio.matrix',0,6]);
    assert.equal(await color(),0x00dbff);
    await snap('matrix-cyan');
    await p.click('#library');
    assert.equal(await p.locator('.cover').count(),5);
    await p.click('[data-face="studio.jade"]');
    assert.equal(await color(),0);
    await p.keyboard.press('ArrowRight');
    assert.deepEqual(await current(),['studio.matrix',0,6]);
    assert.equal(await color(),0x00dbff);
    await p.evaluate(()=>choose(3));
    await tap(233,200);
    await tap(316,298);
    await tap(157,276);
    await check(22);
    assert.equal(await p.evaluate(()=>s.wholeMatrix),0);
    await snap('matrix-settings');
    await tap(233,205);
    assert.equal(await p.evaluate(()=>s.wholeMatrix),1);
    await tap(233,205);
    assert.equal(await p.evaluate(()=>s.wholeMatrix),0);
    assert.deepEqual(errors,[]);
    console.log('PASS Matrix offline startup, both battery hit areas, speed states, color preview, save and reload, face library and switching');
  } finally { await browser.close(); }
})().catch(e=>{console.error(e);process.exitCode=1});
