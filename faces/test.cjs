// Run: node faces/test.cjs [output-directory-for-C++-fixtures]
const sdk = require('./sdk.js'),
  assert = require('node:assert/strict'),
  fs = require('node:fs'),
  path = require('node:path');
const f = require('./examples/tide.dial.json');
const { compile } = require('../web/preview.js');
const files = fs.readdirSync(path.join(__dirname, '../web/designs')).filter((n) => n.endsWith('.dial.json')).sort();
const presets = files.map((name) => require('../web/designs/' + name));
assert.deepEqual(presets.map((face) => face.id), ['studio.halo', 'studio.jade', 'studio.matrix', 'studio.retro']);
for (const face of presets) assert.equal(compile(face, sdk).length, 692);
const sent = sdk.frame(sdk.compile(f));
assert.match(sent, /^TD1:[a-f0-9]{1384}\n$/);
const invalid = [
  (a) => (a.format = 'tesladial/2'),
  (a) => (a.author = 7),
  (a) => (a.name = '中文'),
  (a) => (a.id = 'bad id'),
  (a) => (a.script = 'alert(1)'),
  (a) => a.layers.push(a.layers[2]),
  (a) => a.layers.pop(),
  (a) => (a.layers[0].radius = 250),
  (a) => (a.layers[0].source = 'vin'),
  (a) => (a.layers[0].type = '__proto__'),
  (a) => (a.layers[0].max = 0),
  (a) => (a.layers[0].onclick = ''),
  (a) => (a.layers[2].color = '#000000'),
  (a) => (a.layers[2].y = 99),
  (a) => (a.layers[3].size = 123),
  (a) => {
    a.layers[2].y = 90;
    a.layers[3].y = 177;
  },
  (a) => a.layers.push(...Array(12).fill(a.layers[0])),
];
for (const edit of invalid) {
  const a = JSON.parse(JSON.stringify(f));
  edit(a);
  assert.throws(() => sdk.compile(a));
}
if (process.argv[2]) {
  const dir = process.argv[2];
  fs.mkdirSync(dir, { recursive: true });
  const fixture = (file, text) => fs.writeFileSync(path.join(dir, file), text);
  fixture('tide.frame', sent);
  for (let i = 0; i < 5; i++)
    fixture('custom' + i + '.frame', sdk.frame(sdk.compile({ ...f, id: 'test.' + i, revision: i + 1 })));
  fixture('jade.frame', sdk.frame(sdk.compile(presets[1])));
  const spoof = sdk.compile(f);
  const v = new DataView(spoof.buffer);
  v.setUint32(48, 77, true);
  v.setUint32(688, sdk.crc32(spoof.slice(0, 688)), true);
  fixture('badkind.frame', sdk.frame(spoof));
}
console.log('PASS SDK v1, catalogs, Tide, frame, ' + invalid.length + ' invalid manifest cases');

const summer = require('./examples/Summer.dial.json');
const pixel = require('./examples/Pixel.dial.json');
for (const face of [summer, pixel]) {
  const packet = sdk.compile(face);
  assert.equal(packet.length,692);
  assert.equal(new DataView(packet.buffer).getUint32(0,true),0x32464454);
  const save = (n,b) => {
    if (process.argv[2]) fs.writeFileSync(path.join(process.argv[2],n+'.frame'),sdk.frame(b));
  };
  save(face.name,packet);
  // Repair CRC after deliberately corrupting the payload, so native checks are tested too.
  for (const [offset,value] of [[48,500],[64,201],[68,900],[80,31],[112,11],[120,2],[124,2],[128,1],[248,1]]) {
    const bad = packet.slice(), v = new DataView(bad.buffer);
    v.setUint32(offset,value,true);
    v.setUint32(688,sdk.crc32(bad.slice(0,688)),true);
    if(face===summer) save('corrupt'+offset,bad);
  }
}
for (const edit of [
  a=>a.style.background='white', a=>a.style.motion='invalid',
  a=>a.style.depth=201,a=>a.style.float=-1,a=>a.style.fadeMs=401,a=>a.style.park='D',
  a=>a.colors[1].speed=0,a=>a.colors[0].speed=1,a=>a.colors.push(a.colors[0]),
  a=>a.style.top='#000000',a=>a.font='url',a=>a.script='run()',a=>a.style.ticks=121,
  a=>a.font={...pixel.font,P:'0'.repeat(80)},a=>a.font={...pixel.font,0:'ffff'},
]) {
  const a=JSON.parse(JSON.stringify(summer));
  edit(a);
  assert.throws(()=>sdk.compile(a));
}
console.log('PASS SDK v2, round font, user bitmap, speed palette and malformed files');
