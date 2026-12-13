// FCP RESTAURO - unita' SCOPE: visualizzatori dal vivo su uno schermo verderame.
//   STEREO  goniometro (M/S, Lissajous ruotato di 45 gradi) + correlazione negli ultimi 10 s + letture
//   WAVE    forma d'onda dal vivo che scorre, 10 s, corsie L e R
//   SPECTRO spettrogramma lungo, 60 s
//   SONO    sonogramma dal vivo, circa 10 s, piu' dettagliato
// Sorgente: IN (ingresso), OUT (uscita), DELTA (ingresso - uscita: solo cio' che RESTAURO toglie).
// Dati: scopePush(il, ir, ol, or, sr) con i campioni nuovi (array o Float32Array); dal plugin arriva l'evento
// {type:'audio', sr, il, ir, ol, or} (array o stringhe base64 di Float32), nel browser la prova di app.js.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
'use strict';

const SC = {
  view: 'spectro', src: 'out', sr: 48000,
  N: 2048, ring: { il: null, ir: null, ol: null, or: null }, pos: 0, filled: 0,
  wave: null, waveCols: 0, waveAcc: null, waveSamp: 0,
  sg: null, sgAcc: null, sgT: 0, sono: null, sonoT: 0,
  corrHist: [], corrAcc: [0, 0, 0], corrT: 0,
  gonio: null, last: { corr: 1, width: 0, bal: 0 },
  win: null, re: null, im: null, rows: 0, binMap: null,
};
const SC_W = 934, SC_H = 212, SG_COLS = 600, SONO_COLS = 300, ROWS = 220;

function scInit() {
  const N = SC.N;
  for (const k in SC.ring) SC.ring[k] = new Float32Array(N);
  SC.win = new Float32Array(N); for (let i = 0; i < N; i++) SC.win[i] = 0.5 - 0.5 * Math.cos(2 * Math.PI * i / (N - 1));
  SC.re = new Float32Array(N); SC.im = new Float32Array(N);
  SC.sg = mkCanvas(SG_COLS, ROWS); SC.sono = mkCanvas(SONO_COLS, ROWS);
  SC.gonio = mkCanvas(420, 420);
  SC.waveCols = SC_W - 60;
  SC.wave = { il: [], ir: [], ol: [], or: [], dl: [], dr: [] };
  SC.waveAcc = { il: [1, -1], ir: [1, -1], ol: [1, -1], or: [1, -1], dl: [1, -1], dr: [1, -1] };
  scColormaps();
}
function mkCanvas(w, h) { const c = document.createElement('canvas'); c.width = w; c.height = h; const g = c.getContext('2d'); g.fillStyle = '#05080a'; g.fillRect(0, 0, w, h); return c; }

// mappe di colore: SPECTRO fosforo ambra, SONO calore (nero, blu notte, rosso, arancio, giallo, bianco)
let CM_AMBER, CM_HEAT;
function scColormaps() {
  const ramp = stops => { const m = new Uint8ClampedArray(256 * 3); for (let i = 0; i < 256; i++) { const t = i / 255; let k = 0; while (k < stops.length - 2 && t > stops[k + 1][0]) k++; const [t0, a] = stops[k], [t1, b] = stops[k + 1], u = (t - t0) / (t1 - t0 || 1); for (let j = 0; j < 3; j++) m[i * 3 + j] = a[j] + (b[j] - a[j]) * Math.min(1, Math.max(0, u)); } return m; };
  CM_AMBER = ramp([[0, [5, 8, 10]], [0.35, [18, 62, 56]], [0.6, [63, 179, 160]], [0.82, [232, 160, 110]], [1, [255, 246, 232]]]);  // ardesia, verderame, rame, avorio
  CM_HEAT = ramp([[0, [5, 8, 10]], [0.25, [40, 26, 20]], [0.45, [120, 60, 32]], [0.65, [200, 121, 74]], [0.85, [127, 224, 204]], [1, [255, 255, 255]]]);
}

