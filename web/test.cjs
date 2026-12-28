// Pure gesture and display checks. Run with node test.cjs.
const {readFileSync}=require('node:fs');
const path=require('node:path');
const assert=require('node:assert/strict');
const lib=readFileSync(path.join(__dirname,'logic.js'),'utf8');
const {vinKeys,sampleVin,validVin,cleanVin,phoneWindowMs,secondsLeft,pairingStage}=new Function(lib+
  ';return {vinKeys,sampleVin,validVin,cleanVin,phoneWindowMs,secondsLeft,pairingStage}')();
assert.equal(validVin(sampleVin),true);
assert.equal(cleanVin('　５ｙＪｓ-０００ ００００１２３４５６ '),sampleVin);
assert.equal(validVin(sampleVin.slice(1)),false);
assert.equal(validVin(sampleVin+'0'),false);
for(const c of 'ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-./'){
  assert.equal(validVin(c+sampleVin.slice(1)),vinKeys.join('').includes(c));
}
assert.equal(secondsLeft(phoneWindowMs,0),120);
assert.equal(secondsLeft(phoneWindowMs,119999),1);
assert.equal(secondsLeft(phoneWindowMs,120001),0);
for(const [elapsed,stage] of [[0,'search'],[849,'search'],[850,'connect'],[1749,'connect'],
  [1750,'card'],[29749,'card'],[29750,'timeout']]){
  assert.equal(pairingStage(elapsed),stage);
}
console.log('PASS · VIN keyboard, normalization, validation, phone expiry and key card deadlines');
const summer=require('../faces/examples/Summer.dial.json');
const {defaultDial,appearance,summerFace,matrixFace,summerDigits,summerRim,summerGlowPalette,summerNeedle,cyclesInk,energyText,interpret,contact,nextIndex,bootEvent,speedLabel,energyLabel,
  dialColor,hexHsv,hsvHex,rainbowIndex,cycleMs,minLuminance,luminance,pickerInk,pickerPosition,readableInk,brightnessAt}=new Function('summerSpec',lib+
  ';return {defaultDial,appearance,summerFace,matrixFace,summerDigits,summerRim,summerGlowPalette,summerNeedle,cyclesInk,energyText,interpret,contact,nextIndex,bootEvent,speedLabel,energyLabel,dialColor,hexHsv,hsvHex,rainbowIndex,cycleMs,minLuminance,luminance,pickerInk,pickerPosition,readableInk,brightnessAt}')({...summer.style,colors:summer.colors});
