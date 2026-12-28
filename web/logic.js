// Independent of the browser. Coordinates are logical pixels on the 466-pixel panel.
const faces=['基础表盘','夏日圆盘','点阵表盘'],summerFace=1,matrixFace=2;
const palettes=[
  [['浅紫','#b197ff'],['白色','#ffffff'],['冰蓝','#85d4ff'],['薄荷','#69edb4'],['琥珀','#ffcb72'],['珊瑚','#ff8c81']],
  [['日落橙','#ff7809'],['月光白','#efeff3'],['冰川蓝','#168eff'],['薄荷绿','#1ce7a2'],['玫瑰粉','#ff539f'],['紫罗兰','#aa65ff']],
  [['柠檬黄','#ffef21'],['月光白','#f5f8fa'],['薄荷青','#66c7ac'],['冰蓝','#85d4ff'],['日落橙','#ff7809'],['玫瑰粉','#ff539f']]
];
const rainbowIndex=palettes[0].length,cycleMs=12000;
const appearance=s=>s.styles[s.face];
const cyclesInk=s=>s.face===0&&appearance(s).ink===rainbowIndex;
// null = powered, waiting for a vehicle signal. Keep the simulator's next speed separate.
const defaultDial=(gear=null)=>({gear,speed:68,km:318,soc:76,percent:false,hud:false,face:0,brightness:100,
  styles:palettes.map((palette,i)=>({ink:i===0?1:0,colors:palette.map(([,hex])=>hex),size:100}))});
