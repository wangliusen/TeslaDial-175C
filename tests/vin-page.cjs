// Offline test of the exact firmware form. No traffic leaves the browser.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { chromium } = require('playwright');
const token = '11112222333344445555666677778888';
const page = fs.readFileSync(path.join(__dirname, '../main/vin.html'), 'utf8').replace('@@TOKEN@@', token);
(async () => {
  const browser = await chromium.launch({headless:true, executablePath:process.env.CHROME_PATH});
  try {
    for (const width of [320, 390, 430]) {
      const p = await browser.newPage({viewport:{width,height:720}, isMobile:true, hasTouch:true});
      let requests = [], errors = [];
      p.on('pageerror', e => errors.push(e.message));
      await p.route('**/*', async r => {
        const req = r.request();
        requests.push([req.method(), req.url(), req.postData()]);
        await r.fulfill({ contentType:'text/html; charset=utf-8', body:req.method()==='GET' ? page : 'received' });
      });
      await p.goto('http://192.168.4.1/');
      const v = p.locator('#vin');
      for (const value of ['VIN', 'LRWYGCEK0PC12345O', 'LRWYGCEK0PC12345I', 'LRWYGCEK0PC12345Q', 'LRWYGCEK0PC1234567']) {
        await v.fill(value);
        assert.ok(await p.isDisabled('#send'));
      }
      await v.fill('ＬｒＷ ygcek0-pc 123456');
      assert.equal(await v.inputValue(), 'LRWYGCEK0PC123456');
      assert.ok(await p.isEnabled('#send'));
      assert.ok(await p.evaluate(() => document.documentElement.scrollWidth <= innerWidth));
      if (width===390 && process.argv[2]) await p.screenshot({path:process.argv[2]});
      await p.click('#send');
      await p.waitForURL('http://192.168.4.1/vin');
      assert.deepEqual(errors, []);
      assert.deepEqual(requests, [['GET', 'http://192.168.4.1/', null],
        ['POST', 'http://192.168.4.1/vin', 'token=' + token + '&vin=LRWYGCEK0PC123456']]);
      await p.close();
      console.log('PASS local VIN page ' + width + ' px, format checks and form body');
    }
  } finally { await browser.close() }
})().catch(e=>{console.error(e); process.exitCode=1});
