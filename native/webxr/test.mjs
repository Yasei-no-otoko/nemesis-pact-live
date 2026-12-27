import test from 'node:test';
import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {Engine} from './engine.mjs';
import {anchor,intersect,PointerInput,WIDTH,DEPTH,DOWN,FORWARD,multiply} from './geometry.mjs';
const bytes=await readFile(new URL('./pact.wasm',import.meta.url));
const I=()=>new Float32Array([1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1]);
function stored(initial={}){const values={...initial};return {values,getItem:k=>values[k],setItem:(k,v)=>values[k]=v}}
const key='nemesis-pact-native-webxr-v1';
test('WASM first contact, real native contract, sign, combat and audio',async()=>{
 const g=await Engine.load(bytes,stored());g.update(.016);assert.ok(g.vertices().byteLength>10000);
 // New XR uses the 1.4 authored visual stream, not the old flat-color token
 // table. Check vertex gradients, translucent effects, and genuine relief.
 const raw=g.vertices(),d=new DataView(raw.buffer,raw.byteOffset,raw.byteLength);
 let gradients=0,translucent=0,world=0,lo=Infinity,hi=-Infinity;
 for(let i=0;i+48<=raw.byteLength;i+=48){
   const c=[d.getUint32(i+12,true),d.getUint32(i+28,true),d.getUint32(i+44,true)];
   if(c[0]!==c[1]||c[1]!==c[2])gradients++;
   if(c.some(x=>x>>>24<255))translucent++;
   for(let j=0;j<3;j++){const z=d.getFloat32(i+16*j+8,true);if(z>-4000){world++;lo=Math.min(lo,z);hi=Math.max(hi,z)}}
 }
 assert.ok(gradients>3000&&translucent>3000&&world>50000&&hi>100&&hi-lo>220);
 let first=g.buttons.find(x=>x.text==='Make first contact');assert.ok(first);
 const input=new PointerInput(g);input.start('gaze',[first.u,first.v]);input.end('gaze',[first.u,first.v]);for(let i=0;i<20;i++)g.update(.016);
 const sign=g.buttons.find(x=>x.text.includes('Sign & enter'));assert.ok(sign);
 input.start('gaze',[sign.u,sign.v]);input.end('gaze',[sign.u,sign.v]);g.update(.016);assert.equal(g.combat(),true);
 g.event('audio-ready');g.update(.016);assert.ok(g.audio(1024,48000).some(s=>s!==0));
 input.start('hand',[.25,.5]);input.move('hand',[.4,.6]);input.release();assert.equal(input.active.size,0);g.destroy()
});
test('native C++ profile persists and corrupted outer storage is not overwritten',async()=>{
 const s=stored(),g=await Engine.load(bytes,s);g.update(.016);const lang=g.buttons.find(x=>x.text==='日本語');assert.ok(lang);g.event('click',lang.u,lang.v);g.update(.016);g.destroy();assert.ok(s.values[key]);const reopened=await Engine.load(bytes,s);assert.ok(reopened.buttons.some(x=>x.text==='English'));reopened.destroy();
 const corrupt=stored({[key]:'not json'}),bad=await Engine.load(bytes,corrupt);const lang2=bad.buttons.find(x=>x.text==='日本語');bad.event('click',lang2.u,lang2.v);bad.update(.02);bad.destroy();assert.equal(corrupt.values[key],'not json')
});
test('fixed tabletop and true separate-eye math; two pinch roles, cancel and exit',()=>{
 const board=anchor({matrix:I()});
 assert.deepEqual(board.position,[0,-DOWN,-FORWARD]);
 const ray=I(),expected=[.2,.75],u=(expected[0]-.5)*WIDTH,v=(expected[1]-.5)*DEPTH,m=board.matrix;const x=m[12]+u*m[0]+v*m[8],y=m[13]+u*m[1]+v*m[9],z=m[14]+u*m[2]+v*m[10],l=Math.hypot(x,y,z);ray[8]=-x/l;ray[9]=-y/l;ray[10]=-z/l;
 const got=intersect({matrix:ray},board);assert.ok(Math.abs(got[0]-.2)<1e-6&&Math.abs(got[1]-.75)<1e-6);
 const left=I(),right=I();left[12]=-.032;right[12]=.032;assert.notDeepEqual(multiply(left,board.matrix),multiply(right,board.matrix));
 const events=[],g={event:(...x)=>events.push(x),buttonAt:()=>null,combat:()=>true,leftHanded:()=>false,relative:()=>true,control:kind=>events.push(['control',kind])};
 const input=new PointerInput(g);input.start('left',[.2,.5]);input.start('right',[.75,.5]);input.move('left',[.3,.6]);input.release();assert.ok(events.some(x=>x[0]==='xr-steer-offset'));assert.ok(events.some(x=>x[0]==='fire'&&x[1]===0));
 input.start('exit',[.8,1.05]);input.end('exit',[.8,1.05]);assert.ok(events.some(x=>x[1]==='exit'))
});
