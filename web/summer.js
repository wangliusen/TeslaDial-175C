// Summer R5, rendered from its original paths. No scene, clock or animation loop.
const summerArt=(()=>{
  const digits=roundPaths.map(d=>new Path2D(d));
  const plate=document.createElement('canvas');
  plate.width=plate.height=466;
  const base=plate.getContext('2d',{alpha:false});
  const {needleInner,needleOuter}=summerRim;
  const ticks=new Path2D();
  base.strokeStyle=summerSpec.scale;base.lineWidth=1.7;
  for(let i=0;i<summerSpec.ticks;i++){
    const angle=(i*2/(summerSpec.ticks-1)-1)*104*Math.PI/180;
    const x=Math.sin(angle),y=-Math.cos(angle);
    ticks.moveTo(233+x*183,233+y*183);ticks.lineTo(233+x*201,233+y*201);
  }
  // Bake the lower glow into the plate only when its color changes. The needle
  // and digits can then update without recomputing any of the light map.
  const light=Uint8Array.from(atob(summerLight),c=>c.charCodeAt(0));
  const image=base.createImageData(466,233),pixels=new Uint32Array(image.data.buffer);
  let plateColor='';
  function updatePlate(color){
    if(color===plateColor)return;
    const palette=new Uint32Array(summerGlowPalette(color).buffer);
    for(let i=0;i<pixels.length;i++)pixels[i]=palette[light[i]];
    base.clearRect(0,0,466,233);
    base.putImageData(image,0,233);
    base.stroke(ticks);
    plateColor=color;
  }
  function previewGlow(canvas,color){
    updatePlate(color);
    const ctx=canvas.getContext('2d');
    ctx.imageSmoothingQuality='high';
    ctx.drawImage(plate,0,286,466,180,0,0,canvas.width,canvas.height);
  }

  const header=document.createElement('canvas');
  header.width=466;header.height=128;
  const ink=header.getContext('2d');
  let lastHeader='';
  // Numerals and % use the speed paths. The unit has a smaller x-height.
  function charge(ctx,text,cx,cy,sample=false){
    const percent=text.endsWith('%'),height=sample?16:24,unit=sample?18:24;
    const codes=Array.from(text.replace(' km',''),c=>c==='%'?11:Number(c));
    const widths=codes.map(c=>c===1?119:c===11?231:250);
    const span=widths.reduce((a,b)=>a+b)+34*(codes.length-1);
    const sx=Math.min(height/320,(sample?68:88)/span);
    const offset=percent?0:(sample?16:22);
    ctx.save();
    ctx.translate(cx-offset-span*sx/2,cy-height/2);
    ctx.scale(sx,height/320);
    codes.forEach((code,i)=>{
      ctx.fill(digits[code],'evenodd');ctx.translate(widths[i]+34,0);
    });
    ctx.restore();
    if(!percent)label({text:'km',source:unit,size:unit,cy:cy+(sample?1:3),
        cx:cx+Math.floor((Math.round(span*sx)+(sample?5:7))/2),gap:0},ctx);
  }
  function sampleEnergy(canvas,text,color){
    const ctx=canvas.getContext('2d');
    canvas.setAttribute('aria-label',text);
    ctx.clearRect(0,0,112,20);
    charge(ctx,text,56,10,true);
    ctx.globalCompositeOperation='source-atop';ctx.fillStyle=color;ctx.fillRect(0,0,112,20);
    ctx.globalCompositeOperation='source-over';
  }
  function updateHeader(energy,parked,color){
    const key=energy.text+parked+color;
    if(key===lastHeader)return;
    ink.clearRect(0,0,466,128);
    charge(ink,energy.text,233,energy.cy);
    ink.globalCompositeOperation='source-atop';
    ink.fillStyle=color;ink.fillRect(0,0,466,128);
    ink.globalCompositeOperation='source-over';
    if(!parked){
      label({text:'D',source:18,size:18,cy:99,cx:310,gap:0},ink);
      ink.globalCompositeOperation='source-atop';
      ink.fillStyle='#fff';ink.fillRect(301,0,22,128);
      ink.globalCompositeOperation='source-over';
    }
    lastHeader=key;
  }
  function drawNumbers(ctx,main){
    ctx.fillStyle='#fff';
    for(const d of summerDigits(main)){
      ctx.save();ctx.translate(d.x,d.y);ctx.scale(d.sx,d.sy);
      ctx.fill(digits[d.code],'evenodd');ctx.restore();
    }
  }
  function sample(element,main){
    let canvas=element.querySelector('canvas');
    if(!canvas){
      canvas=document.createElement('canvas');
      canvas.width=330;canvas.height=256;
      element.replaceChildren(canvas);
    }
    canvas.setAttribute('aria-label',main.text);
    const ctx=canvas.getContext('2d');
    ctx.clearRect(0,0,330,256);
    ctx.save();ctx.translate(-68,128-main.cy);
    drawNumbers(ctx,main);ctx.restore();
  }
  function draw(ctx,state,main,color){
    updatePlate(color);
    ctx.drawImage(plate,0,0);
    const angle=summerNeedle(state);
    if(angle!==null){
      ctx.save();ctx.translate(233,233);ctx.rotate(angle);
      ctx.beginPath();ctx.moveTo(0,-needleOuter);ctx.lineTo(0,-needleInner);
      ctx.strokeStyle='#fff';ctx.lineWidth=2.6;ctx.stroke();ctx.restore();
    }
    updateHeader(energyLabel(state),state.gear==='P',color);
    ctx.drawImage(header,0,0);
    drawNumbers(ctx,main);
  }
  return {draw,sample,sampleEnergy,previewGlow};
})();
