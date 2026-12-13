// node web/check-drive.cjs path/to/the --drive standalone HTML
const { chromium } = require('playwright');
const { pathToFileURL } = require('node:url');
const assert = require('node:assert/strict');
(async () => {
  const b = await chromium.launch({ headless: true, executablePath: process.env.CHROME_PATH });
  try {
    const p = await b.newPage({
      viewport: { width: 1440, height: 900 },
      reducedMotion: 'no-preference',
    });
    const errors = [];
    p.on('pageerror', (e) => errors.push(e.message));
    p.on('request', (r) => {
      if (/^https?:/.test(r.url())) errors.push(r.url());
    });
    p.setDefaultTimeout(6000);
    const ready = () => p.waitForSelector('#loading[hidden]', { state: 'attached' });
    const click = (selector) => p.locator(selector).first().click();
    const until = (fn) => p.waitForFunction(fn);
    await p.goto(pathToFileURL(process.argv[2]).href);
    await ready();
    const facing = () =>
      p.evaluate(() => {
        const { yaw, pitch, shiftX, shiftY } = Halo.driveLens(s);
        return [play, s.lateral, s.forwardG, yaw, pitch, shiftX, shiftY, s.angle];
      });
    const front = ['', 0, 0, 0, 0, 0, 0, 0];
    assert.deepEqual(await facing(), front);
    const initialFrame = await p.evaluate(() => panel.toDataURL());
    await p.waitForTimeout(450);
    assert.deepEqual(await facing(), front);
    assert(initialFrame === (await p.evaluate(() => panel.toDataURL())));
    const bounds = await p.evaluate(() => {
      const pixels = ctx.getImageData(0, 0, 466, 466).data;
      let top = 466,
        edge = 0;
      for (let y = 0; y < 466; y++)
        for (let x = 0; x < 466; x++) {
          const i = (y * 466 + x) * 4;
          if (Math.max(pixels[i], pixels[i + 1], pixels[i + 2]) < 150) continue;
          top = Math.min(top, y);
          edge = Math.max(edge, Math.hypot(x - 232.5, y - 232.5));
        }
      return { top, edge };
    });
    assert(bounds.top >= 4 && bounds.top <= 10 && bounds.edge > 229 && bounds.edge < 233);
    console.log('PASS centred full dial with no autoplay', bounds);
    await click('#drive');
    await until(() => s.forwardG > 75 && s.tiltY < 0);
    assert.deepEqual(
      await p.evaluate(() => [
        library[s.faceIndex].id,
        activeTab,
        play,
        s.gear,
        s.swing,
        s.shot,
        s.angle,
        s.rangeMode,
        s.km,
      ]),
      ['studio.halo', 'motion', 'drive', 3, 2, 0, 0, 0, 356],
    );
    await click('[data-segments=swing] button:last-child');
    await until(() => play === 'drive' && s.swing === 3 && s.tiltY < -70);
    await click('#drive');
    const pausedFrame = await p.evaluate(() => panel.toDataURL());
    await p.waitForTimeout(160);
    assert(
      pausedFrame === (await p.evaluate(() => panel.toDataURL())),
      'pause must preserve the camera pose',
    );
    for (const width of [320, 390, 768, 900, 1440]) {
      await p.setViewportSize({ width, height: 900 });
      const layout = await p.evaluate(() => {
        const label = $('tiltLabel').getBoundingClientRect(),
          angle = $('tiltMeter').getBoundingClientRect();
        const flag = $('flag').getBoundingClientRect(),
          caseBox = device.getBoundingClientRect();
        return [
          document.documentElement.scrollWidth - innerWidth,
          angle.left - label.right,
          caseBox.left,
          innerWidth - caseBox.right,
          flag.width,
          flag.height,
        ];
      });
      console.log('Layout', width, layout.map(Math.round));
      assert(
        layout[0] <= 0 && layout[1] >= 0 && layout[2] >= 0 && layout[3] >= -1 && layout[4] > 0,
      );
    }
    await click('#drive');
    await until(() => play === 'drive' && s.forwardG > 90);
    const states = await p.evaluate(() => {
      choose(0);
      const snapshots = [];
      for (const t of [0, 2500, 6000, 10000, 15500, 19500]) {
        driveFrame(t);
        for (let i = 0; i < 10; i++) {
          tm += 61;
          render();
        }
        const { yaw, pitch, shiftX } = Halo.driveLens(s);
        snapshots.push([
          yaw,
          pitch,
          shiftX,
          s.angle,
          s.speed,
          s.tiltEnabled,
          device.style.getPropertyValue('--a'),
        ]);
      }
      return snapshots;
    });
    console.log(
      'Drive poses',
      states.map((row) => row.slice(0, 5).map((v) => +v.toFixed(1))),
    );
    const [neutral, acc, left, right, brake, center] = states;
    assert.deepEqual(neutral, center);
    assert.deepEqual(neutral.slice(0, 4), [0, 0, 0, 0]);
    assert(acc[1] < neutral[1] && neutral[1] < brake[1]);
    assert(left[0] < -20 && right[0] > 20 && left[2] > 0 && right[2] < 0);
    assert(states.every((r) => !r[3] && r[5] && r[6] === '0deg'));
    const tests = await p.evaluate(() => {
      choose(0);
      function settle() {
        for (let i = 0; i < 10; i++) {
          tm += 63;
          render();
        }
      }
      change('angle', 550);
      change('swing', 3);
      change('speed', 260);
      change('lateral', 550);
      change('forwardG', -560);
      settle();
      const strong = { ...s };
      const energy = wasm.project(233, 390);
      const active = wasm.energyAt(energy >>> 16, energy & 65535);
      const limits = [];
      for (const [k, v] of [
        ['door', 2],
        ['tire', 4],
        ['limit', 80],
        ['gear', 1],
        ['speed', 0],
        ['swing', 0],
      ]) {
        choose(0);
        change('lateral', 420);
        settle();
        change(k, v);
        limits.push([s.tiltX, s.tiltY, s.tiltEnabled]);
      }
      choose(0);
      change('angle', 550);
      $('drive').click();
      driveFrame(6000);
      render();
      return { strong, active, limits, angle: s.angle };
    });
    assert(tests.strong.tiltX > 200 && tests.strong.tiltY > 200);
    assert(Math.abs(Math.hypot(tests.strong.tiltX, tests.strong.tiltY) - 340) < 1);
    assert(tests.active && tests.angle === 550);
    assert(tests.limits.every((group) => group.every((v) => !v)));
    await click('#reel');
    await until(() => s.shot > 2);
    assert.equal(await p.evaluate(() => TeslaDial.setG(0.3, 0.2)), false);
    await click('#drive');
    assert.deepEqual(await p.evaluate(() => [s.shot, s.rangeMode, s.km, s.angle, play]), [
      0,
      0,
      356,
      550,
      'drive',
    ]);
    await p.evaluate(() => {
      choose(0);
      tab('motion');
    });
    const valid = await p.evaluate(() => [
      TeslaDial.setG(NaN, 0),
      TeslaDial.setG(0, Infinity),
      TeslaDial.setG('0.3', 0),
      TeslaDial.setG(0, 0),
    ]);
    assert.deepEqual(valid, [false, false, false, true]);
    await p.evaluate(() => {
      window.stream = setInterval(() => TeslaDial.setG(-0.4, 0.26), 30);
    });
    await until(() => s.tiltX < -150 && s.tiltY < -85);
    assert.deepEqual(await p.evaluate(() => [s.lateral, s.forwardG, s.angle]), [-400, 260, 0]);
    await p.evaluate(() => clearInterval(window.stream));
    await until(() => !s.lateral && !s.forwardG && !s.tiltX && !s.tiltY);
    assert.deepEqual(await facing(), front);
    assert(
      initialFrame === (await p.evaluate(() => panel.toDataURL())),
      'must return to the initial face',
    );
    await p.evaluate(() => {
      change('gear', 1);
    });
    assert(!(await p.evaluate(() => TeslaDial.setG(0.32, 0))));
    await p.emulateMedia({ reducedMotion: 'reduce' });
    await p.reload();
    await ready();
    assert.deepEqual(await p.evaluate(() => [play, s.speed, s.angle, activeTab]), [
      '',
      88,
      0,
      'motion',
    ]);
    assert.deepEqual(errors, []);
    console.log(
      'PASS G input, pause, combined limit, alerts, case, projection, timeout and reduced motion',
    );
  } finally {
    await b.close();
  }
})().catch((e) => {
  console.error(e);
  process.exitCode = 1;
});
