'use strict';
const keys = __FIELDS__;
const startReel =
  ['#halo', '#halo3d'].includes(location.hash) || (__START_REEL__ && !location.hash);
const startA3D = location.hash === '#a3d' || (__START_A3D__ && !location.hash);
let useA3D = startA3D;
const startDrive = startA3D || location.hash === '#gdrive' || (__START_DRIVE__ && !location.hash);
const faces = [
  '欢迎页',
  '输入 VIN',
  '核对车辆',
  '配对中',
  '连接成功',
  '连接异常',
  '行车表盘',
  '表盘菜单',
  '车辆连接',
  '亮度',
  '行程',
  '胎压',
  '充电',
  '解除绑定',
  '门舱',
  '车内外温度',
  '表盘设置',
  '超速提醒',
  '高温提醒',
  '行车下栏',
  '声音频谱',
  '待机时钟',
  '回正与倾斜',
  '方向校准',
  '模拟倾斜',
  '切换表盘',
  '预览表盘',
  '', '', // Retired pages 27 and 28
  '手机录入', '时间与休眠', '调整时间', '休眠预览', '自动调光', '表盘配色', '配色预览',
];
const initial = {
  gear: 3,
  speed: 88,
  power: 17,
  soc: 72,
  rangeMode: 0,
  faceIndex: 0,
  km: 356,
  footer: 0,
  limit: 0,
  heat: 45,
  cabin: 24,
  outside: 17,
  doors: 0,
  soft: 0,
  hard: 0,
  fl: 282,
  fr: 280,
  rl: 285,
  rr: 283,
  charging: 0,
  chargeKw: 62,
  chargeMin: 28,
  heater: 0,
  idle: 0,
  clockFace: 1,
  minute: 624,
  slowing: 0,
  level: 1,
  swing: 1,
  angle: 0,
  lateral: 0,
  forwardG: 0,
  quarter: 0,
  mirror: 0,
  light: 75,
  shot: 0,
  depthBoost: 0,
  lookX: 0,
  lookY: 0,
};
const parked = { gear: 0, speed: 0, power: 0 };
const scenes = [
  ['正常行驶', {}],
  ['弯道行驶', { speed: 68, lateral: 370, swing: 3 }],
  ['倒车', { gear: 1, speed: 4, power: 2 }],
  ['驻车 P', { ...parked }],
  ['D 挡零速', { speed: 0, power: 0 }],
  ['低电量', { speed: 38, soc: 12, km: 54 }],
  ['三位车速', { speed: 108 }],
  ['剩余里程', { speed: 68, rangeMode: 1 }],
  ['空挡', { gear: 2, speed: 0 }],
  ['蓝牙断开', { ...parked }, 4],
  ['连接向导', { ...parked }, 3],
  ['车辆休眠', { ...parked }, 12],
];
const segments = {
  gear: ['P', 'R', 'N', 'D'],
  footer: ['电量续航', '四轮胎压', '温度', '频谱'],
  swing: ['关', '轻', '标准', '强'],
};
const specs = {
  speed: ['车速', 0, 260, 1, 'km/h', 'gauge'],
  soc: ['电量', 0, 100, 1, '%', 'soc'],
  km: ['续航', 0, 850, 1, 'km', 'km'],
  power: ['驱动功率', -100, 250, 1, 'kW', 'bolt'],
  angle: ['表壳角度', -180, 180, 1, '°', 'rotate', 10],
  lateral: ['横向加速度', -0.6, 0.6, 0.01, 'g', 'lateral', 1000, ['左转', '右转']],
  forwardG: ['纵向加速度', -0.6, 0.6, 0.01, 'g', 'forwardG', 1000, ['减速', '加速']],
  cabin: ['车内温度', -20, 65, 1, '°C', 'thermo'],
  outside: ['车外温度', -35, 55, 1, '°C', 'thermo'],
};
const gearNames = 'PRND';
const panel = $('panel'),
  ctx = panel.getContext('2d', { alpha: false }),
  device = $('device');
const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
const normalize = (deg) => ((((deg + 180) % 360) + 360) % 360) - 180;
const formatG = (n) => (n / 1000).toFixed(2);
const pauseMotion = () => matchMedia('(prefers-reduced-motion: reduce)').matches;
let wasm,
  s = { ...initial },
  scene = 0,
  tm = 1000,
  activeTab = 'car',
  lastUI = '',
  activeTimer,
  play = '',
  playTime = 0,
  reelOrigin = null,
  beforeReel = null,
  spinFrom = 0;
let notes = [],
  editing = false,
  selection = -1,
  gesture = null,
  liveUntil = 0,
  paused = false,
  light = 75;
let pending = 0,
  sampleUntil = 0,
  lastNow = performance.now();
