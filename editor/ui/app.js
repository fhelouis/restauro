// FCP RESTAURO · EDITOR - interfaccia: sonogramma con le selezioni, schede piccole dei moduli, cronologia, assistente.
// L'audio e i calcoli stanno in restaurod (vedi tools/restaurod.cpp); qui solo disegno e comandi.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
'use strict';
const API = window.restauro || null;
// impostazioni comuni a tutti i file aperti: strumento, scala, colori (la stessa taratura per poterli confrontare)
const G = { tool: 'rect', scale: 1, fmin: 20, floor: -100, top: -15, ranged: false, map: 'patina', wave: 0, chMode: 'all', brush: 16, loop: false, drag: null, compare: 0 };
const DOCS = new Map();  // id -> stato del file
let ST = null;           // file in primo piano
function newState(id) {
  const d = { id, file: null, fs: 48000, ch: 2, dur: 0, t0: 0, t1: 1, sel: null, cursor: 0, playing: false, playT: 0, hist: { pos: 0, steps: [] },
    profile: false, ambience: false, busy: false, busyText: '', preview: null, loopRange: null, savedPos: 0, view: null, over: null, viewId: 0, overId: 0, overN: 0, viewTimer: 0 };
  for (const k of Object.keys(G)) Object.defineProperty(d, k, { get: () => G[k], set: v => { G[k] = v; }, enumerable: false });
  return d;
}
const isCur = d => d === ST;
const PLUGIN = !!(API && API.plugin);  // dentro la DAW: un solo file, quello registrato dalla traccia

// ---------------------------------------------------------------- colori dello spettro
// Regola: piu' forte = sempre piu' chiaro. La luminosita' percepita (L di OKLab) cresce in linea retta coi dB, la tinta
// cambia soltanto il colore: due livelli diversi non si confondono e nessuna fascia sembra piu' forte di quel che e'.
const MAPS = {  // [posizione, croma, tinta in gradi]
  patina: { name: 'PATINA', s: [[0, .012, 210], [.22, .05, 200], [.46, .098, 183], [.62, .10, 62], [.8, .125, 58], [1, .03, 90]] },
  ember: { name: 'EMBER', s: [[0, .02, 265], [.2, .11, 268], [.42, .15, 315], [.62, .17, 35], [.82, .15, 75], [1, .035, 100]] },
  grey: { name: 'GREY', s: [[0, 0, 0], [1, 0, 0]] }
};
function oklab(L, a, b) {
  const l = (L + .3963377774 * a + .2158037573 * b) ** 3, m = (L - .1055613458 * a - .0638541728 * b) ** 3, n = (L - .0894841775 * a - 1.291485548 * b) ** 3;
  return [4.0767416621 * l - 3.3077115913 * m + .2309699292 * n, -1.2684380046 * l + 2.6097574011 * m - .3413193965 * n, -.0041960863 * l - .7034186147 * m + 1.707614701 * n];
}
const gam = x => 255 * (x <= .0031308 ? 12.92 * x : 1.055 * Math.pow(x, 1 / 2.4) - .055);
function mapColor(u, key = G.map) {
  const st = MAPS[key].s; let i = 0; while (i < st.length - 2 && u > st[i + 1][0]) i++;
  const A = st[i], Z = st[i + 1], f = clamp((u - A[0]) / (Z[0] - A[0]), 0, 1), r = Math.PI / 180, L = .13 + .84 * u;
  const a = A[1] * Math.cos(A[2] * r) * (1 - f) + Z[1] * Math.cos(Z[2] * r) * f, b = A[1] * Math.sin(A[2] * r) * (1 - f) + Z[1] * Math.sin(Z[2] * r) * f;
  let k = 1, c = oklab(L, a, b);  // fuori dallo schermo: si toglie colore, mai luminosita'
  while (k > 0 && c.some(x => x < -.0005 || x > 1.0005)) { k -= .04; c = oklab(L, a * Math.max(k, 0), b * Math.max(k, 0)); }
  return c.map(x => gam(clamp(x, 0, 1)));
}
const LUT = new Uint8ClampedArray(256 * 4);
const dbOf = b => b / 255 * 130 - 130;  // il servizio manda 0..255 = -130..0 dB (0 dB = sinusoide a fondo scala)
function buildLut() {
  for (let b = 0; b < 256; b++) { const c = mapColor(clamp((dbOf(b) - G.floor) / (G.top - G.floor), 0, 1)); LUT.set([c[0], c[1], c[2], 255], b * 4); }
}
function setRange(floor, top) {
  G.floor = clamp(Math.round(floor), -130, -40); G.top = clamp(Math.round(top), G.floor + 20, 0);
  $('#floor').value = G.floor; $('#topdb').value = G.top; $('#bMap').textContent = MAPS[G.map].name; buildLut();
  for (const d of DOCS.values()) paintSpec(d);
  draw();
  if (PLUGIN && G.ranged) { clearTimeout(setRange.t); setRange.t = setTimeout(settings, 600); }
}
// AUTO: il nero appena sotto il fondo del file, il chiaro sui suoni piu' forti
function autoRange(d = ST) {
  if (!d || !d.view) return;
  const h = new Float64Array(256); let n = 0; for (const v of d.view.spec) if (v > 2) { h[v]++; n++; }  // il silenzio digitale non conta: se no schiarisce tutto il resto
  if (!n) return;
  const pct = q => { let a = 0; for (let i = 0; i < 256; i++) { a += h[i]; if (a >= n * q) return dbOf(i); } return 0; };
  const top = pct(.9985) + 3; setRange(Math.max(pct(.04) - 4, top - 95), top); G.ranged = true;
}

// ---------------------------------------------------------------- servizio
function send(cmd, d = ST) { if (!d) return Promise.resolve(false); return API ? API.send(cmd, d.id) : DEMO.send(cmd, d); }
function onEvent(ev, id) {
  if (CHAINS.batch.has(id)) { CHAINS.batchEvent(ev, CHAINS.batch.get(id)); return; }  // file nascosti di MANY FILES
  const d = id == null ? ST : DOCS.get(id), waiting = d && d.wait;
  if (waiting) setTimeout(() => CHAINS.settle(d, ev));  // prima si aggiorna la finestra, poi parte il passo dopo
  switch (ev.type) {
    case 'hello': { const first = !Object.keys(PARAMS).length; for (const p of ev.params || []) PARAMS[p.id] = p; if (first) buildModList(); return; }
    case 'menu': onMenu(ev); return;
    case 'account': if (ev.valid === false) emailGate('The server did not accept your email: please enter it again.'); return;
    case 'supporter': if (ev.sup) onSupporter(ev.sup); return;
    case 'host': onHost(ev); return;
  }
  if (!d) return;
  const cur = isCur(d);
  switch (ev.type) {
    case 'loaded': onLoaded(ev, d); break;
    case 'view': onView(ev, d); break;
    case 'history': onHistory(ev, d); break;
    case 'pos':
      d.playing = ev.playing; d.playT = ev.t;
      if (!cur) { draw(); break; }
      if (ev.playing && ev.t > d.t1 && !G.drag) { const w = d.t1 - d.t0; setView(ev.t - w * 0.05, ev.t + w * 0.95); }
      $('#mL').style.width = clamp(lin2bar(ev.pl), 0, 1) * 100 + '%'; $('#mR').style.width = clamp(lin2bar(ev.pr), 0, 1) * 100 + '%';
      if (!ev.playing) {
        if (G.loop && d.loopRange && !d.preview) { play(d.loopRange[0], d.loopRange[1]); return; }
        d.preview = null; for (const c of CARDS.values()) c.setPreview(false);
      }
      transport(); draw();
      break;
    case 'busy': d.busy = ev.on; if (!ev.on) { if (!d.chain) d.busyText = ''; if (!waiting) d.nextStep = null; } d.prog = null; showBusy(); buildTabs(); break;
    case 'progress': d.prog = ev.value; if (cur) showBusy(); break;
    case 'learned':
      if (ev.what === 'eq') { vals('eqmatch').ref = ev.ref; toast('Sound learned: now select what has to sound like this, here or in another file'); }
      else if (ev.what === 'ambience') { d.ambience = true; if (cur) toast('Room tone learned: select a hole and press RENDER'); }
      else { d.profile = true; if (cur) toast('Noise learned: Noise now knows the noise of this recording'); }
      for (const c of CARDS.values()) { c.refresh(); c.paint(); }
      break;
    case 'sources': SOURCES = ev.list.map((x, i) => ({ id: x.id, name: `RESTAURO #${i + 1} · ${Math.round(x.seconds)} s${x.start >= 0 ? ' from ' + fmtT(x.start).split('.')[0] : ''}` })); for (const c of CARDS.values()) c.refresh(); break;
    case 'assist': onAssist(ev, d); break;
    case 'similar': onSimilar(ev, d); break;
    case 'saved': d.savedPos = d.hist.pos; dirty(); buildTabs(); toast('Exported: ' + ev.path.split(/[\\/]/).pop(), ev.path); break;
    case 'error': if (waiting) { d.busy = false; showBusy(); break; } d.nextStep = null; d.busy = false; showBusy(); if (ev.message === 'cancelled') { toast('Stopped'); d.preview = null; for (const c of CARDS.values()) c.setPreview(false); break; } toast((DOCS.size > 1 ? nameOf(d) + ': ' : '') + tr(ev.message), null, true); if (!d.file && DOCS.size > 1 && ev.cmd === 'open') closeDoc(d.id); break;
    case 'service': if (!ev.ok) toast('Audio service: ' + ev.error, null, true); break;
  }
}
const lin2bar = x => x > 1e-5 ? 1 + 20 * Math.log10(x) / 60 : 0;
function onMenu(ev) {
  ({ open: openFile, export: exportFile, undo: () => send({ cmd: 'undo' }), redo: () => send({ cmd: 'redo' }), selectAll: () => setSel(null),
    openPath: () => load(ev.path), newTab: openFile, closeTab: () => ST && closeDoc(ST.id), compare: () => toggleCompare(), switchAB }[ev.cmd] || (() => {}))();
}

// ---------------------------------------------------------------- file
const nameOf = d => d.file ? d.file.split(/[\\/]/).pop() : 'Empty';
async function openFile() { const p = API ? await API.open() : ['Interview take ' + (DOCS.size + 1) + '.wav']; if (p) for (const f of [].concat(p)) await load(f); }
// ogni file ha il suo stato e il suo servizio: si lavora su uno mentre un altro elabora
async function newDoc() { const id = API ? await API.newDoc() : DOCS.size + 1 + Math.random(); const d = newState(id); DOCS.set(id, d); send({ cmd: 'hello' }, d); return d; }
async function load(p) {
  let d = ST && !ST.file ? ST : await newDoc();
  if (!ST) ST = d;
  d.file = d.file || ''; toast('Opening…');
  return send({ cmd: 'open', path: p }, d);
}
function onLoaded(ev, d) {
  const was = rangeKey(d);
  stopOthers(d);
  Object.assign(d, { file: ev.path, fs: ev.fs, ch: ev.channels, dur: ev.seconds, t0: 0, t1: ev.seconds, sel: null, cursor: 0, playT: 0, playing: false, profile: false, ambience: false, bits: ev.bits, savedPos: 0 });
  if (PLUGIN && was && was !== rangeKey(d)) G.ranged = false;  // cattura nuova: colori da tarare di nuovo
  toast(''); activate(d); requestOverview(d);
  if ($('#autoClean').checked && !PLUGIN) runAssistant(true);
}
const fileInfo = d => `${(d.fs / 1000).toFixed(d.fs % 1000 ? 1 : 0)} kHz · ${d.ch === 1 ? 'mono' : d.ch === 2 ? 'stereo' : d.ch + ' ch'} · ${fmtT(d.dur)}`;
// file in primo piano; mentre suona, il nuovo continua dallo stesso punto: cosi' si confrontano a orecchio
function activate(d, keep) {
  const old = ST, playing = old && old !== d && old.playing && !old.preview, t = old ? old.playT : 0;
  if (old && old !== d && keep) { const w = old.t1 - old.t0, t0 = clamp(old.t0, 0, Math.max(0, d.dur - w)); d.t0 = t0; d.t1 = Math.min(d.dur, t0 + w); d.cursor = clamp(old.cursor, 0, d.dur); if (!d.playing) d.playT = d.cursor; }
  if (playing) { old.loopRange = null; send({ cmd: 'stop' }, old); old.playing = false; }
  ST = d; G.drag = null;
  if (G.compare === d.id) G.compare = old && old !== d ? old.id : 0;
  $('#app').classList.toggle('loaded', !!d.file);
  $('#fname').textContent = d.file ? nameOf(d) : 'No file';
  $('#stFile').textContent = d.file ? fileInfo(d) : '';
  $('#chSeg').style.display = d.ch >= 2 ? '' : 'none';
  if (playing) play(Math.min(t, d.dur), 0);
  buildTabs(); showHistory(); showBusy(); transport(); updateStatus(); AS.report = null;
  for (const c of CARDS.values()) { c.refresh(); c.target(); }
  requestView(0); draw();
}
function stopOthers(d) { for (const o of DOCS.values()) if (o !== d && o.playing) { o.loopRange = null; send({ cmd: 'stop' }, o); o.playing = false; } }
const unsaved = d => !!d.file && d.hist.pos !== d.savedPos;
function dirty() { if (API && API.setDirty) API.setDirty([...DOCS.values()].some(unsaved)); }
async function closeDoc(id) {
  const d = DOCS.get(id); if (!d) return;
  if (unsaved(d) && API && !(await API.confirm(`Close "${nameOf(d)}" without exporting the changes?`))) return;
  const ids = [...DOCS.keys()], next = ids[ids.indexOf(id) + 1] ?? ids[ids.indexOf(id) - 1];
  DOCS.delete(id); if (API) API.closeDoc(id);
  if (G.compare === id) G.compare = 0;
  if (ST === d) { ST = null; if (next != null) activate(DOCS.get(next)); else activate(await newDoc()); }
  buildTabs(); dirty(); draw();
}
function buildTabs() {
  cardOf('bleed')?.refresh();
  const box = $('#tabs'); if (!box) return; const files = [...DOCS.values()].filter(d => d.file);
  box.style.display = PLUGIN || !files.length ? 'none' : ''; box.innerHTML = '';
  for (const d of files) {
    const t = el('div', 'tab' + (d === ST ? ' cur' : '') + (d.id === G.compare ? ' cmp' : ''), `<i class="${d.busy ? 'busy' : unsaved(d) ? 'dirty' : ''}"></i><span>${esc(nameOf(d))}</span>${d !== ST ? '<button class="vs" title="Compare with the file in front: both spectra, same time, same colours">A/B</button>' : ''}<button class="x" title="Close">×</button>`);
    t.title = d.file;
    t.onclick = e => { if (e.target.className === 'x') closeDoc(d.id); else if (e.target.className === 'vs') toggleCompare(d.id); else if (d !== ST) activate(d, G.compare === d.id); };
    box.append(t);
  }
  const add = el('button', 'add', '+'); add.title = 'Open another file (⌘O)'; add.onclick = openFile; box.append(add);
  if (files.length > 1) { const c = el('button', 'cmpBtn' + (G.compare ? ' on' : ''), G.compare ? 'COMPARING · X SWITCHES' : 'COMPARE'); c.title = 'Two files one above the other. X switches between them while they play'; c.onclick = () => toggleCompare(); box.append(c); }
}
function toggleCompare(id) {
  const others = [...DOCS.values()].filter(d => d !== ST && d.file);
  if (id == null) G.compare = G.compare || !others.length ? 0 : others[0].id; else G.compare = G.compare === id ? 0 : id;
  if (!others.length) toast('Open a second file to compare');
  buildTabs(); $('#view').classList.toggle('split', !!G.compare); requestView(0); draw();
}
function switchAB() { const files = [...DOCS.values()].filter(d => d.file); if (files.length < 2) return; const o = DOCS.get(G.compare) || files[(files.indexOf(ST) + 1) % files.length]; activate(o, true); }
async function exportFile() {
  if (!ST || !ST.file) return;
  const base = ST.file.split(/[\\/]/).pop().replace(/\.[^.]+$/, '');
  const dir = ST.file.slice(0, ST.file.length - ST.file.split(/[\\/]/).pop().length);
  const p = API ? await API.save(dir + base + ' restored.wav') : null;
  if (p) send({ cmd: 'save', path: p });
}

