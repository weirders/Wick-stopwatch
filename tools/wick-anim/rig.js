// Wick as a puppet. Every moving part is a group {m: matrix or fn(u), a: alpha, k: children}; u runs from 0 to 1 over the clip.
const A=require('../art.js'),{mul,I}=require('./lib.js');
const {P,F,L,C,E,G,INK,heart,drop,mouth,lid,eye}=A,SK='#f6dcc3',SH='#dfaf9a',CREAM='#ffe9d2',W='#fff8ee';
const PI2=Math.PI*2,S=(u,k=1,ph=0)=>Math.sin(PI2*(k*u+ph)),val=(v,u)=>typeof v==='function'?v(u):v;
const ez=t=>t*t*(3-2*t);
// key([[time,value],...]): eased between points. A 3rd entry: 'o' overshoot, 'l' linear, 'h' hold then jump
const key=pts=>u=>{if(u<=pts[0][0])return pts[0][1];for(let i=1;i<pts.length;i++)if(u<=pts[i][0]){const [a,x]=pts[i-1],[b,y,m]=pts[i],t=(u-a)/(b-a||1);const e=m==='l'?t:m==='h'?(t<1?0:1):m==='o'?1+2.7*(t-1)**3+1.7*(t-1)**2:ez(t);return x+(y-x)*e}return pts[pts.length-1][1]};
// g({x,y,r,s,sx,sy,kx,at:[px,py]}, children): r in degrees, kx skew in degrees, at = pivot. All may be functions.
const g=(o,...k)=>{const m=u=>{const v=n=>val(o[n],u),[px,py]=o.at||[0,0],r=(v('r')||0)*Math.PI/180,s=v('s')??1,sx=(v('sx')??1)*s,sy=(v('sy')??1)*s,t=Math.tan((v('kx')||0)*Math.PI/180),c=Math.cos(r),q=Math.sin(r);
  return mul(mul([1,0,0,1,(v('x')||0)+px,(v('y')||0)+py],mul([c,q,-q,c,0,0],mul([1,0,t,1,0,0],[sx,0,0,sy,0,0]))),[1,0,0,1,-px,-py])};
  const an=['x','y','r','s','sx','sy','kx'].some(n=>typeof o[n]==='function'),any=['x','y','r','s','sx','sy','kx'].some(n=>o[n]!==undefined);
  return{m:an?m:any?m(0):undefined,a:o.a,cond:o.cond,lvl:o.lvl,k}};
const blinkAt=(...ts)=>u=>{let s=1;for(const t of ts){const d=Math.abs(((u-t+1.5)%1)-.5);if(d<.022*blinkAt.k)s=Math.min(s,.16+.84*d/(.022*blinkAt.k))}return s};blinkAt.k=1;
const flameArt=(a,b)=>[`<path d="M0 0C-19 0 -21 -17 -13 -26C-9 -31 -8 -36 -9 -41C-1 -39 2 -34 4 -29C7 -31 8 -34 8 -36C18 -26 21 0 0 0Z" fill="${a}" stroke="${INK}" stroke-width="5.5"/>`,F('M0 -3C-9 -3 -10 -12 -5 -17C-3 -20 -2 -22 -2 -25C5 -21 11 -3 0 -3Z',b)];
const FL={normal:['#ff9d2e','#ffe27a'],ember:['#d9663a','#ffb45c'],bright:['#ffc23a','#fff6c4'],blue:['#6fa8dc','#cfeaff'],red:['#ee3b2f','#ffb02e'],pink:['#ff5d86','#ffc4cf'],green:['#5dbb63','#d5f5a8']};
// flame({kind,size,sy,lean,k}): k = flickers per clip (whole number, so loops close)
function flame(o={}){const {kind='normal',size=1,k=3,lean=0,lvl=0,heartShape,a}=o,[c1,c2]=FL[kind];const [f1,f2]=flameArt(c1,c2);
 const sz=u=>val(size,u),fl=u=>S(u,k)*.05+S(u,k*2,.3)*.035;
 if(heartShape)return g({a},g({x:100,y:58,s:u=>sz(u)*(1+.07*S(u,k))},heart(0,-22,1.9,c1,3)+heart(0,-21,.9,c2)));
 return g({a,lvl:lvl?[1,lvl,100,58]:undefined},g({x:100,y:58,sx:u=>sz(u)*(1-fl(u)),sy:u=>sz(u)*(1+fl(u)*1.6),kx:u=>-val(lean,u)+S(u,k,.15)*5},f1,g({sx:u=>1+S(u,k*2,.6)*.1,sy:u=>1+S(u,k,.4)*.14,kx:u=>S(u,k*2,.1)*5},f2)))}