const state=defaultDial();
assert.equal(state.gear,null);
assert.equal(speedLabel(state),null);
assert.equal(energyLabel(state),null);
const screenView=new Function(lib+';return screenView')();
const parkedOnStart=defaultDial('P');
assert.equal(screenView(defaultDial(),false,''),'standby');
assert.equal(screenView(parkedOnStart,false,''),'dial');
assert.equal(speedLabel(parkedOnStart).text,'P');
for(const face of [0,summerFace,matrixFace]){
  const live={...defaultDial(),face};
  for(const [gear,speed] of [[null,68],['P',68],['D',0],['D',100]]){
    Object.assign(live,{gear,speed});
    assert.equal(screenView(live,false,''),gear===null?'standby':'dial');
  }
  assert.equal(screenView(live,false,''),'dial');
  assert.equal(speedLabel(live).text,'100');
  live.gear=null;
  assert.equal(screenView(live,false,''),'standby');
  assert.equal(screenView(live,true,''),'editor');
  assert.equal(screenView(live,false,'menu'),'settings');
  live.gear='P';
  assert.equal(screenView(live,false,''),'dial');
  assert.equal(speedLabel(live).text,'P');
}
console.log('PASS · direct standby, immediate P and speed including 0, no timer on all three faces');
for(const speed of [0,68,242])for(const size of [50,76,100]){
  const parked={...defaultDial(),gear:'P',speed};
  appearance(parked).size=size;
  const drive={...parked,gear:'D'};
  assert.equal(speedLabel(parked).text,'P');
  assert.equal(speedLabel(parked).source,160);
  assert.equal(speedLabel(parked).size,speedLabel(drive).size);
  assert.equal(speedLabel(drive).text,String(speed));
  for(const percent of [false,true]){
    assert.deepEqual(energyLabel({...parked,percent}),energyLabel({...drive,percent}));
    assert.equal(energyLabel({...parked,percent}).text,percent?'76%':'318 km');
  }
  assert.equal(speedLabel({...parked,gear:null}),null);
  assert.equal(energyLabel({...drive,gear:null}),null);
}
state.gear='D';
assert.equal(energyText(state),'318 km');
state.percent=true;
assert.equal(energyText(state),'76%');
state.soc=0;
assert.equal(energyText(state),'0%');
state.percent=false;
assert.equal(energyText(state),'318 km');
const gesture=(x,y,dx=0,dy=0,hud=false,held=false,face=0)=>{
  const p={x,y,held};contact(p,x+dx,y+dy);return interpret(p,hud,face);
};
for(const hud of [false,true]){
  const bottom=hud?99:366;
  assert.equal(gesture(233,bottom,0,0,hud),'toggle');
  assert.equal(gesture(233,465-bottom,0,0,hud),'skip');
  assert.equal(gesture(233,210,0,0,hud),'skip');
  assert.equal(gesture(233,bottom,0,0,hud,true),'skip');
  assert.equal(gesture(233,bottom,64,5,hud),'prev');
  assert.equal(gesture(233,bottom,-64,5,hud),'next');
  assert.equal(gesture(233,bottom,42,42,hud),'skip');
  assert.equal(gesture(233,bottom,64,35,hud),'skip');
  assert.equal(gesture(233,bottom,4,-120,hud),'brightness');
  assert.equal(gesture(233,100,6,270,hud),'brightness');
  assert.equal(gesture(233,200,6,-270,hud,true),'skip');
  const slide={x:233,y:bottom};
  contact(slide,233,bottom-65);contact(slide,320,bottom-12);
  assert.equal(interpret(slide,hud),'brightness');
  contact(slide,233,bottom);
  assert.equal(interpret(slide,hud),'brightness');
  const across={x:233,y:233};
  contact(across,151,230);contact(across,226,361);
  assert.equal(interpret(across,hud),'skip');
  const p={x:233,y:bottom};
  contact(p,320,bottom);contact(p,233,bottom);
  assert.equal(interpret(p,hud),'skip');
}
assert.equal(state.brightness,100);
assert.equal(brightnessAt(50,0),50);
assert.equal(brightnessAt(50,-24),50);
assert.equal(brightnessAt(50,-355),100);
assert.equal(brightnessAt(50,355),1);
assert.equal(brightnessAt(100,184),50.5);
assert.equal(brightnessAt(1,-184),50.5);
for(let d=-343;d<=344;d++){
  assert.ok(brightnessAt(53,d)<=brightnessAt(53,d-1));
}
assert.equal(dialColor({...state,brightness:1},0),dialColor(state,0));
assert.equal(nextIndex(0,1),summerFace);
assert.equal(nextIndex(0,-1),matrixFace);
assert.equal(nextIndex(summerFace,1),matrixFace);
assert.equal(nextIndex(matrixFace,1),0);
assert.equal(nextIndex(matrixFace,-1),summerFace);
const grid={...defaultDial('D'),face:matrixFace,speed:88};
assert.equal(dialColor(grid,0),'#ffef21');
assert.equal(energyLabel(grid).cy,374);
assert.equal(energyLabel(grid).size,40);
appearance(grid).size=50;
assert.equal(energyLabel(grid).size,40);
assert.equal(appearance({...grid,face:0}).size,100);
appearance(grid).ink=rainbowIndex;
assert.equal(cyclesInk(grid),false);
assert.equal(dialColor(grid,0),dialColor(grid,3800));
assert.notEqual(dialColor(grid,0),dialColor({...grid,speed:160},0));
for(const hud of [false,true]){
  const y=hud?91:374;
  assert.equal(gesture(233,y,0,0,hud,false,matrixFace),'toggle');
  assert.equal(gesture(342,y,0,0,hud,false,matrixFace),'skip');
  assert.equal(gesture(233,y+38,0,0,hud,false,matrixFace),'skip');
  assert.equal(gesture(233,y,-100,0,hud,false,matrixFace),'next');
}
console.log('PASS · matrix wrap, HUD touch bounds, independent size and speed-linked ticks');
assert.equal(nextIndex(summerFace,-1),0);
assert.equal(nextIndex(0,-1,3),2);
assert.equal(nextIndex(2,1,3),0);
assert.equal(bootEvent(null,0).toggle,false);
assert.deepEqual(bootEvent(0,320),{toggle:true,first:null});
assert.deepEqual(bootEvent(0,321),{toggle:false,first:321});
for(let size=50;size<=100;size++)for(let speed=0;speed<=260;speed++){
  appearance(state).size=size;
  const label=speedLabel({...state,speed});
  assert.equal(label.text,String(speed));
  assert.equal(label.gap,speed>=100?-6:8);
  assert.equal(label.size,Math.round(232*size/100));
  assert.equal(label.cy,210);
  assert.deepEqual(energyLabel({...state,speed}),energyLabel(state));
}
for(const percent of [false,true])for(let i=0;i<=(percent?100:1500);i++){
  const label=energyLabel({...state,km:i,soc:i,percent});
  assert.equal(label.text,i+(percent?'%':' km'));
  assert.equal(label.size,26);
  assert.equal(label.cy,366);
}
assert.equal(dialColor(state,0),'#ffffff');
assert.equal(appearance(state).colors.length,rainbowIndex);
for(const color of [...appearance(state).colors,'#000000','#888888','#f16384','#12fe00']){
  const {h,s,v}=hexHsv(color);
  assert.equal(hsvHex(h,s,v),color);
}
appearance(state).colors[0]='#f16384';
appearance(state).ink=0;
assert.equal(dialColor(state,0),'#f16384');
assert.equal(dialColor(state,cycleMs/2),'#f16384');
assert.notEqual(appearance(defaultDial()).colors[0],appearance(state).colors[0]);
appearance(state).ink=rainbowIndex;
const checkInk=hex=>{
  assert.ok(luminance(hex)>=minLuminance,hex);
  assert.ok((luminance(hex)+.05)/.05>=4.8);
};
for(const hex of ['#0e0202','#000000','#0000ff','#202020']){
  const visible=readableInk(hex);
  assert.notEqual(visible,hex);
  assert.equal(readableInk(visible),visible);
  assert.equal(pickerInk(pickerPosition(hex)),visible);
  checkInk(visible);
}
for(const hex of appearance(defaultDial()).colors){
  assert.equal(readableInk(hex),hex);
  assert.equal(pickerInk(pickerPosition(hex)),hex);
}
for(let h=0;h<=360;h++){
  for(let i=0;i<=100;i++){
    const x=i/100;
    const bottom=pickerInk({h,x,y:1});
    const middle=pickerInk({h,x,y:.5});
    const top=pickerInk({h,x,y:0});
    checkInk(bottom);
    assert.ok(luminance(bottom)<=luminance(middle));
    assert.ok(luminance(middle)<=luminance(top));
    assert.equal(pickerInk(pickerPosition(bottom)),bottom);
  }
}
const darkDial=defaultDial();
appearance(darkDial).colors[appearance(darkDial).ink]='#0e0202';
assert.equal(dialColor(darkDial,0),'#ec2222');
assert.equal(cycleMs,12000);
assert.equal(dialColor(state,0),dialColor(state,cycleMs));
assert.equal(new Set(Array.from({length:12},(_,i)=>dialColor(state,1000*i))).size,12);
for(let t=0;t<cycleMs;t+=40){
  checkInk(dialColor(state,t));
  assert.equal(dialColor(state,t),dialColor({...state,percent:true,speed:260},t));
  assert.equal(dialColor(state,t),dialColor(state,t+cycleMs));
}
console.log('PASS · standby / P / drive (including zero), global brightness and gestures, 51 scales × 261 speeds, fixed 26 px range/SOC, picker floor and rainbow');

