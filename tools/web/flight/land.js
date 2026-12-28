export function random(seed) {
  return () => {
    seed = Math.imul(1664525, seed) + 1013904223 | 0;
    return (seed >>> 0) / 4294967296;
  };
}

// A distant hedgerow. The camera only catches the ground low in two passes.
export function* landscape(shot, bounds) {
  const rand = random(3209 + shot);
  const c = document.createElement('canvas');
  const w = c.width = bounds[2], h = c.height = 512, horizon = 141;
  // Keep the buffer on the CPU until the whole strip is ready for upload.
  const g = c.getContext('2d',{willReadFrequently:true});
  if (shot === 1) {
    const field = g.createImageData(w,h-horizon);
    const furrows = Float32Array.from({length:4096}, () => rand()-.5);
    for(let y=0;y<field.height;y++){
      const row = 10*rand()-5 + 6*Math.sin(y*.19) - 7*Math.cos(y*.11);
      for(let x=0;x<w;x++){
        const i = (y*w+x)*4;
        const vx = (x-468)/(y+27);
        const line = furrows[(Math.floor(vx*113)+16384)%4096];
        const shade = Math.min(1,y/140);
        const value = row + (rand()-.5)*(15+73*shade)+25*line*shade
          + Math.sin(vx*49)*shade*6 + (x-720)*.006 - shade*17;
        field.data[i]=121+value;
        field.data[i+1]=85+value*.83;
        field.data[i+2]=58+value*.68;
        field.data[i+3]=255;
      }
      if(y%48===47)yield;
    }
    g.putImageData(field,0,horizon);
    for(let i=0;i<6300;i++){
      const x=rand()*w, y=rand()*185;
      g.lineWidth=.55;
      g.strokeStyle=rand()<.5?'#261c1950':'#f3d99650';
      g.beginPath();g.moveTo(x,y+horizon);
      g.lineTo(x-(x-468)*.002,y+horizon-rand()*3);
      g.stroke();
    }
  } else {
    g.fillStyle='#444237';g.fillRect(0,horizon,w,h-horizon);
  }
  g.translate(-bounds[0],horizon);
  function tree(x,y,height,width,shade) {
    const base=shot===1?[45,41,37]:[25,32,34];
    g.strokeStyle=shot===1?'#322922':'#111a22';
    g.lineWidth=Math.max(.7,height*.036);
    const top=x+height*(rand()-.5)*.19;
    g.beginPath();g.moveTo(x,y+2);g.lineTo(top,y-height*.86);g.stroke();
    const groups = 6+Math.floor(height*.38);
    for(let i=0;i<groups;i++) {
      const t=rand(), branch=(rand()-.5)*2;
      const bx=top+branch*height*width*(.58+.42*Math.sin(t*3.14));
      const by=y-height*(.39+.51*t);
      const radius=height*(.046+.12*rand());
      g.lineWidth=.3+height*.009;
      g.beginPath();g.moveTo(x,y-height*(.18+t*.5));g.lineTo(bx,by);g.stroke();
      const grey=shade+rand()*18-8;
      g.fillStyle='rgb('+base.map(k=>k+grey).join(',')+')';
      for(let k=0;k<23;k++){
        const a=rand()*6.283,d=radius*rand()*1.28;
        const s=.45+rand()*radius*.7;
        g.fillRect(bx+d*Math.cos(a)-s/2,by+d*Math.sin(a)-s/2,s,s*1.24);
      }
    }
  }
  let count=0;
  for(let x=bounds[0];x<bounds[0]+w;x+=1.3+rand()*3){
    const height=shot===1?4+rand()*6:6+rand()*9;
    tree(x,1-1.6*Math.sin(.036*x),height,.49,rand()*13);
    if(++count%32===0)yield;
  }
  if(shot===1){
    for(const x of [125,389,463,622,773,912,1430]){
      g.fillStyle='#342d28';g.fillRect(x,-18,.9,19);g.fillRect(x-2,-16,5,.9);
    }
    tree(296,0,21,.3,1);tree(367,0,28,.38,6);
    for(let x=975;x<1440;x+=7){
      tree(x,3,22+rand()*39,.45,rand()*5);
      if(++count%10===0)yield;
    }
  } else {
    for(let x=-990;x<2800;x+=9){
      if(Math.sin(x*.006)+Math.sin(.016*x)>.58 || (x>1370 && x<2380))tree(x,3,17+rand()*19,.4,rand()*8);
      if(++count%18===0)yield;
    }
    for(const [x,h] of [[221,75],[425,55],[590,68],[695,50],[882,89],[1133,47],[1513,60],[1820,71],[2210,60],[2370,43]]){
      tree(x,1,h,.18,0); tree(x+12,4,h*.73,.18,5);
    }
  }
  return c;
}