function screenView(state,editing,settingsPage){
  if(settingsPage)return 'settings';
  if(editing)return 'editor';
  return hasReading(state)?'dial':'standby';
}
const clamp=(n,max)=>Math.max(0,Math.min(max,Math.round(n)));
const energyText=s=>s.percent?s.soc+'%':s.km+' km';
const nextIndex=(index,delta,count=faces.length)=>(index+delta+count)%count;
const standbyNames=['光环','双轨','螺旋'];
const hasReading=s=>s.gear==='P'||(s.gear!==null&&Number.isFinite(s.speed)&&s.speed>=0&&s.speed<=999);
function sceneId(s,view,clip,menu,editingColor,demo){
  if(view==='standby')return 'idle/'+clip+'/'+s.hud;
  if(view==='dial')return ['dial',s.face,s.gear==='P',s.percent,s.hud,demo].join('/');
  if(view==='editor')return editingColor?'picker':'editor';
  return 'settings/'+menu;
}
function stepDisplay(state,clip,dir){
  if(!hasReading(state))return nextIndex(clip,dir,standbyNames.length);
  state.face=nextIndex(state.face,dir);
  return clip;
}
const holdMs=700,bootMs=320;
// Same character groups as the 1.75C on-screen keyboard. The phone form
// normalizes the text first. A valid format alone never initiates pairing.
const vinKeys=['1234567890','ABCDEFGHJKLM','NPRSTUVWXYZ'];
const sampleVin='5YJS0000000123456';
const cleanVin=value=>value.normalize('NFKC').replace(/[\s-]+/g,'').toUpperCase();
const validVin=value=>/^[A-HJ-NPR-Z0-9]{17}$/.test(value);
const phoneWindowMs=120000,searchMs=850,cardStartMs=1750,cardWindowMs=28000,verifyMs=950;
const secondsLeft=(until,now)=>Math.max(0,Math.ceil((until-now)/1000));
function pairingStage(elapsed){
  if(elapsed<searchMs)return 'search';
  if(elapsed<cardStartMs)return 'connect';
  if(elapsed<cardStartMs+cardWindowMs)return 'card';
  return 'timeout';
}
// The physical Y axis doesn't change when the displayed image is mirrored.
const dragThreshold=24,brightnessTravel=320;
function brightnessAt(start,dy){
  const travel=Math.max(0,Math.abs(dy)-dragThreshold);
  return Math.min(100,Math.max(1,start-Math.sign(dy)*travel*99/brightnessTravel));
}
function contact(p,x,y){
  p.dx=x-p.x;p.dy=y-p.y;
  const dx=Math.abs(p.dx),dy=Math.abs(p.dy);
  p.span=Math.max(p.span??0,dx,dy);
  if(!p.axis&&p.span>dragThreshold){
    if(dy>=2*dx)p.axis='brightness';
    else if(dx>=2*dy)p.axis='horizontal';
  }
  if(p.axis!=='brightness'&&dy>72)p.aborted=true;
}
function interpret(p,hud,face=0){
  if(p.aborted||p.held)return 'skip';
  if(p.axis==='brightness')return 'brightness';
  const dx=Math.abs(p.dx),dy=Math.abs(p.dy);
  if(dx>=64&&dx>=dy*2)return p.dx<0?'next':'prev';
  if(p.span>dragThreshold)return 'skip';
  const y=hud?465-p.y:p.y;
  if(face===matrixFace)return Math.abs(y-374)<=37&&Math.abs(p.x-233)<=108?'toggle':'skip';
  if(face===summerFace)return Math.abs(y-94)<=42&&Math.abs(p.x-233)<=112?'toggle':'skip';
  return y>=313&&y<=437&&Math.abs(p.x-233)<=156?'toggle':'skip';
}
function bootEvent(first,time){
  const double=first!==null&&time-first>=0&&time-first<=bootMs;
  return {toggle:double,first:double?null:time};
}
function speedLabel(s){
  if(!hasReading(s))return null;
  const scale=appearance(s).size/100;
  if(s.face===summerFace){
    const text=s.gear==='P'?'P':String(s.speed);
    const triple=text.length===3;
    // Leave clearance below the square corner of a leading 2 at full scale.
    const factor=scale*(text.length===2 ? .96 : 1);
    return {text,size:Math.round((triple?summerSpec.triple:summerSpec.height)*factor),
      step:summerSpec.stagger*factor*(triple ? .39 : 1),cy:text==='P'?253:260};
  }
  const size=Math.round(232*scale);
  if(s.gear==='P')return {text:'P',size,source:160,gap:0,cy:210};
  return {text:String(s.speed),size,source:232,gap:s.speed>=100?-6:8,cy:210};
}
function energyLabel(s){
  if(!hasReading(s))return null;
  if(s.face===matrixFace)return {text:energyText(s),size:40,source:40,cy:374,gap:0};
  if(s.face===summerFace)return {text:energyText(s),size:24,gap:34,cy:94};
  return {text:energyText(s),size:26,source:52,gap:0,cy:366};
}
// Keep the Summer offsets but replace the overlapping 3D type with separated flat outlines.
function summerDigits({text,size,step,cy}){
  const widths=Array.from(text,c=>c==='1'?119:250);
  const gap=15,span=widths.reduce((a,b)=>a+b)+gap*(text.length-1);
  // The square lower-left corner of 2 needs more clearance than the rounded
  // numerals when the brightest part of a pale halo is behind it.
  const widthLimit=text.length===2?(text[0]==='2'?276:300):313;
  const sx=Math.min(size/320,widthLimit/span);
  let x=233-span*sx/2;
  return widths.map((width,i)=>{
    const digit={code:text[i]==='P'?10:Number(text[i]),x,y:cy-size/2+((text.length-1)/2-i)*step,
      width:width*sx,sx,sy:size/320};
    x+=(width+gap)*sx;
    return digit;
  });
}
const summerRim={needleInner:181,needleOuter:220};
// R5 black-base palette from motion_face.hpp, with 8-bit channels for the browser.
function summerGlowPalette(hex){
  const accent=hex.slice(1).match(/../g).map(x=>parseInt(x,16));
  const edge=accent[2]>accent[0]?[57,111,255]:[255,60,22];
  const snow=[245,248,250],rgba=new Uint8ClampedArray(256*4);
  const mix=(a,b,t)=>a+(b-a)*t;
  for(let i=0;i<256;i++){
    // 0..63 are the old neutral bezel. Subtract the 32-level side spill as on R5.
    const level=Math.max(0,Math.floor((i-64-32)*191/159));
    const k=Math.round(level*summerSpec.glow/100);
    rgba[i*4+3]=255;
    if(k<22)continue;
    for(let c=0;c<3;c++){
      const a=accent[c],shoulder=mix(a,edge[c],6/32),lip=mix(a,snow[c],8/32);
      if(k<114)rgba[i*4+c]=a*((k-22)/92)**2;
      else if(k<151)rgba[i*4+c]=mix(a,shoulder,(k-114)/37);
      else if(k<173)rgba[i*4+c]=mix(shoulder,lip,(k-151)/22);
      else rgba[i*4+c]=mix(lip,snow[c],(k-173)/18);
    }
  }
  return rgba;
}
function summerNeedle(s){
  if(s.gear===null||s.gear==='P')return null;
  return (Math.min(s.speed,summerSpec.maxSpeed)*2/summerSpec.maxSpeed-1)*104*Math.PI/180;
}
function speedAccent(speed){
  const stops=summerSpec.colors;
  for(let i=1;i<stops.length;i++){
    const a=stops[i-1],b=stops[i];
    if(speed>b.speed)continue;
    const t=(speed-a.speed)/(b.speed-a.speed);
    return '#'+[1,3,5].map(offset=>{
      const x=parseInt(a.color.slice(offset,offset+2),16),y=parseInt(b.color.slice(offset,offset+2),16);
      return Math.round(x+(y-x)*t).toString(16).padStart(2,'0');
    }).join('');
  }
  return stops[stops.length-1].color;
}
// Hue in degrees, saturation and value in [0, 1].
function hsvHex(h,s,v){
  const c=v*s,sector=((h%360)+360)%360/60,x=c*(1-Math.abs(sector%2-1));
  const rgb=[[c,x,0],[x,c,0],[0,c,x],[0,x,c],[x,0,c],[c,0,x]][Math.floor(sector)];
  return '#'+rgb.map(a=>clamp((a+v-c)*255,255).toString(16).padStart(2,'0')).join('');
}
function hexHsv(hex){
  const [r,g,b]=hex.slice(1).match(/../g).map(n=>parseInt(n,16)/255);
  const v=Math.max(r,g,b),c=v-Math.min(r,g,b);
  const h=c===0?0:v===r?(g-b)/c:v===g?2+(b-r)/c:4+(r-g)/c;
  return {h:(h*60+360)%360,s:v?c/v:0,v};
}

