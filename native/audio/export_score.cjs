const fs=require('node:fs');
const {TRACKS,MODES}=require('../../src/score.js');
const inst={pluck:'Pluck',metal:'Metal',bell:'Bell',keys:'Keys',glass:'Glass',wide:'Wide'};
const q=xs=>'{'+xs.join(',')+'}';
const masks=xs=>xs.reduce((n,t)=>n|(1<<t),0);
const rows=TRACKS.map(t=>{
 const groove=t.groove,calm=groove==='ambient',bass=calm?[0,8]:groove==='half'?[0,6,10]:groove==='sync'?[0,3,7,10,14]:t.boss?[0,2,6,8,10,14]:[0,6,8,14];
 const kicks={four:[0,4,8,12],broken:[0,3,8,10],half:[0,10],sync:[0,7,10],breaks:[0,6,8,11],soft:[0,8],assault:[0,4,6,8,12,14]};
 const vals=[t.bpm,t.root,q(MODES[t.mode]),q(t.chords),q(t.motif),masks(t.rhythm),masks(bass),masks(kicks[groove]||[]),t.swing.toFixed(2)+'f','Instrument::'+inst[t.lead],t.bass==='drive',calm,t.boss,groove==='half',groove==='breaks'||groove==='broken'];
 return '    {'+vals.join(', ')+'}, // '+t.name;
});
fs.writeFileSync(require('node:path').join(__dirname,'score.inc'),'// Authored track data from src/score.js. Regenerate with node native/audio/export_score.cjs.\n'+rows.join('\n')+'\n');
