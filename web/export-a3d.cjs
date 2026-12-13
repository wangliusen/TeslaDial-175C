// node web/export-a3d.cjs file.html directory
// Capture two renders of each actual UI pose. No pre-rendered dial frames.
const { chromium } = require('playwright');
const fs = require('node:fs'),
  path = require('node:path'),
  os = require('node:os');
const { pathToFileURL } = require('node:url');
const { execFileSync } = require('node:child_process');
(async () => {
  const dir = path.resolve(process.argv[3]);
  fs.mkdirSync(dir, { recursive: true });
  const output = path.join(dir, 'TeslaDial-流光-A3D对比');
  const browser = await chromium.launch({
    headless: true,
    executablePath: process.env.CHROME_PATH,
  });
  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'td-halo-'));
  try {
    const page = await browser.newPage({ reducedMotion: 'reduce' });
    await page.goto(pathToFileURL(process.argv[2]).href + '#a3d');
    await page.waitForSelector('#loading[hidden]', { state: 'attached', timeout: 6000 });
    await page.evaluate(() => {
      const width = 1440,
        height = 900,
        cx = [385, 1055],
        cy = 420,
        diameter = 602;
      const ink = '#ecf1f7',
        mute = '#a7b6c7',
        blue = '#80d9ff',
        green = '#74ebc0';
      const sheet = document.createElement('canvas');
      sheet.width = width;
      sheet.height = height;
      const c = sheet.getContext('2d', { alpha: false, willReadFrequently: true });
      const bg = c.createRadialGradient(width * 0.42, 205, 85, width * 0.47, 346, 890);
      bg.addColorStop(0, '#2f373e');
      bg.addColorStop(0.66, '#161a20');
      bg.addColorStop(1, '#0b0e11');
      c.fillStyle = bg;
      c.fillRect(0, 0, width, height);
      const label = (
        s,
        x,
        y,
        size,
        color,
        weight = 500,
        align = 'center',
        font = '"PingFang SC",Arial,sans-serif',
      ) => {
        c.textAlign = align;
        c.fillStyle = color;
        c.font = weight + ' ' + size + 'px ' + font;
        c.fillText(s, x, y);
      };
      const stroke = (x, y, dx, dy, tint, w = 1) => {
        c.beginPath();
        c.moveTo(x, y);
        c.lineTo(x + dx, y + dy);
        c.lineWidth = w;
        c.strokeStyle = tint;
        c.lineCap = 'round';
        c.stroke();
      };
      const dot = (x, y, r, fill) => {
        c.fillStyle = fill;
        c.beginPath();
        c.arc(x, y, r, 0, Math.PI * 2);
        c.fill();
      };
      for (const [i, x] of cx.entries()) {
        c.save();
        c.shadowColor = '#000c';
        c.shadowBlur = 48;
        c.shadowOffsetY = 21;
        dot(x, cy, diameter / 2 - 5, '#010205');
        c.restore();
        drawDevice(c, panel, x, cy, diameter);
        label(i ? '流光  /  A3D 混合版' : '流光  /  原版', x, 74, 35, i ? green : ink, 600);
      }
      const background = document.createElement('canvas');
      background.width = width;
      background.height = height;
      background.getContext('2d').drawImage(sheet, 0, 0);
      const gauge = (x, name, g, neg, pos, color) => {
        const value = Math.abs(g) < 5 ? '0.00' : (g > 0 ? '+' : '') + formatG(g);
        label(name, x - 195, 811, 26, mute, 500, 'left');
        if (Math.abs(g) > 25) label(g < 0 ? neg : pos, x - 113, 811, 26, color, 600, 'left');
        label(value + ' g', x + 195, 811, 34, ink, 500, 'right', 'Menlo,monospace');
        const d = (g * 195) / 500;
        stroke(x - 195, 850, 390, 0, '#424b52', 6);
        stroke(x, 850, d, 0, color, 6);
        stroke(x, 841, 0, 18, '#c6d4de', 3);
        dot(x + d, 850, 8, color);
      };
      choose(0);
      change('swing', 3);
      paused = true;
      window.capturePair = (i) => {
        const t = i / 30;
        tm += 1000 / 30;
        const sample = wasm.preview(Math.round(t * 1000));
        s.lateral = (sample >>> 12) - 1000;
        s.forwardG = (sample & 4095) - 1000;
        // Integral of the second half's sinusoidal acceleration in km/h.
        s.speed = 88 + (t < 4 ? 0 : Math.round(9.44 * (1 - Math.cos(((t - 4) * Math.PI) / 2))));
        c.drawImage(background, 0, 0);
        const r = (diameter * screenFraction) / 2;
        let pose;
        for (const [mode, x] of cx.entries()) {
          useA3D = !!mode;
          render(11);
          const state = [s.speed, s.gear, s.tiltX, s.tiltY, s.soc, s.rangeMode, tm].join('/');
          if (
            !s.tiltEnabled ||
            s.shot ||
            s.angle ||
            !wasm.hasProjectedSurface() ||
            useA3D !== !!mode ||
            (mode && (pose !== state || !wasm.haloTriangles()))
          )
            throw Error('Inconsistent frame ' + i);
          pose = state;
          c.save();
          c.beginPath();
          c.arc(x, cy, r, 0, Math.PI * 2);
          c.clip();
          c.imageSmoothingQuality = 'high';
          c.drawImage(panel, x - r, cy - r, r * 2, r * 2);
          c.restore();
        }
        gauge(cx[0], '横向', s.lateral, '左转', '右转', blue);
        gauge(cx[1], '纵向', s.forwardG, '减速', '加速', green);
        return sheet.toDataURL('image/jpeg', 0.98).split(',')[1];
      };
    });
    for (let i = 0; i < 240; ++i) {
      const frame = await page.evaluate((i) => window.capturePair(i), i);
      fs.writeFileSync(path.join(tmp, i + '.jpg'), Buffer.from(frame, 'base64'));
    }
    const encode = (...args) =>
      execFileSync('ffmpeg', [
        '-hide_banner',
        '-loglevel',
        'error',
        '-y',
        '-framerate',
        '30',
        '-i',
        path.join(tmp, '%d.jpg'),
        '-an',
        ...args,
      ]);
    encode(
      '-c:v',
      'libx264',
      '-crf',
      '14',
      '-pix_fmt',
      'yuv420p',
      '-movflags',
      '+faststart',
      output + '.mp4',
    );
    encode(
      '-filter_complex',
      'fps=15,scale=768:-2:flags=lanczos,split[a][b];[a]palettegen=max_colors=256:reserve_transparent=0[p];[b][p]paletteuse=dither=bayer:bayer_scale=4:diff_mode=rectangle',
      '-loop',
      '0',
      output + '.gif',
    );
    console.log('PASS 240 matched frames', output);
  } finally {
    await browser.close();
    fs.rmSync(tmp, { force: true, recursive: true });
  }
})().catch((e) => {
  console.error(e);
  process.exitCode = 1;
});
