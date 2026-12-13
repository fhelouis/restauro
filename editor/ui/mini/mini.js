// FCP RESTAURO - plugin di un solo modulo ("RESTAURO Noise"...): poche manopole e una grafica viva della traccia.
// Dietro in grigio quello che entra, davanti a colori quello che esce: la differenza e' il lavoro del modulo.
// Parla col plugin come il pannello grande (vedi RestauroCore.h): set, begin, end, learn; params, info, meters, audio.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
'use strict';
(() => {
  const R = window.restauro || null, K = new URLSearchParams(location.search).get('m') || 'noise', M = MODMAP[K];
  const V = { mix: 100, output: 0, delta: 0 }, ctl = [], SPEC = ['noise', 'reverb', 'ess', 'plosive', 'tone', 'hum', 'wind'].includes(K);
  let meters = null, learning = false, profile = false;
  $('#name').textContent = M.name.toUpperCase(); document.title = 'RESTAURO ' + M.name;
  const tx = o => R && R.send(o), set = id => tx({ type: 'set', id, value: V[id] });
  const on = { begin: i => tx({ type: 'begin', id: i.id }), end: i => tx({ type: 'end', id: i.id }), change: i => { set(i.id); rules(); } };
  const tap = i => { on.begin(i); on.change(i); on.end(i); };
  function rules() { const dis = disabledBy(K, V); for (const { i, e } of ctl) e.classList.toggle('dis', !!dis[i.id]); }

  function build() {
    const box = $('#knobs'); box.innerHTML = ''; ctl.length = 0;
    const is = M.p.map(p => info(M, p)); for (const i of is) if (!(i.id in V)) V[i.id] = i.def;
    for (const i of is.filter(isChoice).concat(is.filter(i => !isChoice(i)))) { const e = isChoice(i) ? choice(i, V, tap, M) : knob(M, i, V, on); ctl.push({ i, e }); box.append(e); }
    const nc = is.filter(isChoice).length, nk = is.length - nc;
    H = 30 + 92 + 33 * nc + 76 * Math.ceil(nk / 4) + 36 + 8; $('#mini').style.height = H + 'px';
    num($('#nMix'), 'MIX', 'mix', 0, 100, 100, v => Math.round(v) + '%'); num($('#nOut'), 'OUT', 'output', -12, 12, 0, v => (v > 0 ? '+' : '') + v.toFixed(1) + ' dB');
    rules(); size();
  }
  function num(e, name, id, min, max, def, f) {
    const i = { id }, show = () => { e.innerHTML = name + '<b>' + f(V[id]) + '</b>'; }; let d = null; e.show = show; show();
    if (e.bound) return; e.bound = true;
    e.addEventListener('mousedown', x => { d = { y: x.clientY, v: V[id] }; on.begin(i); x.preventDefault(); });
    window.addEventListener('mousemove', x => { if (d) { V[id] = clamp(d.v + (d.y - x.clientY) * (max - min) / (x.shiftKey ? 900 : 180), min, max); show(); set(id); } });
    window.addEventListener('mouseup', () => { if (d) on.end(i); d = null; });
    e.addEventListener('dblclick', () => { V[id] = def; show(); tap(i); });
  }
  let H = 260;
  function size() { const z = Math.max(.3, Math.min(innerWidth / 300, innerHeight / H)); dprScale = z; $('#mini').style.transform = `translateX(${Math.max(0, (innerWidth - 300 * z) / 2)}px) scale(${z})`; }
  window.addEventListener('resize', size);

  $('#delta').onclick = () => { V.delta = V.delta > .5 ? 0 : 1; $('#delta').classList.toggle('on', V.delta > .5); tap({ id: 'delta' }); };
  $('#logo').onclick = () => R && R.openUrl('https://felicianochiriaco.it');
  if (M.learn) {
    const b = $('#learn'); b.style.display = ''; b.dataset.t = T('Play a piece with only noise, press LEARN, press it again to finish', 'Suona un pezzo con solo rumore, premi LEARN, premi di nuovo per finire');
    b.onclick = () => { learning = !learning; tx({ type: 'learn', on: learning }); if (!learning) { V.noiseMode = 1; tap({ id: 'noiseMode' }); sync(); } };
  }
  const sync = () => { for (const { e } of ctl) e.show(); $('#nMix').show && ($('#nMix').show(), $('#nOut').show()); $('#delta').classList.toggle('on', V.delta > .5); rules(); };

  // ---------- grafica viva
  const N = 1 << 17, inB = new Float32Array(N), outB = new Float32Array(N); let W = 0, sr = 48000, last = 0, sIn = null, sOut = null;
  const f32 = t => { const b = atob(t), u = new Uint8Array(b.length); for (let i = 0; i < b.length; i++) u[i] = b.charCodeAt(i); return new Float32Array(u.buffer, 0, u.length >> 2); };
  function audio(ev) {
    const a = f32(ev.il), b = f32(ev.ir), c = f32(ev.ol), d = f32(ev.or); sr = ev.sr; let pk = 0;
    for (let i = 0; i < a.length; i++) { const x = inB[(W + i) % N] = (a[i] + b[i]) / 2; outB[(W + i) % N] = (c[i] + d[i]) / 2; pk = Math.max(pk, Math.abs(x)); }
    W += a.length; if (pk > 2e-4) last = performance.now();
  }
  const FN = 2048, win = Float32Array.from({ length: FN }, (_, i) => .5 - .5 * Math.cos(2 * Math.PI * i / FN));
  function fft(buf, end) {  // spettro in dB (0 = sinusoide a fondo scala)
    const re = new Float32Array(FN), im = new Float32Array(FN);
    for (let i = 0, j = 0; i < FN; i++) { re[j] = buf[((end - FN + i) % N + N) % N] * win[i]; let k = FN >> 1; while (j & k) { j ^= k; k >>= 1; } j |= k; }
    for (let len = 2; len <= FN; len <<= 1) { const a = -2 * Math.PI / len, h = len >> 1; for (let k = 0; k < h; k++) { const c = Math.cos(a * k), s = Math.sin(a * k); for (let i = k; i < FN; i += len) { const r = re[i + h] * c - im[i + h] * s, q = re[i + h] * s + im[i + h] * c; re[i + h] = re[i] - r; im[i + h] = im[i] - q; re[i] += r; im[i] += q; } } }
    const o = new Float32Array(FN / 2); for (let i = 0; i < FN / 2; i++) o[i] = 20 * Math.log10(Math.hypot(re[i], im[i]) * 4 / FN + 1e-9); return o;
  }
  function paint() {
    requestAnimationFrame(paint);
    const c = $('#live'), lat = meters ? meters.latency : 0, live = performance.now() - last < 1200;
    if (!live) { if (!paint.idle || paint.key !== JSON.stringify(V) + profile + dprScale) { gfx(c, M, V, profile); paint.idle = true; paint.key = JSON.stringify(V) + profile + dprScale; } sIn = null; return; }
    paint.idle = false;
    const g = fit(c), w = 300, h = 92;
    if (SPEC) {
      const a = fft(inB, W - lat), b = fft(outB, W), f0 = K === 'hum' ? 30 : K === 'wind' ? 24 : 60, f1 = K === 'hum' ? 1500 : K === 'plosive' || K === 'wind' ? 4000 : 18000;
      if (!sIn) { sIn = a; sOut = b; } else for (let i = 0; i < a.length; i++) { sIn[i] = Math.max(a[i], sIn[i] - 2.2); sOut[i] = Math.max(b[i], sOut[i] - 2.2); }
      for (const f of K === 'hum' ? [50, 100, 200, 500, 1000] : [100, 1000, 10000]) { const x = Math.log(f / f0) / Math.log(f1 / f0) * w; g.strokeStyle = '#131c1e'; line(g, x, 0, x, h); }
      const path = s => { g.beginPath(); g.moveTo(0, h); for (let x = 0; x <= w; x += 1.5) { const fa = f0 * Math.pow(f1 / f0, x / w), fb = f0 * Math.pow(f1 / f0, (x + 1.5) / w), p = fa * FN / sr, q = Math.max(p + 1, fb * FN / sr); let m; if (q - p <= 1.01) { const i = Math.floor(p), t = p - i; m = s[i] * (1 - t) + s[Math.min(i + 1, FN / 2 - 1)] * t; } else { m = -200; for (let i = Math.floor(p); i < q && i < FN / 2; i++) m = Math.max(m, s[i]); } g.lineTo(x, h - clamp((m + 108) / 100, 0, 1) * (h - 4)); } g.lineTo(w, h); g.closePath(); };
      path(sIn); g.fillStyle = 'rgba(138,145,143,.38)'; g.fill(); path(sOut); g.fillStyle = M.color; g.globalAlpha = .78; g.fill(); g.globalAlpha = 1;
    } else {
      const T = Math.floor(sr * 1.6), per = T / w, mid = h / 2, st = Math.max(1, Math.floor(per / 90)), end = Math.floor(W / per) * per;
      const draw = (buf, off, col) => { g.fillStyle = col; g.beginPath(); for (let x = 0; x < w; x++) { let a = 0, b = 0; const s0 = Math.floor(end - T + x * per) - off; for (let i = 0; i < per; i += st) { const v = buf[((s0 + i) % N + N) % N]; if (v < a) a = v; if (v > b) b = v; } const sc = v => Math.sign(v) * Math.pow(Math.min(1, Math.abs(v)), .6) * (mid - 2); g.rect(x, mid - sc(b), 1, Math.max(.7, sc(b) - sc(a))); } g.fill(); };
      const vol = K === 'level'; if (!vol) draw(inB, lat, 'rgba(150,158,155,.5)'); draw(outB, 0, vol ? 'rgba(63,179,160,.75)' : M.color); if (vol) draw(inB, lat, 'rgba(238,231,216,.45)');
    }
  }
  function status() {
    const m = meters, x = MODORDER_ENGINE.indexOf(K); if (!m) return; const ev = (m.events || [])[x] || 0, md = (m.mod || [])[x] || 0;
    const t = { hum: m.humDb > -90 ? `${m.humHz.toFixed(1)} Hz  ${m.humDb.toFixed(0)} dB` : 'no hum', noise: m.learning ? 'learning…' : m.noiseDb > -150 ? `noise ${m.noiseDb.toFixed(0)} dB` : '', level: `${m.levelDb > 0 ? '+' : ''}${m.levelDb.toFixed(1)} dB`, pause: `${m.pauseDb.toFixed(0)} dB`,
      tone: m.voiceHz > 0 ? `voice ${m.voiceHz.toFixed(0)} Hz` : '', reverb: `-${md.toFixed(1)} dB`, clip: `${ev} peaks`, click: `${ev} clicks`, crackle: `${ev} ticks`, mouth: `${ev} clicks`, plosive: `${ev} pops`, breath: `${ev} breaths`, ess: `-${md.toFixed(1)} dB`, wind: `-${md.toFixed(1)} dB` }[K];
    const quiet = performance.now() - last > 1200 && 'level pause reverb ess wind'.includes(K);  // a DAW ferma questi valori non dicono niente
    const s = m.locked ? 'email needed' : quiet ? '' : t || ''; if ($('#info').textContent !== s) $('#info').textContent = s;
    const l = $('#led'), a = md > .3 && !quiet; l.style.background = a ? M.color : '#39423f'; l.style.boxShadow = a ? '0 0 7px ' + M.color : 'none';
  }
  const MODORDER_ENGINE = ['clip', 'click', 'crackle', 'hum', 'plosive', 'noise', 'reverb', 'breath', 'ess', 'mouth', 'tone', 'level', 'pause', 'wind'];

  async function gate() {
    const a = await R.account(); if (a && a.valid) return;
    const o = el('div', '', `<span>RESTAURO is free. Enter your email once, for all the FCP plug-ins.</span><div><input type="email" placeholder="Your email"><button>OK</button></div><small></small>`); o.id = 'gate'; $('#mini').append(o);
    const inp = o.querySelector('input'), go = async () => { const e = inp.value.trim().toLowerCase(), m = o.querySelector('small'); if (!/^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(e)) { m.textContent = 'Invalid email address.'; return; } m.textContent = 'Checking…'; const r = await R.setAccount(e, 'en'); if (r && r.ok) o.remove(); else m.textContent = 'Invalid email address.'; };
    o.querySelector('button').onclick = go; inp.addEventListener('keydown', e => { e.stopPropagation(); if (e.key === 'Enter') go(); });
  }
  // la tendina che spiega: lingua scelta nell'app o nel plugin grande
  for (const [q, h] of [['#name', 'm:' + K], ['#nMix', 'mini.mix'], ['#nOut', 'mini.out'], ['#delta', 'mini.delta']]) $(q).dataset.h = h;
  if (R && R.store) R.store('lang').then(l => { if (l === 'it' || l === 'en') LANG = l; }).catch(() => {});
  if (R) {
    R.onEvent(ev => {
      if (ev.type === 'info') { for (const p of ev.params) PARAMS[p.id] = p; build(); }
      else if (ev.type === 'params') { Object.assign(V, ev.values); sync(); }
      else if (ev.type === 'meters') { meters = ev.m; status(); }
      else if (ev.type === 'audio') audio(ev);
      else if (ev.type === 'profile') { profile = ev.valid; learning = ev.learning; const b = $('#learn'); b.classList.toggle('on', learning); b.classList.toggle('ok', profile && !learning); b.textContent = learning ? 'STOP' : profile ? 'LEARNED' : 'LEARN'; }
    });
    tx({ type: 'info' }); gate();
  } else fetch('../params.json').then(r => r.json()).then(p => {  // prova nel browser: voce finta
    for (const x of p) PARAMS[x.id] = x; build(); let t = 0;
    if (new URLSearchParams(location.search).get('live')) { meters = { latency: 0, humHz: 50, humDb: -52, noiseDb: -61, levelDb: 2.1, pauseDb: -8, voiceHz: 118, events: Array(14).fill(7), mod: Array(14).fill(2) }; setInterval(() => { for (let i = 0; i < 1600; i++, t++) { const e = Math.max(0, Math.sin(t / 9000)), v = e * .3 * (Math.sin(t * .02) + .6 * Math.sin(t * .04) + .3 * Math.sin(t * .13)), n = (Math.random() - .5) * .02, k = t % 14000 < 12 ? .6 : 0; inB[(W + i) % N] = v + n + k; outB[(W + i) % N] = v + n * .2; } W += 1600; last = performance.now(); status(); }, 33); }
  });
  paint();
})();
