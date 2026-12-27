// Original characters for the StopWatch. Everything is plain SVG shapes: flat fills, one ink line.
const INK='#1d1019', TEAR='#8fd3ee';
let uid=0; const id=p=>p+(++uid);
const P=(d,f,sw=6,x='')=>`<path d="${d}" fill="${f}" stroke="${INK}" stroke-width="${sw}" stroke-linejoin="round" stroke-linecap="round" ${x}/>`;
const F=(d,f,x='')=>`<path d="${d}" fill="${f}" ${x}/>`;
const L=(d,c=INK,sw=6,x='')=>`<path d="${d}" fill="none" stroke="${c}" stroke-width="${sw}" stroke-linecap="round" stroke-linejoin="round" ${x}/>`;
const C=(x,y,r,f,sw=0,e='')=>`<circle cx="${x}" cy="${y}" r="${r}" fill="${f}" ${sw?`stroke="${INK}" stroke-width="${sw}"`:''} ${e}/>`;
const E=(x,y,a,b,f,sw=0,e='')=>`<ellipse cx="${x}" cy="${y}" rx="${a}" ry="${b}" fill="${f}" ${sw?`stroke="${INK}" stroke-width="${sw}"`:''} ${e}/>`;
const G=(t,s,c='')=>`<g ${t?`transform="${t}"`:''} ${c?`class="${c}"`:''}>${s}</g>`;
const heart=(x,y,s,f,sw=0)=>G(`translate(${x} ${y}) scale(${s})`,`<path d="M0 9C-14 -1 -10 -12 -4 -11C-1 -11 0 -8 0 -6C0 -8 1 -11 4 -11C10 -12 14 -1 0 9Z" fill="${f}" ${sw?`stroke="${INK}" stroke-width="${sw}" stroke-linejoin="round"`:''}/>`);
const drop=(x,y,s=1)=>G(`translate(${x} ${y}) scale(${s})`,P('M0 -10C5 -2 7 2 7 6A7 7 0 0 1 -7 6C-7 2 -5 -2 0 -10Z',TEAR,3),'drip');
const T=(x,y,s,t,f='#fff',w=800,a='middle')=>`<text x="${x}" y="${y}" font-size="${s}" font-weight="${w}" fill="${f}" text-anchor="${a}" font-family="Grandstander, 'Comic Sans MS', sans-serif">${t}</text>`;

const MOODS=['happy','sleepy','thinking','listening','shocked','sad','angry','love'];
const CH={
 wick:{name:'Wick',skin:'#f6dcc3',shade:'#dfaf9a',ground:'#3d2347',glow:'#6d3050',dark:'#000',text:'#ffe9d2',acc:'#ff9d2e',face:[100,118]},
 nub:{name:'Nub',skin:'#fbf4e6',shade:'#d9cdbf',ground:'#f0959a',glow:'#8a3547',dark:'#000',text:'#2a111b',acc:'#ff7d8b',face:[100,96]},
 peep:{name:'Peep',skin:'#58b5a6',shade:'#3a8b83',ground:'#edc53f',glow:'#59491a',dark:'#000',text:'#241c08',acc:'#f4cf45',face:[100,98]}};

function lid(cx,cy,r,skin,ang,drop,clip){ // skin-coloured eyelid
 return `<g clip-path="url(#${clip})"><g transform="rotate(${ang} ${cx} ${cy})"><rect x="${cx-r*2}" y="${cy-r*3}" width="${r*4}" height="${r*2+drop*2*r}" fill="${skin}"/><path d="M${cx-r*2} ${cy-r+drop*2*r}H${cx+r*2}" stroke="${INK}" stroke-width="5"/></g></g>`}
