// Halo • 466 px drawing space. The reel is a camera move over live vector artwork.
// Frame numbers start at zero in the 30 fps reference. No bitmaps or video are sampled.
const Halo = (() => {
  const rad = Math.PI / 180,
    size = 466;
  const start = -121,
    span = 242,
    scaleEnd = 240;
  const frameMs = 1000 / 30;
  const readings = HaloTrack.map((row) => row[0]);
  const end = readings.length - 1;
  // In driving mode the live speed can fall between two recorded colours.
  function lightAt(frame) {
    const i = Math.floor(frame),
      a = HaloTrack[i],
      b = HaloTrack[Math.min(end, i + 1)];
    return [8, 9, 10].map((j) => a[j] + (((b[j] - a[j] + 540) % 360) - 180) * (frame - i));
  }
  const at = (frame) => readings[Math.max(0, Math.min(end, Math.round(frame)))];
  function frameFor(speed) {
    if (speed <= 0) return 0;
    const i = readings.findIndex((v) => v >= speed);
    if (i < 0) return end;
    return i - 1 + (speed - readings[i - 1]) / (readings[i] - readings[i - 1]);
  }
  const hsl = (h, l = 50, a = 1) => 'hsla(' + h + ',100%,' + l + '%,' + a + ')';
  const driveRim = 218;
  // MotionEffect has already applied the sensor dead zone, mirror setting,
  // damped spring, strength and combined G limit. Use that same pose for all
  // layers. There is no time, speed, or prerecorded camera input to this lens.
  function driveLens(view) {
    const angle = (v) => Math.max(-34, Math.min(34, (v || 0) / 10));
    const yaw = angle(view.tiltX), pitch = angle(view.tiltY);
    const cy = Math.cos(yaw * rad), nz = cy * Math.cos(pitch * rad);
    // Centre the projected ellipse of the scale, keeping its long radius
    // constant. The raised hub can still move relative to the recessed light.
    const f = 1050, radius = 1.05 * driveRim;
    const fit = Math.sqrt(1 - (driveRim / f) ** 2 * (1 - nz * nz));
    const pan = (radius * driveRim * nz) / (f * fit);
    return {
      yaw,
      pitch,
      shiftX: yaw ? -pan * Math.sin(yaw * rad) : 0,
      shiftY: pitch ? -pan * cy * Math.sin(pitch * rad) : 0,
      f,
      k: 1.05 * fit,
      raise: 1.17,
      cap: 12,
      enhanced: true,
    };
  }

  function shotLens(frame, view, unit, fullShot) {
    const enhanced = !!view.depthBoost;
    const [, cx, cy0, pan, dip, scale, focal] = HaloTrack[frame];
    const yaw = Math.max(-40, Math.min(40, pan * (enhanced ? 1.3 : 1) + (view.lookX || 0) / 10));
    return {
      yaw,
      pitch: Math.min(
        58 - 0.007 * yaw * yaw,
        Math.max(0, dip + (enhanced ? 6 : 0) + (view.lookY || 0) / 10),
      ),
      shiftX: (cx - (fullShot ? 360 : 350)) * unit,
      shiftY: (cy0 - (fullShot ? 640 : 620)) * unit,
      f: focal * (enhanced ? 0.74 : 1),
      k: scale * unit,
      raise: enhanced ? 1.24 : 1,
      cap: enhanced ? 9 : 0,
      enhanced,
    };
  }

  // The scale is at Z=0. The speed readout is printed on the raised glass.
  // A local Jacobian places flat lettering without rotating it along the arc.
  function camera(frame, fullShot = false, view = {}) {
    const unit = size / (fullShot ? 720 : 684);
    const lens = frame >= 0 ? shotLens(frame, view, unit, fullShot) : driveLens(view);
    const { yaw, pitch, f, k } = lens;
    const cy = Math.cos(yaw * rad),
      sy = Math.sin(yaw * rad);
    const cp = Math.cos(pitch * rad),
      sp = Math.sin(pitch * rad);
    const ax = (sy * cp) / f,
      ay = sp / f,
      az = (cy * cp) / f;
    function point(x, y, z = 0) {
      const w = k / (1 - ax * x - ay * y - az * z);
      return [(cy * x - sy * z) * w, (cp * y - sp * (sy * x + cy * z)) * w];
    }
    function around(r, a, z = 0) {
      return point(r * Math.sin(rad * a), -r * Math.cos(rad * a), z);
    }
    function local(c, x, y, z = 0) {
      const [u, v] = point(x, y, z),
        w = 1 / (1 - ax * x - ay * y - az * z);
      c.transform(
        (cy * k + ax * u) * w,
        (-sy * sp * k + ax * v) * w,
        ay * u * w,
        (cp * k + ay * v) * w,
        u,
        v,
      );
    }
    function logical(x, y) {
      const a = cy * k + ax * x,
        b = -sy * sp * k + ax * y,
        e = ay * x,
        d = cp * k + ay * y,
        det = a * d - b * e;
      return [(d * x - e * y) / det, (a * y - b * x) / det];
    }
    return { ...lens, point, around, local, logical, cy, sy, cp, sp, unit };
  }

  // Smooth geometric numerals. The narrow 1 and round 0 also keep a three-digit
  // reading centered on the spindle. Paths are authored in a 32 × 44 space.
  // prettier-ignore
  const glyph = [
    [32,'M16 3C6.6 3 3 10.9 3 22S6.6 41 16 41 29 33.1 29 22 25.4 3 16 3Z'],
    [20,'M2 11.5L14 3H15V44'],
    [31,'M3 14C3 7.3 8.1 3 15.9 3 23 3 27.4 7.1 27.4 13 27.4 18.4 23.6 22.4 19.4 26L3 40V41H30'],
    [31,'M3 12C4 6.4 8.4 3 15.2 3 22.1 3 27.5 6.3 27.5 12 27.5 18 22.3 21 15 21H12M15 21C23 21 28.4 24.6 28.4 31 28.4 37.4 23.4 41 15.3 41 8.4 41 3.6 37.2 2.7 31.7'],
    [35,'M25.5 44V3H23.8L3 29V30H35'],
    [31,'M28 3H6.6L4.6 22C8 19 10.8 17.5 16.8 17.5 24 17.5 28.2 22.3 28.2 28.8 28.2 36.1 22.9 41 15.3 41 8.6 41 3.7 37.8 2.8 32'],
    [32,'M28 11.3C26.2 5.8 22.9 3 16.8 3 7 3 3 12 3 24S8.2 41 16.5 41C24.2 41 29.1 35.5 29.1 28.5 29.1 21.7 24.5 16.4 16.9 16.4 9.6 16.4 3.8 21.4 3.8 28.6'],
    [31,'M1 3H28V4L10 43'],
    [32,'M16 21C23.3 21 28 17.5 28 12 28 6.7 23 3 16 3S4 6.7 4 12 8.7 21 16 21ZM16 21C8.4 21 2.8 24.7 2.8 31 2.8 37.1 8.3 41 16 41S29.2 37.1 29.2 31 23.6 21 16 21Z'],
    [32,'M4.5 33C6 38.4 10 41 15.7 41 25 41 29 32.9 29 20 29 8.3 23.6 3 15.6 3 8.2 3 3 8.1 3 15.5S7.8 28 15.3 28C23 28 28.7 22.6 28.7 15.4']
  ].map(([w,path])=>[w,new Path2D(path)]);
  function digits(c, n, height, width = 1, ink = '#fff', weight = 5.7) {
    const a = [...String(n)].map((k) => glyph[+k]);
    let x = -(a.reduce((sum, g) => sum + g[0], 0) + 5.8 * (a.length - 1)) / 2;
    c.save();
    c.scale((width * height) / 44, height / 44);
    c.translate(x, -22);
    c.strokeStyle = ink;
    c.lineWidth = weight;
    c.lineJoin = 'round';
    c.lineCap = 'butt';
    for (const [advance, path] of a) {
      c.stroke(path);
      c.translate(advance + 5.8, 0);
    }
    c.restore();
  }
  function label(c, text, y, height, width, color, weight = 400) {
    c.save();
    c.fillStyle = color;
    c.font = weight + ' ' + height + 'px "Helvetica Neue", Arial, sans-serif';
    c.textAlign = 'center';
    const m = c.measureText(text);
    c.translate(0, y);
    c.scale(width, 1);
    c.fillText(text, 0, (m.actualBoundingBoxAscent - m.actualBoundingBoxDescent) / 2);
    c.restore();
  }

  // Paint one face at any resolution, including the exact same frames for a video export.
  function draw(c, face, v, fullShot = false) {
    const reel = v.shot > 0,
      frame = reel ? v.shot - 1 : frameFor(v.speed);
    const cam = camera(reel ? frame : -1, fullShot, v);
    const { around, point, local, k: zoom } = cam;
    const raw = reel ? at(frame) : v.speed;
    const cue = reel ? HaloTrack[frame] : null;
    const angle = reel ? cue[7] : start + span * Math.min(1, Math.max(0, raw / scaleEnd));
    const [color, redline, batteryHue] = lightAt(frame);
    const hue = v.over ? 28 : color + face.hueOffset;
    const shine = (l, a = 1) => hsl(hue, l, a);
    const tint = (l, a = 1) => hsl(redline + face.hueOffset, l, a);
    const res = c.canvas.width / size;
    c.save();
    c.setTransform(res, 0, 0, res, (233 + cam.shiftX) * res, (233 + cam.shiftY) * res);
    const lamp = reel ? cue[11] : 0.94;
    HaloSolid.draw(c, cam, hue, angle, raw, lamp);
    const cap = cam.cap;
    function line(a, b, w, ink) {
      c.beginPath();
      c.moveTo(...a);
      c.lineTo(...b);
      stroke(w, ink);
    }
    function stroke(w, ink) {
      c.lineWidth = w;
      c.strokeStyle = ink;
      c.stroke();
    }
    function arc(r, a, b, w, ink, z = 0) {
      if (a === b) return;
      const steps = Math.max(2, Math.ceil(Math.abs(b - a) / 1.7));
      c.beginPath();
      c.moveTo(...around(r, a, z));
      for (let i = 1; i <= steps; i++) c.lineTo(...around(r, a + ((b - a) * i) / steps, z));
      stroke(w * zoom, ink);
    }
    // Both cameras look through the same scale at the same recessed diffuser.
    const radius = HaloSolid.guideRadius,
      z = HaloSolid.guideZ * cam.raise;
    if (angle > start) {
      c.save();
      if (reel) c.globalAlpha = Math.min(1, Math.sqrt(lamp * 1.25));
      c.shadowColor = shine(58, 0.95);
      c.shadowBlur = (reel ? 3.4 : 5.2) * res;
      arc(radius, start, angle, 2.2, shine(87), z);
      arc(radius, start, angle, 1.18, '#fff', z);
      c.restore();
      arc(213, start, angle, 1.08, reel ? '#d3d4dd' : '#e0e5f2');
    }
    // Separate warning arc never follows the white pointer.
    if (!v.alert) {
      c.save();
      if (reel) c.globalAlpha = Math.min(1, cue[12] / 175 + 0.07);
      for (const [w, a] of [
        [14, 0.038],
        [9, 0.1],
        [5.3, 1],
      ])
        arc(reel ? 224 : driveRim, 78.5, 120, reel ? w : Math.min(w, 7.2), tint(46, a));
      c.restore();
    }
    for (let i = 0; i <= 60; i++) {
      const a = start + (span * i) / 60,
        major = i % 5 === 0;
      const bright = Math.max(0, 1 - Math.abs(a - angle) / 16);
      line(
        around(major ? 199 : 205, a),
        around(213, a),
        (major ? 3.25 : 1.29) * zoom,
        major ? '#fafbff' : 'rgba(187,196,218,' + (0.39 + 0.42 * bright) + ')',
      );
    }
    // The needle begins on the cap and meets the top of the scale. Its thin
    // shadow is on the lower light guide, behind the floating graduations.
    if (v.speed >= 0) {
      const tip = around(213.4, angle);
      const tail = around(81.7, angle, cap);
      c.save();
      c.shadowColor = '#000d';
      c.shadowBlur = 2.3 * res;
      c.shadowOffsetX = cam.sy * 6 * res;
      c.shadowOffsetY = cam.sp * 5 * res;
      line(tail, tip, 1.14 * zoom, '#f8faff');
      c.restore();
    }
    // Numerals are level in the dial's plane. Only the neighbours of the
    // needle grow, with smooth magnification as it passes each graduation.
    for (let n = 0; n <= 240; n += 20) {
      const a = start + (span * n) / scaleEnd;
      const proximity = Math.exp(-Math.pow((raw - n) / (reel ? 17.8 : 15.5), 2));
      const r = 160 - 3 * proximity;
      const x = r * Math.sin(a * rad),
        y = -r * Math.cos(a * rad);
      c.save();
      local(c, x, y);
      c.shadowColor = '#000d';
      c.shadowBlur = res * 3;
      c.shadowOffsetY = res * 0.7;
      digits(c, n, 16.2 + 8.5 * proximity, reel ? 1.085 : 1.056, '#fbfbff', reel ? 6.35 : 5.75);
      c.restore();
    }
    // Speed and secondary readout ride on the top glass.
    c.save();
    local(c, 0, 0, cap);
    c.translate(0, reel ? -14.6 : -14.1);
    c.shadowColor = '#ffffff2b';
    c.shadowBlur = 1.6 * res;
    const text = v.over ? '#ffc36e' : '#ffffff';
    if (v.speed < 0) label(c, '––', 0, 47, 1, text);
    else digits(c, v.speed, reel ? 42.5 : 50, reel ? 0.995 : 1.015, text, reel ? 6.28 : 6.1);
    c.restore();
    c.save();
    local(c, 0, 0, cap);
    if (reel) label(c, 'km/h', 36, 25, 1.11, '#e4e5ec');
    else label(c, v.gear, 38, 34, 1.08, v.gear === 'R' ? '#ffb350' : '#f6f8ff', 500);
    c.restore();
    let inset = 0;
    if (!v.footer) {
      const ed = reel ? 165 : 158,
        energyZ = reel ? 0 : -55;
      // The alert strip is fixed in screen space. Keep both ends of the
      // projected energy guide and its tap target clear when braking in a turn.
      if (!reel && v.alert) {
        const top = Math.min(around(ed, 200, energyZ)[1], around(ed, 160, energyZ)[1]);
        inset = Math.max(0, 358 - (233 + cam.shiftY + top));
        c.translate(0, inset);
      }
      // Free the upper half of the gap for native alerts when requested.
      if (reel && !v.alert) {
        c.save();
        local(c, 0, 133, 0);
        c.beginPath();
        c.moveTo(2, -12.3);
        c.lineTo(-8.3, 1.3);
        c.lineTo(-1, 1.3);
        c.lineTo(-2.1, 11.9);
        c.lineTo(8, -1.9);
        c.lineTo(1.4, -1.9);
        c.closePath();
        c.shadowBlur = 3 * res;
        c.shadowColor = '#fff6';
        c.fillStyle = '#fff';
        c.fill();
        c.restore();
      }
      const fraction = Math.max(0, Math.min(1, v.soc / 100));
      c.save();
      if (reel) c.globalAlpha = Math.min(1, cue[13] / 91);
      arc(ed, 200, 160, reel ? 1.9 : 2.25, '#888d99', energyZ);
      const fill =
        v.soc < 15 ? '#ffae48' : reel ? hsl(batteryHue + face.hueOffset, 51) : face.accent;
      c.save();
      c.shadowBlur = (reel ? 2 : 4) * res;
      c.shadowColor = fill;
      arc(ed, 200, 200 - 40 * fraction, reel ? 1.94 : 2.42, fill, energyZ);
      c.restore();
      c.restore();
      c.save();
      local(c, 0, 195, energyZ);
      const amount = v.range ? v.km : v.soc;
      const units = v.range ? ' km' : '%';
      label(
        c,
        amount >= 0 ? amount + units : '–',
        0,
        reel ? 22.4 : 25.5,
        1.08,
        v.soc < 15 ? '#ffbb67' : '#f6f7ff',
        reel ? 400 : 500,
      );
      c.restore();
    }
    c.restore();
    const [tx, ty] = reel ? point(0, 180, 0) : point(0, 178, -55);
    return (
      ((233 + Math.round(tx + cam.shiftX)) << 16) | (233 + Math.round(ty + cam.shiftY + inset))
    );
  }
  // Optical pass. The glide shot has a shallow focal plane that follows the
  // instrument, while all of the driving readouts stay sharp. The broad optical
  // bloom comes from the actual lit pixels of the three-dimensional dial.
  let high, low, nativeSource;
  const pyramid = new Map();
  function surface(n) {
    const canvas = document.createElement('canvas');
    canvas.width = canvas.height = n;
    return canvas.getContext('2d', { alpha: false, willReadFrequently: true });
  }
  function softLayer(src, width, diameter) {
    const small = Math.round(size / diameter);
    const key = small + ':' + width;
    if (!pyramid.has(key)) pyramid.set(key, [surface(small), surface(width)]);
    const [mip, filtered] = pyramid.get(key);
    mip.imageSmoothingQuality = 'high';
    mip.drawImage(src, 0, 0, small, small);
    filtered.drawImage(mip.canvas, 0, 0, width, width);
    return filtered.getImageData(0, 0, width, width).data;
  }
  // Short directional exposures during the closing camera shake, in the
  // reference camera's pixel space. Integrate within this frame only so
  // scrubbing backwards and exporting are deterministic.
  const shutter = new Map([
    [157, [2, 1]],
    [158, [1, -7.2]],
    [160, [4.2, -5.6]],
    [164, [12, -2.7]],
    [165, [10.6, -4.7]],
    [166, [6.5, -6.3]],
  ]);
  function develop(src, dst, v, fullShot = false) {
    const n = dst.canvas.width,
      reel = !!v.shot,
      frame = v.shot - 1;
    const cam = camera(frame, fullShot, v);
    const zoom = n / size;
    const manual = !!(v.lookX || v.lookY);
    const sweep = !manual && shutter.get(frame);
    if (sweep) {
      const dx = sweep[0] * cam.unit * zoom,
        dy = sweep[1] * cam.unit * zoom;
      dst.save();
      dst.fillStyle = '#000';
      dst.fillRect(0, 0, n, n);
      dst.globalCompositeOperation = 'lighter';
      // More exposure time near the reversal of direction.
      const samples = 7;
      dst.globalAlpha = 1 / samples;
      for (let i = 0; i < samples; ++i) {
        const t = Math.sin(((i + 0.5) / samples - 0.5) * Math.PI) * 0.5;
        dst.drawImage(src, t * dx, t * dy, n, n);
      }
      dst.restore();
    } else dst.drawImage(src, 0, 0, n, n);
    const out = dst.getImageData(0, 0, n, n),
      px = out.data;
    const source = sweep ? dst.canvas : src;
    const mist = softLayer(source, n, 9.9);
    const soft = softLayer(source, n, 1.57);
    const middle = reel ? softLayer(source, n, 3.4) : null;
    const far = reel ? softLayer(source, n, 6.7) : null;
    const kx = cam.sy / (cam.cy * cam.cp * cam.k * zoom),
      ky = cam.sp / (cam.cp * cam.k * zoom);
    const cx = n / 2 + cam.shiftX * zoom - 0.5,
      cy = n / 2 + cam.shiftY * zoom - 0.5;
    const aperture = reel
      ? HaloTrack[frame][15] * 0.0001 * (manual ? 0.18 : cam.enhanced ? 1.12 : 1)
      : 0;
    const focus = reel ? HaloTrack[frame][14] : 0;
    const bloom = reel ? 0.115 : 0.14;
    const lift = cam.cap / (cam.cy * cam.cp);
    const hubRadius2 = (cam.k * zoom * 76) ** 2;
    const focalScale = 1 / (cam.k * zoom) ** 2;
    for (let y = 0, i = 0; y < n; y++) {
      const yy = y - cy;
      let h = ky * yy - kx * cx;
      for (let x = 0; x < n; x++, i += 4, h += kx) {
        if ((px[i] | px[i + 1] | px[i + 2] | mist[i] | mist[i + 1] | mist[i + 2]) === 0) continue;
        let a = px,
          b = px,
          blend = 0;
        if (reel) {
          // The ray intersects the scale at h/(1+h/f). The circle of confusion
          // grows with the difference in reciprocal distance from the focal plane.
          const hub = (x - cx) ** 2 + yy * yy < hubRadius2;
          const coc =
            Math.abs(h + (hub ? lift : 0) - focus * (1 + h / cam.f)) *
            aperture *
            (1.05 + 0.16 * Math.max(0, Math.min(1, h / 28)));
          if (coc < 1.26) {
            b = soft;
            blend = 0.035 + 0.965 * (coc / 1.26) ** 1.65;
          } else if (coc < 2.74) {
            a = soft;
            b = middle;
            blend = (coc - 1.26) / 1.48;
          } else if (coc < 5.4) {
            a = middle;
            b = far;
            blend = (coc - 2.74) / 2.66;
          } else {
            a = far;
            b = mist;
            blend = Math.min(1, (coc - 5.4) / 2.6);
          }
        } else if (h < 0) {
          // A restrained falloff on the distant half of the scale, with the
          // hub, gear and near-side battery readout in focus at all G values.
          const r2 = ((x - cx) ** 2 + yy * yy) * focalScale;
          const rim = Math.min(1, Math.max(0, (r2 - 95 ** 2) / (184 ** 2 - 95 ** 2)));
          b = soft;
          blend = rim * Math.min(0.68, 0.65 * (h / 152) ** 2);
        }
        for (let j = i; j < i + 3; j++) {
          const val = a[j] + (b[j] - a[j]) * blend;
          const light = Math.max(0, mist[j] - 14);
          px[j] = val + light * bloom * (1 - val / 255);
        }
      }
    }
    if (fullShot) dst.putImageData(out, 0, 0);
    return px;
  }
  // Quantize after lighting. Ordered dithering avoids visible color bands in
  // the near-black lacquer when the panel passes through the RGB565 simulator.
  const pattern = [0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5];
  function paint(target, face, v, nativeResolution = false) {
    // The local benchmark also runs the original geometry at panel resolution.
    const source = nativeResolution ? (nativeSource ??= surface(size)) : (high ??= surface(size * 2));
    low ??= surface(size);
    const hit = draw(source, face, v),
      px = develop(source.canvas, low, v);
    for (let y = 0, i = 0, j = 0; y < size; y++) {
      for (let x = 0; x < size; x++, i++, j += 4) {
        const t = (pattern[(y & 3) * 4 + (x & 3)] + 0.5) / 16;
        target[i] =
          (((px[j] * 31) / 255 + t) << 11) |
          (((px[j + 1] * 63) / 255 + t) << 5) |
          (((px[j + 2] * 31) / 255 + t) | 0);
      }
    }
    return hit;
  }
  function logical(shot, x, y, view) {
    const cam = camera(shot - 1, false, view);
    const [u, v] = cam.logical(x - 233 - cam.shiftX, y - 233 - cam.shiftY);
    return [u, v].map((value) => Math.max(0, Math.min(465, Math.round(value + 233))));
  }
  function viewAngles(view) {
    const { yaw, pitch } = camera((view.shot || 0) - 1, false, view);
    return { yaw, pitch };
  }
  return { end, frameMs, at, paint, draw, develop, logical, viewAngles, driveLens };
})();
