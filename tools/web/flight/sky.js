// Cache three procedural panoramas. Each pixel integrates a short ray through a
// 3D density field. At playback time the GPU only has to move the camera.
export const bounds = [
  [-1120,-1320,2770,2230],
  [-400,-620,1920,1510],
  [-1050,-210,3920,1550]
];

export const vertex = `#version 300 es
out vec2 uv;
void main(){
  vec2 p=vec2((gl_VertexID<<1)&2,gl_VertexID&2);
  uv=p;
  gl_Position=vec4(2.*p-1.,0.,1.);
}`;

export const sky = `#version 300 es
precision highp float;
precision highp sampler3D;
in vec2 uv;
out vec4 fragColor;
uniform sampler3D randomField;
uniform vec4 bounds;
uniform int shot;

float noise3(vec3 p){
  vec3 f=fract(p);
  return textureLod(randomField,(floor(p)+f*f*(3.-2.*f)+.5)/96.,0.).r-.5;
}
float haze(vec2 p){
  float n=0., a=.56;
  for(int j=0;j<7;j++){
    n+=a*noise3(vec3(p,12.85));
    p=mat2(1.69,1.19,-1.19,1.69)*p+13.;
    a*=.54;
  }
  return n;
}
float hill(vec2 p,float x,float y,float w,float h,float slope){
  p-=vec2(x,y);
  p.y-=slope*p.x;
  vec2 v=p/vec2(w,h);
  return max(0.,1.-dot(v,v));
}

// The large shapes set the weather and the direction of the cloud streets.
// Two independent fields displace the outlines before erosion.
float cover(vec2 p) {
  if(shot==0) {
    float a=max(hill(p,1080.,437.,754.,127.,-.52),hill(p,1150.,615.,647.,143.,-.34));
    a=max(a,.83*hill(p,950.,361.,272.,54.,-.39));
    a=max(a,.82*hill(p,727.,-362.,252.,107.,.35));
    a=max(a,.93*hill(p,214.,-656.,491.,104.,.59));
    a=max(a,.57*hill(p,956.,-601.,441.,127.,.29));
    a=max(a,.63*hill(p,1280.,-213.,231.,398.,.32));
    a=max(a,.69*hill(p,790.,263.,308.,77.,-.39));
    a=max(a,.58*hill(p,781.,129.,233.,66.,-.19));
    a=max(a,.68*hill(p,454.,197.,212.,93.,.77));
    a=max(a,.59*hill(p,642.,151.,303.,92.,-.33));
    a=max(a,.56*hill(p,280.,453.,274.,70.,-.17));
    a=max(a,.82*hill(p,-351.,27.,480.,67.,.4));
    a=max(a,.7*hill(p,-70.,204.,345.,68.,.55));
    a=max(a,.76*hill(p,-622.,-47.,206.,53.,.27));
    return a*1.08;
  }
  if(shot==1) {
    float a=hill(p,248.,-221.,110.,59.,.43);
    a=max(a,.82*hill(p,163.,-258.,87.,34.,.32));
    a=max(a,.85*hill(p,172.,-213.,43.,29.,.54));
    a=max(a,.94*hill(p,316.,-168.,69.,36.,.78));
    a=max(a,hill(p,312.,-231.,53.,29.,-.12));
    a=max(a,.87*hill(p,435.,-107.,43.,17.,.19));
    a=max(a,.64*hill(p,7.,-31.,53.,21.,.39));
    a=max(a,.54*hill(p,87.,-9.,53.,22.,.19));
    a=max(a,.58*hill(p,918.,466.,392.,47.,-.12));
    return p.y>300.?a*1.25:a*.94;
  }
  float a=hill(p,274.,370.,191.,65.,.04);
  a=max(a,.69*hill(p,12.,421.,287.,41.,.12));
  a=max(a,.65*hill(p,-369.,619.,267.,65.,.12));
  a=max(a,.73*hill(p,1896.,944.,301.,48.,-.09));
  a=max(a,hill(p,468.,670.,232.,78.,.14));
  a=max(a,.88*hill(p,110.,558.,296.,74.,-.13));
  a=max(a,.8*hill(p,-190.,571.,220.,48.,.34));
  a=max(a,.93*hill(p,-613.,690.,228.,51.,.08));
  a=max(a,.89*hill(p,-572.,406.,184.,43.,-.09));
  a=max(a,.67*hill(p,-419.,530.,177.,40.,.15));
  a=max(a,.62*hill(p,804.,883.,87.,21.,.14));
  a=max(a,.68*hill(p,514.,837.,136.,21.,.03));
  a=max(a,.68*hill(p,-255.,773.,147.,26.,.007));
  a=max(a,.84*hill(p,1690.,990.,262.,67.,.025));
  a=max(a,.81*hill(p,2090.,879.,295.,102.,-.08));
  a=max(a,.91*hill(p,2240.,815.,130.,91.,-.04));
  a=max(a,.72*hill(p,2470.,848.,366.,61.,-.08));
  a=max(a,.56*hill(p,1470.,782.,99.,32.,.23));
  return a*1.33;
}
vec3 skyColor(vec2 p) {
  float x=p.x,y=p.y;
  float n=haze(p/vec2(388.,211.));
  if(shot==0) {
    float height=y+.00038*(x-350.)*(x-350.);
    vec3 c=mix(vec3(51,88,126),vec3(117,134,153),smoothstep(-230.,920.,height));
    c+=smoothstep(80.,660.,-y)*12.;
    c+=n*11.;
    float cirrus=haze((p+240.*n)/vec2(150.,72.));
    float wisps=hill(p,528.,380.,588.,302.,-.42)*.55
      +hill(p,1048.,121.,698.,283.,-.42)*.67
      +hill(p,418.,260.,95.,350.,.4)*.3
      +hill(p,1067.,-252.,334.,562.,-.41)*.42
      +hill(p,700.,-580.,852.,182.,.15)*.61
      +hill(p,-169.,72.,762.,223.,.32)*.37;
    float warmth=smoothstep(20.,550.,y+.00007*x*x);
    vec3 light=mix(vec3(172,159,156),vec3(216,184,163),warmth);
    float v=max(.87*smoothstep(83.,617.,y+(x-550.)*.19+140.*n),.88*hill(p,-235.,153.,622.,157.,.36));
    v=max(v,.76*hill(p,630.,551.,770.,421.,-.3));
    v=max(v,wisps+.77*cirrus);
    c=mix(c,light+32.*n+18.*cirrus,smoothstep(.02,1.07,v+.18*n));
    return c;
  }
  if(shot==1) {
    float d=clamp(.172+(x+170.)*.00038+y*.00079,0.,1.);
    vec3 c=mix(vec3(33,71,116),vec3(198,224,233),d);
    c=mix(c,vec3(40,78,120),.15*(1.-smoothstep(-450.,-12.,y)));
    c=mix(c,vec3(202,189,169)+.048*(x-880.),smoothstep(258.,591.,y));
    c+=8.*n+vec3(2,1,-1)*smoothstep(275.,527.,y)*3.;
    float w=haze(p/vec2(215.,17.));
    c+=smoothstep(352.,501.,y)*(1.-smoothstep(499.,595.,y))*(w*74.+4.);
    return c;
  }
  vec3 c=mix(vec3(163,165,170),vec3(136,150,166),smoothstep(128.,704.,y));
  c=mix(c,vec3(175,174,175),smoothstep(660.,1075.,y));
  c+=n*15.+haze(p/vec2(678.,151.))*21.;
  c+=vec3(23.,10.,1.)*hill(p,75.,863.,1450.,90.,.043);
  c+=vec3(1.,.55,.14)*(hill(p,-13.,898.,1096.,54.,.05)*12.+hill(p,1540.,633.,770.,266.,.12)*16.);
  c+=hill(p,590.,171.,327.,327.,.33)*14.;
  return c;
}
float density(vec3 p) {
  float q=noise3(p);
  p=vec3(p.y-p.z,p.z+p.x,p.x-p.y)*1.41+4.57;
  q+=.54*noise3(p);
  p=p.zxy*2.08+13.2;
  q+=.32*noise3(p);
  p=p.yzx*2.17-8.;
  q+=.17*noise3(p)+.094*noise3(p*2.1)+.052*noise3(p*4.2);
  return q;
}
void main() {
  vec2 p=bounds.xy+uv*bounds.zw;
  vec3 col=skyColor(p);
  float unit=shot==0?87.:shot==1?32.:70.;
  float stretch=shot==0?.85:shot==1?.81:.59;
  if(shot==1 && p.y>300.)stretch=.2;
  vec2 warp=vec2(haze(p/(unit*1.65)),haze(p/(unit*1.52)+8.4));
  vec2 q=p+warp*unit*vec2(1.14,.91*stretch);
  float spread=cover(q);
  if(spread>.001) {
    vec3 base=vec3(p/vec2(unit,unit*stretch),13.3);
    float top=clamp(spread-cover(q+vec2(-8.,-unit*.68*stretch)),0.,1.);
    vec3 dir=normalize(shot==0?vec3(-.6,-.84,.32):vec3(.67,-.88,.35));
    vec3 shadow,lit;
    if(shot==0) {
      float dusk=smoothstep(70.,630.,p.y);
      shadow=mix(vec3(109,118,136),vec3(82,76,88),dusk);
      lit=mix(vec3(206,179,164),vec3(255,195,164),dusk);
      lit+=vec3(15,18,24)*(1.-smoothstep(80.,375.,p.x));
    }else if(shot==1) {
      shadow=vec3(85,106,133);
      lit=vec3(247,237,221);
      if(p.y>280.)shadow=vec3(157,156,146);
    }else{
      shadow=vec3(84,101,126);
      lit=vec3(174,177,183);
    }
    float opacity=0.;
    vec3 sum=vec3(0);
    for(int i=0;i<16;++i){
      float z=1.38-.184*float(i);
      vec3 pt=base+vec3(warp*.7,z);
      float den=spread-.49-z*z*.39+density(pt)*.75;
      if(den<=0.)continue;
      float sun=spread-.49-.39*pow(abs(z+dir.z*.34),2.)+.75*density(pt+dir*.34);
      float lighting=clamp(.21+.82*(den-sun)-.34*den+.12*z+.66*top,0.,1.);
      lighting+=max(0.,.77-spread)*.26;
      float alpha=min(.91,den*1.28)*(1.-opacity);
      sum+=mix(shadow,lit,lighting)*alpha;
      opacity+=alpha;
      if(opacity>.992)break;
    }
    float strength=shot==0?mix(.55,.98,smoothstep(310.,550.,p.y)):shot==1?.89:.71;
    col=col*(1.-opacity*strength)+sum*strength;
  }
  fragColor=vec4(col/255.,1.);
}`;