function notify(message) {
  const box = $('toast');
  box.textContent = message;
  box.hidden = false;
  clearTimeout(activeTimer);
  activeTimer = setTimeout(() => (box.hidden = true), 2300);
}
function progress(el, val, a, b) {
  const origin = ((clamp(0, a, b) - a) / (b - a)) * 100,
    pct = ((val - a) / (b - a)) * 100;
  el.style.setProperty('--start', Math.min(origin, pct) + '%');
  el.style.setProperty('--end', Math.max(origin, pct) + '%');
}
function initControls() {
  all('[data-slider]').forEach((el) => {
    const k = el.dataset.slider,
      [label, a, b, step, unit, sym, scale = 1, ends] = specs[k];
    el.className = 'slider';
    const id = k + 'Number';
    const rule = ' min="' + a + '" max="' + b + '" step="' + step + '"';
    el.innerHTML =
      '<div class="row"><label class="label" for="' +
      id +
      '"><i>' +
      icon(sym) +
      '</i>' +
      label +
      '</label><div class="value"><input id="' +
      id +
      '" type="number" ' +
      rule +
      ' aria-label="' +
      label +
      '数值"><span>' +
      unit +
      '</span></div></div>' +
      '<input type="range" id="' +
      k +
      '" aria-label="' +
      label +
      '"' +
      rule +
      '>' +
      (ends
        ? '<div class="extremes"><span>' + ends[0] + '</span><span>' + ends[1] + '</span></div>'
        : '');
    $(k).oninput = (e) => change(k, Math.round(Number(e.target.value) * scale));
    $(id).onfocus = (e) => e.target.select();
    $(id).oninput = (e) => {
      const v = e.target.valueAsNumber;
      if (Number.isFinite(v) && v >= a && v <= b)
        change(k, Math.round(Math.round(v / step) * step * scale));
    };
    $(id).onblur = (e) => {
      if (Number.isFinite(e.target.valueAsNumber)) {
        const v = clamp(e.target.valueAsNumber, a, b),
          n = Math.round(Math.round(v / step) * step * scale);
        if (s[k] !== n) change(k, n);
      }
      e.target.value = scale === 1000 ? formatG(s[k]) : s[k] / scale;
    };
    $(id).onkeydown = (e) => {
      if (e.key === 'Enter') e.target.blur();
    };
  });
  all('[data-segments]').forEach((group) => {
    const k = group.dataset.segments;
    segments[k].forEach((name, n) => {
      const btn = document.createElement('button');
      btn.textContent = name;
      btn.onclick = () => change(k, n);
      group.appendChild(btn);
    });
  });
  const fill = (k, rows) => {
    rows.forEach(([key, title]) => $(k).add(new Option(title, key)));
    $(k).onchange = (e) => change(k, Number(e.target.value));
  };
  fill('limit', [
    [0, '关闭'],
    ...Array.from({ length: 39 }, (_, i) => [10 + i * 5, 10 + i * 5 + ' km/h']),
  ]);
  fill('heat', [[0, '关闭'], ...[35, 40, 45, 50, 55].map((v) => [v, v + ' °C'])]);
  fill('door', [
    [0, '全部关闭'],
    [1, '主驾门'],
    [2, '副驾门'],
    [4, '左后门'],
    [8, '右后门'],
    [16, '前备箱'],
    [32, '后备箱'],
    [63, '全部开启'],
  ]);
  fill('tire', [
    [0, '无告警'],
    ...[1, 2, 4, 8].flatMap((v, i) => [
      [v, ['左前', '右前', '左后', '右后'][i] + ' · 黄色'],
      [16 * v, ['左前', '右前', '左后', '右后'][i] + ' · 红色'],
    ]),
  ]);
  all('[data-switch]').forEach((el) => {
    const k = el.dataset.switch;
    el.onclick = () => change(k, 1 - s[k]);
  });
  all('[data-tab]').forEach((el) => (el.onclick = () => tab(el.dataset.tab)));
}
function tab(key) {
  activeTab = key;
  all('[data-tab]').forEach((el) => {
    const visible = el.dataset.tab === key;
    el.setAttribute('aria-pressed', visible);
    $(el.dataset.tab).hidden = !visible;
  });
  document.querySelector('aside').scrollTop = 0;
}
function updateControls() {
  Object.keys(specs).forEach((k) => {
    const [, a, b, , , , scale = 1] = specs[k],
      el = $(k),
      num = $(k + 'Number'),
      v = s[k] / scale;
    el.value = v;
    progress(el, v, a, b);
    if (num !== document.activeElement) num.value = scale === 1000 ? v.toFixed(2) : v;
  });
  all('[data-segments]').forEach((el) =>
    Array.from(el.children).forEach((b, i) =>
      b.setAttribute('aria-pressed', s[el.dataset.segments] === i),
    ),
  );
  all('[data-switch]').forEach((el) => el.setAttribute('aria-checked', !!s[el.dataset.switch]));
  $('tire').value = s.soft + 16 * s.hard;
  $('door').value = s.doors;
  $('heat').value = s.heat;
  $('limit').value = s.limit;
  const halo = PreviewFace.isHalo(library[s.faceIndex]);
  const driveCamera = halo && !s.shot;
  const matrix = library[s.faceIndex]?.id === 'studio.matrix';
  const digitsOnly = matrix ? !s.wholeMatrix : library[s.faceIndex]?.style?.motion === 'digits';
  const txt = s.shot
    ? '当前为视频镜头。调整 G 值可返回行车视角。'
    : digitsOnly
      ? (s.swing ? '数字随转弯、加速和刹车移动，回稳后弹回。底盘、刻度和电量保持固定。' : matrix ? '数字重力已关闭，安装角度回正仍可用。' : '数字重力已关闭，仍可单独调节文字浮动。')
    : !s.swing
      ? '3D 倾斜已关闭，自动回正仍可单独使用。'
      : s.page !== 6 || s.gear !== 3 || s.speed === 0
        ? '行驶时在 D 挡显示倾斜，点演示可预览。'
        : s.soft || s.hard || s.doors || (s.limit && s.speed > s.limit)
          ? '有优先提醒时暂停倾斜。'
          : driveCamera
            ? '横向 G 控制左右摆动，纵向 G 控制俯仰。归零后回中。'
            : '横向控制左右倾斜，纵向控制俯仰。三档上限为 14°、24°、34°。';
  $('motionHelp').textContent = txt;
  const degrees = Math.hypot(s.tiltX, s.tiltY) * 0.1;
  $('tiltLabel').textContent = digitsOnly ? '数字重力' : driveCamera ? '行车镜头' : '整盘 3D 倾斜';
  if (matrix && digitsOnly) {
    $('tiltMeter').textContent = s.tiltEnabled ? '数字随动' : '—';
  } else if (digitsOnly && s.tiltEnabled) {
    $('tiltMeter').textContent = '横向 ' + (-s.tiltX / 16).toFixed(1) + ' px · 纵向 ' + (-s.tiltY / 16).toFixed(1) + ' px';
  } else if (driveCamera && s.tiltEnabled) {
    const { yaw, pitch } = Halo.driveLens(s);
    $('tiltMeter').textContent = '水平 ' + yaw.toFixed(1) + '° · 俯仰 ' + pitch.toFixed(1) + '°';
  } else $('tiltMeter').textContent = s.tiltEnabled && !s.shot ? degrees.toFixed(1) + '°' : '—';
  $('rotate').lastElementChild.textContent = Math.round(s.angle / 10) + '°';
  const which = [
    s.page,
    s.stage,
    s.demo,
    editing,
    play,
    s.footer,
    paused,
    s.faceIndex,
    !!s.shot,
    !!sampleUntil,
    useA3D,
    wasm.hasProjectedSurface(),
  ].join('/');
  if (lastUI !== which) {
    Comparison.sync(driveCamera && s.page === 6 && !!wasm.hasProjectedSurface());
    panel.classList.toggle('orbitable', !!s.shot && !editing);
    panel.title = s.shot && !editing ? '按住表盘中央拖动，改变观察角度' : '';
    $('reel').hidden = $('reelSep').hidden = !halo;
    $('reel').setAttribute('aria-pressed', play === 'reel');
    $('reel').innerHTML =
      icon(play === 'reel' ? 'pause' : 'play', 16) +
      '<span>' +
      (play === 'reel' ? '暂停演示' : s.shot ? '继续演示' : '视频演示') +
      '</span>';
    $('drive').innerHTML =
      icon(play === 'drive' ? 'pause' : 'play', 16) +
      '<span>' +
      (play === 'drive' ? '暂停驾驶' : paused ? '继续驾驶' : '模拟驾驶') +
      '</span>';
    $('turn').textContent = play === 'spin' ? '暂停旋转' : '旋转一圈';
    $('tilt').innerHTML =
      icon(play === 'tilt' ? 'pause' : 'play', 14) + (play === 'tilt' ? '停止演示' : '演示倾斜');
    $('tilt').setAttribute('aria-pressed', play === 'tilt');
    $('menu').innerHTML =
      icon(s.page === 6 && !s.demo ? 'grid' : 'left', 17) +
      '<span>' +
      (s.page === 6 && !s.demo ? '表盘菜单' : '返回表盘') +
      '</span>';

    lastUI = which;
    let hint = '',
      action = '',
      op = 0;
    if (editing) hint = '点选需要修改的位置';
    else if (s.page === 1) {
      hint = '仅供模拟，请勿填写真实车架号';
      action = '填入示例 VIN';
      op = 6;
    } else if (s.page === 3 && s.stage === 3) {
      hint = '等待模拟授权';
      action = '模拟刷卡';
      op = 7;
    } else if (s.page === 34) hint = s.demo ? '演示配色仅本次有效' : '点选色谱或常用色，预览后保存';
    else if (s.page === 35) hint = '轻触圆屏返回配色';
    else if (s.page < 6 || s.demo) hint = '离线演示，不会与车辆通信';
    else if (s.page !== 6) hint = '已模拟驻车，点击圆屏操作';
    else if (s.shot) hint = '视频演示';
    else if (play === 'drive') hint = '驾驶演示中，点击暂停可定格画面';
    else if (play === 'tilt') hint = '3D 倾斜演示中，轻点电量可切换续航';
    else if (play === 'spin') hint = '观察橙色刻度和表盘的相对方向';
    else if (s.stage === 6) hint = '车辆休眠，轻点圆屏可设置时间和熄屏时长';
    else if (s.stage !== 5) hint = '模拟断连，点击场景可切换';
    else if (s.footer === 3)
      hint = '频谱来自模拟信号，网页不使用麦克风';
    const f = $('flag');
    f.hidden = !hint;
    $('hint').hidden = !!hint;
    if (s.shot && !editing) {
      if (!$('seek')) {
        f.replaceChildren($('timeline').content.cloneNode(true));
        $('depthMode').onclick = () => {
          s.depthBoost = 1 - s.depthBoost;
          render();
        };
        $('recenterLens').onclick = () => {
          s.lookX = s.lookY = 0;
          render();
        };
        $('seek').max = Halo.end;
        $('seek').oninput = (e) => {
          play = '';
          const frame = e.target.valueAsNumber;
          playTime = frame * Halo.frameMs;
          setShot(frame);
          render();
        };
        $('backToDrive').onclick = returnFromReel;
      }
    } else f.textContent = hint;
    if (action) {
      const b = document.createElement('button');
      b.textContent = action;
      b.onclick = () => render(op);
      f.appendChild(b);
    }
  }
  if (s.shot && !editing) {
    $('depthMode').setAttribute('aria-pressed', !!s.depthBoost);
    $('recenterLens').hidden = !(s.lookX || s.lookY);
    const slider = $('seek');
    slider.value = s.shot - 1;
    progress(slider, s.shot - 1, 0, Halo.end);
    slider.setAttribute('aria-valuetext', '第 ' + s.shot + ' 帧');
    $('timecode').textContent = (((s.shot - 1) * Halo.frameMs) / 1000).toFixed(2) + ' s';
  } else if (
    driveCamera &&
    !editing &&
    (play === 'drive' || play === 'tilt' || paused || sampleUntil)
  ) {
    $('flag').hidden = false;
    $('hint').hidden = true;
    $('flag').textContent =
      (sampleUntil ? '外部输入' : paused ? '已暂停' : '模拟行车') +
      ' · 横向 ' +
      formatG(s.lateral) +
      ' g　纵向 ' +
      formatG(s.forwardG) +
      ' g';
  }
}
function render(command = 0, x = 0, y = 0) {
  s.unixSeconds = Math.floor(Date.now() / 1000);
  const base = wasm.controls();
  let state = new Int32Array(wasm.memory.buffer, base, keys.length);
  for (let i = 0; i < keys.length; i++) state[i] = s[keys[i]] || 0;
  wasm.frame(Math.round(tm), command, x, y);
  state = new Int32Array(wasm.memory.buffer, base, keys.length);
  for (let i = 0; i < keys.length; i++) s[keys[i]] = state[i];
  const bytes = new Uint8ClampedArray(wasm.memory.buffer, wasm.pixels(), 466 * 466 * 4);
  ctx.putImageData(new ImageData(bytes, 466, 466), 0, 0);
  device.style.setProperty('--a', s.angle / 10 + 'deg');
  device.classList.toggle('turned', s.angle !== 0);
  light = s.currentLight;
  panel.style.filter = light === 75 ? 'none' : 'brightness(' + light / 75 + ')';
  updateControls();
  const changed = wasm.takeColorChange();
  if (changed >= 0) saveDialColor(changed, wasm.faceColor(changed));
  syncLibrary();
  if (!$('retroColorsTab').hidden) updateRetroAvailability();
  if (command || s.page === 24 || s.page === 26 || play) liveUntil = tm + 1300;
  wake();
}
function animate() {
  return (
    play ||
    tm < liveUntil ||
    s.page === 3 ||
    s.page === 4 ||
    s.page === 24 ||
    s.page === 26 || s.page === 34 || s.page === 35 ||
    s.stage === 6 || s.page === 9 || s.page === 30 || s.page === 32 ||
    (s.demo && s.page === 6) ||
    (s.page === 6 && s.stage === 5 && library[s.faceIndex]?.style?.float > 0) ||
    (s.page === 6 &&
      s.stage === 5 &&
      ((s.footer === 3 && s.gear === 3) || (s.charging && s.gear === 0)))
  );
}
function wake() {
  if (play !== 'reel' || document.hidden || editing || paused) reelOrigin = null;
  if (!pending && !editing && !paused && !Comparison.active() && animate() && !document.hidden) {
    lastNow = performance.now();
    pending = requestAnimationFrame(run);
  }
}
function run(t) {
  pending = 0;
  if (editing || paused || Comparison.active() || document.hidden) {
    reelOrigin = null;
    return;
  }
  const dt = clamp(t - lastNow, 0, 80);
  // A reel uses the presentation clock. Time spent drawing must count towards
  // the next exposure, even on a device that cannot render every frame.
  if (play === 'reel') {
    reelOrigin ??= t - playTime;
    playTime = (t - reelOrigin) % ((Halo.end + 1) * Halo.frameMs);
    const frame = Math.floor(playTime / Halo.frameMs + 1e-7) % (Halo.end + 1);
    lastNow = t;
    tm += dt;
    if (s.shot === frame + 1) pending = requestAnimationFrame(run);
    else {
      setShot(frame);
      render();
    }
    return;
  }
  if (dt < (library[s.faceIndex]?.format === DialSDK.format2 || ['studio.matrix', 'studio.retro'].includes(library[s.faceIndex]?.id) ? 15 : 30)) {
    pending = requestAnimationFrame(run);
    return;
  }
  tm += dt;
  if (sampleUntil && t >= sampleUntil) {
    releaseG();
    liveUntil = tm + 900;
  }
  if (play) {
    playTime += dt;
    if (play === 'spin') {
      const ratio = clamp(playTime / 4300, 0, 1);
      s.angle = Math.round(10 * normalize(spinFrom + 180 * (1 - Math.cos(Math.PI * ratio))));
      if (ratio >= 1) play = '';
    } else if (play === 'tilt') {
      const force = wasm.preview(Math.round(playTime) % 8000);
      s.lateral = (force >>> 12) - 1000;
      s.forwardG = (force & 4095) - 1000;
    } else driveFrame(playTime % 20000);
  }
  render();
  // Include the cost of rendering the mesh in the next physics step.
  lastNow = t;
}
function setShot(frame) {
  s.lookX = s.lookY = 0;
  s.shot = frame + 1;
  s.speed = Math.round(Halo.at(frame));
}
function returnFromReel() {
  const previous = beforeReel;
  stop();
  s = previous.state;
  presetMark(previous.scene);
  render(1);
}
function beginReel(frozen = false) {
  stop();
  beforeReel =
    s.page === 6 && s.stage === 5 && !s.demo
      ? { state: { ...s }, scene }
      : { state: { ...initial, faceIndex: s.faceIndex }, scene: 0 };
  presetMark(-1);
  s = {
    ...initial,
    faceIndex: s.faceIndex,
    km: 210,
    rangeMode: 1,
    depthBoost: +(location.hash === '#halo3d'),
  };
  playTime = frozen ? 90 * Halo.frameMs : 0;
  play = frozen ? '' : 'reel';
  setShot(frozen ? 90 : 0);
  render(1);
}
function stop() {
  releaseG();
  beforeReel = null;
  reelOrigin = null;
  s.shot = s.depthBoost = s.lookX = s.lookY = 0;
  play = '';
  paused = false;
  liveUntil = tm + 820;
}
function presetMark(i) {
  scene = i;
  Array.from($('rail').children).forEach((el, n) => el.setAttribute('aria-pressed', i === n));
}
function choose(i) {
  const [, patch, command = 1] = scenes[i];
  const rangeMode = beforeReel?.state.rangeMode ?? s.rangeMode;
  stop();
  s = {
    ...initial,
    swing: PreviewFace.isHalo(library[s.faceIndex]) ? 2 : initial.swing,
    rangeMode,
    faceIndex: s.faceIndex,
    ...patch,
  };
  presetMark(i);
  if (i === 1) tab('motion');
  else if (activeTab === 'motion' || command !== 1) tab('car');
  render(command);
  if (i === 1) {
    for (let j = 0; j < 8; j++) {
      tm += 68;
      render();
    }
  }
}
function jump(cmd) {
  stop();
  presetMark(-1);
  render(cmd);
}
function change(k, v) {
  if (s.shot && ['swing', 'lateral', 'forwardG', 'level', 'angle'].includes(k)) returnFromReel();
  if (play === 'tilt' && k === 'swing' && !v) {
    s.lateral = 0;
    s.forwardG = 0;
  }
  const driving = play === 'drive' && ['swing', 'level', 'angle'].includes(k);
  if (!driving && !(play === 'tilt' && ((k === 'swing' && v) || k === 'level' || k === 'angle')))
    stop();
  presetMark(-1);
  let restart =
    s.page !== 6 ||
    s.stage !== 5 ||
    s.demo ||
    ['level', 'swing', 'limit', 'heat', 'footer', 'gear'].includes(k);
  if (k === 'tire') {
    s.soft = v & 15;
    s.hard = v >> 4;
    ['fl', 'fr', 'rl', 'rr'].forEach(
      (field, i) =>
        (s[field] = (s.soft | s.hard) & (1 << i) ? (s.soft ? 230 : 185) : initial[field]),
    );
  } else if (k === 'door') s.doors = v;
  else s[k] = v;
  if (k === 'gear') {
    Object.assign(s, { slowing: 0, idle: 0, charging: 0, heater: 0 });
    if (v === 0) Object.assign(s, parked);
    if (v === 1) Object.assign(s, { speed: 4, power: 2 });
    if (v === 2) s.power = 0;
    if (v === 3 && s.speed <= 5) Object.assign(s, { speed: 88, power: 17 });
  } else if (k === 'speed' && v > 0 && s.gear === 0) {
    Object.assign(s, { gear: 3, charging: 0, heater: 0, idle: 0 });
    restart = true;
  } else if (k === 'power') {
    s.slowing = 0;
    if (s.gear === 0) {
      Object.assign(s, { gear: 3, charging: 0, heater: 0, idle: 0 });
      restart = true;
    }
  } else if (['charging', 'heater'].includes(k) && v) {
    Object.assign(s, parked, { idle: 0, doors: 0, soft: 0, hard: 0 });
    restart = true;
  } else if (k === 'footer') {
    if (s.gear !== 3)
      Object.assign(s, { gear: 3, speed: 68, power: 17, charging: 0, heater: 0, idle: 0 });
  }
  if (k === 'angle') restart = false;
  if (k === 'lateral' || k === 'forwardG' || k === 'speed') liveUntil = tm + 900;
  render(restart ? 1 : 0);
}
function driveFrame(ms) {
  const t = ms / 1000;
  function curve(a, b) {
    const k = clamp((t - a) / (b - a), 0, 1);
    return (1 - Math.cos(Math.PI * k)) / 2;
  }
  function wave(a, b) {
    return t > a && t < b ? Math.sin(((t - a) * Math.PI) / (b - a)) : 0;
  }
  s.speed = Math.round(54 + 39 * curve(0, 5) - 39 * curve(13, 18));
  s.power = Math.round(16 + 115 * wave(0, 5) - 64 * wave(13, 18));
  s.forwardG = Math.round(346 * (wave(0, 5) - wave(13, 18)));
  s.lateral = Math.round(403 * (wave(8, 12) - wave(4, 8)));
  s.slowing = +(s.forwardG < 0);
}
function releaseG() {
  if (!sampleUntil) return;
  sampleUntil = 0;
  s.lateral = s.forwardG = 0;
}
// A local host can feed gravity-compensated samples in vehicle axes. Render
// only the newest sample per frame and release the spring if the feed stalls.
function setG(sideG, forwardG) {
  if (
    !Number.isFinite(sideG) ||
    !Number.isFinite(forwardG) ||
    Comparison.active() ||
    editing ||
    document.hidden ||
    s.shot ||
    s.demo ||
    s.page !== 6 ||
    s.stage !== 5 ||
    s.gear !== 3 ||
    s.speed <= 0
  )
    return false;
  if (!sampleUntil) {
    stop();
    presetMark(-1);
  }
  s.lateral = Math.round(clamp(sideG, -0.6, 0.6) * 1000);
  s.forwardG = Math.round(clamp(forwardG, -0.6, 0.6) * 1000);
  sampleUntil = performance.now() + 250;
  liveUntil = tm + 1150;
  wake();
  return true;
}
function physical(e) {
  const rect = device.getBoundingClientRect();
  const dx = e.clientX - rect.left - rect.width / 2,
    dy = e.clientY - rect.top - rect.height / 2;
  const scale = 466 / (rect.width * screenFraction),
    r = Math.hypot(dx, dy) * scale;
  const a = Math.atan2(dy, dx);
  return { x: dx * scale + 233, y: dy * scale + 233, r, deg: (a * 180) / Math.PI };
}
function rawHit(p) {
  const r = (-s.angle * Math.PI) / 1800,
    dx = p.x - 233,
    dy = p.y - 233;
  return {
    x: clamp(Math.floor(233 + dx * Math.cos(r) - dy * Math.sin(r)), 0, 465),
    y: clamp(Math.floor(233 + dx * Math.sin(r) + dy * Math.cos(r)), 0, 465),
  };
}
function tap(p) {
  if (editing) {
    if (p.r <= 233) newPin(p);
    return;
  }
  const q = rawHit(p);
  if (!wasm.energyAt(q.x, q.y)) {
    stop();
    presetMark(-1);
  }
  render(5, q.x, q.y);
}
function sameDial(g) {
  return g.swipe && !editing && !s.shot && s.page === 6 &&
    s.faceIndex === g.face && s.demo === g.demo && s.stage !== 6;
}
function trackSwipe(g, dx, dy, finish) {
  if (!sameDial(g)) return false;
  const x = Math.abs(dx), y = Math.abs(dy);
  if (!g.axis) {
    if (y >= 40 && y >= 2 * x) g.axis = 'y';
    else if (x >= 64 && x >= 2 * y) g.axis = 'x';
  }
  if (g.axis === 'y') {
    if (x > 72) g.cancelled = true;
    if (finish) render(13, Math.round(-dy), !g.cancelled && y >= 40 && y >= 2 * x ? 2 : 0);
    else if (!g.cancelled) render(13, Math.round(-dy), 1);
    return true;
  }
  if (g.axis === 'x') {
    if (y > 72) g.cancelled = true;
    if (finish && !g.cancelled && x >= 64 && x >= 2 * y && (s.stage === 5 || s.demo))
      stepFace(dx < 0 ? 1 : -1);
    return true;
  }
  return false;
}
function attach() {
  device.onpointerdown = (e) => {
    if (e.button !== 0 || e.target.closest('.pin') || gesture) return;
    const pt = physical(e);
    if (pt.r > 233 / screenFraction + 6) return;
    const turn = pt.r >= 198 && !editing;
    const orbit = !turn && !editing && !!s.shot;
    gesture = { ...pt, turn, orbit, id: e.pointerId, start: s.angle / 10 };
    device.setPointerCapture(e.pointerId);
    if (!turn && !orbit && !editing && s.page === 6 && s.stage !== 6)
      Object.assign(gesture, { swipe: true, face: s.faceIndex, demo: s.demo });
    const g = gesture;
    if (g.swipe && (s.stage === 5 || s.demo)) {
      g.hold = setTimeout(() => {
        if (gesture !== g || g.moved || !sameDial(g)) return;
        g.held = true;
        stop();
        render(14);
      }, 700);
    }
    if (s.page === 34 && !turn && !editing) {
      const q = rawHit(pt), p = wasm.logical(q.x, q.y);
      const x = p >>> 16, y = p & 65535;
      if (x >= 53 && x < 413 && y >= 143 && y < 223) {
        g.picking = true;
        render(5, q.x, q.y);
      }
    }
  };
  device.onpointermove = (e) => {
    if (!gesture || gesture.id !== e.pointerId) return;
    const p = physical(e),
      diff = Math.hypot(p.x - gesture.x, p.y - gesture.y);
    if (gesture.held) return;
    if (gesture.picking) {
      if (s.page !== 34) return;
      const q = rawHit(p), pos = wasm.logical(q.x, q.y);
      const x = pos >>> 16, y = pos & 65535;
      if (x >= 53 && x < 413 && y >= 143 && y < 223) render(5, q.x, q.y);
      return;
    }
    if (diff > (gesture.swipe ? 24 : 6)) gesture.moved = true;
    if (trackSwipe(gesture, p.x - gesture.x, p.y - gesture.y, false)) return;
    if (gesture.orbit && gesture.moved && s.shot) {
      if (!gesture.view) {
        play = '';
        gesture.view = Halo.viewAngles(s);
        gesture.origin = Halo.viewAngles({ ...s, lookX: 0, lookY: 0 });
        device.classList.add('dragging');
      }
      const yaw = clamp(gesture.view.yaw + (gesture.x - p.x) * 0.32, -40, 40);
      const pitch = clamp(gesture.view.pitch + (gesture.y - p.y) * 0.28, 0, 58 - 0.007 * yaw * yaw);
      s.lookX = Math.round(10 * (yaw - gesture.origin.yaw));
      s.lookY = Math.round(10 * (pitch - gesture.origin.pitch));
      render();
    } else if (gesture.turn && gesture.moved) {
      device.classList.add('dragging');
      stop();
      s.angle = Math.round(10 * normalize(gesture.start + p.deg - gesture.deg));
      render();
    }
  };
  device.onpointerup = (e) => {
    if (!gesture || gesture.id !== e.pointerId) return;
    const g = gesture;
    gesture = null;
    device.classList.remove('dragging');
    clearTimeout(g.hold);
    if (g.held || g.picking) return;
    const p = physical(e), dx = p.x - g.x, dy = Math.abs(p.y - g.y);
    if (trackSwipe(g, dx, p.y - g.y, true)) return;
    if (!g.moved && g.r < 233 && Math.abs(dx) <= 24 && dy <= 24) tap(g);
  };
  device.oncontextmenu = (e) => e.preventDefault();
  device.onlostpointercapture = device.onpointercancel = (e) => {
    if (gesture?.id !== e.pointerId) return;
    clearTimeout(gesture.hold);
    if (gesture.axis === 'y' && sameDial(gesture)) render(13, 0, 0);
    gesture = null;
    device.classList.remove('dragging');
  };
  panel.onkeydown = (e) => {
    if (['Enter', ' '].includes(e.key)) {
      e.preventDefault();
      tap({ x: 233, y: 233, r: 0 });
    }
  };
  $('reel').onclick = () => {
    if (!s.shot) return beginReel();
    play = play === 'reel' ? '' : 'reel';
    s.lookX = s.lookY = 0;
    render();
  };
  $('menu').onclick = () => {
    // Offline previews must stay offline when opening or closing the device menu.
    if (!s.demo && s.stage !== 5 && s.page === 6) return render(5, 233, 233);
    if (s.page === 7) return render(5, 233, 392);
    jump(s.page === 6 && !s.demo ? 2 : 1);
  };
  $('rotate').onclick = () => {
    stop();
    s.angle = Math.round(10 * normalize(s.angle / 10 + 90));
    render();
  };
  $('reset').onclick = () => {
    s.rangeMode = 0;
    choose(0);
    tab('car');
    $('rail').scrollLeft = 0;
  };
  $('tilt').onclick = () => {
    if (s.shot) returnFromReel();
    releaseG();
    if (play === 'tilt') {
      stop();
      s.lateral = s.forwardG = 0;
      render();
      return;
    }
    const ordinary =
      s.page === 6 &&
      s.stage === 5 &&
      !s.demo &&
      s.gear === 3 &&
      s.speed > 0 &&
      !s.soft &&
      !s.hard &&
      !s.doors &&
      (!s.limit || s.speed <= s.limit);
    if (!ordinary)
      s = {
        ...initial,
        swing: s.swing,
        faceIndex: s.faceIndex,
        rangeMode: s.rangeMode,
        soc: s.soc,
        km: s.km,
        angle: s.angle,
        level: s.level,
      };
    const restart = !ordinary || !s.swing;
    if (!s.swing) s.swing = 3;
    presetMark(-1);
    paused = false;
    play = 'tilt';
    playTime = 0;
    s.lateral = s.forwardG = 0;
    render(restart ? 1 : 0);
  };
  $('turn').onclick = () => {
    if (s.shot) returnFromReel();
    releaseG();
    if (play === 'spin') play = '';
    else {
      spinFrom = s.angle / 10;
      play = 'spin';
      playTime = 0;
    }
    paused = false;
    render();
  };
  $('center').onclick = () => {
    if (s.shot) returnFromReel();
    stop();
    Object.assign(s, { angle: 0, lateral: 0, forwardG: 0 });
    render();
  };
  $('drive').onclick = () => {
    if (s.shot) returnFromReel();
    if (play === 'drive') {
      play = '';
      paused = true;
      updateControls();
      return;
    }
    if (paused) {
      paused = false;
      play = 'drive';
      render();
      return;
    }
    stop();
    play = 'drive';
    playTime = 0;
    presetMark(-1);
    s = {
      ...initial,
      angle: s.angle,
      level: s.level,
      swing: s.swing,
      footer: s.footer,
      km: s.km,
      rangeMode: s.rangeMode,
      faceIndex: s.faceIndex,
      soc: s.soc,
      limit: s.limit,
      quarter: s.quarter,
      mirror: s.mirror,
    };
    driveFrame(0);
    render(1);
  };
  $('prev').onclick = () => scrollRail(-1);
  $('next').onclick = () => scrollRail(1);
  $('rail').onscroll = nav;
  window.addEventListener('resize', nav);
  document.addEventListener('visibilitychange', wake);
  $('expand').onclick = () => focusView(!document.body.classList.contains('focus'));
  document.addEventListener('keydown', (e) => {
    if (e.key === 'Escape' && !$('collection').open && !Comparison.active()) {
      if (editing) markup(false);
      else focusView(false);
    }
  });
}
function focusView(on) {
  document.body.classList.toggle('focus', on);
  const b = $('expand');
  b.innerHTML = icon(on ? 'collapse' : 'expand');
  b.title = on ? '退出专注预览' : '专注预览';
  b.setAttribute('aria-label', b.title);
  nav();
}
function nav() {
  const r = $('rail');
  $('prev').disabled = r.scrollLeft < 2;
  $('next').disabled = r.scrollLeft + r.clientWidth >= r.scrollWidth - 2;
}
function scrollRail(dir) {
  const rail = $('rail');
  rail.scrollBy({
    left: dir * rail.clientWidth * 0.8,
    behavior: pauseMotion() ? 'instant' : 'smooth',
  });
}
function thumbnails() {
  $('rail').replaceChildren();
  $('count').textContent = scenes.length + ' 个';
  scenes.forEach(([text], i) => {
    const button = document.createElement('button'),
      cv = document.createElement('canvas');
    cv.width = cv.height = 180;
    drawThumbnail(cv, miniPanel(s.faceIndex, i));
    button.append(cv, document.createTextNode(text));
    button.onclick = () => choose(i);
    $('rail').appendChild(button);
  });
  nav();
}
async function main() {
  const blob = Uint8Array.from(atob($('wasm').textContent.trim()), (c) => c.charCodeAt(0));
  const [module] = await Promise.all([WebAssembly.compile(blob), prepareHousing()]);
  wasm = PreviewFace.instantiate(module);
  mini = PreviewFace.instantiate(module);
  mini._initialize();
  wasm._initialize();
  initControls();
  Comparison.setup(module);
  setupLibrary();
  attach();
  choose(0);
  window.TeslaDial = Object.freeze({ setG });
  $('loading').hidden = true;
  if (startReel) beginReel(pauseMotion());
  else if (startDrive) tab('motion');
  else if (location.hash === '#tilt') {
    if (pauseMotion()) choose(1);
    else {
      tab('motion');
      s.swing = 3;
      render(1);
      $('tilt').click();
    }
  }
}
main().catch((e) => {
  $('loading').textContent = '无法加载，请用新版 Chrome、Edge 或 Safari 打开此 HTML 文件。';
  console.error(e);
});
