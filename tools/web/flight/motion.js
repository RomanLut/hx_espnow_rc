// Time, position in the panorama, framing in a 1280x720 view, camera roll,
// span, approach angle and bank (degrees). For the quad the last three
// angles are the view under the rotors, lateral tilt and yaw.
// Positions follow the footage after subtracting the motion of the background.
const tracks = [
  [
    [0,670,284,670,284,0,17,53,-3],
    [.65,673,197,617,290,0,18,46,-7],
    [1.45,680,90,570,295,0,19,40,-9],
    [2.05,685,-3,552,321,0,20,36,-4],
    [2.65,672,-109,565,330,0,21,32,-14],
    [3.1,631,-190,578,325,1,22,25,-25],
    [3.62,542,-287,583,355,6,23,17,-28],
    [4,443,-353,551,365,10,24,9,-21],
    [4.5,271,-422,614,269,15,24,-4,-16],
    [5,74,-459,551,283,20,23,-14,-13],
    [5.53,-105,-446,509,317,24,21,-24,-5],
    [6,-226,-396,585,354,27,19,-34,14],
    [6.5,-304,-319,605,401,29,17,-40,42],
    [7,-322,-226,534,370,29,16,-44,65],
    [7.6,-294,-113,549,367,28,14,-43,78],
    [8,-253,-44,541,334,27,13,-39,84],
    [8.52,-184,35,535,313,26,12,-32,87],
    [9.06,-102,102,553,346,26,11,-22,87],
    [9.7,-1,167,581,351,25,11,0,81],
    [10.3,96,214,609,339,23,12,16,68]
  ],
  [
    [10.3,685,404,685,404,0,14,9,3,-8],
    [10.75,643,349,741,349,0,15,11,-2,-7],
    [11.1,619,299,765,306,0,16,12,-4,-6],
    [11.5,602,235,824,234,0,17,16,-9,-5],
    [11.9,598,176,777,212,0,18,23,-15,-7],
    [12.5,585,112,715,369,0,18,46,-18,-10],
    [13.02,551,89,662,450,-1,17,42,-14,-8],
    [13.42,516,80,614,474,-2,16,46,-2,0],
    [13.74,493,91,584,484,-2,16,27,5,6],
    [14,494,132,581,475,-1,16,14,6,7],
    [14.5,516,161,621,387,0,18,34,-5,-3],
    [15.15,544,156,671,370,0,19,42,-5,-2],
    [15.6,548,149,685,365,0,20,36,2,2],
    [16,543,106,676,318,0,21,32,-8,2],
    [16.5,532,11,658,242,0,22,43,-13,4],
    [17,509,-32,641,322,0,24,74,-10,2],
    [17.5,483,-21,625,387,0,23,64,-4,1],
    [18,466,32,617,467,0,21,36,3,-1],
    [18.5,454,57,625,454,0,19,52,-4,-1],
    [19,448,86,638,453,1,17,53,-4,1],
    [19.7,452,131,648,472,1,16,50,-1,4]
  ],
  [
    [19.7,134,247,134,247,0,26,-32,-49],
    [20,-70,277,226,282,0,23,-38,-48],
    [20.5,-318,337,325,244,2,17,-52,-34],
    [21,-442,400,382,170,2,12,-68,11],
    [21.3,-459,434,386,175,3,10,-74,53],
    [21.5,-451,454,398,184,3,9,-68,83],
    [22,-371,499,445,196,3,9,-45,96],
    [22.5,-239,533,492,205,3,9,-26,91],
    [23,-71,560,555,205,3,9,-11,82],
    [23.5,121,589,549,215,4,10,0,72],
    [24,332,619,474,231,4,10,8,63],
    [24.5,555,645,428,249,4,11,13,59],
    [25,788,669,465,267,4,12,16,57],
    [25.5,1023,690,510,278,3,12,18,59],
    [26,1253,706,509,292,3,13,19,66],
    [26.7,1560,718,538,307,3,14,21,82],
    [27.5,1845,706,672,269,3,16,29,91],
    [28,1986,678,791,239,3,17,39,88],
    [28.5,2095,630,860,180,3,18,52,79],
    [29,2155,564,864,110,3,19,64,55],
    [29.3,2159,515,841,65,3,20,68,31],
    [29.5,2141,480,822,41,3,21,65,4],
    [30,2036,393,703,61,3,24,46,-27],
    [30.5,1839,314,694,99,4,26,31,-31],
    [31,1544,249,671,98,3,28,16,-24],
    [31.5,1157,212,565,192,2,29,1,-17],
    [32,732,221,578,267,1,28,-15,-18],
    [32.5,325,277,558,271,0,26,-30,-24],
    [33.1,-42,365,357,182,1,23,-44,-33]
  ]
];

