// Minimal WASI Preview 1 host for this reactor. Only the game's private save
// slots are virtualized; paths cannot escape this in-memory filesystem.
export function createWasi(storage){
 let writable=true;try{storage??=globalThis.localStorage}catch{writable=false}
 let memory;const fds=new Map([[0,{kind:2}],[1,{kind:2}],[2,{kind:2}],[3,{kind:3,path:''}]]),files=new Map(),dirs=new Set(['','save']);
 try{const saved=JSON.parse(storage?.getItem('nemesis-pact-native-webxr-v1')||'{}');if(!saved||typeof saved!=='object'||Array.isArray(saved))throw Error('Invalid save container');for(const [p,v] of Object.entries(saved)){if(!/^save\/[A-Za-z0-9_.-]+$/.test(p)||!Array.isArray(v)||v.length>262144||!v.every(x=>Number.isInteger(x)&&x>=0&&x<=255))throw Error('Invalid save slot');files.set(p,Uint8Array.from(v))}}catch{writable=false;files.clear()}
 const bytes=()=>new Uint8Array(memory.buffer),dv=()=>new DataView(memory.buffer),write=(p,n)=>dv().setUint32(p,n,true),write64=(p,n)=>dv().setBigUint64(p,BigInt(n),true),read=(p,n)=>new TextDecoder().decode(bytes().subarray(p,p+n));
 const save=()=>{if(!writable)return false;try{storage?.setItem('nemesis-pact-native-webxr-v1',JSON.stringify(Object.fromEntries([...files].map(([k,v])=>[k,[...v]]))));return true}catch{return false}};
 const path=(fd,p,n)=>{let raw=read(p,n).replace(/^\.\//,'');if(raw.includes('\0')||raw.startsWith('/')||raw.split('/').includes('..'))return null;return [fds.get(fd)?.path??'',raw].filter(Boolean).join('/').replace(/\/$/,'')};
 const stat=(p,type,size)=>{bytes().fill(0,p,p+64);bytes()[p+16]=type;write64(p+24,1);write64(p+32,size||0)};
 const iov=(p,n)=>Array.from({length:n},(_,i)=>[dv().getUint32(p+i*8,true),dv().getUint32(p+i*8+4,true)]);
 const fs={
 args_sizes_get:(a,b)=>(write(a,0),write(b,0),0),args_get:()=>0,environ_sizes_get:(a,b)=>(write(a,0),write(b,0),0),environ_get:()=>0,
 clock_time_get:(id,_precision,out)=>(write64(out,BigInt(Math.floor((id===0?Date.now():performance.now())*1e6))),0),
 clock_res_get:(_id,out)=>(write64(out,1000),0),
 random_get:(p,n)=>{for(let i=0;i<n;i+=65536)crypto.getRandomValues(bytes().subarray(p+i,p+Math.min(n,i+65536)));return 0},
 proc_exit:n=>{throw Error('WASI proc_exit '+n)},sched_yield:()=>0,
 fd_prestat_get:(fd,p)=>{if(fd!==3)return 8;bytes().fill(0,p,p+8);write(p+4,1);return 0},
 fd_prestat_dir_name:(fd,p,n)=>{if(fd!==3)return 8;if(n)bytes()[p]=46;return 0},
 fd_fdstat_get:(fd,p)=>{const f=fds.get(fd);if(!f)return 8;bytes().fill(0,p,p+24);bytes()[p]=f.kind;write64(p+8,0xffffffffffffffffn);write64(p+16,0xffffffffffffffffn);return 0},
 fd_filestat_get:(fd,p)=>{const f=fds.get(fd);if(!f)return 8;stat(p,f.kind,files.get(f.path)?.length);return 0},
 path_filestat_get:(fd,_flags,p,n,out)=>{const name=path(fd,p,n);if(name===null)return 76;if(dirs.has(name)){stat(out,3,0);return 0}if(!files.has(name))return 44;stat(out,4,files.get(name).length);return 0},
 path_create_directory:(fd,p,n)=>{const name=path(fd,p,n);if(name===null||!/^save$/.test(name))return 76;if(dirs.has(name))return 20;dirs.add(name);return 0},
 path_open:(fd,_dirflags,p,n,flags,_base,_inh,fdflags,out)=>{const name=path(fd,p,n);if(name===null||!/^save(?:\/[A-Za-z0-9_.-]+)?$/.test(name))return 76;let kind=4;if(dirs.has(name))kind=3;else if(!files.has(name)){if(!(flags&1))return 44;files.set(name,new Uint8Array(0))}else if(flags&4)return 20;if(flags&8)files.set(name,new Uint8Array(0));let newfd=4;while(fds.has(newfd))newfd++;fds.set(newfd,{kind,path:name,pos:fdflags&1?files.get(name)?.length||0:0});write(out,newfd);return 0},
 fd_read:(fd,p,n,out)=>{const f=fds.get(fd);if(!f)return 8;if(f.kind!==4){write(out,0);return 0}let count=0;const data=files.get(f.path);if(!data)return 44;for(const [at,len] of iov(p,n)){const part=data.subarray(f.pos,f.pos+len);bytes().set(part,at);f.pos+=part.length;count+=part.length;if(part.length<len)break}write(out,count);return 0},
 fd_write:(fd,p,n,out)=>{let count=0;const f=fds.get(fd);if(!f)return 8;for(const [at,len] of iov(p,n)){if(f.kind===4){let data=files.get(f.path);if(!data)return 44;if(f.pos+len>262144)return 22;if(f.pos+len>data.length){const extended=new Uint8Array(f.pos+len);extended.set(data);data=extended;files.set(f.path,data)}data.set(bytes().subarray(at,at+len),f.pos);f.pos+=len}else if(fd===1||fd===2){console[fd===2?'warn':'log'](read(at,len))}count+=len}write(out,count);return 0},
 fd_seek:(fd,off,whence,out)=>{const f=fds.get(fd);if(!f||f.kind!==4)return 8;let pos=(whence===0?0:whence===1?f.pos:files.get(f.path).length)+Number(off);if(pos<0||pos>262144)return 28;f.pos=pos;write64(out,pos);return 0},
 fd_tell:(fd,out)=>{const f=fds.get(fd);if(!f)return 8;write64(out,f.pos||0);return 0},
 fd_close:fd=>{if(fd<4||!fds.has(fd))return 8;fds.delete(fd);return 0},fd_sync:()=>0,fd_datasync:()=>0,
 path_rename:(a,p,n,b,q,m)=>{const src=path(a,p,n),dst=path(b,q,m);if(!src||!dst||!src.startsWith('save/')||!dst.startsWith('save/'))return 76;if(!files.has(src))return 44;const prior=files.get(dst),data=files.get(src);files.set(dst,data);files.delete(src);if(!save()){files.set(src,data);if(prior)files.set(dst,prior);else files.delete(dst);return 29}return 0},
 path_unlink_file:(fd,p,n)=>{const name=path(fd,p,n);if(!name||!name.startsWith('save/'))return 76;const data=files.get(name);if(!data)return 44;files.delete(name);if(!save()){files.set(name,data);return 29}return 0},
 };
 return {imports:new Proxy(fs,{get:(target,key)=>target[key]??(()=>52)}),attach(m){memory=m}};
}