// ---------------------------------------------------------------- ingresso dei campioni
function b64f(x) {
  if (typeof x !== 'string') return x || [];
  const s = atob(x), b = new Uint8Array(s.length); for (let i = 0; i < s.length; i++) b[i] = s.charCodeAt(i);
  return new Float32Array(b.buffer);
}
function scopePush(il, ir, ol, or, sr) {
  il = b64f(il); ir = b64f(ir); ol = b64f(ol); or = b64f(or);
  if (sr) SC.sr = sr;
  const n = ol.length, N = SC.N;
  if (!ir.length) ir = il; if (!or.length) or = ol;
  const samplesPerCol = SC.sr * 10 / SC.waveCols;
  for (let i = 0; i < n; i++) {
    const p = SC.pos;
    SC.ring.il[p] = il[i] || 0; SC.ring.ir[p] = ir[i] || 0; SC.ring.ol[p] = ol[i]; SC.ring.or[p] = or[i];
    SC.pos = (p + 1) % N;
    // forma d'onda: minimo e massimo per colonna
    const a = SC.waveAcc;
    const xl = il[i] || 0, xr = ir[i] || 0;
    for (const [k, v] of [['il', xl], ['ir', xr], ['ol', ol[i]], ['or', or[i]], ['dl', ol[i] - xl], ['dr', or[i] - xr]]) { if (v < a[k][0]) a[k][0] = v; if (v > a[k][1]) a[k][1] = v; }
    if (++SC.waveSamp >= samplesPerCol) {
      SC.waveSamp = 0;
      for (const k in a) { SC.wave[k].push(a[k][0], a[k][1]); if (SC.wave[k].length > SC.waveCols * 2) SC.wave[k].splice(0, 2); a[k] = [1, -1]; }
    }
    // correlazione (uscita) per la storia
    const L = ol[i], R = or[i];
    SC.corrAcc[0] += L * R; SC.corrAcc[1] += L * L; SC.corrAcc[2] += R * R;
  }
  SC.filled = Math.min(N, SC.filled + n);
  SC.corrT += n / SC.sr;
  if (SC.corrT >= 0.05) {
    const [lr, ll, rr] = SC.corrAcc, d = Math.sqrt(ll * rr);
    const c = d > 1e-12 ? lr / d : 1;
    SC.corrHist.push(c); if (SC.corrHist.length > 200) SC.corrHist.shift();
    SC.last.corr = c;
    SC.last.bal = ll + rr > 1e-12 ? 10 * Math.log10((rr + 1e-12) / (ll + 1e-12)) : 0;
    SC.corrAcc = [0, 0, 0]; SC.corrT = 0;
  }
  scSpectra(n / SC.sr);
}

// sorgente scelta, dagli anelli (ultimi N campioni in ordine)
function scSource(ch) {
  const N = SC.N, out = new Float32Array(N), o = SC.ring['o' + ch], i = SC.ring['i' + ch];
  for (let k = 0; k < N; k++) {
    const p = (SC.pos + k) % N;
    out[k] = SC.src === 'in' ? i[p] : SC.src === 'out' ? o[p] : o[p] - i[p];
  }
  return out;
}

