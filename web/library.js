// The second WASM instance renders covers, leaving the live UI, clock and motion untouched.
const packData = JSON.parse(
  new TextDecoder().decode(Uint8Array.from(atob('__FACE_DATA__'), (c) => c.charCodeAt(0))),
);
// Gallery, arrow keys and the round-screen menu use the same slot order.
const library = [],
  presetCount = packData.designs.length,
  faceKey = 'TeslaDial/library/2';
let dialColors = {};
function stepFace(direction) {
  switchFace((s.faceIndex + direction + library.length) % library.length);
}
const miniCanvas = document.createElement('canvas');
miniCanvas.width = miniCanvas.height = 466;
let mini,
  displayedFace = -1,
  memoryOnly = false;
function miniPanel(index, i = 0) {
  const [, patch, command = 1] = scenes[i];
  const state = { ...initial, ...patch, faceIndex: index, unixSeconds: Math.floor(Date.now() / 1000) };
  const words = new Int32Array(mini.memory.buffer, mini.controls(), keys.length);
  keys.forEach((k, j) => (words[j] = state[k] || 0));
  mini.frame(1000, command, 0, 0);
  if (i === 1) for (let j = 1; j < 9; ++j) mini.frame(1000 + j * 68, 0, 0, 0);
  const bytes = new Uint8ClampedArray(mini.memory.buffer, mini.pixels(), 466 * 466 * 4);
  miniCanvas.getContext('2d').putImageData(new ImageData(bytes, 466, 466), 0, 0);
  return miniCanvas;
}
function putFace(f, target = -1) {
  // Store the editable Summer file as selected, but keep the speed palette
  // underneath its fixed-color override so the on-dial reset also works.
  const summer = f.id === packData.summer.id && f.format === DialSDK.format2;
  const fixed = summer && f.colors.length === 1;
  const packet = PreviewFace.compile(fixed ? {...f, colors: savedPalettes.get(f.id) || packData.summer.colors} : f, DialSDK);
  for (const renderer of [mini, wasm]) {
    new Uint8Array(renderer.memory.buffer, renderer.faceBuffer(), packet.length).set(packet);
    const slot = renderer.addFace(target);
    if (slot !== (target < 0 ? library.length : target))
      throw Error('表盘校验未通过，或自定义槽已满');
    target = slot;
    const saved = dialColors[f.id];
    if (f.id === retroId && Array.isArray(saved) && saved.length === 4 && saved.every(validInk)) {
      renderer.setRetroColors(...saved);
    } else {
      // A single RGB value is the former linked inner scale and needle.
      const color = summer ? (fixed ? parseInt(f.colors[0].color.slice(1), 16) : 0) : saved;
      renderer.setColor(slot, validInk(color) ? color : 0);
    }
  }
  if (library[target] && library[target].colors?.length > 1 && f.colors?.length > 1)
    savedPalettes.delete(f.id);
  library[target] = f;
  return target;
}
function saveDialColor(index, color) {
  const f = library[index];
  if (f.id === packData.summer.id) {
    if (f.colors.length > 1) savedPalettes.set(f.id, f.colors);
    f.colors = color ? [{speed: 0, color: '#' + color.toString(16).padStart(6, '0')}]
                     : savedPalettes.get(f.id) || packData.summer.colors;
    syncMotionEditor(f);
  } else if (f.id === retroId) {
    dialColors[f.id] = retroPalette();
    mini.setRetroColors(...dialColors[f.id]);
    syncRetroEditor();
  } else {
    dialColors[f.id] = color;
  }
  if (f.id !== retroId) mini.setColor(index, color);
  storeLibrary();
  refreshCovers();
  if (memoryOnly) notify('浏览器未开放存储，配色仅本次有效');
}
function storeLibrary() {
  try {
    localStorage.setItem(
      faceKey,
      JSON.stringify({ colors: dialColors, current: library[s.faceIndex].id, user: library.slice(presetCount) }),
    );
  } catch {
    memoryOnly = true;
  }
}
function syncLibrary() {
  if (displayedFace === s.faceIndex) return;
  const newList = displayedFace < 0;
  displayedFace = s.faceIndex;
  const f = library[s.faceIndex];
  $('retroColorsTab').hidden = f.id !== retroId;
  if (f.id === retroId) syncRetroEditor();
  else if (activeTab === 'retroColors') tab('car');
  syncMotionEditor(f);
  $('styleName').textContent = f.title || f.name;
  $('library').title = '切换表盘 · ' + f.name;
  $('library').setAttribute('aria-label', '表盘库 · ' + (f.title || f.name));
  if (!s.demo) storeLibrary();
  if (newList) {
    thumbnails();
    presetMark(scene);
  } else refreshCovers();
}
function refreshCovers() {
  all('#rail canvas').forEach((cv, i) => drawThumbnail(cv, miniPanel(s.faceIndex, i)));
}
function switchFace(i) {
  if (s.shot) stop();
  s.faceIndex = i;
  if (displayedFace === i) displayedFace = -1;
  if (s.page === 6 && (s.stage === 5 || s.demo)) render(10);
  else choose(0);
  if ($('collection').open) $('collection').close();
  if (memoryOnly) notify('浏览器未开放本地存储，当前表盘仅本次有效');
}
function drawLibrary() {
  const cards = $('cards');
  cards.replaceChildren();
  library.forEach((f, i) => {
    const b = document.createElement('button'),
      cv = document.createElement('canvas'),
      text = document.createElement('strong'),
      sub = document.createElement('small');
    b.type = 'button';
    b.className = 'cover';
    b.dataset.face = f.id;
    b.setAttribute('aria-pressed', i === s.faceIndex);
    b.title = f.id + ' · r' + f.revision + (f.author ? ' · ' + f.author : '');
    cv.width = cv.height = 300;
    drawThumbnail(cv, miniPanel(i));
    text.textContent = f.title || f.name;
    sub.textContent = i < presetCount ? f.name.toUpperCase() : '自定义 · r' + f.revision;
    b.append(cv, text, sub);
    b.onclick = () => switchFace(i);
    cards.appendChild(b);
  });
  const webOnly = PreviewFace.isHalo(library[s.faceIndex]);
  $('exportFace').textContent = s.faceIndex < presetCount ? '导出模板' : '导出当前表盘';
  statusFace(
    [
      webOnly && '此款仅供网页预览，可导出模板保存配色。',
      memoryOnly && '此浏览器只在当前页面保留调整结果，请导出保存。',
    ]
      .filter(Boolean)
      .join(' '),
  );
}
function statusFace(msg) {
  $('faceStatus').textContent = msg;
  $('faceStatus').hidden = !msg;
}
function downloadSource(content, name) {
  const a = document.createElement('a');
  const isText = typeof content === 'string';
  const blob = new Blob([isText ? content : JSON.stringify(content, null, 2) + '\n'], {
    type: isText ? 'text/markdown;charset=utf-8' : 'application/json',
  });
  a.href = URL.createObjectURL(blob);
  a.download = name;
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 30000);
}
function setupLibrary() {
  try {
    const saved = JSON.parse(localStorage.getItem(faceKey) || 'null')?.colors;
    if (saved && typeof saved === 'object' && !Array.isArray(saved)) dialColors = saved;
  } catch { /* session-only storage */ }
  for (const face of packData.designs) putFace(face);
  s.faceIndex = 0;
  try {
    const prior = JSON.parse(localStorage.getItem(faceKey) || 'null');
    // Carry over a matching selection only. Leave the previous library's files intact.
    const current = prior?.current ?? JSON.parse(localStorage.getItem('TeslaDial/library/1'))?.current;
    if (Array.isArray(prior?.user)) {
      for (const f of prior.user.slice(0, 4)) {
        try {
          // Keep custom colors and motion when upgrading a saved Summer preset.
          if (f.id === packData.summer.id && f.revision < 5 && f.format === DialSDK.format2) {
            f.style = {background: 'black', motion: 'digits', ...f.style, fadeMs: 0};
            f.revision = packData.summer.revision;
          }
          if (!library.some((a) => a.id === f.id)) putFace(f);
        } catch {
          /* discard corrupt user packs */
        }
      }
    }
    const saved = library.findIndex((f) => f.id === current);
    if (saved >= 0) s.faceIndex = saved;
  } catch {
    memoryOnly = true;
  }
  if (packData.summerStart && library.length === presetCount && !startDrive && !startReel) {
    s.faceIndex = putFace(packData.summer);
    if (packData.retroStart) s.faceIndex = library.findIndex(f => f.id === 'studio.retro');
    else if (packData.matrixStart) s.faceIndex = library.findIndex(f => f.id === 'studio.matrix');
  }
  setupMotionEditor();
  setupRetroEditor();
  if (startReel || startDrive) s.faceIndex = 0;
  const dialog = $('collection');
  $('facePrev').onclick = () => stepFace(-1);
  $('faceNext').onclick = () => stepFace(1);
  document.addEventListener('keydown', (e) => {
    if (
      editing ||
      dialog.open ||
      Comparison.active() ||
      e.altKey ||
      e.ctrlKey ||
      e.metaKey ||
      e.target.closest('input, select, textarea, [contenteditable]')
    )
      return;
    if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') {
      e.preventDefault();
      stepFace(e.key === 'ArrowRight' ? 1 : -1);
    }
  });
  $('library').onclick = () => {
    drawLibrary();
    dialog.showModal();
  };
  $('closeCollection').onclick = () => dialog.close();
  $('starter').onclick = () => downloadSource(packData.summer, 'Summer.dial.json');
  $('exportFace').onclick = () => {
    const f = { ...library[s.faceIndex] };
    if (s.faceIndex < presetCount) {
      f.id = 'my.' + f.id;
      f.title = '我的' + f.title;
      f.name = 'My ' + f.name;
      delete f.author;
    }
    downloadSource(f, f.id + '.dial.json');
  };

}

