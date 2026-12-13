// Annotations live in memory and freeze the exact current frame. Coordinate
// labels refer to the firmware layout before motion and rotation transforms.
let savedDraft = '',
  undoNotes = null;
function snapshotKey() {
  return [scene, ...keys.map((k) => s[k])].join('/');
}
function markup(on) {
  if (on) {
    focusView(false);
    if (savedDraft !== snapshotKey()) {
      notes = [];
      selection = -1;
      undoNotes = null;
    }
    if (window.innerWidth <= 900) window.scrollTo(0, 0);
  } else savedDraft = snapshotKey();
  editing = on;
  if (on) reelOrigin = null;
  document.body.classList.toggle('markup', editing);
  $('feedback').hidden = !on;
  $('control').hidden = on;
  $('annotate').innerHTML =
    icon(on ? 'check' : 'pin') + '<span>' + (on ? '完成标注' : '标注修改') + '</span>';
  $('download').hidden = on;
  $('markers').hidden = !on;
  $('manualCopy').hidden = true;
  document.querySelector('aside').scrollTop = 0;
  if (on) gesture = null;
  updateControls();
  if (on) paintNotes();
  else {
    nav();
    wake();
  }
}
function noteAt(pt, text = '') {
  const raw = rawHit(pt);
  if (s.shot) {
    const [ux, uy] = Halo.logical(s.shot, raw.x, raw.y, s);
    return { x: pt.x, y: pt.y, ux, uy, text };
  }
  const key = wasm.logical(raw.x, raw.y);
  return { x: pt.x, y: pt.y, ux: key >>> 16, uy: key & 65535, text };
}
function newPin(pt) {
  if (notes.length >= 12) {
    notify('一张图最多标注 12 处');
    return;
  }
  notes.push(noteAt(pt));
  selection = notes.length - 1;
  undoNotes = null;
  paintNotes();
  focusNote(selection);
}
function coord(n) {
  return 'X ' + n.ux + '   ·   Y ' + n.uy;
}
function focusNote(i) {
  selection = i;
  const field = $('notes').children[i]?.querySelector('textarea');
  if (field) {
    field.focus({ preventScroll: true });
    field.scrollIntoView({ block: 'nearest', behavior: 'instant' });
  }
}
function place(marker, n) {
  marker.style.left = (n.x / 466) * 100 + '%';
  marker.style.top = (n.y / 466) * 100 + '%';
}
function paintNotes() {
  $('markers').replaceChildren();
  $('notes').replaceChildren();
  $('manualCopy').hidden = true;
  $('blank').hidden = !!notes.length;
  $('clear').disabled = !notes.length && !undoNotes;
  $('clear').innerHTML = undoNotes ? icon('reset') + '撤销清空' : icon('trash') + '清空';
  $('saveNotes').disabled = $('copy').disabled = !notes.length;
  notes.forEach((n, i) => {
    const marker = document.createElement('button');
    marker.type = 'button';
    marker.className = 'pin' + (selection === i ? ' active' : '');
    marker.textContent = i + 1;
    marker.setAttribute('aria-label', '标记 ' + (i + 1));
    place(marker, n);
    $('markers').appendChild(marker);
    const item = document.createElement('div');
    item.className = 'note';
    item.innerHTML =
      '<div class="row"><span><b>' +
      (i + 1) +
      '</b><span class="location"></span></span><button aria-label="删除标记 ' +
      (i + 1) +
      '">' +
      icon('close', 17) +
      '</button></div>' +
      '<textarea rows="2" maxlength="220" placeholder="想把这里改成什么样？" aria-label="修改意见 ' +
      (i + 1) +
      '"></textarea>';
    const area = item.querySelector('textarea'),
      location = item.querySelector('.location');
    location.textContent = coord(n);
    area.value = n.text;
    area.oninput = () => {
      n.text = area.value;
      $('manualCopy').hidden = true;
    };
    area.onfocus = () => {
      selection = i;
      all('.pin').forEach((p, j) => p.classList.toggle('active', j === i));
    };
    item.querySelector('button').onclick = () => {
      notes.splice(i, 1);
      selection = Math.min(i, notes.length - 1);
      paintNotes();
    };
    $('notes').appendChild(item);
    let moved = false;
    marker.onpointerdown = (e) => {
      moved = false;
      marker.setPointerCapture(e.pointerId);
      e.stopPropagation();
    };
    marker.onpointermove = (e) => {
      if (!marker.hasPointerCapture(e.pointerId)) return;
      const pt = physical(e);
      if (pt.r > 233 || Math.hypot(n.x - pt.x, n.y - pt.y) < 1) return;
      moved = true;
      Object.assign(n, noteAt(pt, n.text));
      place(marker, n);
      location.textContent = coord(n);
      $('manualCopy').hidden = true;
    };
    marker.onclick = () => {
      if (!moved) focusNote(i);
    };
  });
}
function sceneTitle() {
  if (s.shot) return (s.depthBoost ? '增强 3D' : '原片轨迹') + ' · 第 ' + s.shot + ' 帧';
  return s.page === 6
    ? s.demo
      ? '固件演示'
      : s.stage !== 5
        ? '模拟断连'
        : scene >= 0
          ? scenes[scene]?.[0] || '自定义表盘'
          : '自定义表盘'
    : faces[s.page];
}
function describe() {
  let data =
    'TeslaDial 表盘设计 · ' +
    sceneTitle() +
    ' · 466 × 466 · ' +
    library[s.faceIndex].id +
    ' r' +
    library[s.faceIndex].revision;
  if (!s.shot && wasm.hasProjectedSurface() && PreviewFace.isHalo(library[s.faceIndex]))
    data += useA3D ? ' · A3D' : ' · 原版';
  if (s.shot && (s.lookX || s.lookY)) {
    const { yaw, pitch } = Halo.viewAngles(s);
    data += '\n手动视角 · 水平 ' + yaw.toFixed(1) + '°，俯仰 ' + pitch.toFixed(1) + '°';
  } else if (!s.shot && s.tiltEnabled && PreviewFace.isHalo(library[s.faceIndex])) {
    const { yaw, pitch } = Halo.driveLens(s);
    data += '\n行车镜头 · 水平 ' + yaw.toFixed(1) + '°，俯仰 ' + pitch.toFixed(1) + '°';
  }
  if (s.page === 6 && !s.demo && s.stage === 5) {
    data +=
      '\n' +
      gearNames[s.gear] +
      ' 挡   车速 ' +
      s.speed +
      '   ' +
      (s.rangeMode ? '续航 ' + s.km + ' km' : '电量 ' + s.soc + '%') +
      (s.gear && s.power < 0 ? '   回收 ' + -s.power + ' kW' : '');
    data +=
      '\n下栏 ' +
      segments.footer[s.footer] +
      '，提醒车速 ' +
      (s.limit ? s.limit + ' km/h' : '关闭') +
      '，车内 ' +
      s.cabin +
      '°C，车外 ' +
      s.outside +
      '°C';
    if (s.doors) data += '，开启 ' + $('door').selectedOptions[0].text;
    if (s.soft || s.hard) data += '，胎压 ' + $('tire').selectedOptions[0].text;
    if (s.charging) data += '，充电 ' + s.chargeKw + ' kW';
    if (s.heater) data += '，电池加热';
    if (s.idle) data += '，待机';
    if (s.slowing) data += '，减速';
  }
  data +=
    '\n表壳 ' +
    s.angle / 10 +
    '°，回正' +
    (s.level ? '开' : '关') +
    '，3D 倾斜 ' +
    segments.swing[s.swing] +
    '，横向 ' +
    formatG(s.lateral) +
    ' g，纵向 ' +
    formatG(s.forwardG) +
    ' g';
  data += '\n坐标已还原至投影前的固件画面，左上角为 (0, 0)';
  return (
    data +
    '\n' +
    notes
      .map((n, i) => i + 1 + '. (' + n.ux + ', ' + n.uy + ') ' + (n.text.trim() || '此处需要调整'))
      .join('\n')
  );
}
async function copyFeedback() {
  const text = describe();
  let done = false;
  try {
    await navigator.clipboard.writeText(text);
    done = true;
  } catch {}
  if (!done) {
    const area = $('manualCopy');
    area.hidden = false;
    area.value = text;
    area.select();
    try {
      done = document.execCommand('copy');
    } catch {}
    if (done) area.hidden = true;
  }
  notify(done ? '修改意见已复制，可直接粘贴到对话里' : '已选中文字，请手动复制');
}
function drawSnapshot(ctx, cx, cy, size) {
  ctx.save();
  ctx.translate(cx, cy);
  ctx.rotate((s.angle * Math.PI) / 1800);
  ctx.beginPath();
  ctx.arc(0, 0, size / 2, 0, Math.PI * 2);
  ctx.clip();
  if (light !== 75) ctx.filter = 'brightness(' + light / 75 + ')';
  ctx.drawImage(panel, -size / 2, -size / 2, size, size);
  ctx.restore();
}
function save(canvas, name) {
  canvas.toBlob((blob) => {
    if (!blob) {
      notify('导出失败，请重试');
      return;
    }
    const link = document.createElement('a');
    link.href = URL.createObjectURL(blob);
    link.download = 'TeslaDial-' + name + '.png';
    document.body.appendChild(link);
    link.click();
    link.remove();
    setTimeout(() => URL.revokeObjectURL(link.href), 60000);
  }, 'image/png');
}
function screenshot() {
  const out = document.createElement('canvas');
  out.width = out.height = 466;
  drawSnapshot(out.getContext('2d'), 233, 233, 466);
  save(out, library[s.faceIndex].id + '-' + sceneTitle());
}
function annotated() {
  const cv = document.createElement('canvas'),
    c = cv.getContext('2d');
  const font = (size, weight = 500) =>
    weight +
    ' ' +
    size +
    'px -apple-system, BlinkMacSystemFont, "PingFang SC", "Microsoft YaHei", sans-serif';
  const rows = notes.map((n) => {
    c.font = font(26);
    let lines = [],
      line = '';
    for (let ch of n.text.trim() || '此处需要调整') {
      if (ch === '\n' || c.measureText(line + ch).width > 602) {
        lines.push(line);
        line = '';
      }
      if (ch !== '\n') line += ch;
    }
    if (line) lines.push(line);
    return lines;
  });
  cv.width = 1472;
  cv.height = Math.max(906, 184 + rows.reduce((sum, l) => sum + l.length * 40 + 77, 0));
  const circle = (x, y, r, color) => {
    c.beginPath();
    c.arc(x, y, r, 0, Math.PI * 2);
    c.fillStyle = color;
    c.fill();
  };
  const text = (str, x, y, size, color = '#1a2926', weight = 500, align = 'left') => {
    c.font = font(size, weight);
    c.fillStyle = color;
    c.textAlign = align;
    c.textBaseline = 'middle';
    c.fillText(str, x, y);
  };
  const number = (x, y, i) => {
    circle(x, y, 21, 'white');
    circle(x, y, 18, '#d84520');
    text(String(i + 1), x, y + 1, 21, 'white', 700, 'center');
  };
  c.fillStyle = '#fff';
  c.fillRect(0, 0, cv.width, cv.height);
  c.fillStyle = '#eef3f2';
  c.fillRect(0, 0, 712, cv.height);
  text('TeslaDial', 48, 60, 35, '#172b26', 720);
  const renderer =
    !s.shot && wasm.hasProjectedSurface() && PreviewFace.isHalo(library[s.faceIndex])
      ? useA3D
        ? ' · A3D'
        : ' · 原版'
      : '';
  text(
    library[s.faceIndex].name + renderer + '    /    466 × 466',
    660,
    61,
    22,
    '#586b66',
    500,
    'right',
  );
  text('修改意见', 762, 60, 34, '#152925', 660);
  text(sceneTitle(), 1408, 60, 25, '#05795a', 560, 'right');
  const cx = 356,
    cy = 437,
    bodySize = 642,
    side = bodySize * screenFraction;
  drawDevice(c, panel, cx, cy, bodySize, s.angle / 10, light);
  notes.forEach((n, i) => {
    const x = cx + ((n.x - 233) * side) / 466,
      y = cy + ((n.y - 233) * side) / 466;
    let dx = x < cx ? -33 : 33,
      dy = y < cy ? -32 : 32;
    let best = -1;
    for (let j = 0; j < 12; j++) {
      const a = (j * Math.PI) / 6,
        ux = Math.cos(a) * 46,
        uy = Math.sin(a) * 46;
      if (x + ux < 29 || x + ux > 680 || y + uy > 771) continue;
      const nearest = Math.min(
        100,
        ...notes.map((p, k) =>
          k === i
            ? 100
            : Math.hypot(((p.x - n.x) * side) / 466 - ux, ((p.y - n.y) * side) / 466 - uy),
        ),
      );
      const score = nearest + 0.001 * ((x - cx) * ux + (y - cy) * uy);
      if (score > best) {
        best = score;
        dx = ux;
        dy = uy;
      }
    }
    c.beginPath();
    c.moveTo(x, y);
    c.lineTo(x + dx, y + dy);
    c.lineWidth = 5;
    c.strokeStyle = 'white';
    c.stroke();
    c.lineWidth = 3;
    c.strokeStyle = '#d84520';
    c.stroke();
    circle(x, y, 6, 'white');
    circle(x, y, 4, '#d84520');
    number(x + dx, y + dy, i);
  });
  const meta =
    s.page === 6 && s.stage === 5 && !s.demo
      ? gearNames[s.gear] + '   /   ' + s.speed + '   /   ' + (s.rangeMode ? s.km + ' km' : s.soc + '%')
      : sceneTitle();
  text(meta, cx, 810, 26, '#142c24', 600, 'center');
  text(
    '表壳 ' +
      s.angle / 10 +
      '°     回正' +
      (s.level ? '开' : '关') +
      '     3D 倾斜 ' +
      segments.swing[s.swing] +
      '     横向 ' +
      formatG(s.lateral) +
      ' g     纵向 ' +
      formatG(s.forwardG) +
      ' g',
    cx,
    856,
    19,
    '#536762',
    500,
    'center',
  );
  let y = 132;
  rows.forEach((lines, i) => {
    c.fillStyle = '#e2eae7';
    c.fillRect(762, y - 28, 644, 1);
    number(783, y + 12, i);
    text(coord(notes[i]), 824, y + 13, 20, '#627570');
    y += 57;
    lines.forEach((line) => {
      text(line, 775, y, 26);
      y += 40;
    });
    y += 20;
  });
  text('坐标以原始表盘左上角为原点，单位为像素', 763, cv.height - 40, 19, '#687a74');
  save(cv, sceneTitle() + '-修改标注');
}
$('annotate').onclick = () => markup(!editing);
$('clear').onclick = () => {
  if (undoNotes) {
    notes = undoNotes;
    undoNotes = null;
  } else {
    undoNotes = notes;
    notes = [];
  }
  selection = -1;
  paintNotes();
};
$('copy').onclick = copyFeedback;
$('saveNotes').onclick = annotated;
$('download').onclick = screenshot;
