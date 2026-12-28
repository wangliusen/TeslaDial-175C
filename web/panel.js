const panel=$('panel'),context=panel.getContext('2d',{alpha:false});
const idleVideos=['standby','orbit','star'].map(id=>$(id));
let idleChoice=0;
try{
  const kept=localStorage.getItem('TeslaDial.idle82');
  idleChoice=kept==='2'?1:kept==='3'?2:0;
}catch{}
function selectIdle(i){
  idleChoice=i;
  try{localStorage.setItem('TeslaDial.idle82',String(i?i+1:0))}catch{}
}
const cache=new Map();
let state=defaultDial(),pending=null,hold=0,bootAt=null,bootTimer=0,toastTimer=0;
if(location.hash==='#matrix'||(!location.hash&&document.body.dataset.start==='matrix'))
  Object.assign(state,{face:matrixFace,gear:'D',speed:88,percent:true,soc:72,km:356});
if(location.hash==='#summer')Object.assign(state,{face:summerFace,gear:'D',speed:88,percent:true});
let editing=false,demo=null;
let draft=null,swatchHold=null,svPointer=null;
let rainbowFrame=0,rainbowStart=0,rainbowTick=-Infinity;
const mask=document.createElement('canvas');
mask.width=mask.height=466;
const glyphContext=mask.getContext('2d');
glyphContext.imageSmoothingQuality='high';

