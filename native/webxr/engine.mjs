import {createWasi} from './wasi.mjs';
export class Engine{
 static async load(bytes,storage){const wasi=createWasi(storage);const {instance}=await WebAssembly.instantiate(bytes,{wasi_snapshot_preview1:wasi.imports});wasi.attach(instance.exports.memory);instance.exports._initialize();return new Engine(instance.exports)}
 constructor(e){this.e=e;this.tmp=e.malloc(2048);this.control=()=>{};this.reset()}
 reset(){const e=this.e;if(this.id){this.event('suspend');e.pact_game_destroy(this.id)}this.id=e.pact_game_create();this.buttons=[];this.str(0,'save');this.str(100,globalThis.navigator?.language||'en');e.pact_game_configure(this.id,this.tmp,this.tmp+100);e.pact_game_configure_xr(this.id,1,0,0);this.event('foreground');this.event('audio-lost');this.refresh()}
 str(offset,s){const p=this.tmp+offset,d=new Uint8Array(this.e.memory.buffer);d.set(new TextEncoder().encode(s+'\0'),p);return p}
 event(action,x=0,y=0){this.e.pact_game_event(this.id,this.str(0,action),x,y)}
 combat(){return !!this.e.pact_game_in_combat(this.id)}
 leftHanded(){return !!this.e.pact_game_left_handed(this.id)}
 relative(){return !!this.e.pact_game_uses_relative_hand(this.id)}
 update(dt){this.e.pact_game_update(this.id,Math.max(0,Math.min(dt,.05)));this.refresh()}
 refresh(){const e=this.e,n=e.pact_game_button_count(this.id),buttons=[];for(let i=0;i<n;i++){const p=this.tmp+256;const id=e.pact_game_button_id(this.id,i);if(!e.pact_game_button(this.id,i,p,p+4,p+8,p+12,p+16,1024))continue;const view=new DataView(e.memory.buffer),x=view.getFloat32(p,true)/1280,y=view.getFloat32(p+4,true)/800,w=view.getFloat32(p+8,true)/1280,h=view.getFloat32(p+12,true)/800;const raw=new Uint8Array(e.memory.buffer,p+16,1024),end=raw.indexOf(0);buttons.push({id,x,y,w,h,u:x+w/2,v:y+h/2,text:new TextDecoder().decode(raw.subarray(0,end<0?1024:end))})}this.buttons=buttons}
 buttonAt([u,v]){return this.buttons.find(b=>u>=b.x&&u<=b.x+b.w&&v>=b.y&&v<=b.y+b.h)}
 vertices(){const p=this.e.pact_game_vertices(this.id,this.tmp+128);const n=new DataView(this.e.memory.buffer).getUint32(this.tmp+128,true);return new Uint8Array(this.e.memory.buffer,p,n*16)}
 audio(frames,rate){const p=this.e.pact_web_audio(this.id,frames,rate);return new Int16Array(this.e.memory.buffer,p,frames*2)}
 wantsExit(){return !!this.e.pact_game_wants_exit(this.id)}
 destroy(){this.event('suspend');this.e.pact_game_destroy(this.id);this.e.free(this.tmp)}
}