const sun={...defaultDial(),face:summerFace,gear:'D'};
const sunStyle=appearance(sun);
const material=readFileSync(path.join(__dirname,'../main/summer_material.inc'),'utf8')
  .trim().split('\n').slice(1).map(row=>row.match(/\d+/g).map(Number));
assert.equal(material.length,466);
assert.ok(material.every(row=>row.length===466));
const glow=summerGlowPalette('#ff7809');
const paleGlow=summerGlowPalette('#efeff3');
const rgbAt=(x,y)=>{
  const index=4*material[y][x];
  return [...glow.slice(index,index+3)];
};
assert.deepEqual(rgbAt(233,383),[0,0,0]);
assert.ok(rgbAt(233,402)[0]<rgbAt(233,420)[0]);
assert.ok(rgbAt(233,420)[0]<rgbAt(233,435)[0]);
assert.ok(rgbAt(233,435)[0]>240&&rgbAt(233,435)[2]<20);
assert.ok(rgbAt(233,461)[2]>200);
assert.ok(summerGlowPalette('#168eff')[4*material[435][233]+2]>235);
for(let i=0;i<=114;i++)assert.deepEqual([...glow.slice(i*4,i*4+4)],[0,0,0,255]);
console.log('PASS · Summer R5 static lower glow, black center, warm and cool falloff, bright rim');
let minTickGap=Infinity;
assert.ok(summerRim.needleInner>Math.hypot(106,139)+5); // 24 px D at 330,103
assert.ok(summerRim.needleInner>Math.hypot(82,157)+3);  // 1500 km at top

