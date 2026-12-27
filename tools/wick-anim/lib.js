// Turns the SVG strings of art.js into flat polygons, and trees of moving groups into the blob the watch plays.
const CL=require(process.env.CLIPPER||'clipper-lib');
const K=1000;
const mul=(a,b)=>[a[0]*b[0]+a[2]*b[1],a[1]*b[0]+a[3]*b[1],a[0]*b[2]+a[2]*b[3],a[1]*b[2]+a[3]*b[3],a[0]*b[4]+a[2]*b[5]+a[4],a[1]*b[4]+a[3]*b[5]+a[5]];
const ap=(m,p)=>[m[0]*p[0]+m[2]*p[1]+m[4],m[1]*p[0]+m[3]*p[1]+m[5]];
const I=[1,0,0,1,0,0];
function tf(s){let m=I;for(const [,n,a] of (s||'').matchAll(/(\w+)\(([^)]*)\)/g)){const v=a.trim().split(/[\s,]+/).map(Number);let q;
  if(n==='translate')q=[1,0,0,1,v[0],v[1]||0];else if(n==='scale')q=[v[0],0,0,v[1]??v[0],0,0];
  else if(n==='rotate'){const r=v[0]*Math.PI/180,c=Math.cos(r),s=Math.sin(r);q=[c,s,-s,c,0,0];if(v.length>1)q=mul(mul([1,0,0,1,v[1],v[2]],q),[1,0,0,1,-v[1],-v[2]])}
  else if(n==='skewX')q=[1,0,Math.tan(v[0]*Math.PI/180),1,0,0];else throw Error(n);m=mul(m,q)}return m}
function flat(d){ // path -> [{pts,closed}]
  const tk=d.match(/[a-zA-Z]|-?(?:\d+\.?\d*|\.\d+)(?:e-?\d+)?/g);let i=0,c='',x=0,y=0,sx=0,sy=0,px=0,py=0,pc='',out=[],cur=null;
  const n=()=>{const v=+tk[i++];if(Number.isNaN(v))throw Error('path '+d);return v};
  const to=(a,b)=>{cur.pts.push([a,b]);x=a;y=b};
  const cub=(x1,y1,x2,y2,a,b)=>{const X=x,Y=y,L=Math.hypot(x1-X,y1-Y)+Math.hypot(x2-x1,y2-y1)+Math.hypot(a-x2,b-y2),N=Math.max(3,Math.ceil(Math.sqrt(L)*1.8));
    for(let k=1;k<=N;k++){const t=k/N,u=1-t;cur.pts.push([u*u*u*X+3*u*u*t*x1+3*u*t*t*x2+t*t*t*a,u*u*u*Y+3*u*u*t*y1+3*u*t*t*y2+t*t*t*b])}px=x2;py=y2;x=a;y=b};
  const quad=(q,r,a,b)=>{const X=x,Y=y;cub(X+2/3*(q-X),Y+2/3*(r-Y),a+2/3*(q-a),b+2/3*(r-b),a,b);px=q;py=r};
  while(i<tk.length){if(/[a-zA-Z]/.test(tk[i]))c=tk[i++];const r=c===c.toLowerCase(),C=c.toUpperCase(),ox=r?x:0,oy=r?y:0;
    if(C==='Z'){cur.closed=true;x=sx;y=sy;cur={pts:[[x,y]],closed:false};out.push(cur)}
    else if(C==='M'){x=n()+ox;y=n()+oy;sx=x;sy=y;cur={pts:[[x,y]],closed:false};out.push(cur);c=r?'l':'L'}
    else if(C==='L')to(n()+ox,n()+oy);else if(C==='H')to(n()+ox,y);else if(C==='V')to(x,n()+oy);
    else if(C==='C'){const v=[n()+ox,n()+oy,n()+ox,n()+oy,n()+ox,n()+oy];cub(...v)}
    else if(C==='Q'){const v=[n()+ox,n()+oy,n()+ox,n()+oy];quad(...v)}
    else if(C==='T'){const q=/[QT]/.test(pc)?[2*x-px,2*y-py]:[x,y];quad(...q,n()+ox,n()+oy)}
    else if(C==='A'){const R=n();n();n();const lg=n(),sw=n(),a=n()+ox,b=n()+oy,dx=a-x,dy=b-y,D=Math.hypot(dx,dy),R2=Math.max(R,D/2),h=Math.sqrt(Math.max(0,R2*R2-D*D/4)),s=(lg===sw)?-1:1,
      cx=(x+a)/2+s*h*dy/D*-1*-1,cy=(y+b)/2-s*h*dx/D;let a0=Math.atan2(y-cy,x-cx),a1=Math.atan2(b-cy,a-cx);if(sw&&a1<a0)a1+=2*Math.PI;if(!sw&&a1>a0)a1-=2*Math.PI;
      const N=Math.max(4,Math.ceil(Math.abs(a1-a0)*Math.sqrt(R2)*1.6));for(let k=1;k<=N;k++){const t=a0+(a1-a0)*k/N;cur.pts.push([cx+R2*Math.cos(t),cy+R2*Math.sin(t)])}x=a;y=b}
    else throw Error('cmd '+c);pc=C}
  return out.filter(p=>p.pts.length>1||(p.pts.length===1&&out.length===1))}