// Keep one alpha mask per glyph, independent of the slider and the animated hue.
function stamp(key){
  if(cache.has(key))return cache.get(key);
  const [x,y,w,h,advance,encoded]=atlas[key];
  const out={x,y,w,h,advance};
  if(w&&h){
    const layer=document.createElement('canvas');
    layer.width=w;layer.height=h;
    const cx=layer.getContext('2d'),img=cx.createImageData(w,h),data=img.data,bytes=atob(encoded);
    for(let i=0;i<w*h;i++){
      const b=bytes.charCodeAt(i>>1);
      data[4*i+3]=17*(i%2?b&15:b>>4);
    }
    cx.putImageData(img,0,0);out.layer=layer;
  }
  cache.set(key,out);return out;
}
function label({text,size,source,cy,cx=233,gap},target=glyphContext){
  const glyphs=Array.from(text,c=>stamp(String(source)+c));
  const width=glyphs.reduce((total,g)=>total+g.advance+gap,-gap);
  let x=-Math.floor(width/2);
  const baseline=Math.round(source*.374);
  target.save();
  target.translate(cx,cy);
  target.scale(size/source,size/source);
  for(const g of glyphs){
    if(g.layer)target.drawImage(g.layer,x+g.x,baseline+g.y);
    x+=g.advance+gap;
  }
  target.restore();
}
function setReadings(){
  const main=speedLabel(!hasReading(state)?{...state,gear:'D',speed:state.speed??68}:state);
  for(const [id,scale] of [['sample',16],['pickerSample',11]]){
    const element=$(id),number=element.firstElementChild;
    if(state.face===summerFace)summerArt.sample(number,main);
    else if(state.face===matrixFace)matrixArt.sample(number,main,state);
    else number.textContent=main.text;
    element.classList.toggle('low',state.face===matrixFace&&state.soc<15);
    number.style.fontSize=(scale*appearance(state).size/100)+'cqw';
    element.querySelector('.plainEnergy').textContent=energyText(state);
    if(state.face===summerFace)summerArt.sampleEnergy(element.querySelector('.roundEnergy'),energyText(state),draft?pickerInk(draft):dialColor(state,performance.now()-rainbowStart));
  }
}
function previewInk(element,color){
  element.style.color=color;
  if(state.face===summerFace){
    summerArt.previewGlow(element.querySelector('.glowPreview'),color);
    summerArt.sampleEnergy(element.querySelector('.roundEnergy'),energyText(state),color);
  }
}
let lastSpeed='',lastEnergy='',lastColor='',lastFace=-1;
function drawDial(now){
  const color=dialColor(state,now-rainbowStart);
  if(editing){if(!draft)previewInk($('sample'),color);return}
  const main=speedLabel(state);
  if(!main)return;
  if(lastFace!==state.face){
    lastColor=lastSpeed=lastEnergy='';
    lastFace=state.face;
  }
  const speedKey=main.text+'/'+main.size,energyKey=energyText(state)+(state.face===matrixFace&&state.soc<15?'!':'');
  const top=speedKey!==lastSpeed,bottom=energyKey!==lastEnergy;
  if(!top&&!bottom&&lastColor===color)return;
  if(state.face===summerFace||state.face===matrixFace){
    const art=state.face===matrixFace?matrixArt:summerArt;
    art.draw(context,state,main,color);
    lastSpeed=speedKey;lastEnergy=energyKey;lastColor=color;
    return;
  }
  if(top){
    glyphContext.clearRect(0,0,466,318);label(main);lastSpeed=speedKey;
  }
  if(bottom){
    glyphContext.clearRect(0,318,466,148);label(energyLabel(state));lastEnergy=energyKey;
  }
  const y=top||color!==lastColor?0:318;
  const h=(bottom||color!==lastColor?466:318)-y;
  context.fillStyle='#000';context.fillRect(0,y,466,h);
  glyphContext.globalCompositeOperation='source-in';
  glyphContext.fillStyle=color;glyphContext.fillRect(0,0,466,466);
  glyphContext.globalCompositeOperation='source-over';
  context.drawImage(mask,0,y,466,h,0,y,466,h);
  lastColor=color;
}
function cycle(now){
  rainbowFrame=0;
  if(!cyclesInk(state)||draft)return;
  if(now-rainbowTick>=1000/30-1){rainbowTick=now;drawDial(now)}
  rainbowFrame=requestAnimationFrame(cycle);
}
function playVideo(video){
  video.play().catch(error=>{
    if(video.hidden||error.name==='AbortError')return;
    message(error.name==='NotAllowedError'?'点按圆屏播放':'浏览器无法播放待机视频');
  });
}
function powerOn(){
  // A power cycle drops the simulated live link, retaining the selected clip and dial.
  endDemo();
  state.gear=null;
  lastScene='';
  for(const video of idleVideos){
    if(!video.hidden){video.pause();video.hidden=true}
  }
  clearTimeout(lightTimer);meter.classList.remove('show');
  closeSettings();
}
$('powerOn').onclick=powerOn;
// Switch the pixels inside the round display only. Signal samples, brightness
// and slider updates repaint the same scene without restarting its transition.
let lastScene='',sceneGeneration=0;
function render(){
  const view=screenView(state,editing,settingsPage);
  const scene=sceneId(state,view,idleChoice,settingsPage,!!draft,!!demo);
  const old=lastScene;
  if(scene===old){paintScene();return}
  lastScene=scene;
  const generation=++sceneGeneration;
  if(!old||matchMedia('(prefers-reduced-motion: reduce)').matches){
    paintScene();return;
  }
  if(typeof document.startViewTransition==='function'){
    document.startViewTransition(()=>{if(generation===sceneGeneration)paintScene()});
  }else{
    paintScene();
    $('screen').animate([{opacity:.1},{opacity:1}],{duration:220,easing:'ease-in-out'});
  }
}
function paintScene(){
  const inMenu=!!settingsPage,summer=state.face===summerFace,matrix=state.face===matrixFace;
  const energyOnTop=summer!==state.hud;
  const view=screenView(state,editing,settingsPage);
  const waiting=view==='standby',readings=view==='dial'||view==='editor';
  $('settings').hidden=!inMenu;
  if(inMenu)for(const sheet of $('settings').children)sheet.hidden=sheet.dataset.page!==settingsPage;
  $('editor').hidden=!editing;
  $('custom').hidden=!!draft;
  $('picker').hidden=!draft;
  panel.hidden=view==='editor'||view==='settings';
  syncDemo();
  if(readings)drawDial(performance.now());
  // A vehicle reading interrupts standby immediately.
  const standby=idleVideos[idleChoice];
  for(const v of idleVideos){
    if(v!==standby&&!v.hidden){v.hidden=true;v.pause()}
  }
  if(waiting&&standby.hidden){
    standby.hidden=false;
    standby.currentTime=0;
    playVideo(standby);
  }else if(!waiting&&!standby.hidden){
    standby.hidden=true;
    standby.pause();
  }
  if(readings&&cyclesInk(state)&&!draft){
    if(!rainbowFrame)rainbowFrame=requestAnimationFrame(cycle);
  }else if(rainbowFrame){
    cancelAnimationFrame(rainbowFrame);rainbowFrame=0;
  }
  const reading=state.gear==='P'?'P 挡':'车速 '+state.speed+' 公里每小时';
  panel.classList.toggle('summer',summer);
  panel.classList.toggle('hud',state.hud);
  panel.setAttribute('aria-label',waiting?'通电无信号，'+standbyNames[idleChoice]+'。左右滑换动画，上下滑调亮度，长按自定义':
    reading+'，'+(state.percent?'电量 ':'剩余续航 ')+energyText(state)+'。上下滑调亮度，点按'+(energyOnTop?'顶部':'底部')+'切换，长按自定义');
  const idleControls=!hasReading(state)&&!editing&&!inMenu;
  const title=idleControls?standbyNames[idleChoice]:faces[state.face];
  if($('faceName').textContent!==title)$('faceName').textContent=title;
  for(const id of ['prevFace','nextFace']){
    $(id).disabled=editing||inMenu;
    $(id).setAttribute('aria-label',(id==='prevFace'?'上一款':'下一款')+(idleControls?'动画':'表盘'));
  }
  $('faceHint').textContent=idleControls?'切换待机动画':'切换到'+faces[nextIndex(state.face,1)];
  $('energyTip').textContent='点'+(energyOnTop?'上方':'下方')+(state.percent?'电量':'续航');
  $('mode').textContent=waiting&&!state.hud?'待机动画':inMenu?(settingsPage==='menu'?'设置':'模拟配对'):
    draft?'自选颜色':editing?'自定义':demo?(demo.paused?'演示暂停':'演示模式'):state.hud?'HUD 模式':'普通显示';
  $('mode').classList.toggle('active',state.hud||editing||inMenu||!!demo);
  $('powerHint').textContent=inMenu?'短按返回表盘':'短按进入设置';
  $('editTip').textContent=draft?'拖动选色':editing?'长按色块':'长按表盘';
  $('editHint').textContent=draft?'调整色相与明暗':editing?(summer||matrix?'末格随车速配色':'自选颜色 · 末格彩虹'):(matrix?'刻度颜色和车速字号':summer?'光晕和车速字号':'颜色和车速字号');
  $('speedCaption').textContent=state.gear==='D'?'模拟车速':'预设车速';
  $('range').value=state.speed;$('range').style.setProperty('--p',state.speed/2.6+'%');
  for(const id of ['speed','km','soc']){
    if(document.activeElement!==$(id))$(id).value=state[id];
    $(id).style.width=(String(state[id]).length+.35)+'ch';
  }
  document.querySelectorAll('[data-gear]').forEach(b=>b.setAttribute('aria-pressed',b.dataset.gear===(state.gear??'')));
  document.querySelectorAll('[data-speed]').forEach(b=>b.setAttribute('aria-pressed',state.gear==='D'&&Number(b.dataset.speed)===state.speed));
  if(editing){
    const style=appearance(state),palette=palettes[state.face];
    $('editor').classList.toggle('summer',summer);
    $('editor').classList.toggle('matrix',matrix);
    $('editor').setAttribute('aria-label',faces[state.face]+'自定义');
    $('swatches').setAttribute('aria-label',matrix?'外圈刻度颜色':summer?'光晕和续航颜色':'数字颜色');
    setReadings();
    Array.from($('swatches').children).forEach((b,i)=>{
      b.setAttribute('aria-pressed',i===style.ink);
      if(i===rainbowIndex){
        b.setAttribute('aria-label',summer||matrix?'随速配色':'彩虹循环');
        return;
      }
      const color=readableInk(style.colors[i]);
      b.style.setProperty('--color',color);
      b.setAttribute('aria-label',style.colors[i]===palette[i][1]?palette[i][0]:'自选色 '+color);
    });
    $('fontScale').value=style.size;
    $('fontScale').style.setProperty('--amount',2*(style.size-50)+'%');
    $('fontScale').setAttribute('aria-valuetext',style.size+'%');
    $('scaleValue').textContent=style.size+'%';
  }
}
function message(value){
  clearTimeout(toastTimer);$('toast').textContent=value;
  toastTimer=setTimeout(()=>{$('toast').textContent=''},1600);
}
function cancelContact(){
  clearTimeout(hold);
  if(pending?.axis==='brightness'){
    displayBrightness(state.brightness);
    meter.classList.remove('show');
  }
  pending=null;
}
function clearBoot(){
  clearTimeout(bootTimer);bootAt=null;$('boot').classList.remove('wait');$('keyhint').textContent='上下镜像';
}
function toggleEditor(value){
  cancelContact();clearBoot();clearSwatchHold();
  draft=null;svPointer=null;
  editing=value;
  render();
}
function boot(){
  if(editing||settingsPage)return;
  const result=bootEvent(bootAt,performance.now());
  clearBoot();
  if(result.toggle){
    cancelContact();state.hud=!state.hud;render();
    message(state.hud?'HUD 已开启':'已恢复普通显示');
  }else{
    bootAt=result.first;$('boot').classList.add('wait');$('keyhint').textContent='再按一次';
    bootTimer=setTimeout(clearBoot,bootMs+1);
  }
}
function switchFace(d){
  if(editing||settingsPage)return;
  const clip=stepDisplay(state,idleChoice,d);
  if(clip!==idleChoice)selectIdle(clip);
  render();
}
$('prevFace').onclick=()=>switchFace(-1);
$('nextFace').onclick=()=>switchFace(1);
function perform(op){
  if(op==='skip'||op==='toggle'){
    const video=idleVideos[idleChoice];
    if(!video.hidden&&video.paused&&!video.ended)playVideo(video);
    if(!hasReading(state))return;
  }
  if(op==='toggle'){state.percent=!state.percent;render()}
  if(op==='next'||op==='prev')switchFace(op==='next'?1:-1);
}
const surface=$('screen'),meter=$('lightMeter');
let lightTimer=0,suppressTap=false;
function displayBrightness(value,feedback=false){
  // Drive a single visual layer, independent of the digit masks and selected ink.
  // The browser previews light output without changing the host device's brightness.
  const amount=Math.pow(value/100,1/2.2);
  surface.style.setProperty('--dimming',value===100?'none':'brightness('+amount+')');
  surface.style.setProperty('--light',value+'%');
  const text=Math.round(value)+'%';
  $('lightNumber').textContent=text;
  $('lightHint').textContent='屏幕亮度 '+text;
  if(feedback){
    clearTimeout(lightTimer);
    meter.classList.add('show');
  }
}
// A selected value represents steady light after the sensor filter has settled.
// Use the firmware's preference curve, two-second hold and asymmetric ramp.
let autoTimer=0,autoHold=0,manualValue=state.brightness,reference=0,anchorNext=false;
const ambientInput=$('lux');
function resetAmbient(){
  clearTimeout(autoTimer);
  ambientInput.value='-1';
  autoHold=reference=0;manualValue=state.brightness;anchorNext=false;
}
function followLight(){
  clearTimeout(autoTimer);
  const base=lightBase(Number(ambientInput.value));
  if(!base)return;
  const wait=autoHold-performance.now();
  if(wait>0||pending?.axis==='brightness'){
    autoTimer=setTimeout(followLight,Math.max(40,wait));
    return;
  }
  if(anchorNext){reference=base;anchorNext=false}
  const target=lightTarget(base,reference,manualValue);
  if(target===state.brightness)return;
  const step=Math.sign(target-state.brightness);
  state.brightness+=step;
  displayBrightness(state.brightness);
  autoTimer=setTimeout(followLight,step>0?20:40);
}
ambientInput.onchange=followLight;
function finishBrightness(){
  manualValue=state.brightness=Math.round(state.brightness);
  reference=lightBase(Number(ambientInput.value));
  anchorNext=!reference;
  autoHold=performance.now()+2000;
  displayBrightness(state.brightness);
  followLight();
  clearTimeout(lightTimer);
  lightTimer=setTimeout(()=>meter.classList.remove('show'),1050);
}
function point(e){
  const r=surface.getBoundingClientRect();
  return [(e.clientX-r.left)*466/r.width,(e.clientY-r.top)*466/r.height];
}
// Keep the whole surface responsive. A drag beginning on an actual slider
// or in the saturation/value field belongs to that control until release.
surface.addEventListener('pointerdown',e=>{
  if(!e.isPrimary||e.button!==0){cancelContact();clearSwatchHold();return}
  cancelContact();suppressTap=false;
  if(e.target.closest('input,#sv'))return;
  const face=e.target===panel;
  if(face)e.preventDefault();
  const [x,y]=point(e);
  pending={x,y,dx:0,dy:0,span:0,id:e.pointerId,face,idle:!hasReading(state),origin:state.brightness};
  e.target.setPointerCapture(e.pointerId);
  if(face)hold=setTimeout(()=>{
    if(pending&&pending.span<=dragThreshold){
      pending.held=true;toggleEditor(true);
    }
  },holdMs);
},true);
function trackContact(e){
  if(!pending||pending.id!==e.pointerId)return;
  contact(pending,...point(e));
  if(pending.span>dragThreshold){
    clearTimeout(hold);clearSwatchHold();
  }
  if(!pending.aborted&&pending.axis==='brightness'){
    suppressTap=true;
    displayBrightness(brightnessAt(pending.origin,pending.dy),true);
  }
}
surface.addEventListener('pointermove',trackContact,true);
surface.addEventListener('pointerup',e=>{
  if(!pending||pending.id!==e.pointerId)return;
  trackContact(e);
  const p=pending,op=interpret(p,state.hud,state.face);
  clearTimeout(hold);pending=null;
  if(op==='brightness'){
    state.brightness=brightnessAt(p.origin,p.dy);
    finishBrightness();
    e.stopPropagation();
  }else if(p.face&&p.idle===!hasReading(state))perform(op);
},true);
surface.addEventListener('click',e=>{
  if(suppressTap&&e.detail!==0){e.preventDefault();e.stopPropagation()}
},true);
for(const event of ['pointercancel','lostpointercapture']){
  surface.addEventListener(event,e=>{
    if(pending&&pending.id===e.pointerId)cancelContact();
  },true);
}
panel.addEventListener('contextmenu',e=>e.preventDefault());
panel.addEventListener('click',e=>{if(!e.detail&&!editing)perform('toggle')});
window.addEventListener('blur',()=>{cancelContact();clearBoot();clearSwatchHold();svPointer=null});
for(const id of ['boot','sideKey'])$(id).addEventListener('click',boot);
function clearSwatchHold(){
  if(swatchHold)clearTimeout(swatchHold.timer);
  swatchHold=null;
}
function selectInk(index){
  const style=appearance(state);
  if(index===rainbowIndex&&style.ink!==index&&state.face===0)rainbowStart=performance.now();
  style.ink=index;render();
}
let paintedHue=null;
function drawPicker(h){
  if(h===paintedHue)return;
  const canvas=$('sv').querySelector('canvas');
  const ctx=canvas.getContext('2d'),limit=maxSaturation(h);
  // Each column runs from its brightest color to the darkest allowed one.
  // This gradient changes only when the hue changes, never on a speed update.
  for(let x=0;x<canvas.width;x++){
    const s=limit*x/(canvas.width-1);
    const column=ctx.createLinearGradient(0,0,0,canvas.height);
    column.addColorStop(0,hsvHex(h,s,1));
    column.addColorStop(1,hsvHex(h,s,minValue(h,s)));
    ctx.fillStyle=column;
    ctx.fillRect(x,0,1,canvas.height);
  }
  paintedHue=h;
}
function refreshPicker(){
  const {h,x,y}=draft;
  drawPicker(h);
  const color=pickerInk(draft);
  previewInk($('pickerSample'),color);
  $('picker').style.setProperty('--hue',hsvHex(h,maxSaturation(h),1));
  $('chosenColor').style.backgroundColor=color;
  $('colorValue').textContent=color.toUpperCase();
  $('hue').value=h;
  const cursor=$('sv').querySelector('i');
  cursor.style.left=x*100+'%';cursor.style.top=y*100+'%';
}
function openPicker(index){
  cancelContact();clearSwatchHold();
  draft={index,...pickerPosition(appearance(state).colors[index])};
  refreshPicker();render();
}
function closePicker(accept){
  if(!draft)return;
  const {index}=draft;
  if(accept){const style=appearance(state);style.colors[index]=pickerInk(draft);style.ink=index}
  draft=null;svPointer=null;
  render();
  $('swatches').children[index].focus({preventScroll:true});
}
for(let index=0;index<=rainbowIndex;index++){
  const b=document.createElement('button');
  const rainbow=index===rainbowIndex;
  if(rainbow){
    b.className='rainbow';b.setAttribute('aria-label','彩虹循环');
  }else{
    b.addEventListener('pointerdown',e=>{
      clearSwatchHold();
      if(!e.isPrimary||e.button!==0)return;
      b.setPointerCapture(e.pointerId);
      swatchHold={id:e.pointerId,x:e.clientX,y:e.clientY,timer:setTimeout(()=>openPicker(index),holdMs)};
    });
    b.addEventListener('pointermove',e=>{
      const p=swatchHold;
      if(p&&p.id===e.pointerId&&Math.hypot(e.clientX-p.x,e.clientY-p.y)>10)clearSwatchHold();
    });
    b.addEventListener('pointerup',e=>{
      if(!swatchHold||swatchHold.id!==e.pointerId)return;
      clearSwatchHold();selectInk(index);
    });
    for(const event of ['pointercancel','lostpointercapture'])b.addEventListener(event,clearSwatchHold);
    b.addEventListener('contextmenu',e=>e.preventDefault());
    b.onkeydown=e=>{
      if(e.key==='Enter'&&e.shiftKey){e.preventDefault();openPicker(index);$('sv').focus({preventScroll:true})}
    };
  }
  b.onclick=e=>{if(!draft&&(rainbow||e.detail===0))selectInk(index)};
  $('swatches').append(b);
}
const sv=$('sv');
function pickAt(e){
  if(!draft||e.pointerId!==svPointer)return;
  const rect=sv.getBoundingClientRect();
  draft.x=Math.min(1,Math.max(0,(e.clientX-rect.left)/rect.width));
  draft.y=Math.min(1,Math.max(0,(e.clientY-rect.top)/rect.height));
  refreshPicker();
}
sv.onpointerdown=e=>{
  if(!e.isPrimary||e.button!==0)return;
  svPointer=e.pointerId;sv.setPointerCapture(svPointer);pickAt(e);
};
sv.onpointermove=pickAt;
sv.onpointerup=e=>{pickAt(e);svPointer=null};
sv.onpointercancel=()=>{svPointer=null};
sv.onkeydown=e=>{
  const offset={ArrowRight:[1,0],ArrowLeft:[-1,0],ArrowUp:[0,-1],ArrowDown:[0,1]}[e.key];
  if(!offset||!draft)return;
  e.preventDefault();
  draft.x=clamp(draft.x*100+offset[0],100)/100;
  draft.y=clamp(draft.y*100+offset[1],100)/100;
  refreshPicker();
};
$('hue').oninput=e=>{draft.h=Number(e.target.value);refreshPicker()};
$('cancelColor').onclick=()=>closePicker(false);
$('acceptColor').onclick=()=>closePicker(true);
$('fontScale').oninput=e=>{appearance(state).size=Number(e.target.value);render()};
$('done').onclick=()=>toggleEditor(false);
function beginDemo(){
  demo={saved:state,paused:false,frame:0,elapsed:0};
  state={...state,styles:structuredClone(state.styles),gear:'D',speed:0};
}
function endDemo(){
  if(!demo)return;
  cancelAnimationFrame(demo.frame);
  // Brightness is global. Keep the rest of the demo separate from the original face.
  state={...demo.saved,brightness:state.brightness};demo=null;
}
function demoFrame(t){
  const v=Math.round(60-60*Math.cos((t-demo.start)/4600));
  demo.frame=requestAnimationFrame(demoFrame);
  if(v!==state.speed){state.speed=v;render()}
}
function syncDemo(){
  const running=demo&&!demo.paused&&!panel.hidden;
  if(running&&!demo.frame){
    demo.start=performance.now()-demo.elapsed;
    demo.frame=requestAnimationFrame(demoFrame);
  }else if(!running&&demo?.frame){
    demo.elapsed=performance.now()-demo.start;
    cancelAnimationFrame(demo.frame);demo.frame=0;
  }
  $('demoBadge').hidden=!demo||panel.hidden;
  const button=$('play'),label=!demo?'演示':demo.paused?'继续':'暂停';
  if(button.dataset.label!==label){
    button.dataset.label=label;
    button.setAttribute('aria-pressed',!!demo&&!demo.paused);
    button.innerHTML='<span>'+(!demo||demo.paused?'▶':'Ⅱ')+'</span> '+label;
  }
}
function changeSpeed(v){
  if(settingsPage)leaveSettings();
  endDemo();state.gear='D';state.speed=clamp(v,260);render();
}
document.querySelectorAll('[data-gear]').forEach(b=>b.onclick=()=>{
  if(settingsPage)leaveSettings();
  endDemo();
  state.gear=b.dataset.gear||null;
  toggleEditor(false);
});
$('range').oninput=e=>changeSpeed(e.target.valueAsNumber);
for(const id of ['speed','km','soc']){
  const b=$(id);
  b.addEventListener('focus',()=>{if(id==='speed'&&demo){demo.paused=true;syncDemo()}b.select()});
  b.oninput=()=>{
    if(!Number.isFinite(b.valueAsNumber))return;
    if(id==='speed')changeSpeed(b.valueAsNumber);
    else{state[id]=clamp(b.valueAsNumber,+b.max);render()}
    if(b.valueAsNumber!==state[id])b.value=state[id];
  };
  b.onblur=()=>{b.value=state[id]};
  b.onkeydown=e=>{if(e.key==='Enter')b.blur()};
}
document.querySelectorAll('[data-speed]').forEach(b=>b.onclick=()=>changeSpeed(+b.dataset.speed));
$('play').onclick=()=>{
  if(demo)demo.paused=!demo.paused;
  else beginDemo();
  closeSettings();
};
function focusMode(){
  const focused=document.body.classList.toggle('focus');
  $('focus').setAttribute('aria-pressed',focused);
  $('focus').querySelector('span').textContent=focused?'退出预览':'只看表盘';
}
$('focus').onclick=focusMode;
$('reset').onclick=()=>{
  endDemo();linkedTail='';selectIdle(0);state=defaultDial();powerOn();
  resetAmbient();clearTimeout(lightTimer);meter.classList.remove('show');displayBrightness(state.brightness);
  message('已重置');
};
window.addEventListener('keydown',e=>{
  if(phone.open)return;
  if(e.key==='Escape'){
    if(settingsPage)previousPage();
    else if(draft)closePicker(false);
    else if(editing)toggleEditor(false);
    else if(document.body.classList.contains('focus'))focusMode();
    return;
  }
  if(e.target.matches('input,select')||e.target.closest('#sv')||e.metaKey||e.ctrlKey||e.altKey)return;
  if(e.key==='ArrowUp'||e.key==='ArrowDown'){
    e.preventDefault();cancelContact();
    state.brightness=Math.min(100,Math.max(1,Math.round(state.brightness)+(e.key==='ArrowUp'?1:-1)));
    displayBrightness(state.brightness,true);finishBrightness();
    return;
  }
  if(e.repeat)return;
  if(e.key.toLowerCase()==='p'){$('power').click();return}
  if(draft||settingsPage)return;
  if(e.key.toLowerCase()==='b')boot();
  else if(e.key.toLowerCase()==='c')toggleEditor(!editing);
  else if(!editing&&e.key==='ArrowLeft')switchFace(-1);
  else if(!editing&&e.key==='ArrowRight')switchFace(1);
  else if(e.target===panel&&['Enter',' '].includes(e.key)){e.preventDefault();perform('toggle')}
});
displayBrightness(state.brightness);
render();
prepareHousing().catch(()=>message('外壳素材未载入'));
