// npm install --no-save playwright followed by npx playwright install chromium
// node web/check.cjs path/to/standalone.html
const { chromium } = require('playwright');
const assert = require('node:assert/strict');
const { pathToFileURL } = require('node:url');
const file = pathToFileURL(process.argv[2]).href;
(async () => {
  const browser = await chromium.launch({
    headless: true,
    executablePath: process.env.CHROME_PATH,
  });
  try {
    const p = await browser.newPage({ viewport: { width: 1440, height: 900 } });
    const errors = [],
      reqs = [];
    p.on('pageerror', (e) => errors.push(e.message));
    p.on('request', (r) => {
      if (r.url() !== file) reqs.push(r.url().slice(0, 70));
    });
    await p.goto(file);
    await p.waitForSelector('#loading[hidden]', { state: 'attached', timeout: 3500 });
    const state = () => p.evaluate(() => ({ ...s })),
      screen = async (n) => assert.equal((await state()).page, n);
    const click = (selector) => p.locator(selector).first().click();
    const tap = async (x, y) => {
      const box = await p.locator('#device').boundingBox(),
        t = await state();
      const xy = await p.evaluate(([u, v]) => wasm.project(u, v), [x, y]);
      x = xy >>> 16;
      y = xy & 65535;
      const L = (t.angle * Math.PI) / 1800;
      const f = (box.width * (43.76 / 55)) / 466;
      await p.mouse.click(
        box.x + box.width / 2 + f * ((x - 232.5) * Math.cos(L) - (y - 232.5) * Math.sin(L)),
        box.y + box.width / 2 + f * ((x - 232.5) * Math.sin(L) + (y - 232.5) * Math.cos(L)),
      );
    };
    const set = (field, v) =>
      p.locator('#' + field).evaluate((e, val) => {
        e.value = val;
        e.dispatchEvent(new Event('input', { bubbles: true }));
      }, v);
    const scene = async (i) => {
      await p.locator('#rail button').nth(i).click();
    };
    const checkCase = async () => {
      const sizes = await p.evaluate(() => {
        const outer = $('device').getBoundingClientRect().width;
        const inner = $('panel').getBoundingClientRect().width;
        const g = $('housing').getContext('2d');
        return {
          ratio: inner / outer,
          glass: [...g.getImageData(758, 101, 1, 1).data],
          metal: [...g.getImageData(758, 24, 1, 1).data],
          center: [...g.getImageData(758, 758, 1, 1).data],
          corner: [...g.getImageData(0, 0, 1, 1).data],
        };
      });
      assert(Math.abs(sizes.ratio - 43.76 / 55) < 0.001);
      assert(sizes.glass[0] < 40 && sizes.glass[3] === 255);
      assert(sizes.metal[0] > 110 && sizes.metal[3] === 255);
      assert.deepEqual(sizes.center, [0, 0, 0, 255]);
      assert.equal(sizes.corner[3], 0);
    };
    await checkCase();
    const before = await state();
    await screen(6);
    assert.equal(before.gear, 3);
    assert.equal(before.rangeMode, 0);
    const toggle = async (y = 381) => {
      const was = await state();
      await tap(233, y);
      const next = await state();
      assert.equal(next.page, was.page);
      assert.equal(next.rangeMode, 1 - was.rangeMode);
    };
    const image = () => p.locator('#panel').evaluate((c) => c.toDataURL());
    const firstUser = await p.evaluate(() => presetCount);
    assert.equal(firstUser, 2);
    const presets = ['studio.halo', 'studio.jade'];
    assert.deepEqual(await p.evaluate(() => library.map((f) => f.id)), presets);
    const currentId = () => p.evaluate(() => library[s.faceIndex].id);
    assert.equal(await currentId(), 'studio.halo');
    await toggle(427);
    await toggle(401);
    await click('#reel');
    await p.waitForFunction(() => s.shot >= 12 && s.speed > 0);
    await click('#reel');
    const frame = await state();
    const stable = await image();
    assert(frame.shot > 0 && frame.rangeMode === 1 && frame.km === 210);
    await p.waitForTimeout(135);
    assert.equal(stable, await image());
    const activeY = await p.evaluate(() => {
      for (let y = 460; y > 300; y--) if (wasm.energyAt(233, y)) return y - 25;
      return 0;
    });
    assert(activeY);
    await toggle(activeY);
    assert.equal((await state()).shot, frame.shot);
    await click('#reel');
    await p.waitForFunction((f) => s.shot !== f, frame.shot);
    await set('seek', 90);
    assert.equal((await state()).speed, 118);
    const lockedShot = await image();
    await click('#depthMode');
    assert.equal((await state()).depthBoost, 1);
    assert.equal((await state()).shot, 91);
    assert.notEqual(lockedShot, await image());
    await click('#depthMode');
    assert.equal(lockedShot, await image());
    const track = await p.evaluate(() => {
      const a = HaloTrack[0],
        b = HaloTrack[155];
      return [
        HaloTrack.length,
        Math.round((Halo.end + 1) * Halo.frameMs),
        Math.round((b[5] / a[5]) * 100),
        Math.round(a[2] - b[2]),
        HaloTrack.every((row) => row.length === 16 && row.every(Number.isFinite)),
      ];
    });
    assert.deepEqual(track, [167, 5567, 158, 45, true]);
    console.log('PASS recorded lens motion, 30 Hz clock, reversible depth adjustment');
    const dial = await p.locator('#panel').boundingBox();
    await p.mouse.move(dial.x + dial.width / 2, dial.y + dial.height / 2);
    await p.mouse.down();
    await p.mouse.move(dial.x + dial.width * 0.77, dial.y + dial.height * 0.58, { steps: 6 });
    await p.mouse.up();
    const orbit = await state();
    assert(orbit.shot === 91 && orbit.angle === 0 && orbit.lookX < -200 && orbit.lookY < -70);
    assert.notEqual(lockedShot, await image());
    assert.equal(
      await p.locator('.bodypart').evaluate((el) => getComputedStyle(el).transform),
      'matrix(1, 0, 0, 1, 0, 0)',
    );
    await click('#recenterLens');
    assert.equal(lockedShot, await image());
    console.log('PASS drag the 3D model, fixed housing, restore reference camera');
    await p.locator('#seek').press('ArrowRight');
    assert.equal((await state()).speed, 119);
    await set('seek', 166);
    assert.equal((await state()).speed, 223);
    await click('#backToDrive');
    assert.equal((await state()).shot, 0);
    assert.equal((await state()).speed, before.speed);
    assert.equal((await state()).km, before.km);
    await set('speed', 260);
    assert.equal((await state()).speed, 260);
    await scene(1);
    assert((await state()).tiltX > 245);
    await toggle(423);
    await click('#reset');
    await click('#library');
    assert.equal(await p.locator('#toUsb,#usbConnect,#faceFile,#dropZone,#importFace,#sendMotion').count(), 0);
    await click('.cover[data-face="studio.jade"]');
    assert.equal(await currentId(), 'studio.jade');
    console.log('Halo playback, freeze, tap, manual speed, G tilt and no import controls OK');
    const original = await image();
    await toggle();
    const range = await image();
    assert.notEqual(range, original);
    await toggle();
    assert.equal(await image(), original);
    await toggle();
    await set('km', 421);
    assert.notEqual(await image(), range);
    assert.equal((await state()).rangeMode, 1);
    await click('#reset');
    assert.equal((await state()).rangeMode, 0);
    console.log('Percent and range switch both ways, update in place and reset OK');
    const cases = [
      ['正常行驶', 381],
      ['弯道行驶', 381],
      ['倒车', 381],
      ['胎压告警', 418],
      ['车门未关', 381],
      ['充电中', 210],
      ['待机时钟', 356],
      ['驻车高温', 379],
      ['声音频谱', 418],
      ['车内外温度', 418],
      ['减速中', 381],
      ['零速停车', 381],
      ['后备箱', 381],
      ['蓝牙断开'],
      ['连接向导'],
    ];
    assert.deepEqual(
      await p.locator('#rail button').allTextContents(),
      cases.map(([name]) => name),
    );
    assert.equal(await p.textContent('#count'), cases.length + ' 个');
    for (const [i, [name, y]] of cases.entries()) {
      await scene(i);
      const t = await state();
      assert.equal(t.page, name === '连接向导' ? 0 : 6);
      if (y !== undefined) {
        await toggle(y);
        await toggle(y);
      }
    }
    console.log(cases.length, 'scenes OK');
    await tap(233, 321);
    await screen(1);
    await click('#flag button');
    await tap(314, 387);
    await screen(2);
    await tap(233, 321);
    await screen(3);
    await p.waitForSelector('#flag button', { timeout: 5000 });
    await click('#flag button');
    await p.waitForFunction(() => s.page === 4, undefined, { timeout: 3500 });
    await tap(233, 333);
    await screen(6);
    console.log('Guide OK');
    await click('#reset');
    await set('speed', 122);
    await set('soc', 36);
    await set('km', 248);
    await set('power', -61);
    let t = await state();
    assert.deepEqual([t.speed, t.soc, t.km, t.power], [122, 36, 248, -61]);
    await p.getByRole('button', { name: 'P', exact: true }).click();
    assert.equal((await state()).speed, 0);
    await p.getByRole('button', { name: 'D', exact: true }).click();
    await tap(233, 180);
    await screen(7);
    await tap(316, 323);
    await screen(16);
    await tap(233, 299);
    await screen(22);
    await tap(362, 257);
    assert.equal((await state()).swing, 3);
    await tap(314, 325);
    await screen(24);
    await tap(233, 233);
    await screen(22);
    await tap(233, 392);
    await screen(16);
    await tap(150, 163);
    await screen(17);
    await tap(190, 248);
    await tap(305, 319);
    await screen(16);
    assert.equal((await state()).limit, 80);
    await click('#menu');
    await screen(6);
    assert.equal((await state()).tiltEnabled, 0);
    console.log('Menu interaction, presets and trip data OK');
    await click('#reset');
    await click('[data-tab=motion]');
    await set('angle', 77);
    t = await state();
    assert.equal(t.poseAngle, -770);
    await toggle();
    await tap(233, 185);
    await screen(7);
    await tap(150, 143);
    await screen(10);
    await click('#menu');
    await screen(6);
    await click('[data-switch=level]');
    assert.equal((await state()).poseAngle, 0);
    assert.equal((await state()).rangeMode, 1);
    await toggle();
    await tap(233, 185);
    await screen(7);
    await tap(316, 143);
    await screen(11);
    await click('#menu');
    await screen(6);
    await click('[data-switch=level]');
    await set('lateral', 0.42);
    await set('forwardG', -0.31);
    await p.waitForTimeout(600);
    t = await state();
    console.log('3D tilt', t.lateral, t.forwardG, t.tiltX, t.tiltY, t.poseAngle);
    assert(t.tiltX > 0 && t.tiltY > 0);
    await toggle();
    await click('#annotate');
    await tap(231, 167);
    let pin = await p.evaluate(() => notes[0]);
    console.log('Mark', pin);
    assert(Math.abs(pin.ux - 231) <= 4 && Math.abs(pin.uy - 167) <= 4);
    await p.fill('.note textarea', '测试标注');
    await click('#clear');
    assert.equal(await p.locator('.note').count(), 0);
    await click('#clear');
    assert.equal(await p.locator('.note textarea').inputValue(), '测试标注');
    await click('#annotate');
    await click('#reset');
    await click('#drive');
    await p.waitForTimeout(680);
    assert((await state()).speed > 54);
    await toggle();
    assert.equal(await p.evaluate(() => play), 'drive');
    await click('#drive');
    let frozen = await state();
    await p.waitForTimeout(250);
    assert.deepEqual(await state(), frozen);
    await click('#reset');
    await click('[data-tab=alerts]');
    await p.selectOption('#tire', '4');
    assert.equal((await state()).soft, 4);
    await p.selectOption('#door', '16');
    assert.equal((await state()).doors, 16);
    await click('[data-switch=charging]');
    assert.equal((await state()).gear, 0);
    console.log('Alerts, rotation, annotation and driving OK');
    await click('#reset');
    await p.setViewportSize({ width: 390, height: 844 });
    await p.waitForTimeout(180);
    await checkCase();
    const shell = await p.locator('#device').boundingBox();
    const cx = shell.x + shell.width / 2,
      cy = shell.y + shell.height / 2;
    const radius = shell.width * 0.48;
    await p.mouse.move(cx, cy - radius);
    await p.mouse.down();
    await p.mouse.move(cx + radius, cy, { steps: 6 });
    await p.mouse.up();
    assert(Math.abs((await state()).angle - 900) < 5);
    await toggle();
    await click('#reset');
    console.log('PASS housing, glass, screen ratio and drag on the physical case');
    assert.equal((await state()).rangeMode, 0);
    await toggle();
    await toggle();
    await tap(233, 185);
    await screen(7);
    await tap(316, 323);
    await screen(16);
    await click('#annotate');
    await tap(315, 230);
    await p.locator('.note textarea').fill('这里调整间距');
    await click('#annotate');
    console.log('Mobile OK', errors, reqs);
    await click('#reset');
    await click('#library');
    assert.deepEqual(
      await p.locator('#cards .cover').evaluateAll((buttons) => buttons.map((b) => b.dataset.face)),
      presets,
    );
    assert.deepEqual(await p.locator('#cards strong').allTextContents(), ['流光', '墨玉']);
    await click('#closeCollection');
    assert.equal(await currentId(), 'studio.jade');
    await click('#faceNext');
    assert.equal(await currentId(), 'studio.halo');
    await toggle(427);
    await p.keyboard.press('ArrowRight');
    assert.equal(await currentId(), 'studio.jade');
    assert.equal((await state()).rangeMode, 1);
    await toggle();
    await p.keyboard.press('ArrowLeft');
    assert.equal(await currentId(), 'studio.halo');
    await click('#facePrev');
    assert.equal(await currentId(), 'studio.jade');
    await scene(1);
    const litEdge = await p.locator('#panel').evaluate((c) => {
      const data = c.getContext('2d').getImageData(0, 0, c.width, c.height).data;
      for (let i = 0; i < data.length; i += 4) {
        const x = ((i / 4) % c.width) - 232.5,
          y = Math.floor(i / 4 / c.width) - 232.5;
        if (x * x + y * y > 190 * 190 && (data[i] || data[i + 1] || data[i + 2])) return true;
      }
      return false;
    });
    assert(!litEdge, 'Jade must retain a black edge when tilted');
    await checkCase();
    assert.equal(
      await p.locator('.bodypart').evaluate((el) => getComputedStyle(el).transform),
      'matrix(1, 0, 0, 1, 0, 0)',
      'G force must not tilt the housing',
    );
    await click('#reset');
    await click('#library');
    await click('.cover[data-face="studio.halo"]');
    assert.equal((await state()).faceIndex, 0);
    await toggle(427);
    await p.setViewportSize({ width: 1400, height: 888 });
    await set('speed', 132);
    await set('soc', 34);
    await set('km', 278);
    await click('#library');
    await click('.cover[data-face="studio.jade"]');
    t = await state();
    assert.deepEqual([t.faceIndex, t.rangeMode, t.speed, t.soc, t.km], [1, 1, 132, 34, 278]);
    await click('#menu');
    await screen(7);
    await tap(316, 323);
    await tap(320, 299);
    await screen(25);
    // The on-device menu must wrap after the same two faces as the gallery.
    const jadeMenu = await image();
    await tap(394, 173);
    const haloMenu = await image();
    assert.notEqual(haloMenu, jadeMenu);
    await tap(394, 173);
    assert.equal(await image(), jadeMenu);
    await tap(72, 173);
    assert.equal(await image(), haloMenu);
    await tap(150, 257);
    await screen(26);
    await tap(233, 203);
    await screen(25);
    await tap(316, 257);
    await screen(6);
    assert.equal((await state()).faceIndex, 0);
    await click('#library');
    const getFile = async (id) => {
      let download = p.waitForEvent('download');
      await click('#' + id);
      return require('node:fs').readFileSync(await (await download).path(), 'utf8');
    };
    const template = JSON.parse(await getFile('exportFace'));
    assert.equal(template.id, 'my.studio.halo');
    assert.equal(JSON.parse(await getFile('starter')).id, 'studio.summer');
    assert.equal(await p.evaluate(() => typeof importFaceFile), 'undefined');
    await click('#closeCollection');
    await click('#drive');
    await click('#library');
    await click('.cover[data-face="studio.jade"]');
    assert.equal(await p.evaluate(() => play), 'drive');
    await click('#drive');
    await click('#reset');
    await set('speed', 85);
    await set('power', -31);
    assert.equal((await state()).faceIndex, 1);
    await toggle();
    await click('#library');
    await click('.cover[data-face="studio.jade"]');
    await click('#reset');
    await scene(1);
    const curved = await state();
    assert(curved.tiltX > 245 && curved.tiltY === 0 && curved.faceIndex === 1);
    await click('#tilt');
    const waitTilt = async (fn) => p.waitForFunction(fn, undefined, { timeout: 10000 });
    await waitTilt(() => s.tiltX < -170);
    await waitTilt(() => s.tiltX > 170);
    await waitTilt(() => s.tiltY < -170);
    await waitTilt(() => s.tiltY > 170);
    await click('#tilt');
    await waitTilt(() => !s.tiltX && !s.tiltY);
    await set('lateral', 0.5);
    await set('forwardG', -0.48);
    await waitTilt(() => s.tiltX > 180 && s.tiltY > 180);
    await p.waitForTimeout(350);
    t = await state();
    assert(Math.abs(Math.hypot(t.tiltX, t.tiltY) - 340) < 1);
    await toggle();
    await click('[data-tab=alerts]');
    await p.selectOption('#tire', '4');
    t = await state();
    assert.deepEqual([t.tiltX, t.tiltY, t.tiltEnabled], [0, 0, 0]);
    await p.selectOption('#tire', '0');
    await waitTilt(() => s.tiltEnabled && s.tiltX > 100);
    await click('[data-tab=motion]');
    await click('[data-segments=swing] button:first-child');
    t = await state();
    assert.deepEqual([t.tiltX, t.tiltY, t.tiltEnabled], [0, 0, 0]);
    console.log(
      'PASS built-in face, 3D demo four directions, release to center, combined cap, pressure warning, off',
    );
    console.log(
      'PASS gallery, mobile selection, native menu, export, no import or Web Serial, driving continuity',
    );
    assert.equal(reqs.length, 0);
    assert.equal(errors.length, 0);
  } finally {
    await browser.close();
  }
})().catch((e) => {
  console.error(e.stack);
  process.exitCode = 1;
});