// ---------------------------------------------------------------- FFT radix-2 sul posto
function fft(re, im) {
  const n = re.length;
  for (let i = 1, j = 0; i < n; i++) { let b = n >> 1; for (; j & b; b >>= 1) j ^= b; j ^= b; if (i < j) { [re[i], re[j]] = [re[j], re[i]]; [im[i], im[j]] = [im[j], im[i]]; } }
  for (let len = 2; len <= n; len <<= 1) {
    const a = -2 * Math.PI / len, wr = Math.cos(a), wi = Math.sin(a);
    for (let i = 0; i < n; i += len) {
      let cr = 1, ci = 0;
      for (let j = 0; j < len / 2; j++) {
        const ur = re[i + j], ui = im[i + j], k = i + j + len / 2;
        const vr = re[k] * cr - im[k] * ci, vi = re[k] * ci + im[k] * cr;
        re[i + j] = ur + vr; im[i + j] = ui + vi; re[k] = ur - vr; im[k] = ui - vi;
        const t = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = t;
      }
    }
  }
}
// spettro (dB) della sorgente, somma di L e R, mappato su ROWS righe in frequenza logaritmica 20 Hz - 20 kHz
function scSpectrum() {
  const N = SC.N, l = scSource('l'), r = scSource('r');
  for (let k = 0; k < N; k++) { SC.re[k] = 0.5 * (l[k] + r[k]) * SC.win[k]; SC.im[k] = 0; }
  fft(SC.re, SC.im);
  const nyq = SC.sr / 2, out = new Float32Array(ROWS), norm = 4 / (N * N);
  for (let row = 0; row < ROWS; row++) {
    const f0 = 20 * Math.pow(1000, row / ROWS), f1 = 20 * Math.pow(1000, (row + 1) / ROWS);
    let b0 = Math.floor(f0 / nyq * N / 2), b1 = Math.max(b0 + 1, Math.ceil(f1 / nyq * N / 2));
    b1 = Math.min(b1, N / 2);
    let p = 0;
    for (let b = b0; b < b1; b++) p = Math.max(p, SC.re[b] * SC.re[b] + SC.im[b] * SC.im[b]);
    out[row] = 10 * Math.log10(p * norm + 1e-14);
  }
  return out;
}
function pushColumn(cv, col, cm) {
  const g = cv.getContext('2d');
  g.drawImage(cv, -1, 0);
  const img = g.createImageData(1, ROWS);
  for (let row = 0; row < ROWS; row++) {
    const v = Math.max(0, Math.min(255, Math.round((col[row] + 96) / 96 * 255))) * 3, o = (ROWS - 1 - row) * 4;
    img.data[o] = cm[v]; img.data[o + 1] = cm[v + 1]; img.data[o + 2] = cm[v + 2]; img.data[o + 3] = 255;
  }
  g.putImageData(img, cv.width - 1, 0);
}
function scSpectra(dt) {
  if (SC.filled < SC.N) return;
  // uno spettro per blocco, usato da entrambi: il sonogramma (10 s su 300 colonne) e lo spettrogramma lungo
  // (60 s su 600 colonne, ogni colonna tiene il massimo del suo periodo). Scorrono sempre, anche se non sono in vista.
  const s = scSpectrum();
  SC.sgT += dt; SC.sonoT += dt;
  if (!SC.sonoAcc) SC.sonoAcc = s.slice(); else for (let i = 0; i < ROWS; i++) SC.sonoAcc[i] = Math.max(SC.sonoAcc[i], s[i]);
  if (!SC.sgAcc) SC.sgAcc = s.slice(); else for (let i = 0; i < ROWS; i++) SC.sgAcc[i] = Math.max(SC.sgAcc[i], s[i]);
  if (SC.sonoT >= 10 / SONO_COLS) {
    while (SC.sonoT >= 10 / SONO_COLS) { SC.sonoT -= 10 / SONO_COLS; pushColumn(SC.sono, SC.sonoAcc, CM_HEAT); }
    SC.sonoAcc = null;
  }
  if (SC.sgT >= 60 / SG_COLS) { SC.sgT -= 60 / SG_COLS; pushColumn(SC.sg, SC.sgAcc, CM_AMBER); SC.sgAcc = null; }
}

