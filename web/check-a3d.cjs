// node web/check-a3d.cjs path/to/--a3d.html [optional directory for raw timings]
const { chromium } = require('playwright');
const assert = require('node:assert/strict');
const fs = require('node:fs'),
  path = require('node:path');
const { pathToFileURL } = require('node:url');
(async () => {
  const browser = await chromium.launch({
    headless: true,
    executablePath: process.env.CHROME_PATH,
  });
  try {
    const p = await browser.newPage({
      viewport: { width: 1440, height: 900 },
      reducedMotion: 'reduce',
    });
    const errors = [];
    p.on('pageerror', (e) => errors.push(e.message));
    p.on('request', (r) => {
      if (/^https?:/.test(r.url())) errors.push(r.url());
    });
    await p.goto(pathToFileURL(process.argv[2]).href);
    await p.waitForSelector('#loading[hidden]', { state: 'attached', timeout: 5000 });
    const read = () =>
      p.evaluate(() => [
        s.speed,
        s.tiltX,
        s.tiltY,
        s.rangeMode,
        s.faceIndex,
        s.angle,
        s.shot,
        s.gear,
        paused,
        play,
        tm,
      ]);
    const frame = () => p.evaluate(() => panel.toDataURL());
    assert.deepEqual(
      await p.evaluate(() => [useA3D, wasm.haloTriangles(), library[s.faceIndex].id]),
      [true, 2178, 'studio.halo'],
    );
    await p.evaluate(() => {
      $('drive').click();
      for (let i = 0; i < 16; i++) {
        tm += 50;
        driveFrame(5200 + i * 50);
        render();
      }
      $('drive').click();
    });
    const before = await read(),
      a3d = await frame();
    assert(before[1] < -100 && before[8]);
    assert((await p.evaluate(() => describe())).includes('A3D'));
    await p.click('#renderOriginal');
    assert.deepEqual(await read(), before);
    assert((await frame()) !== a3d, 'switch must change renderer');
    await p.click('#renderA3D');
    assert.deepEqual(await read(), before);
    assert((await frame()) === a3d, 'switch must preserve the exact pose and pixels');
    await p.click('#measure');
    assert.equal(await p.evaluate(() => window.TeslaDial.setG(0.25, 0.11)), false);
    await p.click('#endBench');
    await p.click('#measure');
    await p.waitForSelector('#testAgain:enabled', { timeout: 30000 });
    const labels = await p.locator('#benchResults').innerText();
    console.log(labels);
    assert.equal(await p.locator('.benchSample').count(), 3);
    if (process.argv[3]) fs.mkdirSync(process.argv[3], { recursive: true });
    if (process.argv[3]) await p.screenshot({ path: path.join(process.argv[3], 'bench.png') });
    await p.keyboard.press('Escape');
    await p.waitForFunction(() => !Comparison.active());
    assert.deepEqual(await read(), before);
    assert((await frame()) === a3d);
    await p.evaluate(() => {
      beginReel(true);
    });
    assert(await p.locator('#rendererChoice').isHidden());
    await p.click('#backToDrive');
    assert(await p.locator('#rendererChoice').isVisible());
    await p.evaluate(() => {
      choose(0);
      paused = true;
      render(11);
    });
    const position = await p.evaluate(() => {
      const e = panel.getBoundingClientRect();
      return [e.x + e.width * 0.5, e.y + (e.height * 427) / 466];
    });
    await p.mouse.click(...position);
    assert.equal((await read())[3], 1);
    await p.mouse.click(...position);
    assert.equal((await read())[3], 0);
    for (const width of [320, 375, 768, 1024, 1440]) {
      await p.setViewportSize({ width, height: 820 });
      assert(
        await p.evaluate(() => {
          const [a, b, c] = [
            document.querySelector('#control h1'),
            $('rendererChoice'),
            $('reset'),
          ].map((x) => x.getBoundingClientRect());
          return (
            a.right <= b.left &&
            b.right <= c.left &&
            b.width > 108 &&
            document.documentElement.scrollWidth <= innerWidth
          );
        }),
        'renderer controls overlap at ' + width,
      );
    }
    await p.evaluate(() => {
      paused = true;
      switchFace(library.findIndex((v) => v.id === 'studio.jade'));
    });
    assert(await p.locator('#rendererChoice').isHidden());
    await p.evaluate(() => {
      switchFace(library.findIndex((v) => v.id === 'studio.halo'));
      choose(0);
      paused = true;
    });
    assert(await p.locator('#rendererChoice').isVisible());
    if (process.argv[3]) {
      const frames = await p.evaluate(() =>
        Comparison.measure(
          144,
          () => {},
          () => false,
        ),
      );
      console.table(frames.map(({ median, p95 }) => ({ median, p95 })));
      fs.writeFileSync(
        path.join(process.argv[3], 'timings.json'),
        JSON.stringify(
          {
            browser: browser.version(),
            arch: process.arch,
            platform: process.platform,
            units: 'ms',
            paths: ['original_932', 'original_466', 'a3d_466'],
            frames,
          },
          null,
          2,
        ),
      );
    }
    // Refuse to silently label the JS renderer as A3D on an allocation failure.
    await p.evaluate(() => {
      PreviewFace.a3d = () => 0;
      render(11);
    });
    assert.deepEqual(
      await p.evaluate(() => [useA3D, $('renderOriginal').getAttribute('aria-pressed')]),
      [false, 'true'],
    );
    assert.deepEqual(errors, []);
    console.log('PASS A3D hybrid, fallback, frozen pose, local timing, touches, reel and layout');
  } finally {
    await browser.close();
  }
})().catch((e) => {
  console.error(e);
  process.exitCode = 1;
});
