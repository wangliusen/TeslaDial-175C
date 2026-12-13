// A lathe mesh for the metal, glass and light guide in Halo. X/Y are dial pixels,
// positive Z points out of the display. The depth buffer is independent of GPU
// availability, so the same geometry is used in Safari, file:// and the exporter.
const HaloSolid = (() => {
  const rad = Math.PI / 180;
  const sections = 288;
  const sin = new Float64Array(sections + 1);
  const cos = new Float64Array(sections + 1);
  for (let i = 0; i <= sections; i++) {
    const a = (i / sections - 0.5) * Math.PI * 2;
    sin[i] = Math.sin(a);
    cos[i] = -Math.cos(a);
  }
  // Reusable scanline buffers. Interpolate reciprocal eye distance in screen
  // space, so the top lip and the shoulder correctly hide the far side.
  const buffers = new Map();
  const black = new Uint32Array(new Uint8Array([0, 0, 0, 255]).buffer)[0];
  let image, depth, side;
  function vertex() {
    return { x: 0, y: 0, z: 0, r: 0, g: 0, b: 0 };
  }
  const guideStep = 0.82;
  const rowLength = Math.max(sections, Math.ceil(242 / guideStep)) + 1;
  let row0 = Array.from({ length: rowLength }, vertex);
  let row1 = Array.from({ length: rowLength }, vertex);
  function triangle(a, b, c) {
    let t;
    if (a.y > b.y) {
      t = a;
      a = b;
      b = t;
    }
    if (b.y > c.y) {
      t = b;
      b = c;
      c = t;
    }
    if (a.y > b.y) {
      t = a;
      a = b;
      b = t;
    }
    const y0 = Math.max(0, Math.ceil(a.y)),
      y1 = Math.min(side, Math.ceil(c.y));
    if (y0 >= y1) return;
    const abx = b.x - a.x,
      acx = c.x - a.x,
      aby = b.y - a.y,
      acy = c.y - a.y;
    const det = abx * acy - acx * aby;
    if (Math.abs(det) < 1e-8) return;
    const k = 1 / det;
    const dz = ((b.z - a.z) * acy - (c.z - a.z) * aby) * k;
    const dr = ((b.r - a.r) * acy - (c.r - a.r) * aby) * k;
    const dg = ((b.g - a.g) * acy - (c.g - a.g) * aby) * k;
    const db = ((b.b - a.b) * acy - (c.b - a.b) * aby) * k;
    const pixels = image.data;
    for (let y = y0; y < y1; y++) {
      const f = (y - a.y) / acy;
      const u = a.x + acx * f;
      const v =
        y < b.y ? a.x + (abx * (y - a.y)) / aby : b.x + ((c.x - b.x) * (y - b.y)) / (c.y - b.y);
      const lo = Math.max(0, Math.ceil(Math.min(u, v)));
      const hi = Math.min(side, Math.ceil(Math.max(u, v)));
      if (hi <= lo) continue;
      let z = a.z + (c.z - a.z) * f + dz * (lo - u);
      const r = a.r + (c.r - a.r) * f;
      const g = a.g + (c.g - a.g) * f;
      const b0 = a.b + (c.b - a.b) * f;
      let p = y * side + lo;
      for (let x = lo; x < hi; x++, p++, z += dz) {
        if (z < depth[p]) continue;
        depth[p] = z;
        const offset = x - u,
          j = p * 4;
        pixels[j] = r + dr * offset;
        pixels[j + 1] = g + dg * offset;
        pixels[j + 2] = b0 + db * offset;
      }
    }
  }

  // Each row is radius, height, outward normal inclination and finish.
  // The bowl is recessed; the rolled shoulder catches the strip lights below it.
  const shell = [
    [193, -97, 170, 0],
    [204, -94, 145, 0],
    [214, -84, 124, 0],
    [218, -76, 107, 0],
    [220, -65, 97, 0],
    [220.6, -54, 90, 0],
    [220.3, -48, 82, 0],
    [219, -43, 70, 0],
    [217, -39, 53, 0],
    [214, -36, 32, 0],
    [211, -35, 14, 0],
    [209, -35, 0, 0],
    [204, -36, -14, 1],
    [194, -40, -21, 1],
    [169, -49, -20, 1],
    [150, -56, -19, 1],
    [138, -60, -16, 1],
    [127, -62, -8, 1],
    [118, -63, -4, 1],
    [105, -63, 0, 1],
    [83, -63, 0, 1],
    [0, -63, 0, 1],
  ];
  const spindle = [
    [117, -63, 90, 2],
    [116.4, -60.8, 72, 2],
    [115.5, -59, 50, 2],
    [114, -58, 30, 2],
    [112, -57.2, 13, 2],
    [110, -57, 4, 2],
    [108, -56.8, 6, 2],
    [105, -56.2, 18, 2],
    [103, -54.7, 39, 2],
    [101, -52, 60, 3],
    [99, -48, 69, 3],
    [96, -38, 74, 3],
    [93, -26, 77, 3],
    [90, -13, 78, 3],
    [87, 0, 77, 3],
    [85, 8, 72, 3],
    [84, 10, 66, 3],
    [82.8, 11, 56, 3],
    [81, 11, 65, 4],
    [81, 12, 77, 4],
    [82.5, 13, 100, 5],
    [83, 14, 90, 5],
    [83.1, 17.2, 88, 5],
    [82.8, 18.6, 67, 5],
    [82, 19.6, 44, 5],
    [81, 20, 14, 5],
    [79.5, 20, 0, 6],
    [78, 20.6, -9, 6],
    [76, 21, -3, 6],
    [70, 21.4, 1, 6],
    [48, 21.7, 1, 6],
    [0, 22, 0, 6],
  ];
  function gaussian(x) {
    return Math.exp(-x * x);
  }
  function tone(h) {
    const c = (((h % 360) + 360) % 360) / 60;
    function f(n) {
      const x = (n + c) % 6;
      return 1 - Math.max(0, Math.min(x, 4 - x, 1));
    }
    return [f(5), f(3), f(1)];
  }

  // Inward distance, height, peak emission and white scatter along a section
  // of the light guide. It curves down into the bowl, underneath the numerals.
  const guideRadius = 210;
  const diffuser = [
    [0, -32, 255, 254],
    [1.6, -32.2, 255, 232],
    [4, -32.6, 252, 178],
    [8, -33.4, 244, 107],
    [12, -34.5, 218, 59],
    [16, -35.6, 185, 40],
    [22, -37.2, 138, 26],
    [29, -39.3, 88, 14],
    [36, -41.3, 55, 10],
    [45, -44, 29, 6],
    [57, -47, 11, 4],
    [69, -51, 5, 3],
    [81, -55, 3, 3],
  ];
  function draw(ctx, cam, hue, angle, amount, lamp) {
    const n = ctx.canvas.width;
    // Each camera frame completely replaces the old scene, including the
    // unlit area outside the mesh. An alpha hole there would retain old ticks
    // when the export camera composites the next frame onto its focus buffers.
    if (!buffers.has(n)) {
      const data = ctx.createImageData(n, n);
      buffers.set(n, {
        image: data,
        pixels: new Uint32Array(data.data.buffer),
        depth: new Float32Array(n * n),
      });
    }
    side = n;
    const buf = buffers.get(n);
    image = buf.image;
    depth = buf.depth;
    buf.pixels.fill(black);
    depth.fill(0);
    const fit = n / 466,
      centerX = n * 0.5 - 0.5 + cam.shiftX * fit,
      centerY = n * 0.5 - 0.5 + cam.shiftY * fit;
    const { cy, sy, cp, sp, k, f, raise } = cam;
    const eyeX = sy * cp * f,
      eyeY = sp * f,
      eyeZ = cy * cp * f;
    const [tr, tg, tb] = tone(hue);
    const level = Math.min(1, amount / 11);
    // Sample the reflected studio environment in object space. Bright vertical
    // strips travel across the curved wall as its normals turn away from the eye.
    function lathe(profile) {
      let first = true;
      for (const [r, z0, normal, material] of profile) {
        // Keep the bottom seated on the bowl and move the cap independently.
        // In the filmed view the lip is level with the floating white scale.
        const neck = profile === spindle ? Math.max(0, Math.min(1, (z0 + 52) / 72)) : 0;
        const socket = Math.max(0, Math.min(1, (-z0 - 35) / 21));
        const z = z0 * raise + neck * (cam.cap - 22 * raise) - 13 * socket;
        const nr = Math.sin(normal * rad),
          nz = Math.cos(normal * rad);
        for (let i = 0; i <= sections; i++) {
          const p = row1[i];
          const dx = sin[i],
            dy = cos[i];
          const x = r * dx,
            y = r * dy;
          const yz = sy * x + cy * z;
          const iz = 1 / (1 - (cp * yz + sp * y) / f);
          p.x = centerX + (cy * x - sy * z) * iz * k * fit;
          p.y = centerY + (cp * y - sp * yz) * iz * k * fit;
          p.z = iz;
          const vx = eyeX - x,
            vy = eyeY - y,
            vz = eyeZ - z;
          const iv = 1 / Math.sqrt(vx * vx + vy * vy + vz * vz);
          const nx = nr * dx,
            ny = nr * dy;
          const dot = (vx * nx + vy * ny + vz * nz) * iv;
          const rx = 2 * dot * nx - vx * iv,
            ry = 2 * dot * ny - vy * iv,
            rz = 2 * dot * nz - vz * iv;
          const bearing = Math.atan2(rx, ry);
          const fresnel = (1 - Math.abs(dot)) ** 2;
          const theta = (360 * i) / sections - 180;
          const left = gaussian((bearing + 1.56) / 0.39);
          const right = gaussian((bearing - 1.87) / 0.48);
          const key =
            gaussian((bearing + 1.64) / 0.099) + 0.73 * gaussian((bearing - 1.74) / 0.125);
          const light = 0.5 * left + 0.34 * right + 0.54 * key;
          // Broad white studio panels above the instrument.
          const top = gaussian((rx + 0.52) / 0.35) * gaussian((ry + 0.33) / 0.55);
          const side = gaussian((rx - 0.8) / 0.23) * gaussian((ry - 0.24) / 0.42);
          const world = top + 0.67 * side;
          let l = 0,
            tint = 0,
            warmth = 1;
          const boost = cam.enhanced;
          if (material === 0) {
            // Black outer drum. Only the cut ends of the luminous strip
            // reflect on the underside. No silver ring around the display.
            const lower = gaussian((z0 + 52) / 32);
            l = (3 + 10 * light + 8 * world + 6 * fresnel) * lower;
            tint =
              (gaussian((theta + 128) / 12) * level +
                gaussian((theta - 126) / 11) * Math.max(0, (angle - 64) / 57)) *
              lower *
              45;
          } else if (material === 1) {
            const shade = Math.min(1, Math.max(0, (r - 114) / 35));
            l = (3 + 6 * world + 5 * fresnel) * shade;
            tint =
              (gaussian((theta + 126) / 13) * level +
                gaussian((theta - angle) / 16) * level * 0.75) *
              shade *
              21;
          } else if (material === 2) {
            // A rolled black chrome foot with a reflected, moving wash of light.
            const bright = gaussian((r - 112.5) / 2.32);
            tint =
              level *
              (bright * 54 * gaussian((Math.abs(theta) - 165 - 12 * sy) / 32) +
                14 * (left + right));
            const band = gaussian((r - 112) / 4.2);
            const lit = gaussian((theta + 144 - 51 * sy) / 23);
            l = 6 + band * (27 + 14 * world + 24 * lit + 10 * light + 12 * Math.max(0, -dx));
            tint *= boost ? 0.75 : 0.23;
            warmth = 0.45;
          } else if (material === 3) {
            const fall = 0.22 + 0.78 * gaussian((z0 + 28) / 33);
            const contact = gaussian((z0 - 8) / 9);
            l = (5 + 7 * fresnel + (72 * light + 8 * world) * fall) * (1 - 0.76 * contact);
            const pool = gaussian((z0 + 37) / 24);
            tint =
              level *
              pool *
              (32 * gaussian((bearing + 2.2) / 0.76) +
                23 * gaussian((bearing - 2.3) / 0.69) * Math.min(1, (angle + 121) / 150));
            // Narrow moving specular strips leave a dark contact shadow.
            const graze = gaussian((z0 + 40) / 18);
            l = l * (boost ? 0.72 : 0.25) + graze * key * (boost ? 40 : 18);
            tint *= boost ? 0.81 : 0.33;
          } else if (material === 4) {
            l = 2 + 3 * key;
          } else if (material === 5) {
            // Polished hairline edge above a dark chamfer.
            const near = Math.max(0, Math.min(1, dy + 0.3 * dx * sy));
            const edge = gaussian((z0 - 19.95) / 0.93);
            l = 27 + edge * (184 + 35 * key) * (1 - (boost ? 0.75 : 0.93) * near) + 4 * light;
            tint = 0;
            warmth = 0.63;
          } else {
            // Low-reflectance face glass. Use surface normals, not a rotating
            // screen-space shine, to keep the numerical readout nearly black.
            const bevel = gaussian((r - 78) / 1.45);
            l = 1.5 + 2 * world + 4 * fresnel + bevel * (3 + 15 * world);
            tint = 0;
          }

          if (material === 0 || material === 1) {
            // The near shoulder reflects the lower ends of the light guide.
            const strip = gaussian((theta + 137 - 19 * sy) / 13) * gaussian((r - 195) / 34);
            const opposite = gaussian((theta - 127 - 11 * sy) / 12) * gaussian((r - 178) / 36);
            const intensity = strip * level + opposite * Math.max(0, (angle - 45) / 57);
            const gloss = 0.22 + 0.78 * gaussian((sy + 0.05) / 0.32);
            l *= boost ? 1 : 0.53;
            l += intensity * 5;
            tint = (tint * 0.18 + intensity * (boost ? 33 : 13)) * gloss;
            // Look through the polished surface to the virtual image of the
            // two end stops. Their reflections shift in the opposite direction
            // to the lettering. Break up the highlights at the major marks.
            const ray = (z + 139 * raise) / vz;
            const mx = x - vx * ray,
              my = y - vy * ray;
            const mr = Math.sqrt(mx * mx + my * my);
            const ma = Math.atan2(mx, -my) / rad;
            const envelope = gaussian((mr - 176) / 42) * Math.max(0, Math.min(1, (r - 107) / 30));
            const leftEnd = gaussian((ma + 113) / 14) * gloss;
            const rightEnd = gaussian((ma - 88) / 16) * Math.max(0, Math.min(1, (angle - 48) / 22));
            const bounce = envelope * (leftEnd + rightEnd) * level;
            const tick = ((ma + 121) * 12) / 242;
            const glint = gaussian((tick - Math.round(tick)) / 0.12) * gaussian((mr - 184) / 24);
            l += bounce * 12 + (Math.abs(ma) < 125 ? 11 * glint : 0);
            tint += bounce * (boost ? 42 : 23);
          }
          p.r = l * (1 - 0.09 * warmth) + tint * (0.135 + 0.865 * tr);
          p.g = l * (1 - 0.013 * warmth) + tint * (0.135 + 0.865 * tg);
          p.b = l * (1 + 0.134 * warmth) + tint * (0.135 + 0.865 * tb);
        }
        if (!first)
          for (let i = 0; i < sections; i++) {
            triangle(row0[i], row0[i + 1], row1[i]);
            triangle(row0[i + 1], row1[i + 1], row1[i]);
          }
        first = false;
        const tmp = row0;
        row0 = row1;
        row1 = tmp;
      }
    }
    lathe(shell);
    lathe(spindle);
    if (lamp > 0 && angle > -121) {
      // Separate geometry for the light. Foreshortening changes its apparent
      // width and exposes the gap below the raised ticks as the lens orbits.
      const count = Math.ceil((angle + 121) / guideStep);
      const power = (0.36 * lamp + 0.64 * Math.sqrt(lamp)) * (cam.enhanced ? 1.16 : 1.04);
      for (let j = 0; j < diffuser.length; j++) {
        const [d, height, level, white] = diffuser[j];
        const r = guideRadius - d,
          z = height * raise;
        for (let i = 0; i <= count; i++) {
          const a = Math.min(angle, -121 + i * guideStep);
          const dx = Math.sin(a * rad),
            dy = -Math.cos(a * rad);
          const x = r * dx,
            y = r * dy,
            yz = sy * x + cy * z;
          const p = row1[i];
          const iz = 1 / (1 - (cp * yz + sp * y) / f);
          p.x = centerX + (cy * x - sy * z) * iz * k * fit;
          p.y = centerY + (cp * y - sp * yz) * iz * k * fit;
          p.z = iz;
          const view = -(cp * sy * dx + sp * dy);
          const falloff = Math.min(1, d / 11);
          const grazing = gaussian((a + 100) / 36) * Math.max(0, Math.min(1, 0.62 + sy * 1.75));
          const exposure = (1 + falloff * (0.23 * view - 0.21 - 0.36 * grazing)) * power;
          // Specular images of the graduations on the inside of the guide.
          const phase = ((a + 121 + 0.033 * d * (sp * dx - sy * cp * dy)) * 60) / 242;
          const stripes = gaussian((phase - Math.round(phase)) / 0.19);
          const index = gaussian((phase - 5 * Math.round(phase / 5)) / 0.48);
          const mirror =
            (22 * stripes + 54 * index) *
            gaussian((d - 13) / 11) *
            Math.max(0, 0.57 - view) *
            power;
          const scatter = white * (1 - 0.26 * falloff);
          const grey = (scatter + 2) * exposure + mirror * 0.8;
          const color = (level - scatter) * exposure * (1 - 0.14 * view);
          p.r = grey + tr * color;
          p.g = grey + tg * color;
          p.b = grey + tb * color;
        }
        if (j > 0)
          for (let i = 0; i < count; i++) {
            triangle(row0[i], row0[i + 1], row1[i]);
            triangle(row0[i + 1], row1[i + 1], row1[i]);
          }
        const tmp = row0;
        row0 = row1;
        row1 = tmp;
      }
    }
    ctx.putImageData(image, 0, 0);
  }
  return { draw, guideRadius, guideZ: diffuser[0][1] };
})();