assert.equal(dialColor(sun,0),'#ff7809');
assert.equal(cyclesInk(sun),false);
assert.notEqual(appearance({...sun,face:0}).colors,sunStyle.colors);
for(const hud of [false,true]){
  const top=hud?371:94;
  assert.equal(gesture(233,top,0,0,hud,false,summerFace),'toggle');
  assert.equal(gesture(233,465-top,0,0,hud,false,summerFace),'skip');
  assert.equal(gesture(233,top,90,2,hud,false,summerFace),'prev');
  assert.equal(gesture(233,top,-90,2,hud,false,summerFace),'next');
  assert.equal(gesture(233,top,0,110,hud,false,summerFace),'brightness');
}
assert.equal(summerNeedle({...sun,gear:'P'}),null);
assert.equal(summerNeedle({...sun,speed:100}),0);
assert.equal(summerNeedle({...sun,speed:260}),summerNeedle({...sun,speed:200}));
for(let size=50;size<=100;size++){
  sunStyle.size=size;
  for(let speed=-1;speed<=260;speed++){
    sun.gear=speed<0?'P':'D';sun.speed=Math.max(0,speed);
    const main=speedLabel(sun),digits=summerDigits(main);
    assert.equal(main.text,speed<0?'P':String(speed));
    assert.equal(energyLabel(sun).cy,94);
    assert.equal(energyLabel(sun).size,24);
    assert.ok(digits[0].x>=76);
    const last=digits[digits.length-1];
    assert.ok(Math.abs(digits[0].x+last.x+last.width-466)<1e-6);
    digits.forEach((d,i)=>{
      assert.ok(d.y>=139&&d.y+main.size<=381);
      const x=Math.max(Math.abs(d.x-233),Math.abs(d.x+d.width-233));
      // The glow can extend behind a digit. The bright outer lip must stay clear.
      const bottom=Math.ceil(d.y+main.size);
      assert.ok(material[bottom][Math.floor(d.x)]<220);
      assert.ok(material[bottom][Math.ceil(d.x+d.width)]<220);
      if(d.code===2&&i===0)assert.ok(paleGlow[material[bottom][Math.floor(d.x)]*4]<165);
      minTickGap=Math.min(minTickGap,183-Math.hypot(x,233-d.y));
      if(i)assert.ok(d.x>digits[i-1].x+digits[i-1].width);
    });
  }
}
assert.ok(minTickGap>=6);
sunStyle.ink=rainbowIndex;
assert.equal(cyclesInk(sun),false);
for(let speed=0;speed<=260;speed++){
  sun.speed=speed;
  checkInk(dialColor(sun,0));
  assert.equal(dialColor(sun,0),dialColor(sun,6900));
}
assert.notEqual(dialColor({...sun,speed:0},0),dialColor({...sun,speed:90},0));
assert.equal(dialColor({...sun,gear:'P'},0),dialColor({...sun,speed:0},0));
assert.equal(appearance({...sun,face:0}).size,100);
console.log('PASS · Summer flat layout, independent color/size, HUD touch mapping, fixed accents and data-only needle');

