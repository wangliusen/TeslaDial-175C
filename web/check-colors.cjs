// Usage: node web/check-colors.cjs path/to/summer.html [preview-directory]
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
    await hold();
    assert.deepEqual(await p.evaluate(()=>[s.speed,s.gear,s.faceIndex]), [88,3,4]);
    await tap(113,259);
    await snap('picker');
    await tap(233,382);
    await check(35);
    await snap('preview');
    await tap(233,233);
    await tap(333,382);
    await check(6);
    assert.equal(await color(), 0xff8012);
    await snap('summer-orange');
    await p.reload();
    await ready();
    assert.equal(await color(),0xff8012);
    assert.equal(await p.locator('#palette').inputValue(), 'fixed');
    await hold();
    await move(103,163); await p.mouse.down(); await move(250,192); await p.mouse.up();
    await snap('spectrum');
    await tap(133,382);
    assert.equal(await color(),0xff8012);
    for (const i of [0,1]) {
      await p.evaluate(i=>switchFace(i),i);
      assert.equal(await color(),0);
      await hold();
      await tap(65 + i*48,259);
      await tap(333,382);
      await check(6);
      assert.equal(await color(), i ? 0xff8012 : 0xff3053);
      await snap('face-'+i);
    }
    await p.evaluate(()=>switchFace(4));
    assert.equal(await color(),0xff8012);
    await hold();
    await tap(150,318); await tap(333,382);
    assert.equal(await color(),0);
    assert.equal(await p.locator('#palette').inputValue(), 'speed');
    await p.reload(); await ready();
    assert.deepEqual(await p.evaluate(()=>[0,1,2,3,4].map(i=>wasm.faceColor(i))),[0xff3053,0xff8012,0,0,0]);
    assert.deepEqual(errors,[]);
    console.log('PASS long press while driving, preview, save, cancel, per-face storage, palette sync, reset');
  } finally { await browser.close(); }
})().catch(e=>{console.error(e);process.exitCode=1});