// ---------------------------------------------------------------- viste
const cmpDoc = () => G.compare ? DOCS.get(G.compare) : null;
function setView(a, b) {
  const w = clamp(b - a, Math.max(0.02, 200 / ST.fs), Math.max(0.05, ST.dur));
  const t0 = clamp(a, 0, Math.max(0, ST.dur - w));
  ST.t0 = t0; ST.t1 = t0 + w;
  draw(); requestView(70);
}
function requestView(delay = 60) {
  clearTimeout(viewTimer);
  viewTimer = setTimeout(() => {
    for (const d of [ST, cmpDoc()]) {
      if (!d || !d.file) continue;
      const c = $(d === ST ? '#spec' : '#specB'), w = c.clientWidth, h = c.clientHeight;
      if (w < 10 || h < 10) continue;
      d.viewId++;
      send({ cmd: 'view', id: d.viewId, t0: ST.t0, t1: ST.t1, cols: Math.min(PLUGIN ? 1600 : 2400, Math.round(w * dpr())), rows: Math.min(PLUGIN ? 700 : 900, Math.round(h * dpr())),
        ch: G.chMode === 'all' || d.ch < 2 ? -1 : +G.chMode, scale: G.scale, fmin: G.fmin }, d);
    }
  }, delay);
}
let viewTimer = 0;
const OVER = 1e6;  // id delle panoramiche
function requestOverview(d = ST) {
  d.overId = OVER + (++d.overN);
  send({ cmd: 'view', id: d.overId, t0: 0, t1: d.dur, cols: Math.min(2400, Math.round($('#overview').clientWidth * dpr())), rows: 1, ch: -1, scale: 0 }, d);
}
const b64 = s => { const b = atob(s), u = new Uint8Array(b.length); for (let i = 0; i < b.length; i++) u[i] = b.charCodeAt(i); return u; };
function onView(ev, d) {
  if (ev.busy) { if (ev.id < OVER) requestView(400); else setTimeout(() => requestOverview(d), 600); return; }
  if (ev.id >= OVER) { if (ev.id === d.overId) { d.over = { cols: ev.cols, wave: b64(ev.wave), channels: ev.channels }; draw(); } return; }
  if (ev.id !== d.viewId && d.view) return;
  d.view = { t0: ev.t0, t1: ev.t1, cols: ev.cols, rows: ev.rows, scale: ev.scale, spec: b64(ev.spec), wave: b64(ev.wave), channels: ev.channels };
  if (!G.ranged && savedRange && savedRange.k === rangeKey(d)) { setRange(savedRange.f, savedRange.t); G.ranged = true; }
  if (!G.ranged) { autoRange(d); if (PLUGIN) settings(); } else paintSpec(d);
  draw();
}
function paintSpec(d = ST) {
  if (!d || !d.view) return;
  const { cols, rows, spec } = d.view, c = document.createElement('canvas'); c.width = cols; c.height = rows;
  const g = c.getContext('2d'), im = g.createImageData(cols, rows), px = im.data;
  for (let x = 0; x < cols; x++)
    for (let r = 0; r < rows; r++) {
      const v = spec[x * rows + r] * 4, o = ((rows - 1 - r) * cols + x) * 4;
      px[o] = LUT[v]; px[o + 1] = LUT[v + 1]; px[o + 2] = LUT[v + 2]; px[o + 3] = 255;
    }
  g.putImageData(im, 0, 0);
  d.view.img = c;
}

// ---------------------------------------------------------------- coordinate
const specW = () => $('#spec').clientWidth, specH = () => $('#spec').clientHeight;
const xToT = x => ST.t0 + x / specW() * (ST.t1 - ST.t0);
const tToX = t => (t - ST.t0) / (ST.t1 - ST.t0) * specW();
const fmax = () => ST.fs / 2;
function uToF(u) {
  if (G.scale === 1) return G.fmin * Math.pow(fmax() / G.fmin, u);
  if (G.scale === 2) { const m = 2595 * Math.log10(1 + fmax() / 700) * u; return 700 * (Math.pow(10, m / 2595) - 1); }
  return fmax() * u;
}
function fToU(f) {
  if (G.scale === 1) return Math.log(Math.max(f, G.fmin) / G.fmin) / Math.log(fmax() / G.fmin);
  if (G.scale === 2) return Math.log10(1 + f / 700) / Math.log10(1 + fmax() / 700);
  return f / fmax();
}
const yToF = y => uToF(clamp(1 - y / specH(), 0, 1));
const fToY = f => (1 - fToU(f)) * specH();

// ---------------------------------------------------------------- disegno
let drawQueued = false;
function draw() { if (drawQueued) return; drawQueued = true; requestAnimationFrame(() => { drawQueued = false; drawNow(); }); }
function drawNow() {
  if (!ST) return;
  drawSpec($('#spec'), ST);
  const o = cmpDoc(); $('#view').classList.toggle('split', !!o);
  if (o) {
    const g = drawSpec($('#specB'), o), tag = (gg, t, col) => { gg.font = '700 10px Arial'; const w = gg.measureText(t).width + 14; gg.fillStyle = 'rgba(6,9,10,.82)'; gg.fillRect(6, 6, w, 18); gg.fillStyle = col; gg.textBaseline = 'middle'; gg.fillText(t, 13, 15.5); };
    tag($('#spec').getContext('2d'), 'A  ' + nameOf(ST), '#E8A06E'); tag(g, 'B  ' + nameOf(o) + '   (click or X to switch)', '#7FE0CC');
  }
  drawLane(); drawRulers(); drawOverview(); drawCbar();
  const ct = ST.playing ? ST.playT : ST.cursor;
  $('#clock').textContent = HB() ? barBeat(ct) : fmtT(projT(ct), true);
  $('#clock').title = HB() ? fmtT(projT(ct), true) : '';
}
function drawSpec(c, d) {
  const g = fit(c), W = c.clientWidth, H = c.clientHeight, V = d.view, col0 = mapColor(0);
  g.fillStyle = `rgb(${col0.map(Math.round)})`; g.fillRect(0, 0, W, H);
  if (V && V.img) {
    const x0 = tToX(V.t0), x1 = tToX(V.t1);
    g.imageSmoothingEnabled = true; g.imageSmoothingQuality = 'high';
    g.drawImage(V.img, x0, 0, x1 - x0, H);
    if (G.wave > 0.02 && V.wave) drawWave(g, V, x0, x1, H);
  }
  if (d.dur < ST.t1) { const x = tToX(d.dur); g.fillStyle = '#06090A'; g.fillRect(x, 0, W - x, H); }
  drawSel(g, W, H, V);
  const cx = tToX(ST.cursor);
  if (cx >= 0 && cx <= W) { g.strokeStyle = 'rgba(238,231,216,.55)'; g.setLineDash([3, 3]); line(g, cx, 0, cx, H); g.setLineDash([]); }
  if (ST.playing) { const px = tToX(ST.playT); if (px >= 0 && px <= W) { g.strokeStyle = '#FFF'; g.lineWidth = 1.5; line(g, px, 0, px, H); g.lineWidth = 1; } }
  if (d.hostT >= 0) { const hx = tToX(d.hostT); if (hx >= 0 && hx <= W) { g.strokeStyle = '#FFD9B0'; g.lineWidth = 1.5; line(g, hx, 0, hx, H); g.lineWidth = 1; } }  // dove sta suonando la DAW
  return g;
}
// forma d'onda in una corsia sua, allineata allo spettro: i colori dello spettro restano puliti
function drawLane() {
  const c = $('#lane'), g = fit(c), W = c.clientWidth, H = c.clientHeight, V = ST.view; g.fillStyle = '#0b0f10'; g.fillRect(0, 0, W, H);
  if (!V || !V.wave) return;
  const x0 = tToX(V.t0), x1 = tToX(V.t1), n = Math.min(2, V.channels), cw = (x1 - x0) / V.cols;
  for (let ch = 0; ch < n; ch++) {
    const h = H / n, mid = h * (ch + .5), amp = h / 2 - 1; g.strokeStyle = '#1b2325'; line(g, 0, mid, W, mid); g.fillStyle = '#B9C4BE'; g.beginPath();
    for (let i = 0; i < V.cols; i++) { const o = (ch * V.cols + i) * 2, y0 = mid - (V.wave[o + 1] - 128) / 127 * amp, y1 = mid - (V.wave[o] - 128) / 127 * amp; g.rect(x0 + i * cw, y0, Math.max(.6, cw), Math.max(.6, y1 - y0)); }
    g.fill();
  }
  const s = ST.sel; if (s && s.t1 > s.t0) { g.fillStyle = 'rgba(127,224,204,.16)'; g.fillRect(tToX(s.t0), 0, tToX(s.t1) - tToX(s.t0), H); }
  if (ST.playing) { g.strokeStyle = '#FFF'; line(g, tToX(ST.playT), 0, tToX(ST.playT), H); }
}

