const fs=require('fs');const d=fs.readFileSync(process.argv[2]);const outDir=process.argv[3];
class BR{constructor(b,p){this.b=b;this.p=p;this.bit=0;}
 ub(n){let v=0;for(let i=0;i<n;i++){const by=this.b[this.p];v=v*2+((by>>(7-this.bit))&1);if(++this.bit==8){this.bit=0;this.p++;}}return v;}
 sb(n){if(!n)return 0;const v=this.ub(n);return v>=2**(n-1)?v-2**n:v;}
 align(){if(this.bit){this.bit=0;this.p++;}}
 u8(){this.align();return this.b[this.p++];} u16(){this.align();const v=this.b.readUInt16LE(this.p);this.p+=2;return v;}}
function matrix(r){r.align();const m={a:1,b:0,c:0,d:1,tx:0,ty:0};if(r.ub(1)){const n=r.ub(5);m.a=r.sb(n)/65536;m.d=r.sb(n)/65536;}
 if(r.ub(1)){const n=r.ub(5);m.b=r.sb(n)/65536;m.c=r.sb(n)/65536;}const n=r.ub(5);m.tx=r.sb(n);m.ty=r.sb(n);r.align();return m;}
function rgba(r){const c=[r.u8(),r.u8(),r.u8(),r.u8()];return c;}
function fills(r){let n=r.u8();if(n==255)n=r.u16();const a=[];for(let i=0;i<n;i++){const t=r.u8();
 if(t==0)a.push(rgba(r));else if(t==0x10||t==0x12||t==0x13){matrix(r);const f=r.u8();const ng=f&15;const cs=[];for(let j=0;j<ng;j++){r.u8();cs.push(rgba(r));}if(t==0x13)r.u16();
  a.push(cs.reduce((s,c)=>s.map((v,k)=>v+c[k]/cs.length),[0,0,0,0]).map(Math.round));}
 else if(t>=0x40&&t<=0x43){r.u16();matrix(r);a.push([255,0,255,255]);} else throw 'fill '+t;}return a;}
function lines(r){let n=r.u8();if(n==255)n=r.u16();const a=[];for(let i=0;i<n;i++){const w=r.u16();a.push({w,c:rgba(r)});}return a;}
function shape(body){const r=new BR(body,0);const id=r.u16();
 const nb=r.ub(5);r.sb(nb);r.sb(nb);r.sb(nb);r.sb(nb);r.align();
 let fs_=fills(r),ls=lines(r);let fb=r.ub(4),lb=r.ub(4);let x=0,y=0,f0=0,f1=0,ln=0;const groups=[];let cur={fs:fs_,ls,edges:{},lines:{}};groups.push(cur);
 const add=(e)=>{if(f1){(cur.edges[f1]=cur.edges[f1]||[]).push(e);}if(f0){(cur.edges[f0]=cur.edges[f0]||[]).push({x0:e.x1,y0:e.y1,cx:e.cx,cy:e.cy,x1:e.x0,y1:e.y0});}if(ln)(cur.lines[ln]=cur.lines[ln]||[]).push(e);};
 for(;;){if(r.ub(1)==0){const ns=r.ub(1),sl=r.ub(1),s1=r.ub(1),s0=r.ub(1),mv=r.ub(1);if(!(ns|sl|s1|s0|mv))break;
   if(mv){const n=r.ub(5);x=r.sb(n);y=r.sb(n);} if(s0)f0=r.ub(fb); if(s1)f1=r.ub(fb); if(sl)ln=r.ub(lb);
   if(ns){fs_=fills(r);ls=lines(r);fb=r.ub(4);lb=r.ub(4);cur={fs:fs_,ls,edges:{},lines:{}};groups.push(cur);} }
  else{ if(r.ub(1)){const n=r.ub(4)+2;let dx=0,dy=0;if(r.ub(1)){dx=r.sb(n);dy=r.sb(n);}else if(r.ub(1))dy=r.sb(n);else dx=r.sb(n);
     add({x0:x,y0:y,x1:x+dx,y1:y+dy});x+=dx;y+=dy;}
   else{const n=r.ub(4)+2;const cx=x+r.sb(n),cy=y+r.sb(n);const ax=cx+r.sb(n),ay=cy+r.sb(n);add({x0:x,y0:y,cx,cy,x1:ax,y1:ay});x=ax;y=ay;} } }
 let svg='';const col=c=>`rgba(${c[0]},${c[1]},${c[2]},${(c[3]/255).toFixed(3)})`;
 const seg=e=>e.cx!==undefined?`Q${e.cx} ${e.cy} ${e.x1} ${e.y1}`:`L${e.x1} ${e.y1}`;
 for(const g of groups){for(const k of Object.keys(g.edges)){const es=g.edges[k].slice();let p='';
   const used=new Array(es.length).fill(false);const byStart=new Map();es.forEach((e,i)=>{const key=e.x0+','+e.y0;(byStart.get(key)||byStart.set(key,[]).get(key)).push(i);});
   for(let i=0;i<es.length;i++){if(used[i])continue;used[i]=true;let e=es[i];p+=`M${e.x0} ${e.y0}`+seg(e);
     for(;;){const c=(byStart.get(e.x1+','+e.y1)||[]).find(j=>!used[j]);if(c===undefined)break;used[c]=true;e=es[c];p+=seg(e);} p+='Z';}
   svg+=`<path fill-rule="evenodd" fill="${col(g.fs[k-1])}" d="${p}"/>`;}
  for(const k of Object.keys(g.lines)){const st=g.ls[k-1];svg+=`<path fill="none" stroke="${col(st.c)}" stroke-width="${Math.max(st.w,20)}" d="${g.lines[k].map(e=>`M${e.x0} ${e.y0}`+seg(e)).join('')}"/>`;}}
 return [id,svg];}