const ell=(cx,cy,a,b)=>{const N=Math.max(10,Math.ceil(Math.sqrt(Math.max(a,b))*6.5)),p=[];for(let k=0;k<N;k++){const t=k/N*2*Math.PI;p.push([cx+a*Math.cos(t),cy+b*Math.sin(t)])}return[{pts:p,closed:true}]};
const toC=p=>p.map(([x,y])=>({X:Math.round(x*K),Y:Math.round(y*K)})),fr=p=>p.map(q=>[q.X/K,q.Y/K]);
function off(paths,delta,type){const o=new CL.ClipperOffset(2,.06*K),s=[];for(const p of paths)o.AddPath(toC(p.pts),CL.JoinType.jtRound,type(p));o.Execute(s,delta*K);return s.map(fr)}
function bool(op,A,B){const c=new CL.Clipper(),s=[];c.AddPaths(A.map(toC),CL.PolyType.ptSubject,true);if(B)c.AddPaths(B.map(toC),CL.PolyType.ptClip,true);const f=CL.PolyFillType.pftNonZero;c.Execute(op,s,f,f);return s.map(fr)}
const uni=A=>bool(CL.ClipType.ctUnion,A);
function dp(p,tol){ // closed ring simplification
  if(p.length<5)return p;const go=(a,b)=>{let m=0,k=-1;const [x1,y1]=p[a],[x2,y2]=p[b%p.length],L=Math.hypot(x2-x1,y2-y1)||1e-9;for(let i=a+1;i<b;i++){const q=p[i],d=L<1e-6?Math.hypot(q[0]-x1,q[1]-y1):Math.abs((x2-x1)*(y1-q[1])-(x1-q[0])*(y2-y1))/L;if(d>m){m=d;k=i}}return m>tol?[...go(a,k),...go(k,b)]:[p[a]]};
  const h=p.length>>1;return[...go(0,h),...go(h,p.length)]}