export const view = `#version 300 es
precision highp float;
in vec2 uv;
out vec4 fragColor;
uniform sampler2D sky, land, aircraft;
uniform vec4 bounds, camera, gate, subject;
uniform float time;
uniform int shot;
void main() {
  vec2 screen=vec2(uv.x,1.-uv.y);
  vec2 offset=(screen-.5)*gate.xy+gate.zw-vec2(640,360);
  vec2 p=vec2(640,360)+camera.xy+mat2(camera.z,camera.w,-camera.w,camera.z)*offset;
  vec2 drift=time*vec2(1.26,-.12);
  vec3 color=texture(sky,(p-bounds.xy+drift)/bounds.zw).rgb;
  if(shot!=0){
    float ground=shot==1?570.-.02*p.x:1072.+p.x*.043;
    vec2 l=vec2((p.x-bounds.x)/bounds.z,(p.y-ground+141.)/512.);
    if(l.y>0.){
      vec4 trees=texture(land,l);
      color=mix(color,trees.rgb,trees.a);
    }
  }
  vec2 model=((screen-.5)*gate.xy+gate.zw-subject.xy)/subject.z+.5;
  if(all(greaterThan(model,vec2(0))) && all(lessThan(model,vec2(1)))) {
    vec4 plane=textureLod(aircraft,model,subject.w);
    color=mix(color,plane.rgb,plane.a*.96);
  }
  float grain=fract(52.982*fract(dot(gl_FragCoord.xy+floor(time*24.),vec2(.06711056,.00583715))));
  color*=1.-.103*dot(screen-.5,screen-.5);
  fragColor=vec4(color+(grain-.5)*.021,1.);
}`;
