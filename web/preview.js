// Browser surface adapter. Only typed data crosses this boundary, never user code.
const PreviewFace = (() => {
  const isHalo = (face) => face?.format === 'tesladial/halo-1';
  function compile(face, sdk) {
    const matrix = face?.format === 'tesladial/matrix-1';
    const retro = face?.format === 'tesladial/retro-1';
    if (!matrix && !retro && !isHalo(face)) return sdk.compile(face);
    if ('layers' in face) throw Error('网页专用模板不支持 layers');
    const meta = { ...face };
    const { hueOffset, accent } = face;
    if (isHalo(face) && (!Number.isInteger(hueOffset) || hueOffset < 0 || hueOffset > 359))
      throw Error('hueOffset 必须是 0 到 359 的整数');
    if (isHalo(face) && (typeof accent !== 'string' || !/^#[0-9a-f]{6}$/i.test(accent)))
      throw Error('accent 需要六位十六进制颜色');
    delete meta.hueOffset;
    delete meta.accent;
    // Reserve a place in the UI's shelf, including ID, name and revision checks.
    // This internal registration is never exported or transmitted as a v1 pack.
    return sdk.compile({
      ...meta,
      format: sdk.format,
      layers: [
        { type: 'gear', x: 233, y: 61, style: 'pill', color: retro ? '#00DCFF' : matrix ? '#BEFF42' : '#52EFA8' },
        { type: 'speed', x: 233, y: 200, size: 112, triple: 112, color: '#FFFFFF' },
        { type: 'energy', x: 233, y: 381, size: 52, color: '#F5F8FA' },
      ],
    });
  }
  function a3d(instance, ptr, face, v) {
    // The WASM runtime can grow memory on the first frame. Pass a pointer
    // and create JS views only after the C++ renderer returns.
    return instance.haloFrame(
      ptr,
      v.speed,
      v.gear.charCodeAt(0),
      v.soc,
      v.km,
      v.range,
      v.over,
      v.alert,
      v.footer,
      v.tiltX,
      v.tiltY,
      face.hueOffset,
      parseInt(face.accent.slice(1), 16),
      v.fixedColor || 0,
    );
  }
  function instantiate(module) {
    let instance;
    function surface(
      ptr,
      index,
      speed,
      gear,
      soc,
      km,
      range,
      over,
      alert,
      footer,
      shot,
      tiltX,
      tiltY,
      lookX,
      lookY,
      depthBoost,
      fixedColor,
    ) {
      const face = library[index];
      if (!isHalo(face)) return 0;
      const view = {
        speed,
        gear: String.fromCharCode(gear),
        soc,
        km,
        range,
        over,
        alert,
        footer,
        shot,
        tiltX,
        tiltY,
        lookX,
        lookY,
        depthBoost,
        fixedColor,
      };
      if ((useA3D || fixedColor) && !shot) {
        const hit = PreviewFace.a3d(instance, ptr, face, view);
        if (hit) return hit;
        if (instance === wasm) {
          useA3D = false;
          notify('A3D 资源不足，已切回原版');
        }
      }
      return Halo.paint(new Uint16Array(instance.memory.buffer, ptr, 466 * 466), face, view);
    }
    instance = new WebAssembly.Instance(module, {
      wasi_snapshot_preview1: { fd_seek: () => 8, fd_close: () => 8, fd_write: () => 8 },
      studio: { surface },
    }).exports;
    return instance;
  }
  return { compile, isHalo, instantiate, a3d };
})();
if (typeof module !== 'undefined' && module.exports) module.exports = PreviewFace;
