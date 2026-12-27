import {SCALE,flatMatrix,WIDTH,DEPTH} from './geometry.mjs';
const vert=`#version 300 es
layout(location=0)in vec3 aPos;layout(location=1)in vec4 aColor;
uniform mat4 uClip;uniform bool uOverlay;out vec4 vColor;out vec2 vPixel;
vec3 linearRGB(vec3 c){return mix(c/12.92,pow((c+0.055)/1.055,vec3(2.4)),greaterThan(c,vec3(0.04045)));}
void main(){vColor=vec4(linearRGB(aColor.rgb),aColor.a);vPixel=aPos.xy;bool ui=aPos.z < -4000.;vec3 p=vec3((aPos.x-640.)*${SCALE}, ui?0.001:aPos.z*${SCALE},(aPos.y-400.)*${SCALE});gl_Position=uClip*vec4(p,1.);
if(ui)gl_Position.z=-.999*gl_Position.w;
if(ui!=uOverlay)gl_Position=vec4(2.,2.,2.,1.);
}`;
const frag=`#version 300 es
precision mediump float;in vec4 vColor;in vec2 vPixel;out vec4 color;
void main(){if(vPixel.x<0.||vPixel.x>1280.||vPixel.y<0.||vPixel.y>800.)discard;color=vColor;}
`;
const vTex=`#version 300 es
layout(location=0)in vec3 a;layout(location=1)in vec2 uv;uniform mat4 clip;out vec2 t;void main(){t=uv;gl_Position=clip*vec4(a,1.);}`;
const fTex=`#version 300 es
precision mediump float;in vec2 t;uniform sampler2D tex;out vec4 color;void main(){color=texture(tex,t);}`;
const compositeVert=`#version 300 es
out vec2 t;void main(){vec2 p=vec2(float((gl_VertexID<<1)&2),float(gl_VertexID&2));t=p;gl_Position=vec4(p*2.-1.,0.,1.);}`;
const compositeFrag=`#version 300 es
precision highp float;in vec2 t;uniform sampler2D image;uniform bool encodeSRGB;out vec4 color;
vec3 displayRGB(vec3 c){return mix(c*12.92,1.055*pow(max(c,0.),vec3(1./2.4))-.055,greaterThan(c,vec3(.0031308)));}
void main(){vec4 v=texture(image,t);color=vec4(encodeSRGB?displayRGB(v.rgb):v.rgb,1.);}`;
export class Renderer{
constructor(canvas){
this.gl=canvas.getContext('webgl2',{alpha:false,antialias:true,xrCompatible:true});const g=this.gl;if(!g)throw Error('WebGL 2 unavailable');
const program=(vs,fs)=>{const p=g.createProgram();for(const [type,src] of [[g.VERTEX_SHADER,vs],[g.FRAGMENT_SHADER,fs]]){const sh=g.createShader(type);g.shaderSource(sh,src);g.compileShader(sh);if(!g.getShaderParameter(sh,g.COMPILE_STATUS))throw Error(g.getShaderInfoLog(sh));g.attachShader(p,sh);g.deleteShader(sh)}g.linkProgram(p);if(!g.getProgramParameter(p,g.LINK_STATUS))throw Error(g.getProgramInfoLog(p));return p};
this.program=program(vert,frag);this.clip=g.getUniformLocation(this.program,'uClip');this.overlay=g.getUniformLocation(this.program,'uOverlay');
this.vao=g.createVertexArray();g.bindVertexArray(this.vao);this.vbo=g.createBuffer();g.bindBuffer(g.ARRAY_BUFFER,this.vbo);g.enableVertexAttribArray(0);g.vertexAttribPointer(0,3,g.FLOAT,false,16,0);g.enableVertexAttribArray(1);g.vertexAttribPointer(1,4,g.UNSIGNED_BYTE,true,16,12);
this.tp=program(vTex,fTex);this.tclip=g.getUniformLocation(this.tp,'clip');this.tvao=g.createVertexArray();g.bindVertexArray(this.tvao);const tb=g.createBuffer();g.bindBuffer(g.ARRAY_BUFFER,tb);const x=WIDTH/2,z0=DEPTH/2+.005,z1=DEPTH/2+DEPTH*.14;
g.bufferData(g.ARRAY_BUFFER,new Float32Array([-x,.004,z0,0,0,x,.004,z0,1,0,-x,.004,z1,0,1,x,.004,z0,1,0,x,.004,z1,1,1,-x,.004,z1,0,1]),g.STATIC_DRAW);
g.enableVertexAttribArray(0);g.vertexAttribPointer(0,3,g.FLOAT,false,20,0);g.enableVertexAttribArray(1);g.vertexAttribPointer(1,2,g.FLOAT,false,20,12);
const c=document.createElement('canvas');c.width=1024;c.height=100;const ctx=c.getContext('2d');ctx.fillStyle='#12263e';ctx.fillRect(0,0,1024,100);ctx.strokeStyle='#74bad7';ctx.lineWidth=3;ctx.strokeRect(3,3,506,94);ctx.strokeRect(515,3,506,94);ctx.fillStyle='#e7f9ff';ctx.textAlign='center';ctx.textBaseline='middle';ctx.font='600 42px system-ui';ctx.fillText('RECENTER',256,50);ctx.fillText('EXIT VR',768,50);
this.texture=g.createTexture();g.bindTexture(g.TEXTURE_2D,this.texture);g.texImage2D(g.TEXTURE_2D,0,g.SRGB8_ALPHA8,g.RGBA,g.UNSIGNED_BYTE,c);g.texParameteri(g.TEXTURE_2D,g.TEXTURE_MIN_FILTER,g.LINEAR);g.texParameteri(g.TEXTURE_2D,g.TEXTURE_MAG_FILTER,g.LINEAR);g.texParameteri(g.TEXTURE_2D,g.TEXTURE_WRAP_S,g.CLAMP_TO_EDGE);g.texParameteri(g.TEXTURE_2D,g.TEXTURE_WRAP_T,g.CLAMP_TO_EDGE);
this.comp=program(compositeVert,compositeFrag);this.compEncode=g.getUniformLocation(this.comp,'encodeSRGB');this.compVAO=g.createVertexArray();this.target=null;this.targetEncoding=g.LINEAR;this.surface=null;
g.bindVertexArray(null);g.enable(g.BLEND);g.blendFuncSeparate(g.SRC_ALPHA,g.ONE_MINUS_SRC_ALPHA,g.ONE,g.ONE_MINUS_SRC_ALPHA);g.disable(g.CULL_FACE);this.count=0;
}
upload(bytes){const g=this.gl;g.bindBuffer(g.ARRAY_BUFFER,this.vbo);g.bufferData(g.ARRAY_BUFFER,bytes,g.DYNAMIC_DRAW);this.count=bytes.byteLength/16}
// Per-eye sRGB attachment performs correct linear-light blending of the
// original 1.4 gradients, gold glints and translucent particles. Composite
// only the final color; world triangles still use each eye's actual projection.
surfaceFor(w,h){
 const g=this.gl;
 if(this.surface?.w===w&&this.surface?.h===h)return this.surface;
 if(this.surface){const old=this.surface;g.deleteFramebuffer(old.fbo);g.deleteTexture(old.color);g.deleteRenderbuffer(old.depth);if(old.msFbo){g.deleteFramebuffer(old.msFbo);g.deleteRenderbuffer(old.msColor);g.deleteRenderbuffer(old.msDepth)}}
 const fbo=g.createFramebuffer(),color=g.createTexture(),depth=g.createRenderbuffer();
 g.bindTexture(g.TEXTURE_2D,color);g.texStorage2D(g.TEXTURE_2D,1,g.SRGB8_ALPHA8,w,h);
 g.texParameteri(g.TEXTURE_2D,g.TEXTURE_MIN_FILTER,g.LINEAR);g.texParameteri(g.TEXTURE_2D,g.TEXTURE_MAG_FILTER,g.LINEAR);
 g.texParameteri(g.TEXTURE_2D,g.TEXTURE_WRAP_S,g.CLAMP_TO_EDGE);g.texParameteri(g.TEXTURE_2D,g.TEXTURE_WRAP_T,g.CLAMP_TO_EDGE);
 g.bindRenderbuffer(g.RENDERBUFFER,depth);g.renderbufferStorage(g.RENDERBUFFER,g.DEPTH_COMPONENT24,w,h);
 g.bindFramebuffer(g.FRAMEBUFFER,fbo);g.framebufferTexture2D(g.FRAMEBUFFER,g.COLOR_ATTACHMENT0,g.TEXTURE_2D,color,0);g.framebufferRenderbuffer(g.FRAMEBUFFER,g.DEPTH_ATTACHMENT,g.RENDERBUFFER,depth);
 if(g.checkFramebufferStatus(g.FRAMEBUFFER)!==g.FRAMEBUFFER_COMPLETE)throw Error('sRGB eye framebuffer incomplete');
 const target={w,h,fbo,color,depth};
 // Reuse one multisample target across both eyes; do not allocate two large copies.
 const supported=g.getInternalformatParameter(g.RENDERBUFFER,g.SRGB8_ALPHA8,g.SAMPLES);
 const samples=[...supported].find(x=>x>=2&&x<=4)||0;
 if(samples){const msFbo=g.createFramebuffer(),msColor=g.createRenderbuffer(),msDepth=g.createRenderbuffer();
   g.bindRenderbuffer(g.RENDERBUFFER,msColor);g.renderbufferStorageMultisample(g.RENDERBUFFER,samples,g.SRGB8_ALPHA8,w,h);
   g.bindRenderbuffer(g.RENDERBUFFER,msDepth);g.renderbufferStorageMultisample(g.RENDERBUFFER,samples,g.DEPTH_COMPONENT24,w,h);
   g.bindFramebuffer(g.FRAMEBUFFER,msFbo);g.framebufferRenderbuffer(g.FRAMEBUFFER,g.COLOR_ATTACHMENT0,g.RENDERBUFFER,msColor);g.framebufferRenderbuffer(g.FRAMEBUFFER,g.DEPTH_ATTACHMENT,g.RENDERBUFFER,msDepth);
   if(g.checkFramebufferStatus(g.FRAMEBUFFER)===g.FRAMEBUFFER_COMPLETE){Object.assign(target,{msFbo,msColor,msDepth})}
   else{g.deleteFramebuffer(msFbo);g.deleteRenderbuffer(msColor);g.deleteRenderbuffer(msDepth)}
 }
 return this.surface=target;
}
begin(framebuffer){const g=this.gl;this.target=framebuffer;g.bindFramebuffer(g.FRAMEBUFFER,framebuffer);this.targetEncoding=g.LINEAR;
 try{const encoding=g.getFramebufferAttachmentParameter(g.FRAMEBUFFER,framebuffer?g.COLOR_ATTACHMENT0:g.BACK,g.FRAMEBUFFER_ATTACHMENT_COLOR_ENCODING);if(g.getError()===g.NO_ERROR&&encoding===g.SRGB)this.targetEncoding=g.SRGB}catch{}
 g.clearColor(.018,.025,.055,1);g.clearDepth(1);g.depthMask(true);g.clear(g.COLOR_BUFFER_BIT|g.DEPTH_BUFFER_BIT)
}
draw(matrix,viewport,xr=false){const g=this.gl,s=this.surfaceFor(viewport.width,viewport.height),{w,h}=s;
 g.bindFramebuffer(g.FRAMEBUFFER,s.msFbo||s.fbo);g.viewport(0,0,w,h);g.clearColor(.003,.006,.014,1);g.clearDepth(1);g.depthMask(true);g.clear(g.COLOR_BUFFER_BIT|g.DEPTH_BUFFER_BIT);
 g.enable(g.BLEND);g.bindVertexArray(this.vao);g.useProgram(this.program);g.uniformMatrix4fv(this.clip,false,matrix);g.enable(g.DEPTH_TEST);g.depthFunc(g.LEQUAL);g.depthMask(true);g.uniform1i(this.overlay,0);g.drawArrays(g.TRIANGLES,0,this.count);g.disable(g.DEPTH_TEST);g.depthMask(false);g.uniform1i(this.overlay,1);g.drawArrays(g.TRIANGLES,0,this.count);
 if(xr){g.useProgram(this.tp);g.bindVertexArray(this.tvao);g.uniformMatrix4fv(this.tclip,false,matrix);g.activeTexture(g.TEXTURE0);g.bindTexture(g.TEXTURE_2D,this.texture);g.drawArrays(g.TRIANGLES,0,6)}
 if(s.msFbo){g.bindFramebuffer(g.READ_FRAMEBUFFER,s.msFbo);g.bindFramebuffer(g.DRAW_FRAMEBUFFER,s.fbo);g.blitFramebuffer(0,0,w,h,0,0,w,h,g.COLOR_BUFFER_BIT,g.NEAREST)}
 g.bindFramebuffer(g.FRAMEBUFFER,this.target);g.viewport(viewport.x,viewport.y,viewport.width,viewport.height);g.disable(g.BLEND);g.useProgram(this.comp);g.bindVertexArray(this.compVAO);g.activeTexture(g.TEXTURE0);g.bindTexture(g.TEXTURE_2D,s.color);g.uniform1i(this.compEncode,this.targetEncoding!==g.SRGB);g.drawArrays(g.TRIANGLES,0,3);g.depthMask(true)
}
flat(canvas){const d=Math.min(devicePixelRatio,2),w=Math.max(1,Math.round(canvas.clientWidth*d)),h=Math.max(1,Math.round(canvas.clientHeight*d));if(canvas.width!==w||canvas.height!==h){canvas.width=w;canvas.height=h}
this.begin(null);this.draw(flatMatrix,{x:0,y:0,width:w,height:h})}
}