// Map the whole picker onto usable inks. Test the final 8-bit sRGB values,
// including rounding at the boundary. A single HSV value would leave blues dark.
const minLuminance=.19;
const linearRGB=Array.from({length:256},(_,i)=>{
  const c=i/255;
  return c<=.04045?c/12.92:((c+.055)/1.055)**2.4;
});
function luminance(hex){
  const rgb=parseInt(hex.slice(1),16);
  return .2126*linearRGB[rgb>>16]+.7152*linearRGB[(rgb>>8)&255]+.0722*linearRGB[rgb&255];
}
// At full value, reduce saturation only if the chosen hue is still too dark.
function maxSaturation(h){
  if(luminance(hsvHex(h,1,1))>=minLuminance)return 1;
  let lo=0,hi=255;
  while(lo+1<hi){
    const mid=(lo+hi)>>1;
    if(luminance(hsvHex(h,mid/255,1))>=minLuminance)lo=mid;
    else hi=mid;
  }
  return lo/255;
}
function minValue(h,s){
  let lo=0,hi=255;
  while(lo+1<hi){
    const mid=(lo+hi)>>1;
    if(luminance(hsvHex(h,s,mid/255))>=minLuminance)hi=mid;
    else lo=mid;
  }
  return hi/255;
}
function readableInk(hex){
  if(luminance(hex)>=minLuminance)return hex;
  const {h,s}=hexHsv(hex);
  const sat=Math.min(maxSaturation(h),s);
  return hsvHex(h,sat,minValue(h,sat));
}
function pickerPosition(hex){
  const {h,s,v}=hexHsv(readableInk(hex));
  const low=minValue(h,s);
  return {h,x:Math.min(1,s/maxSaturation(h)),y:low===1?0:Math.min(1,(1-v)/(1-low))};
}
function pickerInk({h,x,y}){
  const s=x*maxSaturation(h),low=minValue(h,s);
  return hsvHex(h,s,low+(1-y)*(1-low));
}
function dialColor(s,elapsed){
  const style=appearance(s);
  if(style.ink!==rainbowIndex)return readableInk(style.colors[style.ink]);
  const ink=s.face!==0?speedAccent(s.gear==='P'?0:s.speed):hsvHex(360*(elapsed%cycleMs)/cycleMs,.68,1);
  return readableInk(ink);
}

// Each preset is one steady reading at the lanyard opening. See main/ambient.hpp.
const lightCurve=[[0,8],[1,9],[5,13],[15,20],[30,28],[70,38],[170,53],[500,72],[1200,88],[3000,100]];
function lightBase(lux){
  if(lux<0)return 0;
  for(let i=1;i<lightCurve.length;i++){
    const [x,y]=lightCurve[i], [left,level]=lightCurve[i-1];
    if(lux<=x)return level+Math.round((y-level)*(lux-left)/(x-left));
  }
  return 100;
}
function lightTarget(point,reference,manual){
  if(!point)return manual;
  if(!reference)return point;
  if(point===reference)return manual;
  const up=point>reference,width=up?100-reference:reference-1;
  const delta=Math.round(Math.abs(point-reference)*(up?100-manual:manual-1)/width);
  return manual+(up?delta:-delta);
}
