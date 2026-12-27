import {SCALE,flatMatrix,WIDTH,DEPTH} from './geometry.mjs';
const vert=`#version 300 es
layout(location=0)in vec3 aPos;layout(location=1)in vec4 aColor;
uniform mat4 uClip;uniform bool uOverlay;out vec4 vColor;out vec2 vPixel;
void main(){vColor=aColor;vPixel=aPos.xy;bool ui=aPos.z < -4000.;vec3 p=vec3((aPos.x-640.)*${SCALE}, ui?0.001:aPos.z*${SCALE},(aPos.y-400.)*${SCALE});gl_Position=uClip*vec4(p,1.);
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
this.texture=g.createTexture();g.bindTexture(g.TEXTURE_2D,this.texture);g.texImage2D(g.TEXTURE_2D,0,g.RGBA,g.RGBA,g.UNSIGNED_BYTE,c);g.texParameteri(g.TEXTURE_2D,g.TEXTURE_MIN_FILTER,g.LINEAR);g.texParameteri(g.TEXTURE_2D,g.TEXTURE_MAG_FILTER,g.LINEAR);g.texParameteri(g.TEXTURE_2D,g.TEXTURE_WRAP_S,g.CLAMP_TO_EDGE);g.texParameteri(g.TEXTURE_2D,g.TEXTURE_WRAP_T,g.CLAMP_TO_EDGE);
g.bindVertexArray(null);g.enable(g.BLEND);g.blendFunc(g.SRC_ALPHA,g.ONE_MINUS_SRC_ALPHA);g.disable(g.CULL_FACE);this.count=0;
}
upload(bytes){const g=this.gl;g.bindBuffer(g.ARRAY_BUFFER,this.vbo);g.bufferData(g.ARRAY_BUFFER,bytes,g.DYNAMIC_DRAW);this.count=bytes.byteLength/16}
begin(framebuffer){const g=this.gl;g.bindFramebuffer(g.FRAMEBUFFER,framebuffer);g.clearColor(.018,.025,.055,1);g.clearDepth(1);g.depthMask(true);g.clear(g.COLOR_BUFFER_BIT|g.DEPTH_BUFFER_BIT)}
draw(matrix,viewport,xr=false){const g=this.gl;g.viewport(viewport.x,viewport.y,viewport.width,viewport.height);g.bindVertexArray(this.vao);g.useProgram(this.program);g.uniformMatrix4fv(this.clip,false,matrix);g.enable(g.DEPTH_TEST);g.depthFunc(g.LEQUAL);g.depthMask(true);g.uniform1i(this.overlay,0);g.drawArrays(g.TRIANGLES,0,this.count);g.disable(g.DEPTH_TEST);g.depthMask(false);g.uniform1i(this.overlay,1);g.drawArrays(g.TRIANGLES,0,this.count);
if(xr){g.useProgram(this.tp);g.bindVertexArray(this.tvao);g.uniformMatrix4fv(this.tclip,false,matrix);g.activeTexture(g.TEXTURE0);g.bindTexture(g.TEXTURE_2D,this.texture);g.drawArrays(g.TRIANGLES,0,6)}g.depthMask(true)}
flat(canvas){const d=Math.min(devicePixelRatio,2),w=Math.max(1,Math.round(canvas.clientWidth*d)),h=Math.max(1,Math.round(canvas.clientHeight*d));if(canvas.width!==w||canvas.height!==h){canvas.width=w;canvas.height=h}
this.begin(null);this.draw(flatMatrix,{x:0,y:0,width:w,height:h})}
}
