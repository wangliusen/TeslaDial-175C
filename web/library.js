// The second WASM instance renders covers, leaving the live UI, clock and motion untouched.
const packData = JSON.parse(
  new TextDecoder().decode(Uint8Array.from(atob('__FACE_DATA__'), (c) => c.charCodeAt(0))),
);
// Gallery, arrow keys and the round-screen menu use the same slot order.
const library = [],
  presetCount = packData.designs.length,
  faceKey = 'TeslaDial/library/2';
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
  const packet = PreviewFace.compile(f, DialSDK);
  for (const renderer of [mini, wasm]) {
    new Uint8Array(renderer.memory.buffer, renderer.faceBuffer(), packet.length).set(packet);
    const slot = renderer.addFace(target);
    if (slot !== (target < 0 ? library.length : target))
      throw Error('表盘校验未通过，或自定义槽已满');
    target = slot;
  }
  if (library[target] && library[target].colors?.length > 1 && f.colors?.length > 1)
    savedPalettes.delete(f.id);
  library[target] = f;
  return target;
}
function storeLibrary() {
  try {
    localStorage.setItem(
      faceKey,
      JSON.stringify({ current: library[s.faceIndex].id, user: library.slice(presetCount) }),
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
  }
  setupMotionEditor();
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
