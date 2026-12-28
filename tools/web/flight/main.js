import {bounds,vertex,sky,view} from './sky.js';
import {random,landscape} from './land.js';
import {flight} from './motion.js';
import {aircraft} from './aircraft.js';

const canvas=document.querySelector('#flight');
const reduce=matchMedia('(prefers-reduced-motion: reduce)');
const gl=canvas.getContext('webgl2',{alpha:false,antialias:false,depth:false,powerPreference:'low-power'});
const model=aircraft();
const scale=innerWidth<740 ? .60 : .88;
const shots=[];
const frameDuration=1000/30;

function program(fragment) {
  const id=gl.createProgram();
  for(const [type,source] of [[gl.VERTEX_SHADER,vertex],[gl.FRAGMENT_SHADER,fragment]]){
    const shader=gl.createShader(type);
    gl.shaderSource(shader,source);
    gl.compileShader(shader);
    if(!gl.getShaderParameter(shader,gl.COMPILE_STATUS))throw Error(gl.getShaderInfoLog(shader));
    gl.attachShader(id,shader);
    gl.deleteShader(shader);
  }
  gl.linkProgram(id);
  if(!gl.getProgramParameter(id,gl.LINK_STATUS))throw Error(gl.getProgramInfoLog(id));
  gl.useProgram(id);
  const vars={};
  for(let i=0;i<gl.getProgramParameter(id,gl.ACTIVE_UNIFORMS);i++){
    const name=gl.getActiveUniform(id,i).name;
    vars[name]=gl.getUniformLocation(id,name);
  }
  return {id,...vars};
}
function bind(unit,tex) {
  gl.activeTexture(gl.TEXTURE0+unit);
  gl.bindTexture(gl.TEXTURE_2D,tex);
}
function texture(unit,source) {
  const t=gl.createTexture();
  bind(unit,t);
  gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_S,gl.CLAMP_TO_EDGE);
  gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_WRAP_T,gl.CLAMP_TO_EDGE);
  gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.LINEAR);
  if(source)gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA,gl.RGBA,gl.UNSIGNED_BYTE,source);
  return t;
}

function finish(generator) {
  let step;
  do { step=generator.next() } while(!step.done);
  return step.value;
}

function renderer() {
  const generate=program(sky), camera=program(view);
  const plane=texture(2);
  gl.texParameteri(gl.TEXTURE_2D,gl.TEXTURE_MIN_FILTER,gl.LINEAR_MIPMAP_LINEAR);
  const volume=gl.createTexture(), buffer=gl.createFramebuffer();
  const field=new Uint8Array(96**3);
  const rand=random(81290);
  for(let i=0;i<field.length;i++)field[i]=rand()*256;
  gl.activeTexture(gl.TEXTURE3);
  gl.bindTexture(gl.TEXTURE_3D,volume);
  gl.texParameteri(gl.TEXTURE_3D,gl.TEXTURE_MIN_FILTER,gl.LINEAR);
  gl.texImage3D(gl.TEXTURE_3D,0,gl.R8,96,96,96,0,gl.RED,gl.UNSIGNED_BYTE,field);
  gl.uniform1i(camera.sky,0);gl.uniform1i(camera.land,1);gl.uniform1i(camera.aircraft,2);
  gl.useProgram(generate.id);
  gl.uniform1i(generate.randomField,3);
  function* bake(shot) {
    const rect=bounds[shot],w=Math.round(rect[2]*scale),h=Math.round(rect[3]*scale);
    const t=texture(0);
    gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA,w,h,0,gl.RGBA,gl.UNSIGNED_BYTE,null);
    // Generate the first sky immediately, then prepare the rest in strips.
    const strip=shot===0?h:36;
    for(let y=0;y<h;y+=strip){
      gl.bindFramebuffer(gl.FRAMEBUFFER,buffer);
      gl.framebufferTexture2D(gl.FRAMEBUFFER,gl.COLOR_ATTACHMENT0,gl.TEXTURE_2D,t,0);
      gl.viewport(0,0,w,h);
      gl.enable(gl.SCISSOR_TEST);
      gl.scissor(0,y,w,strip);
      gl.useProgram(generate.id);
      gl.uniform4fv(generate.bounds,rect);
      gl.uniform1i(generate.shot,shot);
      gl.drawArrays(gl.TRIANGLES,0,3);
      gl.disable(gl.SCISSOR_TEST);
      gl.bindFramebuffer(gl.FRAMEBUFFER,null);
      if(shot)yield;
    }
    const land=shot ? texture(1,yield* landscape(shot,rect)) : t;
    shots[shot]={sky:t,land};
  }
  const pending=bounds.map((_,shot)=>bake(shot));
  return (pose,t)=>{
    const {w,h,cx,cy,shot,pan,tilt,roll,size,x,y}=pose;
    if(!shots[shot])finish(pending[shot]);
    if(!reduce.matches && shot<2 && !shots[shot+1])pending[shot+1].next();
    bind(2,plane);
    gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA,gl.RGBA,gl.UNSIGNED_BYTE,model(pose));
    gl.generateMipmap(gl.TEXTURE_2D);
    bind(0,shots[shot].sky);
    bind(1,shots[shot].land);
    gl.viewport(0,0,canvas.width,canvas.height);
    gl.useProgram(camera.id);
    gl.uniform1i(camera.shot,shot);
    gl.uniform1f(camera.time,t);
    gl.uniform4fv(camera.bounds,bounds[shot]);
    gl.uniform4f(camera.camera,pan,tilt,Math.cos(roll),Math.sin(roll));
    gl.uniform4f(camera.gate,w,h,cx,cy);
    const span=size*1.44;
    gl.uniform4f(camera.subject,x,y,span,Math.max(0,Math.log2(144*w/(span*canvas.width))+.28));
    gl.drawArrays(gl.TRIANGLES,0,3);
  };
}