// ---------------------------------------------------------------- disegno
const AMB = '#7fe0cc', AMB_D = 'rgba(127,224,204,.35)', GRID = 'rgba(127,224,204,.12)', TXT = 'rgba(220,232,228,.9)';
function scDraw() {
  const cv = document.getElementById('scope'); if (!cv || cv.offsetParent === null) return;
  const g = cv.getContext('2d'), W = cv.width, Hh = cv.height, k = W / SC_W;
  g.setTransform(k, 0, 0, k, 0, 0);
  g.fillStyle = '#05080a'; g.fillRect(0, 0, SC_W, SC_H);
  g.font = '600 10px "SF Mono", Menlo, monospace';
  if (SC.view === 'stereo') drawStereo(g);
  else if (SC.view === 'wave') drawWave(g);
  else drawTF(g, SC.view === 'sono' ? SC.sono : SC.sg, SC.view === 'sono' ? 10 : 60);
  // bagliore e riflesso del vetro
  const v = g.createRadialGradient(SC_W / 2, SC_H / 2, 50, SC_W / 2, SC_H / 2, SC_W * 0.65);
  v.addColorStop(0, 'rgba(5,8,10,0)'); v.addColorStop(1, 'rgba(3,5,6,.5)');
  g.fillStyle = v; g.fillRect(0, 0, SC_W, SC_H);
  const gl = g.createLinearGradient(0, 0, 0, SC_H); gl.addColorStop(0, 'rgba(255,255,255,.06)'); gl.addColorStop(0.3, 'rgba(255,255,255,0)');
  g.fillStyle = gl; g.fillRect(0, 0, SC_W, SC_H);
}
const FTICKS = [[50, '50'], [100, '100'], [200, '200'], [500, '500'], [1000, '1k'], [2000, '2k'], [5000, '5k'], [10000, '10k']];
function drawTF(g, cv, secs) {
  const L = 44, T = 8, W = SC_W - L - 10, Hh = SC_H - T - 20;
  g.imageSmoothingEnabled = true;
  g.drawImage(cv, L, T, W, Hh);
  g.strokeStyle = GRID; g.fillStyle = TXT; g.lineWidth = 1; g.textAlign = 'right';
  for (const [f, t] of FTICKS) {
    const y = T + Hh - Math.log(f / 20) / Math.log(1000) * Hh;
    g.beginPath(); g.moveTo(L, y); g.lineTo(L + W, y); g.stroke(); g.fillText(t, L - 6, y + 3);
  }
  g.textAlign = 'center';
  const step = secs > 30 ? 10 : 2;
  for (let s = 0; s <= secs; s += step) {
    const x = L + W - s / secs * W;
    g.fillText(s === 0 ? 'NOW' : '-' + s + ' s', Math.min(L + W - 12, Math.max(L + 14, x)), SC_H - 6);
  }
  g.textAlign = 'left'; g.fillText((SC.view === 'sono' ? 'SONOGRAM' : 'SPECTROGRAM') + ' · ' + SC.src.toUpperCase(), L + 8, T + 14);
}
function drawWave(g) {
  const L = 44, T = 8, W = SC.waveCols, Hh = SC_H - T - 20, lane = Hh / 2;
  const src = SC.src, pairs = [['l', 'L'], ['r', 'R']];
  pairs.forEach(([ch, name], li) => {
    const y0 = T + lane * li + lane / 2, a = lane / 2 - 4;
    g.strokeStyle = GRID; g.beginPath(); g.moveTo(L, y0); g.lineTo(L + W, y0); g.stroke();
    g.fillStyle = TXT; g.textAlign = 'right'; g.fillText(name, L - 8, y0 + 3);
    const inA = SC.wave['i' + ch], arr = SC.wave[(src === 'in' ? 'i' : src === 'out' ? 'o' : 'd') + ch], n = arr.length / 2, x0 = L + W - n;
    const gain = src === 'delta' ? 4 : 1;
    const bar = (A, i) => { const mn = Math.max(-1, A[i * 2] * gain), mx = Math.min(1, A[i * 2 + 1] * gain); g.fillRect(x0 + i, y0 - mx * a, 1, Math.max(1, (mx - mn) * a)); };
    if (src === 'out') { g.fillStyle = 'rgba(200,200,200,.18)'; for (let i = 0; i < n; i++) bar(inA, i); }  // ingresso in grigio dietro
    g.fillStyle = src === 'in' ? 'rgba(230,225,215,.75)' : AMB;
    for (let i = 0; i < n; i++) bar(arr, i);
  });
  g.fillStyle = TXT; g.textAlign = 'center';
  for (let s = 0; s <= 10; s += 2) g.fillText(s === 0 ? 'NOW' : '-' + s + ' s', Math.min(L + W - 12, Math.max(L + 14, L + W - s / 10 * W)), SC_H - 6);
  g.textAlign = 'left'; g.fillText('WAVEFORM · ' + (src === 'out' ? 'OUT (IN BEHIND)' : src === 'delta' ? 'DELTA x4' : 'IN'), L + 8, T + 14);
}
function drawStereo(g) {
  // goniometro con persistenza del fosforo
  const gc = SC.gonio, gg = gc.getContext('2d'), S = gc.width, c = S / 2;
  gg.fillStyle = 'rgba(6,5,4,.28)'; gg.fillRect(0, 0, S, S);
  const l = scSource('l'), r = scSource('r');
  let pk = 1e-6; for (let i = 0; i < l.length; i++) pk = Math.max(pk, Math.abs(l[i]), Math.abs(r[i]));
  const sc = c * 0.9 / Math.max(0.25, pk);
  gg.fillStyle = 'rgba(127,224,204,.55)';
  for (let i = 0; i < l.length; i += 2) {
    const m = (l[i] + r[i]) * 0.7071, s = (l[i] - r[i]) * 0.7071;
    gg.fillRect(c - s * sc, c - m * sc, 1.6, 1.6);
  }
  const box = SC_H - 16, gx = 60, gy = 8;
  g.drawImage(gc, gx, gy, box, box);
  g.strokeStyle = GRID; g.lineWidth = 1;
  g.beginPath(); g.arc(gx + box / 2, gy + box / 2, box / 2 - 2, 0, Math.PI * 2); g.stroke();
  g.beginPath(); g.moveTo(gx + box / 2, gy); g.lineTo(gx + box / 2, gy + box); g.moveTo(gx, gy + box / 2); g.lineTo(gx + box, gy + box / 2);
  g.moveTo(gx + 20, gy + 20); g.lineTo(gx + box - 20, gy + box - 20); g.moveTo(gx + box - 20, gy + 20); g.lineTo(gx + 20, gy + box - 20); g.stroke();
  g.fillStyle = TXT; g.textAlign = 'center';
  g.fillText('M', gx + box / 2, gy + 12); g.fillText('L', gx + 26, gy + 30); g.fillText('R', gx + box - 26, gy + 30); g.fillText('+S', gx + 10, gy + box / 2 - 6); g.fillText('-S', gx + box - 10, gy + box / 2 - 6);
  // storia della correlazione (10 s)
  const X = gx + box + 50, Y = 20, W = SC_W - X - 170, Hh = SC_H - 50;
  g.strokeStyle = GRID;
  for (const v of [1, 0.5, 0, -0.5, -1]) { const y = Y + (1 - v) / 2 * Hh; g.beginPath(); g.moveTo(X, y); g.lineTo(X + W, y); g.stroke(); g.textAlign = 'right'; g.fillText((v > 0 ? '+' : '') + v, X - 6, y + 3); }
  g.strokeStyle = AMB; g.lineWidth = 1.6; g.beginPath();
  SC.corrHist.forEach((v, i) => { const x = X + W - (SC.corrHist.length - 1 - i) / 199 * W, y = Y + (1 - v) / 2 * Hh; i ? g.lineTo(x, y) : g.moveTo(x, y); });
  g.stroke(); g.lineWidth = 1;
  g.fillStyle = TXT; g.textAlign = 'left'; g.fillText('CORRELATION · OUT · 10 s', X, Y - 6);
  // letture
  const RX = SC_W - 150;
  const big = (lab, val, y, bad) => { g.fillStyle = TXT; g.font = '600 10px "SF Mono", Menlo, monospace'; g.fillText(lab, RX, y); g.fillStyle = bad ? '#ff5a3c' : AMB; g.font = '700 22px "SF Mono", Menlo, monospace'; g.fillText(val, RX, y + 24); };
  big('CORR', (SC.last.corr >= 0 ? '+' : '') + SC.last.corr.toFixed(2), 30, SC.last.corr < 0);
  big('BALANCE', (Math.abs(SC.last.bal) < 0.05 ? '0.0' : (SC.last.bal > 0 ? 'R ' : 'L ') + Math.abs(SC.last.bal).toFixed(1)) + ' dB', 92, false);
  g.font = '600 10px "SF Mono", Menlo, monospace'; g.fillStyle = TXT; g.fillText('GONIO · ' + SC.src.toUpperCase(), gx + 4, SC_H - 6);
}

