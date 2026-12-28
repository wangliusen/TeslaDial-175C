// Exact 9 x 15 LED masks from main/matrix_face.hpp. No orientation sensor.
const matrixArt=(()=>{
  const glyphs=[
    [124,254,455,387,387,387,387,387,387,387,387,387,455,254,124],
    [24,56,120,248,216,24,24,24,24,24,24,24,24,255,255],
    [124,254,455,387,3,7,30,60,120,224,448,384,384,511,511],
    [254,511,7,3,3,7,126,124,14,7,3,3,7,511,254],
    [12,28,60,60,108,108,204,396,396,511,511,12,12,12,12],
    [511,511,384,384,384,384,508,510,7,3,3,3,391,254,124],
    [124,254,455,387,384,384,508,510,391,387,387,387,455,254,124],
    [511,511,3,7,6,14,12,28,24,56,48,48,48,48,48],
    [124,254,455,387,387,455,254,254,455,387,387,387,455,254,124],
    [124,254,455,387,387,387,455,255,127,3,3,387,455,254,124],
    [0,0,0,0,0,0,254,254,0,0,0,0,0,0,0],
    [508,510,391,387,387,387,391,510,508,384,384,384,384,384,384]
  ];
  const labels=document.createElement('canvas');
  labels.width=labels.height=466;
  const ink=labels.getContext('2d');
  const ticks=Array.from({length:73},(_,i)=>{
    const angle=(i*3.5-126)*Math.PI/180,dx=Math.sin(angle),dy=-Math.cos(angle);
    const x=232.5+dx*211,y=232.5+dy*211;
    return {x,y,dx,dy};
  });
  // The native font atlas is the same alpha mask as the one on the dial.
  function colorLabels(color,top,height){
    ink.save();ink.beginPath();ink.rect(0,top,466,height);ink.clip();
    ink.globalCompositeOperation='source-in';
    ink.fillStyle=color;ink.fillRect(0,top,466,height);
    ink.restore();
  }
  function digits(ctx,text,scale,cx,cy,sample){
    const triple=text.length===3;
    const step=Math.round((sample?(triple?4:5):(triple?9:12))*scale);
    const dy=triple&&!sample?Math.round(10*scale):step;
    const x0=cx-Math.floor((10*text.length-1)*step/2)+step/2;
    const y0=cy-Math.floor((14*dy+step)/2)+step/2;
    const radius=.405*step;
    const paths=[new Path2D(),new Path2D(),new Path2D()];
    for(let n=0;n<text.length;n++){
      const glyph=glyphs[text[n]==='P'?11:Number(text[n])],on=n===text.length-1?2:1;
      for(let row=0;row<15;row++)for(let col=0;col<9;col++){
        const dot=paths[glyph[row]&(256>>col)?on:0];
        const x=x0+(10*n+col)*step,y=y0+row*dy;
        dot.moveTo(x+radius,y);dot.arc(x,y,radius,0,2*Math.PI);
      }
    }
    ['#071513','#66c7ac','#f7ffff'].forEach((c,i)=>{ctx.fillStyle=c;ctx.fill(paths[i])});
  }
  function draw(ctx,s,main,color){
    ctx.save();
    ctx.fillStyle='#000';ctx.fillRect(0,0,466,466);
    ink.clearRect(0,0,466,466);
    ctx.lineWidth=8;ctx.lineCap='round';
    const level=s.gear==='P'?-1:Math.floor(s.speed*3/10);
    ticks.forEach(({x,y,dx,dy},i)=>{
      const k=i%12;
      if(k===0){
        label({text:String(i/12*40),size:18,source:18,cx:Math.round(x),cy:Math.round(y),gap:0},ink);
      }else if(k!==1&&k!==11){
        ctx.strokeStyle=i<=level?color:'#28796d';
        ctx.beginPath();ctx.moveTo(x+.5-5*dx,y+.5-5*dy);
        ctx.lineTo(x+.5+5*dx,y+.5+5*dy);ctx.stroke();
      }
    });
    colorLabels('#f5f8fa',0,466);
    label(energyLabel(s),ink);
    colorLabels(s.soc<15?'#ffbd61':'#f5f8fa',342,64);
    ctx.drawImage(labels,0,0);
    digits(ctx,main.text,appearance(s).size/100,233,220,false);
    ctx.restore();
  }
  function sample(node,main,s){
    const c=node.querySelector('canvas')||document.createElement('canvas');
    c.width=124;c.height=78;
    digits(c.getContext('2d'),main.text,appearance(s).size/100,62,39,true);
    if(!c.parentNode)node.replaceChildren(c);
  }
  return {draw,sample};
})();
