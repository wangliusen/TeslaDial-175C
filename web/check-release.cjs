// Run with node web/check-release.cjs path/to/standalone.html (built with --summer).
const { chromium } = require('playwright');
const { resolve } = require('node:path');
const fs = require('node:fs'),
  { pathToFileURL } = require('node:url'),
  assert = require('node:assert/strict');
(async () => {
  const browser = await chromium.launch({
    executablePath: process.env.CHROME_PATH,
  });
  try {
    const page = await browser.newPage({
      viewport: { width: 1440, height: 900 },
    });
    const errors = [];
    page.on('pageerror', (e) => errors.push(e.message));
    page.setDefaultTimeout(8000);
    await page.goto(pathToFileURL(resolve(process.argv[2])).href);
    await page.waitForSelector('#loading[hidden]', {
      state: 'attached',
      timeout: 4000,
    });
    await page
      .waitForFunction(() => s.faceIndex === presetCount, null, {
        timeout: 3000,
      })
      .catch(async (e) => {
        console.log(await page.locator('#faceStatus').textContent());
        throw e;
      });
    console.log(
      await page.evaluate(() => [
        library[s.faceIndex].id,
        s.speed,
        s.stage,
        s.page,
        s.demo,
      ]),
    );
    await page.reload();
    await page.waitForSelector('#loading[hidden]', { state: 'attached' });
    assert.equal(
      await page.evaluate(() => library[s.faceIndex].id),
      'studio.summer',
    );
    const manifest = await page.evaluate(() => library[s.faceIndex]);
    assert.deepEqual(
      manifest,
      JSON.parse(
        fs.readFileSync(
          resolve(__dirname, '../faces/examples/Summer.dial.json'),
        ),
      ),
    );
    assert.equal(manifest.style.fadeMs, 0);
    assert(await page.evaluate(() => $('effectFade').closest('.slider').hidden));
    // A saved R4 preset should keep its palette and motion, but lose its old fade.
    await page.evaluate(() => {
      const old = structuredClone(library[s.faceIndex]);
      old.revision = 4;
      old.style.fadeMs = 190;
      old.style.float = 63;
      old.colors = [{speed: 0, color: '#1357af'}];
      localStorage.setItem(faceKey, JSON.stringify({current: old.id, user: [old]}));
    });
    await page.reload();
    await page.waitForSelector('#loading[hidden]', { state: 'attached' });
    assert.deepEqual(await page.evaluate(() => library[s.faceIndex]), {
      ...manifest, style: {...manifest.style, float: 63},
      colors: [{speed: 0, color: '#1357af'}],
    });
    console.log('PASS Summer instant speed and saved palette/motion migration');
    const check = async (...v) =>
      assert.deepEqual(
        await page.evaluate(() => [s.page, s.demo, s.faceIndex]),
        v,
      );
    const tap = async (x, y) =>
      page.evaluate(([x, y]) => render(5, x, y), [x, y]);
    async function sw(dx, dy = 0) {
      const a = await page.locator('#panel').boundingBox();
      await page.mouse.move(
        a.x + a.width / 2 - dx / 2,
        a.y + a.height / 2 - dy / 2,
      );
      await page.mouse.down();
      await page.mouse.move(
        a.x + a.width / 2 + dx / 2,
        a.y + a.height / 2 + dy / 2,
        { steps: 9 },
      );
      await page.mouse.up();
    }
    await page.click('#library');
    assert.equal(
      await page
        .locator(
          '#faceFile,#importFace,#toUsb,#usbConnect,#sendMotion,#dropZone',
        )
        .count(),
      0,
    );
    assert.equal(await page.evaluate(() => typeof importFaceFile), 'undefined');
    assert.equal(await page.locator('.cover').count(), 3);
    await page.click('#closeCollection');
    console.log('PASS no web import, drop zone or USB transfer controls');
    await page.evaluate(() => {
      s.gear = 3;
      s.speed = 68;
      render(1);
    });
    await sw(-128);
    await check(6, 0, 0);
    assert.deepEqual(await page.evaluate(() => [s.speed, s.gear]), [68, 3]);
    await sw(128);
    await check(6, 0, 2);
    await sw(0, 120);
    await check(6, 0, 2);
    await tap(233, 220);
    await check(7, 0, 2);
    await tap(233, 158);
    await check(6, 1, 2);
    await sw(-125);
    await check(6, 1, 0);
    await tap(233, 215);
    await tap(150, 298);
    await check(6, 0, 2);
    await page.evaluate(() => choose(9));
    await check(6, 0, 2);
    await tap(233, 350);
    await check(6, 1, 2);
    await sw(-128);
    await check(6, 1, 0);
    await tap(233, 215);
    await tap(150, 298);
    await check(6, 0, 2);
    await page.click('#menu');
    await check(7, 0, 2);
    assert.equal(await page.evaluate(() => s.stage), 7);
    await tap(233, 158);
    await check(6, 1, 2);
    await tap(233, 215);
    await tap(150, 298);
    await check(6, 0, 2);
    assert.equal(await page.evaluate(() => s.stage), 7);
    await page.evaluate(() => choose(11));
    await tap(233, 227);
    await tap(316, 228);
    await check(30, 0, 2);
    await tap(68, 249);
    await tap(150, 150);
    await check(31, 0, 2);
    await tap(346, 99);
    await tap(293, 381);
    await tap(316, 150);
    await check(32, 0, 2);
    await page.evaluate(() => {
      tm += 60005;
      render();
    });
    assert.equal(await page.evaluate(() => s.currentLight), 0);
    await tap(233, 225);
    await check(32, 0, 2);
    await tap(233, 225);
    await check(30, 0, 2);
    await tap(233, 322);
    assert.deepEqual(errors, []);
    console.log(
      'PASS offline demo and menu, browser left/right and vertical swipe, demo and restore, sleep, clock editor, 1 min timeout and wake',
    );
  } finally {
    await browser.close();
  }
})();
