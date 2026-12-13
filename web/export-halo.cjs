// Re-render the vector dial for comparison at 30 fps, plus a smaller loop in the product shell.
// Usage: node web/export-halo.cjs path/to/TeslaDial.html output-directory [reference.mp4]
const { chromium } = require('playwright');
const fs = require('node:fs'),
  path = require('node:path'),
  os = require('node:os');
const { pathToFileURL } = require('node:url');
const { execFileSync } = require('node:child_process');
const destination = path.resolve(process.argv[3]);
const reference = process.argv[4];
const temp = fs.mkdtempSync(path.join(os.tmpdir(), 'tesladial-halo-'));
fs.mkdirSync(destination, { recursive: true });
(async () => {
  const browser = await chromium.launch({
    headless: true,
    executablePath: process.env.CHROME_PATH,
  });
  try {
    const p = await browser.newPage({ reducedMotion: 'reduce' });
    await p.goto(pathToFileURL(process.argv[2]).href);
    await p.waitForSelector('#loading[hidden]', { state: 'attached', timeout: 5000 });
    const last = await p.evaluate(() => {
      switchFace(library.findIndex((f) => f.id === 'studio.halo'));
      beginReel(true);
      function canvas(n) {
        const c = document.createElement('canvas');
        c.width = c.height = n;
        return c.getContext('2d', { willReadFrequently: true });
      }
      const flat = canvas(1620),
        sharp = canvas(1080);
      const deviceFrame = canvas(1080),
        base = canvas(1080);
      const stage = base.createRadialGradient(390, 199, 55, 540, 490, 815);
      stage.addColorStop(0, '#353a41');
      stage.addColorStop(0.56, '#1d2127');
      stage.addColorStop(1, '#090c10');
      base.fillStyle = stage;
      base.fillRect(0, 0, 1080, 1080);
      base.shadowColor = '#000b';
      base.shadowBlur = 47;
      base.shadowOffsetY = 34;
      base.fillStyle = '#090a0d';
      base.beginPath();
      base.arc(540, 522, 461, 0, Math.PI * 2);
      base.fill();
      function deviceUrl() {
        deviceFrame.drawImage(base.canvas, 0, 0);
        drawDevice(deviceFrame, panel, 540, 522, 942);
        return deviceFrame.canvas.toDataURL();
      }
      // Exercise the manual view at one fixed speed, so parallax is easy to inspect.
      window.captureOrbit = (phase) => {
        setShot(90);
        const pose = Halo.viewAngles(s);
        const t = phase * Math.PI * 2;
        s.lookX = Math.round(10 * (32 * Math.sin(t + 0.68) - pose.yaw));
        s.lookY = Math.round(10 * (36 + 15 * Math.cos(t) - pose.pitch));
        render();
        return deviceUrl();
      };
      window.captureShot = (frame) => {
        s.depthBoost = 0;
        setShot(frame);
        render();
        const v = { ...s, gear: 'D', range: s.rangeMode };
        Halo.draw(flat, library[s.faceIndex], v, true);
        Halo.develop(flat.canvas, sharp, v, true);
        const urls = [sharp.canvas.toDataURL(), deviceUrl()];
        s.depthBoost = 1;
        render();
        urls.push(deviceUrl());
        s.depthBoost = 0;
        return urls;
      };
      return Halo.end;
    });
    const save = (name, url) =>
      fs.writeFileSync(path.join(temp, name + '.png'), Buffer.from(url.split(',')[1], 'base64'));
    if (reference) {
      save(
        'labels',
        await p.evaluate(() => {
          const c = document.createElement('canvas');
          c.width = 1440;
          c.height = 720;
          const ctx = c.getContext('2d');
          ctx.fillStyle = '#25262c';
          ctx.fillRect(719, 48, 2, 624);
          ctx.fillStyle = '#d4d7de';
          ctx.font = '500 29px "PingFang SC", sans-serif';
          ctx.textAlign = 'center';
          ctx.fillText('原视频', 360, 680);
          ctx.fillText('流光  /  网页重绘', 1080, 680);
          return c.toDataURL();
        }),
      );
    }
    for (let f = 0; f <= last; f++) {
      const [reel, physical, enhanced] = await p.evaluate((i) => window.captureShot(i), f);
      save('reel' + f, reel);
      save('device' + f, physical);
      save('enhanced' + f, enhanced);
    }
    // Seeking to frame zero after the sweep must be pixel-identical to a cold start.
    const repeat = await p.evaluate(() => window.captureShot(0));
    for (const [i, name] of ['reel0', 'device0', 'enhanced0'].entries()) {
      const original = fs.readFileSync(path.join(temp, name + '.png'));
      if (!original.equals(Buffer.from(repeat[i].split(',')[1], 'base64')))
        throw Error('Frame history leaked into ' + name);
    }
    for (let i = 0; i < 88; i++)
      save('orbit' + i, await p.evaluate((x) => window.captureOrbit(x), i / 88));
  } finally {
    await browser.close();
  }
  const ffmpeg = (name, rate, args) =>
    execFileSync(
      'ffmpeg',
      [
        '-hide_banner',
        '-loglevel',
        'error',
        '-y',
        '-framerate',
        String(rate),
        '-i',
        path.join(temp, name + '%d.png'),
        ...args,
      ],
      { stdio: 'inherit' },
    );
  const video = [
    '-an',
    '-c:v',
    'libx264',
    '-pix_fmt',
    'yuv420p',
    '-crf',
    '14',
    '-preset',
    'medium',
    '-movflags',
    '+faststart',
  ];
  const reel = path.join(destination, 'TeslaDial-流光-镜头演示.mp4');
  ffmpeg('reel', 30, [...video, reel]);
  ffmpeg('enhanced', 30, [...video, path.join(destination, 'TeslaDial-流光-增强3D.mp4')]);
  // Both sides use the same 720 × 720 crop and presentation timestamps.
  if (reference) {
    const compare = path.join(destination, 'TeslaDial-流光-同步对比');
    execFileSync('ffmpeg', [
      '-v',
      'error',
      '-y',
      '-i',
      reference,
      '-i',
      reel,
      '-i',
      path.join(temp, 'labels.png'),
      '-filter_complex',
      '[0:v]trim=end_frame=167,crop=720:720:0:280,setpts=PTS-STARTPTS[a];' +
        '[1:v]scale=720:720:flags=lanczos,setpts=PTS-STARTPTS[b];' +
        '[a][b]hstack=shortest=1[pair];[pair][2:v]overlay',
      '-frames:v',
      '167',
      ...video,
      compare + '.mp4',
    ]);
    execFileSync('ffmpeg', [
      '-v',
      'error',
      '-y',
      '-i',
      compare + '.mp4',
      '-filter_complex',
      'scale=864:-1:flags=lanczos,split[a][b];[a]palettegen=reserve_transparent=0[p];[b][p]paletteuse=dither=bayer:bayer_scale=4',
      '-loop',
      '0',
      compare + '.gif',
    ]);
  }
  for (const [key, fps, title] of [
    ['device', 30, '圆屏预览'],
    ['orbit', 20, '立体视角'],
  ])
    ffmpeg(key, fps, [
      '-filter_complex',
      'scale=500:-1:flags=lanczos,split[a][b];[a]palettegen=max_colors=256:reserve_transparent=0[p];[b][p]paletteuse=dither=bayer:bayer_scale=4:diff_mode=rectangle',
      '-loop',
      '0',
      path.join(destination, 'TeslaDial-流光-' + title + '.gif'),
    ]);
})()
  .catch((e) => {
    console.error(e);
    process.exitCode = 1;
  })
  .finally(() => fs.rmSync(temp, { recursive: true, force: true }));
