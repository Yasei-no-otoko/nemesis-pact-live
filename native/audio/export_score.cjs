'use strict';
const fs = require('node:fs');
const { TRACKS, MODES } = require('../../src/score.js');
const inst = { pluck:'Pluck', metal:'Metal', bell:'Bell', keys:'Keys', glass:'Glass', wide:'Wide' };
const notes = xs => '{' + xs.join(',') + '}';
const mask = xs => xs.reduce((n,t) => n | (1 << t), 0);
if (TRACKS.length !== 17) throw Error('Expected title, hangar, interlude, 6 sector/boss pairs and 2 finales');
const rows = TRACKS.map((t, i) => {
    if (t.chords.length !== 8 || t.motif.length !== 16 || t.answer.length !== 16 ||
        t.rhythm.length > 8 || !inst[t.lead] || typeof t.name !== 'string' || !t.name.trim() ||
        !Number.isInteger(t.bpm) || t.bpm <= 0 ||
        (i >= 3 && i <= 14 && (t.stage !== Math.floor((i - 3) / 2) || t.boss !== (i % 2 === 0))))
        throw Error('Check score data or cue order for ' + t.id);
    const data = [t.bpm, t.root, notes(MODES[t.mode]), notes(t.chords), notes(t.motif), notes(t.answer),
                  mask(t.rhythm), mask(t.bassLine), mask(t.kick), t.swing.toFixed(2) + 'f',
                  'Instrument::' + inst[t.lead], t.bass === 'drive', t.groove === 'ambient', t.boss,
                  t.groove === 'half', t.groove === 'breaks' || t.groove === 'broken', JSON.stringify(t.name)];
    return '    {' + data.join(', ') + '},';
});
const header = '// Authored track data from src/score.js. Regenerate with node native/audio/export_score.cjs.\n';
fs.writeFileSync(require('node:path').join(__dirname,'score.inc'), header + rows.join('\n') + '\n');