// walk tags
const nb=d[8]>>3;let off=8+Math.ceil((5+4*nb)/8)+4;const shapes={},sprites={};let exps={};
function walk(off,end,list){while(off<end){const h=d.readUInt16LE(off);off+=2;const code=h>>6;let ln=h&63;if(ln==63){ln=d.readUInt32LE(off);off+=4;}
 const body=d.subarray(off,off+ln);
 if(code==32||code==22||code==2||code==83){if(code==83)throw 'shape4';const [id,svg]=shape(body);shapes[id]=svg;}
 else if(code==39){const id=body.readUInt16LE(0);sprites[id]=[];walk(off+4,off+ln,sprites[id]);}
 else if(code==26&&list){const r=new BR(body,0);const f=r.u8();const depth=r.u16();const pl={depth};if(f&2)pl.id=r.u16();if(f&4)pl.m=matrix(r);list.push(pl);}
 else if(code==56){let n=body.readUInt16LE(0),p=2;for(let i=0;i<n;i++){const cid=body.readUInt16LE(p);p+=2;const e=body.indexOf(0,p);exps[cid]=body.toString('latin1',p,e).split('.').pop();p=e+1;}}
 off+=ln;if(code==0&&list)return;}}
walk(off,d.length,null);
const tr=m=>m?`matrix(${m.a} ${m.b} ${m.c} ${m.d} ${m.tx} ${m.ty})`:'';
function render(id){if(shapes[id])return shapes[id];if(sprites[id])return sprites[id].filter(p=>p.id!==undefined).map(p=>`<g transform="${tr(p.m)}">${render(p.id)}</g>`).join('');return '';}
const items=Object.entries(exps).sort((a,b)=>+a[1].split('_').pop()-+b[1].split('_').pop());
// contact sheet: 8 columns; each icon drawn into a 200x200 cell, auto-fit via a nested svg viewBox guess (icons are usually around origin)
let cells='';const C=8,W=220,H=250;items.forEach(([cid,name],i)=>{const x=(i%C)*W,y=Math.floor(i/C)*H;
 cells+=`<rect x="${x+5}" y="${y+5}" width="${W-10}" height="${H-10}" fill="#556070"/><svg x="${x+10}" y="${y+10}" width="${W-20}" height="${W-20}" viewBox="VB${cid}">${render(+cid)}</svg><text x="${x+W/2}" y="${y+H-15}" font-size="26" font-family="Arial" fill="#fff" text-anchor="middle">${name.replace('Main_Button_','#')}</text>`;});
fs.writeFileSync(outDir+'/sheet_raw.svg',`<svg xmlns="http://www.w3.org/2000/svg" width="${C*W}" height="${Math.ceil(items.length/C)*H}">${cells}</svg>`);
// write per-icon svg for bbox discovery
items.forEach(([cid,name])=>fs.writeFileSync(`${outDir}/${name}.svg`,`<svg xmlns="http://www.w3.org/2000/svg">${render(+cid)}</svg>`));
console.log(items.length,'icons',Object.keys(shapes).length,'shapes');
