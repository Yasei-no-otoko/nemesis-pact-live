import {Engine} from './engine.mjs';
import {Renderer} from './renderer.mjs';
import {anchor,intersect,multiply,PointerInput} from './geometry.mjs';
const el=id=>document.getElementById(id),canvas=el('game'),xrButton=el('xr'),soundButton=el('sound'),recenter=el('recenter'),status=el('status');
let game,renderer,input,session=null,space,board,last=0,lastCombat=false,entering=false,audio=null,nextAudio=0;
const state={frames:0,stereoFrames:0,selects:0,lifecycle:{entered:0,exited:0},lastViewCount:0};
function note(s){status.textContent=s}
async function sound(){if(audio){await audio.resume();return}try{audio=new (window.AudioContext||window.webkitAudioContext)();await audio.resume();game.event('audio-ready');nextAudio=audio.currentTime+.03;soundButton.textContent='Sound enabled';soundButton.disabled=true}catch(e){note('Audio unavailable: '+e.message)}}
function feedAudio(){if(!audio||audio.state!=='running')return;const rate=audio.sampleRate,n=1024;if(nextAudio<audio.currentTime)nextAudio=audio.currentTime+.02;while(nextAudio<audio.currentTime+.065){const samples=game.audio(n,rate),buf=audio.createBuffer(2,n,rate);for(let ch=0;ch<2;ch++){const dst=buf.getChannelData(ch);for(let i=0;i<n;i++)dst[i]=samples[i*2+ch]/32768}const src=audio.createBufferSource();src.buffer=buf;src.connect(audio.destination);src.start(nextAudio);nextAudio+=n/rate}}
function advance(time){const combat=game.combat();if(combat!==lastCombat){input.release();lastCombat=combat}game.update(last?((time-last)/1000):0);last=time;renderer.upload(game.vertices());feedAudio();state.frames++}
function flat(t){if(session)return;advance(t);renderer.flat(canvas);requestAnimationFrame(flat)}
function point(ev){const r=canvas.getBoundingClientRect();return [(ev.clientX-r.left)/r.width,(ev.clientY-r.top)/r.height]}
function ray(frame,source){try{const pose=frame.getPose(source.targetRaySpace,space);return pose&&board?intersect(pose.transform,board):null}catch{return null}}
function onSelectStart(e){if(board){const uv=ray(e.frame,e.inputSource);input.start(e.inputSource,uv);if(uv)state.selects++}}
function onSelectEnd(e){input.end(e.inputSource,ray(e.frame,e.inputSource)??input.active.get(e.inputSource)?.latest)}
async function enter(){
 if(entering||session)return;entering=true;xrButton.disabled=true;
 try{
 const requested=navigator.xr.requestSession('immersive-vr',{optionalFeatures:['local-floor','hand-tracking']});
 if(!audio)sound();const s=await requested;session=s;
 s.addEventListener('end',ended,{once:true});
 const g=renderer.gl;await g.makeXRCompatible();const layer=new XRWebGLLayer(s,g,{alpha:false,antialias:true,depth:true});s.updateRenderState({baseLayer:layer,depthNear:.025,depthFar:50});
 try{space=await s.requestReferenceSpace('local-floor')}catch{space=await s.requestReferenceSpace('local')}
 space.addEventListener('reset',()=>{input.release();board=null});
 s.addEventListener('selectstart',onSelectStart);
 s.addEventListener('selectend',onSelectEnd);
 s.addEventListener('inputsourceschange',e=>{for(const source of e.removed)input.end(source,null,true)});
 s.addEventListener('visibilitychange',()=>{if(s.visibilityState==='hidden'){input.release();game.event('suspend');game.event('audio-lost')}else{game.event('foreground');if(audio)game.event('audio-ready')}});
 input.release();board=null;last=0;state.lifecycle.entered++;xrButton.textContent='Exit VR';xrButton.disabled=false;recenter.hidden=false;note('Immersive XR: look and pinch to select. Board remains anchored.');
 s.requestAnimationFrame(frame);
 }catch(e){if(session){try{await session.end()}catch{}session=null}xrButton.disabled=false;note('Could not enter immersive VR: '+e.message)}
 finally{entering=false}
}
function ended(){input.release();if(game.wantsExit())game.reset();session=null;board=null;last=0;state.lifecycle.exited++;xrButton.textContent='Enter VR';xrButton.disabled=false;recenter.hidden=true;game.event('foreground');if(audio)game.event('audio-ready');note('Exited XR. Touch/desktop mode.');requestAnimationFrame(flat)}
function frame(t,f){const s=f.session;if(s!==session)return;s.requestAnimationFrame(frame);const pose=f.getViewerPose(space);if(!pose)return;if(!board)board=anchor(pose.transform);
 for(const source of input.active.keys())input.move(source,ray(f,source));
 advance(t);const layer=s.renderState.baseLayer;renderer.begin(layer.framebuffer);
 for(const view of pose.views){renderer.draw(multiply(multiply(view.projectionMatrix,view.transform.inverse.matrix),board.matrix),layer.getViewport(view),true)}
 state.lastViewCount=pose.views.length;if(pose.views.length>=2)state.stereoFrames++;
 if(game.wantsExit()){input.release();s.end().catch(()=>{})}
}
async function main(){
if(location.pathname.includes("/native/webxr/"))for(const link of document.querySelectorAll('footer a[href$="-OFL.txt"]'))link.href="../game/fonts/"+link.getAttribute("href");
renderer=new Renderer(canvas);game=await Engine.load(await (await fetch('./pact.wasm')).arrayBuffer());input=new PointerInput(game);game.control=action=>{if(action==='exit')session?.end();else{input.release();board=null}};note('Ready • touch or mouse. Checking immersive WebXR…');
canvas.addEventListener('pointerdown',e=>{e.preventDefault();canvas.setPointerCapture(e.pointerId);if(!audio)sound();input.start(e.pointerId,point(e))});canvas.addEventListener('pointermove',e=>input.move(e.pointerId,point(e)));canvas.addEventListener('pointerup',e=>input.end(e.pointerId,point(e)));canvas.addEventListener('pointercancel',e=>input.end(e.pointerId,null,true));canvas.addEventListener('lostpointercapture',e=>input.end(e.pointerId,null,true));
const keys=new Set();const steer=()=>game.event('move',+(keys.has('ArrowRight')||keys.has('d'))-+(keys.has('ArrowLeft')||keys.has('a')),+(keys.has('ArrowDown')||keys.has('s'))-+(keys.has('ArrowUp')||keys.has('w')));
window.addEventListener('keydown',e=>{if(e.target.tagName==='BUTTON')return;if(['ArrowLeft','ArrowRight','ArrowUp','ArrowDown','w','a','s','d',' '].includes(e.key)){e.preventDefault();keys.add(e.key);steer();if(e.key===' ')game.event('fire',1);if(!audio)sound()}else if(e.key==='r'&&session){input.release();board=null}});
window.addEventListener('keyup',e=>{keys.delete(e.key);steer();if(e.key===' ')game.event('fire',0)});
window.addEventListener('blur',()=>{keys.clear();steer();input.release();game.event('fire',0)});
document.addEventListener('visibilitychange',()=>{if(document.hidden&&!session){input.release();game.event('suspend');game.event('audio-lost')}else if(!document.hidden){game.event('foreground');if(audio)game.event('audio-ready')}});
window.addEventListener('pagehide',()=>{input.release();game.event('suspend')});
xrButton.onclick=()=>session?session.end():enter();soundButton.onclick=sound;recenter.onclick=()=>{input.release();board=null};
requestAnimationFrame(flat);
try{if(window.isSecureContext&&navigator.xr&&await navigator.xr.isSessionSupported('immersive-vr')){xrButton.disabled=false;note('Immersive WebXR available. Touch mode is also ready.')}else note('Touch/desktop mode ready • immersive VR not exposed by this browser.')}catch{note('Touch/desktop mode ready • XR feature query failed.')}
if(new URLSearchParams(location.search).has('qa'))window.__PACT_QA__={state,game,input,renderer};
}
main().catch(e=>{note('Startup failed: '+e.message);console.error(e)});
