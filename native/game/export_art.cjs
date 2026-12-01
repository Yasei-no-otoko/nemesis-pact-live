// Asset authoring only. The native game builds from the checked-in catalog.
const fs = require('node:fs');
const path = require('node:path');
const {Scene, shapes, STRIDE} = require('../../src/scenery040.js');
const result = ['// Authored model assemblies exported from meshes3d.js and scenery040.js.'];
function record(name, setup) {
    const scene = new Scene();
    setup(scene);
    result.push('static constexpr Part '+name+'[] = {');
    for (const shape of Object.keys(shapes)) {
        const values = scene.groups[shape];
        for (let n=0; n<values.length; n+=STRIDE) {
            const [x,y,z,angle,sx,sy,sz,layer,r,g,b,rough,metal,emit,hit,tilt] = values.slice(n,n+STRIDE);
            if (layer<0) continue;
            const fields = [x,y,z,angle,sx,sy,sz,r,g,b,rough,metal,emit,tilt];
            if (!fields.every(Number.isFinite)) throw new Error('Invalid model '+name);
            result.push('{Shape::'+shape+','+fields.map(v=>Number(v.toFixed(4)).toFixed(4)+'f').join(',')+'},');
        }
    }
    result.push('};');
}
for (let i=0;i<6;i++) {
    record('floor'+i,s=>s.floor(1280,800,i,'NEMESIS'));
    record('boss'+i,s=>s.boss({x:0,y:0,rot:0,phase:1},i,0,1));
}
record('titleFloor',s=>s.floor(1280,800,0,'TITLE'));
record('contactFloor',s=>{s.living=true; s.floor(1280,800,0,'FIRST-CONTACT')});
for(const kit of ['vanguard','wraith','bastion']) record(kit,s=>{s.airframe=kit; s.ship(0,0,0,1,0)});
for(const type of ['chaser','turret','spinner','lancer','warden','harrier','prism','carrier']) {
    record(type,s=>s.enemy({type,x:0,y:0,r:type==='carrier'?28:20,rot:0,spawn:0},0,{x:10,y:0}));
}
fs.writeFileSync(path.join(__dirname,'models.inc'),result.join('\n')+'\n');
