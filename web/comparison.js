// Compare both paths at the same pose, without mutating the live display.
const Comparison = (() => {
  const names = ['原版 · 932 × 932', '原版 · 466 × 466', 'A3D · 466 × 466'];
  let module,
    bench,
    generation = 0;
  const active = () => $('comparison').open;
  function sync(visible) {
    $('rendererChoice').hidden = !visible;
    $('renderOriginal').setAttribute('aria-pressed', String(!useA3D));
    $('renderA3D').setAttribute('aria-pressed', String(useA3D));
  }
  function select(value) {
    if (useA3D === value) return;
    useA3D = value;
    render(11);
    refreshCovers();
  }
  function samples(count) {
    return Array.from({ length: count }, (_, i) => {
      const pose = bench.benchPose(Math.round((8000 * i) / count));
      return {
        shot: 0,
        gear: 'D',
        speed: Math.round(88 + 49 * Math.sin((i * 2 * Math.PI) / count)),
        soc: 72,
        km: 356,
        range: +(i % 4 === 3),
        over: 0,
        alert: 0,
        footer: 0,
        tiltX: (pose >>> 12) - 1000,
        tiltY: (pose & 4095) - 1000,
      };
    });
  }
  // Separate reactor. Its RGBA scratch array has room for a complete RGB565 frame.
  // Do not touch the active or thumbnail renderer or count UI conversion and paint.
  const breathe = () => new Promise((resolve) => requestAnimationFrame(resolve));
  async function measure(count, progress, cancelled) {
    if (!bench) {
      bench = PreviewFace.instantiate(module);
      bench._initialize();
    }
    const ptr = bench.pixels(),
      face = library[s.faceIndex];
    const views = samples(count);
    const runs = [
      (v) => Halo.paint(new Uint16Array(bench.memory.buffer, ptr, 466 * 466), face, v),
      (v) => Halo.paint(new Uint16Array(bench.memory.buffer, ptr, 466 * 466), face, v, true),
      (v) => PreviewFace.a3d(bench, ptr, face, v),
    ];
    const timings = runs.map(() => []);
    // Each path sees all frames. Rotate the first renderer every frame.
    for (let i = -6; i < count; i++) {
      if (cancelled()) return;
      const view = views[(i + count) % count];
      let center;
      for (let j = 0; j < 3; j++) {
        const k = (i + j + 6) % 3;
        const t = performance.now();
        const hit = runs[k](view);
        const elapsed = performance.now() - t;
        if (
          !hit ||
          (center &&
            (Math.abs((hit >>> 16) - (center >>> 16)) > 1 ||
              Math.abs((hit & 65535) - (center & 65535)) > 1))
        )
          throw Error('电量触点不一致或画面未生成，本次结果已丢弃');
        center = hit;
        if (i >= 0) timings[k].push(elapsed);
      }
      progress(Math.max(0, i + 1), count);
      if (i % 2 || i < 0) await breathe();
    }
    return timings.map((values) => {
      const sorted = values.slice().sort((a, b) => a - b);
      return {
        median: (sorted[Math.floor((count - 1) / 2)] + sorted[Math.floor(count / 2)]) / 2,
        p95: sorted[Math.ceil(0.95 * count) - 1],
        values,
      };
    });
  }
  function show(stats) {
    const longest = Math.max(...stats.map((row) => row.median), 0.01);
    $('benchResults').replaceChildren(
      ...stats.map(({ median, p95 }, i) => {
        const row = document.createElement('div');
        row.className = 'benchSample';
        row.innerHTML =
          '<div><strong></strong><b></b></div><div class="benchPath"><i></i></div><small></small>';
        row.querySelector('strong').textContent = names[i];
        row.querySelector('b').textContent = median.toFixed(2) + ' ms';
        row.querySelector('i').style.width = (100 * median) / longest + '%';
        row.querySelector('small').textContent = 'P95  ' + p95.toFixed(2) + ' ms';
        return row;
      }),
    );
  }
  async function start() {
    const token = ++generation;
    const cancelled = () => token !== generation || !active();
    const button = $('testAgain'),
      status = $('benchState');
    button.disabled = true;
    $('benchResults').innerHTML = '<div class="benchPending">正在预热渲染器…</div>';
    status.textContent = '请保持此页面可见';
    try {
      await breathe();
      const stats = await measure(
        48,
        (n, count) => {
          if (n)
            $('benchResults').firstChild.textContent = '正在对比同一组画面  ' + n + ' / ' + count;
        },
        cancelled,
      );
      if (cancelled()) return;
      show(stats);
      status.textContent = '每组 48 帧 · 单帧中位数';
    } catch (e) {
      if (cancelled()) return;
      $('benchResults').textContent = e.message;
      status.textContent = '测速未完成';
    } finally {
      if (!cancelled()) button.disabled = false;
    }
  }
  function setup(wasmModule) {
    module = wasmModule;
    $('renderOriginal').onclick = () => select(false);
    $('renderA3D').onclick = () => select(true);
    $('measure').onclick = () => {
      $('comparison').showModal();
      start();
    };
    $('testAgain').onclick = start;
    $('endBench').onclick = () => $('comparison').close();
    $('comparison').onclose = () => {
      generation++;
      wake();
    };
  }
  return { active, setup, sync, measure };
})();