function eye(kind,cx,cy,r,m,side,skin){
 if(m==='sleepy')return L(`M${cx-r} ${cy}Q${cx} ${cy+r*.95} ${cx+r} ${cy}`)+(kind==='one'?L(`M${cx-r*.6} ${cy+r*.55}l-5 8M${cx} ${cy+r*.62}v9M${cx+r*.6} ${cy+r*.55}l5 8`,INK,5):'');
 if(m==='shocked')r*=1.18;
 const c=id('e');let s=`<clipPath id="${c}"><circle cx="${cx}" cy="${cy}" r="${r}"/></clipPath>`;
 let dx=0,dy=0; if(m==='thinking'){dx=.32;dy=-.34} if(m==='listening'){dx=.38} if(m==='sad'){dy=.22}
 const px=cx+dx*r,py=cy+dy*r;
 if(kind==='ink'){
  s+=C(cx,cy,r,INK);
  if(m==='love')s+=heart(cx,cy+1,r*.068,'#ff5d74');
  else if(m==='shocked')s+=C(cx,cy,r*.72,'#fff')+C(cx,cy,r*.26,INK);
  else s+=C(cx+dx*r*.7-r*.28,cy+dy*r*.7-r*.3,r*.34,'#fff')+C(cx+dx*r*.7+r*.32,cy+dy*r*.7+r*.36,r*.16,'#fff');
 }else{
  s+=C(cx,cy,r,'#fffaf0',5.5);
  if(m==='love')s+=heart(cx,cy+1,r*.07,'#f0415e');
  else{const pr=m==='shocked'?.2:kind==='one'?.56:.5;
   if(kind==='one')s+=C(px,py,r*pr,'#e8642c',0)+C(px,py,r*pr*.62,INK);else s+=C(px,py,r*pr,INK);
   if(m!=='shocked')s+=C(px-r*.17,py-r*.2,r*.17,'#fff');}
 }
 if(m==='sad')s+=lid(cx,cy,r,skin,kind==='one'?0:side*22,.3,c);
 if(m==='angry')s+=lid(cx,cy,r,skin,kind==='one'?0:side*-24,kind==='one'?.36:.32,c);
 if(m==='thinking'&&side===-1&&kind!=='one')s+=lid(cx,cy,r,skin,0,.4,c);
 if(['sad','angry','thinking'].includes(m)&&kind!=='ink')s+=`<circle cx="${cx}" cy="${cy}" r="${r}" fill="none" stroke="${INK}" stroke-width="5.5"/>`;
 return G('',s,['happy','listening','answering'].includes(m)?'blink':'');
}
function mouth(k,x,y,m){
 const teeth=k==='peep', g=k==='nub'?'#c94f63':'#a5304a';
 const w=k==='peep'?24:k==='nub'?15:17;
 switch(m){
 case'happy':return k==='peep'?P(`M${x-w} ${y-4}Q${x} ${y+4} ${x+w} ${y-4}Q${x+w-3} ${y+18} ${x} ${y+18}Q${x-w+3} ${y+18} ${x-w} ${y-4}Z`,g,5)+P(`M${x-14} ${y+16}l3 -11l7 11Z`,'#fff',3)+P(`M${x+6} ${y+17}l5 -12l5 9Z`,'#fff',3)
   :k==='nub'?L(`M${x-w} ${y}Q${x-2} ${y+14} ${x+w} ${y-3}`)+P(`M${x+2} ${y+7}v8q4 3 7 -1v-9Z`,'#ffd76b',3)
   :L(`M${x-w} ${y-2}Q${x} ${y+16} ${x+w} ${y-2}`);
 case'sleepy':return E(x+4,y+4,6,5,g,5);
 case'thinking':return L(`M${x-w*.8} ${y+4}q5 -8 10 0t10 0t8 -4`);
 case'answering':return `<g class="talk">`+P(`M${x-w*.8} ${y-2}Q${x} ${y-7} ${x+w*.8} ${y-2}Q${x+w*.7} ${y+18} ${x} ${y+18}Q${x-w*.7} ${y+18} ${x-w*.8} ${y-2}Z`,g,5.5)+E(x+1,y+12,7,4,'#ff8794')+'</g>';
 case'listening':return L(`M${x-8} ${y+3}Q${x+2} ${y+9} ${x+12} ${y+1}`);
 case'shocked':return E(x,y+8,11,14,g,5.5)+E(x,y+15,6,5,'#ff8794');
 case'sad':return L(`M${x-w} ${y+12}q${w*.5} -14 ${w} -10t${w} 11`);
 case'angry':{let s=P(`M${x-w-2} ${y+1}Q${x} ${y-6} ${x+w+2} ${y+1}L${x+w-1} ${y+16}Q${x} ${y+9} ${x-w+1} ${y+16}Z`,'#fff',5);for(const i of[-.5,0,.5])s+=L(`M${x+i*w*1.1} ${y-2}v13`,INK,3.5);return s+L(`M${x-w} ${y+7}Q${x} ${y+1} ${x+w} ${y+7}`,INK,3.5)}
 case'love':return P(`M${x-w-1} ${y-3}Q${x} ${y+3} ${x+w+1} ${y-3}Q${x+w-1} ${y+20} ${x} ${y+20}Q${x-w+1} ${y+20} ${x-w-1} ${y-3}Z`,g,5.5)+E(x+2,y+14,8,4.5,'#ff8794');
 }
}
function flame(m,col){
 const o={happy:['#ff9d2e','#ffe27a',1,1],sleepy:['#d9663a','#ffb45c',.42,.42],thinking:['#ffb52e','#fff0a8',.85,1.05],listening:['#ff9d2e','#ffe27a',.95,1.1],shocked:['#ffc23a','#fff6c4',.8,1.5],sad:['#6fa8dc','#cfeaff',.55,.55],angry:['#ee3b2f','#ffb02e',1.45,1.4],love:['#ff5d86','#ffc4cf',1,1],answering:['#ff9d2e','#ffe27a',1.1,1.1]}[m];
 const [a,b,sx,sy]=col?[col[0],col[1],o[2],o[3]]:o;
 let s=L('M100 70Q98 60 101 52',INK,5);
 if(m==='love')s+=G('',heart(100,36,1.9,a,3)+heart(100,37,.9,b),'flick');
 else s+=G(`translate(100 58) scale(${sx} ${sy})`,G('',`<path d="M0 0C-19 0 -21 -17 -13 -26C-9 -31 -8 -36 -9 -41C-1 -39 2 -34 4 -29C7 -31 8 -34 8 -36C18 -26 21 0 0 0Z" fill="${a}" stroke="${INK}" stroke-width="${(5.5/Math.max(sx,sy)).toFixed(1)}" stroke-linejoin="round"/>`+F('M0 -3C-9 -3 -10 -12 -5 -17C-3 -20 -2 -22 -2 -25C5 -21 11 -3 0 -3Z',b),'flick'));
 if(m==='sleepy')s+=L('M100 34q-7 -7 0 -13t0 -13','#a893a8',4);
 return s;
}
const arm=(x,y,h,skin,bend=0)=>{const mx=(x+h[0])/2+bend,my=(y+h[1])/2+10,d=`M${x} ${y}Q${mx} ${my} ${h[0]} ${h[1]}`;return L(d,INK,17)+L(d,skin,7)+C(...h,8.5,skin,5)+C(...h,5,skin)};
const REST={wick:[[30,146],[170,146]],nub:[[34,136],[166,136]],peep:[[24,136],[176,136]]};
// k character, m mood, o:{hands:[[x,y],[x,y]], hat, back(arms behind)}
function char(k,m,o={}){
 const c=CH[k],skin=k==='peep'&&m==='angry'?'#d9574a':k==='peep'&&m==='sad'?'#6f9fc4':k==='peep'&&m==='love'?'#e98aa6':c.skin;
 const shade=k==='peep'&&m==='angry'?'#a93a3a':k==='peep'&&m==='sad'?'#4f7ba3':k==='peep'&&m==='love'?'#c4637f':c.shade;
 const [fx,fy]=c.face,h=o.hands||REST[k],cl=id('b');let s='',b;
 if(k==='wick'){
  b='M48 80C46 64 62 58 100 58C138 58 154 64 152 80C156 105 157 135 153 154C150 168 128 172 100 172C72 172 50 168 47 154C43 135 44 105 48 80Z';
  s+=E(78,176,15,8,shade,5.5)+E(124,176,15,8,shade,5.5);
  s+=arm(50,130,h[0],skin)+arm(150,130,h[1],skin);
  s+=P(b,skin)+`<clipPath id="${cl}"><path d="${b}"/></clipPath><g clip-path="url(#${cl})">${F('M135 50C146 100 140 150 104 176L170 180V50Z',shade)}</g>`;
  s+=P('M48 78C46 64 64 57 100 57C136 57 154 64 152 78C153 88 146 90 144 82C142 78 137 80 137 86V101C137 109 126 109 126 101V90C126 84 119 84 118 88C116 93 108 92 107 87C82 90 74 86 73 92V95C73 103 63 103 62 95C61 86 57 86 56 91C54 96 48 92 48 78Z','#fff3e2',4.5);
  s+=E(100,69,36,7,'#e9b9a0')+`<path d="${b}" fill="none" stroke="${INK}" stroke-width="6"/>`;
  if((!o.hat||o.flame)&&!o.bodyOnly)s+=flame(m,o.flame);
 }else if(k==='nub'){
  b='M100 50C84 34 42 36 38 76C36 100 49 114 53 134C56 154 58 180 72 180C86 180 84 150 100 150C116 150 114 180 128 180C142 180 144 154 147 134C151 114 164 100 162 76C158 36 116 34 100 50Z';
  s+=arm(53,118,h[0],skin)+arm(147,118,h[1],skin);
  s+=P(b,skin)+`<clipPath id="${cl}"><path d="${b}"/></clipPath><g clip-path="url(#${cl})">${F('M146 30C156 80 134 120 132 190H180V30Z',shade)}${F('M84 190C90 150 86 160 80 190Z',shade)}</g>`;
  s+=F('M133 50C140 47 148 53 146 60C143 65 138 61 134 62C128 62 127 53 133 50Z','#8a5a3c');
  if(!o.hat)s+=P('M80 45C74 33 84 24 92 30C94 18 110 18 111 30C121 25 128 36 121 45C112 52 107 46 100 54C93 46 88 52 80 45Z','#f0758a',5)+F('M88 35q4 -5 8 -1','none')+L('M89 38q2 -4 6 -4','#ffc0c8',4);
  s+=L('M56 62Q60 52 70 50','#fff',6);
  if(m==='shocked'||m==='angry')s+=L('M62 122l8 -7l3 9l9 -5',INK,3.5);
 }else{
  b='M100 40C112 32 118 44 128 42C140 40 142 54 152 60C164 66 158 78 164 90C171 102 162 110 164 122C164 136 152 138 146 150C138 164 124 158 112 166C102 172 94 162 82 164C68 166 62 154 52 146C40 140 42 128 36 118C30 106 38 98 36 86C35 72 48 70 54 58C60 44 72 50 80 42C88 34 92 44 100 40Z';
  const hn=(x,f)=>G(f?'translate(200 0) scale(-1 1)':'',P('M62 58C46 52 40 36 46 20C52 32 64 34 78 46Z','#fff0c9',5.5)+F('M48 30q8 10 20 17l-4 5C54 48 48 40 48 30Z','#d8ae6a'));
  s+=E(76,172,17,9,shade,5.5)+E(126,172,17,9,shade,5.5)+arm(42,120,h[0],skin)+arm(158,120,h[1],skin);
  if(!o.hat)s+=hn(0)+hn(0,1);
  s+=P(b,skin)+`<clipPath id="${cl}"><path d="${b}"/></clipPath><g clip-path="url(#${cl})">${F('M142 30C160 90 140 140 86 170L180 180V30Z',shade)}</g>`+`<path d="${b}" fill="none" stroke="${INK}" stroke-width="6"/>`;
  s+=C(56,124,4.5,shade)+C(66,136,3,shade)+C(62,72,3.5,shade);
 }
 if(o.bodyOnly)return s;
 if(o.eyesOnly||o.mouthOnly)s='';
 if(k==='wick'&&!o.mouthOnly)s+=eye('white',fx-22,fy+2,17,m,-1,skin)+eye('white',fx+21,fy,14,m,1,skin)+(m!=='sleepy'?L(`M${fx-31} ${fy+25}q7 5 14 2`,shade,4):'');
 if(k==='nub')s+=eye('ink',fx-24,fy-2,18,m,-1,skin)+eye('ink',fx+22,fy+1,13.5,m,1,skin);
 if(k==='peep')s+=eye('one',fx,fy-6,30,m,-1,skin);
 if(o.eyesOnly)return s+(m==='sad'?drop(fx-32,fy+29,1.1)+drop(fx+30,fy+25,.9):'');
 const my=k==='wick'?fy+30:k==='nub'?fy+26:fy+37;
 s+=mouth(k,fx+(k==='nub'?-1:0),my,m);
 const ck=(x,y)=>E(x,y,8,5,k==='peep'?'#e98aa6':'#f39a94',0,'opacity=".75"');
 if(['happy','love','sleepy','listening','answering'].includes(m))s+=k==='wick'?ck(fx-41,fy+22)+ck(fx+40,fy+20):k==='nub'?ck(fx-43,fy+22)+ck(fx+39,fy+21):ck(fx-42,fy+24)+ck(fx+42,fy+24);
 if(o.mouthOnly)return s;
 if(m==='sad')s+=k==='peep'?drop(fx-24,fy+34,1.2)+drop(fx+27,fy+42,.9):drop(fx-32,fy+29,1.1)+drop(fx+30,fy+25,.9);
 if(o.hat)s+=o.hat;
 return G('',s,'bob');
}
// bits floating beside the head, per mood
function extra(k,m,c='#fff'){
 if(m==='sleepy')return T(166,62,26,'z',c)+T(182,42,34,'z',c);
 if(m==='thinking')return C(158,50,4,c)+C(167,36,6,c)+C(163,16,9,c);
 if(m==='listening')return L('M176 78q9 14 0 28',c,5)+L('M187 70q14 22 0 44',c,5);
 if(m==='shocked')return L('M28 62l-14 -8M36 44l-9 -13M172 62l14 -8M164 44l9 -13',c,6);
 if(m==='angry')return L('M158 34l5 10l10 -4M182 40l-3 10l9 6M160 60l8 -6l6 9M20 74q-7 -7 0 -14t0 -14M36 62q-7 -7 0 -14t0 -14','#ff7a5c',5);
 if(m==='love')return heart(24,60,1,'#ff5d74',3)+heart(180,48,1.3,'#ff5d74',3)+heart(172,82,.7,'#ff5d74',4);
 return '';
}
const svg=(vb,s,w,label)=>`<svg viewBox="${vb}" ${w} role="img" aria-label="${label}">${s}</svg>`;
// round-screen wrapper in 240 units
function disc(bg,inner){const c=id('d');return `<clipPath id="${c}"><circle cx="120" cy="120" r="116"/></clipPath>`+C(120,120,119,'#0c080c')+`<g clip-path="url(#${c})">${`<rect width="240" height="240" fill="${bg}"/>`}${inner}</g>`}
const floor=(k,x=120,y=206,rx=74)=>E(x,y,rx,13,'#000',0,'opacity=".38"');
function faceDisc(k,m){const c=CH[k];
 if(k==='peep'){const z=2.12;return disc(m==='angry'?'#d9574a':m==='sad'?'#6f9fc4':m==='love'?'#e98aa6':c.skin,G(`translate(${120-100*z} ${120-(m==='love'||m==='happy'||m==='angry'||m==='shocked'||m==='sad'?103:100)*z}) scale(${z})`,char(k,m)))}
 return disc(c.dark,C(120,122,94,c.glow)+floor(k)+G('translate(22 24) scale(.98)',char(k,m)+extra(k,m,c===CH.wick?'#ffe9d2':'#ffd9dc')))}