function drawWave(g, V, x0, x1, H) {
  const { wave, cols, channels } = V, n = Math.min(2, channels);
  for (let ch = 0; ch < n; ch++) {
    const mid = n === 1 ? H / 2 : H * (ch ? .75 : .25), amp = (n === 1 ? H / 2 : H / 4) * .96;
    g.fillStyle = `rgba(238,231,216,${G.wave * .75})`;
    g.beginPath();
    for (let i = 0; i < cols; i++) {
      const o = (ch * cols + i) * 2, mn = (wave[o] - 128) / 127, mx = (wave[o + 1] - 128) / 127;
      const x = x0 + i / cols * (x1 - x0), w = Math.max(.6, (x1 - x0) / cols);
      const y0 = mid - mx * amp, y1 = mid - mn * amp;
      g.rect(x, y0, w, Math.max(.6, y1 - y0));
    }
    g.fill();
  }
}
function selPath(g, sel) {
  if (sel.shapes && sel.shapes.length) {
    g.beginPath();
    for (const sh of sel.shapes) { sh.forEach((p, i) => { const x = tToX(p[0]), y = fToY(p[1]); i ? g.lineTo(x, y) : g.moveTo(x, y); }); g.closePath(); }
    return;
  }
  const x0 = sel.t1 > sel.t0 ? tToX(sel.t0) : 0, x1 = sel.t1 > sel.t0 ? tToX(sel.t1) : specW();
  const y0 = sel.f1 > sel.f0 ? fToY(sel.f1) : 0, y1 = sel.f1 > sel.f0 ? fToY(Math.max(sel.f0, .5)) : specH();
  g.beginPath(); g.rect(x0, y0, x1 - x0, y1 - y0);
}
function drawSel(g, W, H, V) {
  const s = ST.sel;
  if (!s) return;
  // fuori dalla selezione piu' scuro, dentro come prima
  g.save();
  g.fillStyle = 'rgba(0,0,0,.34)';
  g.beginPath(); g.rect(0, 0, W, H);
  g.fill();
  g.restore();
  g.save();
  selPath(g, s); g.clip();
  if (V && V.img) { const x0 = tToX(V.t0), x1 = tToX(V.t1); g.drawImage(V.img, x0, 0, x1 - x0, H); if (G.wave > .02) drawWave(g, V, x0, x1, H); }  // dentro: i colori veri, nessun velo
  g.restore();
  selPath(g, s); g.strokeStyle = '#7FE0CC'; g.lineWidth = 1.2; g.setLineDash([5, 3]); g.stroke(); g.setLineDash([]); g.lineWidth = 1;
}
// Dentro la DAW il righello segue il progetto. HOSTGRID (plugin.js): start = secondo del progetto dove comincia la
// cattura; con tempo, ppq (semiminime al primo campione), bar (inizio di una battuta), num/den anche le battute della DAW.
const HG = () => (PLUGIN && window.HOSTGRID) || null;
const HB = () => { const g = HG(); return g && g.tempo > 0 ? g : null; };
const projT = t => { const g = HG(); return g ? t + g.start : t; };
const qnOf = t => { const g = HB(); return g.ppq + t * g.tempo / 60; };  // tempo del documento -> semiminime del progetto
const tOfQn = q => { const g = HB(); return (q - g.ppq) * 60 / g.tempo; };
function barBeat(t) {  // "17.2.3": battuta, tempo, sedicesimo, come nella DAW
  const g = HB(), bq = g.num * 4 / g.den, bu = 4 / g.den, rel = qnOf(t) - g.bar + 1e-7;
  const k = Math.floor(rel / bq), inBar = rel - k * bq, beat = Math.min(g.num - 1, Math.floor(inBar / bu));
  const six = Math.min(3, Math.floor((inBar - beat * bu) / (bu / 4)));
  return `${Math.round(g.bar / bq) + k + 1}.${beat + 1}.${six + 1}`;
}
const fmtP = (t, ms) => (HB() ? barBeat(t) + '  ' : '') + fmtT(projT(t), ms);  // posizione nel progetto
// righello in battute: numeri dove c'e' spazio, poi i tempi e i sedicesimi quando si ingrandisce
function drawBars(g, W) {
  const m = HB(), bq = m.num * 4 / m.den, bu = 4 / m.den, px = W / ((ST.t1 - ST.t0) * m.tempo / 60), bar0 = Math.round(m.bar / bq);
  let every = 1; while (every * bq * px < 46) every *= 2;
  const beatLab = bu * px >= 46, beatTick = bu * px >= 7, sixTick = bu * px >= 64;
  const k0 = Math.floor((qnOf(ST.t0) - m.bar) / bq) - 1, k1 = Math.ceil((qnOf(ST.t1) - m.bar) / bq);
  for (let k = k0; k <= k1; k++) {
    const qb = m.bar + k * bq, n = bar0 + k + 1, x = tToX(tOfQn(qb));
    g.fillStyle = '#8A918F'; g.strokeStyle = '#4a5552';
    if ((((n - 1) % every) + every) % every === 0) { line(g, x, 4, x, 22); g.fillText(String(n), x + 3, 9); } else line(g, x, 15, x, 22);
    g.strokeStyle = '#39423f'; g.fillStyle = '#5f6866';
    for (let b = 0; b < m.num && beatTick; b++) {
      for (let s = 0; s < (sixTick ? 4 : 1); s++) {
        if (!b && !s) continue;
        const xb = tToX(tOfQn(qb + b * bu + s * bu / 4));
        if (xb < 0 || xb > W) continue;
        line(g, xb, s ? 19 : 16, xb, 22);
        if (!s && beatLab) g.fillText(n + '.' + (b + 1), xb + 3, 9);
      }
    }
  }
}
function niceStep(span, n) { const raw = span / n, p = Math.pow(10, Math.floor(Math.log10(raw))); for (const m of [1, 2, 5, 10]) if (m * p >= raw) return m * p; return 10 * p; }
function drawRulers() {
  let g = fit($('#rulerT')); const W = $('#rulerT').clientWidth;
  g.font = '10px "SF Mono", Menlo, monospace'; g.fillStyle = '#8A918F'; g.strokeStyle = '#39423f'; g.textBaseline = 'middle';
  if (HB()) drawBars(g, W);
  else {  // minuti e secondi: dentro la DAW quelli del progetto, dove comincia la cattura
    const st = niceStep(ST.t1 - ST.t0, Math.max(3, W / 110)), off = projT(0);
    for (let p = Math.ceil((ST.t0 + off) / st) * st; p <= ST.t1 + off; p += st) { const x = tToX(p - off); line(g, x, 14, x, 22); g.fillText(fmtT(p, st < 1), x + 3, 9); }
  }
  g = fit($('#rulerF')); const H = $('#rulerF').clientHeight; g.font = '10px "SF Mono", Menlo, monospace'; g.fillStyle = '#8A918F'; g.strokeStyle = '#39423f'; g.textAlign = 'right';
  const ticks = G.scale === 1 ? [20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000, 40000] : (() => { const s = niceStep(fmax(), Math.max(4, H / 45)), a = []; for (let f = 0; f <= fmax(); f += s) a.push(f); return a; })();
  let lastY = 1e9;
  for (const f of ticks) {
    if (f > fmax()) continue;
    const y = fToY(Math.max(f, .5)); if (lastY - y < 13) continue;
    lastY = y; line(g, 44, y, 50, y); g.fillText(f >= 1000 ? (f / 1000) + 'k' : String(Math.round(f)), 41, clamp(y, 7, H - 7));
  }
  g.textAlign = 'left'; g.fillText('Hz', 4, 8);
}
// barra dei colori: e' la legenda vera, coi dB. Si trascina: in alto il chiaro, in basso il nero; doppio clic = AUTO
function drawCbar() {
  const c = $('#cbar'), g = fit(c), H = c.clientHeight, pad = 7, span = G.top - G.floor;
  for (let y = 0; y < H; y++) { const r = mapColor(clamp(1 - (y - pad) / (H - 2 * pad), 0, 1)); g.fillStyle = `rgb(${r.map(Math.round)})`; g.fillRect(0, y, 8, 1); }
  g.fillStyle = '#8A918F'; g.strokeStyle = '#39423f'; g.font = '9px Menlo, monospace'; g.textBaseline = 'middle';
  const st = span > 60 ? 20 : 10;
  for (let db = Math.floor(G.top / st) * st; db >= G.floor; db -= st) { const y = pad + (G.top - db) / span * (H - 2 * pad); line(g, 8, y, 10, y); g.fillText(String(db), 12, clamp(y, 6, H - 6)); }
}
function drawOverview() {
  const c = $('#overview'), g = fit(c), W = c.clientWidth, H = c.clientHeight;
  g.fillStyle = '#0b0f10'; g.fillRect(0, 0, W, H);
  if (ST.over) {
    const { cols, wave, channels } = ST.over; g.fillStyle = '#3FB3A0';
    for (let i = 0; i < cols; i++) {
      let mn = 0, mx = 0;
      for (let ch = 0; ch < Math.min(2, channels); ch++) { const o = (ch * cols + i) * 2; mn = Math.min(mn, (wave[o] - 128) / 127); mx = Math.max(mx, (wave[o + 1] - 128) / 127); }
      const x = i / cols * W, y0 = H / 2 - mx * (H / 2 - 2), y1 = H / 2 - mn * (H / 2 - 2);
      g.globalAlpha = .75; g.fillRect(x, y0, Math.max(.6, W / cols), Math.max(.6, y1 - y0));
    }
    g.globalAlpha = 1;
  }
  if (!ST.dur) return;
  const x0 = ST.t0 / ST.dur * W, x1 = ST.t1 / ST.dur * W;
  g.fillStyle = 'rgba(0,0,0,.45)'; g.fillRect(0, 0, x0, H); g.fillRect(x1, 0, W - x1, H);
  g.strokeStyle = '#E8A06E'; g.strokeRect(x0 + .5, .5, Math.max(2, x1 - x0 - 1), H - 1);
  if (ST.sel && ST.sel.t1 > ST.sel.t0) { g.fillStyle = 'rgba(127,224,204,.35)'; g.fillRect(ST.sel.t0 / ST.dur * W, 0, Math.max(1, (ST.sel.t1 - ST.sel.t0) / ST.dur * W), H); }
  if (ST.playing) { const x = ST.playT / ST.dur * W; g.strokeStyle = '#FFF4E0'; line(g, x, 0, x, H); }
}

// ---------------------------------------------------------------- testo
function fmtT(t, ms) {
  t = Math.max(0, t || 0); const m = Math.floor(t / 60), s = t - m * 60;
  return String(m).padStart(2, '0') + ':' + (ms === false ? String(Math.floor(s)).padStart(2, '0') : s.toFixed(3).padStart(6, '0'));
}
const fmtF = f => f >= 1000 ? (f / 1000).toFixed(f >= 10000 ? 1 : 2) + ' kHz' : Math.round(f) + ' Hz';
function updateStatus() {
  const s = ST.sel;
  if (!s) { $('#stSel').textContent = ST.file ? T('No selection: tools work on the whole file', 'Nessuna selezione: gli attrezzi lavorano su tutto il file') : T('No file', 'Nessun file'); return; }
  const parts = [];
  if (s.t1 > s.t0) parts.push(`${fmtP(s.t0, true)} → ${fmtP(s.t1, true)}  (${(s.t1 - s.t0).toFixed(3)} s)`);
  else parts.push('whole time');
  if (s.shapes && s.shapes.length) parts.push(`${fmtF(s.f0)} – ${fmtF(s.f1)}  (free shape)`);
  else if (s.f1 > s.f0) parts.push(`${fmtF(s.f0)} – ${fmtF(s.f1)}`);
  if (G.chMode !== 'all' && ST.ch >= 2) parts.push(G.chMode === '0' ? 'left' : 'right');
  $('#stSel').textContent = parts.join('   ·   ');
}

