// Browser GPU diagnostic: run from a same-origin WebXR page's console.
// Two actual independent frustums, depth-buffer occlusion, shader and color
// pipeline are exercised without using a fake HMD's rendered pixels.
import {Renderer} from './renderer.mjs';
import {anchor,multiply,SCALE} from './geometry.mjs';
const I=()=>new Float32Array([1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1]);
export function verifyStereoDepth(){
 const canvas=document.createElement('canvas');canvas.width=640;canvas.height=480;
 const r=new Renderer(canvas),g=r.gl;
 const bytes=new Uint8Array(12*16),d=new DataView(bytes.buffer);let offset=0;
 const plane=(z,edge,color)=>{
   for(const [x,y] of [[-edge,-edge],[edge,-edge],[-edge,edge],[edge,-edge],[edge,edge],[-edge,edge]]){
      d.setFloat32(offset,x+640,true);d.setFloat32(offset+4,y+400,true);d.setFloat32(offset+8,z,true);
      d.setUint32(offset+12,color,true);offset+=16;
   }
 };
 plane(60,55,0xff30ff30);plane(-40,150,0xff3030ff); // Near triangle intentionally submitted before far one.
 r.upload(bytes);
 const eyes=[-.032,.032].map(x=>{
   const view=I();view[12]=-x;view[5]=Math.cos(.22);view[6]=Math.sin(.22);view[9]=-Math.sin(.22);view[10]=Math.cos(.22);
   const proj=new Float32Array([1.45,0,0,0,0,1.08,0,0,0,0,-1.001,-1,0,0,-.0501,0]);
   const m=multiply(multiply(proj,view),anchor({matrix:I()}).matrix);
   const project=z=>{const v=z*SCALE,w=m[7]*v+m[15];return [(m[4]*v+m[12])/w,(m[5]*v+m[13])/w].map((n,i)=>(n*.5+.5)*[640,480][i])};
   const high=project(60),low=project(-40);
   r.begin(null);r.draw(m,{x:0,y:0,width:640,height:480},false);
   const pixel=new Uint8Array(4);g.readPixels(Math.round(high[0]),Math.round(high[1]),1,1,g.RGBA,g.UNSIGNED_BYTE,pixel);
   return {high,low,pixel:[...pixel],gl:g.getError()};
 });
 const disparity=z=>Math.abs(eyes[0][z][0]-eyes[1][z][0]);
 const result={eyes,nearDisparity:disparity('high'),farDisparity:disparity('low')};
 if(eyes.some(e=>e.gl!==0||e.pixel[1]<180||e.pixel[1]<2*e.pixel[0])||result.nearDisparity<=result.farDisparity+.5)throw Error(JSON.stringify(result));
 return result;
}