// Keep the original speed stops while temporarily switching to a solid color.
// The exported file is always exactly the descriptor used by both WASM instances.
const savedPalettes = new Map();
function syncMotionEditor(face) {
  const enabled = face.format === DialSDK.format2;
  $('effectsTab').hidden = !enabled;
  if (!enabled) {
    if (activeTab === 'effects') tab('car');
    return;
  }
  const rainbow = face.colors.length > 1;
  if (rainbow) savedPalettes.set(face.id, face.colors);
  else $('fixedInk').value = face.colors[0].color;
  $('fixedInk').hidden = rainbow;
  $('palette').value = rainbow ? 'speed' : 'fixed';
  $('parkMode').value = face.style.park;
  $('effectFade').closest('.slider').hidden = face.id === packData.summer.id;
  for (const input of all('[data-effect]')) {
    const key = input.dataset.effect;
    input.value = face.style[key];
    progress(input,Number(input.value),0,Number(input.max));
    input.parentElement.querySelector('output').textContent =
      input.value + (key === 'fadeMs' ? ' ms' : '%');
  }
}
function setupMotionEditor() {
  function apply() {
    const index = s.faceIndex, face = library[index];
    if (face.format !== DialSDK.format2) return;
    const style = { ...face.style, park: $('parkMode').value };
    for (const input of all('[data-effect]')) style[input.dataset.effect] = Number(input.value);
    const colors = $('palette').value === 'fixed' ?
      [{speed: 0, color: $('fixedInk').value}] : savedPalettes.get(face.id) || packData.summer.colors;
    const edited = { ...face, style, colors };
    putFace(edited, index);
    syncMotionEditor(edited);
    storeLibrary();
    render(10);
  }
  for (const input of all('[data-effect],#fixedInk,#palette,#parkMode')) {
    input.oninput = apply;
    input.onchange = refreshCovers;
  }
  $('saveMotion').onclick = () => $('exportFace').click();

}

