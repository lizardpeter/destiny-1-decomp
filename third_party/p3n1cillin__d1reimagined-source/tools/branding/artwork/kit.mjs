// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
// Drawing kit in the emblem's style: navy outlines, faceted plates, cel shading, cyan glow.
export const C={navy:'#0b1826',ink:'#0a1420',white:'#f4f8fc',silver:'#b9c6d3',steel:'#7f92a6',slate:'#33485e',deep:'#152b42',blue:'#2f7fc1',tblue:'#1f6fb5',cyan:'#6fd3f2',ice:'#c9f1ff'};
let uid=0; const id=p=>`${p}${++uid}`;
export const defs=[]; export const reset=()=>{defs.length=0;uid=0;};
export const pts=a=>a.map(p=>p.map(v=>+v.toFixed(1)).join(',')).join(' ');
export function lin(c1,c2,x1=0,y1=0,x2=1,y2=1,mid){const i=id('g');defs.push(`<linearGradient id="${i}" x1="${x1}" y1="${y1}" x2="${x2}" y2="${y2}"><stop offset="0" stop-color="${c1}"/>${mid?`<stop offset="${mid[1]}" stop-color="${mid[0]}"/>`:''}<stop offset="1" stop-color="${c2}"/></linearGradient>`);return `url(#${i})`;}
export function rad(stops,cx=.5,cy=.5,r=.5){const i=id('r');defs.push(`<radialGradient id="${i}" cx="${cx}" cy="${cy}" r="${r}">${stops.map(([o,c,a=1])=>`<stop offset="${o}" stop-color="${c}" stop-opacity="${a}"/>`).join('')}</radialGradient>`);return `url(#${i})`;}
export function blur(n){const i=id('b');defs.push(`<filter id="${i}" x="-60%" y="-60%" width="220%" height="220%"><feGaussianBlur stdDeviation="${n}"/></filter>`);return `url(#${i})`;}
export const g=(s,a='')=>`<g ${a}>${[s].flat(9).join('')}</g>`;
export const path=(d,fill='none',a='')=>`<path d="${d}" fill="${fill}" ${a}/>`;
export const poly=(p,fill,sw=0,stroke=C.ink,a='')=>`<polygon points="${pts(p)}" fill="${fill}" ${sw?`stroke="${stroke}" stroke-width="${sw}" stroke-linejoin="round"`:''} ${a}/>`;
export const line=(p,c,w,a='')=>`<polyline points="${pts(p)}" fill="none" stroke="${c}" stroke-width="${w}" stroke-linejoin="round" stroke-linecap="round" ${a}/>`;
export const circ=(x,y,r,fill,sw=0,stroke=C.ink,a='')=>`<circle cx="${x}" cy="${y}" r="${r}" fill="${fill}" ${sw?`stroke="${stroke}" stroke-width="${sw}"`:''} ${a}/>`;
export const ell=(x,y,rx,ry,fill,sw=0,stroke=C.ink,a='')=>`<ellipse cx="${x}" cy="${y}" rx="${rx}" ry="${ry}" fill="${fill}" ${sw?`stroke="${stroke}" stroke-width="${sw}"`:''} ${a}/>`;
export const mirror=(s,cx=512)=>`<g transform="translate(${2*cx} 0) scale(-1 1)">${[s].flat(9).join('')}</g>`;
const cen=p=>[p.reduce((a,b)=>a+b[0],0)/p.length,p.reduce((a,b)=>a+b[1],0)/p.length];
const inset=(p,k)=>{const c=cen(p);return p.map(q=>[c[0]+(q[0]-c[0])*k,c[1]+(q[1]-c[1])*k]);};
export function clip(p,s){const i=id('c');defs.push(`<clipPath id="${i}"><polygon points="${pts(p)}"/></clipPath>`);return g(s,`clip-path="url(#${i})"`);}
export function clipPath(d,s){const i=id('c');defs.push(`<clipPath id="${i}"><path d="${d}"/></clipPath>`);return g(s,`clip-path="url(#${i})"`);}
// An armour plate: gradient face, light edge towards the top left, shade towards the bottom right, optional tiger stripes.
export function plate(p,{a=C.white,b=C.silver,sw=9,stripes=null,edge=true,dir=[0,0,1,1]}={}){
  const f=lin(a,b,...dir); let s=poly(p,f);
  if(stripes) s+=clip(p,stripes);
  if(edge) s+=clip(p,[line([...p,p[0]],'#ffffff',7,'opacity=".75" transform="translate(3 4)"'),line([...p,p[0]],C.steel,7,'opacity=".55" transform="translate(-4 -5)"')]);
  return g(s+poly(p,'none',sw));
}
// One tiger stripe: a tapered curved wedge from (x,y), length l, angle deg, width w, bend.
export function stripe(x,y,l,ang,w,bend=.25,fill=C.blue){
  const r=ang*Math.PI/180,ux=Math.cos(r),uy=Math.sin(r),nx=-uy,ny=ux; const P=(t,o)=>[x+ux*l*t+nx*o,y+uy*l*t+ny*o];
  const [a,b,c,d,e]=[P(0,-w/2),P(.5,bend*l-w*.45),P(1,bend*l*.35),P(.5,bend*l+w*.55),P(0,w/2)]; const f=q=>q.map(v=>v.toFixed(1)).join(' ');
  return path(`M${f(a)} Q${f(b)} ${f(c)} Q${f(d)} ${f(e)} Z`,fill);
}
export const glow=(s,n=18,o=.9)=>g(s,`filter="${blur(n)}" opacity="${o}"`);
export const neon=(p,c=C.cyan,w=10)=>glow(line(p,c,w*2.2),w*1.1,.8)+line(p,c,w)+line(p,'#ffffff',w*.35,'opacity=".8"');
let seed=1; export const srnd=n=>{seed=n;}; export const rnd=()=>{seed=(seed*16807)%2147483647;return seed/2147483647;};
export function stars(n,W=1024,H=1024,sd=7){srnd(sd);let s='';for(let i=0;i<n;i++){const r=rnd()**3*3+.7;s+=circ((rnd()*W).toFixed(0),(rnd()*H).toFixed(0),r.toFixed(1),rnd()>.8?C.cyan:'#dcecf8',0,'',`opacity="${(.3+rnd()*.6).toFixed(2)}"`);}return s;}
export function bg(accent=C.cyan,W=1024,H=1024,{cx=.5,cy=.45,hi='#1d3e5c',starsN=60,o=.5}={}){
  return `<rect width="${W}" height="${H}" fill="${rad([[0,hi],[.55,'#11263b'],[1,'#07111c']],cx,cy,.75)}"/>`+stars(starsN,W,H)+`<rect width="${W}" height="${H}" fill="${rad([[0,accent,o],[.35,accent,o*.55],[.7,accent,o*.14],[1,accent,0]],cx,cy,.62)}"/>`;
}
export const svg=(s,W=1024,H=1024)=>`<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" viewBox="0 0 ${W} ${H}" width="${W}" height="${H}"><defs>${defs.join('')}</defs>${[s].flat(9).join('')}</svg>`;

// The shape's own outline glowing in one colour behind it.
export function aura(s,c,n=14,o=1){const i=id('a');defs.push(`<filter id="${i}" x="-40%" y="-40%" width="180%" height="180%"><feMorphology in="SourceAlpha" operator="dilate" radius="4"/><feGaussianBlur stdDeviation="${n}"/><feComponentTransfer result="b"><feFuncA type="linear" slope="${1.6*o}"/></feComponentTransfer><feFlood flood-color="${c}"/><feComposite in2="b" operator="in"/><feMerge><feMergeNode/><feMergeNode in="SourceGraphic"/></feMerge></filter>`);return g(s,`filter="url(#${i})"`);}