// ---------------------------------------------------------------- selezione
function setSel(s) {
  ST.sel = s; updateStatus(); draw();
  for (const c of CARDS.values()) c.target();
}
// selezione per il servizio: tempo, frequenza, forme, canali
function selCmd(d = ST) {
  const s = d.sel || {}, o = { t0: s.t0 || 0, t1: s.t1 || 0, f0: s.f0 || 0, f1: s.f1 || 0 };
  if (s.shapes && s.shapes.length) { o.shapes = s.shapes.map(p => p.map(q => [+q[0].toFixed(5), +q[1].toFixed(1)])); o.f0 = o.f1 = 0; }
  if (G.chMode !== 'all' && d.ch >= 2 && DOCS.has(d.id)) o.ch = [Number(G.chMode)];
  return o;
}
function bbox(shapes) {
  let t0 = 1e9, t1 = -1e9, f0 = 1e9, f1 = -1e9;
  for (const sh of shapes) for (const [t, f] of sh) { t0 = Math.min(t0, t); t1 = Math.max(t1, t); f0 = Math.min(f0, f); f1 = Math.max(f1, f); }
  return { t0, t1, f0, f1 };
}
function stamp(x, y) {  // timbro del pennello: ottagono in pixel, convertito in tempo e frequenza
  const r = G.brush, pts = [];
  for (let k = 0; k < 8; k++) { const a = k * Math.PI / 4; pts.push([xToT(x + r * Math.cos(a)), yToF(clamp(y + r * Math.sin(a), 0, specH()))]); }
  return pts;
}
function setupMouse() {
  const c = $('#spec');
  const pos = e => { const r = c.getBoundingClientRect(); return [clamp(e.clientX - r.left, 0, r.width), clamp(e.clientY - r.top, 0, r.height)]; };
  c.addEventListener('mousedown', e => {
    if (!ST || !ST.file || e.button !== 0) return;
    const [x, y] = pos(e);
    const add = e.shiftKey && ST.sel && ST.sel.shapes && ST.sel.shapes.length ? ST.sel.shapes : [];
    G.drag = { x, y, x0: x, y0: y, add, pts: [[xToT(x), yToF(y)]], moved: false };
    if (G.tool === 'brush') { G.drag.stamps = [stamp(x, y)]; G.drag.last = [x, y]; applyDrag(); }
  });
  window.addEventListener('mousemove', e => {
    const r = c.getBoundingClientRect();
    if (G.drag) {
      const d = G.drag; d.x = clamp(e.clientX - r.left, 0, r.width); d.y = clamp(e.clientY - r.top, 0, r.height);
      if (Math.abs(d.x - d.x0) + Math.abs(d.y - d.y0) > 3) d.moved = true;
      if (G.tool === 'lasso') d.pts.push([xToT(d.x), yToF(d.y)]);
      if (G.tool === 'brush') {
        const [lx, ly] = d.last, dist = Math.hypot(d.x - lx, d.y - ly), step = Math.max(3, G.brush / 2);
        if (dist >= step) { const n = Math.ceil(dist / step); for (let k = 1; k <= n; k++) d.stamps.push(stamp(lx + (d.x - lx) * k / n, ly + (d.y - ly) * k / n)); d.last = [d.x, d.y]; }
      }
      applyDrag();
    }
    if (e.target === c && ST && ST.file) {
      const [x, y] = pos(e), t = xToT(x), f = yToF(y);
      let db = '';
      const VIEW = ST.view;
      if (VIEW && t >= VIEW.t0 && t <= VIEW.t1 && VIEW.scale === G.scale) {
        const col = clamp(Math.floor((t - VIEW.t0) / (VIEW.t1 - VIEW.t0) * VIEW.cols), 0, VIEW.cols - 1), row = clamp(Math.floor((1 - y / specH()) * VIEW.rows), 0, VIEW.rows - 1);
        db = '  ' + Math.round(dbOf(VIEW.spec[col * VIEW.rows + row])) + ' dB';
      }
      $('#stMouse').textContent = `${fmtP(t, true)}  ${fmtF(f)}${db}`;
    }
  });
  window.addEventListener('mouseup', () => {
    const d = G.drag; if (!d) return; G.drag = null;
    if (!d.moved && G.tool !== 'brush') { ST.cursor = ST.playT = clamp(xToT(d.x0), 0, ST.dur); if (ST.sel) setSel(null); draw(); return; }
    if (G.tool === 'lasso' && d.pts.length < 4) setSel(null);
    if (ST.sel && ST.sel.t1 > ST.sel.t0) ST.cursor = ST.playT = ST.sel.t0;
    draw();
  });
  function applyDrag() {
    const d = G.drag, a = Math.min(d.x0, d.x), b = Math.max(d.x0, d.x), top = Math.min(d.y0, d.y), bot = Math.max(d.y0, d.y);
    if (!d.moved && G.tool !== 'brush') return;
    if (G.tool === 'time') setSel({ t0: xToT(a), t1: xToT(b), f0: 0, f1: 0 });
    else if (G.tool === 'freq') setSel({ t0: 0, t1: 0, f0: yToF(bot), f1: yToF(top) });
    else if (G.tool === 'rect') setSel({ t0: xToT(a), t1: xToT(b), f0: yToF(bot), f1: yToF(top) });
    else { const shapes = d.add.concat(G.tool === 'lasso' ? [d.pts.slice()] : d.stamps); setSel(Object.assign(bbox(shapes), { shapes })); }
  }
  c.addEventListener('wheel', e => {
    if (!ST || !ST.file) return; e.preventDefault();
    const [x] = pos(e), w = ST.t1 - ST.t0;
    if (Math.abs(e.deltaX) > Math.abs(e.deltaY) || e.shiftKey) { const d = (e.shiftKey ? e.deltaY : e.deltaX) / specW() * w; setView(ST.t0 + d, ST.t1 + d); return; }
    const k = Math.exp(clamp(e.deltaY, -60, 60) * .006), t = xToT(x);
    setView(t - (t - ST.t0) * k, t + (ST.t1 - t) * k);
  }, { passive: false });
  // panoramica: si trascina la finestra
  const ov = $('#overview');
  let od = null;
  const ot = e => (e.clientX - ov.getBoundingClientRect().left) / ov.clientWidth * ST.dur;
  ov.addEventListener('mousedown', e => {
    if (!ST || !ST.dur) return; const t = ot(e), w = ST.t1 - ST.t0;
    if (t < ST.t0 || t > ST.t1) setView(t - w / 2, t + w / 2);
    od = { t, a: ST.t0, w };
  });
  window.addEventListener('mousemove', e => { if (od) { const t = ot(e); setView(od.a + t - od.t, od.a + t - od.t + od.w); } });
  window.addEventListener('mouseup', () => { od = null; });
}

// ---------------------------------------------------------------- suono
function play(from, to) { stopOthers(ST); ST.playT = from; ST.loopRange = to ? [from, to] : [from, ST.dur]; send({ cmd: 'play', from, to: to || 0 }); }
function togglePlay() {
  if (!ST || !ST.file) return;
  if (ST.playing) { ST.loopRange = null; send({ cmd: 'stop' }); ST.playing = false; transport(); return; }
  if (ST.sel && ST.sel.t1 > ST.sel.t0) play(ST.sel.t0, ST.sel.t1);
  else play(ST.cursor >= ST.dur - 0.01 ? 0 : ST.cursor);
}
function transport() { $('#bPlay').classList.toggle('on', ST.playing); $('#bLoop').classList.toggle('on', G.loop); }

// ---------------------------------------------------------------- cronologia
function onHistory(ev, d) {
  if (d.file && ev.seconds && Math.abs(ev.seconds - d.dur) > 1e-6) {  // TIME & PITCH (o il suo annulla): durata nuova
    const whole = d.t1 - d.t0 >= d.dur * .999, w = whole ? ev.seconds : Math.min(d.t1 - d.t0, ev.seconds); d.dur = ev.seconds;
    d.t0 = whole ? 0 : clamp(d.t0, 0, ev.seconds - w); d.t1 = d.t0 + w; d.cursor = Math.min(d.cursor, d.dur); d.loopRange = null; d.view = null;
    if (isCur(d)) { setSel(null); $('#stFile').textContent = fileInfo(d); } else d.sel = null;
  }
  CHAINS.record(d, ev); d.hist = ev; d.profile = ev.profile; d.ambience = !!ev.ambience; dirty(); buildTabs();
  if (d.file) { requestView(0); requestOverview(d); }
  if (isCur(d)) { showHistory(); for (const c of CARDS.values()) c.refresh(); }
}
function showHistory() {
  const ev = ST.hist, box = $('#history'); box.innerHTML = '';
  const row = (i, label) => {
    const r = el('div', 'hrow' + (i === ev.pos ? ' cur' : i > ev.pos ? ' future' : ''), `<b>${i}</b><span>${esc(label)}</span>`);
    r.title = label;
    r.onclick = () => { if (i !== ST.hist.pos) send({ cmd: 'jump', pos: i }); };
    box.append(r);
  };
  if (ST.file) { row(0, tr(PLUGIN ? 'Captured audio' : 'Original file')); ev.steps.forEach((x, i) => row(i + 1, x)); }
  box.scrollTop = 1e6;
  $('#bUndo').disabled = ev.pos === 0; $('#bRedo').disabled = ev.pos >= ev.steps.length;
}
function showBusy() {
  const b = $('#busy'), on = ST.busy || !!ST.chain; b.classList.toggle('on', on); b.classList.toggle('indet', on && ST.prog == null);
  if (ST.prog != null) $('#busyBar').style.width = Math.round(ST.prog * 100) + '%';
  $('#busyTxt').textContent = ST.busyText || 'WORKING…'; $('#busyX').style.display = ST.prog != null || ST.chain ? '' : 'none';
}
let toastT = 0;
function toast(msg, reveal, bad, ms) {
  const t = $('#toast'); clearTimeout(toastT);
  if (!msg) { t.classList.remove('on'); return; }
  msg = tr(msg); t.textContent = msg; t.className = 'on' + (bad ? ' bad' : '');
  if (reveal && API) t.innerHTML = esc(msg) + '  <u style="cursor:pointer;pointer-events:auto;color:#7FE0CC">Show</u>', t.querySelector('u').onclick = () => API.reveal(reveal), t.style.pointerEvents = 'auto';
  else t.style.pointerEvents = 'none';
  toastT = setTimeout(() => t.classList.remove('on'), ms || (bad ? 6000 : 3500));
}

// ---------------------------------------------------------------- moduli: schede piccole
const LEARN = {
  noise: { tip: 'Learn the noise from the selection (a piece with only noise)', need: 'Select a piece with only noise (room tone, a pause), then press LEARN' },
  ambience: { tip: 'Learn the room tone from the selection (a quiet piece)', need: 'Select a quiet piece with only the room, then press LEARN' },
  eq: { tip: 'Learn the sound of the selection (or of the whole file)' }
};
const CARDS = new Map();
let SOURCES = [];  // plugin: le altre tracce catturate
const cardOf = k => CARDS.get(k);
let zTop = 1;
class Card {
  constructor(k) {
    const m = this.m = MODMAP[k];
    const n = CARDS.size;
    const c = this.el = el('div', 'card');
    const left = $('#side').offsetWidth + 64, cols = Math.max(1, Math.floor((innerWidth - left - 60) / 262)), top = 206 + Math.floor(n / cols) % 5 * 34;
    c.style.left = Math.min(innerWidth - 262, left + n % cols * 260 + Math.floor(n / cols) * 14) + 'px'; c.style.top = top + 'px';
    c.innerHTML = `<div class="ch" data-h="m:${k}">${icon(k, m.color)}<b>${esc(m.name.toUpperCase())}</b>${m.act || k === 'assist' ? '' : '<button class="plus" data-h="addChain">+</button>'}<button class="x">×</button></div>
      <canvas class="gfx"></canvas><div class="knobs"></div><div class="note"></div>
      <div class="foot"><span class="tgt"></span>${m.learn ? '<button class="ln" data-h="learn">LEARN</button>' : ''}
      ${m.act ? `<button class="rn" data-h="find.act">${m.act}</button>` : k === 'assist' ? '<button class="rn" data-h="as.clean">CLEAN</button>' : '<button class="pv" data-h="preview">PREVIEW</button><button class="rn" data-h="render">RENDER</button>'}</div>`;
    c.querySelector('.note').textContent = noteOf(m);
    const kb = c.querySelector('.knobs'), v = vals(k);
    this.controls = [];
    const ch = () => { this.paint(); this.rules(); CHAINS.touch(k); };
    if (m.ref) kb.append(this.refBox());
    for (const p of m.p) {
      if (p.app && PLUGIN) continue;  // nella DAW la durata la decide il progetto
      const i = info(m, p), e = isChoice(i) ? choice(i, v, ch, m) : knob(m, i, v, { change: ch });
      this.controls.push({ i, e });
      kb.append(e);
    }
    if (!m.p.length) kb.style.display = 'none';
    c.querySelector('.ch .x').onclick = () => this.close(); const plus = c.querySelector('.plus'); if (plus) plus.onclick = () => CHAINS.add(k);
    const head = c.querySelector('.ch');
    let d = null;
    head.addEventListener('mousedown', e => { if (e.target.tagName === 'BUTTON') return; d = { x: e.clientX - c.offsetLeft, y: e.clientY - c.offsetTop }; this.front(); });
    window.addEventListener('mousemove', e => { if (d) { c.style.left = clamp(e.clientX - d.x, -180, innerWidth - 60) + 'px'; c.style.top = clamp(e.clientY - d.y, 52, innerHeight - 40) + 'px'; } });
    window.addEventListener('mouseup', () => { d = null; });
    c.addEventListener('mousedown', () => this.front());
    c.querySelector('.rn').onclick = () => m.act ? findAlike() : k === 'assist' ? CHAINS.run({ name: '', steps: [{ k, v: Object.assign({}, v), on: true }] }) : renderMod(k);
    if (c.querySelector('.pv')) c.querySelector('.pv').onclick = () => { if (ST.preview === k && ST.playing) { send({ cmd: 'stop' }); return; } previewMod(k); };
    if (m.learn) c.querySelector('.ln').onclick = () => {
      if (!ST.file) { toast('Open a file first', null, true); return; }
      if (m.learn !== 'eq' && (!ST.sel || ST.sel.t1 <= ST.sel.t0)) { toast(LEARN[m.learn].need, null, true); return; }
      if (m.learn === 'noise') v.noiseMode = 1;
      this.sync(); send({ cmd: 'learn', what: m.learn, sel: selCmd() });
    };
    $('#cards').append(c);
    this.front(); this.target(); this.rules(); this.refresh();
    requestAnimationFrame(() => this.paint());
  }
  // BLEED e MIC ALIGN: l'altra traccia. Nell'app un altro file aperto, nella DAW un altro RESTAURO con la sua cattura
  refBox() {
    const e = el('div', 'choice refb', `<span class="kl">${this.m.refName || 'LEAK FROM'}</span><select></select>`); e.dataset.h = 'refBox'; const s = e.querySelector('select'), v = vals(this.m.k);
    s.onchange = () => { v.ref = s.value; CHAINS.touch(this.m.k); }; s.onmousedown = () => { if (PLUGIN) send({ cmd: 'sources' }); };
    this.refs = () => {
      const list = PLUGIN ? SOURCES : [...DOCS.values()].filter(d => d !== ST && d.file).map(d => ({ id: d.file, name: nameOf(d) }));
      if (!list.some(x => x.id === v.ref)) v.ref = list.length ? list[0].id : '';
      const html = list.map(x => `<option value="${esc(x.id)}">${esc(x.name)}</option>`).join('') || `<option value="">${PLUGIN ? 'capture the other track first' : 'open the other track first'}</option>`;
      if (s.innerHTML !== html) s.innerHTML = html;
      s.value = v.ref; s.disabled = !list.length;
    };
    if (PLUGIN) send({ cmd: 'sources' });
    return e;
  }
  front() { this.el.style.zIndex = ++zTop; for (const c of CARDS.values()) c.el.classList.toggle('front', c === this); }
  close() { this.el.remove(); CARDS.delete(this.m.k); CHAINS.closed(this.m.k); buildModList(); }
  sync() { for (const { e } of this.controls) e.show(); this.rules(); this.paint(); }
  rules() { const dis = disabledBy(this.m.k, vals(this.m.k)); for (const { i, e } of this.controls) e.classList.toggle('dis', !!dis[i.id]); }
  target() { this.el.querySelector('.tgt').textContent = ST.sel ? T('on the selection', 'sulla selezione') : T('on the whole file', 'su tutto il file'); }
  learned() { return this.m.learn === 'eq' ? !!vals('eqmatch').ref : this.m.learn === 'ambience' ? ST.ambience : ST.profile; }
  refresh() { const ln = this.el.querySelector('.ln'); if (ln) { const on = this.learned(); ln.classList.toggle('ok', on); ln.textContent = on ? 'LEARNED' : 'LEARN'; } if (this.refs) this.refs(); }
  setPreview(on) { this.el.querySelector('.pv')?.classList.toggle('on', on); }
  lang() { this.el.querySelector('.note').textContent = noteOf(this.m); this.target(); }
  paint() { gfx(this.el.querySelector('canvas.gfx'), this.m, vals(this.m.k), ST.profile); }
}
function openModule(k) { let c = CARDS.get(k); if (!c) { c = new Card(k); CARDS.set(k, c); buildModList(); } c.front(); return c; }