// ---- props ----
const bulb=(x,y,s,on=1)=>G(`translate(${x} ${y}) scale(${s})`,(on?C(0,0,36,'#ffd95c',0,'opacity=".22"'):'')+P('M-9 18C-10 10 -20 6 -20 -6A20 20 0 0 1 20 -6C20 6 10 10 9 18Z',on?'#ffd95c':'#5a4a58',5)+P('M-9 18H9V28Q0 34 -9 28Z','#a79aa6',5)+L('M-7 -4l4 6l3 -6l3 6l4 -6',on?'#e8842c':INK,3)+(on?L('M-12 -10q3 -7 9 -8','#fff',4):''));
const cap=(k)=>{ // winged cap for Hermes mode
 const y=k==='wick'?64:k==='nub'?50:52,wing=G('',P('M0 0C6 -20 22 -30 40 -30C36 -24 36 -22 40 -18C34 -16 33 -13 35 -9C28 -9 26 -5 26 -1C16 4 6 6 0 0Z','#fff',4.5)+L('M10 -6Q18 -16 28 -20',INK,3));
 return G(`translate(0 ${y-52})`,G('translate(142 48)',wing)+G('translate(58 48) scale(-1 1)',wing)+P('M52 54C52 22 76 12 100 12C124 12 148 22 148 54Q100 42 52 54Z','#4f7fe0',5.5)+P('M44 56Q100 38 156 56Q160 64 152 66Q100 50 48 66Q40 64 44 56Z','#f4c94e',5)+C(100,12,6,'#f4c94e',4.5))};
