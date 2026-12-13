// node web/export-drive.cjs path/to/simulator.html output-directory
// Render the actual 466 px panel, including its WebAssembly motion filter.
const { chromium } = require('playwright');
const fs = require('node:fs');
const path = require('node:path');
const os = require('node:os');
const { pathToFileURL } = require('node:url');
const { execFileSync } = require('node:child_process');
const folder = path.resolve(process.argv[3]);
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'tesladial-drive-'));
const output = path.join(folder, 'TeslaDial-流光-G值行车');
fs.mkdirSync(folder, { recursive: true });

async function exportRide() {
  const browser = await chromium.launch({
    headless: true,
    executablePath: process.env.CHROME_PATH,
  });
  try {
    const p = await browser.newPage({ reducedMotion: 'reduce' });
    await p.goto(pathToFileURL(process.argv[2]).href + '#gdrive');
    await p.waitForSelector('#loading[hidden]', { state: 'attached', timeout: 5000 });
    await p.evaluate(() => {
      const surface = document.createElement('canvas');
      surface.width = 960;
      surface.height = 1080;
      const c = surface.getContext('2d', { alpha: false, willReadFrequently: true });
      const bg = c.createRadialGradient(438, 306, 90, 458, 410, 745);
      bg.addColorStop(0, '#2a3037');
      bg.addColorStop(0.58, '#15191e');
      bg.addColorStop(1, '#090b0e');
      c.fillStyle = bg;
      c.fillRect(0, 0, 960, 1080);
      c.save();
      c.fillStyle = '#020304';
      c.shadowColor = '#000b';
      c.shadowBlur = 54;
      c.shadowOffsetY = 25;
      c.beginPath();
      c.arc(480, 454, 409, 0, Math.PI * 2);
      c.fill();
      c.restore();
      drawDevice(c, panel, 480, 454, 834);
      const base = document.createElement('canvas');
      base.width = 960;
      base.height = 1080;
      base.getContext('2d').drawImage(surface, 0, 0);
      function axis(x, name, value, direction, color) {
        const t = Math.max(-1, Math.min(1, value / 500));
        c.textAlign = 'left';
        c.fillStyle = '#b7c2cc';
        c.font = '500 28px "PingFang SC",sans-serif';
        c.fillText(name, x - 168, 957);
        c.fillStyle = color;
        if (Math.abs(value) >= 25) c.fillText(direction, x - 93, 957);
        c.fillStyle = '#f7f9fb';
        c.textAlign = 'right';
        c.font = '500 35px "SF Mono",Menlo,monospace';
        c.fillText(
          (value >= 5 ? '+' : '') + (Math.abs(value) < 5 ? '0.00' : formatG(value)) + ' g',
          x + 169,
          957,
        );
        c.lineCap = 'round';
        c.lineWidth = 6;
        c.strokeStyle = '#394149';
        c.beginPath();
        c.moveTo(x - 166, 1000);
        c.lineTo(x + 166, 1000);
        c.stroke();
        c.strokeStyle = color;
        c.beginPath();
        c.moveTo(x, 1000);
        c.lineTo(x + t * 166, 1000);
        c.stroke();
        c.fillStyle = '#d6dee8';
        c.fillRect(x - 1.5, 990, 3, 20);
        c.fillStyle = color;
        c.beginPath();
        c.arc(x + t * 166, 1000, 8, 0, Math.PI * 2);
        c.fill();
      }
      window.frameAt = ([i, short]) => {
        const ms = (i * 1000) / 30;
        if (i === 0) {
          choose(0);
          if (short) change('swing', 3);
          $(short ? 'tilt' : 'drive').click();
          paused = true; // Use the virtual clock rather than wall time while exporting.
        }
        tm += 1000 / 30;
        if (short) {
          const force = wasm.preview(Math.round(ms));
          s.lateral = (force >>> 12) - 1000;
          s.forwardG = (force & 4095) - 1000;
        } else driveFrame(ms);
        render();
        if (s.shot || s.angle || s.gear !== 3 || !s.tiltEnabled)
          throw Error('Invalid driving pose');
        c.drawImage(base, 0, 0);
        const r = (834 * screenFraction) / 2;
        c.save();
        c.beginPath();
        c.arc(480, 454, r, 0, Math.PI * 2);
        c.clip();
        c.imageSmoothingQuality = 'high';
        c.drawImage(panel, 480 - r, 454 - r, r * 2, r * 2);
        c.restore();
        axis(267, '横向', s.lateral, s.lateral < 0 ? '左转' : '右转', '#6ee9ff');
        axis(693, '纵向', s.forwardG, s.forwardG < 0 ? '减速' : '加速', '#79efb3');
        return surface.toDataURL('image/jpeg', 0.97).split(',')[1];
      };
    });
    for (const [prefix, count] of [
      ['drive', 600],
      ['axes', 240],
    ]) {
      for (let i = 0; i < count; i++) {
        const frame = await p.evaluate((args) => window.frameAt(args), [i, prefix === 'axes']);
        fs.writeFileSync(path.join(tmp, prefix + i + '.jpg'), Buffer.from(frame, 'base64'));
      }
      console.log('Rendered', prefix, count);
    }
    function encode(prefix, ...args) {
      execFileSync('ffmpeg', [
        '-loglevel',
        'error',
        '-y',
        '-framerate',
        '30',
        '-i',
        path.join(tmp, prefix + '%d.jpg'),
        '-an',
        ...args,
      ]);
    }
    encode(
      'drive',
      '-c:v',
      'libx264',
      '-pix_fmt',
      'yuv420p',
      '-crf',
      '14',
      '-movflags',
      '+faststart',
      output + '.mp4',
    );
    encode(
      'axes',
      '-filter_complex',
      'fps=20,scale=480:-2:flags=lanczos,split[a][b];[a]palettegen=max_colors=256:reserve_transparent=0[p];[b][p]paletteuse=dither=bayer:bayer_scale=4:diff_mode=rectangle',
      '-loop',
      '0',
      output + '.gif',
    );
  } finally {
    await browser.close();
    fs.rmSync(tmp, { force: true, recursive: true });
  }
}
exportRide().catch((e) => {
  console.error(e);
  process.exitCode = 1;
});
