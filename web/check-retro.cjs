// Usage: node web/check-retro.cjs path/to/retro.html [preview-directory]
const { chromium } = require('playwright');
const { pathToFileURL } = require('node:url');
const assert = require('node:assert/strict');
const fs = require('node:fs');
(async () => {
  const browser = await chromium.launch({ executablePath: process.env.CHROME_PATH });
  try {
    const p = await browser.newPage({viewport: {width: 1440, height: 960}, offline: true});
    const errors = [];
    p.on('pageerror', e => errors.push(e.message));
    p.on('request', r => { if (/^https?:/.test(r.url())) errors.push(r.url()); });
    p.setDefaultTimeout(5000);
    await p.goto(pathToFileURL(process.argv[2]).href);
    const ready = () => p.waitForSelector('#loading[hidden]', {state:'attached'});
    const current = () => p.evaluate(() => [library[s.faceIndex].id, s.page, s.rangeMode, wasm.faceColor(s.faceIndex)]);
    const point = async (x,y) => {
      const box = await p.locator('#panel').boundingBox();
      await p.mouse.move(box.x + x * box.width/466, box.y + y * box.height/466);
    };
    const tap = async (x,y) => { await point(x,y); await p.mouse.down(); await p.mouse.up(); };
    const snap = async name => {
      if (!process.argv[3]) return;
      const data = await p.locator('#panel').evaluate(c => c.toDataURL().split(',')[1]);
      fs.writeFileSync(process.argv[3] + '/retro-' + name + '.png', Buffer.from(data,'base64'));
    };
    await ready();
    assert.deepEqual(await current(), ['studio.retro',6,0,0]);
    await snap('88');
    const inks = () => p.evaluate(() => retroPalette());
    const checkColors = async expected => {
      assert.deepEqual(await inks(), expected);
      assert.deepEqual(await p.evaluate(() => [0,1,2,3].map(i => mini.retroColor(i))), expected);
    };
    const showEditor = () => p.click('#retroColorsTab');
    const original = [0,0,0,0];
    const custom = [0x9adeff,0x30f6c3,0xff3a77,0xfad636];
    await showEditor();
    await checkColors(original);
    const image = () => p.locator('#panel').evaluate(c => c.toDataURL());
    const thumb = () => p.locator('#rail canvas').first().evaluate(c => c.toDataURL());
    const changedThumb = before => p.waitForFunction(previous =>
      document.querySelector('#rail canvas').toDataURL() !== previous, before);
    const classic = await image();
    const initialCover = await thumb();
    for (const name of ['琥珀','青瓷','霓虹']) {
      await p.getByRole('button', {name, exact:true}).click();
      assert.equal(await p.locator('#retroThemes [aria-pressed=true]').textContent(),name);
      assert.notEqual(await image(),classic);
    }
    await changedThumb(initialCover);
    if (process.argv[3]) await p.screenshot({path:process.argv[3]+'/custom.png', animations:'disabled'});
    await p.click('#retroReset');
    assert.equal(await image(),classic);
    for (let i=0; i<4; i++) {
      const prior = await image();
      const value = custom[i].toString(16);
      if (i%2) {
        const code = p.locator('#retroParts input[type=text]').nth(i);
        await code.fill(value);
        await code.press('Enter');
      } else await p.locator('#retroInk'+i).fill('#'+value);
      assert.notEqual(await image(),prior);
      await checkColors(custom.map((v,j) => j<=i ? v : 0));
    }
    const after = await image();
    await p.reload();
    await ready();
    await checkColors(custom);
    assert.equal(await image(),after);
    await showEditor();
    await point(233,233);
    await p.mouse.down();
    await p.waitForFunction(() => s.page === 34);
    await p.mouse.up();
    assert.equal(await p.isDisabled('#retroReset'),true);
    await tap(373,109);
    await tap(353,259);
    await snap('picker');
    await tap(333,382);
    assert.equal(await p.isDisabled('#retroReset'),false);
    await checkColors([...custom.slice(0,3),0xb15aff]);
    assert.equal(await p.inputValue('#retroInk3'),'#b15aff');
    await p.reload();
    await ready();
    await checkColors([...custom.slice(0,3),0xb15aff]);
    await showEditor();
    await p.click('#retroReset');
    await checkColors(original);
    assert.equal(await image(),classic);
    await p.click('[data-tab=car]');
    console.log('PASS Retro presets, four ink channels, picker synchronization, reload and exact reset');
    await tap(252,414);
    assert.deepEqual(await current(), ['studio.retro',6,1,0]);
    await snap('range');
    await tap(252,414);
    assert.deepEqual(await current(), ['studio.retro',6,0,0]);
    await p.fill('#speedNumber', '120');
    // At 120 km/h the pointer must settle vertically at twelve o'clock.
    await p.waitForFunction(() => {
      const [r,g,b] = ctx.getImageData(233,49,1,1).data;
      return s.speed === 120 && b > 155 && g > 140 && r < 100;
    });
    // The drums settle a little later than the pointer. Advance the same
    // virtual clock as the UI and compare each wheel with a fresh render.
    await p.evaluate(() => { tm += 180; render(); });
    await snap('120');
    for (const [from,to,changed] of [[73,74,[2]], [79,80,[1,2]], [99,100,[0,1,2]], [100,99,[0,1,2]]]) {
      const frames = await p.evaluate(([from,to]) => {
        const wheels = () => [203,237,271].map(x => {
          const pixels = ctx.getImageData(x,325,32,54).data;
          return pixels.reduce((h,v) => Math.imul(h ^ v, 16777619), 2166136261);
        });
        s.speed = from;
        render(1);
        const first = wheels();
        s.speed = to;
        render();
        const start = wheels();
        tm += 64;
        render();
        const mid = wheels();
        tm += 96;
        render();
        const end = wheels();
        render(1);
        return {first,start,mid,end,reference:wheels()};
      }, [from,to]);
      assert.deepEqual(frames.start,frames.first);
      assert.deepEqual(frames.end,frames.reference);
      for (const still of [frames.start,frames.end])
        assert.deepEqual([0,1,2].filter(i => frames.mid[i] !== still[i]),changed);
    }
    console.log('PASS three drums roll independently and carry in both directions');
    for (const [speed,gear,soc,name] of [
      [0,0,72,'park'],[4,1,54,'reverse'],[0,3,72,'0'],[38,3,8,'low'],[54,3,72,'54'],
      [73,3,72,'73'],[99,3,72,'99'],[100,3,72,'100'],
      [108,3,72,'108'],[240,3,100,'240'],[260,3,72,'260'],[-9999,3,-9999,'absent'],
    ]) {
      await p.evaluate(patch => { Object.assign(s,patch); render(1); }, {speed,gear,soc});
      await snap(name);
    }
    await p.evaluate(() => choose(0));
    await point(233,233);
    await p.mouse.down();
    await p.waitForFunction(() => s.page === 34);
    await p.mouse.up();
    await snap('linked');
    await tap(113,259);
    await tap(233,382);
    assert.equal(await p.evaluate(() => s.page),35);
    await snap('preview');
    await tap(233,233);
    await tap(333,382);
    assert.deepEqual(await current(), ['studio.retro',6,0,0xff8012]);
    await checkColors([0,0xff8012,0xff8012,0]);
    // Migrate the scalar saved by the earlier web preview.
    await p.evaluate(() => {
      const stored = JSON.parse(localStorage.getItem(faceKey));
      stored.colors['studio.retro'] = 0xff8012;
      localStorage.setItem(faceKey,JSON.stringify(stored));
    });
    await p.reload();
    await ready();
    assert.deepEqual(await current(), ['studio.retro',6,0,0xff8012]);
    await checkColors([0,0xff8012,0xff8012,0]);
    await snap('orange');
    await p.click('#library');
    assert.equal(await p.locator('.cover').count(),5);
    await p.click('[data-face="studio.matrix"]');
    assert.deepEqual(await current(), ['studio.matrix',6,0,0]);
    assert.equal(await p.isHidden('#retroColorsTab'),true);
    await p.keyboard.press('ArrowRight');
    assert.deepEqual(await current(), ['studio.retro',6,0,0xff8012]);
    await p.setViewportSize({width:390,height:844});
    await p.evaluate(() => document.fonts.ready);
    await tap(252,414);
    assert.deepEqual(await current(), ['studio.retro',6,1,0xff8012]);
    await showEditor();
    const orangeCover = await thumb();
    await p.getByRole('button',{name:'青瓷',exact:true}).click();
    assert.equal(await p.inputValue('#retroInk1'),'#42d7ab');
    await changedThumb(orangeCover);
    assert.equal(await p.evaluate(() => document.documentElement.scrollWidth <= innerWidth),true);
    if (process.argv[3]) await p.screenshot({path:process.argv[3]+'/custom-mobile.png',fullPage:true, animations:'disabled'});
    assert.deepEqual(errors,[]);
    console.log('PASS Retro offline, 120 km/h pointer, SOC/range, live color preview, gallery, persistence and mobile');
  } finally { await browser.close(); }
})().catch(e => { console.error(e); process.exitCode = 1; });