const nightcap=k=>{const y=k==='wick'?64:k==='nub'?50:54;return G(`translate(0 ${y-54})`,P('M50 58C54 26 84 10 116 14C146 18 168 36 172 66C158 52 146 46 140 56Z','#7a68c4',5.5)+L('M84 26q10 14 8 30M118 16q6 18 2 38','#a596e6',7)+P('M44 58Q98 42 150 56Q156 66 148 70Q98 56 50 72Q40 66 44 58Z','#fff',5)+C(172,72,10,'#fff',5))};
const spark=(x,y,s,m='happy')=>{ // small ember friend: Claude
 let d='';for(let i=0;i<14;i++){const a=i/14*Math.PI*2,r=i%2?17:27;d+=(i?'L':'M')+(Math.cos(a)*r).toFixed(1)+' '+(Math.sin(a)*r).toFixed(1)}
 return G(`translate(${x} ${y}) scale(${s})`,G('',P(d+'Z','#e8793f',5.5)+E(-7,-2,3.2,5,INK)+E(7,-2,3.2,5,INK)+L('M-6 7q6 6 12 0',INK,3.5),'flick'))};
const place=(k,m,x,y,s,scr={})=>{ // scr.hands in screen coords
 const o={...scr};if(scr.hands)o.hands=scr.hands.map((p,i)=>p?[(p[0]-x)/s,(p[1]-y)/s]:REST[k][i]);
 return G(`translate(${x} ${y}) scale(${s})`,char(k,m,o)+(scr.x?extra(k,m,scr.x):''))};