// Stored in the same order as the four color channels on the WASM bridge.
// Zero means the original ink for that part, including the linked-color reset.
const retroId = 'studio.retro';
const retroLabels = ['外圈 KM/H', '内圈 MPH · 挡位', '指针 · 轴心', '机械字轮'];
const retroOriginal = [0xfffcee, 0x00dcff, 0x00dcff, 0xfffcee];
const retroThemes = [
  ['经典', [0, 0, 0, 0]],
  ['琥珀', [0xffe5b1, 0xff9f32, 0xff5329, 0xffcc70]],
  ['青瓷', [0xd5ffeb, 0x42d7ab, 0xc4ff61, 0x8fffd6]],
  ['霓虹', [0xe4d5ff, 0xa782ff, 0xff4e9d, 0x61e8ff]],
];
const validInk = v => Number.isInteger(v) && v >= 0 && v <= 0xffffff;
const retroPalette = () => retroLabels.map((_, i) => wasm.retroColor(i));
const displayInk = (v, i) => '#' + (v || retroOriginal[i]).toString(16).padStart(6, '0');
function syncRetroEditor() {
  const colors = retroPalette().map(displayInk);
  all('#retroThemes button').forEach((button, i) => {
    const preset = retroThemes[i][1].map(displayInk);
    button.setAttribute('aria-pressed', colors.every((c, j) => c === preset[j]));
  });
  all('#retroParts .row').forEach((row, i) => {
    const [swatch, hex] = row.querySelectorAll('input');
    if (swatch.value !== colors[i]) swatch.value = colors[i];
    if (document.activeElement !== hex) hex.value = colors[i].toUpperCase();
  });
}
function updateRetroAvailability() {
  const controls = $('retroControls');
  const disabled = !!s.demo || s.page !== 6 || s.stage !== 5;
  if (controls.disabled !== disabled) controls.disabled = disabled;
  const hint = s.demo ? '演示中可长按盘面试色，退出演示后恢复。'
    : s.page === 34 || s.page === 35 ? '正在盘面调色，保存或取消后可继续编辑。'
    : disabled ? '回到行车表盘即可预览配色。'
    : memoryOnly ? '浏览器未开放存储，配色仅本次有效。'
    : '点击色块或输入色值，修改会自动保存在本浏览器。';
  if ($('retroHint').textContent !== hint) $('retroHint').textContent = hint;
}
function setupRetroEditor() {
  let timer;
  function apply(palette) {
    if (library[s.faceIndex].id !== retroId || $('retroControls').disabled) return;
    wasm.setRetroColors(...palette);
    mini.setRetroColors(...palette);
    dialColors[retroId] = palette;
    storeLibrary();
    syncRetroEditor();
    render(11);
    // Don't repeatedly redraw the entire scenario strip during a color drag.
    clearTimeout(timer);
    timer = setTimeout(refreshCovers, 140);
  }
  $('retroReset').onclick = () => apply(retroThemes[0][1]);
  for (const [name, palette] of retroThemes) {
    const button = document.createElement('button');
    button.type = 'button';
    const stripe = document.createElement('span');
    stripe.setAttribute('aria-hidden', 'true');
    for (const color of palette.map(displayInk)) {
      const ink = document.createElement('i');
      ink.style.background = color;
      stripe.append(ink);
    }
    button.append(stripe, name);
    button.onclick = () => apply(palette);
    $('retroThemes').append(button);
  }
  retroLabels.forEach((label, i) => {
    const row = document.createElement('div');
    row.className = 'row';
    const title = document.createElement('label');
    title.className = 'label';
    title.textContent = label;
    const swatch = document.createElement('input');
    swatch.type = 'color';
    title.htmlFor = swatch.id = 'retroInk' + i;
    const hex = document.createElement('input');
    hex.type = 'text';
    hex.setAttribute('aria-label', label + ' 色值');
    hex.maxLength = 7;
    hex.spellcheck = false;
    hex.autocomplete = 'off';
    function edit(value) {
      if (!/^#?[0-9a-f]{6}$/i.test(value)) return false;
      const ink = parseInt(value.replace('#', ''), 16);
      if (!(ink & 0xf8fcf8)) return false; // would disappear on the RGB565 display
      const next = retroPalette();
      if (ink !== (next[i] || retroOriginal[i])) {
        next[i] = ink;
        apply(next);
      }
      return true;
    }
    swatch.oninput = () => edit(swatch.value);
    hex.oninput = () => edit(hex.value);
    hex.onfocus = () => hex.select();
    hex.onkeydown = e => { if (e.key === 'Enter') hex.blur(); };
    function finish(e) {
      if (!edit(e.target.value)) notify('请输入可在黑底上显示的六位色值');
      syncRetroEditor();
    }
    hex.onblur = swatch.onchange = finish;
    row.append(title, swatch, hex);
    $('retroParts').append(row);
  });
}
