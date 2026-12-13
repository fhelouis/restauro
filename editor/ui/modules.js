// FCP RESTAURO - moduli: elenco, manopole, scelte e piccole grafiche. Comune all'editor (app.js), allo spettro dentro
// la DAW e ai plugin di un solo modulo (mini/mini.js).
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
'use strict';
const $ = s => document.querySelector(s);
const el = (tag, cls, html) => { const e = document.createElement(tag); if (cls) e.className = cls; if (html != null) e.innerHTML = html; return e; };
const clamp = (v, a, b) => Math.min(b, Math.max(a, v));
const esc = s => String(s == null ? '' : s).replace(/[&<>"]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));

let dprScale = 1;  // i moduli staccati ingrandiscono la pagina: la grafica resta nitida
const dpr = () => (window.devicePixelRatio || 1) * dprScale;
function fit(c) {
  const r = dpr(), w = Math.round(c.clientWidth * r), h = Math.round(c.clientHeight * r);
  if (c.width !== w || c.height !== h) { c.width = w; c.height = h; }
  const g = c.getContext('2d'); g.setTransform(r, 0, 0, r, 0, 0); g.clearRect(0, 0, c.clientWidth, c.clientHeight); return g;
}
function line(g, x0, y0, x1, y1) { g.beginPath(); g.moveTo(Math.round(x0) + .5, Math.round(y0) + .5); g.lineTo(Math.round(x1) + .5, Math.round(y1) + .5); g.stroke(); }
let PARAMS = {};         // id -> {name,min,max,def,unit,steps,log,labels}
const MODS = [
  { grp: 'DAMAGE', color: '#E8A06E', mods: [
    { k: 'clip', name: 'Clipping', alias: 'de-clip declip distortion overload distorsione', on: 'clipOn', p: ['clipLevel'], gfx: 'clip', note: 'Rebuilds the peaks cut flat by overload.' },
    { k: 'click', name: 'Clicks', alias: 'de-click declick ticks pops clic', on: 'clickOn', p: ['clickSens', 'clickWidth'], gfx: 'click', note: 'Clicks and digital ticks.' },
    { k: 'crackle', name: 'Crackle', alias: 'de-crackle vinyl', on: 'crackOn', p: ['crackSens'], gfx: 'crackle', note: 'Vinyl crackle and fine ticks.' },
    { k: 'mouth', name: 'Mouth Noise', alias: 'mouth de-click lip saliva', on: 'mouthOn', p: ['mouthSens'], gfx: 'mouth', note: 'Lip smacks and saliva inside the words.' },
    { k: 'hum', name: 'Hum', alias: 'de-hum dehum buzz mains', on: 'humOn', p: ['humFreq', 'humHarm', 'humAmount'], gfx: 'hum', note: 'Mains hum and its harmonics, without notches.' },
    { k: 'plosive', name: 'Plosives', alias: 'de-plosive pops p b', on: 'plosOn', p: ['plosSens', 'plosFreq', 'plosRange'], gfx: 'plosive', note: 'P and B pops on the microphone.' },
    { k: 'repair', name: 'Retouch', alias: 'spectral repair', local: true, gfx: 'repair', note: 'Removes a sound you selected and fills the hole with what is around it.',
      p: [{ id: 'mode', name: 'Mode', labels: ['SOFTEN', 'REBUILD', 'REPEAT'], def: 0 }, { id: 'strength', name: 'Strength', min: 0, max: 100, def: 100, unit: '%' },
        { id: 'ref', name: 'Around', min: 50, max: 1500, def: 250, unit: 'ms' }] },
    { k: 'interpolate', name: 'Infill', alias: 'interpolate samples', local: true, gfx: 'interpolate', p: [], note: 'Redraws a few broken milliseconds from the sound on both sides. Zoom in and select up to 80 ms.' },
    { k: 'recovery', name: 'Lost Highs', alias: 'spectral recovery phone mp3', local: true, gfx: 'recovery', note: 'Rebuilds the highs lost in a phone call, a video call or an MP3, from what is left under the cut.',
      p: [{ id: 'mode', name: 'Cut', labels: ['AUTO', 'MANUAL'], def: 0 }, { id: 'cut', name: 'Cut at', min: 1500, max: 18000, def: 8000, unit: 'Hz', log: true }, { id: 'top', name: 'Up to', min: 4000, max: 22000, def: 16000, unit: 'Hz', log: true }, { id: 'level', name: 'Level', min: -18, max: 12, def: 0, unit: 'dB' }] },
    { k: 'wow', name: 'Tape Drift', alias: 'wow flutter tape speed', local: true, gfx: 'wow', note: 'Straightens tape and vinyl that waver in pitch, following the held notes. It needs music: where the notes do not agree it touches nothing.',
      p: [{ id: 'mode', name: 'Fix', labels: ['BOTH', 'WOW', 'FLUTTER'], def: 0 }, { id: 'amount', name: 'Amount', min: 0, max: 100, def: 100, unit: '%' }] },
    { k: 'dropouts', name: 'Dropouts', alias: 'holes gaps radio mic', local: true, gfx: 'dropouts', note: 'Finds the holes of radio microphones, calls and worn tapes, and fills them from both sides.',
      p: [{ id: 'sens', name: 'Sensitivity', min: 0, max: 100, def: 50, unit: '%' }, { id: 'max', name: 'Longest', min: 5, max: 100, def: 60, unit: 'ms' }] }] },
  { grp: 'NOISE & ROOM', color: '#3FB3A0', mods: [
    { k: 'noise', name: 'Noise', alias: 'de-noise denoise hiss spectral rumore', on: 'noiseOn', p: ['noiseMode', 'noiseRed', 'noiseThresh', 'noiseSmooth'], gfx: 'noise', learn: 'noise', note: 'Hiss, hum beds, air. Adaptive, or LEARN from a piece with only noise.' },
    { k: 'reverb', name: 'Less Room', alias: 'de-reverb dereverb echo reverb eco riverbero rimbombo', on: 'verbOn', p: ['verbRed', 'verbTime'], gfx: 'reverb', note: 'Takes the room off the sound.' },
    { k: 'wind', name: 'Wind', alias: 'de-wind', on: 'windOn', p: ['windSens', 'windRed', 'windFreq'], gfx: 'wind', note: 'Wind and air rumble on the microphone, under the voice.' },
    { k: 'rustle', name: 'Rustle', alias: 'de-rustle clothes lavalier', local: true, gfx: 'rustle', note: 'Clothes brushing a lapel microphone. The neural network keeps the voice aside; only the gusts are taken from the rest.',
      p: [{ id: 'sens', name: 'Sensitivity', min: 0, max: 100, def: 50, unit: '%' }, { id: 'red', name: 'Reduction', min: 0, max: 40, def: 24, unit: 'dB' }, { id: 'top', name: 'Below', min: 1000, max: 16000, def: 6000, unit: 'Hz', log: true }] },
    { k: 'bleed', name: 'Bleed', alias: 'de-bleed spill leakage headphones', local: true, gfx: 'bleed', ref: true, note: 'Takes out of this track what another track leaked into it: headphones, the singer next door, the guitar in the vocal microphone.',
      p: [{ id: 'amount', name: 'Amount', min: 0, max: 100, def: 100, unit: '%' }, { id: 'red', name: 'Reduction', min: 0, max: 40, def: 24, unit: 'dB' }] },
    { k: 'feedback', name: 'Feedback', alias: 'de-feedback howl whistle larsen fischio', local: true, gfx: 'feedback', note: 'Microphone howl: finds the thin whistles that grow and stay, and takes away only those.',
      p: [{ id: 'sens', name: 'Sensitivity', min: 0, max: 100, def: 50, unit: '%' }, { id: 'red', name: 'Reduction', min: 0, max: 60, def: 40, unit: 'dB' }] },
    { k: 'guitar', name: 'Guitar Noise', alias: 'guitar de-noise squeak pick amp', local: true, gfx: 'guitar', note: 'Fingers squeaking on the strings, the tick of the pick, the buzz and hiss of the amplifier.',
      p: [{ id: 'squeak', name: 'Squeaks', min: 0, max: 36, def: 18, unit: 'dB', off: true }, { id: 'pick', name: 'Pick', min: 0, max: 24, def: 0, unit: 'dB', off: true }, { id: 'amp', name: 'Amp', min: 0, max: 24, def: 0, unit: 'dB', off: true }, { id: 'sens', name: 'Sensitivity', min: 0, max: 100, def: 50, unit: '%' }] },
    { k: 'ambience', name: 'Room Tone', alias: 'ambience match', local: true, gfx: 'ambience', learn: 'ambience', note: 'Fills the holes with the room tone of the recording. LEARN it from a quiet piece, or let it find one nearby.',
      p: [{ id: 'mode', name: 'Mode', labels: ['FILL', 'ADD'], def: 0 }, { id: 'level', name: 'Level', min: -24, max: 12, def: 0, unit: 'dB' }] },
    { k: 'breath', name: 'Breaths', alias: 'breath control', on: 'breathOn', p: ['breathMode', 'breathSens', 'breathRed', 'breathBelow', 'breathFade'], gfx: 'breath', note: 'Breaths between the phrases.' },
    { k: 'ess', name: 'Esses', alias: 'de-ess deesser sibilance sibilanti', on: 'essOn', p: ['essThresh', 'essRange', 'essSplit'], gfx: 'ess', note: 'Spectral de-esser: only the sibilance.' }] },
  { grp: 'VOICE', color: '#EEE7D8', mods: [
    { k: 'isolate', name: 'Voice Only', alias: 'dialogue isolate voice isolate music rebalance vocal', local: true, gfx: 'isolate', note: 'A neural network separates the voice from everything else. Turn the voice all the way down to keep only the background.',
      p: [{ id: 'voice', name: 'Voice', min: -60, max: 12, def: 0, unit: 'dB', off: true }, { id: 'rest', name: 'Background', min: -60, max: 12, def: -60, unit: 'dB', off: true }] },
    { k: 'contour', name: 'Intonation', alias: 'dialogue contour pitch', local: true, gfx: 'contour', note: 'Redraws the melody of a spoken phrase: select it and move its start, middle and end. Expression flattens or lifts the way it is said.',
      p: [{ id: 'start', name: 'Start', min: -6, max: 6, def: 0, unit: 'st', dec: 2 }, { id: 'mid', name: 'Middle', min: -6, max: 6, def: 0, unit: 'st', dec: 2 }, { id: 'end', name: 'End', min: -6, max: 6, def: 0, unit: 'st', dec: 2 }, { id: 'range', name: 'Expression', min: 0, max: 200, def: 100, unit: '%' }] },
    { k: 'tone', name: 'Tone', alias: 'body air calda brillante', on: 'toneOn', p: ['toneLows', 'toneHighs', 'toneBoom', 'toneCut', 'toneCutFreq'], gfx: 'tone', note: 'Brings back body and air; tames boom and rumble.' },
    { k: 'level', name: 'Steady Level', alias: 'leveler volume', on: 'levelOn', p: ['levelTarget', 'levelLufs', 'levelSpeed', 'levelStrength', 'levelPeaks', 'levelGate', 'levelGateDb'], gfx: 'level', note: 'Keeps the voice at one volume without raising the pauses.' },
    { k: 'pause', name: 'Pauses', alias: 'gate silence', on: 'pauseOn', p: ['pauseDetect', 'pauseThresh', 'pauseDepth', 'pauseMin', 'pauseFadeOut', 'pauseFadeIn'], gfx: 'pause', note: 'Lowers the room between the phrases.' }] },
  { grp: 'SPLIT & SHAPE', color: '#C9A7E0', mods: [
    { k: 'center', name: 'Mid & Sides', alias: 'center extract mid side', local: true, gfx: 'center', note: 'Splits a stereo mix into what sits in the middle and what sits at the sides.',
      p: [{ id: 'center', name: 'Center', min: -60, max: 12, def: 0, unit: 'dB', off: true }, { id: 'sides', name: 'Sides', min: -60, max: 12, def: -60, unit: 'dB', off: true }, { id: 'focus', name: 'Focus', min: 0, max: 100, def: 50, unit: '%' }] },
    { k: 'deconstruct', name: 'Layers', alias: 'deconstruct tonal noise transient', local: true, gfx: 'deconstruct', note: 'Three volumes inside one sound: the notes, the noise and the hits.',
      p: [{ id: 'tonal', name: 'Notes', min: -60, max: 12, def: 0, unit: 'dB', off: true }, { id: 'noise', name: 'Noise', min: -60, max: 12, def: 0, unit: 'dB', off: true }, { id: 'hits', name: 'Hits', min: -60, max: 12, def: 0, unit: 'dB', off: true }] },
    { k: 'timepitch', name: 'Stretch & Tune', alias: 'time pitch stretch transpose', local: true, gfx: 'timepitch', note: 'Length and pitch, one without the other. VOICE keeps the timbre where it is.',
      p: [{ id: 'mode', name: 'Sound', labels: ['VOICE', 'MUSIC'], def: 0 }, { id: 'time', name: 'Length', min: 50, max: 200, def: 100, unit: '%', log: true, dec: 1, app: true }, { id: 'pitch', name: 'Pitch', min: -12, max: 12, def: 0, unit: 'st', dec: 2 }] }] },
  { grp: 'MATCH & LEVEL', color: '#7FB2D6', mods: [
    { k: 'eq', name: 'EQ', alias: 'equalizer filter', local: true, gfx: 'eq', note: 'Linear phase: changes the tone, never the timing.',
      p: [{ id: 'lowCut', name: 'Low Cut', min: 20, max: 500, def: 20, unit: 'Hz', log: true, off: true }, { id: 'lowHz', name: 'Low', min: 60, max: 500, def: 150, unit: 'Hz', log: true }, { id: 'lowDb', name: 'Low Gain', min: -15, max: 15, def: 0, unit: 'dB' },
        { id: 'midHz', name: 'Mid', min: 200, max: 8000, def: 1000, unit: 'Hz', log: true }, { id: 'midDb', name: 'Mid Gain', min: -15, max: 15, def: 0, unit: 'dB' }, { id: 'midOct', name: 'Mid Width', min: .2, max: 3, def: 1, unit: 'oct', log: true },
        { id: 'highHz', name: 'High', min: 2000, max: 16000, def: 6000, unit: 'Hz', log: true }, { id: 'highDb', name: 'High Gain', min: -15, max: 15, def: 0, unit: 'dB' }, { id: 'highCut', name: 'High Cut', min: 3000, max: 20000, def: 20000, unit: 'Hz', log: true }] },
    { k: 'eqmatch', name: 'Sound Match', alias: 'eq match', local: true, gfx: 'eqmatch', learn: 'eq', note: 'Select a piece that sounds right, in any open file, and press LEARN; then select what has to sound like it.',
      p: [{ id: 'amount', name: 'Amount', min: 0, max: 100, def: 100, unit: '%' }, { id: 'range', name: 'Range', min: 1, max: 24, def: 12, unit: 'dB' }] },
    { k: 'loudness', name: 'Delivery Level', alias: 'loudness lufs control', local: true, gfx: 'loudness', note: 'Brings the file to a delivery level (BS.1770), peaks under the ceiling.',
      p: [{ id: 'target', name: 'Target', min: -36, max: -6, def: -16, unit: 'LUFS' }, { id: 'ceiling', name: 'Ceiling', min: -9, max: 0, def: -1, unit: 'dB' }] },
    { k: 'align', name: 'Mic Align', alias: 'align time two microphones sync', local: true, gfx: 'align', ref: true, refName: 'FOLLOW', note: 'Puts this track in time and in phase with another: two microphones, or two recorders that drift apart.',
      p: [{ id: 'mode', name: 'Delay', labels: ['FOLLOW IT', 'ONE VALUE'], def: 0 }, { id: 'offset', name: 'Keep late by', min: -20, max: 20, def: 0, unit: 'ms', dec: 2 }] },
    { k: 'azimuth', name: 'L/R Align', alias: 'azimuth', local: true, gfx: 'azimuth', note: 'Lines up left and right: tilted tape heads, two microphones.',
      p: [{ id: 'mode', name: 'Mode', labels: ['AUTO', 'MANUAL'], def: 0 }, { id: 'delay', name: 'Right is late', min: -2, max: 2, def: 0, unit: 'ms', dec: 3 }, { id: 'level', name: 'Right is louder', min: -12, max: 12, def: 0, unit: 'dB' }] },
    { k: 'phase', name: 'Wave Balance', alias: 'phase rotation', local: true, gfx: 'phase', note: 'Turns the phase so the wave is even above and below zero: more headroom, same sound.',
      p: [{ id: 'mode', name: 'Mode', labels: ['AUTO', 'MANUAL'], def: 0 }, { id: 'angle', name: 'Angle', min: -180, max: 180, def: 0, unit: '°' }] }] },
  { grp: 'TOOLS', color: '#8A918F', mods: [
    { k: 'gain', name: 'Gain', alias: 'volume', local: true, p: [{ id: 'db', name: 'Gain', min: -36, max: 36, def: 0, unit: 'dB' }], gfx: 'gain' },
    { k: 'normalize', name: 'Peak Level', alias: 'normalize', local: true, p: [{ id: 'peak', name: 'Peak', min: -24, max: 0, def: -1, unit: 'dB' }], gfx: 'gain' },
    { k: 'fadein', name: 'Fade In', local: true, p: [], gfx: 'fadein' }, { k: 'fadeout', name: 'Fade Out', local: true, p: [], gfx: 'fadeout' },
    { k: 'silence', name: 'Silence', alias: 'mute', local: true, p: [], gfx: 'silence' }, { k: 'invert', name: 'Flip Polarity', alias: 'invert phase', local: true, p: [], gfx: 'invert' },
    { k: 'channels', name: 'Channels', alias: 'channel operations mono stereo width swap', local: true, gfx: 'channels', note: 'Stereo width, left and right swapped, one side on both.',
      p: [{ id: 'mode', name: 'Do', labels: ['WIDTH', 'SWAP', 'L', 'R', 'M/S'], def: 0 }, { id: 'width', name: 'Width', min: 0, max: 200, def: 100, unit: '%' }, { id: 'balance', name: 'Balance', min: -12, max: 12, def: 0, unit: 'dB' }] },
    { k: 'signal', name: 'Tones & Bleep', alias: 'signal generator sweep test', local: true, gfx: 'signal', note: 'A bleep over a word, pink noise, or a 20 Hz - 20 kHz sweep. Select where.',
      p: [{ id: 'kind', name: 'Sound', labels: ['TONE', 'NOISE', 'SWEEP'], def: 0 }, { id: 'mode', name: 'Mode', labels: ['REPLACE', 'ADD'], def: 0 }, { id: 'hz', name: 'Pitch', min: 20, max: 16000, def: 1000, unit: 'Hz', log: true }, { id: 'level', name: 'Level', min: -60, max: 0, def: -20, unit: 'dB' }] },
    { k: 'similar', name: 'Find Alike', alias: 'find similar event', local: true, act: 'FIND', gfx: 'similar', note: 'Select one cough, beep or knock and press FIND: every sound like it gets selected, ready for one repair.',
      p: [{ id: 'sens', name: 'Sensitivity', min: 0, max: 100, def: 50, unit: '%' }] }] }
];
const MODMAP = {}; for (const g of MODS) for (const m of g.mods) MODMAP[m.k] = Object.assign(m, { color: g.color, grp: g.grp });
const VALS = {};  // valori per modulo: VALS[k][id]
const info = (m, p) => typeof p === 'string' ? Object.assign({ id: p }, PARAMS[p] || { name: p, min: 0, max: 1, def: 0, unit: '', steps: 0 }) : p;
function vals(k) {
  if (!VALS[k]) { VALS[k] = {}; for (const p of MODMAP[k].p) { const i = info(MODMAP[k], p); VALS[k][i.id] = i.def; } }
  return VALS[k];
}
const isChoice = i => i.labels || (i.steps >= 2 && i.steps <= 3 && !i.unit);
function fmtV(i, v) {
  if (i.off && v <= i.min + .5) return 'OFF';
  if (i.unit === 'oct') return v.toFixed(1) + ' oct';
  if (i.id === 'highCut' && v > 19900) return 'OFF';
  if (i.unit === '%' && i.dec) return v.toFixed(i.dec) + '%';
  if (i.unit === 'st') return (v > 0 ? '+' : '') + v.toFixed(2) + ' st';
  if (i.dec) return (v > 0 ? '+' : '') + v.toFixed(i.dec);
  if (i.unit === '°') return Math.round(v) + '°';
  if (i.unit === 'Hz') return v >= 1000 ? (v / 1000).toFixed(1) + 'k' : Math.round(v) + ' Hz';
  if (i.unit === 's') return v < 1 ? Math.round(v * 1000) + ' ms' : v.toFixed(2) + ' s';
  if (i.unit === 'ms') return v >= 10 ? Math.round(v) + ' ms' : v.toFixed(1) + ' ms';
  if (i.unit === 'dB') return (v > 0 && i.min < 0 ? '+' : '') + v.toFixed(Math.abs(v) < 10 ? 1 : 0) + ' dB';
  if (i.unit === 'LUFS') return v.toFixed(1);
  if (i.unit === '%') return Math.round(v) + '%';
  return (i.steps ? Math.round(v) : +v.toFixed(2)) + (i.unit ? ' ' + i.unit : '');
}
function norm(i, v) { return i.log && i.min > 0 ? Math.log(v / i.min) / Math.log(i.max / i.min) : (v - i.min) / (i.max - i.min); }
function denorm(i, u) {
  u = clamp(u, 0, 1);
  let v = i.log && i.min > 0 ? i.min * Math.pow(i.max / i.min, u) : i.min + u * (i.max - i.min);
  if (i.steps > 3) v = i.min + Math.round((v - i.min) / ((i.max - i.min) / (i.steps - 1))) * ((i.max - i.min) / (i.steps - 1));
  return v;
}
// manopola piccola: arco in rame, si trascina in verticale, doppio clic torna alla partenza
// v: oggetto coi valori; on: change (dopo ogni cambio), begin e end (gesto, per l'automazione della DAW)
function knob(m, i, v, on) {
  const ch = () => { show(); on.change && on.change(i); }, once = f => { on.begin && on.begin(i); f(); ch(); on.end && on.end(i); };
  const k = el('div', 'knob', `<svg viewBox="0 0 36 36"><path class="tr" d="" fill="none" stroke="#10171a" stroke-width="3.4" stroke-linecap="round"/><path class="ar" fill="none" stroke="${m.color}" stroke-width="3.4" stroke-linecap="round"/><circle cx="18" cy="18" r="10.5" fill="url(#kg)"/><line class="pt" x1="18" y1="18" x2="18" y2="9" stroke="${m.color}" stroke-width="2" stroke-linecap="round"/></svg><span class="kl">${esc(short(i.name))}</span><span class="kv"></span>`);
  const arc = (a0, a1) => { const p = a => { const r = (a - 90) * Math.PI / 180; return `${18 + 14 * Math.cos(r)} ${18 + 14 * Math.sin(r)}`; }; return `M${p(a0)}A14 14 0 ${a1 - a0 > 180 ? 1 : 0} 1 ${p(a1)}`; };
  const show = () => {
    const u = clamp(norm(i, v[i.id]), 0, 1), a = -135 + 270 * u;
    k.querySelector('.tr').setAttribute('d', arc(-135, 135));
    const bip = i.min < 0 && i.max > 0 && !i.log, z = bip ? -135 + 270 * (-i.min / (i.max - i.min)) : -135;
    k.querySelector('.ar').setAttribute('d', Math.abs(a - z) < .5 ? '' : arc(Math.min(a, z), Math.max(a, z)));
    k.querySelector('.pt').setAttribute('transform', `rotate(${a} 18 18)`);
    k.querySelector('.kv').textContent = fmtV(i, v[i.id]);
  };
  let d = null;
  k.addEventListener('mousedown', e => { d = { y: e.clientY, u: norm(i, v[i.id]) }; on.begin && on.begin(i); e.preventDefault(); });
  window.addEventListener('mousemove', e => { if (!d) return; const dy = (d.y - e.clientY) * (e.shiftKey ? .0012 : .006); v[i.id] = denorm(i, d.u + dy); ch(); });
  window.addEventListener('mouseup', () => { if (d && on.end) on.end(i); d = null; });
  k.addEventListener('wheel', e => { e.preventDefault(); once(() => { v[i.id] = denorm(i, norm(i, v[i.id]) - Math.sign(e.deltaY) * .02); }); }, { passive: false });
  k.addEventListener('dblclick', () => once(() => { v[i.id] = i.def; }));
  k.dataset.h = HELP[i.id] ? i.id : m.k + '.' + i.id; k.dataset.n = i.name; k.show = show; show();
  return k;
}
const SHORT = { 'Keep late by': 'LATE BY', Sensitivity: 'SENS', Reduction: 'REDUCE', 'Wind Sensitivity': 'SENS', 'Wind Reduction': 'REDUCE', 'Wind Frequency': 'BELOW', Background: 'BACKGR.', 'Right is late': 'R LATE', 'Right is louder': 'R LOUDER', 'Click Sensitivity': 'SENS', 'Crackle Sensitivity': 'SENS', 'Mouth Sensitivity': 'SENS', 'Plosive Sensitivity': 'SENS', 'Breath Sensitivity': 'SENS', 'Noise Reduction': 'REDUCE', 'Noise Threshold': 'THRESH', 'Noise Smoothing': 'SMOOTH', 'Noise Profile': 'PROFILE', 'Reverb Reduction': 'REDUCE', 'Reverb Time': 'TIME', 'Breath Reduction': 'REDUCE', 'Breath Mode': 'MODE', 'Breath Below Voice': 'BELOW', 'Breath Fade': 'FADE', 'Ess Threshold': 'THRESH', 'Ess Range': 'RANGE', 'Ess Split': 'SPLIT', 'Hum Frequency': 'FREQ', 'Hum Harmonics': 'HARM', 'Hum Amount': 'AMOUNT', 'Plosive Frequency': 'FREQ', 'Plosive Range': 'RANGE', 'Clip Level': 'LEVEL', 'Click Width': 'WIDTH', 'Recover Lows': 'LOWS', 'Recover Highs': 'HIGHS', 'Tame Boom': 'BOOM', 'Low Cut Frequency': 'CUT FREQ', 'Level Speed': 'SPEED', 'Level Strength': 'STRENGTH', 'Catch Peaks': 'PEAKS', 'Level Exclude': 'GATE', 'Exclude Below': 'GATE dB', 'Level Target': 'TARGET', 'Target Loudness': 'LUFS', 'Pause Detection': 'DETECT', 'Pause Threshold': 'THRESH', 'Pause Level': 'LEVEL', 'Shortest Pause': 'MIN', 'Pause Fade Out': 'OUT', 'Pause Fade In': 'IN' };
const short = n => (SHORT[n] || n).toUpperCase();

// piccola grafica del modulo: segue le manopole
function gfx(c, m, v, learned) {
  const g = fit(c), W = c.clientWidth, H = c.clientHeight, col = m.color, mid = H / 2;
  g.strokeStyle = '#121a1c'; for (let x = 0; x < W; x += 21) line(g, x, 0, x, H);
  const wav = (f, a, x0 = 0, x1 = W) => { g.beginPath(); for (let x = x0; x <= x1; x++) { const y = mid - f(x) * a; x === x0 ? g.moveTo(x, y) : g.lineTo(x, y); } };
  const rnd = s => { let r = s; return () => (r = (r * 16807) % 2147483647) / 2147483647; };
  const voice = x => Math.sin(x * .35) * .55 * (0.4 + .6 * Math.abs(Math.sin(x * .045))) + Math.sin(x * .9) * .15;
  g.lineWidth = 1.4;
  const base = 'rgba(138,145,143,.55)';
  switch (m.gfx) {
    case 'clip': {
      const lim = 1 - clamp(-v.clipLevel / 24, 0, 1) * .6, f = x => Math.sin(x * .07) * 1.1;
      wav(f, mid * .8); g.strokeStyle = base; g.setLineDash([2, 3]); g.stroke(); g.setLineDash([]);
      wav(x => clamp(f(x), -lim, lim), mid * .8); g.strokeStyle = '#8A918F'; g.stroke();
      wav(x => Math.abs(f(x)) > lim ? f(x) : NaN, mid * .8); g.strokeStyle = col; g.lineWidth = 2; g.stroke();
      break;
    }
    case 'click': case 'crackle': case 'mouth': {
      wav(voice, mid * .8); g.strokeStyle = base; g.stroke();
      const sens = v[m.p[0]] / 100, rr = rnd(7), n = m.gfx === 'click' ? 4 : m.gfx === 'mouth' ? 7 : 26;
      for (let i = 0; i < n; i++) { const x = 8 + rr() * (W - 16), h = (m.gfx === 'crackle' ? .35 : .9) * mid * (.4 + .6 * rr()), det = rr() < .25 + sens * .75; g.strokeStyle = det ? col : '#4b5452'; g.lineWidth = m.gfx === 'click' ? 1.2 + (v.clickWidth || 1) * .6 : 1.3; line(g, x, mid - h, x, mid + h * .6); }
      break;
    }
    case 'hum': {
      const fmx = 1200, X = f => 6 + Math.log(f / 40) / Math.log(fmx / 40) * (W - 12), n = Math.round(v.humHarm), a = v.humAmount / 100;
      for (let i = 1; i <= n; i++) { const f = v.humFreq * i; if (f > fmx) break; const h = (H - 10) / (1 + .25 * i), x = X(f); g.strokeStyle = '#4b5452'; line(g, x, H, x, H - h); g.strokeStyle = col; g.lineWidth = 2; line(g, x, H, x, H - h * (1 - a)); g.lineWidth = 1.2; g.beginPath(); g.arc(x, H - h, 1.8, 0, 7); g.fillStyle = col; g.fill(); }
      g.fillStyle = '#8A918F'; g.font = '9px Menlo'; g.fillText(Math.round(v.humFreq) + ' Hz × ' + n, 8, 12); break;
    }
    case 'plosive': {
      const burst = x => Math.exp(-Math.pow((x - W * .35) / 12, 2)) * Math.sin(x * .16) * 1.1, k = clamp(v.plosRange / 24, 0, 1);
      wav(x => voice(x) * .5 + burst(x), mid * .8); g.strokeStyle = base; g.stroke();
      wav(x => voice(x) * .5 + burst(x) * (1 - k), mid * .8); g.strokeStyle = col; g.stroke(); break;
    }
    case 'noise': case 'reverb': {
      const rr = rnd(11), red = m.gfx === 'noise' ? v.noiseRed / 40 : v.verbRed / 30;
      const spec = [...Array(64)].map((_, i) => { const s = Math.exp(-Math.pow((i - 14) / 9, 2)) * .9 + Math.exp(-Math.pow((i - 30) / 6, 2)) * .5; return { s, n: m.gfx === 'noise' ? .22 + .1 * rr() : .12 + .35 * Math.exp(-i / 22) * rr() }; });
      const bw = W / 64;
      spec.forEach((p, i) => { const y = p.s + p.n, y2 = p.s + p.n * (1 - red * .95); g.fillStyle = '#2b3533'; g.fillRect(i * bw, H - y * (H - 6), bw - 1, y * (H - 6)); g.fillStyle = col; g.globalAlpha = .9; g.fillRect(i * bw, H - y2 * (H - 6), bw - 1, y2 * (H - 6)); g.globalAlpha = 1; });
      if (m.gfx === 'noise' && learned && v.noiseMode > .5) { g.strokeStyle = '#FFF4E0'; g.setLineDash([3, 2]); g.beginPath(); spec.forEach((p, i) => { const x = (i + .5) * bw, y = H - p.n * (H - 6) - 2; i ? g.lineTo(x, y) : g.moveTo(x, y); }); g.stroke(); g.setLineDash([]); }
      break;
    }
    case 'breath': {
      const env = x => .15 + .8 * Math.max(0, Math.sin(x * .05 - .6)), br = x => (Math.sin(x * .05 - .6) < -.2 ? .25 : 0);
      const k = v.breathMode > .5 ? clamp((v.breathBelow - 6) / 44, 0, 1) : v.breathRed / 30;
      for (let x = 2; x < W; x += 3) { const b = br(x), h = (env(x) * .8 + b) * mid; g.strokeStyle = b ? '#4b5452' : base; line(g, x, mid - h, x, mid + h); if (b) { const h2 = h * (1 - k); g.strokeStyle = col; line(g, x, mid - h2, x, mid + h2); } }
      break;
    }
    case 'ess': {
      const X = f => 6 + Math.log(f / 100) / Math.log(200) * (W - 12), sp = X(v.essSplit);
      g.fillStyle = 'rgba(63,179,160,.12)'; g.fillRect(sp, 0, W - sp, H); g.strokeStyle = col; line(g, sp, 0, sp, H);
      g.beginPath(); for (let x = 0; x <= W; x++) { const u = x / W, y = H - 6 - (Math.exp(-Math.pow((u - .25) / .16, 2)) * 34 + Math.exp(-Math.pow((u - .82) / .07, 2)) * (40 - (x > sp ? v.essRange * 2.6 : 0))); x ? g.lineTo(x, y) : g.moveTo(x, y); } g.strokeStyle = col; g.stroke(); break;
    }
    case 'tone': {
      const lo = v.toneLows / 100, hi = v.toneHighs / 100, bm = v.toneBoom / 100, cut = Math.round(v.toneCut);
      g.strokeStyle = '#39423f'; line(g, 0, mid, W, mid);
      g.beginPath(); for (let x = 0; x <= W; x++) { const u = x / W; let d = 0; d += lo * .5 * Math.exp(-Math.pow((u - .22) / .12, 2)); d -= bm * .5 * Math.exp(-Math.pow((u - .34) / .07, 2)); d += hi * .55 * clamp((u - .6) * 3, 0, 1); if (cut) { const c = cut === 1 ? Math.log(v.toneCutFreq / 20) / Math.log(1000) * .9 : .12; if (u < c) d -= Math.pow((c - u) / c, 1.4) * 1.6; } const y = mid - d * (mid - 4); x ? g.lineTo(x, y) : g.moveTo(x, y); } g.strokeStyle = col; g.lineWidth = 1.8; g.stroke(); break;
    }
    case 'level': {
      const e = x => .25 + .75 * Math.abs(Math.sin(x * .025 + .4)) * (.5 + .5 * Math.sin(x * .011)), s = v.levelStrength / 100;
      for (let x = 2; x < W; x += 3) { const h = e(x) * mid * .95, t = .62 * mid, h2 = h * (1 - s) + t * s; g.strokeStyle = '#4b5452'; line(g, x, mid - h, x, mid + h); g.strokeStyle = col; g.globalAlpha = .85; line(g, x, mid - h2, x, mid + h2); g.globalAlpha = 1; }
      g.strokeStyle = 'rgba(127,224,204,.6)'; g.setLineDash([3, 3]); line(g, 0, mid - .62 * mid, W, mid - .62 * mid); g.setLineDash([]); break;
    }
    case 'pause': {
      const sp = x => Math.sin(x * .045) > -.35, dep = Math.pow(10, v.pauseDepth / 20);
      for (let x = 2; x < W; x += 3) { const h = (sp(x) ? .35 + .5 * Math.abs(Math.sin(x * .4)) : .22) * mid; g.strokeStyle = sp(x) ? base : '#4b5452'; line(g, x, mid - h, x, mid + h); if (!sp(x)) { const h2 = h * dep; g.strokeStyle = col; g.lineWidth = 2; line(g, x, mid - h2, x, mid + h2); g.lineWidth = 1.4; } }
      break;
    }
    case 'wind': {
      const X = f => Math.log(f / 20) / Math.log(200) * W, fm = X(v.windFreq), rr = rnd(9);
      g.fillStyle = 'rgba(63,179,160,.10)'; g.fillRect(0, 0, fm, H); g.strokeStyle = col; g.setLineDash([3, 3]); line(g, fm, 0, fm, H); g.setLineDash([]);
      for (let x = 2; x < W; x += 4) { const w = Math.exp(-x / (W * .2)) * (.8 + .2 * rr()), vo = .62 * Math.exp(-Math.pow((x - W * .5) / (W * .14), 2)), k = x < fm ? Math.pow(10, -v.windRed / 20) : 1, y = h => H - clamp(h, 0, 1) * (H - 6);
        g.fillStyle = '#39423f'; g.fillRect(x, y(Math.max(w, vo)), 3, H); g.fillStyle = col; g.fillRect(x, y(Math.max(w * k, vo)), 3, H); }
      break;
    }
    case 'ambience': {
      const rr = rnd(13), a = W * .38, b = W * .64, gn = Math.pow(10, v.level / 20), add = v.mode > .5;
      for (let x = 2; x < W; x += 3) { const hole = x > a && x < b, h = (.12 + .1 * rr()) * mid, vo = hole && !add ? 0 : (.75 * Math.abs(Math.sin(x * .05)) * Math.abs(Math.sin(x * .33)) + .04) * mid; g.strokeStyle = hole && !add ? '#4b5452' : base; line(g, x, mid - vo - (add ? 0 : h), x, mid + vo + (add ? 0 : h)); if (hole || add) { g.strokeStyle = col; const q = Math.min(mid - 2, h * gn); line(g, x, mid - q, x, mid + q); } }
      if (!add) { g.strokeStyle = col; g.setLineDash([3, 3]); line(g, a, 0, a, H); line(g, b, 0, b, H); g.setLineDash([]); } break;
    }
    case 'isolate': {
      const on = d => d <= -59.5 ? 0 : Math.min(1.25, Math.pow(10, d / 20)), gv = on(v.voice), gr = on(v.rest), rr = rnd(4);
      for (let x = 2; x < W; x += 3) { const h = (.25 + .5 * rr()) * mid; g.strokeStyle = '#313b39'; line(g, x, mid - h, x, mid + h); if (gr) { g.strokeStyle = '#3FB3A0'; g.globalAlpha = .75; line(g, x, mid - Math.min(mid - 2, h * gr), x, mid + Math.min(mid - 2, h * gr)); g.globalAlpha = 1; } }
      if (gv) { wav(x => clamp(voice(x) * gv * 1.2, -1.15, 1.15), mid * .8); g.strokeStyle = col; g.lineWidth = 2; g.stroke(); } else { wav(voice, mid * .95); g.strokeStyle = base; g.setLineDash([2, 3]); g.stroke(); g.setLineDash([]); } break;
    }
    case 'interpolate': {
      const a = W * .42, b = W * .58, f = x => Math.sin(x * .06) * .7 + Math.sin(x * .17 + 1) * .22;
      wav(f, mid * .8, 0, Math.floor(a)); g.strokeStyle = base; g.stroke(); wav(f, mid * .8, Math.ceil(b), W); g.stroke();
      wav(x => f(x) + Math.sin(x * 2.3) * .5, mid * .8, Math.ceil(a), Math.floor(b)); g.strokeStyle = '#4b5452'; g.stroke(); wav(f, mid * .8, Math.ceil(a), Math.floor(b)); g.strokeStyle = col; g.lineWidth = 2; g.stroke();
      for (let x = a; x <= b; x += 8) { g.fillStyle = col; g.beginPath(); g.arc(x, mid - f(x) * mid * .8, 2, 0, 7); g.fill(); } break;
    }
    case 'eqmatch': {
      g.strokeStyle = '#39423f'; line(g, 0, mid, W, mid); const r = v.ref, X = i => (i + .5) / 54 * W;
      if (!r) { g.fillStyle = '#6c7572'; g.font = '10px Arial'; g.textAlign = 'center'; g.fillText('LEARN the sound you want', W / 2, mid - 7); g.textAlign = 'left'; break; }
      const mx = Math.max(...r), Y = d => clamp(6 + (mx - d) / 60 * (H - 10), 4, H - 2);
      g.beginPath(); r.forEach((d, i) => i ? g.lineTo(X(i), Y(d)) : g.moveTo(X(i), Y(d))); g.lineTo(W, H); g.lineTo(0, H); g.fillStyle = col; g.globalAlpha = .12 + .3 * v.amount / 100; g.fill(); g.globalAlpha = 1;
      g.beginPath(); r.forEach((d, i) => i ? g.lineTo(X(i), Y(d)) : g.moveTo(X(i), Y(d))); g.strokeStyle = col; g.lineWidth = 1.8; g.stroke(); break;
    }
    case 'loudness': {
      const X = d => 10 + (d + 42) / 42 * (W - 20), y = mid - 4; g.fillStyle = '#1b2427'; g.fillRect(10, y, W - 20, 12);
      const gr = g.createLinearGradient(10, 0, W - 10, 0); gr.addColorStop(0, '#22464a'); gr.addColorStop(.7, col); gr.addColorStop(1, '#E8A06E'); g.fillStyle = gr; g.fillRect(10, y, X(v.target) - 10, 12);
      g.strokeStyle = '#FFF4E0'; line(g, X(v.target), y - 5, X(v.target), y + 17); g.strokeStyle = '#E8A06E'; line(g, X(v.ceiling), y - 5, X(v.ceiling), y + 17);
      g.font = '9px Menlo'; g.fillStyle = '#8A918F'; for (const d of [-36, -23, -16, -9]) g.fillText(d, X(d) - 8, H - 5); g.fillStyle = col; g.fillText(v.target.toFixed(1) + ' LUFS', 10, 13); break;
    }
    case 'azimuth': {
      const d = v.mode < .5 ? 5 : clamp(v.delay * 7, -14, 14), k = v.mode < .5 ? 1 : Math.pow(10, v.level / 20), f = x => Math.sin(x * .07) * .55 + Math.sin(x * .19) * .25;
      const one = (o, c, a) => { wav(x => clamp(f(x - o) * a, -1.15, 1.15), mid * .8); g.strokeStyle = c; g.stroke(); };
      one(0, base, 1); one(d, '#E8A06E', k); g.lineWidth = 2; one(d / 2, col, 1); g.font = '9px Menlo'; g.fillStyle = base; g.fillText('L', 4, 11); g.fillStyle = '#E8A06E'; g.fillText('R', 14, 11); break;
    }
    case 'phase': {
      const a = v.mode < .5 ? -80 : v.angle, r = mid - 6, f = ph => x => { let s = 0; for (let h = 1; h < 7; h++) s += Math.cos(x * .085 * h + ph) / h; return s * .45; };
      g.strokeStyle = '#39423f'; line(g, 64, mid, W, mid); wav(f(0), mid * .85, 64, W); g.strokeStyle = base; g.stroke(); wav(f(a * Math.PI / 180), mid * .85, 64, W); g.strokeStyle = col; g.lineWidth = 1.8; g.stroke();
      g.strokeStyle = '#39423f'; g.beginPath(); g.arc(30, mid, r, 0, 7); g.stroke(); g.strokeStyle = col; g.lineWidth = 2; const t = (a - 90) * Math.PI / 180; g.beginPath(); g.moveTo(30, mid); g.lineTo(30 + r * Math.cos(t), mid + r * Math.sin(t)); g.stroke(); break;
    }
    case 'repair': {
      const rr = rnd(5); for (let x = 0; x < W; x += 4) for (let y = 4; y < H; y += 5) { const a = .12 + .25 * rr() * Math.exp(-Math.abs(y - mid) / 30); g.fillStyle = `rgba(63,179,160,${a})`; g.fillRect(x, y, 3, 4); }
      const x0 = W * .42, x1 = W * .62, y0 = 12, y1 = H - 14; g.strokeStyle = col; g.setLineDash([4, 3]); g.strokeRect(x0 + .5, y0 + .5, x1 - x0, y1 - y0); g.setLineDash([]);
      if (v.mode === 0) { g.fillStyle = `rgba(232,160,110,${.4 * (1 - v.strength / 100) + .08})`; g.fillRect(x0, y0, x1 - x0, y1 - y0); }
      else if (v.mode === 1) for (let x = x0; x < x1; x += 4) for (let y = y0; y < y1; y += 5) { g.fillStyle = `rgba(232,160,110,${.2 + .4 * rr()})`; g.fillRect(x, y, 3, 4); }
      else { g.fillStyle = 'rgba(232,160,110,.45)'; const w = x1 - x0; for (let k = 0; k < 4; k++) { const xa = x0 - w + k * w / 4 + 2; g.fillRect(xa, y0 + 4 + k * 4, w / 5, 3); } g.strokeStyle = col; line(g, x0 - 6, mid, x0 + 4, mid); }
      break;
    }
    case 'feedback': {
      const k = Math.pow(10, -v.red / 20), rr = rnd(21), Y = [.28, .52, .74]; for (let x = 2; x < W; x += 5) for (let y = 5; y < H; y += 6) { g.fillStyle = `rgba(138,145,143,${.05 + .2 * rr() * Math.abs(Math.sin(x * .05))})`; g.fillRect(x, y, 4, 4); }
      Y.forEach((q, i) => { const x0 = W * (.12 + .2 * i), x1 = W * (.62 + .13 * i), y = q * H, g1 = g.createLinearGradient(x0, 0, x1, 0); g1.addColorStop(0, 'rgba(232,160,110,0)'); g1.addColorStop(.45, '#E8A06E'); g1.addColorStop(1, '#E8A06E'); g.globalAlpha = .25 + .75 * k; g.strokeStyle = g1; g.lineWidth = 2.4; line(g, x0, y, x1, y + .01); g.globalAlpha = 1;
        g.strokeStyle = col; g.lineWidth = 1; g.setLineDash([2, 3]); line(g, x0, y - 4, x1, y - 4); line(g, x0, y + 4, x1, y + 4); g.setLineDash([]); }); break;
    }
    case 'dropouts': {
      const f = x => Math.sin(x * .16) * .6 * (.6 + .4 * Math.sin(x * .03)) + Math.sin(x * .37) * .2, ho = [[.2, 5], [.45, 5 + v.max * .22], [.78, 8]].map(([a, w]) => [W * a, W * a + w]), inH = x => ho.some(([a, b]) => x >= a && x <= b);
      wav(x => inH(x) ? NaN : f(x), mid * .8); g.strokeStyle = base; g.stroke(); wav(x => inH(x) ? f(x) : NaN, mid * .8); g.strokeStyle = col; g.lineWidth = 2; g.stroke(); g.lineWidth = 1; g.strokeStyle = 'rgba(232,160,110,.35)'; g.setLineDash([2, 3]); for (const [a, b] of ho) { line(g, a, 4, a, H - 4); line(g, b, 4, b, H - 4); } g.setLineDash([]); break;
    }
    case 'guitar': {
      const ks = Math.pow(10, -v.squeak / 20), kp = Math.pow(10, -v.pick / 20), ka = Math.pow(10, -v.amp / 20); for (let i = 0; i < 4; i++) { const y = H * (.2 + .2 * i); g.strokeStyle = '#313b39'; line(g, 0, y, W, y); }
      for (let n = 0; n < 4; n++) { const x0 = 14 + n * W / 4, y = H * (.2 + .2 * ((n * 3) % 4)); g.beginPath(); for (let x = 0; x < W / 4 - 6; x++) { const q = y - Math.sin(x * .8) * 8 * Math.exp(-x / 22); x ? g.lineTo(x0 + x, q) : g.moveTo(x0 + x, q); } g.strokeStyle = base; g.stroke(); g.strokeStyle = col; g.globalAlpha = .2 + .8 * kp; line(g, x0, y - 4 - 10 * kp, x0, y + 4 + 10 * kp); g.globalAlpha = 1; }
      for (let x = 0; x < 34; x += 2) { g.strokeStyle = '#E8A06E'; g.globalAlpha = .15 + .85 * ks; const y = H * .62 - x * .8; line(g, W * .42 + x, y - 4 * ks, W * .42 + x, y + 4 * ks); } g.globalAlpha = .6 * ka; g.strokeStyle = '#8A918F'; line(g, 0, H - 4, W, H - 4); g.globalAlpha = 1; break;
    }
    case 'contour': {
      const Y = d => mid - d / 6 * (mid - 8), X = u => 12 + u * (W - 24), c = u => { const q = u < .5 ? u * 2 : (u - .5) * 2, s = .5 - .5 * Math.cos(Math.PI * q); return u < .5 ? v.start + (v.mid - v.start) * s : v.mid + (v.end - v.mid) * s; }, sp = u => Math.sin(u * 9 + .5) * 1.1 + Math.sin(u * 21) * .35;
      g.strokeStyle = '#39423f'; line(g, 0, mid, W, mid); const one = (f, cc, w) => { g.beginPath(); for (let i = 0; i <= 100; i++) { const x = X(i / 100), y = clamp(Y(f(i / 100)), 2, H - 2); i ? g.lineTo(x, y) : g.moveTo(x, y); } g.strokeStyle = cc; g.lineWidth = w; g.stroke(); };
      one(sp, '#4b5452', 1.2); one(u => sp(u) * v.range / 100 + c(u), '#E8A06E', 1.4); one(c, col, 1.8); for (const [u, d] of [[0, v.start], [.5, v.mid], [1, v.end]]) { g.fillStyle = col; g.beginPath(); g.arc(X(u), Y(d), 3.5, 0, 7); g.fill(); } break;
    }
    case 'align': {
      const f = x => (Math.sin(x * .24) * .6 + Math.sin(x * .51) * .3) * Math.exp(-Math.pow((x - W * .45) / (W * .2), 2)), y0 = H * .3, y1 = H * .72, one = (o, y, c, w) => { g.beginPath(); for (let x = 0; x <= W; x++) { const q = y - f(x - o) * 18; x ? g.lineTo(x, q) : g.moveTo(x, q); } g.strokeStyle = c; g.lineWidth = w; g.stroke(); }, k = v.offset * 1.2;
      one(0, y0, '#E8A06E', 1.5); one(26, y1, '#4b5452', 1.2); one(k, y1, col, 1.9); g.strokeStyle = 'rgba(127,224,204,.5)'; g.setLineDash([2, 3]); line(g, W * .45, 4, W * .45 + k, H - 4); g.setLineDash([]); break;
    }
    case 'eq': {
      g.strokeStyle = '#39423f'; line(g, 0, mid, W, mid); const F = x => 20 * Math.pow(1000, x / W), sh = (r, G) => G / (1 + r * r * .7 + r * .6), db = f => { let d = 0; if (v.lowCut > 20.5) d -= 10 * Math.log10(1 + Math.pow(v.lowCut / f, 8)); if (v.highCut < 19900) d -= 10 * Math.log10(1 + Math.pow(f / v.highCut, 8)); const o = Math.log2(f / v.midHz) / Math.max(.05, v.midOct); return d + sh(Math.pow(f / v.lowHz, 2), v.lowDb) + sh(Math.pow(v.highHz / f, 2), v.highDb) + v.midDb * Math.exp(-2.77 * o * o); }, Y = d => clamp(mid - d / 18 * (mid - 4), -2, H + 2);
      g.beginPath(); for (let x = 0; x <= W; x++) x ? g.lineTo(x, Y(db(F(x)))) : g.moveTo(x, Y(db(F(x)))); g.strokeStyle = col; g.lineWidth = 2; g.stroke(); g.lineTo(W, mid); g.lineTo(0, mid); g.fillStyle = col; g.globalAlpha = .14; g.fill(); g.globalAlpha = 1;
      for (const f of [v.lowHz, v.midHz, v.highHz]) { g.beginPath(); g.arc(Math.log(f / 20) / Math.log(1000) * W, Y(db(f)), 3, 0, 7); g.fillStyle = '#E8A06E'; g.fill(); } break;
    }
    case 'channels': {
      const md = Math.round(v.mode), f = x => Math.sin(x * .1) * .7, h = x => Math.sin(x * .17 + 1) * .6, y0 = H * .28, y1 = H * .73, w = md ? 1 : v.width / 200, one = (fn, y, c) => { g.beginPath(); for (let x = 18; x <= W; x++) { const q = y - fn(x) * 13; x > 18 ? g.lineTo(x, q) : g.moveTo(x, q); } g.strokeStyle = c; g.lineWidth = 1.7; g.stroke(); };
      const A = { 0: [x => f(x) * (.5 + w) + h(x) * (.5 - w), x => h(x) * (.5 + w) + f(x) * (.5 - w)], 1: [h, f], 2: [f, f], 3: [h, h], 4: [x => (f(x) + h(x)) / 2, x => (f(x) - h(x)) / 2] }[md]; one(A[0], y0, md === 1 || md === 3 ? '#E8A06E' : '#7FB2D6'); one(A[1], y1, md === 1 || md === 2 ? '#7FB2D6' : '#E8A06E');
      g.font = '9px Menlo'; g.fillStyle = '#8A918F'; g.fillText(md === 4 ? 'M' : 'L', 5, y0 + 3); g.fillText(md === 4 ? 'S' : 'R', 5, y1 + 3); break;
    }
    case 'signal': {
      const a = W * .3, b = W * .7, rr = rnd(6), A = clamp(1 + v.level / 60, .12, 1), kd = Math.round(v.kind), s = x => kd === 1 ? rr() * 2 - 1 : kd === 2 ? Math.sin(Math.pow((x - a) / (b - a), 2.2) * 60) : Math.sin((x - a) * (.12 + .5 * Math.log(v.hz / 20) / Math.log(800)));
      wav(x => x >= a && x <= b && v.mode < .5 ? NaN : voice(x), mid * .8); g.strokeStyle = base; g.stroke(); wav(x => x >= a && x <= b ? s(x) * A : NaN, mid * .8); g.strokeStyle = '#E8A06E'; g.lineWidth = 1.8; g.stroke(); break;
    }
    case 'similar': {
      const rr = rnd(8), n = 7, th = 1 - v.sens / 100; for (let i = 0; i < n; i++) { const x = 14 + i * (W - 28) / n, q = i === 2 ? 1 : .25 + .7 * rr(), on = q > th * .9; for (let k = 0; k < 4; k++) { g.fillStyle = on ? (i === 2 ? '#E8A06E' : '#7FE0CC') : '#39423f'; g.globalAlpha = .35 + .5 * rr(); g.fillRect(x + k * 4, mid - 14 * q + 5 * rr(), 3, 26 * q); } g.globalAlpha = 1; if (on) { g.strokeStyle = i === 2 ? '#E8A06E' : '#7FE0CC'; g.setLineDash([3, 2]); g.strokeRect(x - 4.5, mid - 18.5, 24, 37); g.setLineDash([]); } } break;
    }
    case 'rustle': {
      const rr = rnd(17), k = Math.pow(10, -v.red / 20), s = v.sens / 100;
      for (let x = 2; x < W; x += 3) { const gu = Math.max(0, Math.sin(x * .055 + .6)) ** 3 * (.45 + .5 * rr()), h = (.06 + gu) * mid, h2 = (.06 + (gu > .5 - .45 * s ? gu * k : gu)) * mid; g.strokeStyle = '#4b5452'; line(g, x, mid - h, x, mid + h); g.strokeStyle = col; g.globalAlpha = .8; line(g, x, mid - h2, x, mid + h2); g.globalAlpha = 1; }
      wav(x => voice(x) * .75, mid * .8); g.strokeStyle = '#EEE7D8'; g.lineWidth = 1.6; g.stroke(); break;
    }
    case 'bleed': {
      const b = x => Math.sin(x * .21) * .5 * Math.abs(Math.sin(x * .03 + .5)), k = 1 - v.amount / 100 * (1 - Math.pow(10, -v.red / 20)), y0 = H * .22, y1 = H * .68, one = (f, y, a, c, w) => { g.beginPath(); for (let x = 0; x <= W; x++) { const q = y - f(x) * a; x ? g.lineTo(x, q) : g.moveTo(x, q); } g.strokeStyle = c; g.lineWidth = w; g.stroke(); };
      one(b, y0, 18, '#E8A06E', 1.3); g.strokeStyle = 'rgba(232,160,110,.5)'; g.setLineDash([2, 3]); for (let x = W * .15; x < W; x += W * .23) line(g, x, y0 + 8, x + 7, y1 - 14); g.setLineDash([]);
      one(x => voice(x) + b(x) * .9, y1, 22, '#4b5452', 1.2); one(x => voice(x) + b(x) * .9 * k, y1, 22, col, 1.7); break;
    }
    case 'center': {
      const on = d => d <= -59.5 ? 0 : Math.min(1.2, Math.pow(10, d / 20)), gc = on(v.center), gs = on(v.sides), w = .30 - .2 * v.focus / 100;
      for (let x = 2; x < W; x += 4) { const u = x / W * 2 - 1, c = Math.exp(-u * u / (2 * w * w)), s = .25 + .5 * Math.abs(u), h = Math.max(c * .95, s), o = c * .95 >= s ? gc : gs; g.fillStyle = '#313b39'; g.fillRect(x, H - 12 - h * (H - 18), 3, h * (H - 18)); const q = Math.min(1, h * o); g.fillStyle = c * .95 >= s ? col : '#7FB2D6'; g.fillRect(x, H - 12 - q * (H - 18), 3, q * (H - 18)); }
      g.font = '9px Menlo'; g.fillStyle = '#8A918F'; g.fillText('L', 4, H - 2); g.fillText('C', W / 2 - 3, H - 2); g.fillText('R', W - 10, H - 2); break;
    }
    case 'deconstruct': {
      const on = d => d <= -59.5 ? .05 : clamp(.6 * Math.pow(10, d / 24), .1, 1), rr = rnd(21), t = on(v.tonal), n = on(v.noise), h = on(v.hits);
      for (let x = 0; x < W; x += 4) for (let y = 4; y < H; y += 5) { g.fillStyle = `rgba(138,145,143,${(.05 + .35 * rr()) * n})`; g.fillRect(x, y, 3, 3); }
      g.globalAlpha = t; g.strokeStyle = col; g.lineWidth = 2; for (const y of [.28, .46, .64, .82]) line(g, 0, H * y, W, H * y);
      g.globalAlpha = h; g.strokeStyle = '#E8A06E'; g.lineWidth = 2.4; for (const x of [.16, .42, .68, .94]) line(g, W * x, 3, W * x, H - 3); g.globalAlpha = 1; break;
    }
    case 'wow': {
      const k = v.amount / 100, sl = x => v.mode === 2 ? 0 : Math.sin(x * .04) * .55, fl = x => v.mode === 1 ? 0 : Math.sin(x * .42) * .16, all = x => Math.sin(x * .04) * .55 + Math.sin(x * .42) * .16;
      for (const o of [-.3, .3]) { const f = q => x => o + q(x) * .6; wav(f(all), mid * .8); g.strokeStyle = '#4b5452'; g.lineWidth = 1.3; g.stroke(); wav(f(x => all(x) - k * (sl(x) + fl(x))), mid * .8); g.strokeStyle = col; g.lineWidth = 2; g.stroke(); } break;
    }
    case 'recovery': {
      const X = f => Math.log(f / 200) / Math.log(110) * W, auto = v.mode < .5, xc = X(auto ? 7000 : v.cut), xt = Math.max(xc, X(v.top)), rr = rnd(6), lv = Math.pow(10, v.level / 40);
      for (let x = 2; x < W; x += 4) { const e = (.85 - .55 * x / W) * (.75 + .25 * rr()), lost = x > xc; if (!lost) { g.fillStyle = '#5c6663'; g.fillRect(x, H - e * (H - 8), 3, H); } else if (x < xt) { const q = Math.min(1, e * lv); g.fillStyle = col; g.globalAlpha = .85; g.fillRect(x, H - q * (H - 8), 3, H); g.globalAlpha = 1; } }
      g.strokeStyle = '#FFF4E0'; g.setLineDash([3, 3]); line(g, xc, 0, xc, H); g.setLineDash([]); g.font = '9px Menlo'; g.fillStyle = '#8A918F'; g.fillText(auto ? 'FINDS THE CUT' : fmtV({ unit: 'Hz' }, v.cut), Math.min(xc + 5, W - 84), 11); break;
    }
    case 'timepitch': {
      const s = v.time / 100, r = Math.pow(2, v.pitch / 12), f = q => x => Math.sin(x * .16 * q) * (.35 + .5 * Math.abs(Math.sin(x * .05))), w0 = W * .48, w1 = clamp(w0 * s, 6, W), y0 = H * .27, y1 = H * .73, one = (fn, y, w, c, lw) => { g.beginPath(); for (let x = 0; x <= w; x++) { const q = y - fn(x) * 15; x ? g.lineTo(x, q) : g.moveTo(x, q); } g.strokeStyle = c; g.lineWidth = lw; g.stroke(); };
      one(f(1), y0, w0, base, 1.3); g.strokeStyle = 'rgba(201,167,224,.45)'; g.setLineDash([2, 3]); line(g, w0, 2, w0, y0 + 14); g.beginPath(); g.moveTo(w0, y0 + 14); g.lineTo(w1 - .5, y1 - 16); g.stroke(); g.setLineDash([]); one(x => f(r)(x), y1, w1, col, 1.9); break;
    }
    case 'gain': {
      const db = v.db != null ? v.db : v.peak, k = Math.pow(10, (v.db != null ? db : db + 1) / 20);
      wav(voice, mid * .8); g.strokeStyle = base; g.stroke(); wav(x => clamp(voice(x) * k, -1.1, 1.1), mid * .8); g.strokeStyle = col; g.stroke(); break;
    }
    case 'fadein': case 'fadeout': wav(x => voice(x) * (m.gfx === 'fadein' ? x / W : 1 - x / W), mid * .8); g.strokeStyle = col; g.stroke(); g.strokeStyle = base; m.gfx === 'fadein' ? line(g, 0, mid, W, 4) : line(g, 0, 4, W, mid); break;
    case 'silence': wav(x => x < W * .35 || x > W * .65 ? voice(x) : 0, mid * .8); g.strokeStyle = col; g.stroke(); break;
    case 'invert': wav(voice, mid * .8); g.strokeStyle = base; g.stroke(); wav(x => -voice(x), mid * .8); g.strokeStyle = col; g.stroke(); break;
  }
}

// icona piccola nell'elenco
// icone: in chiaro il difetto o la cosa, in colore quello che fa il modulo
const ICON = {'clip': ['M2 18C5 18 5 7 8 7H16C19 7 19 18 22 18', 'M8 7C10 2 14 2 16 7'],
  'click': ['M2 13Q5 7 8 13M16 13Q19 19 22 13', 'M12 3V21'],
  'crackle': ['M2 12H22', 'M5 9V14M8 7V12M11 11V17M14 6V14M17 11V16M20 8V13'],
  'mouth': ['M2 12C6 6 9 5 12 8C15 5 18 6 22 12C17 19 7 19 2 12Z', 'M8 12H16'],
  'hum': ['M3 21H21', 'M13 2L6 12H12L10 19L18 9H12Z'],
  'plosive': ['M13 12a4 4 0 1 0 8 0a4 4 0 1 0 -8 0', 'M2 7H9M2 12H10M2 17H9'],
  'repair': ['M21 3L11.5 13', 'M11.5 13C7.5 12 5.5 15 5.5 18C5.5 19.5 4 20.5 3 20.5C8.5 22.5 13 19 11.5 13Z'],
  'interpolate': ['M2 12Q4.5 4 7 12M17 12Q19.5 20 22 12', 'M7 12Q9.5 20 12 12T17 12'],
  'recovery': ['M3 21V6M7 21V9M11 21V7', 'M15 21V12M19 21V15M17 2V8M14 5H20'],
  'wow': ['M3 9a4 4 0 1 0 8 0a4 4 0 1 0 -8 0M13 9a4 4 0 1 0 8 0a4 4 0 1 0 -8 0', 'M2 19Q5 14.5 8.5 19T15 19T22 19'],
  'dropouts': ['M2 9V15M5 6V18M19 6V18M22 9V15', 'M9.5 12H9.6M12 12H12.1M14.5 12H14.6'],
  'noise': ['M4 19H4.1M8 18H8.1M12 19H12.1M16 18H16.1M20 19H20.1M6 21.5H6.1M10 21.5H10.1M14 21.5H14.1M18 21.5H18.1', 'M3 14C7 14 8 4 12 4S17 14 21 14'],
  'reverb': ['M3 4H21V20H3ZM3 4L8 9M21 4L16 9M3 20L8 15M21 20L16 15', 'M8 9H16V15H8Z'],
  'wind': ['M2 14H17A3 3 0 1 1 14 17M2 19H9', 'M2 9H13A3 3 0 1 0 10 6'],
  'rustle': ['M8 3L3 6L5 11L7 10V21H17V10L19 11L21 6L16 3C15 6 9 6 8 3Z', 'M9.5 15L11 12L13 16L14.5 13'],
  'bleed': ['M3 12a6 6 0 1 0 12 0a6 6 0 1 0 -12 0', 'M9 12a6 6 0 1 0 12 0a6 6 0 1 0 -12 0'],
  'feedback': ['M9.5 12a2.5 2.5 0 1 0 5.0 0a2.5 2.5 0 1 0 -5.0 0', 'M12 4A8 8 0 1 1 5 8M5 3V8H10'],
  'guitar': ['M12 21C6 15 3 10 4 6C7 2 17 2 20 6C21 10 18 15 12 21Z', 'M8 8H16M9.5 12H14.5'],
  'ambience': ['M3 11L12 3L21 11V21H3Z', 'M8 14V17M12 12V19M16 14V17'],
  'breath': ['M3 16C7 12 11 20 15 16S20 15 21 16', 'M3 9C7 5 11 13 15 9S20 8 21 9'],
  'ess': ['M20 4V9M4 15V20', 'M16 7C14.5 3 8 3.5 8 7.5S16 12 16 16.5S9.5 21 7.5 17'],
  'isolate': ['M4 21C4 16 8 15 12 15S20 16 20 21', 'M7.5 7.5a4.5 4.5 0 1 0 9.0 0a4.5 4.5 0 1 0 -9.0 0'],
  'contour': ['M3 21H21', 'M3 16C7 16 8 5 12 5S16 12 21 9M3 16H3.1M12 5H12.1M21 9H21.1'],
  'tone': ['M6 3V21M12 3V21M18 3V21', 'M3.5 15H8.5M9.5 8H14.5M15.5 12H20.5'],
  'level': ['M3 19V13M7.5 19V6M12 19V15M16.5 19V8M21 19V12', 'M2 10H22'],
  'pause': ['M3 10V14M6 8V16M18 8V16M21 10V14', 'M10 5V19M14 5V19'],
  'center': ['M4 8V16M20 8V16M7.5 10V14M16.5 10V14', 'M12 3V21'],
  'deconstruct': ['M3 12.5L12 17.5L21 12.5M3 16.5L12 21.5L21 16.5', 'M12 3L21 8L12 13L3 8Z'],
  'timepitch': ['M3 19H21M3 19L6 16M3 19L6 22M21 19L18 16M21 19L18 22', 'M12 11A2.5 2 0 1 1 12 10.9V3L17 5'],
  'eq': ['M2 21H22', 'M2 13C6 13 6 5 9 5S13 17 16 17S19 10 22 10'],
  'eqmatch': ['M2 9C7 3 12 14 22 7', 'M2 17C7 11 12 22 22 15'],
  'loudness': ['M3 18A9 9 0 1 1 21 18', 'M12 18L17 9M12 18H12.1'],
  'align': ['M2 7Q4.5 2 7 7T12 7T17 7M9.5 10V13', 'M2 17Q4.5 12 7 17T12 17T17 17M20 4V20'],
  'azimuth': ['M4 4V20M20 4V20', 'M8 12H16M13 9L16 12L13 15'],
  'phase': ['M3 12a9 9 0 1 0 18 0a9 9 0 1 0 -18 0', 'M3 12Q7.5 3 12 12T21 12'],
  'gain': ['M3 20L21 4V20Z', 'M3 20L12 12V20Z'],
  'normalize': ['M4 20V13M9 20V9M14 20V12M19 20V5', 'M2 4H22'],
  'fadein': ['M21 4V20H3', 'M3 20L21 4'],
  'fadeout': ['M3 4V20H21', 'M3 4L21 20'],
  'silence': ['M3 9V15M6 6V18M18 6V18M21 9V15', 'M9 12H15'],
  'invert': ['M3 12Q7.5 21 12 12', 'M3 12Q7.5 3 12 12T21 12'],
  'channels': ['M21 17H5M9 13L5 17L9 21', 'M3 7H19M15 3L19 7L15 11'],
  'signal': ['M3 21H21', 'M2 16H5V6H10V16H15V6H20V16H22'],
  'similar': ['M3 10a7 7 0 1 0 14 0a7 7 0 1 0 -14 0M15 15L21 21', 'M6.5 10Q8 6 10 10T13.5 10'],
  'assist': ['M4 18L10 12', 'M14 3L15.6 7.4L20 9L15.6 10.6L14 15L12.4 10.6L8 9L12.4 7.4Z']};
const icon = (k, color) => { const p = ICON[k] || ['', '']; return `<svg viewBox="0 0 24 24"><path class="d" d="${p[0]}"/><path d="${p[1]}" style="stroke:${color || '#E8A06E'}"/></svg>`; };

// controlli che non servono con la scelta fatta: spenti
function disabledBy(k, v) {
  const dis = {};
  if (k === 'breath') { dis.breathRed = v.breathMode > .5; dis.breathBelow = v.breathMode < .5; }
  if (k === 'level') { dis.levelLufs = v.levelTarget < .5; dis.levelGateDb = v.levelGate < .5; }
  if (k === 'pause') dis.pauseThresh = v.pauseDetect < .5;
  if (k === 'tone') dis.toneCutFreq = Math.round(v.toneCut) !== 1;
  if (k === 'repair') dis.ref = v.mode === 2;
  if (k === 'recovery') dis.cut = v.mode < .5;
  if (k === 'azimuth') dis.delay = dis.level = v.mode < .5;
  if (k === 'phase') dis.angle = v.mode < .5;
  if (k === 'channels') dis.width = dis.balance = v.mode > .5;
  if (k === 'signal') dis.hz = v.kind > .5;
  return dis;
}
function choice(i, v, set, m) {
  const e = el('div', 'choice', `<span class="kl">${esc(short(i.name))}</span><div class="seg"></div>`);
  (i.labels || ['OFF', 'ON']).forEach((lb, x) => { const b = el('button', '', esc(lb.toUpperCase())); b.onclick = () => { v[i.id] = x; e.show(); set(i); }; e.querySelector('.seg').append(b); });
  e.show = () => e.querySelectorAll('.seg button').forEach((b, x) => b.classList.toggle('on', Math.round(v[i.id]) === x));
  if (m) { e.dataset.h = HELP[i.id] ? i.id : m.k + '.' + i.id; e.dataset.n = i.name; }
  e.show();
  return e;
}
// gradiente delle manopole (una volta sola)
document.body.insertAdjacentHTML('afterbegin', '<svg width="0" height="0" style="position:absolute"><defs><radialGradient id="kg" cx=".4" cy=".35"><stop offset="0" stop-color="#4a5459"/><stop offset="1" stop-color="#171b1d"/></radialGradient></defs></svg>');