// one eye, both kinds of face. at centre x,y
function eyeN(side,o){const [x,y,r]=side<0?[78,120,17]:[121,118,14],kind=o.eyes||'open',look=o.look||[0,0],bl=o.blink;
 if(kind==='closed')return eye('white',x,y,r,'sleepy',side,SK);
 if(kind==='joy')return L(`M${x-r+1} ${y+6}Q${x} ${y-r-1} ${x+r-1} ${y+6}`);
 if(kind==='squint')return side<0?L(`M${x-9} ${y-9}L${x+9} ${y}L${x-9} ${y+9}`):L(`M${x+8} ${y-8}L${x-8} ${y}L${x+8} ${y+8}`);
 if(kind==='heart')return g({at:[x,y],s:u=>1+.08*S(u,o.beat||2)},eye('white',x,y,r,'love',side,SK));
 const R=kind==='wide'?r*1.18:r,pr=kind==='wide'?.22:kind==='star'?0:.5,[lx,ly]=look;
 const pup=pr?C(x,y,R*pr,INK)+(kind==='wide'?'':C(x-r*.17,y-r*.2,r*.17,'#fff')):P(`M${x} ${y-9}l3 6l6 1l-4 5l1 6l-6 -3l-6 3l1 -6l-4 -5l6 -1Z`,'#ff9d2e',3);
 const lids={sad:[side*22,.3],angry:[side*-24,.32],half:[0,.42],tired:[side*8,.52],doubt:side<0?[0,.44]:null}[kind];
 const cl='q'+x+kind,ring=`<circle cx="${x}" cy="${y}" r="${R}" fill="none" stroke="${INK}" stroke-width="5.5"/>`;
 return g({at:[x,y],sy:bl},C(x,y,R,'#fffaf0',5.5),g({x:u=>val(lx,u)*r*.36,y:u=>val(ly,u)*r*.36},pup),lids?`<clipPath id="${cl}"><circle cx="${x}" cy="${y}" r="${R}"/></clipPath>`+lid(x,y,R,SK,...lids,cl)+ring:null)}
const armSvg=bend=>L(`M0 0Q50 ${bend} 100 0`,INK,17)+L(`M0 0Q50 ${bend} 100 0`,SK,7);
const cache={};
function arm(side,h,o={}){const [x,y]=side<0?[52,130]:[148,130],bend=(o.bend??14)*(side<0?-1:1);
 const m=u=>{const [hx,hy]=val(h,u),dx=hx-x,dy=hy-y,l=Math.max(6,Math.hypot(dx,dy));return[dx/100,dy/100,-dy/l,dx/l,x,y]};
 const f=typeof h==='function',sv=C(0,0,8.5,SK,5);
 return[{m:f?m:m(0),k:[armSvg(bend)]},g({x:f?u=>h(u)[0]:h[0],y:f?u=>h(u)[1]:h[1]},sv,o.hold)]}
const REST=[[30,146],[170,146]];
const bodyArt=(()=>{const s=A.char('wick','happy',{bodyOnly:1});return s})();
// body without arms and feet, taken from art.js
const bodySvg=(()=>{const b='M48 80C46 64 62 58 100 58C138 58 154 64 152 80C156 105 157 135 153 154C150 168 128 172 100 172C72 172 50 168 47 154C43 135 44 105 48 80Z';
 return P(b,SK)+`<clipPath id="wb"><path d="${b}"/></clipPath><g clip-path="url(#wb)">${F('M135 50C146 100 140 150 104 176L170 180V50Z',SH)}</g>`+P('M48 78C46 64 64 57 100 57C136 57 154 64 152 78C153 88 146 90 144 82C142 78 137 80 137 86V101C137 109 126 109 126 101V90C126 84 119 84 118 88C116 93 108 92 107 87C82 90 74 86 73 92V95C73 103 63 103 62 95C61 86 57 86 56 91C54 96 48 92 48 78Z','#fff3e2',4.5)+E(100,69,36,7,'#e9b9a0')+`<path d="${b}" fill="none" stroke="${INK}" stroke-width="6"/>`})();
