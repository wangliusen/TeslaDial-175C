// TeslaDial v1/v2 declarative face compiler. Same file runs in Node and the offline simulator.
// Author input is data. No scripts, expressions, dynamic imports or external URLs.
const DialSDK = (() => {
  'use strict';
  const format = 'tesladial/1',
    bytes = 692;
  const hex = { type: 'string', pattern: '^#[a-fA-F0-9]{6}$' };
  const num = (minimum, maximum) => ({ type: 'integer', minimum, maximum });
  const values = (...choices) => ({ enum: choices });
  const source = values('fixed', 'speed', 'soc', 'power', 'regen', 'range');
  const dynamic = { source, max: num(1, 2000) };
  const x = num(0, 465),
    y = x,
    color = hex;
  // Field name -> constraint. Property order also defines the stable opcode.
  const types = {
    speed: {
      x: num(217, 249),
      y: num(177, 210),
      size: values(112, 160, 212, 232),
      triple: values(112, 160, 212),
      color,
    },
    gear: { x: num(172, 294), y: num(55, 90), style: values('pill', 'outline', 'text'), color },
    energy: { x: num(203, 263), y: num(369, 391), size: values(30, 40, 52), color },
    power: {
      x: num(210, 256),
      y: num(295, 315),
      width: num(110, 300),
      style: values('line', 'segments'),
      color,
    },
    arc: {
      radius: num(10, 228),
      width: num(1, 18),
      start: num(0, 359),
      sweep: num(1, 360),
      ...dynamic,
      color,
    },
    ticks: {
      radius: num(24, 228),
      length: num(2, 20),
      start: num(0, 359),
      sweep: num(1, 360),
      count: num(2, 72),
      color,
    },
    bar: { x, y, width: num(1, 466), height: num(1, 80), corner: num(0, 40), ...dynamic, color },
    clock: { x: num(102, 364), y: num(56, 297), color },
  };
  const fields = {
    format: values(format),
    id: { type: 'string', pattern: '^[a-z][a-z0-9._-]{0,22}$' },
    name: { type: 'string', pattern: '^[A-Za-z0-9][A-Za-z0-9 ._-]{0,10}$' },
    title: { type: 'string', minLength: 1, maxLength: 20 },
    author: { type: 'string', minLength: 1, maxLength: 40 },
    revision: num(1, 65535),
  };
  const required = ['format', 'id', 'name', 'revision', 'layers'];
  const rules = Object.entries(types).map(([type, spec]) => ({
    type: 'object',
    properties: { type: { const: type }, ...spec },
    required: ['type', ...Object.keys(spec)],
    additionalProperties: false,
  }));
  const schema = {
    $schema: 'https://json-schema.org/draft/2020-12/schema',
    title: 'TeslaDial v1',
    type: 'object',
    properties: {
      ...fields,
      layers: {
        type: 'array',
        minItems: 3,
        maxItems: 16,
        items: { oneOf: rules },
        allOf: ['speed', 'gear', 'energy', 'power', 'clock'].map((type, i) => ({
          contains: { type: 'object', properties: { type: { const: type } }, required: ['type'] },
          minContains: i < 3 ? 1 : 0,
          maxContains: 1,
        })),
      },
    },
    required,
    additionalProperties: false,
  };
  function check(ok, message) {
    if (!ok) throw new Error(message);
  }
  function validate(value, r, path) {
    if (r.enum) check(r.enum.includes(value), path + ' 只接受 ' + r.enum.join(' / '));
    else if (r.type === 'integer')
      check(
        Number.isInteger(value) && value >= r.minimum && value <= r.maximum,
        path + ' 必须是 ' + r.minimum + ' 至 ' + r.maximum + ' 的整数',
      );
    else {
      check(
        typeof value === 'string' && !/[\x00-\x1f\x7f-\x9f\u202a-\u202e\u2066-\u2069]/u.test(value),
        path + ' 需要有效文本',
      );
      if (r.pattern) check(new RegExp(r.pattern).test(value), path + ' 格式不符 ' + r.pattern);
      else
        check(
          value.trim().length && [...value].length <= r.maxLength,
          path + ' 需要 1 至 ' + r.maxLength + ' 个字符',
        );
    }
  }
  function object(v, names, path) {
    check(v && typeof v === 'object' && !Array.isArray(v), path + ' 必须是对象');
    for (const k of Object.keys(v)) check(names.includes(k), path + ' 有未知字段 ' + k.slice(0, 40));
  }
  function crc32(b) {
    let n = -1;
    for (const v of b) {
      n ^= v;
      for (let i = 0; i < 8; i++) n = (n >>> 1) ^ (n & 1 ? 0xedb88320 : 0);
    }
    return ~n >>> 0;
  }
  // TDF2 reuses the 640-byte payload. See MotionSpec in facepack.hpp.
  const format2 = 'tesladial/2';
  const settings = {
    height: num(112, 212), triple: num(96, 160), stagger: num(0, 32),
    depth: num(0, 200), float: num(0, 200), fadeMs: num(0, 400),
    park: values('speed', 'letter'), energy: values('top', 'bottom'),
    energySize: values(30, 40, 52), ticks: num(0, 120), needle: num(0, 1),
    maxSpeed: num(40, 320), glow: num(0, 100),
    top: hex, bottom: hex, scale: hex,
  };
  const strict = (properties, required = Object.keys(properties)) => ({
    type: 'object', properties, required, additionalProperties: false,
  });
  const stop = { speed: num(0, 320), color: hex };
  const glyphKeys = [...'0123456789P'];
  const glyphRow = {type: 'string', pattern: '^[a-fA-F0-9]{80}$'};
  const schema2 = {
    $schema: schema.$schema, title: 'TeslaDial v2',
    ...strict({
      ...fields, format: values(format2), style: strict({
        ...settings, background: values('glass','black'), motion: values('standard','digits'),
      }, Object.keys(settings)),
      colors: {type: 'array', minItems: 1, maxItems: 10, items: strict(stop)},
      font: {oneOf: [{const: 'round'}, strict(Object.fromEntries(glyphKeys.map(k => [k, glyphRow])))]},
    }, ['format','id','name','revision','style','colors','font']),
  };
  function compile2(f) {
    const rules = schema2.properties;
    object(f, Object.keys(rules), '表盘');
    for (const k of schema2.required) check(Object.hasOwn(f,k), '缺少 ' + k);
    for (const k of Object.keys(fields)) if (Object.hasOwn(f,k)) validate(f[k],rules[k],k);
    const s = f.style;
    const styles = rules.style.properties;
    object(s,Object.keys(styles),'style');
    for (const k of ['background','motion'])
      if (Object.hasOwn(s,k)) validate(s[k],styles[k],'style.' + k);
    for (const [k,r] of Object.entries(settings)) validate(s[k],r,'style.' + k);
    check(s.triple <= s.height,'三位数高度不能大于两位数');
    const ink = v => parseInt(v.slice(1),16);
    for (const c of [ink(s.top),ink(s.bottom)])
      check((c>>>16)*213 + ((c>>8)&255)*715 + (c&255)*72 >= 100000, '车速颜色过暗');
    const out = new Uint8Array(bytes), data = new DataView(out.buffer);
    const put = (i,v) => data.setUint32(i*4,v,true);
    put(0,0x32464454);
    put(1,f.revision);
    out.set(new TextEncoder().encode(f.id),8);
    out.set(new TextEncoder().encode(f.name),32);
    put(11,16);
    check(Array.isArray(f.colors) && f.colors.length >= 1 && f.colors.length <= 10,'需要 1 至 10 个颜色节点');
    [s.height,s.triple,s.stagger,s.depth,s.float,s.fadeMs,+ (s.park === 'letter'),
     + (s.energy === 'bottom'),s.energySize,s.ticks,s.needle,s.maxSpeed,s.glow,
     ink(s.top),ink(s.bottom),ink(s.scale),f.colors.length,+ (f.font !== 'round'),
     +(s.background === 'black'),+(s.motion === 'digits')]
      .forEach((v,i)=>put(12+i,v));
    f.colors.forEach((p,i) => {
      object(p,Object.keys(stop),'colors');
      for (const [k,r] of Object.entries(stop)) validate(p[k],r,'colors.'+i+'.'+k);
      check(i ? p.speed > f.colors[i-1].speed : p.speed === 0, '速度从 0 开始并严格递增');
      put(32+i*2,p.speed);
      put(33+i*2,ink(p.color));
    });
    if (f.font !== 'round') {
      object(f.font,glyphKeys,'font');
      glyphKeys.forEach((key,g)=>{
        const mask = f.font[key];
        validate(mask,glyphRow,'font.'+key);
        check(/[1-9a-f]/i.test(mask),'字形不能为空');
        for (let j=0;j<20;j++) data.setUint16(248+40*g+2*j,parseInt(mask.slice(4*j,4*j+4),16),true);
      });
    }
    put(172,crc32(out.subarray(0,bytes-4)));
    return out;
  }
  function compile(f) {
    if (f?.format === format2) return compile2(f);
    object(f, [...Object.keys(fields), 'layers'], '表盘');
    for (const k of required) check(Object.hasOwn(f, k), '缺少 ' + k);
    for (const [k, r] of Object.entries(fields)) if (Object.hasOwn(f, k)) validate(f[k], r, k);
    check(
      Array.isArray(f.layers) && f.layers.length >= 3 && f.layers.length <= 16,
      '需要 3 至 16 个图层',
    );
    const out = new Uint8Array(bytes),
      data = new DataView(out.buffer);
    const put = (n, v) => data.setUint32(n * 4, v, true);
    put(0, 0x31464454);
    put(1, f.revision);
    out.set(new TextEncoder().encode(f.id), 8);
    out.set(new TextEncoder().encode(f.name), 32);
    put(11, f.layers.length);
    const roles = new Set();
    f.layers.forEach((l, i) => {
      const tag = 'layers[' + i + ']';
      check(typeof l?.type === 'string' && Object.hasOwn(types, l.type), tag + ' 的 type 不受支持');
      const spec = types[l.type],
        op = Object.keys(types).indexOf(l.type) + 1;
      object(l, ['type', ...Object.keys(spec)], tag);
      for (const [k, r] of Object.entries(spec)) validate(l[k], r, tag + '.' + k);
      if ([1, 2, 3, 4, 8].includes(op)) check(!roles.has(l.type), tag + ' 重复 ' + l.type);
      roles.add(l.type);
      if (op === 1)
        check(
          l.triple <= l.size && (l.size !== 232 || l.y <= 202),
          tag + ' 请缩小三位字号或将大号车速中心调至 202 以内',
        );
      const ink = parseInt(l.color.slice(1), 16);
      if (op <= 3)
        check(
          (ink >>> 16) * 0.213 + ((ink >> 8) & 255) * 0.715 + (ink & 255) * 0.072 >= 100,
          tag + ' 主读数颜色太暗',
        );
      const row = [
        op,
        l.x || 0,
        l.y || 0,
        l.size ?? l.radius ?? l.width ?? 0,
        l.triple ??
          (l.style ? spec.style.enum.indexOf(l.style) : undefined) ??
          (op === 5 ? l.width : (l.length ?? l.height ?? 0)),
        l.start ?? l.corner ?? 0,
        l.sweep ?? 0,
        l.source ? source.enum.indexOf(l.source) : 0,
        l.count ?? l.max ?? 0,
        ink,
      ];
      row.forEach((v, j) => put(12 + 10 * i + j, v));
    });
    for (const k of ['speed', 'gear', 'energy']) check(roles.has(k), '缺少图层 ' + k);
    const find = (type) => f.layers.find((l) => l.type === type);
    const speed = find('speed'),
      gear = find('gear'),
      power = find('power');
    const half = Math.ceil((speed.size * 41) / 100);
    check(gear.y + 27 + half <= speed.y, '挡位与车速重叠，请上移挡位或下移车速');
    check(!power || speed.y + half + 5 <= power.y, '车速与功率条重叠，请下移功率条');
    put(172, crc32(out.subarray(0, bytes - 4)));
    return out;
  }
  function frame(b) {
    return 'TD1:' + Array.from(b, (x) => x.toString(16).padStart(2, '0')).join('') + '\n';
  }
  return { format, format2, bytes, schema, schema2, compile, frame, crc32 };
})();
if (typeof module !== 'undefined' && module.exports) module.exports = DialSDK;