// ---------------------------------------------------------------- comandi dell'unita'
function scBuild() {
  scInit();
  const sel = document.getElementById('scopeSel');
  const views = [['stereo', 'STEREO'], ['wave', 'WAVE'], ['spectro', 'SPECTRO'], ['sono', 'SONO']];
  // quattro tasti a pressione con LED (come le memorie A-D): una vista per tasto
  sel.innerHTML = '<div class="klabel">DISPLAY</div><div class="vgrid"></div>';
  const grid = sel.querySelector('.vgrid');
  views.forEach(([k, t]) => {
    const b = document.createElement('button'); b.className = 'vbtn'; b.dataset.v = k; b.innerHTML = `<i></i>${t}`;
    b.onclick = () => { setView(k); if (typeof saveUi === 'function') saveUi(); };
    grid.append(b);
  });
  const setView = v => {
    SC.view = v;
    grid.querySelectorAll('.vbtn').forEach(b => b.classList.toggle('on', b.dataset.v === v));
    if (typeof UI !== 'undefined') UI.scopeView = v;
  };
  setView(SC.view);
  const srcBox = document.getElementById('scopeSrc');
  [['in', 'IN'], ['out', 'OUT'], ['delta', 'Δ DELTA']].forEach(([k, t]) => {
    const b = document.createElement('button'); b.textContent = t; b.className = k === SC.src ? 'on' : '';
    b.onclick = () => { SC.src = k; srcBox.querySelectorAll('button').forEach(x => x.classList.toggle('on', x === b)); if (typeof UI !== 'undefined') { UI.scopeSrc = k; saveUi(); } };
    srcBox.append(b);
  });
  return { setView, setSrc: k => { SC.src = k; srcBox.querySelectorAll('button').forEach((x, i) => x.classList.toggle('on', ['in', 'out', 'delta'][i] === k)); } };
}
