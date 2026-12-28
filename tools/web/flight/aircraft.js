// Model axes are span, nose, up. Screen coordinates are right, down, toward camera.
// Project and depth-sort the small meshes locally, then downsample for subpixel edges.
function mesh(type) {
  const faces=[];
  function face(points,shade=0,alpha=1) {faces.push({points,shade,alpha})}
  function panel(outline,depth,z=0,shade=0) {
    const top=outline.map(([x,y])=>[x,y,z+depth]);
    const bottom=outline.map(([x,y])=>[x,y,z-depth]);
    face(top,shade+7);face(bottom,shade);
    for(let i=0;i<outline.length;i++) {
      const next=(i+1)%outline.length;
      face([top[i],bottom[i],bottom[next],top[next]],shade-3);
    }
  }
  function body(length,width,height) {
    let last;
    for(let j=0;j<=7;j++){
      const a=Math.PI*j/7;
      const ring=Array.from({length:8},(_,k)=>{
        const b=2*Math.PI*k/8;
        return [width*Math.sin(a)*Math.cos(b),length*Math.cos(a),height*Math.sin(a)*Math.sin(b)];
      });
      if(last)for(let k=0;k<8;k++){
        const n=(k+1)%8;
        face([last[k],last[n],ring[n],ring[k]],k<3?10:1);
      }
      last=ring;
    }
  }
  if(type===0){
    body(.275,.034,.039);
    // At this distance the blades merge into a steady translucent disk.
    face(Array.from({length:20},(_,i)=>[.137*Math.cos(i*.314),.285,.137*Math.sin(i*.314)]),0,.13);
    panel([[-.046,.125],[.046,.125],[.012,-.416],[-.012,-.416]],.017);
    for(const s of [-1,1]){
      panel([[0,.15],[s*.451,.135],[s*.50,.105],[s*.49,-.007],[0,-.038]],.014,.016,2);
      panel([[0,-.30],[s*.172,-.34],[s*.149,-.414],[0,-.422]],.008);
      face([[s*.009,-.205,0],[s*.009,-.339,.124],[s*.009,-.407,.121],[s*.009,-.415,0]]);
    }
  } else if(type===1) {
    body(.187,.092,.079);
    for(const x of [-1,1])for(const y of [-1,1]){
      const a=x*.342,b=y*.339;
      panel([[x*.012,y*.061],[a-x*.02,b+y*.018],[a+x*.02,b-y*.018],[x*.078,0]],.022);
      panel([[a-.039,b-.035],[a+.039,b-.035],[a+.039,b+.035],[a-.039,b+.035]],.04,.024);
      face(Array.from({length:20},(_,i)=>[a+.19*Math.cos(i*.314),b+.19*Math.sin(i*.314),.074]),0,.18);
    }
  } else {
    body(.188,.052,.045);
    for(const s of [-1,1]){
      panel([[0,.194],[s*.493,-.103],[s*.5,-.206],[s*.125,-.099],[0,-.127]],.013,0,5);
      face([[s*.48,-.10,.01],[s*.49,-.163,.09],[s*.5,-.216,.066],[s*.5,-.206,0]]);
    }
  }
  return faces;
}
const models=[mesh(0),mesh(1),mesh(2)];

export function aircraft() {
  const canvas=document.createElement('canvas');
  canvas.width=canvas.height=144;
  const ctx=canvas.getContext('2d');
  return (pose)=>{
    ctx.clearRect(0,0,144,144);
    const {right,nose,up,shot,size}=pose;
    function project([x,y,z]) {
      const horizontal=x*right[0]+y*nose[0]+z*up[0];
      const vertical=x*right[1]+y*nose[1]+z*up[1];
      const depth=x*right[2]+y*nose[2]+z*up[2];
      const focal=100/(1-depth*.019);
      return [72+focal*horizontal,72+focal*vertical,depth];
    }
    const projected=models[shot].map(f=>{
      const points=f.points.map(project);
      return {...f,points,z:points.reduce((s,p)=>s+p[2],0)/points.length};
    });
    projected.sort((a,b)=>a.z-b.z);
    ctx.lineJoin='round';
    ctx.lineWidth=1.15;
    for(const f of projected){
      const brightness=Math.round(f.shade+Math.max(0,17-size)*4);
      ctx.beginPath();
      for(const v of f.points)ctx.lineTo(v[0],v[1]);
      ctx.closePath();
      ctx.fillStyle=ctx.strokeStyle='rgba('+(brightness+8)+','+(brightness+14)+','+(brightness+23)+','+f.alpha+')';
      ctx.fill();if(f.alpha===1)ctx.stroke();
    }
    return canvas;
  };
}
