// FCP RESTAURO - pannello. Parla con il plugin attraverso window.restauro (WebEditor del plugin):
//   pannello -> plugin: {type:'set', id, value} / {type:'begin'|'end', id} (gesti per l'automazione della DAW)
//                       {type:'ui', data} (memorie A-D, preset, pagina: salvati nello stato del plugin)
//                       {type:'assist', cmd:'listen'|'analyze'|'apply'|'cancel', intent, strength}
//                       {type:'learn', on} (impara il profilo del rumore) / {type:'profile', cmd:'clear'}
//                       {type:'order', in, out} (ordine dei canali)
//   plugin -> pannello: {type:'params', values} / {type:'meters', m} / {type:'ui', data} / {type:'layout', ...}
//                       {type:'assist', state, progress, seconds, max, report?, error?} / {type:'profile', valid, curve}
//                       {type:'audio', sr, il, ir, ol, or} (per lo spettro e per lo SCOPE)
// Aperto da solo in un browser (senza window.restauro) mostra una prova con audio e assistente finti.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
'use strict';

// ---------------------------------------------------------------- parametri (stessi id e intervalli di engine/src/Params.cpp)
const P = {
  active: { min: 0, max: 1, def: 1, steps: 2 },
  delta: { min: 0, max: 1, def: 0, steps: 2 },
  mix: { min: 0, max: 100, def: 100, unit: '%' },
  output: { min: -12, max: 12, def: 0, unit: 'dB', centre: 0, signed: true },
  clipOn: { min: 0, max: 1, def: 0, steps: 2 },
  clipLevel: { min: -24, max: 0, def: -0.3, unit: 'dB', signed: true },
  clickOn: { min: 0, max: 1, def: 0, steps: 2 },
  clickSens: { min: 0, max: 100, def: 50, unit: '%' },
  clickWidth: { min: 0.2, max: 4, def: 1, unit: 'ms', log: true },
  crackOn: { min: 0, max: 1, def: 0, steps: 2 },
  crackSens: { min: 0, max: 100, def: 50, unit: '%' },
  humOn: { min: 0, max: 1, def: 0, steps: 2 },
  humFreq: { min: 40, max: 70, def: 50, unit: 'Hz' },
  humHarm: { min: 1, max: 32, def: 8, int: true },
  humAmount: { min: 0, max: 100, def: 100, unit: '%' },
  plosOn: { min: 0, max: 1, def: 0, steps: 2 },
  plosSens: { min: 0, max: 100, def: 50, unit: '%' },
  plosFreq: { min: 60, max: 400, def: 160, unit: 'Hz', log: true },
  plosRange: { min: 0, max: 24, def: 12, unit: 'dB' },
  windOn: { min: 0, max: 1, def: 0, steps: 2 },
  windSens: { min: 0, max: 100, def: 35, unit: '%' },
  windRed: { min: 0, max: 40, def: 24, unit: 'dB' },
  windFreq: { min: 80, max: 1000, def: 350, unit: 'Hz', log: true },
  noiseOn: { min: 0, max: 1, def: 0, steps: 2 },
  noiseRed: { min: 0, max: 40, def: 12, unit: 'dB' },
  noiseThresh: { min: -12, max: 12, def: 0, unit: 'dB', centre: 0, signed: true },
  noiseSmooth: { min: 0, max: 100, def: 50, unit: '%' },
  noiseMode: { min: 0, max: 1, def: 0, steps: 2 },
  verbOn: { min: 0, max: 1, def: 0, steps: 2 },
  verbRed: { min: 0, max: 30, def: 10, unit: 'dB' },
  verbTime: { min: 0.1, max: 6, def: 0.8, unit: 's', log: true },
  breathOn: { min: 0, max: 1, def: 0, steps: 2 },
  breathSens: { min: 0, max: 100, def: 50, unit: '%' },
  breathRed: { min: 0, max: 30, def: 10, unit: 'dB' },
  essOn: { min: 0, max: 1, def: 0, steps: 2 },
  essThresh: { min: -20, max: 20, def: 0, unit: 'dB', centre: 0, signed: true },
  essRange: { min: 0, max: 12, def: 5, unit: 'dB' },
  essSplit: { min: 2000, max: 9000, def: 4500, unit: 'Hz', log: true },
  mouthOn: { min: 0, max: 1, def: 0, steps: 2 },
  mouthSens: { min: 0, max: 100, def: 50, unit: '%' },
  toneOn: { min: 0, max: 1, def: 0, steps: 2 },
  toneLows: { min: 0, max: 100, def: 50, unit: '%' },
  toneHighs: { min: 0, max: 100, def: 50, unit: '%' },
  toneBoom: { min: 0, max: 100, def: 25, unit: '%' },
  toneCut: { min: 0, max: 2, def: 0, steps: 3 },
  toneCutFreq: { min: 20, max: 500, def: 80, unit: 'Hz', log: true },
  breathMode: { min: 0, max: 1, def: 0, steps: 2 },
  breathBelow: { min: 6, max: 50, def: 32, unit: 'dB' },
  breathFade: { min: 20, max: 400, def: 40, unit: 'ms', log: true },
  levelOn: { min: 0, max: 1, def: 0, steps: 2 },
  levelSpeed: { min: 0.1, max: 5, def: 0.75, unit: 's', log: true },
  levelStrength: { min: 0, max: 100, def: 50, unit: '%' },
  levelPeaks: { min: 0, max: 100, def: 50, unit: '%' },
  levelGate: { min: 0, max: 1, def: 0, steps: 2 },
  levelGateDb: { min: -60, max: 0, def: -45, unit: 'dB', signed: true },
  levelTarget: { min: 0, max: 1, def: 0, steps: 2 },
  levelLufs: { min: -32, max: -10, def: -23, unit: 'LUFS' },
  pauseOn: { min: 0, max: 1, def: 0, steps: 2 },
  pauseDetect: { min: 0, max: 1, def: 0, steps: 2 },
  pauseThresh: { min: -60, max: 0, def: -40, unit: 'dB', signed: true },
  pauseDepth: { min: -80, max: 0, def: -20, unit: 'dB', signed: true },
  pauseMin: { min: 0.05, max: 3, def: 0.25, unit: 's', log: true },
  pauseFadeOut: { min: 10, max: 750, def: 150, unit: 'ms', log: true },
  pauseFadeIn: { min: 10, max: 200, def: 100, unit: 'ms', log: true },
};
const LIVE = ['active', 'delta'];   // il confronto A/B e l'ascolto del tolto non cambiano preset e memorie
const V = {};
for (const k in P) V[k] = P[k].def;

// moduli nell'ordine della catena; i = indice in restauro::Module (misure e eventi del motore)
const MODS = [
  { k: 'clip', i: 0, on: 'clipOn', name: 'CLIPPING', page: 'repair' },
  { k: 'click', i: 1, on: 'clickOn', name: 'CLICKS', page: 'repair' },
  { k: 'crackle', i: 2, on: 'crackOn', name: 'CRACKLE', page: 'repair' },
  { k: 'mouth', i: 9, on: 'mouthOn', name: 'MOUTH NOISE', page: 'repair' },
  { k: 'hum', i: 3, on: 'humOn', name: 'HUM', page: 'hum' },
  { k: 'plosive', i: 4, on: 'plosOn', name: 'PLOSIVES', page: 'voice' },
  { k: 'wind', i: 13, on: 'windOn', name: 'WIND', page: 'wind' },
  { k: 'noise', i: 5, on: 'noiseOn', name: 'NOISE', page: 'noise' },
  { k: 'reverb', i: 6, on: 'verbOn', name: 'LESS ROOM', page: 'reverb' },
  { k: 'breath', i: 7, on: 'breathOn', name: 'BREATHS', page: 'voice' },
  { k: 'ess', i: 8, on: 'essOn', name: 'ESSES', page: 'voice' },
  { k: 'tone', i: 10, on: 'toneOn', name: 'TONE', page: 'tone' },
  { k: 'level', i: 11, on: 'levelOn', name: 'LEVEL', page: 'level' },
  { k: 'pause', i: 12, on: 'pauseOn', name: 'PAUSES', page: 'pause' },
];
const REPAIR_MODS = [0, 1, 2, 9];  // contano i campioni riparati: basta 1
const INTENTS = [['auto', 'AUTO'], ['dialogue', 'DIALOGUE'], ['vocals', 'VOCALS'], ['music', 'MUSIC'], ['archive', 'ARCHIVE']];
const STRENGTHS = ['GENTLE', 'NORMAL', 'STRONG'];

// manopola (0..1) <-> valore
function toNorm(id, v) {
  const p = P[id];
  let n;
  if (p.log) n = Math.log(v / p.min) / Math.log(p.max / p.min);
  else if (p.centre !== undefined) n = v <= p.centre ? 0.5 * (v - p.min) / (p.centre - p.min) : 0.5 + 0.5 * (v - p.centre) / (p.max - p.centre);
  else n = (v - p.min) / (p.max - p.min);
  return Math.min(1, Math.max(0, n));
}
function fromNorm(id, n) {
  const p = P[id];
  n = Math.min(1, Math.max(0, n));
  if (p.log) return p.min * Math.pow(p.max / p.min, n);
  if (p.centre !== undefined) return n <= 0.5 ? p.min + (p.centre - p.min) * n / 0.5 : p.centre + (p.max - p.centre) * (n - 0.5) / 0.5;
  return p.min + (p.max - p.min) * n;
}
function fmt(id, v) {
  const p = P[id];
  if (id === 'humFreq') return v.toFixed(2) + ' Hz';
  if (id === 'breathBelow' && v >= 49.5) return 'REMOVED';
  if (id === 'pauseDepth' && v <= -79.5) return 'SILENCE';
  if (p.unit === 'LUFS') return v.toFixed(1) + ' LUFS';
  if (p.unit === 'ms' && v >= 10) return Math.round(v) + ' ms';
  if (p.unit === 'Hz') return v >= 1000 ? (v / 1000).toFixed(2) + ' kHz' : Math.round(v) + ' Hz';
  if (p.unit === 'dB') return (p.signed && v > 0.04 ? '+' : '') + v.toFixed(1) + ' dB';
  if (p.unit === '%') return Math.round(v) + ' %';
  if (p.unit === 'ms') return v.toFixed(2) + ' ms';
  if (p.unit === 's') return v.toFixed(2) + ' s';
  if (p.int) return String(Math.round(v));
  if (id === 'noiseMode') return v > 0.5 ? 'LEARNED' : 'ADAPTIVE';
  if (p.steps === 2) return v > 0.5 ? 'ON' : 'OFF';
  return v.toFixed(1);
}