const memo=new Map();
// svg string -> [{c:'#rrggbb',a:0..1,rings}]
function shapes(svg){if(memo.has(svg))return memo.get(svg);
  const out=[],clips={},st=[{m:I,clip:null}];let inClip=null;
  if(svg.includes('[object'))throw Error('mixed '+svg.slice(0,60));for(const [,close,tag,attrs,self] of svg.matchAll(/<(\/?)(\w+)([^>]*?)(\/?)>/g)){
    if(close){if(tag==='g')st.pop();if(tag==='clipPath')inClip=null;continue}
    const A={};for(const [,k,v] of attrs.matchAll(/([\w-]+)="([^"]*)"/g))A[k]=v;const top=st[st.length-1];
    if(tag==='g'){let m=mul(top.m,tf(A.transform)),clip=top.clip;if(A['clip-path']){const q=clips[A['clip-path'].match(/#(.*?)\)/)[1]].map(r=>r.map(p=>ap(m,p)));clip=clip?bool(CL.ClipType.ctIntersection,clip,q):uni(q)}st.push({m,clip});continue}
    if(tag==='clipPath'){inClip=A.id;clips[inClip]=[];continue}
    let P;const f=k=>+(A[k]||0);
    if(tag==='path')P=flat(A.d);else if(tag==='circle')P=ell(f('cx'),f('cy'),f('r'),f('r'));else if(tag==='ellipse')P=ell(f('cx'),f('cy'),f('rx'),f('ry'));
    else if(tag==='rect'){const x=f('x'),y=f('y'),w=f('width'),h=f('height');P=[{pts:[[x,y],[x+w,y],[x+w,y+h],[x,y+h]],closed:true}]}else throw Error('tag '+tag+' '+svg.slice(0,80));
    if(inClip){clips[inClip].push(...P.map(p=>p.pts));continue}
    const m=mul(top.m,tf(A.transform)),sw=f('stroke-width'),fill=A.fill&&A.fill!=='none'?A.fill:null,s=A.stroke;
    const put=(c,r)=>{r=r.map(q=>q.map(p=>ap(m,p)));r=top.clip?bool(CL.ClipType.ctIntersection,r,top.clip):uni(r);r=r.map(q=>dp(q,.11)).filter(q=>q.length>2);if(r.length){c=c.length===4?'#'+[...c.slice(1)].map(x=>x+x).join(''):c;out.push({c:c.toLowerCase(),a:+(A.opacity||1),rings:r})}};
    const poly=P.filter(p=>p.pts.length>2).map(p=>p.pts);
    if(s&&sw){const ends=p=>p.closed?(fill?CL.EndType.etClosedPolygon:CL.EndType.etClosedLine):CL.EndType.etOpenRound;
      if(fill&&P.every(p=>p.closed)){const u=uni(poly).map(q=>({pts:q,closed:true}));put(s,off(u,sw/2,()=>CL.EndType.etClosedPolygon));put(fill,off(u,-sw/2,()=>CL.EndType.etClosedPolygon))}
      else{if(fill)put(fill,poly);put(s,off(P,sw/2,ends))}
    }else if(fill)put(fill,poly);
  }
  memo.set(svg,out);return out}

// ---- packing ----
class Pack{constructor(){this.colors=[];this.shapes=new Map();this.shapeList=[];this.clips=[];this.tracks=new Map()}
 color(c){let i=this.colors.indexOf(c);if(i<0)i=this.colors.push(c)-1;if(i>255)throw Error('colours');return i}
 shape(rings){const v=[rings.length,...rings.map(r=>r.length)];for(const r of rings)for(const [x,y] of r)v.push(Math.round(x*32),Math.round(y*32));const k=v.join();if(!this.shapes.has(k)){if(v.some(q=>Math.abs(q)>32767))throw Error('range');this.shapes.set(k,this.shapeList.push(v)-1)}return this.shapes.get(k)}
 // Makes a clip a little smaller where something would stick out of the 240 x 240 box
 fit(def,name){const b=[1e9,1e9,-1e9,-1e9],N=Math.ceil(def.dur*12),ev=(f,u)=>typeof f==='function'?f(u):f;
  const walk=(n,M,u)=>{if(!n)return;if(Array.isArray(n))return n.forEach(k=>walk(k,M,u));if(typeof n==='string'){for(const s of shapes(n))if(s.c!=='#1d1019')for(const r of s.rings)for(const p of r){const [x,y]=ap(M,p);b[0]=Math.min(b[0],x);b[1]=Math.min(b[1],y);b[2]=Math.max(b[2],x);b[3]=Math.max(b[3],y)}return}
   if((n.a!==undefined&&ev(n.a,u)<.03)||n.cond>1)return;let m=mul(M,n.m?ev(n.m,u):I);if(n.lvl&&n.lvl[0]===1){const [,k,x,y]=n.lvl,s=1+k;m=mul(m,[s,0,0,s,x-x*s,y-y*s])}walk(n.k,m,u)};
  for(let i=0;i<=N;i++)walk(def.tree,I,i/N);const w=b[2]-b[0],h=b[3]-b[1];if(b[0]>=3&&b[1]>=3&&b[2]<=237&&b[3]<=237)return def.tree;
  const s=Math.min(1,234/w,234/h),x=Math.max(3-b[0]*s,Math.min(237-b[2]*s,120-120*s)),y=Math.max(3-b[1]*s,Math.min(237-b[3]*s,214-214*s));if(s<.985||Math.abs(x)>14)console.log('fit',name,s.toFixed(2),x.toFixed(0),y.toFixed(0));
  return{m:[s,0,0,s,x,y],k:[def.tree]}}
 clip(name,def){const groups=[],items=[],{dur,loop=true}=def,tree=def.fit===false?def.tree:this.fit(def,name);
  const fine=Math.ceil(dur*60),ev=(f,u)=>typeof f==='function'?f(u):f;
  const walk=(n,parent)=>{if(!n)return;if(Array.isArray(n))return n.forEach(k=>walk(k,parent));
   if(typeof n==='string'){for(const s of shapes(n))items.push([parent,this.shape(s.rings),this.color(s.c),Math.round(s.a*255)]);return}
   const samp=N=>{const o=[];for(let i=0;i<=N;i++){const u=i/N,m=n.m?ev(n.m,u):I,a=n.a===undefined?1:ev(n.a,u);if(m.concat(a).some(v=>!Number.isFinite(v)))throw Error(name+' NaN');o.push([...m,Math.max(0,Math.min(1,a))])}return o};
   const Q=[4096,4096,4096,4096,32,32,256];let tr=null;
   if(n.m||n.a!==undefined){const F=samp(fine);let best=null;const cand=[1,2,3,4,6,8,10,12,16,20,24,32,40,48,64,80,96,128,160].filter(x=>x<dur*24);cand.push(Math.ceil(dur*24));
    for(const N of cand){const s=samp(N);let ok=true;for(let i=0;i<=fine&&ok;i++){const p=i/fine*N,k=Math.min(N-1,p|0),f=p-k;for(let c=0;c<7;c++){const v=s[k][c]*(1-f)+s[k+1][c]*f;if(Math.abs(v-F[i][c])>(c<4?.006:c<6?.35:.06)){ok=false;break}}}if(ok){best=s;break}best=s}
    const q=best.map(r=>r.map((v,c)=>Math.max(-32768,Math.min(32767,Math.round(v*Q[c])))));let mask=0;for(let c=0;c<7;c++)if(q.some(r=>r[c]!==q[0][c]))mask|=1<<c;
    if(q.every(r=>r[6]===0))return;
    const v=[mask,mask?q.length-1:0,...q[0]];if(mask)for(const r of q)for(let c=0;c<7;c++)if(mask>>c&1)v.push(r[c]);tr=v.join();if(!this.tracks.has(tr))this.tracks.set(tr,v)}
   const l=n.lvl||[0,0,0,0];groups.push([parent,n.cond||0,l[0],Math.round(l[1]*256),Math.round(l[2]*32),Math.round(l[3]*32),tr]);const g=groups.length-1;walk(n.k,g)};
  groups.push([0xffff,0,0,0,0,0,null]);walk(tree,0);this.clips.push({name,dur,loop,groups,items,...def.meta})}
 bin(){const b=[];let len=0;const w16=v=>{b.push(v&255,v>>8&255);len+=2},w32=v=>{w16(v&65535);w16(v>>>16)};
  // sizes first, so offsets are known
  const nC=this.colors.length,nS=this.shapeList.length,nK=this.clips.length;let o=24;const oCol=o;o+=nC*4;const oSh=o;o+=nS*4;const oCl=o;o+=nK*4;
  const sOff=this.shapeList.map(v=>{const p=o;o+=v.length*2;if(o&3)o+=2;return p});const tOff=new Map();for(const [k,v] of this.tracks){tOff.set(k,o);o+=v.length*2;if(o&3)o+=2}
  const cOff=this.clips.map(c=>{const p=o;o+=8+c.groups.length*16+c.items.length*6;if(o&3)o+=2;return p});
  const pad=()=>{if(len&3)w16(0)};
  w32(0x324b4957);w16(nC);w16(nS);w16(nK);w16(0);w32(oCol);w32(oSh);w32(oCl);
  for(const c of this.colors)w32(parseInt(c.slice(1),16));sOff.forEach(w32);cOff.forEach(w32);
  for(const v of this.shapeList){v.forEach(w16);pad()}for(const v of this.tracks.values()){v.forEach(w16);pad()}
  for(const c of this.clips){w16(c.loop?1:0);w16(Math.round(c.dur*1000));w16(c.groups.length);w16(c.items.length);
   for(const [p,cond,lm,lk,lx,ly,t] of c.groups){w16(p);w16(cond|lm<<8);w16(lk);w16(lx);w16(ly);w16(0);w32(t?tOff.get(t):0)}
   for(const [g,s,col,a] of c.items){w16(g);w16(s);w16(col|a<<8)}pad()}
  if(len!==o)throw Error('layout '+len+' '+o);return Buffer.from(b)}}
module.exports={shapes,Pack,mul,ap,I,tf};