const SHUT = new Set();  // gruppi chiusi
const bare = x => x.toLowerCase().normalize('NFD').replace(/[^a-z0-9 /&]/g, '');
function buildModList() {
  const box = $('#modList'); if (!box) return; const top = box.scrollTop, q = bare($('#find').value.trim()); box.innerHTML = '';
  // si cerca per nome, per il nome che ha in altri programmi e per quello che fa, nelle due lingue
  const hit = m => !q || q.split(' ').every(w => (' ' + bare([m.name, m.alias || '', m.note || '', NOTE_IT[m.k] || ''].join(' ').replace(/['’(]/g, ' '))).includes(' ' + w));
  for (const g of MODS) {
    const ms = g.mods.filter(hit); if (!ms.length) continue;
    const d = el('div', 'grp' + (SHUT.has(g.grp) && !q ? ' shut' : ''), `<h3><i style="background:${g.color}"></i>${esc(g.grp)}<em>${ms.length}</em></h3><div class="list"></div>`);
    d.firstChild.onclick = () => { SHUT.has(g.grp) ? SHUT.delete(g.grp) : SHUT.add(g.grp); buildModList(); };
    for (const m of ms) {
      const r = el('div', 'mod' + (CARDS.has(m.k) ? ' open' : ''), `${icon(m.k, g.color)}<span>${esc(m.name)}</span>`);
      r.style.setProperty('--c', g.color); r.dataset.h = 'm:' + m.k; r.dataset.k = m.k;
      r.onclick = () => { if (CARDS.has(m.k)) cardOf(m.k).close(); else { CHAINS.loose(m.k); openModule(m.k); } };
      d.lastChild.append(r);
    }
    box.append(d);
  }
  if (!box.firstChild) box.append(el('div', 'none', T('Nothing with this name', 'Niente con questo nome')));
  box.scrollTop = top; $('#findX').style.display = q ? '' : 'none';
}
// FIND ALIKE: la forma della selezione si ripete su ogni suono uguale
function findAlike() {
  if (!ST.file) { toast('Open a file first', null, true); return; }
  if (!ST.sel || ST.sel.t1 <= ST.sel.t0) { toast('Select one example of the sound first', null, true); return; }
  ST.busyText = 'LOOKING FOR SOUNDS LIKE THIS…'; ST.alike = ST.sel; send({ cmd: 'similar', sel: selCmd(), sens: vals('similar').sens });
}
function onSimilar(ev, d) {
  const s = d.alike; if (!s || !isCur(d)) return;
  const base = s.shapes && s.shapes.length ? s.shapes : (() => { const a = s.f1 > s.f0 ? Math.max(s.f0, .5) : .5, b = s.f1 > s.f0 ? s.f1 : d.fs / 2; return [[[s.t0, a], [s.t1, a], [s.t1, b], [s.t0, b]]]; })();
  const n = ev.list.length; if (!n) { toast(T('No other sound like this one', 'Nessun altro suono come questo')); return; }
  const shapes = base.concat(...ev.list.map(x => base.map(p => p.map(q => [clamp(q[0] + x[0], 0, d.dur), q[1]]))));
  setSel(Object.assign(bbox(shapes), { shapes })); setView(0, d.dur);
  toast(T(`Found ${n} more: all selected, ready for one repair`, `Trovati altri ${n}: tutti selezionati, pronti per una riparazione sola`));
}

// opt: valori, file e selezione diversi da quelli in vista (catene); fail: dove va il motivo se non si puo' fare
function modCmd(k, cmd, opt = {}) {
  const m = MODMAP[k], v = opt.v || vals(k), d = opt.d || ST, sel = opt.sel || selCmd(), c = { cmd, label: m.name, sel }, fail = opt.fail || (t => toast(t, null, true));
  if (m.local) {
    c.module = k; c.params = Object.assign({}, v);
    const pt = sel.t1 > sel.t0;
    if (k === 'eqmatch' && !v.ref) { fail('Learn the sound you want first: select a piece that sounds right and press LEARN'); return null; }
    if (m.ref && !v.ref) { fail(PLUGIN ? 'Put RESTAURO on the other track and capture it too' : k === 'bleed' ? 'Open the track that leaks into this one too' : 'Open the other track too'); return null; }
    if (k === 'center' && d.ch !== 2) { fail('This module needs a stereo file'); return null; }
    if (k === 'channels' && d.ch !== 2) { fail('This module needs a stereo file'); return null; }
    if (k === 'channels' && v.mode < .5 && Math.abs(v.width - 100) < .5 && Math.abs(v.balance) < .05 || k === 'guitar' && Math.max(v.squeak, v.pick, v.amp) < .5) { fail('Everything is at 0 dB: nothing to change'); return null; }
    if (k === 'contour' && !pt) { fail('Nothing selected'); return null; }
    if (k === 'contour' && Math.max(Math.abs(v.start), Math.abs(v.mid), Math.abs(v.end)) < .01 && Math.abs(v.range - 100) < .5) { fail('The curve is flat: move a knob first'); return null; }
    if (k === 'eq' && v.lowCut <= 20.5 && v.highCut > 19900 && Math.max(Math.abs(v.lowDb), Math.abs(v.midDb), Math.abs(v.highDb)) < .05) { fail('Nothing to change: the curve is flat'); return null; }
    if (k === 'signal' && !pt) { fail('Select where to put it'); return null; }
    if (k === 'center' && Math.abs(v.center) < .05 && Math.abs(v.sides) < .05 || k === 'deconstruct' && Math.max(Math.abs(v.tonal), Math.abs(v.noise), Math.abs(v.hits)) < .05) { fail('Everything is at 0 dB: nothing to change'); return null; }
    if (k === 'timepitch') { if (PLUGIN) c.params.time = 100; if (Math.abs(c.params.time - 100) < .05 && Math.abs(v.pitch) < .005) { fail('Length and pitch are as they were: nothing to change'); return null; } }
    if (k === 'interpolate' && !pt) { fail('Zoom in and select the broken samples (up to 80 ms)'); return null; }
    if (k === 'ambience' && v.mode < .5 && !pt) { fail('Select the hole to fill with room tone'); return null; }
    if (k === 'isolate' && v.voice > -.05 && v.voice < .05 && v.rest > -.05 && v.rest < .05) { fail('Voice and background are both at 0 dB: nothing to change'); return null; }
  }
  else {
    c.module = 'engine'; c.params = { [m.on]: 1 };
    for (const p of m.p) c.params[p] = v[p];
    if (k === 'hum' && (m.p || []).length) c.label = `Hum ${Math.round(v.humFreq)} Hz`;
    if (k === 'noise' && v.noiseMode > .5 && !d.profile) { fail('Learn the noise first: select a piece with only noise and press LEARN'); return null; }
  }
  return c;
}
const usesNet = k => k === 'isolate' || k === 'rustle';
function renderMod(k) { if (!ST.file) { toast('Open a file first', null, true); return; } const c = modCmd(k, 'apply'); if (!c) return; ST.busyText = usesNet(k) ? 'SEPARATING THE VOICE…' : MODMAP[k].name.toUpperCase() + '…'; ST.nextStep = { k, v: JSON.parse(JSON.stringify(vals(k))) }; send(c); }
function previewMod(k) { if (!ST.file) return; const c = modCmd(k, 'preview'); if (!c) return; ST.busyText = usesNet(k) ? 'SEPARATING THE VOICE…' : 'PREVIEW…'; ST.preview = k; send(c); cardOf(k) && cardOf(k).setPreview(true); }

// ---------------------------------------------------------------- ASSISTANT
// Si scrive a parole cosa non va (words.js capisce), l'assistente ascolta e misura; insieme fanno una catena, che si vede, si
// ritocca, si esegue e si salva (chains.js). Senza testo decide tutto quello che sente.
const INTENTS = ['AUTO', 'DIALOGUE', 'VOCALS', 'MUSIC', 'ARCHIVE'], STRENGTHS = ['GENTLE', 'NORMAL', 'STRONG'];
const AS = { intent: 0, strength: 1, report: null, text: '', u: null, chain: null, go: false };
const MODKEY = Object.fromEntries(Object.values(MODMAP).map(m => [m.k, m.name]));
const MODORDER = ['clip', 'click', 'crackle', 'hum', 'plosive', 'wind', 'noise', 'reverb', 'breath', 'ess', 'mouth', 'tone', 'level', 'pause'];
const ONPARAM = { wind: 'windOn', clip: 'clipOn', click: 'clickOn', crackle: 'crackOn', hum: 'humOn', plosive: 'plosOn', noise: 'noiseOn', reverb: 'verbOn', breath: 'breathOn', ess: 'essOn', mouth: 'mouthOn', tone: 'toneOn', level: 'levelOn', pause: 'pauseOn' };
const SAY = [['There is a hum', 'C\'è un ronzio'], ['Too much room', 'Troppa stanza'], ['Warmer voice', 'Voce più calda'], ['Only the voice, no music', 'Solo la voce, senza musica'], ['Keep the breaths', 'Lascia i respiri'], ['It is a phone call', 'È una telefonata'], ['For a podcast', 'Per un podcast']];
function openAssistant() {
  if (!ST || !ST.file) { if (!PLUGIN) openFile(); else toast('Capture the track first', null, true); return; }
  closeOvl();
  const o = el('div', 'ovl'), p = el('div', 'panel');
  p.innerHTML = `<h2><img src="r.svg" alt="">ASSISTANT</h2>
    <p>${T('Say what is wrong and how you want it, as you would to a sound engineer. RESTAURO listens, measures and builds the chain. Leave it empty and it decides by itself.', 'Scrivi cosa non va e come la vuoi, come lo diresti a un fonico. RESTAURO ascolta, misura e costruisce la catena. Se lasci vuoto, decide da solo.')}</p>
    <textarea class="say" id="asT" spellcheck="false" data-h="as.text" placeholder="${esc(T('There is a hum and too much room. I want the voice warmer, do not touch the breaths.', 'C\'è un ronzio e troppa stanza. La voce la voglio più calda, non toccare i respiri.'))}"></textarea>
    <div class="hintsRow"></div>
    <div class="row"><b>${T('WHAT IS IT', 'COS\'È')}</b><div class="seg" id="asI" data-h="as.what"></div></div>
    <div class="row"><b>${T('STRENGTH', 'QUANTO')}</b><div class="seg" id="asS" data-h="as.how"></div><span style="margin-left:auto;color:var(--mist)" id="asW"></span></div>
    <div id="asRes"></div>
    <div class="acts"><button class="tb" id="asX">CLOSE</button><button class="tb" id="asO" data-h="as.chain" style="display:none">OPEN IN CHAINS</button><button class="tb" id="asL" data-h="as.listen">LISTEN</button><button class="assist" id="asC" data-h="as.clean"><svg viewBox="0 0 20 20"><path d="M10 1l2.2 6.3L18.5 9.5l-6.3 2.2L10 18l-2.2-6.3L1.5 9.5l6.3-2.2z"/></svg>CLEAN IT</button></div>`;
  o.append(p); o.addEventListener('mousedown', e => { if (e.target === o) closeOvl(); });
  const stale = () => { AS.report = AS.chain = null; $('#asRes').innerHTML = ''; $('#asO').style.display = 'none'; $('#asL').textContent = 'LISTEN'; };
  const seg = (box, arr, key) => arr.forEach((t, i) => { const b = el('button', AS[key] === i ? 'on' : '', t); b.onclick = () => { AS[key] = i; box.querySelectorAll('button').forEach((x, j) => x.classList.toggle('on', i === j)); stale(); }; box.append(b); });
  $('#app').append(o);
  seg($('#asI'), INTENTS, 'intent'); seg($('#asS'), STRENGTHS, 'strength');
  const ta = $('#asT'); ta.value = AS.text; ta.oninput = () => { AS.text = ta.value; if (AS.chain) stale(); }; ta.onkeydown = e => { e.stopPropagation(); if (e.key === 'Escape') closeOvl(); if (e.key === 'Enter' && !e.shiftKey) { e.preventDefault(); listen(false); } };
  for (const h of SAY) { const b = el('button', '', esc(T(h[0], h[1]))); b.onclick = () => { ta.value = (ta.value.trim() ? ta.value.trim().replace(/[.,]?$/, '. ') : '') + T(h[0], h[1]); ta.oninput(); ta.focus(); }; p.querySelector('.hintsRow').append(b); }
  $('#asW').textContent = ST.sel && ST.sel.t1 > ST.sel.t0 ? T('on the selection', 'sulla selezione') + ` (${(ST.sel.t1 - ST.sel.t0).toFixed(1)} s)` : T('on the whole file', 'su tutto il file');
  $('#asX').onclick = closeOvl;
  $('#asL').onclick = () => listen(false);
  $('#asC').onclick = () => { if (AS.chain) { const c = picked(); closeOvl(); CHAINS.run(c); } else if (AS.text.trim()) listen(true); else runAssistant(true); };
  $('#asO').onclick = () => { const c = picked(); closeOvl(); CHAINS.set(c, ''); };
  if (AS.chain) showReport(); setTimeout(() => ta.focus(), 40);
}
const closeOvl = () => document.querySelector('.ovl:not(.email):not(.keep)')?.remove();
// la catena con le caselle come sono ora
const picked = () => ({ name: '', steps: AS.chain.steps.map((s, i) => ({ k: s.k, v: s.v, on: document.querySelector(`#asRes input[data-i="${i}"]`)?.checked ?? s.on })).filter(s => s.on) });
function listen(go) {
  AS.u = WORDS.understand(AS.text, LANG); AS.go = go;
  const u = AS.u; if (u.sel && u.sel.t0 < ST.dur) setSel({ t0: u.sel.t0, t1: Math.min(u.sel.t1, ST.dur), f0: 0, f1: 0 }); else u.sel = null;
  ST.busyText = 'LISTENING…'; AS.doc = ST.id;
  return send({ cmd: 'assist', intent: u.intent || AS.intent, strength: u.strength !== 1 ? u.strength : AS.strength, apply: false, sel: selCmd() });
}
function runAssistant(apply, isolate) {
  ST.busyText = isolate ? 'SEPARATING THE VOICE…' : 'LISTENING AND CLEANING…'; AS.u = null; closeOvl();
  ST.nextStep = { k: 'assist', v: { intent: AS.intent, strength: AS.strength, isolate: isolate ? 1 : 0 } };
  return send({ cmd: 'assist', intent: AS.intent, strength: AS.strength, apply: !!apply, isolate: !!isolate, sel: selCmd() });
}
function onAssist(ev, d) {
  if (ev.params.noiseOn > .5 && ev.params.noiseMode > .5) d.profile = true;  // il servizio tiene il rumore misurato dall'assistente
  if (d.wait) return;  // passo di una catena: ci pensa lei
  if (!ev.applied && AS.u && AS.doc === d.id) {
    AS.report = ev.report; AS.chain = WORDS.chain(AS.u, ev, PLUGIN);
    if (!AS.text.trim()) AS.chain.msg = [];
    const on = AS.chain.steps.some(s => s.on);
    if (AS.go && !AS.u.empty && on) { AS.go = false; const c = { name: '', steps: AS.chain.steps.filter(s => s.on).map(s => ({ k: s.k, v: s.v, on: true })) }; closeOvl(); if (isCur(d)) setTimeout(() => CHAINS.run(c), 60); return; }
    if (isCur(d) && $('#asRes')) showReport();
    return;
  }
  if (!isCur(d)) { if (ev.applied) toast(nameOf(d) + ': ' + T('cleaned', 'pulito')); return; }
  if (!ev.applied) { if (!d.busyErr) toast(T('This track is already clean: nothing to take away', 'Questa traccia è già pulita: niente da togliere')); return; }
  const l = (ev.isolated ? ['Voice Only'] : []).concat(chainOf(ev.params).map(k => MODKEY[k]));
  toast((l.length ? T('Cleaned: ', 'Pulito: ') + l.join(', ') : T('This track is already clean: nothing to take away', 'Questa traccia è già pulita: niente da togliere')) +
    (ev.voiceAndMusic ? T('. There is music with the voice: Voice Only separates them', '. Con la voce c\'è musica: Voice Only le separa') : ev.cutoff ? T('. The highs stop at ', '. Gli acuti si fermano a ') + (ev.cutoff / 1000).toFixed(1) + T(' kHz: Lost Highs can rebuild them', ' kHz: Lost Highs può ricostruirli') : ''), null, false, 6000);
}
const chainOf = prm => MODORDER.filter(k => prm[ONPARAM[k]] > .5);
function showReport() {
  const r = AS.report, c = AS.chain, box = $('#asRes'); if (!box || !c) return;
  const it = c.lang === 'it' && AS.text.trim() || !AS.text.trim() && LANG === 'it', L = (en, i) => it ? i : en, cls = (r.classes || []).slice(0, 4).map(x => `<em>${esc(x[0])}</em> ${Math.round(x[1] * 100)}%`).join(' · ');
  // due o tre valori che contano, scritti come sulle manopole
  const brief = s => { const m = MODMAP[s.k], d = CHAINS.full({ k: s.k, v: {} }); return m.p.map(p => info(m, p)).filter(i => isChoice(i) ? false : s.v[i.id] != null && Math.abs(s.v[i.id] - d[i.id]) > (i.max - i.min) * .005).slice(0, 2).map(i => `${i.name.replace(/^(Noise|Reverb|Hum|Breath|Ess|Plosive|Click|Mouth|Wind|Level|Recover) /, '')} ${fmtV(i, s.v[i.id])}`).join(', '); };
  const row = (s, i) => `<label class="fnd" data-h="m:${s.k}"><input type="checkbox" data-i="${i}"${s.on ? ' checked' : ''}>${icon(s.k, MODMAP[s.k].color)}<b>${esc(MODKEY[s.k])}</b><small>${esc(s.why && s.why.length ? '“' + s.why.join('”, “') + '”' : s.tip || brief(s))}</small></label>`;
  const ask = c.steps.map((s, i) => [s, i]).filter(x => !x[0].heard), also = c.steps.map((s, i) => [s, i]).filter(x => x[0].heard), G2 = (t, l) => l.length ? `<div class="grpT">${t}</div><div class="found">${l.map(x => row(x[0], x[1])).join('')}</div>` : '';
  box.innerHTML = (cls ? `<p class="classes">${L('I hear', 'Sento')}: ${cls}</p>` : '') + G2(L('YOU ASKED', 'ME L\'HAI CHIESTO TU'), ask) + G2(ask.length ? L('I ALSO HEARD', 'HO SENTITO ANCHE') : L('I HEARD', 'HO SENTITO'), also) +
    (c.steps.length ? '' : `<p>${L('This track is already clean: nothing to take away.', 'Questa traccia è già pulita: niente da togliere.')}</p>`) + (c.msg.length ? `<ul class="notes">${c.msg.map(m => `<li>${esc(m[0].toUpperCase() + m.slice(1))}</li>`).join('')}</ul>` : '');
  $('#asO').style.display = c.steps.length ? '' : 'none'; $('#asL').textContent = 'LISTEN AGAIN'; $('#asC').disabled = false;
}

// ---------------------------------------------------------------- email obbligatoria, informazioni
const EMAIL_RE = /^[^\s@]+@[^\s@]+\.[^\s@]+$/;
async function emailGate(msg) {
  if (!API) return;
  const a = await API.account(); if (a && a.valid && !msg) return;
  document.querySelector('.ovl.email')?.remove();
  const o = el('div', 'ovl email'), p = el('div', 'panel');
  p.style.maxWidth = '520px';
  p.innerHTML = `<h2><img src="r.svg" alt="">RESTAURO</h2><p>RESTAURO is free and open source. To use it, enter your email address: you only need to do it once for the editor and the plug-ins.</p>
    <div class="row"><input type="email" placeholder="Your email" autocomplete="email"><button class="assist" style="height:32px">CONTINUE</button></div><div class="msg${msg ? ' bad' : ''}">${esc(msg || '')}</div>
    <p style="font-size:11px">Your email is registered by Feliciano Chiriaco Plugins and added to the FCP mailing list for updates; unsubscribe anytime with the link in every email.</p>`;
  o.append(p); $('#app').append(o);
  const inp = p.querySelector('input'), btn = p.querySelector('button'), m = p.querySelector('.msg');
  btn.onclick = async () => {
    const e = inp.value.trim().toLowerCase();
    if (!EMAIL_RE.test(e)) { m.className = 'msg bad'; m.textContent = 'Invalid email address.'; return; }
    btn.disabled = true; m.className = 'msg'; m.textContent = 'Checking…';
    const r = await API.setAccount(e, 'en'); btn.disabled = false;
    if (r && r.ok) { o.remove(); if (r.offline) toast('Saved. No internet connection: the registration will be completed next time.'); }
    else { m.className = 'msg bad'; m.textContent = 'Invalid email address.'; }
  };
  inp.addEventListener('keydown', e => { e.stopPropagation(); if (e.key === 'Enter') btn.onclick(); });
  setTimeout(() => inp.focus(), 60);
}
// Sostegno (solo nell'app: nella DAW la finestra la mostra il plugin, ui/about.js). Stessi importi, stesso testo e stesso file del plugin.
const PRICE = 20, PRICE_ALL = 30, NAG_S = 8;
let SUP = null;
const donate = amount => API.openUrl('https://www.paypal.com/cgi-bin/webscr?cmd=_donations&business=' + encodeURIComponent('midsideaps' + '@' + 'gmail.com') + '&currency_code=EUR'
  + (amount ? '&amount=' + amount : '') + '&item_number=restauro&item_name=' + encodeURIComponent('Donation to MID SIDE APS for the RESTAURO project' + (SUP && SUP.email ? ' - ' + SUP.email : ''))
  + (SUP && SUP.email ? '&custom=' + encodeURIComponent(SUP.email) : '') + '&notify_url=' + encodeURIComponent('https://script.google.com/macros/s/AKfycbzcNs9qtD67_cmCjNOPdhsZIZLbBZHByu_RTJFM9QLEScBsRMWdf1kpXIr1FefgTRA/exec?ipn=1'));
const supText = () => SUP && SUP.owner ? T('★ Licensed to the author', "★ Licenza dell'autore") : SUP && SUP.licensed ? '♥ ' + (SUP.label || T('Supporter — thank you!', 'Sostenitore — grazie!'))
  : T('✓ Free · works completely (8-second wait at each start)', '✓ Gratuito · funziona completamente (attesa di 8 secondi a ogni avvio)');
// risposta del server arrivata dopo l'apertura (account.js, onUpdate): vale lo stesso, la finestra di sostegno si chiude
function onSupporter(sup) {
  SUP = sup; document.querySelectorAll('.ovl.nag').forEach(o => o.remove());
  const s = document.querySelector('#aS'); if (s) s.textContent = supText();
}
async function support() {
  if (!API || PLUGIN || !API.supporter) return;
  SUP = await API.supporter();
  if (SUP.licensed || !(await API.nag())) return;
  const o = el('div', 'ovl keep nag'), p = el('div', 'panel'); p.style.maxWidth = '560px';
  p.innerHTML = `<h2><img src="r.svg" alt="">${T('Thank you for using RESTAURO', 'Grazie per usare RESTAURO')}</h2>
    <p>${T('RESTAURO is free and open source (AGPL-3.0). If it helps your work, support it with a donation to MID SIDE APS, the association that funds Feliciano Chiriaco Plugins.', "RESTAURO è libero e open source (AGPL-3.0). Se ti aiuta nel lavoro, sostienilo con una donazione a MID SIDE APS, l'associazione che finanzia Feliciano Chiriaco Plugins.")}</p>
    <p><b>${T(`Suggested donation: ${PRICE} €.`, `Donazione suggerita: ${PRICE} €.`)}</b> ${T(`All FCP software (VIXER, FLUID, PRECISION, RESTAURO and the others): ${PRICE_ALL} € in a single donation.`, `Tutti i software FCP (VIXER, FLUID, PRECISION, RESTAURO e gli altri): ${PRICE_ALL} € con una sola donazione.`)}</p>
    <p>${T("RESTAURO works completely. If you haven't donated, this window only asks you to wait 8 seconds each time you open the app.", "RESTAURO funziona completamente. Se non hai donato, questa finestra ti chiede solo di aspettare 8 secondi ogni volta che apri l'app.")}</p>
    <div class="acts"><button class="assist" id="nD">♥ ${PRICE} € · RESTAURO</button><button class="tb" id="nA">♥ ${PRICE_ALL} € · ${T('ALL FCP', 'TUTTO FCP')}</button><button class="tb" id="nO">${T('ANOTHER AMOUNT', 'ALTRO IMPORTO')}</button><button class="tb" id="nGo" disabled>${NAG_S}</button></div>
    <p class="nfoot">${T(`With a donation of at least ${PRICE} € (same email you enter in the information window) this window no longer appears.`, `Con una donazione di almeno ${PRICE} € (con la stessa email che inserisci in Informazioni) questa finestra non compare più.`)} <a id="nL">${T('Already donated?', 'Hai già donato?')}</a></p>`;
  o.append(p); $('#app').append(o);
  o.tabIndex = -1; o.addEventListener('keydown', e => e.stopPropagation()); o.focus();
  const go = p.querySelector('#nGo'); let n = NAG_S;
  p.querySelector('#nD').onclick = () => donate(PRICE); p.querySelector('#nA').onclick = () => donate(PRICE_ALL); p.querySelector('#nO').onclick = () => donate();
  p.querySelector('#nL').onclick = () => { o.remove(); about(); }; go.onclick = () => o.remove();
  const t = setInterval(() => { if (!o.isConnected) return clearInterval(t); if (--n > 0) { go.textContent = n; return; } clearInterval(t); go.disabled = false; go.textContent = T('CONTINUE', 'CONTINUA'); go.focus(); }, 1000);
}
async function about() {
  closeOvl();
  const i = API ? await API.info() : { version: 'demo' }, sup = API && !PLUGIN && API.supporter;
  if (sup && !SUP) SUP = await API.supporter();
  const a = sup ? await API.account() : null;
  const o = el('div', 'ovl'), p = el('div', 'panel'); p.style.maxWidth = '480px';
  p.innerHTML = `<h2><img src="r.svg" alt="">RESTAURO</h2><p>Audio restoration editor, version ${esc(i.version)}.<br>Part of the FCP RESTAURO suite: the editor, plus every module as a plug-in for your DAW.</p>
    <p>Free and open source (AGPL-3.0). Copyright © 2026 Feliciano Chiriaco.<br>Sound recognition: YAMNet, © Google, Apache 2.0.<br>Voice separation: Demucs, © Meta Platforms, MIT.</p>
    ${sup ? `<p id="aS">${esc(supText())}</p><div class="row email"><input type="email" id="aE" placeholder="${T('Email of your donation', 'Email della tua donazione')}" value="${esc(SUP.email || (a && a.email) || '')}"><button class="tb" id="aC">${T('CHECK', 'CONTROLLA')}</button><button class="tb" id="aD">♥ ${PRICE} €</button></div><div class="msg" id="aM"></div>` : ''}
    <div class="acts"><button class="tb" id="aP">${T('MANUAL (PDF)', 'MANUALE (PDF)')}</button><button class="tb" id="aW">WEBSITE</button><button class="tb" id="aX">CLOSE</button></div>`;
  o.append(p); $('#app').append(o); o.addEventListener('mousedown', e => { if (e.target === o) closeOvl(); });
  p.querySelector('#aX').onclick = closeOvl; p.querySelector('#aW').onclick = () => API && API.openUrl('https://felicianochiriaco.it');
  p.querySelector('#aP').onclick = () => API && API.openUrl('https://felicianochiriaco.it/doc/' + T('FCP-RESTAURO_Manual.pdf', 'FCP-RESTAURO_Manuale.pdf'));
  if (!sup) return;
  const inp = p.querySelector('#aE'), chk = p.querySelector('#aC'), m = p.querySelector('#aM'), say = (t, bad) => { m.className = 'msg' + (bad ? ' bad' : ''); m.textContent = t; };
  p.querySelector('#aD').onclick = () => donate(PRICE);
  chk.onclick = async () => {
    const e = inp.value.trim().toLowerCase();
    if (!EMAIL_RE.test(e)) return say(T('Invalid email address.', 'Indirizzo email non valido.'), true);
    chk.disabled = true; say(T('Checking…', 'Controllo…')); const r = await API.supporter(e); chk.disabled = false; SUP = r; p.querySelector('#aS').textContent = supText();
    if (!r.reply) say(T('An internet connection is needed to check the donation (once).', 'Serve una connessione a internet per controllare la donazione (una volta sola).'), true);
    else if (r.owner || r.found) say(T('♥ Thank you! The support window will not appear any more.', '♥ Grazie! La finestra di sostegno non comparirà più.'));
    else say(T('No donation found yet for this email: PayPal can take a few minutes. Donated with another email? Write to Feliciano.', "Nessuna donazione trovata per questa email: PayPal può impiegare qualche minuto. Hai donato con un'altra email? Scrivi a Feliciano."), true);
  };
  inp.addEventListener('keydown', e => { e.stopPropagation(); if (e.key === 'Enter') chk.onclick(); else if (e.key === 'Escape') closeOvl(); });
}

function onHost(ev) { if (window.PLUGINUI) PLUGINUI.host(ev); }  // dentro la DAW: plugin.js

// ---------------------------------------------------------------- tasti e avvio
function setTool(t) { G.tool = t; document.querySelectorAll('#toolSeg button').forEach(b => b.classList.toggle('on', b.dataset.tool === t)); $('#brushBox').style.visibility = t === 'brush' ? '' : 'hidden'; $('#spec').style.cursor = t === 'brush' ? 'cell' : 'crosshair'; }
function zoom(k) { const c = ST.sel && ST.sel.t1 > ST.sel.t0 ? (ST.sel.t0 + ST.sel.t1) / 2 : ST.playing ? ST.playT : (ST.cursor >= ST.t0 && ST.cursor <= ST.t1 ? ST.cursor : (ST.t0 + ST.t1) / 2), w = (ST.t1 - ST.t0) * k; setView(c - w * (c - ST.t0) / (ST.t1 - ST.t0), c + w * (ST.t1 - c) / (ST.t1 - ST.t0)); }
// range: dentro la DAW la pagina si ricarica ogni volta che si apre la finestra; con la stessa traccia i colori restano quelli di
// prima, se no il prima e il dopo non si potrebbero confrontare
const rangeKey = d => d && d.dur ? d.fs + ':' + d.dur.toFixed(4) : '';
let savedRange = null;
function settings() { if (API) API.saveSettings({ autoClean: $('#autoClean').checked, map: G.map, range: PLUGIN && G.ranged && ST ? { k: rangeKey(ST), f: G.floor, t: G.top } : undefined }); }
// a quali pulsanti va quale spiegazione (help.js)
const HINTS = ['bOpen', 'bStart', 'bPlay', 'bLoop', 'clock', 'meter', 'bAssist', 'bExport', 'langBtn', 'brand', 'overview', 'brushBox', 'chSeg', 'scaleSeg', 'bMap', 'floorBox', 'topBox', 'bAuto', 'waveBox', 'zOut', 'zFit', 'zSel', 'zIn', 'cbar', 'autoBox', 'history', 'bUndo', 'bRedo', 'bCapture', 'bTrack', 'bLive'];
function hints() { for (const id of HINTS) { const e = document.getElementById(id); if (e) e.dataset.h = id; } $('#findBox').dataset.h = 'find'; document.querySelectorAll('#toolSeg button').forEach(b => { b.dataset.h = 'tool.' + b.dataset.tool; }); }
function applyLang() {
  $('#langBtn').classList.toggle('it', LANG === 'it'); $('#find').placeholder = T('What is wrong? hiss, echo, clicks…', 'Cosa non va? fruscio, eco, clic…');
  if (!PLUGIN) { $('#eTitle').textContent = T('Drop a track here', 'Trascina qui una traccia'); $('#eAuto').textContent = T('Clean automatically when a file opens', 'Pulisci da solo ogni file che apro');
    $('#eText').innerHTML = T('Voice, music, field recordings, old tapes: RESTAURO listens, finds what is wrong and cleans it.<br>Or select a piece of the spectrum and repair it by hand with the tools on the left.', 'Voce, musica, riprese esterne, vecchi nastri: RESTAURO ascolta, trova cosa non va e pulisce.<br>Oppure seleziona un pezzo dello spettro e riparalo a mano con gli attrezzi a sinistra.'); }
  if (PLUGIN && $('#eCap')) { $('#empty h1').textContent = T('See your track', 'Guarda la tua traccia');
    $('#empty p').innerHTML = T('Press CAPTURE and play the track in your DAW. When the DAW stops, its spectrum opens here:<br>clean it with the Assistant or by hand, and the project plays the restored version, in time.', 'Premi CAPTURE e fai suonare la traccia nella DAW. Quando la DAW si ferma, qui si apre il suo spettro:<br>puliscila con l\'Assistant o a mano, e il progetto suona la versione restaurata, a tempo.'); }
  for (const c of CARDS.values()) c.lang(); if (ST) updateStatus(); buildModList(); CHAINS.paint();
}
const store = { get: async k => { try { return API ? await API.store(k) : localStorage.getItem('restauro.' + k); } catch (e) { return null; } }, set: (k, v) => { try { API ? API.storeSet(k, v) : localStorage.setItem('restauro.' + k, v); } catch (e) {} } };
async function setup() {
  CHAINS.start(); hints(); applyLang(); $('#find').oninput = buildModList; $('#findX').onclick = () => { $('#find').value = ''; buildModList(); };
  $('#find').onkeydown = e => { if (e.key === 'Escape') { e.target.value = ''; buildModList(); e.target.blur(); } if (e.key === 'Enter') { const f = $('#modList .mod'); if (f) openModule(f.dataset.k); } };
  $('#langBtn').onclick = () => { LANG = LANG === 'it' ? 'en' : 'it'; store.set('lang', LANG); applyLang(); };
  store.get('lang').then(l => { if (l === 'it' || l === 'en') { LANG = l; applyLang(); } }); setupMouse(); setRange(G.floor, G.top); G.ranged = false; setTool('rect');
  document.querySelectorAll('#toolSeg button').forEach(b => b.onclick = () => setTool(b.dataset.tool));
  document.querySelectorAll('#chSeg button').forEach(b => b.onclick = () => { G.chMode = b.dataset.ch; document.querySelectorAll('#chSeg button').forEach(x => x.classList.toggle('on', x === b)); updateStatus(); requestView(0); });
  document.querySelectorAll('#scaleSeg button').forEach(b => b.onclick = () => { G.scale = +b.dataset.scale; document.querySelectorAll('#scaleSeg button').forEach(x => x.classList.toggle('on', x === b)); draw(); requestView(0); });
  $('#brush').oninput = e => { G.brush = +e.target.value; };
  $('#floor').oninput = e => setRange(+e.target.value, G.top); $('#topdb').oninput = e => setRange(Math.min(G.floor, +e.target.value - 20), +e.target.value); $('#bAuto').onclick = () => autoRange();
  const mapBtn = $('#bMap'); mapBtn.onclick = () => { const k = Object.keys(MAPS); G.map = k[(k.indexOf(G.map) + 1) % k.length]; mapBtn.textContent = MAPS[G.map].name; setRange(G.floor, G.top); settings(); };
  { const c = $('#cbar'); let d = null; c.addEventListener('mousedown', e => { d = { y: e.clientY, hi: e.offsetY < c.clientHeight / 2, f: G.floor, t: G.top }; }); c.addEventListener('dblclick', () => autoRange());
    window.addEventListener('mousemove', e => { if (!d) return; const k = (e.clientY - d.y) / c.clientHeight * (d.t - d.f); d.hi ? setRange(d.f, Math.max(d.f + 20, d.t + k)) : setRange(Math.min(d.t - 20, d.f + k), d.t); }); window.addEventListener('mouseup', () => { d = null; }); }
  $('#specB').onclick = switchAB;
  $('#waveOp').oninput = e => { G.wave = e.target.value / 100; draw(); };
  $('#zIn').onclick = () => zoom(.5); $('#zOut').onclick = () => zoom(2); $('#zFit').onclick = () => setView(0, ST.dur);
  $('#zSel').onclick = () => { if (ST.sel && ST.sel.t1 > ST.sel.t0) { const p = (ST.sel.t1 - ST.sel.t0) * .15; setView(ST.sel.t0 - p, ST.sel.t1 + p); } };
  $('#bOpen').onclick = $('#eOpen').onclick = openFile; $('#bExport').onclick = exportFile; $('#bAssist').onclick = openAssistant; $('#brand').onclick = about;
  $('#bPlay').onclick = togglePlay; $('#bStart').onclick = () => { ST.cursor = ST.playT = 0; if (ST.playing) play(0); draw(); };
  $('#bLoop').onclick = () => { G.loop = !G.loop; transport(); };
  $('#busyX').onclick = () => { if (ST.chain) ST.chain.stop = true; send({ cmd: 'cancel' }); ST.busyText = 'STOPPING…'; showBusy(); };
  $('#bUndo').onclick = () => send({ cmd: 'undo' }); $('#bRedo').onclick = () => send({ cmd: 'redo' });
  // trascina un file sulla finestra
  let dragN = 0;
  window.addEventListener('dragenter', e => { e.preventDefault(); dragN++; $('#drop').classList.add('on'); });
  window.addEventListener('dragleave', () => { if (--dragN <= 0) { dragN = 0; $('#drop').classList.remove('on'); } });
  window.addEventListener('dragover', e => e.preventDefault());
  window.addEventListener('drop', e => { e.preventDefault(); dragN = 0; $('#drop').classList.remove('on'); if (PLUGIN) return; (async () => { for (const f of e.dataTransfer.files) await load(API ? API.pathForFile(f) : f.name); })(); });
  window.addEventListener('keydown', e => {
    if (e.target.tagName === 'TEXTAREA' || e.target.tagName === 'SELECT' || e.target.tagName === 'INPUT' && e.target.type !== 'range' && e.target.type !== 'checkbox') return;
    if (document.querySelector('.ovl.email')) return;
    const mod = e.metaKey || e.ctrlKey;
    if (mod) { if (!API || PLUGIN) { if (e.key === 'z') send({ cmd: e.shiftKey ? 'redo' : 'undo' }); if (e.key === 'o' && !PLUGIN) openFile(); if (PLUGIN) e.preventDefault(); } return; }
    const k = e.key.toLowerCase();
    if (k === ' ') { e.preventDefault(); togglePlay(); }
    else if (k === 't') setTool('time'); else if (k === 'f') setTool('freq'); else if (k === 'r') setTool('rect'); else if (k === 'a') setTool('lasso'); else if (k === 'b') setTool('brush');
    else if (k === 'l') $('#bLoop').onclick(); else if (k === 'z') $('#zSel').onclick(); else if (k === '0') $('#zFit').onclick(); else if (k === '+' || k === '=') zoom(.6); else if (k === '-') zoom(1.6);
    else if (k === 'x') switchAB(); else if (k === 'c') toggleCompare(); else if (k === 'home') $('#bStart').onclick();
    else if (k === 'escape') { if (document.querySelector('.ovl')) closeOvl(); else setSel(null); }
    else if ((k === 'delete' || k === 'backspace') && ST.sel && ST.sel.shapes === undefined && !(ST.sel.f1 > ST.sel.f0)) { openModule('silence'); renderMod('silence'); }
  });
  // finestra piu' stretta: le schede tornano dentro
  window.addEventListener('resize', () => { for (const c of CARDS.values()) { c.el.style.left = clamp(c.el.offsetLeft, 10, Math.max(10, innerWidth - 262)) + 'px'; c.el.style.top = clamp(c.el.offsetTop, 52, Math.max(52, innerHeight - c.el.offsetHeight - 10)) + 'px'; } });
  new ResizeObserver(() => { draw(); if (ST && ST.file) { requestView(120); } }).observe($('#view'));
  if (navigator.platform && !/Mac/.test(navigator.platform)) document.body.classList.add('nomac');
  $('#autoClean').onchange = settings;
  if (API) { const s = await API.loadSettings(); if (s && s.autoClean) $('#autoClean').checked = true; if (s && PLUGIN) savedRange = s.range || null; if (s && MAPS[s.map]) { G.map = s.map; mapBtn.textContent = MAPS[G.map].name; buildLut(); } }
  if (API) {
    API.onEvent(onEvent);
    await emailGate();
    activate(await newDoc());
    if (window.PLUGINUI) { PLUGINUI.start(); applyLang(); }
    support().catch(() => {});
    window.__fcpStartDone = true;
    const i = await API.info(); if (i && i.pending) for (const f of [].concat(i.pending)) await load(f);
  } else activate(await newDoc());
  window.__fcpStartDone = true;
}

// ---------------------------------------------------------------- dimostrazione nel browser (senza servizio): per disegnare l'interfaccia
const DEMO = {
  send(c, d) {
    const D = 24, id = d.id, X = d.demo || (d.demo = { hist: [], pos: 0 }), emit = e => onEvent(e, id), hist = () => emit({ type: 'history', pos: X.pos, steps: X.hist, changed: [0, 1], profile: !!X.prof });
    if (c.cmd === 'hello') fetch('params.json').then(r => r.json()).then(p => emit({ type: 'hello', params: p }));
    if (c.cmd === 'open') setTimeout(() => { emit({ type: 'loaded', path: '/Users/x/' + c.path, fs: 48000, channels: 2, seconds: D, bits: 24 }); hist(); }, 50);
    if (c.cmd === 'view') setTimeout(() => {
      const spec = new Uint8Array(c.cols * Math.max(1, c.rows)), wave = new Uint8Array(c.cols * 4);
      for (let i = 0; i < c.cols; i++) {
        const t = c.t0 + (i + .5) / c.cols * (c.t1 - c.t0), ph = Math.sin(t * 1.7), on = ph > -.35 ? Math.max(.1, ph) : 0, f0 = 130 + 25 * Math.sin(t * 2.3);
        const a = on * (.35 + .5 * Math.abs(Math.sin(t * 9))) + .03; wave[i * 2] = 128 - a * 110; wave[i * 2 + 1] = 128 + a * 110; wave[c.cols * 2 + i * 2] = 128 - a * 90; wave[c.cols * 2 + i * 2 + 1] = 128 + a * 90;
        for (let r = 0; r < c.rows; r++) {
          const f = rowHz(r, c.rows, c.scale); let db = -95 + 8 * Math.random() - Math.log2(1 + f / 4000) * 4;
          if (on) { const h = f / f0, near = Math.abs(h - Math.round(h)); if (h > .6 && h < 40) db = Math.max(db, -28 - h * 1.1 - near * 90 + 12 * on); if (f > 4500 && Math.sin(t * 5.1) > .75) db = Math.max(db, -42 + 10 * Math.random()); }
          if (Math.abs(f - 50) < 4 || Math.abs(f - 150) < 4) db = Math.max(db, -55);
          if (t > 9 && t < 9.25 && f > 1500 && f < 6000) db = Math.max(db, -35 + 12 * Math.random());
          spec[i * c.rows + r] = clamp((db + 130) / 130 * 255, 0, 255);
        }
      }
      const e64 = u => { let s = ''; for (let i = 0; i < u.length; i += 8192) s += String.fromCharCode.apply(null, u.subarray(i, i + 8192)); return btoa(s); };
      emit({ type: 'view', id: c.id, t0: c.t0, t1: c.t1, cols: c.cols, rows: c.rows, scale: c.scale, channels: 2, spec: e64(spec), wave: e64(wave) });
    }, 30);
    if (c.cmd === 'apply') { emit({ type: 'busy', on: true }); setTimeout(() => { X.hist = X.hist.slice(0, X.pos).concat(c.label); X.pos = X.hist.length; emit({ type: 'busy', on: false }); hist(); }, 700); }
    if (c.cmd === 'undo' && X.pos) { X.pos--; hist(); } if (c.cmd === 'redo' && X.pos < X.hist.length) { X.pos++; hist(); } if (c.cmd === 'jump') { X.pos = c.pos; hist(); }
    if (c.cmd === 'learn') { if (c.what === 'noise') X.prof = true; emit({ type: 'learned', what: c.what, db: -62, ref: c.what === 'eq' && Array.from({ length: 54 }, (_, i) => -20 - Math.pow((i - 16) / 8, 2) + 5 * Math.sin(i * .7) - (i > 30 ? (i - 30) * .6 : 0)) }); }
    if (c.cmd === 'save') emit({ type: 'saved', path: c.path });
    if (c.cmd === 'similar') emit({ type: 'similar', list: [[3.7, .9], [7.4, .8]] });
    if (c.cmd === 'sources') emit({ type: 'sources', list: [] });
    if (c.cmd === 'assist') { emit({ type: 'busy', on: true }); let k = 0; const t = setInterval(() => { emit({ type: 'progress', value: ++k / 10 }); if (k === 10) { clearInterval(t); emit({ type: 'busy', on: false }); const prm = {}; for (const m of MODORDER) prm[ONPARAM[m]] = ['noise', 'hum', 'mouth', 'reverb', 'level'].includes(m) ? 1 : 0; emit({ type: 'assist', applied: c.apply, report: { intent: 'dialogue', classes: [['Speech', .91], ['Inside, small room', .12], ['Hum', .08]], findings: [{ m: 'noise', s: .7 }, { m: 'hum', s: .4 }, { m: 'mouth', s: .3 }, { m: 'reverb', s: .55 }, { m: 'level', s: .5 }] }, params: prm }); if (c.apply) { X.hist = X.hist.slice(0, X.pos).concat('Assistant'); X.pos = X.hist.length; hist(); } } }, 120); }
    if (c.cmd === 'play') { let t = c.from; clearInterval(X.t); X.t = setInterval(() => { t += .033; const end = c.to || D; emit({ type: 'pos', t, playing: t < end, pl: .3 * Math.random(), pr: .3 * Math.random() }); if (t >= end) clearInterval(X.t); }, 33); }
    if (c.cmd === 'stop') { clearInterval(X.t); emit({ type: 'pos', t: d.playT, playing: false, pl: 0, pr: 0 }); }
    return Promise.resolve(true);
  }
};
function rowHz(r, rows, scale) { const s = G.scale; G.scale = scale; const f = uToF((r + .5) / rows); G.scale = s; return f; }

// per le prove automatiche (main.js, selftest)
window.__restauro = {
  load, select: s => setSel(s), openModule: k => { openModule(k); return true; }, render: k => { openModule(k); renderMod(k); return true; },
  assistant: apply => runAssistant(apply), say: async (t, go) => { openAssistant(); AS.text = $('#asT').value = t; AS.chain = null; return listen(go); }, chain: n => CHAINS.run(CHAINS.FACTORY.find(c => c.name === n)), picked: () => AS.chain && AS.chain.steps.map(s => [s.k, s.on]), exportTo: p => send({ cmd: 'save', path: p, bits: 24 }),
  summary: () => ({ file: ST.file, dur: ST.dur, hist: ST.hist.steps, cards: [...CARDS.keys()], params: Object.keys(PARAMS).length, view: ST.view && [ST.view.cols, ST.view.rows], files: [...DOCS.values()].map(nameOf), range: [G.floor, G.top] }),
  compare: () => { toggleCompare(); return G.compare; }, switchAB: () => { switchAB(); return nameOf(ST); }, map: k => { G.map = k; setRange(G.floor, G.top); return true; }
};
// ---------------------------------------------------------------- guida a riquadri della prima apertura (guide.js, uguale in tutti i software FCP)
// parte dopo l'email e la finestra di sostegno; si vede una volta (file guide-editor.json), poi si riapre col ?.
if (window.FCPGuide) {
  const t0 = Date.now();
  FCPGuide.init({
    accent: 'var(--cu, #C8794A)', lang: () => LANG === 'it' ? 'it' : 'en', delay: 1500,
    load: () => store.get('guide-editor'), save: v => store.set('guide-editor', v),
    busy: () => !!document.querySelector('.ovl') || (!window.__fcpStartDone && Date.now() - t0 < 20000),
    steps: [
      { sel: null, t: ['Welcome to RESTAURO', 'Benvenuto in RESTAURO'],
        x: ['Restore a recording by looking at it: the spectrum shows every sound, you select what is wrong and clean it with a tool, a chain or the Assistant. Hover any control to read what it does. The ? button opens this guide again.',
            'Restaura una registrazione guardandola: lo spettro mostra ogni suono, selezioni quello che non va e lo pulisci con uno strumento, una catena o l\'assistente. Passa sopra un comando per leggere cosa fa. Il pulsante ? riapre questa guida.'] },
      { sel: '.file', t: ['Your file', 'Il tuo file'], x: ['OPEN a file or drop it on the window. In the DAW, CAPTURE takes the track while it plays.', 'OPEN apre un file, oppure trascinalo sulla finestra. Nella DAW, CAPTURE prende la traccia mentre suona.'] },
      { sel: '.transport', t: ['Listen', 'Ascolta'], x: ['Start, play and loop, with the position and the level. Space plays and stops.', 'Inizio, play e loop, con la posizione e il livello. La barra spaziatrice avvia e ferma.'] },
      { sel: '#bAssist', t: ['The assistant', 'L\'assistente'], x: ['Write what is wrong in your words (hiss, echo, clicks…) or let it listen and clean everything by itself.', 'Scrivi cosa non va con le tue parole (fruscio, eco, clic…) o lascia che ascolti e pulisca tutto da solo.'] },
      { sel: '#side', t: ['Tools and chains', 'Strumenti e catene'], x: ['TOOLS: every repair module, with the search. CHAINS: several modules one after the other, saved to use again. Below, HISTORY with undo and redo.', 'TOOLS: tutti i moduli di riparazione, con la ricerca. CHAINS: piu\' moduli uno dopo l\'altro, salvati per riusarli. Sotto, HISTORY con annulla e ripeti.'] },
      { sel: '#tools', t: ['Selection and view', 'Selezione e vista'], x: ['Select by time, by frequency, a rectangle, a lasso or with the brush; L+R, L or R; the frequency scale, the colours and the zoom.', 'Seleziona per tempo, per frequenza, un rettangolo, un lazo o col pennello; L+R, L o R; la scala delle frequenze, i colori e lo zoom.'] },
      { sel: '#view', t: ['The spectrum', 'Lo spettro'], x: ['Time from left to right, frequency from bottom to top, brighter = louder. Select the sound to fix, then open a tool: it works only there.', 'Il tempo da sinistra a destra, la frequenza dal basso in alto, piu\' chiaro = piu\' forte. Seleziona il suono da sistemare, poi apri uno strumento: lavora solo li\'.'] },
      { sel: '#bExport', t: ['Export', 'Esporta'], x: ['Saves the restored file.', 'Salva il file restaurato.'] },
      { sel: ['#langBtn', '#guideBtn'], t: ['Language and guide', 'Lingua e guida'], x: ['EN / IT changes the language, ? opens this guide.', 'EN / IT cambia la lingua, ? riapre questa guida.'] },
      { sel: '#brand', t: ['About and license', 'Informazioni e licenza'], x: ['Click the RESTAURO logo for version, license and to support the project.', 'Clic sul logo di RESTAURO per la versione, la licenza e per sostenere il progetto.'] }
    ]
  });
  const gb = document.getElementById('guideBtn'); if (gb) gb.onclick = () => FCPGuide.open();
}
setup();