const {stepDisplay,standbyNames,sceneId}=new Function(lib+';return {stepDisplay,standbyNames,sceneId}')();
assert.equal(standbyNames.length,3);
const parked=defaultDial();
let clip=0;
for(const [dir,expected] of [[1,1],[1,2],[1,0],[-1,2],[-1,1],[-1,0]]){
  clip=stepDisplay(parked,clip,dir);
  assert.equal(clip,expected);assert.equal(parked.face,0);
}
for(const gear of ['P','D']){
  parked.gear=gear;
  const prior=parked.face;
  assert.equal(stepDisplay(parked,clip,-1),0);
  assert.notEqual(parked.face,prior);
}
const viewOf=s=>screenView(s,false,'');
for(const speed of [null,undefined,-1,NaN])assert.equal(viewOf({...parked,gear:'D',speed}),'standby');
assert.equal(viewOf({...parked,gear:'D',speed:0}),'dial');
assert.equal(viewOf({...parked,gear:'P',speed:null}),'dial');
const scenes=s=>sceneId(s,viewOf(s),0,'',false,false);
assert.equal(scenes(parked),scenes({...parked,speed:220}));
assert.notEqual(scenes(parked),scenes({...parked,gear:'P'}));
assert.notEqual(scenes(parked),scenes({...parked,percent:true}));
console.log('PASS · three idle loops, P or valid speed, scene changes independent of speed updates');

const {lightBase,lightTarget,lightCurve}=new Function(lib+';return {lightBase,lightTarget,lightCurve}')();
const control=readFileSync(path.join(__dirname,'../main/ambient.hpp'),'utf8');
const knots=Array.from(control.matchAll(/\{(\d+),(\d+)\}/g),m=>[Number(m[1])/10,Number(m[2])]);
assert.deepEqual(lightCurve,knots);
assert.equal(lightBase(-1),0);
assert.equal(lightBase(50),33);
for(const [lux,percent] of knots)assert.equal(lightBase(lux),percent);
assert.equal(lightTarget(0,0,76),76);
assert.equal(lightTarget(38,0,76),38);
for(let ref=8;ref<=100;ref++)for(let manual=1;manual<=100;manual++){
  assert.equal(lightTarget(ref,ref,manual),manual);
  let prev=0;
  for(let level=8;level<=100;level++){
    const next=lightTarget(level,ref,manual);
    assert(next>=prev&&next>=1&&next<=100);
    prev=next;
  }
}
console.log('PASS · firmware light knots, manual preference, 9300 monotone curves and offline fallback');