const WICKLINE=L('M100 70Q98 60 101 52',INK,5),foot=x=>E(x,176,15,8,SH,5.5);
const cheeks=E(59,140,8,5,'#f39a94',0,'opacity="0.75"')+E(140,138,8,5,'#f39a94',0,'opacity="0.75"');
const MOUTHS={happy:'happy',oh:'shocked',small:'sleepy',wavy:'thinking',smirk:'listening',sad:'sad',grit:'angry',grin:'love',talk:'answering'};
const mouthN=(o)=>{const k=o.mouth||'happy',s=mouth('wick',100,148,MOUTHS[k]);return o.talk?g({at:[100,146],sy:o.talk},s):o.mouthS?g({at:[100,152],s:o.mouthS},s):s};
const xmas=G('',P('M50 60C54 28 84 14 112 18C142 22 164 40 172 72C156 56 146 48 140 58Z','#d8413f',5.5)+P('M44 60Q98 44 150 58Q156 68 148 72Q98 58 50 74Q40 68 44 60Z','#fff',5)+C(172,78,10,'#fff',5));
// The puppet. o: eyes, look:[x,y] (-1..1), blink, mouth, talk, L/R hand positions, front (arms before the body), body {x,y,r,sx,sy},
// back: seen from behind, flame options, breathe (per clip), cheeks, holdL/holdR, behind, over (moves with the head), tears
function wick(o={}){const b=o.body||{},br=o.breathe??2,amp=o.amp??.018,at=[100,176];
 const L0=o.L||REST[0],R0=o.R||REST[1],fr=o.front||'',arms=[arm(-1,L0,{hold:o.holdL,bend:o.bendL??(fr.includes('L')?3:14)}),arm(1,R0,{hold:o.holdR,bend:o.bendR??(fr.includes('R')?3:14)})];
 const hats=[g({cond:2},A.cap('wick')),g({cond:3},A.nightcap('wick')),g({cond:4},xmas)];
 const swing=u=>(val(b.r,u)||0);
 return g({x:o.x??10,y:o.y??18,s:o.s??1.1},g({x:b.x,y:b.y},
  o.noFeet?null:[g({at:[78,176],y:o.stepL},foot(78)),g({at:[124,176],y:o.stepR},foot(124))],
  g({at,r:b.r,sx:u=>(val(b.sx,u)??1)*(1-amp*S(u,br)),sy:u=>(val(b.sy,u)??1)*(1+amp*S(u,br))},
   fr.includes('L')?null:arms[0],fr.includes('R')?null:arms[1],
   bodySvg,WICKLINE,
   o.back?null:[g({at:[100,118]},eyeN(-1,{...o,eyes:o.eyeL||o.eyes}),eyeN(1,{...o,eyes:o.eyeR||o.eyes})),
   o.cheeks===false?null:cheeks,mouthN(o)],
   o.tears?[0,.5].map((p,i)=>g({x:i?130:68,y:u=>146+22*((u*o.tears+p)%1),s:u=>{const q=(u*o.tears+p)%1;return q<.2?q*5:1},a:u=>{const q=(u*o.tears+p)%1;return q>.75?(1-q)*4:1}},drop(0,0,1))):null,
   o.over,
   o.noFlame?null:g({cond:1},flame({lean:u=>swing(u)*1.2,...(o.flame||{})})),hats,
   fr.includes('L')?arms[0]:null,fr.includes('R')?arms[1]:null)))}
// ---- glyphs ----
const Z=(c=CREAM)=>L('M-6 -7H6L-6 7H6',c,4.5),QM=(c=CREAM)=>L('M-7 -8C-7 -18 8 -18 8 -8C8 -1 0 -2 0 6',c,6)+C(0,15,3.8,c),EX=(c=CREAM)=>L('M0 -16V2',c,8)+C(0,13,4.5,c),
 check=(c='#7ed48a',w=8)=>L('M-13 0L-4 10L14 -11',c,w),cross=(c='#f0415e',w=8)=>L('M-10 -10L10 10M10 -10L-10 10',c,w),
 note=(c=CREAM)=>L('M4 8V-14L14 -10',c,4.5)+E(-1,9,6,4.5,c),star=(r,c)=>{let d='';for(let i=0;i<10;i++){const a=i/10*PI2-PI2/4,q=i%2?r*.45:r;d+=(i?'L':'M')+(Math.cos(a)*q).toFixed(1)+' '+(Math.sin(a)*q).toFixed(1)}return F(d+'Z',c)};
// n things that rise and fade, evenly spread over the loop
const rise=(art,o)=>Array.from({length:o.n||3},(_,i)=>{const p=u=>((u*(o.k||1)+i/(o.n||3))%1);return g({x:u=>o.x+(o.dx||0)*p(u)+(o.wob??6)*S(p(u),1.5,i*.3),y:u=>o.y-(o.dy??50)*p(u),s:u=>(o.s0??.5)+((o.s1??1.1)-(o.s0??.5))*p(u),r:o.spin?u=>S(p(u),1)*o.spin:undefined,a:u=>{const q=p(u);return Math.min(1,q*6,(1-q)*3.5)}},typeof art==='function'?art(i):art)});
const pop=(t0,t1=1.01,d=.06)=>u=>u<t0||u>t1?0:Math.min(1,u<t0+d?1.15*(u-t0)/d:u<t0+d*1.8?1.15-.15*(u-t0-d)/(d*.8):1)*(u>t1-d?Math.max(0,(t1-u)/d):1);
module.exports={...A,S,key,g,blinkAt,flame,wick,arm,REST,Z,QM,EX,check,cross,note,star,rise,pop,val,SK,SH,CREAM,W,PI2,ez};