// Natural cubic splines keep both velocity and acceleration continuous through
// each pass. Solve for the second derivatives once, separately for every cut.
function spline(rows) {
  const times=rows.map(row=>row[0]);
  const dt=times.slice(1).map((t,i)=>t-times[i]);
  const last=rows.length-1;
  const bends=rows.map(row=>row.map(()=>0)), factors=[0];
  for(let i=1;i<last;i++){
    const a=dt[i-1], b=dt[i];
    const diag=2*(a+b)-a*factors[i-1];
    factors[i]=b/diag;
    bends[i]=rows[i].map((v,j)=>{
      const change=(rows[i+1][j]-v)/b-(v-rows[i-1][j])/a;
      return (6*change-a*bends[i-1][j])/diag;
    });
  }
  for(let i=last-1;i>0;i--){
    bends[i]=bends[i].map((v,j)=>v-factors[i]*bends[i+1][j]);
  }
  return t=>{
    let i=0;
    while(i<last-1 && t>times[i+1])i++;
    const h=dt[i], b=(t-times[i])/h, a=1-b;
    const values=rows[i].map((v,j)=>a*v+b*rows[i+1][j]+h*h/6*(
      (a*a*a-a)*bends[i][j]+(b*b*b-b)*bends[i+1][j]));
    const velocity=j=>(rows[i+1][j]-rows[i][j])/h+h/6*(
      (1-3*a*a)*bends[i][j]+(3*b*b-1)*bends[i+1][j]);
    return {values,vx:velocity(1),vy:velocity(2)};
  };
}
const paths=tracks.map(spline);
const rad=Math.PI/180;
const {sin,cos}=Math;

// Rotate a pair of orthogonal axes about the third axis.
function rotate(a,b,angle){
  const c=cos(angle),s=sin(angle);
  return [a.map((v,i)=>c*v+s*b[i]),b.map((v,i)=>c*v-s*a[i])];
}

function attitude(shot,vx,vy,roll,angle,bank,yaw){
  if(shot===1){
    // A multirotor can translate without yawing. Tilt the rotor plane first,
    // then turn the body within that plane, independently of its velocity.
    const lean=bank-roll;
    const lateral=[cos(lean),sin(lean),0];
    const forward=[sin(lean)*sin(angle),-cos(lean)*sin(angle),cos(angle)];
    const up=[sin(lean)*cos(angle),-cos(lean)*cos(angle),-sin(angle)];
    const [right,nose]=rotate(lateral,forward,yaw);
    return {right,nose,up};
  }
  // The nose follows the tangent in the sky, independent of how fast the
  // camera is panning. A positive approach angle points toward the viewer.
  const heading=Math.atan2(vy,vx)-roll;
  const x=cos(heading),y=sin(heading);
  const nose=[x*cos(angle),y*cos(angle),sin(angle)];
  const across=[-y,x,0], vertical=[x*sin(angle),y*sin(angle),-cos(angle)];
  const [right,up]=rotate(across,vertical,bank);
  return {right,nose,up};
}

export function flight(t, aspect) {
  const shot=t<10.3 ? 0 : t<19.7 ? 1 : 2;
  const {values,vx,vy}=paths[shot](t);
  const [,px,py,frameX,frameY,rollDeg,size,angle,bank,yaw=0]=values;
  const roll=rollDeg*rad+.002*sin(5*t);
  // Apply hand-held motion to the framing only. Recover the camera origin
  // from that framing so the aircraft never jitters against the clouds.
  const x=frameX-1.4*sin(13*t)-.64*sin(26*t);
  const y=frameY-1.4*cos(9*t)-.73*sin(23*t);
  const pan=px-640-(x-640)*cos(roll)+(y-360)*sin(roll);
  const tilt=py-360-(x-640)*sin(roll)-(y-360)*cos(roll);
  const w=Math.min(1280,720*aspect), h=w/aspect;
  const follow=Math.max(0,1-w/1180);
  const cx=Math.max(w/2,Math.min(1280-w/2,640+(x-640)*follow));
  const cy=Math.max(h/2,Math.min(720-h/2,360+(y-360)*(1-h/720)));
  return {shot,pan,tilt,roll,w,h,cx,cy,x,y,size,
    ...attitude(shot,vx,vy,roll,angle*rad,bank*rad,yaw*rad)};
}