// ---------------------------------------------------------------- lingua: inglese di default, italiano a scelta (tasto EN/IT nel piede).
// I comandi restano in inglese; cambiano aiuto, menu, messaggi dell'assistente. Scelta nel file condiviso "lang".
let IT = false;
const T = (en, it) => IT ? it : en;
const HELP = {
  active: ['On/off for A/B comparisons. The latency stays the same, so the DAW never jumps.', 'Acceso/spento per i confronti A/B. La latenza resta uguale, la DAW non salta.'],
  delta: ['DELTA: listen only to what RESTAURO removes. Only noise, clicks and hum should be there: if you hear words, go gentler.', 'DELTA: ascolta solo quello che RESTAURO toglie. Dovrebbero esserci solo rumore, click e ronzio: se senti le parole, vai più leggero.'],
  mix: ['Blend of the restored and the original sound. Below 100 % a bit of the original comes back: often more natural.', 'Miscela fra il suono restaurato e l\'originale. Sotto 100 % torna un po\' di originale: spesso più naturale.'],
  output: ['Output level.', 'Livello d\'uscita.'],
  clipOn: ['CLIPPING: rebuilds the tops of waves that were cut flat by an overloaded recorder or converter.', 'CLIPPING: ricostruisce le cime delle onde tagliate piatte da un registratore o un convertitore saturato.'],
  clipLevel: ['Level where the recording was clipped. Everything that touches it is rebuilt. The assistant measures it for you.', 'Livello a cui la registrazione è stata tagliata. Tutto ciò che lo tocca viene ricostruito. L\'assistente lo misura per te.'],
  clickOn: ['CLICKS: finds short clicks (vinyl ticks, mouth clicks, digital errors) and rebuilds the audio under them from what is around.', 'CLICKS: trova i click brevi (tic del vinile, click di bocca, errori digitali) e ricostruisce l\'audio sotto di loro da quello che c\'è intorno.'],
  clickSens: ['How easily something counts as a click. Higher catches softer clicks; too high can touch hard consonants.', 'Quanto facilmente qualcosa è un click. Più alto prende anche i click deboli; troppo alto può toccare le consonanti dure.'],
  clickWidth: ['Longest click that is repaired. Vinyl ticks are short (0.5 ms), scratches and pops longer (2-4 ms).', 'Click più lungo che viene riparato. I tic del vinile sono corti (0,5 ms), graffi e schiocchi più lunghi (2-4 ms).'],
  crackOn: ['CRACKLE: removes the dense, tiny crackle of old records and dusty cables, grain by grain.', 'CRACKLE: toglie il crepitio fitto e minuto dei dischi vecchi e dei cavi sporchi, grano per grano.'],
  crackSens: ['How small a grain is still removed. Higher = cleaner, but on bright music check with DELTA.', 'Quanto piccolo può essere un grano da togliere. Più alto = più pulito, ma sulla musica brillante controlla con DELTA.'],
  humOn: ['HUM: follows the mains hum (50 or 60 Hz) and its harmonics and subtracts them, even when the frequency drifts.', 'HUM: segue il ronzio di rete (50 o 60 Hz) e le sue armoniche e le sottrae, anche se la frequenza si sposta.'],
  humFreq: ['Hum frequency: 50 Hz in Europe, 60 Hz in America. RESTAURO locks to the exact value by itself (shown below).', 'Frequenza del ronzio: 50 Hz in Europa, 60 Hz in America. RESTAURO si aggancia da solo al valore esatto (lo vedi sotto).'],
  humHarm: ['How many harmonics are removed. A buzz needs more (16-32), a clean hum fewer (4-8).', 'Quante armoniche vengono tolte. Un ronzio ruvido ne vuole di più (16-32), uno pulito meno (4-8).'],
  humAmount: ['How much of the hum is subtracted.', 'Quanto del ronzio viene sottratto.'],
  plosOn: ['PLOSIVES: softens the low thump of p and b that hit the microphone. Only the lows of the pop go down.', 'PLOSIVES: ammorbidisce il colpo basso di p e b che colpiscono il microfono. Scendono solo i bassi dello scoppio.'],
  plosSens: ['How easily a low thump counts as a pop.', 'Quanto facilmente un colpo basso è uno scoppio.'],
  plosFreq: ['Below this frequency the pop is lowered.', 'Sotto questa frequenza lo scoppio viene abbassato.'],
  plosRange: ['Maximum cut on a pop.', 'Taglio massimo su uno scoppio.'],
  windOn: ['WIND: lowers the wind and the air that rumble on the microphone, under the voice, without touching the voice.', 'WIND: abbassa il vento e l\'aria che rimbombano sul microfono, sotto la voce, senza toccare la voce.'],
  windSens: ['How easily a low rumble counts as wind. Go higher only if some is left in the pauses.', 'Quanto facilmente un rimbombo basso è vento. Alza solo se ne resta nelle pause.'],
  windRed: ['How far the wind goes down.', 'Quanto scende il vento.'],
  windFreq: ['Wind is looked for only below this frequency.', 'Il vento si cerca solo sotto questa frequenza.'],
  noiseOn: ['NOISE: lowers steady noise (hiss, air conditioning, room tone, tape) between and under the words, keeping the voice whole.', 'NOISE: abbassa il rumore costante (fruscio, condizionatore, rumore della stanza, nastro) fra e sotto le parole, tenendo la voce intera.'],
  noiseRed: ['How far the noise goes down. 10-15 dB sounds natural; past 20 dB check that the voice keeps its air.', 'Quanto scende il rumore. 10-15 dB suona naturale; oltre 20 dB controlla che la voce tenga la sua aria.'],
  noiseThresh: ['Moves the line between noise and sound. Higher removes more but can touch soft details.', 'Sposta la linea fra rumore e suono. Più alto toglie di più ma può toccare i dettagli piano.'],
  noiseSmooth: ['Smooths the reduction in time and frequency: higher avoids the watery "musical noise".', 'Leviga la riduzione nel tempo e in frequenza: più alto evita il "rumore musicale" acquoso.'],
  noiseMode: ['ADAPTIVE follows the noise by itself as it changes. LEARNED uses a profile taken with LEARN (or by the assistant): best for steady noise.', 'ADAPTIVE segue il rumore da solo mentre cambia. LEARNED usa un profilo preso con LEARN (o dall\'assistente): il migliore per il rumore costante.'],
  learn: ['LEARN: play a part with only noise (a pause, the start of the take) and press again to stop: that becomes the noise profile.', 'LEARN: suona un pezzo con solo rumore (una pausa, l\'inizio della ripresa) e premi di nuovo per fermare: diventa il profilo del rumore.'],
  verbOn: ['LESS ROOM: lowers the room reflections that tail after the words, to bring a voice recorded in a live room closer.', 'LESS ROOM: abbassa le riflessioni della stanza che seguono le parole, per avvicinare una voce registrata in una stanza viva.'],
  verbRed: ['How much of the room is removed.', 'Quanto della stanza viene tolto.'],
  verbTime: ['Reverb time of the room (RT60). The assistant measures it; set it a bit longer to remove more of the tail.', 'Tempo di riverbero della stanza (RT60). L\'assistente lo misura; un po\' più lungo toglie più coda.'],
  breathOn: ['BREATHS: lowers the breaths between phrases without cutting them, so the phrasing stays alive.', 'BREATHS: abbassa i respiri fra le frasi senza tagliarli, così il fraseggio resta vivo.'],
  breathSens: ['How easily a sound counts as a breath.', 'Quanto facilmente un suono è un respiro.'],
  breathRed: ['How much a breath goes down.', 'Quanto scende un respiro.'],
  essOn: ['ESSES: tames harsh esses by lowering the whole ess at once, so it keeps its colour and does not lisp.', 'ESSES: doma le esse dure abbassando tutta la esse insieme, così tiene il suo colore e non scialenga.'],
  essThresh: ['Where the esses should sit compared with the voice. Lower = softer esses.', 'Dove devono stare le esse rispetto alla voce. Più basso = esse più morbide.'],
  essRange: ['Maximum cut on an ess. Past 6 dB an ess can start to lisp.', 'Taglio massimo su una esse. Oltre 6 dB una esse può cominciare a scialengare.'],
  essSplit: ['Where the ess region starts.', 'Dove comincia la zona delle esse.'],
  breathMode: ['REDUCE lowers every breath by the same amount. BELOW VOICE keeps each breath a set distance under the voice around it: loud breaths go down more, soft ones stay.', 'REDUCE abbassa ogni respiro della stessa quantità. BELOW VOICE tiene ogni respiro a una distanza fissa sotto la voce intorno: i respiri forti scendono di più, quelli piano restano.'],
  breathBelow: ['How far under the voice a breath sits. At the end of the knob (REMOVED) breaths are taken away.', 'Quanto sotto la voce sta un respiro. In fondo alla manopola (REMOVED) i respiri vengono tolti.'],
  breathFade: ['How quickly a breath goes down and comes back: short is tight, long is smoother.', 'Quanto in fretta un respiro scende e risale: corto è stretto, lungo è più morbido.'],
  mouthOn: ['MOUTH NOISE: removes the tongue, lip and saliva clicks of close-mic voices, rebuilding the few milliseconds under each click from the sound around it.', 'MOUTH NOISE: toglie gli schiocchi di lingua, labbra e saliva delle voci registrate vicine, ricostruendo i pochi millisecondi sotto ogni schiocco dal suono intorno.'],
  mouthSens: ['How easily a short snap counts as a mouth click. Higher catches softer ones: check the hard consonants with DELTA.', 'Quanto facilmente uno scatto breve è uno schiocco di bocca. Più alto prende anche quelli piano: controlla le consonanti dure con DELTA.'],
  toneOn: ['TONE: gives the voice back its natural balance. It recovers missing lows and highs, tames boomy resonances and cuts the rumble under the voice. On phone or old MP3 voices it rebuilds the missing highs.', 'TONE: ridà alla voce il suo equilibrio naturale. Recupera basse e alte che mancano, doma le risonanze che rimbombano e taglia il rombo sotto la voce. Sulle voci da telefono o da vecchi MP3 ricostruisce le alte che mancano.'],
  toneLows: ['RECOVER LOWS: how much of the missing body comes back. Nothing changes if the body is already there.', 'RECOVER LOWS: quanto del corpo che manca ritorna. Non cambia niente se il corpo c\'è già.'],
  toneHighs: ['RECOVER HIGHS: how much of the missing presence and air comes back. Also rebuilds the highs cut by phones and MP3s.', 'RECOVER HIGHS: quanta presenza e aria che mancano ritornano. Ricostruisce anche le alte tagliate da telefoni e MP3.'],
  toneBoom: ['TAME BOOM: how much boominess and room resonances in the lows are tamed.', 'TAME BOOM: quanto vengono domati il rimbombo e le risonanze della stanza nelle basse.'],
  toneCut: ['LOW CUT: FOLLOW sits just under the lowest notes of the voice and moves with it, FIXED cuts at the frequency you set, OFF leaves the lows alone.', 'LOW CUT: FOLLOW sta appena sotto le note più basse della voce e si sposta con lei, FIXED taglia alla frequenza che scegli, OFF lascia stare le basse.'],
  toneCutFreq: ['Frequency of the FIXED low cut.', 'Frequenza del low cut FIXED.'],
  levelOn: ['LEVEL: rides the volume of the voice like an engineer on the fader. Soft words come up, loud ones go down; pauses and noise are not raised.', 'LEVEL: guida il volume della voce come un fonico sul fader. Le parole piano salgono, quelle forti scendono; pause e rumore non vengono alzati.'],
  levelSpeed: ['REACTION: how quickly the level follows the voice. Short evens out single words, long evens out whole phrases.', 'REACTION: quanto in fretta il livello segue la voce. Corto pareggia le singole parole, lungo le frasi intere.'],
  levelStrength: ['STRENGTH: how much of the volume differences are evened out.', 'STRENGTH: quanta parte delle differenze di volume viene pareggiata.'],
  levelPeaks: ['CATCH PEAKS: how much sudden loud moments (laughs, shouts) are caught.', 'CATCH PEAKS: quanto vengono presi i momenti forti improvvisi (risate, grida).'],
  levelGate: ['EXCLUDE: AUTO levels only the voice (recognised by its pitch); BELOW leaves alone everything under the level you set.', 'EXCLUDE: AUTO livella solo la voce (riconosciuta dall\'intonazione); BELOW lascia stare tutto quello che sta sotto il livello che scegli.'],
  levelGateDb: ['With BELOW: under this level the sound is not levelled.', 'Con BELOW: sotto questo livello il suono non viene livellato.'],
  levelTarget: ['TARGET: MATCH keeps the loudness of the original, LUFS brings the voice to the loudness you set.', 'TARGET: MATCH tiene il volume dell\'originale, LUFS porta la voce al volume che scegli.'],
  levelLufs: ['Loudness of the voice to reach: -16 to -19 LUFS for podcasts, -23 for broadcast.', 'Volume della voce da raggiungere: da -16 a -19 LUFS per i podcast, -23 per la TV e la radio.'],
  pauseOn: ['PAUSES: lowers the room between phrases (noise, hum, background) with gentle fades, without touching the words.', 'PAUSES: abbassa la stanza fra le frasi (rumore, ronzio, sottofondo) con dissolvenze morbide, senza toccare le parole.'],
  pauseDetect: ['DETECT: VOICE finds the pauses where the voice stops; LEVEL uses a threshold.', 'DETECT: VOICE trova le pause dove la voce si ferma; LEVEL usa una soglia.'],
  pauseThresh: ['With LEVEL: under this level it is a pause.', 'Con LEVEL: sotto questo livello è una pausa.'],
  pauseDepth: ['TURN DOWN: how much the pauses go down. At the end of the knob they become silent.', 'TURN DOWN: quanto scendono le pause. In fondo alla manopola diventano silenzio.'],
  pauseMin: ['IGNORE SHORTER: pauses shorter than this stay as they are (the small gaps inside phrases).', 'IGNORE SHORTER: le pause più corte di così restano come sono (i piccoli vuoti dentro le frasi).'],
  pauseFadeOut: ['FADE OUT: how slowly the room goes down after the last word.', 'FADE OUT: quanto lentamente la stanza scende dopo l\'ultima parola.'],
  pauseFadeIn: ['FADE IN: how early the room comes back before the next word (it never cuts the start of a word).', 'FADE IN: quanto prima la stanza ritorna prima della parola dopo (non taglia mai l\'inizio di una parola).'],
  intent: ['What the audio is for: the assistant chooses modules and limits accordingly. AUTO recognises it by itself (speech, singing, music, old records).', 'A cosa serve l\'audio: l\'assistente sceglie moduli e limiti di conseguenza. AUTO lo riconosce da solo (parlato, canto, musica, dischi vecchi).'],
  strength: ['How hard the assistant cleans. GENTLE keeps everything natural, STRONG removes more for very damaged audio.', 'Quanto pulisce l\'assistente. GENTLE tiene tutto naturale, STRONG toglie di più per l\'audio molto rovinato.'],
  listen: ['LISTEN: press play in the DAW and press LISTEN. The assistant listens for up to 20 s (press again to stop earlier), recognises the sound and builds the chain.', 'LISTEN: premi play nella DAW e poi LISTEN. L\'assistente ascolta fino a 20 s (premi di nuovo per fermarlo prima), riconosce il suono e costruisce la catena.'],
  apply: ['APPLY: puts the chain proposed by the assistant on the modules. The DAW records it like a change of yours (undo works).', 'APPLY: mette sui moduli la catena proposta dall\'assistente. La DAW la registra come un tuo cambio (l\'annulla funziona).'],
  chain: ['The chain, in processing order. Click a module to open its page, click its light to switch it on or off. The light glows while the module is working.', 'La catena, nell\'ordine di lavoro. Clic su un modulo per aprire la sua pagina, clic sulla sua luce per accenderlo o spegnerlo. La luce brilla mentre il modulo lavora.'],
  spec: ['Spectrum: grey the input, green the output, copper what is removed; dashed line the noise profile.', 'Spettro: grigio l\'ingresso, verde l\'uscita, rame quello che si toglie; linea tratteggiata il profilo del rumore.'],
  report: ['What the assistant heard and found. Click a problem to open its module.', 'Cosa ha sentito e trovato l\'assistente. Clic su un problema per aprire il suo modulo.'],
  pages: ['The modules, by kind of problem. The light of a page is on when one of its modules is working.', 'I moduli, per tipo di problema. La luce di una pagina è accesa quando uno dei suoi moduli lavora.'],
  removed: ['REMOVED: level of what RESTAURO takes away right now.', 'REMOVED: livello di quello che RESTAURO toglie in questo momento.'],
  scopeView: ['DISPLAY: STEREO goniometer and correlation, WAVE 10 s waveform, SPECTRO 60 s spectrogram, SONO detailed 10 s sonogram.', 'DISPLAY: STEREO goniometro e correlazione, WAVE forma d\'onda di 10 s, SPECTRO spettrogramma di 60 s, SONO sonogramma dettagliato di 10 s.'],
  scopeSrc: ['What the scope shows: IN the original, OUT the restored sound, DELTA only what RESTAURO removes.', 'Cosa mostra lo scope: IN l\'originale, OUT il suono restaurato, DELTA solo quello che RESTAURO toglie.'],
};
const help = id => (HELP[id] ? HELP[id][IT ? 1 : 0] : '');

// ---------------------------------------------------------------- preset
// Di fabbrica: FC_PRESETS (presets-data.js, generato da presets.json come Presets.h del motore).
// Dell'utente: lista [{name, values}] nel file condiviso "presets" (uguale per tutte le istanze del plugin).
let USER_PRESETS = [];
function allPresets() {  // ordine delle frecce: Init, fabbrica per gruppo, poi i tuoi
  const a = [{ name: 'Init', p: {} }];
  for (const g of FC_PRESETS) for (const it of g.items) a.push(it);
  for (const u of USER_PRESETS) a.push({ name: u.name, values: u.values, user: true });
  return a;
}

// ---------------------------------------------------------------- ponte con il plugin (o prova nel browser)
const H = window.restauro || (() => {
  const ls = [];
  return { plugin: false, send: m => DEMO_IN(m), onEvent: f => ls.push(f), _emit: e => ls.forEach(f => f(e)) };
})();
const UI = { slot: 0, slots: [null, null, null, null], preset: 'Init', page: 'noise', view: 'spec', intent: 'auto', strength: 1, scope: true, scopeView: 'spectro', scopeSrc: 'out' };
const send = m => { try { H.send(m); } catch (e) {} };
const saveUi = () => send({ type: 'ui', data: UI });
const store = async k => { try { return H.store ? await H.store(k) : localStorage.getItem('restauro.' + k); } catch (e) { return null; } };
const storeSet = (k, v) => { try { if (H.storeSet) H.storeSet(k, v); else localStorage.setItem('restauro.' + k, v); } catch (e) {} };
async function loadUserPresets() {
  try { const j = JSON.parse(await store('presets') || '[]'); USER_PRESETS = Array.isArray(j) ? j.filter(x => x && x.name && x.values) : []; } catch (e) { USER_PRESETS = []; }
}
const saveUserPresets = () => storeSet('presets', JSON.stringify(USER_PRESETS));