const ACTS=[['lights','Switching the lights'],['garage','Lifting the garage door'],['map','Lost in the map'],['claude','Chatting with Claude'],['hermes','Being Hermes'],['fetch','Fetching from your devices'],['charge','Charging'],['timer','Timing something']];
function act(k,a){const c=CH[k],bg=c.dark,g=c.glow,sq=k==='wick'?10:0;
 switch(a){
 case'lights':return disc(bg,F('M64 26L-10 240H190L98 26Z','#ffd95c','opacity=".2"')+L('M80 0V30',INK,5)+bulb(80,52,1.05)+L('M184 0V94','#cdbfca',4)+floor(k,122,212)+place(k,'happy',42,70,.74,{hands:[null,[184,100]]})+C(184,112,6,'#f0415e',4));
 case'garage':{let s=`<rect x="22" y="30" width="196" height="190" fill="#e0b48c" stroke="${INK}" stroke-width="6"/><rect x="42" y="62" width="156" height="150" fill="#2a1a26" stroke="${INK}" stroke-width="6"/>`;
  s+=F('M60 212Q62 186 84 184L94 168H146L156 184Q178 186 180 212Z','#53394e')+C(74,198,6,'#ffd95c')+C(166,198,6,'#ffd95c');
  s+=P('M42 44H198V82H42Z','#c8566a',6)+L('M46 63H194',INK,4)+`<rect x="0" y="212" width="240" height="30" fill="#4b3444"/>`+L('M0 212H240');
  return disc(g,s+floor(k,120,220,56)+place(k,k==='nub'?'angry':'shocked',k==='wick'?56:56,k==='wick'?98:98,.64,{hands:[[62,88],[178,88]],flame:0}))}
 case'map':return disc(bg,C(120,120,94,g)+T(50,72,40,'?',c.acc)+T(196,66,32,'?',c.acc)+floor(k,120,214)+place(k,'thinking',46,30,.74,{hands:[[50,162],[190,162]]})+P('M52 150L86 140L120 150L154 140L188 150V208L154 198L120 208L86 198L52 208Z','#f3d9a0',5.5)+F('M86 143L120 152V204L86 195ZM154 143L185 152V204L154 195Z','#ddb878')+L('M66 190q14 -22 30 -12t30 -10t22 -2','#c8566a',5,'stroke-dasharray="2 10"')+L('M160 160l12 12M172 160l-12 12','#e0343f',6)+C(50,164,7,c.skin,5)+C(190,164,7,c.skin,5));
 case'claude':return disc('#3a1a18',C(120,120,98,'#7c3324')+floor(k,86,212,56)+place(k,'answering',18,74,.72,{hands:[null,[144,146]]})+E(182,210,24,7,'#000',0,'opacity=".38"')+spark(182,172,1.15)+P('M92 26H188Q202 26 202 40V66Q202 80 188 80H168L172 98L148 80H92Q78 80 78 66V40Q78 26 92 26Z','#fff8ee',5.5)+C(116,53,6,'#e8793f')+C(140,53,6,'#e8793f')+C(164,53,6,'#e8793f'));
 case'hermes':return disc('#121a38',C(120,120,98,'#2b3f86')+E(44,182,26,11,'#dfe8ff')+E(66,190,26,11,'#dfe8ff')+E(200,190,30,12,'#dfe8ff')+E(178,198,24,10,'#dfe8ff')+L('M14 92h22M8 112h20M18 132h14','#8fb0ff',6)+G('rotate(8 120 120)',place(k,'love',46,44,.76,{hat:cap(k),hands:[[62,176],[206,112]]})+P('M194 86L230 92L224 116L188 110Z','#fff8ee',5)+L('M195 88l14 14l20 -8',INK,4)));
 case'fetch':return disc('#000',C(120,120,98,'#234650')+E(120,150,64,15,INK)+place(k,'happy',38,k==='wick'?44:38,.82,{hands:[[70,84],[170,84]]})+P('M66 160V250H174V160Z','#7fa3a0',6)+F('M150 163V250H171V163Z','#5b8283')+P('M52 146Q120 170 188 146V172Q120 196 52 172Z','#a5c4bd',6)+L('M66 166q8 3 16 4','#e6f5f0',5)+P('M74 22H166V70H74Z','#d99a5b',5.5)+P('M112 22H128V40H112Z','#f3d9a0',4)+heart(148,52,.9,'#c8566a')+L('M86 60h20',INK,4)+C(70,80,7,c.skin,5)+C(170,80,7,c.skin,5));
 case'charge':return disc('#120f22',C(120,120,96,'#2f2858')+C(50,58,3,'#fff')+C(196,84,3,'#fff')+C(64,96,2.5,'#fff')+L('M-4 214C40 226 40 190 74 196','#7ed48a',7)+floor(k,126,214)+place(k,'sleepy',42,48,.8,{hat:nightcap(k)})+T(196,56,26,'z','#cfc4ff')+T(212,36,34,'z','#cfc4ff')+P('M66 182h22v24h-22Z','#fff',5)+L('M88 189h9M88 199h9',INK,5));
 case'timer':return disc(bg,C(120,120,94,g)+L('M34 60l-12 -8M28 82H12M206 60l12 -8M212 82h14',c.acc,6)+floor(k,112,212)+place(k,'shocked',20,36,.84,{hands:[null,[180,150]]})+G('rotate(10 184 172)',P('M177 128h14v14h-14Z','#c9bcc8',5)+C(184,170,31,'#f0415e',6)+C(184,170,20,'#fffaf0',4.5)+L('M184 170V157M184 170l8 5',INK,5))+C(160,152,7,c.skin,5));
 }}