function simpleRenderer(){
  const ctx=canvas.getContext('2d');
  return p=>{
    const k=canvas.width/p.w;
    ctx.setTransform(k,0,0,k,canvas.width/2-p.cx*k,canvas.height/2-p.cy*k);
    const gradient=ctx.createLinearGradient(0,0,180,720);
    gradient.addColorStop(0,['#315378','#315986','#939aa5'][p.shot]);
    gradient.addColorStop(1,['#debaa6','#c4dbe2','#c0bdbb'][p.shot]);
    ctx.fillStyle=gradient;
    ctx.fillRect(0,0,1280,720);
    ctx.save();
    ctx.translate(640,360);
    ctx.rotate(-p.roll);
    ctx.translate(-640-p.pan,-360-p.tilt);
    const r=random(71+p.shot);
    for(let i=0;i<76;i++){
      const x=r()*3600-900, y=r()*1950-870;
      const puff=ctx.createRadialGradient(x,y,0,x,y,160);
      puff.addColorStop(0,'#fff7e935');puff.addColorStop(1,'#fff7e900');
      ctx.fillStyle=puff;ctx.fillRect(x-160,y-160,320,320);
    }
    if(p.shot){
      const land=shots[p.shot]??=finish(landscape(p.shot,bounds[p.shot]));
      ctx.transform(1,p.shot===1?-.02:.043,0,1,0,p.shot===1?570:1072);
      ctx.drawImage(land,bounds[p.shot][0],-141);
    }
    ctx.restore();
    const span=p.size*1.44;
    ctx.drawImage(model(p),p.x-span/2,p.y-span/2,span,span);
  };
}

let render=gl?renderer():simpleRenderer();
let onscreen=true, lastFrame=0, frame=0, time=0, start=0, startTime=0;
function draw() {
  render(flight(time,canvas.width/canvas.height),time);
}
function tick(now) {
  frame=requestAnimationFrame(tick);
  const index=Math.floor((now-start)/frameDuration);
  if(index<=lastFrame)return;
  lastFrame=index;
  time=(startTime+(now-start)/1000)%33.1;
  draw();
}
function resume() {
  cancelAnimationFrame(frame);
  if(!onscreen||document.hidden||gl?.isContextLost())return;
  draw();
  start=performance.now();
  startTime=time;
  lastFrame=0;
  if(!reduce.matches)frame=requestAnimationFrame(tick);
}
canvas.addEventListener('webglcontextlost',event=>{event.preventDefault();cancelAnimationFrame(frame)});
canvas.addEventListener('webglcontextrestored',()=>{shots.length=0;render=renderer();resume()});
new ResizeObserver(()=>{
  const k=Math.min(devicePixelRatio,1760/canvas.clientWidth,1200/canvas.clientHeight);
  canvas.width=Math.max(1,Math.round(canvas.clientWidth*k));
  canvas.height=Math.max(1,Math.round(canvas.clientHeight*k));
  resume();
}).observe(canvas);
new IntersectionObserver(([entry])=>{onscreen=entry.isIntersecting;resume()}).observe(canvas);
document.addEventListener('visibilitychange',resume);
reduce.addEventListener('change',resume);