// ---------------------------------------------------------------- disegno
const el = (t, c, html) => { const e = document.createElement(t); if (c) e.className = c; if (html != null) e.innerHTML = html; return e; };
const esc = t => String(t).replace(/[&<>"]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));
const A0 = -135, A1 = 135;
const widgets = {};
const hov = (e, id) => { e.addEventListener('mouseenter', () => { showHelp(id); tipOver(e, id); }); e.addEventListener('mouseleave', () => { showHelp(null); tipOver(null); }); };
// la tendina che spiega, accanto alla cosa su cui sta il mouse (come nella pagina SPECTRUM); sparisce appena si lavora
let tipT = 0;
function tipOver(e, id) {
  const t = document.getElementById('helpTip'); clearTimeout(tipT); if (!t) return; if (!e) { t.classList.remove('on'); return; }
  tipT = setTimeout(() => {
    const m = /^([^a-z:]{3,24}): (.+)$/.exec(help(id)), x = m ? [m[1], m[2][0].toUpperCase() + m[2].slice(1)] : ['', help(id)]; if (!x[1] || !e.isConnected) return;
    t.innerHTML = (x[0] ? '<b>' + esc(x[0]) + '</b>' : '') + esc(x[1]); const r = e.getBoundingClientRect(), w = t.offsetWidth, h = t.offsetHeight, big = r.height > innerHeight * .35;
    let y = big ? r.top + 12 : r.bottom + 8; if (y + h > innerHeight - 6) y = r.top - h - 8;
    t.style.left = Math.max(6, Math.min(innerWidth - w - 6, big ? r.left + 12 : r.left + r.width / 2 - w / 2)) + 'px'; t.style.top = Math.max(6, y) + 'px'; t.classList.add('on');
  }, 600);
}
for (const x of ['mousedown', 'wheel']) document.addEventListener(x, () => tipOver(null), { capture: true, passive: true });
const addWidget = (id, fn) => { const prev = widgets[id]; widgets[id] = prev ? () => { prev(); fn(); } : fn; fn(); };

function knobSvg(size, labels, gid) {
  const R = size / 2, pad = 20, W = size + pad * 2, c = W / 2;
  let s = `<svg width="${W}" height="${W}" viewBox="0 0 ${W} ${W}"><defs>
    <radialGradient id="rk${gid}" cx="45%" cy="30%" r="75%"><stop offset="0" stop-color="#535c60"/><stop offset=".6" stop-color="#262b2e"/><stop offset="1" stop-color="#0d0f10"/></radialGradient>
    <radialGradient id="rc${gid}" cx="38%" cy="28%" r="80%"><stop offset="0" stop-color="#f6cfae"/><stop offset=".5" stop-color="#c8794a"/><stop offset="1" stop-color="#5e2c14"/></radialGradient></defs>`;
  const nt = labels.ticks || 11;
  for (let i = 0; i < nt; i++) {
    const a = (A0 + (A1 - A0) * i / (nt - 1) - 90) * Math.PI / 180, major = !labels.minor || i % labels.minor === 0;
    const r1 = R + 5, r2 = R + (major ? 10 : 7);
    s += `<line x1="${c + r1 * Math.cos(a)}" y1="${c + r1 * Math.sin(a)}" x2="${c + r2 * Math.cos(a)}" y2="${c + r2 * Math.sin(a)}" stroke="#a8673f" stroke-width="${major ? 1.5 : 1}" stroke-linecap="round"/>`;
  }
  for (const [pos, txt] of labels.text || []) {
    const a = (A0 + (A1 - A0) * pos - 90) * Math.PI / 180, r = R + 17;
    s += `<text x="${c + r * Math.cos(a)}" y="${c + r * Math.sin(a) + 3}" text-anchor="middle" font-size="${size > 70 ? 8.5 : 7.5}" font-weight="700" font-family="Helvetica Neue, Arial" fill="#99a29e">${txt}</text>`;
  }
  // arco del valore (verderame), gonna zigrinata, cappello in rame, indice
  s += `<path class="arc" fill="none" stroke="#7fe0cc" stroke-width="2.2" stroke-linecap="round" opacity=".9"/>`;
  s += `<circle cx="${c}" cy="${c + 2}" r="${R}" fill="rgba(0,0,0,.5)" filter="blur(2px)"/>`;
  s += `<g class="rot"><circle cx="${c}" cy="${c}" r="${R}" fill="url(#rk${gid})"/>`;
  for (let i = 0; i < 48; i++) {
    const a = i * 7.5 * Math.PI / 180;
    s += `<line x1="${c + (R - 1) * Math.cos(a)}" y1="${c + (R - 1) * Math.sin(a)}" x2="${c + (R - 4) * Math.cos(a)}" y2="${c + (R - 4) * Math.sin(a)}" stroke="rgba(255,255,255,.08)" stroke-width="1.2"/>`;
  }
  s += `<circle cx="${c}" cy="${c}" r="${R * 0.66}" fill="url(#rc${gid})" stroke="rgba(0,0,0,.4)" stroke-width="1"/>`;
  s += `<line x1="${c}" y1="${c - R * 0.15}" x2="${c}" y2="${c - R + 3}" stroke="#1a0c05" stroke-width="${size > 70 ? 3.4 : 2.6}" stroke-linecap="round"/></g></svg>`;
  return s;
}
function arcPath(c, r, a0, a1) {
  const p = a => [c + r * Math.cos((a - 90) * Math.PI / 180), c + r * Math.sin((a - 90) * Math.PI / 180)];
  const [x0, y0] = p(a0), [x1, y1] = p(a1);
  return `M${x0} ${y0} A${r} ${r} 0 ${Math.abs(a1 - a0) > 180 ? 1 : 0} ${a1 > a0 ? 1 : 0} ${x1} ${y1}`;
}
let KN = 0;
function knob(id, name, size, labels) {
  const w = el('div', 'kw' + (size > 70 ? ' big' : ''));
  w.dataset.k = id;
  w.innerHTML = knobSvg(size, labels, id + '_' + (++KN)) + `<div class="klabel">${name}</div><div class="kval"></div>`;
  const rot = w.querySelector('.rot'), val = w.querySelector('.kval'), svg = w.querySelector('svg'), arc = w.querySelector('.arc');
  const c = (size + 40) / 2, R = size / 2 + 2.5;
  const p = P[id], from = p.centre !== undefined ? A0 + (A1 - A0) * toNorm(id, p.centre) : A0;
  const draw = () => {
    const a = A0 + (A1 - A0) * toNorm(id, V[id]);
    rot.setAttribute('transform', `rotate(${a} ${c} ${c})`);
    arc.setAttribute('d', Math.abs(a - from) < 0.5 ? '' : arcPath(c, R, Math.min(from, a), Math.max(from, a)));
    if (!val.querySelector('input')) val.textContent = fmt(id, V[id]);
  };
  let drag = null;
  svg.addEventListener('pointerdown', e => {
    svg.setPointerCapture(e.pointerId);
    drag = { y: e.clientY, n: toNorm(id, V[id]) };
    send({ type: 'begin', id }); tip(e, id);
  });
  svg.addEventListener('pointermove', e => {
    if (!drag) return;
    const sens = e.shiftKey || e.metaKey ? 0.0008 : 0.004;
    drag.n = Math.min(1, Math.max(0, drag.n + (drag.y - e.clientY) * sens));
    drag.y = e.clientY;
    setParam(id, fromNorm(id, drag.n), true); tip(e, id);
  });
  const up = () => { if (drag) { drag = null; send({ type: 'end', id }); tip(null); } };
  svg.addEventListener('pointerup', up); svg.addEventListener('pointercancel', up);
  svg.addEventListener('dblclick', () => userSet(id, P[id].def));
  svg.addEventListener('wheel', e => {
    e.preventDefault();
    userSet(id, fromNorm(id, toNorm(id, V[id]) - Math.sign(e.deltaY) * (e.shiftKey || e.metaKey ? 0.002 : 0.012)));
  }, { passive: false });
  hov(w, id);
  val.title = T('Click to type a value', 'Clic per scrivere il valore');
  val.addEventListener('click', () => editValue(id, val));
  addWidget(id, draw);
  return w;
}
const userSet = (id, v) => { send({ type: 'begin', id }); setParam(id, v, true); send({ type: 'end', id }); };

// testo scritto -> valore: "4.5k", "4500", "50,02", "-3 dB", "800 ms", "off"
function parseValue(id, text) {
  const t = String(text).trim().toLowerCase().replace(',', '.');
  const p = P[id];
  if (t === 'off') return p.min;
  if (id === 'breathBelow' && t.startsWith('rem')) return p.max;
  if (id === 'pauseDepth' && (t.startsWith('sil') || t === '-inf')) return p.min;
  const m = t.match(/^\s*([-+]?\d*\.?\d+)\s*(k|ms|s)?/);
  if (!m) return null;
  let v = parseFloat(m[1]);
  if (m[2] === 'k') v *= 1000;
  if (p.unit === 's' && m[2] === 'ms') v /= 1000;
  if (p.unit === 'ms' && m[2] === 's') v *= 1000;
  if (p.unit === 'Hz' && p.min >= 1000 && v > 0 && v < 30) v *= 1000;  // "4.5" per Ess Split = 4,5 kHz
  return isFinite(v) ? v : null;
}
function editValue(id, val) {
  if (val.querySelector('input')) return;
  const inp = document.createElement('input');
  inp.className = 'kedit'; inp.spellcheck = false;
  const v = V[id], p = P[id];
  inp.value = p.unit === 'Hz' && v >= 1000 ? (v / 1000).toFixed(2).replace(/\.?0+$/, '') + 'k' : String(Math.round(v * 100) / 100);
  val.textContent = ''; val.append(inp); inp.focus(); inp.select();
  let done = false;
  const finish = ok => {
    if (done) return; done = true;
    const x = ok ? parseValue(id, inp.value) : null;
    inp.remove();
    if (x !== null) userSet(id, x);
    if (widgets[id]) widgets[id]();
  };
  inp.addEventListener('keydown', e => { e.stopPropagation(); if (e.key === 'Enter') finish(true); else if (e.key === 'Escape') finish(false); });
  inp.addEventListener('blur', () => finish(true));
}

// scelta a pulsanti per un parametro a passi
function choice(id, box, labels, cls) {
  const bs = labels.map((l, i) => {
    const b = el('button', cls, l);
    b.onclick = () => { if (Math.round(V[id]) !== i) userSet(id, i); };
    hov(b, id);
    box.append(b); return b;
  });
  addWidget(id, () => bs.forEach((b, i) => b.classList.toggle('on', Math.round(V[id]) === i)));
  return bs;
}
// tasto di accensione di un modulo (nella sezione) o grande (colonna a sinistra)
function bigOn(id, label, cls) {
  const b = el('button', 'bigon' + (cls ? ' ' + cls : ''), `<i></i>${label}`);
  b.onclick = () => userSet(id, V[id] > 0.5 ? 0 : 1);
  hov(b, id);
  addWidget(id, () => b.classList.toggle('on', V[id] > 0.5));
  return b;
}
// sezione con titolo inciso; con onId la sezione ha il suo interruttore e si scurisce da spenta
function sect(title, cols, onId, ...kids) {
  const s = el('div', 'sect'); s.append(el('div', 'stitle', title));
  if (onId) { s.append(bigOn(onId, 'ON')); addWidget(onId, () => s.classList.toggle('off', V[onId] < 0.5)); }
  const g = el('div', 'kgrid'); g.style.gridTemplateColumns = cols; g.append(...kids); s.append(g); return s;
}
const col = (...kids) => { const d = el('div', 'kcol'); d.append(...kids); return d; };
const pos = (id, v) => toNorm(id, v);
const readout = id => { const d = el('div', 'mread'); d.id = id; return d; };

// interruttore di accensione generale
function power() {
  const b = el('div', 'pwr', '<div class="cap"><i></i></div><span>ACTIVE</span>');
  b.onclick = () => userSet('active', V.active > 0.5 ? 0 : 1);
  hov(b, 'active');
  addWidget('active', () => b.classList.toggle('on', V.active > 0.5));
  return b;
}

// ---------------------------------------------------------------- costruzione
const LV_DB = i => -48 + 51 * i / 31;
const LV = [{ v: -90, hold: -90, t: 0 }, { v: -90, hold: -90, t: 0 }, { v: -90, hold: -90, t: 0 }];
function build() {
  // memorie A-D
  const mem = document.getElementById('mem');
  ['A', 'B', 'C', 'D'].forEach((n, i) => { const b = el('button', 'mbtn', `${n}<i></i>`); b.onclick = () => selectSlot(i); mem.append(b); });
  // preset
  document.querySelectorAll('.arrow').forEach(a => a.onclick = () => stepPreset(+a.dataset.step));
  document.getElementById('presetName').onclick = presetMenu;
  document.getElementById('brand').onclick = () => { if (typeof showAbout === 'function') showAbout(); };
  // meter IN / OUT / REMOVED: 32 LED da -48 a +3 dBFS (giallo da -9, rosso da 0), picco con tenuta di 1,5 s
  const lv = document.getElementById('levels');
  for (const [n, cls] of [['IN', ''], ['OUT', ''], ['REM', 'rem']]) {
    const r = el('div', 'lrow2 ' + cls); r.append(el('b', '', n));
    const sg = el('div', 'seg');
    for (let i = 0; i < 32; i++) { const db = LV_DB(i); sg.append(el('i', db >= 0 ? 'r' : db >= -9 ? 'y' : '')); }
    r.append(sg, el('em', '', '-inf')); lv.append(r);
    if (cls) hov(r, 'removed');
  }
  document.getElementById('sw-active').append(power());
  // DELTA nel piede
  const db = document.getElementById('deltaBtn');
  db.onclick = () => userSet('delta', V.delta > 0.5 ? 0 : 1);
  hov(db, 'delta');
  addWidget('delta', () => db.classList.toggle('on', V.delta > 0.5));
  buildAssistant();
  buildChain();
  buildPages();
  hov(document.getElementById('spec'), 'spec');
  hov(document.getElementById('report'), 'report');
  refreshSlots();
}

// ---------------------------------------------------------------- ASSISTANT
const AS = { state: 'idle', progress: 0, seconds: 0, max: 20, report: null, error: '', applied: false };
function buildAssistant() {
  const ib = document.getElementById('intents');
  INTENTS.forEach(([k, t]) => {
    const b = el('button', 'seg3 vg', t); b.dataset.k = k;
    b.onclick = () => { UI.intent = k; showAssist(); saveUi(); send({ type: 'assist', intent: k }); };
    hov(b, 'intent'); ib.append(b);
  });
  const sb = document.getElementById('strength');
  STRENGTHS.forEach((t, i) => {
    const b = el('button', 'seg3', t); b.dataset.k = i;
    b.onclick = () => { UI.strength = i; showAssist(); saveUi(); send({ type: 'assist', strength: i }); };
    hov(b, 'strength'); sb.append(b);
  });
  const L = document.getElementById('btnListen'), A = document.getElementById('btnApply');
  L.onclick = () => {
    const cmd = AS.state === 'listening' ? 'analyze' : AS.state === 'analyzing' ? 'cancel' : 'listen';
    send({ type: 'assist', cmd, intent: UI.intent, strength: UI.strength });
  };
  A.onclick = () => {
    if (AS.state !== 'ready' || !AS.report) return;
    send({ type: 'assist', cmd: 'apply' });
    AS.applied = true;
    UI.preset = 'Assistant'; showPresetName(); saveUi();
    showAssist();
  };
  hov(L, 'listen'); hov(A, 'apply');
  const vt = document.getElementById('vtabs');
  [['spec', 'SPECTRUM'], ['report', 'REPORT']].forEach(([k, t]) => {
    const b = el('button', '', t); b.dataset.v = k;
    b.onclick = () => { UI.view = k; showView(); saveUi(); };
    vt.append(b);
  });
  showAssist();
}
function showView() {
  const has = !!AS.report;
  if (!has && UI.view === 'report') UI.view = 'spec';
  document.querySelectorAll('#vtabs button').forEach(b => { b.classList.toggle('on', b.dataset.v === UI.view); b.disabled = b.dataset.v === 'report' && !has; });
  document.getElementById('report').classList.toggle('on', UI.view === 'report' && has);
}
const intentName = k => (INTENTS.find(x => x[0] === k) || INTENTS[0])[1];
function showAssist() {
  document.querySelectorAll('#intents .seg3').forEach(b => b.classList.toggle('on', b.dataset.k === UI.intent));
  document.querySelectorAll('#strength .seg3').forEach(b => b.classList.toggle('on', +b.dataset.k === UI.strength));
  const L = document.getElementById('btnListen'), A = document.getElementById('btnApply'), msg = document.getElementById('amsg');
  const ls = L.querySelector('span'), lp = document.getElementById('lprog'), as = A.querySelector('span');
  const st = AS.state;
  L.classList.toggle('busy', st === 'listening' || st === 'analyzing');
  lp.style.width = (st === 'listening' ? Math.min(1, AS.seconds / AS.max) : st === 'analyzing' ? AS.progress : 0) * 100 + '%';
  ls.textContent = st === 'listening' ? T('LISTENING ', 'ASCOLTO ') + Math.floor(AS.seconds) + ' s' : st === 'analyzing' ? T('ANALYZING ', 'ANALISI ') + Math.round(AS.progress * 100) + ' %'
    : st === 'ready' || st === 'error' ? T('LISTEN AGAIN', 'RIASCOLTA') : 'LISTEN';
  A.disabled = st !== 'ready';
  A.classList.toggle('ready', st === 'ready' && !AS.applied);
  A.classList.toggle('done', st === 'ready' && AS.applied);
  as.textContent = st === 'ready' && AS.applied ? T('APPLIED', 'APPLICATA') : 'APPLY';
  const tag = document.getElementById('aState');
  tag.textContent = { idle: '', listening: T('listening', 'in ascolto'), analyzing: T('analysing', 'analisi'), ready: T('chain ready', 'catena pronta'), error: '' }[st] || '';
  let h = '';
  if (st === 'idle') h = T('Press <b>play</b> in your DAW on the part to clean, then <b>LISTEN</b>. The assistant recognises the sound, measures the damage and builds the chain by itself.',
    'Premi <b>play</b> nella DAW sulla parte da pulire, poi <b>LISTEN</b>. L\'assistente riconosce il suono, misura i difetti e costruisce da solo la catena.');
  else if (st === 'listening') h = METERS.inPeakDb < -70 && AS.seconds > 1 ? `<span class="w">${T('No sound is reaching RESTAURO: press play in your DAW.', 'Non arriva suono a RESTAURO: premi play nella DAW.')}</span>`
    : T('Listening… it stops by itself at 20 s. Press again to analyse what it has heard so far (at least 2 s).', 'In ascolto… si ferma da solo a 20 s. Premi di nuovo per analizzare quello che ha sentito finora (almeno 2 s).');
  else if (st === 'analyzing') h = T('Recognising the sound, measuring noise, clicks, hum and room, then trying settings on the audio so that the voice never drops. Press to cancel.',
    'Riconosco il suono, misuro rumore, click, ronzio e stanza, poi provo le regolazioni sull\'audio perché la voce non cali mai. Premi per annullare.');
  else if (st === 'error') h = `<span class="bad">${AS.error === 'short' ? T('Too little audio: play at least 2 seconds, then press LISTEN again.', 'Troppo poco audio: suona almeno 2 secondi, poi premi di nuovo LISTEN.')
    : T('The analysis did not work: ', 'L\'analisi non è riuscita: ') + esc(AS.error)}</span>`;
  else if (st === 'ready' && AS.report) {
    const r = AS.report, top = (r.classes || [])[0], n = MODS.filter(m => r.params[m.on] > 0.5).length;
    h = (top ? T('Heard ', 'Sentito ') + `<b>${esc(top[0])}</b> · ` : '') + `<b>${intentName(r.intent)}</b>. ` +
      (n ? T(`<b>${n} modules</b> proposed, body of the sound ${(-r.lossDb).toFixed(1)} dB.`, `<b>${n} moduli</b> proposti, corpo del suono ${(-r.lossDb).toFixed(1)} dB.`)
        : T('The audio is clean: nothing to fix.', 'L\'audio è pulito: niente da sistemare.')) +
      (AS.applied ? ' ' + T('Applied: fine-tune on the pages below.', 'Applicata: rifinisci nelle pagine qui sotto.') : n ? ` <span class="w">${T('Press APPLY.', 'Premi APPLY.')}</span>` : '');
  }
  msg.innerHTML = h;
  document.getElementById('aiTag').classList.toggle('off', !!AS.report && AS.report.neural === false);
  document.getElementById('aiTag').title = AS.report && AS.report.neural === false ? T('Sound recognition model not found: measurements only', 'Modello di riconoscimento non trovato: solo misure') : T('Sound recognition (YAMNet) + measurements on the audio', 'Riconoscimento del suono (YAMNet) + misure sull\'audio');
  showChain();
}
function onAssist(ev) {
  const prev = AS.state;
  AS.state = ev.state; AS.progress = ev.progress || 0; AS.seconds = ev.seconds || 0; AS.max = ev.max || 20; AS.error = ev.error || '';
  if (ev.state === 'ready' && ev.report) {
    const fresh = !AS.report || JSON.stringify(AS.report) !== JSON.stringify(ev.report);
    if (fresh) { AS.report = ev.report; AS.applied = false; drawReport(); if (prev === 'analyzing') { UI.view = 'report'; saveUi(); } }
  }
  if (ev.intent && ev.state !== 'ready') UI.intent = ev.intent;
  showView(); showAssist();
}
const fmtFinding = (m, v) => ({
  clip: () => v.toFixed(2) + ' %', click: () => v.toFixed(1) + T(' /s', ' /s'), crackle: () => Math.round(v) + ' /s',
  hum: () => v.toFixed(2) + ' Hz', plosive: () => v.toFixed(0) + ' /min', noise: () => 'SNR ' + v.toFixed(0) + ' dB',
  wind: () => v.toFixed(0) + ' dB', reverb: () => 'RT60 ' + v.toFixed(2) + ' s', breath: () => v.toFixed(0) + ' /min', ess: () => '+' + v.toFixed(1) + ' dB',
  mouth: () => v.toFixed(1) + ' /s', tone: () => v > 500 ? T('band ', 'banda ') + (v / 1000).toFixed(1) + ' kHz' : (v > 0 ? '+' : '') + v.toFixed(1) + ' dB',
  level: () => '±' + (v / 2).toFixed(0) + ' dB', pause: () => v.toFixed(0) + T(' % gaps', ' % pause'),
}[m] || (() => v.toFixed(1)))();
function drawReport() {
  const r = AS.report, box = document.getElementById('report');
  if (!r) { box.innerHTML = ''; return; }
  const heard = el('div', 'rcol heard');
  heard.append(el('h4', '', T('WHAT IT HEARD', 'COSA HA SENTITO')));
  for (const [n, s] of (r.classes || []).slice(0, 5)) {
    const c = el('div', 'cl', `<span>${esc(n)}</span><i><u style="width:${Math.min(100, s * 100)}%"></u></i><em>${Math.round(s * 100)}%</em>`);
    heard.append(c);
  }
  if (!(r.classes || []).length) heard.append(el('div', 'cl', `<span>${T('measurements only', 'solo misure')}</span>`));
  heard.append(el('div', 'meas', `${T('signal', 'segnale')} <b>${r.signalDb.toFixed(0)}</b> dBFS · ${T('noise', 'rumore')} <b>${r.noiseDb.toFixed(0)}</b><br>` +
    `SNR <b>${r.snrDb.toFixed(0)} dB</b> · RT60 <b>${r.rt60.toFixed(2)} s</b><br>${T('purpose', 'scopo')} <b>${intentName(r.intent)}</b> · ${r.seconds.toFixed(0)} s`));
  const found = el('div', 'rcol found');
  found.append(el('h4', '', T('WHAT IT FOUND · CHAIN', 'COSA HA TROVATO · CATENA')));
  const g = el('div', 'fgrid');
  const byMod = {};
  for (const f of r.findings || []) byMod[f.m] = f;
  for (const m of MODS) {
    const f = byMod[m.k] || { s: 0, v: 0, on: r.params[m.on] > 0.5 };
    const d = el('div', 'fd' + (r.params[m.on] > 0.5 ? ' on' : ''), `<s></s><b>${m.name}</b><i><u style="width:${Math.min(100, (f.s || 0) * 100)}%"></u></i><em>${f.s > 0.02 ? fmtFinding(m.k, f.v) : T('none', 'niente')}</em>`);
    d.onclick = () => { UI.page = m.page; showPage(); saveUi(); };
    g.append(d);
  }
  found.append(g);
  found.append(el('div', 'sum', T('Body of the sound after the chain: ', 'Corpo del suono dopo la catena: ') + `<b>${(-r.lossDb).toFixed(2)} dB</b> · ` +
    r.tried + T(' settings tried on the audio', ' regolazioni provate sull\'audio') + (r.profile ? T(' · noise profile learned', ' · profilo del rumore imparato') : '')));
  box.innerHTML = '';
  box.append(heard, found);
}

// ---------------------------------------------------------------- catena dei moduli
function buildChain() {
  const ch = document.getElementById('chain');
  hov(ch, 'chain');
  for (const m of MODS) {
    const b = el('button', 'mod', `<i></i>${m.name}`); b.dataset.k = m.k;
    b.onclick = e => {
      if (e.target.tagName === 'I' || e.altKey) { userSet(m.on, V[m.on] > 0.5 ? 0 : 1); return; }
      UI.page = m.page; showPage(); saveUi();
    };
    ch.append(b);
    addWidget(m.on, showChain);
  }
}
function showChain() {
  const sug = AS.state === 'ready' && AS.report && !AS.applied ? AS.report.params : null;
  document.querySelectorAll('#chain .mod').forEach((b, i) => {
    const m = MODS[i];
    b.classList.toggle('on', V[m.on] > 0.5);
    b.classList.toggle('sug', !!sug && sug[m.on] > 0.5 && V[m.on] < 0.5);
  });
}

// ---------------------------------------------------------------- pagine dei moduli
const PAGES = [['repair', 'REPAIR'], ['hum', 'HUM'], ['wind', 'WIND'], ['noise', 'NOISE'], ['reverb', 'REVERB'], ['voice', 'VOICE'], ['tone', 'TONE'], ['level', 'LEVEL'],
  ['pause', 'PAUSES'], ['output', 'OUTPUT']];
// mostra un controllo solo quando un parametro a passi ha quel valore (es. BELOW solo con il modo BELOW VOICE)
function showIf(e, id, val) { addWidget(id, () => { e.style.display = Math.round(V[id]) === val ? '' : 'none'; }); return e; }
function dimIf(e, id, val) { addWidget(id, () => e.classList.toggle('dis', Math.round(V[id]) !== val)); return e; }
function choiceRow(id, labels) { const r = el('div', 'crow'); choice(id, r, labels, 'seg3 vg'); return r; }
function swCol(title, ...kids) { const c = el('div', 'swc'); c.append(el('div', 'stitle', title), ...kids); return c; }
function buildPages() {
  const nav = document.getElementById('pages');
  hov(nav, 'pages');
  for (const [k, name] of PAGES) {
    const b = el('button', 'pg', `<i></i>${name}`); b.dataset.p = k;
    b.onclick = () => { UI.page = k; showPage(); saveUi(); };
    nav.append(b);
  }
  const S = 52, B = 80, M = 64;
  const pct = { ticks: 11, text: [[0, '0'], [0.5, '50'], [1, '100']] };
  // REPAIR: clip, click, crackle
  document.getElementById('pgRepair').append(
    sect('CLIPPING', 'auto', 'clipOn', knob('clipLevel', 'CLIP LEVEL', B, { ticks: 13, minor: 2, text: [[0, '-24'], [0.5, '-12'], [0.75, '-6'], [1, '0']] }), readout('rdClip')),
    sect('CLICKS', 'auto auto', 'clickOn', knob('clickSens', 'SENSITIVITY', B, pct),
      col(knob('clickWidth', 'WIDTH', S, { ticks: 9, text: [[0, '.2'], [pos('clickWidth', 1), '1'], [1, '4']] }), readout('rdClick'))),
    sect('CRACKLE', 'auto', 'crackOn', knob('crackSens', 'SENSITIVITY', B, pct), readout('rdCrack')),
    sect('MOUTH NOISE', 'auto', 'mouthOn', knob('mouthSens', 'SENSITIVITY', B, pct), readout('rdMouth')));
  // HUM
  document.getElementById('pgHum').append(
    swCol('MAINS', el('p', 'hp1'), (() => {
      const r = el('div', 'row');
      for (const f of [50, 60]) { const b = el('button', 'seg3 vg', f + ' Hz'); b.onclick = () => userSet('humFreq', f); r.append(b); addWidget('humFreq', () => b.classList.toggle('on', Math.abs(V.humFreq - f) < 0.6)); hov(b, 'humFreq'); }
      return r;
    })(), readout('rdHum')),
    sect('HUM', 'auto auto auto', 'humOn', knob('humFreq', 'FREQUENCY', B, { ticks: 7, text: [[0, '40'], [pos('humFreq', 50), '50'], [pos('humFreq', 60), '60'], [1, '70']] }),
      knob('humHarm', 'HARMONICS', M, { ticks: 9, text: [[0, '1'], [pos('humHarm', 8), '8'], [pos('humHarm', 16), '16'], [1, '32']] }),
      knob('humAmount', 'AMOUNT', M, pct)));
  // WIND
  document.getElementById('pgWind').append(
    swCol('OUTDOORS', el('p', 'wp1'), readout('rdWind')),
    sect('WIND', 'auto auto auto', 'windOn', knob('windRed', 'REDUCTION', B, { ticks: 11, text: [[0, '0'], [0.25, '10'], [0.5, '20'], [1, '40']] }),
      knob('windSens', 'SENSITIVITY', M, pct),
      knob('windFreq', 'BELOW', M, { ticks: 9, text: [[0, '80'], [pos('windFreq', 350), '350'], [1, '1k']] })));
  // NOISE
  const pbox = el('div', 'profbox'); pbox.innerHTML = '<canvas id="profc"></canvas>';
  const pb = el('div', 'pb');
  const learn = el('button', 'bigon cu', '<i></i>LEARN'); learn.id = 'learnBtn';
  learn.onclick = () => send({ type: 'learn', on: !METERS.learning });
  hov(learn, 'learn');
  const clear = el('button', 'bigon', 'CLEAR'); clear.onclick = () => { send({ type: 'profile', cmd: 'clear' }); if (V.noiseMode > 0.5) userSet('noiseMode', 0); };
  pb.append(learn, clear); pbox.append(pb);
  hov(pbox, 'learn');
  const modeRow = el('div', 'row'); choice('noiseMode', modeRow, ['ADAPTIVE', 'LEARNED'], 'seg3 vg');
  document.getElementById('pgNoise').append(
    swCol('PROFILE', el('p', 'np1'), modeRow, readout('rdNoise')),
    sect('NOISE', 'auto auto auto', 'noiseOn', knob('noiseRed', 'REDUCTION', B, { ticks: 11, text: [[0, '0'], [0.25, '10'], [0.5, '20'], [1, '40']] }),
      knob('noiseThresh', 'THRESHOLD', M, { ticks: 9, text: [[0, '-12'], [0.5, '0'], [1, '+12']] }),
      knob('noiseSmooth', 'SMOOTHING', M, pct)),
    pbox);
  // REVERB
  document.getElementById('pgReverb').append(
    swCol('ROOM', el('p', 'rp1')),
    sect('LESS ROOM', 'auto auto', 'verbOn', knob('verbRed', 'REDUCTION', B, { ticks: 7, text: [[0, '0'], [0.5, '15'], [1, '30']] }),
      knob('verbTime', 'ROOM TIME', B, { ticks: 9, text: [[0, '.1'], [pos('verbTime', 0.5), '.5'], [pos('verbTime', 1), '1'], [pos('verbTime', 2), '2'], [1, '6']] })));
  // VOICE: plosive, breath, ess
  document.getElementById('pgVoice').append(
    sect('PLOSIVES', 'auto auto auto', 'plosOn', knob('plosSens', 'SENS', S, pct),
      knob('plosFreq', 'FREQ', S, { ticks: 9, text: [[0, '60'], [pos('plosFreq', 160), '160'], [1, '400']] }),
      knob('plosRange', 'RANGE', S, { ticks: 7, text: [[0, '0'], [0.5, '12'], [1, '24']] })),
    sect('BREATHS', 'auto auto auto', 'breathOn', knob('breathSens', 'SENS', S, pct),
      col(choiceRow('breathMode', ['REDUCE', 'BELOW VOICE']),
        showIf(knob('breathRed', 'REDUCTION', S, { ticks: 7, text: [[0, '0'], [0.5, '15'], [1, '30']] }), 'breathMode', 0),
        showIf(knob('breathBelow', 'BELOW', S, { ticks: 9, text: [[0, '6'], [pos('breathBelow', 24), '24'], [1, 'X']] }), 'breathMode', 1)),
      knob('breathFade', 'FADE', S, { ticks: 9, text: [[0, '20'], [pos('breathFade', 100), '100'], [1, '400']] })),
    sect('ESSES', 'auto auto auto', 'essOn', knob('essThresh', 'THRESHOLD', S, { ticks: 9, text: [[0, '-20'], [0.5, '0'], [1, '+20']] }),
      knob('essRange', 'RANGE', S, { ticks: 7, text: [[0, '0'], [0.5, '6'], [1, '12']] }),
      knob('essSplit', 'SPLIT', S, { ticks: 9, text: [[0, '2k'], [pos('essSplit', 4500), '4.5k'], [1, '9k']] })));
  // TONE
  const ms = { ticks: 9, text: [[0, '20'], [pos('toneCutFreq', 80), '80'], [pos('toneCutFreq', 200), '200'], [1, '500']] };
  document.getElementById('pgTone').append(
    swCol('VOICE', el('p', 'tp1'), readout('rdTone')),
    sect('TONE', 'auto auto auto auto', 'toneOn', knob('toneLows', 'RECOVER LOWS', B, pct), knob('toneHighs', 'RECOVER HIGHS', B, pct),
      knob('toneBoom', 'TAME BOOM', M, pct),
      col(el('div', 'clab', 'LOW CUT'), choiceRow('toneCut', ['FOLLOW', 'FIXED', 'OFF']), dimIf(knob('toneCutFreq', 'FREQ', S, ms), 'toneCut', 1))));
  // LEVEL
  const gbox = id => { const b = el('div', 'gainbox'); b.innerHTML = `<canvas id="${id}"></canvas>`; return b; };
  document.getElementById('pgLevel').append(
    swCol('LOUDNESS', readout('rdLevel'), el('div', 'clab', 'EXCLUDE'), choiceRow('levelGate', ['AUTO', 'BELOW']),
      dimIf(knob('levelGateDb', 'BELOW', S, { ticks: 7, text: [[0, '-60'], [0.5, '-30'], [1, '0']] }), 'levelGate', 1)),
    sect('LEVEL', 'auto auto auto auto', 'levelOn', knob('levelStrength', 'STRENGTH', B, pct),
      knob('levelSpeed', 'REACTION', M, { ticks: 9, text: [[0, '.1'], [pos('levelSpeed', 0.75), '.75'], [1, '5']] }),
      knob('levelPeaks', 'CATCH PEAKS', M, pct),
      col(el('div', 'clab', 'TARGET'), choiceRow('levelTarget', ['MATCH', 'LUFS']),
        dimIf(knob('levelLufs', 'LOUDNESS', S, { ticks: 12, text: [[0, '-32'], [pos('levelLufs', -23), '-23'], [pos('levelLufs', -16), '-16'], [1, '-10']] }), 'levelTarget', 1)),
      ),
    gbox('gainLevel'));
  // PAUSES
  document.getElementById('pgPause').append(
    swCol('DETECT', choiceRow('pauseDetect', ['VOICE', 'LEVEL']),
      dimIf(knob('pauseThresh', 'THRESHOLD', S, { ticks: 7, text: [[0, '-60'], [0.5, '-30'], [1, '0']] }), 'pauseDetect', 1), readout('rdPause')),
    sect('PAUSES', 'auto auto auto auto', 'pauseOn', knob('pauseDepth', 'TURN DOWN', B, { ticks: 9, text: [[0, '-inf'], [0.5, '-40'], [0.75, '-20'], [1, '0']] }),
      knob('pauseMin', 'IGNORE SHORTER', M, { ticks: 9, text: [[0, '.05'], [pos('pauseMin', 0.25), '.25'], [pos('pauseMin', 1), '1'], [1, '3']] }),
      knob('pauseFadeOut', 'FADE OUT', S, { ticks: 9, text: [[0, '10'], [pos('pauseFadeOut', 150), '150'], [1, '750']] }),
      knob('pauseFadeIn', 'FADE IN', S, { ticks: 9, text: [[0, '10'], [pos('pauseFadeIn', 100), '100'], [1, '200']] })),
    gbox('gainPause'));
  // OUTPUT
  document.getElementById('pgOutput').append(
    swCol('LISTEN', bigOn('delta', 'Δ DELTA', 'cu'), el('p', 'op1'), readout('rdLat')),
    sect('OUTPUT', 'auto auto', null, knob('mix', 'MIX', B, pct), knob('output', 'OUTPUT', B, { ticks: 13, minor: 2, text: [[0, '-12'], [0.5, '0'], [1, '+12']] })));
  for (const id in P) if (P[id].steps === 2 || id === 'mix' || id === 'output') addWidget(id, pageLeds);
  showPage();
}
function showPage() {
  const k = UI.page || 'noise';
  document.querySelectorAll('.page').forEach(p => p.classList.toggle('on', p.dataset.page === k));
  document.querySelectorAll('.pg').forEach(b => b.classList.toggle('on', b.dataset.p === k));
  if (k === 'noise') drawProfile();
  drawGain();
}
function pageLeds() {
  const on = { repair: V.clipOn + V.clickOn + V.crackOn + V.mouthOn > 0.5, hum: V.humOn > 0.5, wind: V.windOn > 0.5, noise: V.noiseOn > 0.5, reverb: V.verbOn > 0.5,
    voice: V.plosOn + V.breathOn + V.essOn > 0.5, tone: V.toneOn > 0.5, level: V.levelOn > 0.5, pause: V.pauseOn > 0.5, output: V.delta > 0.5 || V.mix < 99.5 || Math.abs(V.output) > 0.05 };
  document.querySelectorAll('.pg').forEach(b => b.querySelector('i').classList.toggle('on', !!on[b.dataset.p]));
}
// testi delle colonne di sinistra (cambiano con la lingua)
function pageTexts() {
  const set = (c, t) => document.querySelectorAll('.' + c).forEach(e => e.textContent = t);
  set('hp1', T('Mains hum is 50 Hz in Europe and most of the world, 60 Hz in America and part of Japan. RESTAURO follows the exact frequency by itself.',
    'Il ronzio di rete è a 50 Hz in Europa e quasi ovunque, a 60 Hz in America e in parte del Giappone. RESTAURO segue da solo la frequenza esatta.'));
  set('wp1', T('For voices recorded outdoors or close to a fan. The wind goes down in the pauses and between the harmonics of the voice; the voice stays where it is.',
    'Per le voci registrate all\'aperto o vicino a un ventilatore. Il vento scende nelle pause e fra le armoniche della voce; la voce resta dov\'è.'));
  set('np1', T('ADAPTIVE follows the noise by itself. For steady noise, LEARN it on a pause and use LEARNED.', 'ADAPTIVE segue il rumore da solo. Per il rumore costante, impara con LEARN su una pausa e usa LEARNED.'));
  set('rp1', T('Lowers the reflections of the room after the words. ROOM TIME is the room\'s reverb time: the assistant measures it. Strong settings can sound dry and close: go by ear.',
    'Abbassa le riflessioni della stanza dopo le parole. ROOM TIME è il tempo di riverbero della stanza: lo misura l\'assistente. Valori forti suonano secchi e vicini: vai a orecchio.'));
  set('tp1', T('Gives the voice back its natural balance: body, presence and air, measured on the voice itself. The low cut follows the voice.',
    'Ridà alla voce il suo equilibrio naturale: corpo, presenza e aria, misurati sulla voce stessa. Il low cut segue la voce.'));
  set('op1', T('DELTA lets you hear only what is removed. Below 100 % MIX brings back some of the original.', 'DELTA fa sentire solo quello che si toglie. MIX sotto 100 % riporta un po\' di originale.'));
}

// ---------------------------------------------------------------- profilo del rumore (pagina NOISE)
const PROF = { valid: false, curve: [] };
function sizeCanvas(cv) {
  const r = cv.getBoundingClientRect(); if (!r.width) return false;
  const s = Math.max(1, window.devicePixelRatio || 1), w = Math.round(r.width * s * 1.5), h = Math.round(r.height * s * 1.5);
  if (cv.width !== w || cv.height !== h) { cv.width = w; cv.height = h; }
  return true;
}
function drawProfile() {
  const cv = document.getElementById('profc'); if (!cv || !sizeCanvas(cv)) return;
  const g = cv.getContext('2d'), W = cv.width, Hh = cv.height, k = W / 250;
  g.setTransform(k, 0, 0, k, 0, 0);
  const w = 250, h = Hh / k;
  g.fillStyle = '#040607'; g.fillRect(0, 0, w, h);
  g.font = '700 8px Arial'; g.fillStyle = '#7fe0cc'; g.fillText(T('NOISE PROFILE', 'PROFILO DEL RUMORE'), 10, 16);
  const learning = METERS.learning;
  g.fillStyle = learning ? '#e8a06e' : '#6c7572'; g.font = '600 8.5px Menlo, monospace'; g.textAlign = 'right';
  g.fillText(learning ? T('LEARNING…', 'IMPARO…') : PROF.valid ? (V.noiseMode > 0.5 ? T('IN USE', 'IN USO') : T('LEARNED', 'IMPARATO')) : T('EMPTY', 'VUOTO'), w - 10, 16);
  g.textAlign = 'left';
  const x0 = 10, x1 = w - 10, y0 = 26, y1 = h - 44;
  g.strokeStyle = 'rgba(127,224,204,.08)'; g.lineWidth = 1;
  for (const f of [100, 1000, 10000]) { const x = x0 + (x1 - x0) * Math.log(f / 20) / Math.log(1000); g.beginPath(); g.moveTo(x, y0); g.lineTo(x, y1); g.stroke(); }
  if (!PROF.valid || !PROF.curve.length) {
    g.fillStyle = '#6c7572'; g.font = '500 10px "Helvetica Neue", Arial';
    g.fillText(T('Press LEARN on a part with only noise.', 'Premi LEARN su un pezzo con solo rumore.'), x0, (y0 + y1) / 2 + 4);
    return;
  }
  const c = PROF.curve, mx = Math.max(...c), lo = mx - 60;
  g.beginPath();
  c.forEach((v, i) => { const x = x0 + (x1 - x0) * i / (c.length - 1), y = y1 - (y1 - y0) * Math.max(0, (v - lo) / 60); i ? g.lineTo(x, y) : g.moveTo(x, y); });
  g.strokeStyle = '#e8a06e'; g.lineWidth = 1.6; g.stroke();
  g.lineTo(x1, y1); g.lineTo(x0, y1); g.closePath(); g.fillStyle = 'rgba(200,121,74,.15)'; g.fill();
}

// ---------------------------------------------------------------- guadagno di LEVEL e PAUSES negli ultimi 10 s (pagine LEVEL e PAUSES)
const GH = { lv: [], pk: [], pz: [], t: 0 };
function pushGain(dt) {
  GH.t += dt;
  if (GH.t < 1 / 30) return;
  GH.t = 0;
  GH.lv.push(V.levelOn > 0.5 ? METERS.levelDb : 0); GH.pk.push(V.levelOn > 0.5 ? -METERS.peakDb : 0); GH.pz.push(V.pauseOn > 0.5 ? METERS.pauseDb : 0);
  for (const a of [GH.lv, GH.pk, GH.pz]) if (a.length > 300) a.shift();
}
function drawGain() {
  const id = UI.page === 'level' ? 'gainLevel' : UI.page === 'pause' ? 'gainPause' : null;
  const cv = id && document.getElementById(id); if (!cv || !sizeCanvas(cv)) return;
  const g = cv.getContext('2d'), W = cv.width, k = W / 250;
  g.setTransform(k, 0, 0, k, 0, 0);
  const w = 250, h = cv.height / k, x0 = 30, x1 = w - 8, y0 = 26, y1 = h - 14;
  g.fillStyle = '#040607'; g.fillRect(0, 0, w, h);
  g.font = '700 8px Arial'; g.fillStyle = '#7fe0cc'; g.textAlign = 'left'; g.fillText(T('GAIN · 10 s', 'GUADAGNO · 10 s'), 10, 16);
  const lev = id === 'gainLevel', hi = lev ? 12 : 3, lo = lev ? -12 : -42;
  const yy = d => y0 + (y1 - y0) * (hi - Math.min(hi, Math.max(lo, d))) / (hi - lo);
  g.font = '600 8px Menlo, monospace'; g.textAlign = 'right';
  for (let d = lev ? -12 : -40; d <= hi; d += lev ? 6 : 10) {
    const y = yy(d); g.strokeStyle = d === 0 ? 'rgba(220,226,222,.22)' : 'rgba(127,224,204,.07)'; g.beginPath(); g.moveTo(x0, y); g.lineTo(x1, y); g.stroke();
    g.fillStyle = '#5c6562'; g.fillText((d > 0 ? '+' : '') + d, x0 - 4, y + 3);
  }
  const line = (a, col, wd) => {
    if (a.length < 2) return;
    g.beginPath();
    a.forEach((d, i) => { const x = x1 - (a.length - 1 - i) * (x1 - x0) / 299, y = yy(d); i ? g.lineTo(x, y) : g.moveTo(x, y); });
    g.strokeStyle = col; g.lineWidth = wd; g.stroke();
  };
  if (lev) { line(GH.pk, '#e8a06e', 1.2); line(GH.lv, '#7fe0cc', 1.6); }
  else line(GH.pz, '#e8a06e', 1.6);
  g.textAlign = 'right'; g.font = '600 8.5px Menlo, monospace';
  if (lev) {
    g.fillStyle = '#7fe0cc'; g.fillText('LEVEL', w - 60, 16); g.fillStyle = '#e8a06e'; g.fillText('PEAKS', w - 10, 16);
  } else { g.fillStyle = '#e8a06e'; g.fillText('PAUSES', w - 10, 16); }
}

// ---------------------------------------------------------------- display: spettro di ingresso e uscita, quello che si toglie
const SPX = { inp: null, out: null, sr: 48000, ctx: null };
function spectrumOf(a, b) {
  // ultimi SC.N campioni (somma L+R), finestra di Hann, scala di un analizzatore: un seno a 0 dBFS vale 0 dB
  const N = SC.N, re = new Float32Array(N), im = new Float32Array(N);
  let wsum = 0;
  for (let k = 0; k < N; k++) { const p = (SC.pos + k) % N, w = SC.win[k]; re[k] = 0.5 * (a[p] + b[p]) * w; wsum += w; }
  fft(re, im);
  const out = new Float32Array(N / 2), nrm = 4 / (wsum * wsum);
  for (let k = 0; k < N / 2; k++) out[k] = (re[k] * re[k] + im[k] * im[k]) * nrm;
  return out;
}
const PLOT = { x: 36, top: 30, right: 12, bottom: 50, lo: -130, hi: -10 };
// il profilo del rumore e' potenza per bin (rumore bianco a -40 dBFS = -40): nella scala dell'analizzatore scende di 10 log10(6 / N)
const profOffset = () => 10 * Math.log10(6 / SC.N);
function drawSpec(dt) {
  const cv = document.getElementById('spec'); if (!cv || UI.view === 'report' && AS.report) return;
  if (!sizeCanvas(cv)) return;
  const g = SPX.ctx || (SPX.ctx = cv.getContext('2d')), W = cv.width, Hh = cv.height, r = cv.getBoundingClientRect(), k = W / r.width;
  g.setTransform(k, 0, 0, k, 0, 0);
  const w = r.width, h = r.height, x0 = PLOT.x, x1 = w - PLOT.right, y0 = PLOT.top, y1 = h - 18;
  g.fillStyle = '#030506'; g.fillRect(0, 0, w, h);
  const fx = f => x0 + (x1 - x0) * Math.log(f / 20) / Math.log(1000);
  const dy = d => y1 - (y1 - y0) * (Math.min(PLOT.hi, Math.max(PLOT.lo, d)) - PLOT.lo) / (PLOT.hi - PLOT.lo);
  // griglia
  g.lineWidth = 1; g.font = '600 8.5px Menlo, monospace'; g.textAlign = 'center';
  for (const [f, t] of [[50, '50'], [100, '100'], [200, '200'], [500, '500'], [1000, '1k'], [2000, '2k'], [5000, '5k'], [10000, '10k']]) {
    const x = fx(f); g.strokeStyle = 'rgba(127,224,204,.07)'; g.beginPath(); g.moveTo(x, y0); g.lineTo(x, y1); g.stroke();
    g.fillStyle = '#5c6562'; g.fillText(t, x, y1 + 12);
  }
  g.textAlign = 'right';
  for (let d = -120; d <= -20; d += 20) { const y = dy(d); g.strokeStyle = 'rgba(127,224,204,.06)'; g.beginPath(); g.moveTo(x0, y); g.lineTo(x1, y); g.stroke(); g.fillStyle = '#5c6562'; g.fillText(d, x0 - 5, y + 3); }
  g.textAlign = 'left';
  // spettri (media nel tempo, poi in bande da 1/24 di ottava)
  if (SC.filled >= SC.N && SC.ring.il) {
    const si = spectrumOf(SC.ring.il, SC.ring.ir), so = spectrumOf(SC.ring.ol, SC.ring.or);
    const a = Math.exp(-dt / 0.25);
    if (!SPX.inp || SPX.inp.length !== si.length) { SPX.inp = si; SPX.out = so; }
    else for (let i = 0; i < si.length; i++) { SPX.inp[i] = a * SPX.inp[i] + (1 - a) * si[i]; SPX.out[i] = a * SPX.out[i] + (1 - a) * so[i]; }
  }
  const NB = 220, pts = [];
  if (SPX.inp) {
    const N = SC.N, sr = SC.sr;
    for (let i = 0; i < NB; i++) {
      const f0 = 20 * Math.pow(1000, i / NB), f1 = 20 * Math.pow(1000, (i + 1) / NB);
      // bande larghe: il massimo dei bin (picchi netti); bande piu' strette di un bin: interpolazione fra i due vicini
      const b0 = Math.max(1, Math.floor(f0 / sr * N)), b1 = Math.min(N / 2, Math.ceil(f1 / sr * N));
      let pi = 0, po = 0;
      if (b1 - b0 >= 2) for (let b = b0; b < b1; b++) { pi = Math.max(pi, SPX.inp[b]); po = Math.max(po, SPX.out[b]); }
      else {
        const fb = Math.sqrt(f0 * f1) / sr * N, j = Math.min(N / 2 - 2, Math.max(1, Math.floor(fb))), u = Math.min(1, Math.max(0, fb - j));
        pi = SPX.inp[j] * (1 - u) + SPX.inp[j + 1] * u; po = SPX.out[j] * (1 - u) + SPX.out[j + 1] * u;
      }
      pts.push([fx(Math.sqrt(f0 * f1)), 10 * Math.log10(pi + 1e-16), 10 * Math.log10(po + 1e-16)]);
    }
    // quello che si toglie: area fra ingresso e uscita, in rame
    g.beginPath();
    pts.forEach(([x, di], i) => i ? g.lineTo(x, dy(di)) : g.moveTo(x, dy(di)));
    for (let i = pts.length - 1; i >= 0; i--) g.lineTo(pts[i][0], dy(Math.min(pts[i][1], pts[i][2])));
    g.closePath(); g.fillStyle = V.active > 0.5 ? 'rgba(200,121,74,.32)' : 'rgba(200,121,74,0)'; g.fill();
    // ingresso
    g.beginPath(); pts.forEach(([x, di], i) => i ? g.lineTo(x, dy(di)) : g.moveTo(x, dy(di)));
    g.strokeStyle = 'rgba(220,226,222,.45)'; g.lineWidth = 1.2; g.stroke();
    // uscita
    g.beginPath(); pts.forEach(([x, , d], i) => i ? g.lineTo(x, dy(d)) : g.moveTo(x, dy(d)));
    g.strokeStyle = '#7fe0cc'; g.lineWidth = 1.6; g.shadowColor = 'rgba(127,224,204,.5)'; g.shadowBlur = 6; g.stroke(); g.shadowBlur = 0;
  }
  // profilo del rumore imparato
  if (PROF.valid && PROF.curve.length) {
    const c = PROF.curve, top = SC.sr / 2;
    g.setLineDash([4, 3]); g.beginPath();
    let first = true;
    c.forEach((v, i) => {
      const f = 20 * Math.pow(top / 20, (i + 0.5) / c.length); if (f > 20000) return;
      const x = fx(f), y = dy(v + profOffset()); first ? g.moveTo(x, y) : g.lineTo(x, y); first = false;
    });
    g.strokeStyle = V.noiseMode > 0.5 && V.noiseOn > 0.5 ? '#e8a06e' : 'rgba(232,160,110,.45)'; g.lineWidth = 1.2; g.stroke(); g.setLineDash([]);
  }
  // armoniche del ronzio agganciate
  if (V.humOn > 0.5) {
    const f0 = METERS.humHz > 30 ? METERS.humHz : V.humFreq;
    g.strokeStyle = 'rgba(127,224,204,.5)';
    for (let n = 1; n <= Math.round(V.humHarm) && f0 * n < 20000; n++) { const x = fx(f0 * n); g.beginPath(); g.moveTo(x, y1 - 6); g.lineTo(x, y1); g.stroke(); }
  }
  // letture
  g.font = '700 8.5px Arial'; g.fillStyle = '#7fe0cc'; g.fillText('SPECTRUM', 12, 16);
  g.font = '600 9px Menlo, monospace';
  let tx = 84;
  const rd = (lab, val, col) => { g.fillStyle = '#6c7572'; g.fillText(lab, tx, 16); tx += g.measureText(lab).width + 5; g.fillStyle = col; g.fillText(val, tx, 16); tx += g.measureText(val).width + 14; };
  rd(T('REMOVED', 'TOLTO'), METERS.residualDb > -100 ? METERS.residualDb.toFixed(0) + ' dBFS' : '—', '#e8a06e');
  if (V.noiseOn > 0.5) rd(T('NOISE', 'RUMORE'), METERS.noiseDb > -150 ? METERS.noiseDb.toFixed(0) + ' dBFS' : '—', '#dce2de');
  if (V.humOn > 0.5) rd(T('HUM', 'RONZIO'), METERS.humHz > 30 ? METERS.humHz.toFixed(2) + ' Hz' : '—', '#7fe0cc');
  if (V.levelOn > 0.5) rd(T('VOICE', 'VOCE'), METERS.loudLufs > -100 ? METERS.loudLufs.toFixed(1) + ' LUFS' : '—', '#dce2de');
  if (METERS.learning) rd('LEARN', T('listening to the noise', 'ascolto il rumore'), '#e8a06e');
  if (METERS.locked) { g.fillStyle = '#ff7a6e'; g.fillText(T('ENTER YOUR EMAIL: AUDIO PASSES UNPROCESSED', 'INSERISCI L\'EMAIL: L\'AUDIO PASSA SENZA ELABORAZIONE'), 12, 30); }
}

// ---------------------------------------------------------------- stato
function setParam(id, v, fromUser) {
  const p = P[id];
  if (!p) return;
  v = Math.min(p.max, Math.max(p.min, v));
  if (p.steps === 2) v = v > 0.5 ? 1 : 0;
  if (p.steps > 2) v = Math.round(v);
  if (p.int) v = Math.round(v);
  V[id] = v;
  if (widgets[id]) widgets[id]();
  if (fromUser) {
    send({ type: 'set', id, value: v });
    if (!LIVE.includes(id)) { markPresetEdited(); if (AS.applied) { AS.applied = false; showAssist(); } }
  }
}
function markPresetEdited() { showPresetName(true); }
function applyValues(vals, fromUser = true) {
  for (const k in P) {
    if (LIVE.includes(k)) continue;
    const v = vals[k] !== undefined ? vals[k] : P[k].def;
    if (fromUser) send({ type: 'begin', id: k });
    setParam(k, v, fromUser);
    if (fromUser) send({ type: 'end', id: k });
  }
}
function showPresetName(edited) { document.getElementById('presetName').textContent = UI.preset + (edited ? ' *' : ''); }
function loadPreset(pr) {
  applyValues(pr.values || pr.p || {});
  UI.preset = pr.name; showPresetName(); saveUi();
}
function stepPreset(d) {
  const a = allPresets(), i = Math.max(0, a.findIndex(p => p.name === UI.preset));
  loadPreset(a[(i + d + a.length) % a.length]);
}
function closeMenus() { document.querySelectorAll('.menu,.sub').forEach(m => m.remove()); }
function placeAt(m, x, y, alt) {  // dentro la finestra; se non c'e' posto a destra va a sinistra
  document.body.append(m);
  if (x + m.offsetWidth > innerWidth - 6) x = alt !== undefined ? alt - m.offsetWidth : innerWidth - 6 - m.offsetWidth;
  if (y + m.offsetHeight > innerHeight - 6) y = Math.max(6, innerHeight - 6 - m.offsetHeight);
  m.style.left = Math.max(6, x) + 'px'; m.style.top = Math.max(6, y) + 'px';
}
function presetMenu() {
  closeMenus();
  const m = el('div', 'menu'), cur = UI.preset;
  const item = (html, cls, onClick) => { const d = el('div', 'mi ' + (cls || ''), html); if (onClick) d.onclick = e => { e.stopPropagation(); onClick(); }; return d; };
  const presetItem = pr => item(esc(pr.name) + (pr.d ? `<small>${esc(pr.d[IT ? 1 : 0])}</small>` : ''), pr.name === cur ? 'cur' : '', () => { closeMenus(); loadPreset(pr); });
  const fly = (row, fill) => {  // sottomenu al passaggio del mouse
    row.classList.add('fly');
    row.addEventListener('mouseenter', () => {
      document.querySelectorAll('.sub').forEach(x => x.remove()); m.querySelectorAll('.mi.open').forEach(x => x.classList.remove('open'));
      row.classList.add('open');
      const sb = el('div', 'sub'); fill(sb);
      const r = row.getBoundingClientRect(); placeAt(sb, r.right + 2, r.top - 6, r.left - 2);
    });
  };
  m.addEventListener('mouseover', e => { const r = e.target.closest('.mi'); if (r && !r.classList.contains('fly')) { document.querySelectorAll('.sub').forEach(x => x.remove()); m.querySelectorAll('.mi.open').forEach(x => x.classList.remove('open')); } });
  m.append(item('Init<small>' + T('All modules off', 'Tutti i moduli spenti') + '</small>', cur === 'Init' ? 'cur' : '', () => { closeMenus(); loadPreset({ name: 'Init', p: {} }); }));
  m.append(el('div', 'msep'));
  const fc = item('<b>Feliciano Chiriaco</b>', 'fc');
  fly(fc, sb => { for (const g of FC_PRESETS) { const best = g.items.filter(x => x.fc); if (!best.length) continue; sb.append(el('div', 'mh', esc(g.name[IT ? 1 : 0]))); best.forEach(pr => sb.append(presetItem(pr))); } });
  m.append(fc, el('div', 'msep'));
  for (const g of FC_PRESETS) {
    const row = item(esc(g.name[IT ? 1 : 0]));
    fly(row, sb => g.items.forEach(pr => sb.append(presetItem(pr))));
    m.append(row);
  }
  m.append(el('div', 'msep'));
  const mine = item(T('My presets', 'I miei preset') + (USER_PRESETS.length ? `<span class="cnt">${USER_PRESETS.length}</span>` : ''));
  fly(mine, sb => {
    if (!USER_PRESETS.length) sb.append(el('div', 'mempty', T('No presets saved yet', 'Nessun preset salvato')));
    USER_PRESETS.forEach((u, i) => {
      const r = item(esc(u.name), u.name === cur ? 'cur' : '', () => { closeMenus(); loadPreset(u); });
      const x = el('em', 'del', '×'); x.title = T('Delete this preset', 'Elimina questo preset');
      x.onclick = e => {  // secondo clic per confermare (i dialoghi del browser non sempre esistono dentro la DAW)
        e.stopPropagation();
        if (!x.classList.contains('ask')) { x.classList.add('ask'); x.textContent = T('Delete?', 'Elimina?'); return; }
        USER_PRESETS.splice(i, 1); saveUserPresets(); presetMenu();
      };
      r.append(x); sb.append(r);
    });
  });
  m.append(mine);
  const sv = el('div', 'msave');
  sv.innerHTML = `<input maxlength="40" placeholder="${T('Name of the new preset', 'Nome del nuovo preset')}"><button>${T('Save', 'Salva')}</button>`;
  const inp = sv.querySelector('input');
  inp.value = UI.preset !== 'Init' && USER_PRESETS.some(u => u.name === UI.preset) ? UI.preset : '';
  const doSave = () => {
    const n = inp.value.trim(); if (!n) { inp.focus(); return; }
    if (n === 'Init' || allPresets().some(p => !p.user && p.name === n)) { inp.value = ''; inp.placeholder = T('Name used by a factory preset', 'Nome usato da un preset di fabbrica'); inp.focus(); return; }
    const k = USER_PRESETS.findIndex(x => x.name === n);
    const btn = sv.querySelector('button');
    if (k >= 0 && btn.dataset.ask !== n) { btn.dataset.ask = n; btn.textContent = T('Replace?', 'Sostituisci?'); return; }
    const pr = { name: n, values: snapshot().values };
    if (k >= 0) USER_PRESETS[k] = pr; else USER_PRESETS.push(pr);
    USER_PRESETS.sort((a, b) => a.name.localeCompare(b.name));
    saveUserPresets(); UI.preset = n; showPresetName(); saveUi(); closeMenus();
  };
  sv.querySelector('button').onclick = e => { e.stopPropagation(); doSave(); };
  inp.oninput = () => { const b = sv.querySelector('button'); delete b.dataset.ask; b.textContent = T('Save', 'Salva'); };
  inp.onkeydown = e => { e.stopPropagation(); if (e.key === 'Enter') doSave(); if (e.key === 'Escape') closeMenus(); };
  sv.onclick = e => e.stopPropagation();
  m.append(sv);
  const r = document.getElementById('presetName').getBoundingClientRect();
  placeAt(m, r.left, r.bottom + 6);
}
document.addEventListener('pointerdown', e => { if (!(e.target.closest && e.target.closest('.menu,.sub,#presetName,#ioBtn'))) closeMenus(); });
function snapshot() { const s = {}; for (const k in P) if (!LIVE.includes(k)) s[k] = V[k]; return { values: s, preset: UI.preset }; }
function selectSlot(i) {
  if (i === UI.slot) return;
  UI.slots[UI.slot] = snapshot();  // la memoria attuale si salva da sola
  UI.slot = i;
  const s = UI.slots[i];
  if (s) { applyValues(s.values); UI.preset = s.preset || 'Init'; showPresetName(); }
  refreshSlots(); saveUi();
}
function refreshSlots() { document.querySelectorAll('.mbtn').forEach((b, i) => b.classList.toggle('on', i === UI.slot)); }

// ---------------------------------------------------------------- aiuto e valore durante il trascinamento
const tipEl = document.getElementById('tip');
function tip(e, id) {
  if (!e) { tipEl.classList.remove('show'); return; }
  tipEl.textContent = fmt(id, V[id]);
  tipEl.style.left = e.clientX + 16 + 'px'; tipEl.style.top = e.clientY - 10 + 'px';
  tipEl.classList.add('show');
}
function showHelp(id) { setHelp(id ? help(id) : ' '); }
// il testo d'aiuto sta sempre intero: una riga se basta, altrimenti due, e solo se non bastano carattere piu' piccolo
function setHelp(text) {
  const h = document.getElementById('help');
  h.textContent = text;
  h.classList.remove('two'); h.style.fontSize = '';
  if (h.scrollWidth <= h.clientWidth + 1) return;
  h.classList.add('two');
  for (let fs = 10.5; fs >= 8; fs -= 0.5) { h.style.fontSize = fs + 'px'; if (h.scrollHeight <= h.clientHeight + 1) return; }
}

// ---------------------------------------------------------------- misure
const METERS = { inPeakDb: -90, outPeakDb: -90, outRmsDb: -90, latency: 16096, humHz: 0, humDb: -240, noiseDb: -240, residualDb: -240,
  levelDb: 0, peakDb: 0, pauseDb: 0, loudLufs: -240, voiceHz: 0, cutHz: 0, lowsDb: 0, highsDb: 0, bandHz: 0,
  mod: new Array(14).fill(0), events: new Array(14).fill(0), learning: false, profile: false, overload: false, locked: false };
const WORK = MODS.map(() => 0);
function showMeters() {
  const now = performance.now();
  const dbs = [METERS.inPeakDb, METERS.outPeakDb, METERS.residualDb];
  document.querySelectorAll('.lrow2').forEach((row, k) => {
    const L = LV[k], db = dbs[k];
    L.v = db > L.v ? db : L.v - 0.6;  // ricaduta di circa 36 dB/s
    if (db >= L.hold || now - L.t > 1500) { L.hold = db; L.t = now; }
    const hi = L.hold;
    row.querySelectorAll('i').forEach((s, i) => { s.classList.toggle('on', LV_DB(i) <= L.v); s.classList.toggle('hold', i > 0 && LV_DB(i) <= hi && LV_DB(i + 1) > hi && LV_DB(i) > L.v); });
    row.querySelector('em').textContent = hi < -89 ? '-inf' : (hi > 0 ? '+' : '') + hi.toFixed(1);
  });
  // luci della catena: restano accese 150 ms per farsi vedere
  document.querySelectorAll('#chain .mod i').forEach((i, k) => {
    const mi = MODS[k].i;
    if ((METERS.mod[mi] || 0) > (REPAIR_MODS.includes(mi) ? 0 : 0.5)) WORK[k] = now;
    i.classList.toggle('work', V[MODS[k].on] > 0.5 && V.active > 0.5 && now - WORK[k] < 150);
  });
  const ev = METERS.events, setR = (id, h) => { const e = document.getElementById(id); if (e) e.innerHTML = h; };
  setR('rdClip', `<b>${ev[0]}</b> ${T('samples rebuilt', 'campioni ricostruiti')}`);
  setR('rdClick', `<b>${ev[1]}</b> ${T('clicks', 'click')}`);
  setR('rdCrack', `<b>${ev[2]}</b> ${T('grains', 'grani')}`);
  setR('rdMouth', `<b>${ev[9] || 0}</b> ${T('mouth clicks', 'schiocchi')}`);
  const sg = d => (d > 0.05 ? '+' : '') + d.toFixed(1);
  setR('rdTone', V.toneOn > 0.5 ? (METERS.voiceHz > 0 ? `${T('voice', 'voce')} <b>${METERS.voiceHz.toFixed(0)} Hz</b> · ` : '') +
    (V.toneCut < 1.5 && METERS.cutHz > 0 ? `${T('low cut', 'low cut')} <b>${METERS.cutHz.toFixed(0)} Hz</b>` : T('low cut off', 'low cut spento')) +
    `<br>${T('lows', 'basse')} <b>${sg(METERS.lowsDb)} dB</b> · ${T('highs', 'alte')} <b>${sg(METERS.highsDb)} dB</b>` +
    (METERS.bandHz > 0 ? `<br>${T('highs cut at', 'alte tagliate a')} <b>${(METERS.bandHz / 1000).toFixed(1)} kHz</b>: ${T('rebuilt', 'ricostruite')}` : '') : T('off', 'spento'));
  setR('rdLevel', V.levelOn > 0.5 ? `${T('gain', 'guadagno')} <b>${sg(METERS.levelDb)} dB</b><br>${T('peaks', 'picchi')} <b>${sg(-METERS.peakDb)} dB</b><br>${T('voice', 'voce')} <b>${METERS.loudLufs > -100 ? METERS.loudLufs.toFixed(1) : '—'} LUFS</b>` : T('off', 'spento'));
  setR('rdPause', V.pauseOn > 0.5 ? `<b>${ev[12] || 0}</b> ${T('pauses', 'pause')} · ${T('now', 'ora')} <b>${METERS.pauseDb < -79 ? '-inf' : sg(METERS.pauseDb)} dB</b>` : T('off', 'spento'));
  setR('rdHum', V.humOn > 0.5 && METERS.humHz > 30 ? `${T('locked at', 'agganciato a')}<br><b>${METERS.humHz.toFixed(3)} Hz</b><br>${T('hum level', 'livello')} <b>${METERS.humDb > -150 ? METERS.humDb.toFixed(0) : '—'}</b> dBFS` : T('off', 'spento'));
  setR('rdWind', V.windOn > 0.5 ? `${T('wind', 'vento')} <b>-${(METERS.mod[13] || 0).toFixed(1)} dB</b>` : T('off', 'spento'));
  setR('rdNoise', V.noiseOn > 0.5 ? `${T('noise floor', 'rumore di fondo')} <b>${METERS.noiseDb > -150 ? METERS.noiseDb.toFixed(1) : '—'}</b> dBFS` : T('off', 'spento'));
  setR('rdLat', `${T('latency', 'latenza')} <b>${(METERS.latency / (SC.sr || 48000) * 1000).toFixed(0)} ms</b>`);
  const lb = document.getElementById('learnBtn');
  if (lb) { lb.classList.toggle('on', !!METERS.learning); lb.lastChild.textContent = METERS.learning ? 'STOP' : 'LEARN'; }
  if (AS.state === 'listening') showAssist();
}

let last = performance.now();
function frame(t) {
  requestAnimationFrame(frame);  // prima di tutto: il ciclo continua anche se una vista da' errore
  const dt = Math.min(0.1, Math.max(0, (t - last) / 1000)); last = t;
  if (!H.plugin) demoTick(dt);
  showMeters(); drawSpec(dt); pushGain(dt); drawGain();
  if (UI.scope) scDraw();
}

// ---------------------------------------------------------------- eventi del plugin
H.onEvent(ev => {
  if (!ev || !ev.type) return;
  if (ev.type === 'params') { for (const k in ev.values) if (P[k]) setParam(k, ev.values[k], false); }
  else if (ev.type === 'meters') {
    const wasLearning = METERS.learning;
    Object.assign(METERS, ev.m);
    if (wasLearning && !METERS.learning) drawProfile();
  } else if (ev.type === 'audio') scopePush(ev.il, ev.ir, ev.ol, ev.or, ev.sr);
  else if (ev.type === 'assist') onAssist(ev);
  else if (ev.type === 'profile') {
    const was = PROF.valid;
    PROF.valid = !!ev.valid; PROF.curve = ev.curve || [];
    // profilo appena imparato con LEARN: lo si usa subito
    if (PROF.valid && !was && LEARN_ASKED && V.noiseMode < 0.5) userSet('noiseMode', 1);
    LEARN_ASKED = false;
    drawProfile();
  } else if (ev.type === 'ui' && ev.data) {
    Object.assign(UI, ev.data);
    UI.preset = UI.preset || 'Init'; showPresetName();
    refreshSlots(); showPage(); showView(); showAssist(); applyScopeUi();
  } else if (ev.type === 'layout') { Object.assign(IO, ev); showIo(); }
});
let LEARN_ASKED = false;
document.addEventListener('click', e => { if (e.target.closest && e.target.closest('#learnBtn') && !METERS.learning) LEARN_ASKED = true; }, true);

// ---------------------------------------------------------------- formato e ordine dei canali (protocollo multicanale)
const IO = { key: 'stereo', channels: 2, inOrder: 'smpte', outOrder: 'smpte',
  orders: [{ key: 'smpte', name: 'SMPTE / ITU' }, { key: 'film', name: 'Film / Pro Tools' }, { key: 'dts', name: 'DTS' }, { key: 'aac', name: 'AAC / MPEG' }] };
const ORDER_SEQ = {
  smpte: ['L R C LFE Ls Rs', 'L R C LFE Ls Rs Lrs Rrs'], film: ['L C R Ls Rs LFE', 'L C R Ls Rs Lrs Rrs LFE'],
  dts: ['L R Ls Rs C LFE', 'L R Ls Rs C LFE Lrs Rrs'], aac: ['C L R Ls Rs LFE', 'C L R Ls Rs Lrs Rrs LFE'] };
const ORDER_SHORT = { smpte: 'SMPTE', film: 'FILM', dts: 'DTS', aac: 'AAC' };
function showIo() {
  const multi = [6, 8, 12].includes(IO.channels);
  document.getElementById('ver').textContent = 'RESTAURO ' + String(typeof VERSION === 'string' ? VERSION : '1.0').replace(/\.0$/, '') + ' · ' + String(IO.key || '').toUpperCase();
  const b = document.getElementById('ioBtn');
  b.textContent = multi ? `IN ${ORDER_SHORT[IO.inOrder] || 'SMPTE'} · OUT ${ORDER_SHORT[IO.outOrder] || 'SMPTE'}` : 'I/O ' + (IO.channels === 1 ? 'MONO' : IO.channels === 2 ? 'STEREO' : IO.channels + ' CH');
  b.classList.toggle('on', multi && (IO.inOrder !== 'smpte' || IO.outOrder !== 'smpte'));
  b.title = T('Multichannel format: channel order at the input and at the output (5.1, 7.1, 7.1.4)', 'Formato multicanale: ordine dei canali in ingresso e in uscita (5.1, 7.1, 7.1.4)');
}
function ioMenu(e) {
  closeMenus();
  const m = el('div', 'menu io');
  const multi = [6, 8, 12].includes(IO.channels);
  m.append(el('div', 'mh', T('Channels: ', 'Canali: ') + IO.channels + ' · ' + String(IO.key).toUpperCase()));
  if (!multi) m.append(el('div', 'mempty', T('The channel order matters with 5.1, 7.1 and 7.1.4 tracks. Mono, stereo and quad need no choice.',
    'L\'ordine dei canali conta con tracce 5.1, 7.1 e 7.1.4. Mono, stereo e quad non richiedono scelte.')));
  const seq = k => ORDER_SEQ[k][IO.channels === 6 ? 0 : 1] + (IO.channels === 12 ? ' Ltf Rtf Ltr Rtr' : '');
  const cols = el('div', 'iocols'); m.append(cols);
  for (const [side, label] of [['inOrder', T('INPUT order', 'Ordine INGRESSO')], ['outOrder', T('OUTPUT order', 'Ordine USCITA')]]) {
    const c = el('div', 'iocol'); cols.append(c);
    c.append(el('div', 'mh', label));
    for (const o of IO.orders) {
      const it = el('div', 'mi' + (IO[side] === o.key ? ' cur' : '') + (multi ? '' : ' dis'), `${IO[side] === o.key ? '● ' : ''}${o.name}<small>${multi ? seq(o.key) : ''}</small>`);
      if (multi) it.onclick = () => { IO[side] = o.key; showIo(); send({ type: 'order', in: IO.inOrder, out: IO.outOrder }); closeMenus(); };
      c.append(it);
    }
  }
  const r = e.currentTarget.getBoundingClientRect();
  placeAt(m, r.left, r.top - 8);
  m.style.top = Math.max(6, r.top - m.offsetHeight - 6) + 'px';
}
document.getElementById('ioBtn').onclick = ioMenu;

// ---------------------------------------------------------------- scala: il rack sta sempre intero nella finestra
function fit() {
  const st = document.getElementById('stage');
  const s = Math.min(st.clientWidth / 1240, st.clientHeight / (UI.scope ? 884 : 640));
  document.getElementById('rack').style.transform = `translate(-50%, -50%) scale(${s})`;
  drawProfile();
}
window.addEventListener('resize', fit);
if (window.ResizeObserver) new ResizeObserver(fit).observe(document.getElementById('stage'));
// niente scorciatoie da tastiera: nelle DAW lo spazio e' play/stop

// ---------------------------------------------------------------- unita' SCOPE (si chiude per un pannello piu' piccolo)
let SCOPE = null;
function applyScopeUi() {
  if (!SCOPE) return;
  document.getElementById('rack').classList.toggle('noscope', !UI.scope);
  document.getElementById('scopeBtn').classList.toggle('on', !!UI.scope);
  SCOPE.setView(UI.scopeView || 'spectro'); SCOPE.setSrc(UI.scopeSrc || 'out');
  fit();
}
function buildScope() {
  SCOPE = scBuild();
  document.getElementById('scopeBtn').onclick = () => { UI.scope = !UI.scope; applyScopeUi(); saveUi(); };
  hov(document.getElementById('scopeSel'), 'scopeView'); hov(document.getElementById('scopeSrc'), 'scopeSrc');
  applyScopeUi();
}

function applyLang() {
  document.querySelectorAll('.mbtn').forEach((b, i) => b.title = T('Memory ', 'Memoria ') + 'ABCD'[i] + T(': saved automatically when you switch', ': si salva da sola quando passi a un\'altra'));
  document.getElementById('scopeBtn').title = T('Show or hide the RESTAURO SCOPE unit: stereo, waveform, spectrogram, sonogram', 'Mostra o nasconde l\'unità RESTAURO SCOPE: stereo, forma d\'onda, spettrogramma, sonogramma');
  document.getElementById('presetName').title = T('Presets: click for the menu, save your own', 'Preset: clic per il menu, salva i tuoi');
  document.getElementById('lblIntent').textContent = T('WHAT IS IT FOR', 'A COSA SERVE');
  document.getElementById('lblStrength').textContent = T('HOW MUCH', 'QUANTO');
  const lb = document.getElementById('langBtn');
  lb.innerHTML = `<b class="${IT ? '' : 'on'}">EN</b> <b class="${IT ? 'on' : ''}">IT</b>`;
  lb.title = T('Language of help and menus', 'Lingua di aiuto e menu');
  document.getElementById('specBtn').title = T('Capture the track and repair it on its spectrum', 'Cattura la traccia e restaurala sul suo spettro');
  document.documentElement.lang = IT ? 'it' : 'en';
  pageTexts(); closeMenus(); showHelp(null); showIo(); showAssist(); drawReport(); drawProfile();
}
async function loadLang() { const l = await store('lang'); IT = l === 'it' || (l !== 'en' && /^it/i.test(navigator.language || '')); applyLang(); }
// la traccia registrata e aperta nell'editor con lo spettro (editor/ui, dentro il plugin)
document.getElementById('specBtn').onclick = () => { if (window.restauro) location.href = 'editor/index.html'; };
document.getElementById('langBtn').onclick = () => { IT = !IT; storeSet('lang', IT ? 'it' : 'en'); applyLang(); };

// ---------------------------------------------------------------- prova nel browser (senza plugin): audio rovinato finto e assistente finto
const DEMO = { t: 0, seed: 7, hp: 0, click: 0, assist: null, learn: 0, learnT: 0 };
function demoRnd() { DEMO.seed = (DEMO.seed * 16807) % 2147483647; return DEMO.seed / 1073741823.5 - 1; }
function demoAudio(dt) {
  const sr = 48000, n = Math.max(0, Math.round(sr * dt)), il = new Float32Array(n), ol = new Float32Array(n);
  const on = id => V.active > 0.5 && V[id] > 0.5;
  const nk = on('noiseOn') ? Math.pow(10, -V.noiseRed / 20) : 1, hk = on('humOn') ? 1 - V.humAmount / 100 * 0.97 : 1;
  for (let i = 0; i < n; i++) {
    const t = DEMO.t; DEMO.t += 1 / sr;
    const ph = t % 0.42, syl = ph < 0.3 ? Math.pow(Math.sin(Math.PI * ph / 0.3), 0.6) : 0;
    let v = 0; for (let h = 1; h <= 10; h++) v += Math.sin(2 * Math.PI * (140 + 20 * Math.sin(t)) * h * t + h) * 0.07 / h;
    v *= syl;
    const w = demoRnd(); DEMO.hp = 0.6 * DEMO.hp + w; const hiss = (w - 0.3 * DEMO.hp) * 0.006;
    let hum = 0; for (let h = 1; h <= 5; h++) hum += Math.sin(2 * Math.PI * 50.02 * h * t) * 0.004 / h;
    let ck = 0;
    if (DEMO.click > 0) { ck = demoRnd() * 0.25 * DEMO.click / 24; DEMO.click--; } else if (demoRnd() > 0.99985) DEMO.click = 24;
    il[i] = v + hiss + hum + ck;
    ol[i] = v + hiss * nk + hum * hk + (on('clickOn') ? 0 : ck);
  }
  const out = V.delta > 0.5 ? ol.map((x, i) => il[i] - x) : ol;
  const g = Math.pow(10, V.output / 20), mx = V.mix / 100;
  for (let i = 0; i < n; i++) out[i] = (out[i] * mx + il[i] * (1 - mx)) * g;
  return [il, il, out, out, sr, { nk, hk }];
}
function demoTick(dt) {
  const [il, ir, ol, or, sr] = demoAudio(dt);
  scopePush(il, ir, ol, or, sr);
  let pi = 0, po = 0, pr = 0;
  for (let i = 0; i < il.length; i++) { pi = Math.max(pi, Math.abs(il[i])); po = Math.max(po, Math.abs(ol[i])); pr = Math.max(pr, Math.abs(il[i] - ol[i])); }
  const db = x => x > 1e-6 ? 20 * Math.log10(x) : -120;
  Object.assign(METERS, { inPeakDb: db(pi), outPeakDb: db(po), residualDb: V.active > 0.5 ? db(pr) : -240, humHz: V.humOn > 0.5 ? 50.02 + 0.01 * Math.sin(DEMO.t / 3) : 0, humDb: -51,
    noiseDb: -52.3, latency: 16096 });
  METERS.mod = new Array(14).fill(0);
  MODS.forEach(m => { METERS.mod[m.i] = V[m.on] > 0.5 ? (m.k === 'noise' ? V.noiseRed * 0.6 : m.k === 'hum' ? 12 : m.k === 'click' && DEMO.click > 0 ? 24 : m.k === 'level' ? 3 : 0) : 0; });
  const ph = DEMO.t % 0.42, talk = DEMO.t % 6 < 4.2;
  Object.assign(METERS, { levelDb: V.levelOn > 0.5 ? (talk ? 4 * Math.sin(DEMO.t * 1.3) * V.levelStrength / 100 : 0) : 0, peakDb: V.levelOn > 0.5 && ph < 0.05 ? -2 : 0,
    pauseDb: V.pauseOn > 0.5 && !talk ? V.pauseDepth : 0, loudLufs: -23.4, voiceHz: 142, cutHz: V.toneCut < 0.5 ? 99 : V.toneCutFreq, lowsDb: V.toneOn > 0.5 ? 1.2 : 0,
    highsDb: V.toneOn > 0.5 ? 2.4 : 0, bandHz: 0 });
  if (V.clickOn > 0.5 && DEMO.click === 23) METERS.events[1]++;
  // LEARN finto: 3 secondi
  if (DEMO.learn) { DEMO.learnT += dt; if (DEMO.learnT > 3) DEMO_IN({ type: 'learn', on: false }); }
  // assistente finto: ascolto veloce, poi analisi
  const a = DEMO.assist;
  if (a) {
    if (a.state === 'listening') { a.seconds += dt * 4; if (a.seconds >= 20) { a.state = 'analyzing'; a.progress = 0; } }
    else if (a.state === 'analyzing') { a.progress += dt / 1.6; if (a.progress >= 1) { a.state = 'ready'; a.report = demoReport(); } }
    H._emit({ type: 'assist', state: a.state, progress: Math.min(1, a.progress || 0), seconds: a.seconds || 0, max: 20, intent: UI.intent, strength: UI.strength, report: a.report, error: a.error });
    if (a.state !== 'listening' && a.state !== 'analyzing') DEMO.assist = null;
  }
}
function demoReport() {
  const p = {}; for (const k in P) p[k] = P[k].def;
  Object.assign(p, { noiseOn: 1, noiseRed: 14 + 4 * (UI.strength - 1), noiseThresh: 0, humOn: 1, humFreq: 50, humHarm: 6, clickOn: 1, clickSens: 50, plosOn: 1, plosRange: 8,
    mouthOn: 1, toneOn: 1, toneLows: 55, toneHighs: 55, levelOn: 1, levelStrength: 55, pauseOn: 1, pauseDepth: -15, pauseMin: 0.3 });
  return { ok: true, intent: UI.intent === 'auto' ? 'dialogue' : UI.intent, seconds: 20, neural: true,
    classes: [['Speech', 0.71], ['Narration, monologue', 0.12], ['Hum', 0.06], ['Inside, small room', 0.04], ['Static', 0.02]],
    speech: 0.71, singing: 0, music: 0.03, signalDb: -18.2, noiseDb: -52.3, snrDb: 34.1, rt60: 0.31, humHz: 50.02, humDb: -51, clipPct: 0, clicksPerSec: 0.6,
    cracklesPerSec: 2, plosPerMin: 9, breathPerMin: 2, essDb: 6.1, mouthPerSec: 1.2, lowsDb: 3.5, highsDb: 4.1, bandHz: 0, voiceHz: 142, spreadDb: 11, gapPct: 22, tried: 9, lossDb: 0.31, profile: false, params: p,
    findings: [{ m: 'noise', s: 0.55, v: 34.1, on: true }, { m: 'hum', s: 0.7, v: 50.02, on: true }, { m: 'click', s: 0.35, v: 0.6, on: true },
      { m: 'plosive', s: 0.3, v: 9, on: true }, { m: 'ess', s: 0.15, v: 6.1, on: false }, { m: 'reverb', s: 0.1, v: 0.31, on: false },
      { m: 'mouth', s: 0.4, v: 1.2, on: true }, { m: 'tone', s: 0.45, v: 4.1, on: true }, { m: 'level', s: 0.66, v: 11, on: true }, { m: 'pause', s: 0.4, v: 22, on: true }] };
}
function DEMO_IN(m) {
  if (!m || H.plugin) return;
  if (m.type === 'assist') {
    if (m.cmd === 'listen') DEMO.assist = { state: 'listening', seconds: 0 };
    else if (m.cmd === 'analyze' && DEMO.assist && DEMO.assist.state === 'listening') { if (DEMO.assist.seconds < 2) DEMO.assist = { state: 'error', error: 'short' }; else { DEMO.assist.state = 'analyzing'; DEMO.assist.progress = 0; } }
    else if (m.cmd === 'cancel') DEMO.assist = { state: 'idle' };
    else if (m.cmd === 'apply' && AS.report) setTimeout(() => H._emit({ type: 'params', values: AS.report.params }), 30);
  } else if (m.type === 'learn') {
    if (m.on) { DEMO.learn = 1; DEMO.learnT = 0; METERS.learning = true; }
    else if (DEMO.learn) {
      DEMO.learn = 0; METERS.learning = false;
      const c = []; for (let i = 0; i < 160; i++) { const f = 20 * Math.pow(1200, i / 160); c.push(-56 - 6 * Math.log10(f / 1000 + 0.2) + (Math.abs(f - 50) < 6 || Math.abs(f - 100) < 8 ? 14 : 0)); }
      setTimeout(() => H._emit({ type: 'profile', valid: true, curve: c }), 30);
    }
  } else if (m.type === 'profile' && m.cmd === 'clear') setTimeout(() => H._emit({ type: 'profile', valid: false, curve: [] }), 30);
}

build();
buildScope();
applyLang();
loadLang();
pageLeds();
fit();
loadUserPresets();
requestAnimationFrame(frame);