// ---- 466 screens ----
const S=466;
function scr(bg,inner){const c=id('s');return `<clipPath id="${c}"><circle cx="233" cy="233" r="233"/></clipPath>`+C(233,233,245,'#0c080c')+`<g clip-path="url(#${c})"><rect width="466" height="466" fill="${bg}"/>${inner}</g>`}
const arc=(r,a0,a1,col,w)=>{const p=a=>[233+r*Math.cos(a*Math.PI/180),233+r*Math.sin(a*Math.PI/180)].map(n=>n.toFixed(1)).join(' ');return L(`M${p(a0)}A${r} ${r} 0 ${a1-a0>180?1:0} 1 ${p(a1)}`,col,w)};
const pill=(x,y,w,t,bg,fg)=>`<rect x="${x-w/2}" y="${y-27}" width="${w}" height="54" rx="27" fill="${bg}"/>`+T(x,y+10,28,t,fg);
const SCR=[['home','Watch face'],['lights','Lights'],['garage','Garage door'],['map','Map'],['claude','Claude'],['hermes','Hermes']];
function screen(k,a){const c=CH[k],W='#fff6ea';
 const big=(m,x,y,s,o)=>place(k,m,x,y,s,o);
 switch(a){
 case'home':return scr('#000',(k==='peep'?'':C(233,336,138,c.glow))+T(233,128,92,'10:42',W,900)+T(233,166,28,'Wed 23 Dec',k==='nub'?'#ffb3ba':c.acc,700)
  +(k==='peep'?big('happy',233-175,196,1.75):E(233,436,110,16,'#000',0,'opacity=".4"')+big('happy',233-125,k==='wick'?192:206,1.25))
  +bulb(82,226,.72)+T(82,280,28,'3',W)+G('translate(384 224)',P('M-22 -2L0 -20L22 -2V22H-22Z','#c8566a',5)+L('M-12 22V6H12V22M-12 14H12',INK,4))+T(384,280,28,'shut',W));
 case'lights':return scr('#000',arc(214,140,400,'#3a2b38',18)+arc(214,140,320,'#ffd95c',18)+C(...[233+214*Math.cos(320*Math.PI/180),233+214*Math.sin(320*Math.PI/180)].map(n=>+n.toFixed(1)),17,'#fff')
  +F('M196 146L96 420H392L270 146Z','#ffd95c','opacity=".18"')+T(233,82,38,'Kitchen',W,900)+bulb(233,150,1.35)+big('happy',233-92,206,.92,{hands:[null,[312,214]]})+L('M318 116V208','#cdbfca',5)+C(318,220,9,'#f0415e',5)+T(103,300,46,'70%','#ffd95c',900)+pill(233,424,150,'Turn off','#ffd95c',INK));
 case'garage':{let s=`<rect y="318" width="466" height="150" fill="#33222e"/><rect x="93" y="104" width="280" height="216" fill="#e0b48c" stroke="${INK}" stroke-width="7"/><path d="M70 110L233 40L396 110Z" fill="#8a3f58" stroke="${INK}" stroke-width="7" stroke-linejoin="round"/><rect x="123" y="140" width="220" height="180" fill="#150c13" stroke="${INK}" stroke-width="7"/>`+P('M123 140H343V186H123Z','#c8566a',7)+L('M128 163H338',INK,5);
  return scr('#1a1220',s+E(233,322,70,10,'#000',0,'opacity=".5"')+big('shocked',233-70,k==='wick'?178:182,.7,{hands:[[166,192],[300,192]]})+T(233,372,34,'Open 12 min','#ffd95c',900)+pill(233,416,196,'Hold to shut','#f0415e','#1d0a10'))}
 case'map':return scr('#0d1414',F('M-10 300C80 250 120 330 210 300C300 270 330 340 480 300V480H-10Z','#2c5a73')+F('M-10 90C60 60 110 130 170 90C200 60 160 -10 150 -20H-10Z','#38502f')+F('M330 130C380 100 440 130 480 110V240C430 250 350 230 330 190Z','#38502f')
   +L('M-10 210C90 190 130 230 200 214C290 190 320 240 480 262M233 -10C220 90 260 130 236 214C222 270 250 320 240 480','#e8d3a4',15)+L('M120 330C150 260 180 240 233 214','#ff7d8b',7,'stroke-dasharray="2 16"')
   +G('translate(330 226)',P('M-30 0L0 -28L30 0V32H-30Z','#f3d9a0',6)+P('M-10 32V10H10V32Z','#c8566a',5))+T(330,296,28,'Home',W)
   +big('happy',28,236,.95,{hands:[null,[204,318]]})+`<rect x="136" y="46" width="194" height="54" rx="27" fill="#0b1213"/>`+T(233,84,30,'You: 1.4 km',W));
 case'claude':return scr('#000',C(233,480,300,'#7c3324')+P('M96 74H370Q394 74 394 98V176Q394 200 370 200H300L306 232L262 200H96Q72 200 72 176V98Q72 74 96 74Z','#fff8ee',7)+T(233,126,32,'Garage is shut.',INK,800)+T(233,168,32,'Want the lights off?',INK,800).replace('font-size="32"','font-size="29"')+E(190,412,80,12,'#000',0,'opacity=".35"')+big('answering',90,222,1)+spark(318,322,1.75)+T(330,404,30,'Claude',W,900));
 case'hermes':{let b='';[18,34,58,30,70,44,80,52,28,60,36,20].forEach((h,i)=>b+=L(`M${123+i*20} ${376-h/2}v${h}`,'#f4c94e',10));return scr('#000',C(233,190,186,'#2b3f86')+[90,170,250,330,390].map((x,i)=>E(x,322+(i%2)*8,70,24,'#dfe8ff')).join('')+E(86,262,54,18,'#dfe8ff')+E(126,276,54,18,'#dfe8ff')+E(380,268,56,18,'#dfe8ff')+E(340,282,44,15,'#dfe8ff')+big('listening',233-115,54,1.15,{hat:cap(k)})+`<path d="M0 326H466V466H0Z" fill="#000"/>`+b+T(233,440,30,'Hermes hears you','#cfdcff',800).replace('font-size="30"','font-size="26"'))}
 }}
module.exports={P,F,L,C,E,heart,drop,eye,lid,mouth,CH,MOODS,ACTS,SCR,char,extra,faceDisc,act,screen,flame,cap,nightcap,svg,INK,G,E,spark,bulb};
