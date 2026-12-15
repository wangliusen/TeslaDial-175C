// Draw the two scales and a matching numeric atlas at 4x. Rebuild with
// node tools/retro.cjs (sharp); target devices only need the compact masks.
const fs = require('node:fs');
const path = require('node:path');
const sharp = require('sharp');
const D = 466, C = D / 2, start = 133, sweep = 2 * start, conversion = 1.609344;
const file = path.resolve(__dirname, '../main/retro.inc');

// Original instrument lettering. Coordinates are centre lines on a 64 x 100
// grid. Vertical terminals and the nearly square bowls are deliberate.
const glyphs = {
  0: [64, 'M21 8 H43 Q56 8 56 21 V79 Q56 92 43 92 H21 Q8 92 8 79 V21 Q8 8 21 8 Z'],
  1: [32, 'M8 19 L24 8 V92'],
  2: [64, 'M8 21 Q8 8 21 8 H43 Q56 8 56 21 V33 Q56 44 45 48 L19 57 Q8 61 8 73 V92 H56'],
  3: [64, 'M8 8 H43 Q56 8 56 21 V35 Q56 49 42 49 H23 M42 49 Q56 49 56 63 V79 Q56 92 43 92 H8'],
  4: [67, 'M47 92 V8 H41 L8 59 V65 H59'],
  5: [64, 'M55 8 H9 V45 H42 Q56 45 56 59 V79 Q56 92 43 92 H8'],
  6: [64, 'M51 8 H23 Q8 8 8 25 V78 Q8 92 21 92 H43 Q56 92 56 78 V60 Q56 46 43 46 H8'],
  7: [62, 'M8 8 H54 V13 L21 92'],
  8: [64, 'M22 8 H42 Q55 8 55 21 V35 Q55 49 42 49 H22 Q9 49 9 35 V21 Q9 8 22 8 Z M22 49 H42 Q56 49 56 63 V79 Q56 92 42 92 H22 Q8 92 8 79 V63 Q8 49 22 49 Z'],
  9: [64, 'M12 92 H41 Q56 92 56 75 V22 Q56 8 43 8 H21 Q8 8 8 22 V40 Q8 54 21 54 H56'],
  '-': [52, 'M8 50 H44'],
  D: [70, 'M8 8 H39 Q62 8 62 31 V69 Q62 92 39 92 H8 Z'],
  R: [68, 'M8 92 V8 H43 Q57 8 57 22 V38 Q57 52 43 52 H8 M33 52 L59 92'],
  N: [70, 'M8 92 V8 H10 L60 92 H62 V8'],
  P: [65, 'M8 92 V8 H43 Q57 8 57 22 V42 Q57 56 43 56 H8'],
  '%': [83, 'M68 8 L15 92 M16 8 H24 Q32 8 32 16 V32 Q32 40 24 40 H16 Q8 40 8 32 V16 Q8 8 16 8 Z M59 60 H67 Q75 60 75 68 V84 Q75 92 67 92 H59 Q51 92 51 84 V68 Q51 60 59 60 Z'],
  k: [58, 'M7 7 V93 M51 31 L9 63 M27 51 L52 93'],
  m: [91, 'M7 93 V31 H67 Q84 31 84 48 V93 M45 32 V93'],
  '/': [45, 'M38 5 L7 95'],
  K: [64, 'M8 8 V92 M56 8 L8 56 M29 35 L56 92'],
  M: [84, 'M8 92 V8 L42 60 L76 8 V92'],
  H: [68, 'M8 8 V92 M60 8 V92 M8 48 H60'],
};
function letters(text, cx, cy, h, weight, tracking, width=1) {
  const units = [...String(text)].map(k => glyphs[k]);
  const size = units.reduce((n,[w]) => n+w+tracking, -tracking);
  let x = -size / 2;
  const body = units.map(([w,d]) => {
    const svg = `<path transform="translate(${x} 0)" d="${d}"/>`;
    x += w + tracking;
    return svg;
  }).join('');
  return `<g transform="translate(${cx} ${cy}) scale(${h/100*width} ${h/100}) translate(0 -50)"
    stroke="white" stroke-width="${weight}" stroke-linecap="square" stroke-linejoin="round" fill="none">${body}</g>`;
}
function polar(a, r) {
  return [C + Math.sin(a*Math.PI/180)*r, C - Math.cos(a*Math.PI/180)*r];
}
function tick(angle, r1, r2, w1, w2=w1) {
  return `<path transform="translate(${C} ${C}) rotate(${angle})"
    d="M${-w1/2} ${-r1} H${w1/2} L${w2/2} ${-r2} H${-w2/2}Z"/>`;
}
function scales() {
  let km='', mph='';
  const angle = kmh => -start + sweep * kmh/240;
  for (let v=0; v<=240; v+=5) {
    const a = angle(v);
    const major = v%40 === 0;
    if (v%10) km += tick(a,212,220,1.7);
    else if (v%20) km += tick(a,208,220,2.6);
    else km += major ? tick(a,v===200 ? 204:199,220,4.4,6.1) : tick(a,v===220 ? 206:203,220,3.5);
    if (v%20) continue;
    // At rest the pointer sits directly over both zero marks. Offset only the
    // two labels toward their units so that they remain readable in park.
    if (!v) { km += letters(0,122,355,26,16,13,.95); continue; }
    const height = v === 200 ? 24 : major ? (v>=100 ? 26 : 30) : 21;
    km += letters(v, ...polar(a,v>=200 && v<240 ? 176 : 173),height,major ? 16 : 13,13,v===200 ? .88 : .95);
  }
  const [a,b]=polar(-start,102), [x,y]=polar(angle(150*conversion),102);
  mph += `<path d="M${a} ${b} A102 102 0 1 1 ${x} ${y}" fill="none" stroke="white" stroke-width="2.2"/>`;
  for (let v=0; v<=150; v+=5) {
    const a = angle(v*conversion);
    mph += v%10 ? tick(a,102,107,1.6) : v%20 ? tick(a,102,110,2.5) : tick(a,101,114,3.9,4.6);
    if (!v) mph += letters(0,157,327,18,14,13,.92);
    else if (v%20 === 0) mph += letters(v,...polar(a,v===120 ? 131 : 135),18,14,13,.92);
  }
  km += letters('KM/H',122,381,14,14,17);
  mph += letters('MPH',157,348,13.5,14,17);
  return [km,mph];
}
async function raster(body,w,h) {
  const svg = `<svg xmlns="http://www.w3.org/2000/svg" width="${w*4}" height="${h*4}" viewBox="0 0 ${w} ${h}"><g fill="white">${body}</g></svg>`;
  return sharp(Buffer.from(svg)).resize(w,h).extractChannel('alpha').raw().toBuffer();
}
async function plate() {
  const raw = await Promise.all(scales().map(s=>raster(s,D,D)));
  const blur = async (mask,sigma) => sharp(mask,{raw:{width:D,height:D,channels:1}}).blur(sigma).greyscale().raw().toBuffer();
  const lit = await Promise.all(raw.map(async (mask,i)=>{
    const near = await blur(mask,1.65), far = await blur(mask,5.5);
    return Uint8Array.from(mask,(a,k) => Math.min(63,Math.round(63/255 * (a + (1-a/255)*(near[k]*.21 + far[k]*(i ? .15 : .085))))));
  }));
  // Each lit pixel has a six-bit coverage and one ink bit. Black runs
  // consume a single byte, including all the empty space behind the hub.
  const bytes=[];
  for (let i=0;i<D*D;) {
    const a=lit[0][i], b=lit[1][i];
    if (a||b) {bytes.push(a>=b?a:b|64); i++; continue;}
    let n=1;
    while(n<128 && i+n<D*D && !(lit[0][i+n]||lit[1][i+n])) n++;
    bytes.push(127+n);
    i+=n;
  }
  return bytes;
}
function table(name, bytes) {
  let s = 'static constexpr uint8_t '+name+'[] = {\n';
  for(let i=0;i<bytes.length;i+=48) s+=bytes.slice(i,i+48).join(',')+',\n';
  return s+'};\n';
}
async function atlas() {
  const entries=[], bytes=[];
  for (const [chars,h,weight] of [['0123456789-PRND%',20,14],['km',14,13]]) {
    for(const k of chars) {
      const w = Math.ceil(glyphs[k][0]*h/100)+2;
      const buf = await raster(letters(k,w/2,h/2+1,h,k==='%'?10:weight,0),w,h+2);
      entries.push(`    {'${k}',${h},${w},${bytes.length}},`);
      bytes.push(...buf);
    }
  }
  return 'static constexpr Letter letters[] = {\n'+entries.join('\n')+'\n};\n'+table('alpha',bytes);
}
// Print all ten numerals on one strip. The last cell is a stationary dash
// for missing data. Precompute the curved face and lighting once, off-device.
async function drum() {
  const width=32, pitch=48, height=54, radius=33, fontSize=42;
  const cells=[...'0123456789-'].map((k,i) => letters(k,width/2,(i+.5)*pitch,fontSize,14,0,40/fontSize));
  const strip=await raster(cells.join(''),width,pitch*cells.length);
  const rows=[];
  for (let y=0;y<height;y++) {
    const dy=y+.5-height/2;
    const offset=Math.round(256*radius*Math.asin(dy/radius));
    const curve=Math.max(0,1-(dy/(height/2))**2);
    const shine=Math.exp(-(((dy+5)/7)**2));
    const v=Math.round(4+curve*(19+24*shine));
    const ink=Math.round(64*Math.min(1,.17+1.17*curve+shine*.06)*Math.min(1,curve*2.6));
    rows.push('    {'+offset+',rgb(0x'+((v<<16)|((v+3)<<8)|(v+5)).toString(16)+'),'+ink+'},');
  }
  return 'static constexpr int drumWidth = '+width+', drumPitch = '+pitch+';\n'+
    'static constexpr DrumRow drumRows[] = {\n'+rows.join('\n')+'\n};\n'+table('drumStrip',strip);
}
(async()=>{
  const pixels=await plate();
  const data='// Generated by node tools/retro.cjs. Original lettering and dial artwork.\n'+
    'static constexpr float halfSweep = '+start+'.f, maxKmh = 240.f;\n'+
    table('dialMask',pixels)+await atlas()+await drum();
  if(process.argv.includes('--check')) require('node:assert/strict').ok(data===fs.readFileSync(file,'utf8'),'Stale retro.inc');
  else fs.writeFileSync(file,data);
  console.log('Retro scale',pixels.length,'bytes');
})();
