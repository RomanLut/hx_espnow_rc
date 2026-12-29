#pragma once

#include <Arduino.h>

//Web page of configuration mode. Everything is in one file, because the phone has no internet while it is connected.
//
//Uses requests of ESPxWebFlMgr:
//GET  /l                list of files, size of the filesystem, and status (see ModeConfig)
//GET  /c?dwn=/name      read file
//GET  /c?del=/name      delete file
//GET  /c?ren=/a&new=/b  rename file
//GET  /c?za=all         all files in one zip
//POST /r                write file
static const char configPage[] PROGMEM = R"==page==(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">
<meta name="color-scheme" content="light dark">
<link rel="icon" href="data:,">
<title>HX transmitter</title>
<style>
:root{--bg:#f1f3f4;--card:#fff;--text:#1b2024;--dim:#5b666e;--line:#d8dde0;--accent:#a34a00;--on:#fff;--tint:#fbeadb;--bad:#b3261e;--good:#1d6b3a}
@media(prefers-color-scheme:dark){:root{--bg:#121517;--card:#1c2124;--text:#e8ecee;--dim:#9aa6ad;--line:#32393e;--accent:#ffa04d;--on:#241200;--tint:#3a2716;--bad:#ff8a80;--good:#7ed79b}}
*{box-sizing:border-box}
html{-webkit-text-size-adjust:100%}
body{margin:0;background:var(--bg);color:var(--text);font:16px/1.45 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
header{position:sticky;top:0;z-index:2;background:var(--card);border-bottom:1px solid var(--line);padding-top:env(safe-area-inset-top)}
.bar{display:flex;align-items:center;max-width:680px;margin:auto;min-height:56px;padding:0 16px;gap:4px}
h1{font-size:19px;margin:0;flex:1;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
h2{font-size:15px;margin:24px 4px 8px;color:var(--dim);font-weight:600}
#back{width:44px;height:44px;margin-left:-12px;padding:0;border:0;background:none;color:var(--accent)}
main{max-width:680px;margin:auto;padding:16px 16px calc(96px + env(safe-area-inset-bottom))}
main:focus{outline:none}
nav{position:fixed;left:0;right:0;bottom:0;z-index:2;background:var(--card);border-top:1px solid var(--line);padding-bottom:env(safe-area-inset-bottom)}
nav div{display:flex;max-width:680px;margin:auto}
nav a{flex:1;display:flex;flex-direction:column;align-items:center;justify-content:center;gap:2px;height:60px;color:var(--dim);text-decoration:none;font-size:13px}
nav a[aria-current]{color:var(--accent);font-weight:600}
svg{width:24px;height:24px;fill:none;stroke:currentColor;stroke-width:2;stroke-linecap:round;stroke-linejoin:round;flex:none}
.card{background:var(--card);border:1px solid var(--line);border-radius:12px;overflow:hidden}
.row{display:flex;align-items:center;gap:12px;min-height:64px;padding:10px 12px 10px 16px;color:inherit;text-decoration:none}
.row+.row,.field+.field{border-top:1px solid var(--line)}
.row:active{background:var(--tint)}
.row svg{color:var(--dim)}
.grow{flex:1;min-width:0}
.grow b{display:block;font-weight:600;overflow-wrap:anywhere}
.sub{color:var(--dim);font-size:14px;overflow-wrap:anywhere}
.num{width:36px;height:36px;border-radius:50%;background:var(--tint);color:var(--accent);display:grid;place-items:center;font-weight:700;flex:none}
.off .num{background:none;border:1px dashed var(--dim);color:var(--dim)}
.off b{color:var(--dim)}
.bad{color:var(--bad)}.good{color:var(--good)}
.field{padding:12px 16px}
.field label{display:block;font-weight:600;margin-bottom:6px}
.field.check{display:flex;align-items:center;gap:12px;min-height:56px}
.field.check label{flex:1;margin:0}
.help{color:var(--dim);font-size:14px;margin:6px 0 0}
input,select,textarea{font:inherit;color:inherit;background:var(--bg);border:1px solid var(--dim);border-radius:8px;width:100%;min-height:46px;padding:8px 12px}
textarea{font:14px/1.5 ui-monospace,Consolas,monospace;height:calc(100vh - 190px);height:calc(100dvh - 190px);min-height:200px;resize:vertical;white-space:pre;overflow:auto}
input[type=checkbox]{width:26px;height:26px;min-height:0;accent-color:var(--accent);flex:none}
input[aria-invalid]{border:2px solid var(--bad)}
.with{display:flex;gap:8px}
button,.btn{font:inherit;font-weight:600;min-height:46px;padding:8px 16px;border-radius:8px;border:1px solid var(--dim);background:var(--card);color:var(--text);cursor:pointer;text-decoration:none;display:inline-flex;align-items:center;justify-content:center;gap:8px}
.primary{background:var(--accent);color:var(--on);border-color:var(--accent)}
.danger{color:var(--bad);border-color:var(--bad)}
button:disabled{opacity:.5;cursor:default}
.row button,.row .btn{flex:none}
:focus-visible{outline:3px solid var(--accent);outline-offset:2px}
.tools{display:flex;flex-wrap:wrap;gap:8px;margin:16px 0}
.tools>*{flex:1 1 140px}
.note{background:var(--tint);border-radius:12px;padding:14px 16px;margin-bottom:16px}
.field .note{margin:10px 0 0}.note p{margin:0 0 10px}.note p:last-child{margin:0}
/*replaces the menu*/
.bottom{position:fixed;left:0;right:0;bottom:0;z-index:3;background:var(--card);border-top:1px solid var(--line);padding-bottom:env(safe-area-inset-bottom)}
.bottom div{max-width:680px;margin:auto;height:60px;padding:0 16px;display:flex;align-items:center;gap:8px}
.bottom div>*{flex:1}
#toast{position:fixed;left:16px;right:16px;bottom:calc(76px + env(safe-area-inset-bottom));z-index:4;max-width:560px;margin:auto;background:var(--text);color:var(--bg);border-radius:10px;padding:12px 16px}
[hidden]{display:none!important}
pre{margin:0;padding:12px 16px;font:14px/1.5 ui-monospace,Consolas,monospace;white-space:pre-wrap;overflow-wrap:anywhere}
meter{width:100%;height:14px}
</style>
</head>
<body>
<header><div class="bar">
<button id="back" aria-label="Back" hidden><svg viewBox="0 0 24 24"><path d="M15 5l-7 7 7 7"/></svg></button>
<h1 id="title">HX transmitter</h1>
</div></header>
<main id="main" tabindex="-1"><p>Loading...</p><noscript>JavaScript is required.</noscript></main>
<div id="acts" class="bottom" hidden><div></div></div>
<div id="save" class="bottom" hidden><div><button id="undo">Cancel</button><button id="ok" class="primary">Save</button></div></div>
<nav aria-label="Sections"><div>
<a href="#/profiles"><svg viewBox="0 0 24 24"><path d="M4 6h10M18 6h2M4 12h2M10 12h10M4 18h8M16 18h4"/><circle cx="16" cy="6" r="2"/><circle cx="8" cy="12" r="2"/><circle cx="14" cy="18" r="2"/></svg>Profiles</a>
<a href="#/files"><svg viewBox="0 0 24 24"><path d="M3 6h6l2 3h10v10H3z"/></svg>Files</a>
<a href="#/system"><svg viewBox="0 0 24 24"><path d="M6 6h12v12H6zM9 2v4M15 2v4M9 18v4M15 18v4M2 9h4M2 15h4M18 9h4M18 15h4"/></svg>System</a>
</div></nav>
<div id="toast" role="status" hidden></div>
<script>
'use strict';
//------------------------------------------------ parameters of profiles
//k - name in json, l - label, t - type (text if omitted), d - value which is used if there is no such parameter
const AP=(name,pass)=>[{k:'ap_name',l:'Network name',d:name},{k:'ap_password',l:'Password',t:'pass',d:pass,wifi:1,h:'At least 8 characters, or empty for an open network.'}];
const USB={g:'Telemetry over USB',f:[{k:'usb_serial_telemetry_output',l:'Send telemetry to USB serial',t:'bool',d:false,h:'Instead of the Bluetooth module.'},{k:'usb_serial_baudrate',l:'Baud rate',t:'sel',d:115200,o:[57600,115200,230400,460800,921600]}]};
const MODES={
ELRS:{t:'ExpressLRS',s:'Controls ExpressLRS 4.x receivers, 2.4 GHz',i:p=>p.elrs_phrase?(p.elrs_rate||250)+' Hz, '+(p.elrs_power||100)+' mW':'!Binding phrase is not set',g:[
 {g:'Link',f:[
  {k:'elrs_phrase',l:'Binding phrase',t:'pass',d:'',req:1,h:'The same phrase as in the receiver.'},
  {k:'elrs_rate',l:'Packet rate',t:'sel',d:250,o:[[50,'50 Hz, longest range'],[100,'100 Hz Full'],[150,'150 Hz'],[250,'250 Hz'],[333,'333 Hz Full'],[500,'500 Hz, lowest latency']],h:'Full: channels 5 and above have the same resolution as sticks. Power cycle the receiver after changing.'},
  {k:'elrs_power',l:'Transmitter power',t:'sel',d:100,o:[1,10,25,50,100,130].map(x=>[x,x+' mW'])}]},
 {g:'Channels and telemetry',f:[
  {k:'elrs_switch_mode',l:'Switch mode',t:'sel',d:'WIDE',o:[['WIDE','Wide, 64 positions'],['HYBRID','Hybrid, 6 positions'],['8CH','Full: 8 channels'],['12CH','Full: 12 channels, 5 to 12 at half rate'],['16CH','Full: 16 channels at half rate']],h:'The last three are for Full packet rates, the first two for the others. Channel 5 is for arming.'},
  {k:'elrs_telemetry',l:'Telemetry',t:'sel',d:'STD',o:[['STD','Standard'],['OFF','Off'],...[128,64,32,16,8,4,2].map(x=>[x,'1:'+x])],h:'1:2 is the fastest for sensors, but takes half of the packets.'},
  {k:'elrs_model_id',l:'Model ID',t:'num',min:0,max:63,h:'0 to 63. Leave empty to switch model match off.'}]},
 {g:'Frequency',f:[{k:'elrs_frequency_trim',l:'Frequency correction, ppm',t:'num',d:0,min:-100,max:100,h:'-100 to 100. Recommended value is measured while the receiver is connected.'}]}]},
ESPNOW:{t:'ESP-NOW',s:'Controls hx_espnow_rc receivers',i:p=>'Channel '+(p.espnow_channel||3)+(p.espnow_long_range_mode?', long range':'')+(p.espnow_key?'':', default key'),g:[
 {g:'Link',f:[
  {k:'espnow_channel',l:'Wi-Fi channel',t:'sel',d:3,o:[1,2,3,4,5,6,7,8,9,10,11,12,13]},
  {k:'espnow_key',l:'Key',t:'num',d:0,min:0,max:65535,h:'0 to 65535, the same as in the receiver. Do not leave it 0.'},
  {k:'espnow_long_range_mode',l:'Long range mode',t:'bool',d:false,h:'ESP32 receivers only.'}]},
 {g:'Speed',f:[
  {k:'packet_rate',l:'Packet rate',t:'sel',str:1,d:'',o:[['','Default, 50 per second'],['100','100 per second'],['150','150 per second'],['200','200 per second'],['250','250 per second'],['MAX','Maximum']]},
  {k:'phy_rate',l:'Radio data rate',t:'sel',str:1,d:'',o:[['','Default'],['250K','250 kbit/s, long range'],['500K','500 kbit/s, long range'],['1M','1 Mbit/s'],['2M','2 Mbit/s'],['5M','5 Mbit/s'],['11M','11 Mbit/s']],h:'Lower rate gives longer range.'}]},
 {g:'MAVLink telemetry on the RC controller',f:[
  {k:'mavlink2sport',l:'Convert to S.Port',t:'bool',d:true,h:'JR module with SBUS. For INAV Lua script.'},
  {k:'mavlink2crsf',l:'Convert to CRSF',t:'bool',d:true,h:'JR module with CRSF. For INAV Lua script.'}]},
 {g:'Wi-Fi network of the transmitter',f:AP('','')},USB]},
BLEMAVLINK:{t:'Bluetooth MAVLink',s:'Direct link to hx-esp32-cam-fpv ground station',i:p=>(p.ble_name||'HXRC')+', key '+(p.ble_key||0),g:[
 {g:'Link',f:[{k:'ble_name',l:'Bluetooth name',d:'HXRC'},{k:'ble_key',l:'Key',t:'num',d:0,min:0,max:99,h:'0 to 99, the same as in the ground station.'},{k:'packet_rate',l:'Packets per second',t:'num',d:50,min:1,max:100}]},USB]},
BLEGAMEPAD:{t:'Bluetooth gamepad',s:'Joystick for simulators and games',i:p=>MODES.BLEGAMEPAD.s,g:[USB]},
XIROMINI:{t:'Xiro Xplorer Mini',s:'Controls Xiro Xplorer Mini quadcopter',i:p=>p.drone||'',g:[
 {g:'Drone',f:[{k:'drone',l:'Wi-Fi network of the drone',d:'XPLORER_Mini_0b4a41'},{k:'drone_password',l:'Password',t:'pass',d:'XIRO1234',wifi:1}]},
 {g:'Wi-Fi network for the phone',f:[...AP('XIRO_RC','XIRO1234'),{k:'ap_channel',l:'Wi-Fi channel',t:'sel',d:3,o:[1,2,3,4,5,6,7,8,9,10,11,12,13]}]}]},
KYFPV:{t:'KY FPV',s:'Controls drones which use KY FPV application',i:p=>'Drones with KY FPV application',g:[]}
};
const CONFIG=[{g:'Wi-Fi network of configuration mode',f:AP('hxrct','')},{g:'FTP server',f:[{k:'ftp_user',l:'User',d:'anonymous'},{k:'ftp_password',l:'Password',t:'pass',d:'anonymous'}]}];
//------------------------------------------------ tools
const $=id=>document.getElementById(id),main=$('main');
function h(tag,attr,...kids){
 const e=document.createElement(tag);
 for(const a in attr||{}){const v=attr[a];if(v==null||v===false)continue;if(a.startsWith('on'))e.addEventListener(a.slice(2),v);else if(a=='value'||a=='checked')e[a]=v;else e.setAttribute(a,v===true?'':v)}
 for(const k of kids.flat())if(k!=null&&k!==false)e.append(k);
 return e}
function icon(d){const s=document.createElementNS('http://www.w3.org/2000/svg','svg'),p=document.createElementNS('http://www.w3.org/2000/svg','path');s.setAttribute('viewBox','0 0 24 24');s.setAttribute('aria-hidden','true');p.setAttribute('d',d);s.append(p);return s}
const arrow=()=>icon('M9 5l7 7-7 7');
let timer;
function toast(s){$('toast').textContent=s;$('toast').hidden=false;clearTimeout(timer);timer=setTimeout(()=>$('toast').hidden=true,5000)}
const size=n=>n<1000?n+' B':n<1e6?(n/1024).toFixed(1)+' kB':(n/1048576).toFixed(2)+' MB';
const isText=n=>/\.(json|txt|csv|htm|html|css|js|md)$/i.test(n);
//The server handles one request at a time
let chain=Promise.resolve();
function request(url,opt){const r=chain.then(async()=>{
 const c=new AbortController(),t=setTimeout(()=>c.abort(),opt?60000:15000);
 try{const a=await fetch(url,{cache:'no-store',signal:c.signal,...opt});if(!a.ok)throw 0;return await a.text()}
 catch(e){throw Error('No answer from the transmitter. Check that the phone is still connected to its Wi-Fi.')}
 finally{clearTimeout(t)}});
 chain=r.catch(()=>{});return r}
const path=n=>encodeURIComponent('/'+n);
const read=n=>request('/c?dwn='+path(n));
let disk=null;
async function list(){disk=JSON.parse(await request('/l'));disk.files.sort((a,b)=>a.n.localeCompare(b.n,'en',{numeric:true}));return disk}
const has=n=>disk.files.some(f=>f.n==n);
async function upload(name,blob){const f=new FormData();f.append('uploadfile',blob,name);f.append('dummy','dummy');await request('/r',{method:'POST',body:f})}
async function write(name,text){await upload(name,new Blob([text]));if(await read(name)!==text)throw Error('File was not written correctly. Check free space in Files, then save again.')}
const profileFile=n=>'profile'+n+'.json';
async function load(n){
 if(!has(profileFile(n)))return{missing:true,json:{}};
 const text=await read(profileFile(n));
 try{const json=JSON.parse(text);if(!json||typeof json!='object'||Array.isArray(json))throw 0;return{text,json}}catch(e){return{text,broken:true,json:{}}}}
const save=(n,json)=>write(profileFile(n),JSON.stringify(json,null,4)+'\n');
//------------------------------------------------ navigation
let edit=null,here='',leaving=false;   //edit: {dirty, save, back} - the form on the screen. back(saved) - page to return to, for text editor. actions - buttons to show while nothing is changed
function setEdit(e){edit=e;$('acts').firstChild.replaceChildren(...(e&&e.actions||[]));showSave()}
//One of them is at the bottom: buttons to save, buttons of the page, or menu
function showSave(){const on=!!(edit&&(edit.dirty||edit.back)),acts=!on&&!!(edit&&edit.actions);$('save').hidden=!on;$('acts').hidden=!acts;document.querySelector('nav').hidden=on||acts}
function changed(){if(edit){edit.dirty=true;showSave()}}
let drawing=0;
async function draw(){
 const id=++drawing,p=location.hash.slice(2).split('/').map(decodeURIComponent),part=p[0]||'profiles';
 here=location.hash;setEdit(null);
 document.querySelector('nav').hidden=part=='profile'||(part=='file'&&isText(p[1]));
 const tab=part=='profile'?'profiles':part=='file'?'files':part;
 document.querySelectorAll('nav a').forEach(a=>a.getAttribute('href')=='#/'+tab?a.setAttribute('aria-current','page'):a.removeAttribute('aria-current'));
 $('back').hidden=p.length<2;
 $('title').textContent={profiles:'Profiles',files:'Files',system:'System',profile:'Profile '+p[1],file:p[1]}[part]||'HX transmitter';
 document.title=$('title').textContent+' - HX transmitter';
 main.replaceChildren(h('p',{class:'sub'},'Loading...'));scrollTo(0,0);
 try{
  await list();
  const a=await(({profiles,files,system,file,profile:p[2]=='text'?profileText:profile})[part]||profiles)(p[1]);
  if(id!=drawing)return;
  main.replaceChildren(...a.nodes.filter(Boolean));setEdit(a.edit||null);main.focus({preventScroll:true})
 }catch(e){if(id==drawing)showSave(),main.replaceChildren(h('div',{class:'note'},h('p',{class:'bad'},e.message),h('button',{onclick:draw},'Try again')))}}
const leave=()=>!edit||!edit.dirty||confirm('Discard unsaved changes?');
addEventListener('hashchange',()=>{if(leaving){leaving=false;return}if(leave())draw();else{leaving=true;location.hash=here||'#/profiles'}});
addEventListener('beforeunload',e=>{if(edit&&edit.dirty)e.preventDefault()});
$('back').onclick=()=>{const p=location.hash.slice(2).split('/');location.hash=p.length>2?'#/'+p[0]+'/'+p[1]:p[0]=='profile'?'#/profiles':'#/files'};
$('undo').onclick=()=>{edit.dirty=false;if(edit.back)location.hash=edit.back(false);else draw()};
$('ok').onclick=async()=>{const e=edit;$('ok').disabled=true;$('ok').textContent='Saving...';
 try{if(e.back&&!e.dirty)location.hash=e.back(false);else if(await e.save()!==false){e.dirty=false;showSave();if(e.back)location.hash=e.back(true)}}catch(x){toast(x.message)}
 $('ok').disabled=false;$('ok').textContent='Save'};
//Waits for the action, shows its error
const act=f=>async ev=>{const b=ev.currentTarget;b.disabled=true;try{await f()}catch(e){toast(e.message)}b.disabled=false};
//------------------------------------------------ form
function form(groups,json){
 const all=[],nodes=[];
 for(const g of groups){
  const card=h('div',{class:'card'});
  for(const f of g.f){
   const id='f_'+f.k,has=f.k in json,v=has?json[f.k]:f.d,help=f.h&&h('p',{class:'help',id:id+'_h'},f.h);let e;
   const err=h('p',{class:'help bad',role:'alert',hidden:true});
   if(f.t=='bool'){e=h('input',{type:'checkbox',id,checked:v===true,onchange:changed});card.append(h('div',{class:'field check'},h('label',{for:id},f.l,help),e))}
   else{
    let box;
    if(f.t=='sel'){const o=f.o.map(x=>Array.isArray(x)?x:[x,x]);if(!o.some(x=>String(x[0])===String(v)))o.push([v,v+' (not supported)']);
     e=box=h('select',{id,onchange:changed},o.map(x=>h('option',{value:String(x[0])},String(x[1]))));e.value=String(v);e.options_=o}
    else{e=h('input',{id,type:f.t=='num'?'number':f.t=='pass'?'password':'text',value:v==null?'':String(v),min:f.min,max:f.max,step:f.t=='num'?1:null,autocomplete:'off',autocapitalize:'off',autocorrect:'off',spellcheck:'false','aria-describedby':help?id+'_h':null,oninput:()=>{changed();e.removeAttribute('aria-invalid');err.hidden=true}});box=e;
     if(f.t=='pass'){const b=h('button',{type:'button','aria-label':'Show '+f.l.toLowerCase(),onclick:()=>{const s=e.type=='password';e.type=s?'text':'password';b.textContent=s?'Hide':'Show'}},'Show');box=h('div',{class:'with'},e,b)}}
    card.append(h('div',{class:'field'},h('label',{for:id},f.l),box,err,help))}
   all.push({f,e,err,has})}
  nodes.push(h('h2',{},g.g),card)}
 //false if something is wrong
 const store=out=>{let first=null;
  for(const{f,e,err}of all){let v,bad='';
   if(f.t=='bool')v=e.checked;
   else if(f.t=='sel'){v=e.options_[e.selectedIndex][0];if(f.str)v=String(v)}
   else if(f.t=='num'){const s=e.value.trim();if(s===''&&!e.validity.badInput)v=undefined;else{v=Number(s);if(e.validity.badInput||!Number.isInteger(v)||v<f.min||v>f.max)bad='Enter a whole number from '+f.min+' to '+f.max+'.'}}
   else{v=e.value;if(f.req&&!v)bad='This is required.';else if(f.wifi&&v&&(v.length<8||v.length>63))bad='Use 8 to 63 characters, or leave it empty.'}
   if(bad){err.textContent=bad;err.hidden=false;e.setAttribute('aria-invalid','true');first=first||e;continue}
   if(v===undefined)delete out[f.k];else if(f.k in out||v!==f.d)out[f.k]=v}
  if(first){first.focus();toast('Not saved. Check the marked field.');return false}
  return true};
 return{nodes,store}}
//------------------------------------------------ recommended frequency correction
//It is shown below the input in the profile where it was measured
function trimNote(n,p,box){
 const t=disk.status&&disk.status.trim,e=box.querySelector('#f_elrs_frequency_trim');
 if(!e||!t||t.profile!=n||p.missing||Math.abs(t.error)<5||(p.json.elrs_frequency_trim||0)==t.value)return;
 const note=h('div',{class:'note',id:'trim'},h('p',{},h('b',{},'Recommended: '+t.value+' ppm')),
  h('p',{},'Frequency of the receiver was '+Math.abs(t.error)+' ppm '+(t.error>0?'higher':'lower')+' than expected with correction '+t.used+'.'),
  h('button',{type:'button',class:'primary',onclick:()=>{e.value=t.value;e.dispatchEvent(new Event('input'));note.remove();e.focus()}},'Set to '+t.value));
 e.after(note)}
//------------------------------------------------ pages
async function profiles(){
 const rows=[];
 for(let n=1;n<=9;n++){
  const p=await load(n),m=MODES[p.json.transmitter_mode];
  let title=m?m.t:p.json.transmitter_mode||'No mode',info=m?m.i(p.json):'',bad=false;
  if(p.missing){title='Empty';info='Tap to create'}
  else if(p.broken){title='Not readable';info='Error in json, tap to correct';bad=true}
  else if(!m){info='Mode is not known';bad=true}
  else if(info[0]=='!'){info=info.slice(1);bad=true}
  rows.push(h('a',{class:'row'+(p.missing?' off':''),href:'#/profile/'+n+(p.broken?'/text':'')},h('span',{class:'num'},n),h('span',{class:'grow'},h('b',{},title),h('span',{class:'sub'+(bad?' bad':'')},info)),arrow()))}
 return{nodes:[h('div',{class:'card'},rows),h('p',{class:'help'},'Select a profile with channel 16 of the RC controller. Changes are used when the profile is selected again. Profile 10 is this configuration mode.')]}}

async function profile(n){
 const p=await load(n);
 if(p.broken){location.hash='#/profile/'+n+'/text';return{nodes:[]}}
 const old=p.json.transmitter_mode,box=h('div'),extra=h('div');let f;
 const pick=h('select',{id:'mode',onchange:()=>{show();changed()}},(MODES[old]?[]:[h('option',{value:''},old?old+' (not known)':'Select...')]).concat(Object.keys(MODES).map(k=>h('option',{value:k},MODES[k].t))));
 pick.value=MODES[old]?old:'';
 const about=h('p',{class:'help'});
 const keys=m=>MODES[m]?MODES[m].g.flatMap(g=>g.f.map(x=>x.k)):[];
 function show(){
  const m=pick.value;about.textContent=MODES[m]?MODES[m].s:'';
  f=form(MODES[m]?MODES[m].g:[],p.json);box.replaceChildren(...f.nodes);trimNote(n,p,box);
  const other=Object.keys(p.json).filter(k=>k!='transmitter_mode'&&!keys(m).includes(k)&&!keys(old).includes(k));
  extra.replaceChildren(...(other.length?[h('p',{class:'help'},'Also in this profile, edit as text: '+other.join(', '))]:[]))}
 show();
 async function store(){
  const m=pick.value;if(!m){toast('Select a mode.');pick.focus();return false}
  const out={transmitter_mode:m};
  for(const k in p.json)if(k!='transmitter_mode'&&(keys(m).includes(k)||!keys(old).includes(k)))out[k]=p.json[k];
  if(!f.store(out))return false;
  await save(n,out);p.json=out;const note=$('trim');if(note&&out.elrs_frequency_trim==disk.status.trim.value)note.remove();toast('Saved. Used when profile '+n+' is selected again.');
  if(p.missing)draw()}
 const actions=p.missing?null:[h('a',{class:'btn',href:'#/profile/'+n+'/text'},'Edit as text'),
  h('button',{class:'danger',onclick:act(async()=>{if(confirm('Delete profile '+n+'?')){await request('/c?del='+path(profileFile(n)));setEdit(null);location.hash='#/profiles'}})},'Delete profile')];
 return{edit:{dirty:false,save:store,actions},nodes:[h('div',{class:'card'},h('div',{class:'field'},h('label',{for:'mode'},'Mode'),pick,about)),box,extra]}}

function textEditor(name,text,json,back){
 const area=h('textarea',{value:text,spellcheck:'false',autocapitalize:'off',autocomplete:'off','aria-label':name,oninput:()=>{changed();check()}}),err=h('p',{class:'help bad',role:'status'});
 function check(){if(!json)return;try{JSON.parse(area.value);err.textContent=''}catch(e){err.textContent='Error in json: '+e.message}}
 check();
 return{nodes:[area,err],edit:{dirty:false,back:saved=>back(saved?!err.textContent:null),save:async()=>{if(err.textContent&&!confirm('There is an error in json, this profile will not work. Save anyway?'))return false;await write(name,area.value.replace(/\r\n/g,'\n'));toast('Saved.')}}}}
async function profileText(n){const p=await load(n);$('title').textContent='Profile '+n+' as text';
 //form can not show a profile with an error
 return textEditor(profileFile(n),(p.text||'{\n}\n').replace(/\r\n/g,'\n'),true,good=>(good==null?!p.broken:good)?'#/profile/'+n:'#/profiles')}

async function files(){
 const pick=h('input',{type:'file',multiple:true,hidden:true,onchange:async()=>{
  const all=[...pick.files];let n=0;
  try{for(const f of all){toast('Uploading '+f.name+' ('+ ++n+' of '+all.length+')...');await upload(f.name,f)}toast(all.length==1?'Uploaded '+all[0].name+'.':'Uploaded '+all.length+' files.')}catch(e){toast(e.message)}
  draw()}});
 return{nodes:[h('div',{class:'tools',style:'margin-top:0'},h('button',{class:'primary',onclick:()=>pick.click()},'Upload files'),h('a',{class:'btn',href:'/c?za=all'},'Download all'),pick),
  disk.files.length?h('div',{class:'card'},disk.files.map(f=>h('a',{class:'row',href:'#/file/'+encodeURIComponent(f.n)},h('span',{class:'grow'},h('b',{},f.n),h('span',{class:'sub'},size(f.s))),arrow()))):h('p',{},'There are no files.'),
  h('p',{class:'help'},'Used '+size(disk.used)+' of '+size(disk.total)+'.')]}}

async function file(name){
 const f=disk.files.find(x=>x.n==name);if(!f)throw Error('There is no file '+name+'.');
 const tools=h('div',{class:'tools'},h('a',{class:'btn',href:'/c?dwn='+path(name)},'Download'),
  h('button',{onclick:act(async()=>{const s=prompt('New name',name);if(!s||s==name)return;if(s.length>30||/[\/\\?&#%"<>]/.test(s))throw Error('Use up to 30 characters, without / \\ ? & # % " < >.');if(has(s))throw Error('There is a file '+s+' already.');await request('/c?ren='+path(name)+'&new='+path(s));setEdit(null);location.hash='#/files'})},'Rename'),
  h('button',{class:'danger',onclick:act(async()=>{if(confirm('Delete '+name+'?')){await request('/c?del='+path(name));setEdit(null);location.hash='#/files'}})},'Delete'));
 if(!isText(name)||f.s>32768)return{nodes:[h('p',{class:'sub'},size(f.s)),/\.mp3$/i.test(name)&&h('audio',{controls:true,preload:'none',src:'/c?dwn='+path(name),style:'width:100%'}),tools]};
 const t=textEditor(name,(await read(name)).replace(/\r\n/g,'\n'),/\.json$/i.test(name),()=>'#/files');
 t.nodes.push(tools);return t}

async function system(){
 const p=await load(10),f=form(CONFIG,p.json),t=disk.status&&disk.status.trim,LOG='errorLog.txt',log=has(LOG)?await read(LOG):'';
 const store=async()=>{const out={...p.json,transmitter_mode:'CONFIG'};if(!f.store(out))return false;await save(10,out);p.json=out;toast('Saved. Used after configuration mode is started again.')};
 let trim='Not measured. Connect to an ELRS receiver for a minute, then select profile 10 without powering off.';
 if(t)trim='Profile '+t.profile+': frequency of the receiver was '+t.error+' ppm from expected, correction was '+t.used+' ppm. '+(Math.abs(t.error)<5?'No change is required.':'Recommended correction: '+t.value+' ppm.');
 return{edit:{dirty:false,save:store},nodes:[
  h('h2',{style:'margin-top:0'},'Firmware'),h('div',{class:'card'},h('div',{class:'field',id:'version'},'Version '+(disk.status&&disk.status.version||'unknown'))),
  h('h2',{},'Error log'),h('div',{class:'card'},log?h('pre',{},log.length>4000?'...'+log.slice(-4000):log):h('div',{class:'field good'},'No errors.')),
  log?h('div',{class:'tools'},h('button',{onclick:act(async()=>{await request('/c?del='+path(LOG));draw()})},'Clear log')):null,
  h('h2',{},'ELRS frequency'),h('div',{class:'card'},h('div',{class:'field'},trim)),
  h('h2',{},'Storage'),h('div',{class:'card'},h('div',{class:'field'},h('meter',{min:0,max:disk.total,high:disk.total*.9,value:disk.used,'aria-label':'Used storage'}),h('p',{class:'help'},'Used '+size(disk.used)+' of '+size(disk.total)))),
  ...f.nodes]}}
draw();
</script>
</body>
</html>
)==page==";
