export const WIDTH=1.05,SCALE=WIDTH/1280,DEPTH=800*SCALE,FORWARD=.85,DOWN=.30;
export function multiply(a,b){const out=new Float32Array(16);for(let c=0;c<4;c++)for(let r=0;r<4;r++)for(let k=0;k<4;k++)out[c*4+r]+=a[k*4+r]*b[c*4+k];return out}
export function anchor(head){
    const m=head.matrix,yaw=Math.atan2(-m[2],m[0]),s=Math.sin(yaw),c=Math.cos(yaw);
    const position=[m[12]-FORWARD*s,m[13]-DOWN,m[14]-FORWARD*c];
    return {yaw,position,matrix:new Float32Array([c,0,-s,0,0,1,0,0,s,0,c,0,...position,1])};
}
export function intersect(ray,board){
    const m=ray.matrix,[x,y,z]=board.position,s=Math.sin(board.yaw),c=Math.cos(board.yaw);
    const px=m[12]-x,py=m[13]-y,pz=m[14]-z,dx=-m[8],dy=-m[9],dz=-m[10];
    if(!Number.isFinite(py)||py<=0||dy>=-.0001)return null;
    const t=-py/dy,wx=px+t*dx,wz=pz+t*dz;
    return [(c*wx-s*wz)/WIDTH+.5,(s*wx+c*wz)/DEPTH+.5];
}
export const flatMatrix=new Float32Array([2/WIDTH,0,0,0,0,0,-.5,0,0,-2/DEPTH,0,0,0,0,0,1]);
export class PointerInput{
    constructor(game){this.game=game;this.active=new Map()}
    start(id,uv){if(!this.valid(uv)||this.active.has(id))return;const [u,v]=uv;if(v>1&&v<1.14){this.active.set(id,{kind:u<.5?'recenter':'exit',start:uv});return}
        if(v>1)return;const button=this.game.buttonAt(uv);let kind=button?'button':'none';
        if(!button&&this.game.combat()){const left=(u<.5)!==this.game.leftHanded();kind=left?'steer':'aim';if([...this.active.values()].some(x=>x.kind===kind))kind='none'}
        this.active.set(id,{kind,button,start:uv,latest:uv});
        if(kind==='steer')this.game.event('move',0,0);
        if(kind==='aim'){this.game.event('aim',u,v);this.game.event('fire',1,0)}
    }
    move(id,uv){const state=this.active.get(id);if(!state||!uv)return;state.latest=uv;const clamp=(v,n=1)=>Math.max(-n,Math.min(n,v));
        if(state.kind==='steer'){const d=uv.map((n,i)=>n-state.start[i]);this.game.relative()?this.game.event('xr-steer-offset',clamp(d[0]),clamp(d[1])):this.game.event('move',clamp(d[0]*9),clamp(d[1]*7))}
        if(state.kind==='aim')this.game.event('aim',Math.max(0,clamp(uv[0])),Math.max(0,clamp(uv[1])));
    }
    end(id,uv,cancel=false){const state=this.active.get(id);if(!state)return;this.active.delete(id);
        if(!cancel&&uv&&state.kind==='button'&&this.game.buttonAt(uv)?.id===state.button.id){const b=state.button;this.game.event(this.game.combat()?'xr-ui-click':'click',b.u,b.v)}
        if(!cancel&&uv&&uv[1]>1&&uv[1]<1.14&&uv[0]>=0&&uv[0]<=1&&state.kind===(uv[0]<.5?'recenter':'exit'))this.game.control(state.kind);
        if(state.kind==='steer'){this.game.event('move',0,0);this.game.event('xr-steer-lost',0,0)}
        if(state.kind==='aim'){this.game.event('fire',0,0);this.game.event('aim',-1,-1)}
    }
    release(){for(const id of this.active.keys())this.end(id,null,true)}
    valid(uv){return uv&&uv.every(Number.isFinite)&&uv[0]>=0&&uv[0]<=1&&uv[1]>=0&&uv[1]<=1.14}
}
