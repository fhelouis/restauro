// FCP RESTAURO - CHAINS: piu' moduli in fila. Catene pronte, catene proprie (salvate nel file comune "chains": le vedono
// sia l'app sia il plugin), catene ricavate dalla cronologia, e la stessa catena su tanti file.
// Un passo = { k: modulo, v: valori, on }. Si eseguono uno alla volta, con gli stessi comandi del pulsante RENDER: ogni passo
// resta in HISTORY e si puo' annullare da solo. Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
'use strict';
// l'assistente come passo di una catena: ha la sua scheda, ma non sta nell'elenco degli attrezzi
MODMAP.assist = { k: 'assist', name: 'Assistant', color: '#E8A06E', grp: '', gfx: 'assist', p: [
  { id: 'intent', name: 'What', labels: ['AUTO', 'TALK', 'SONG', 'MUSIC', 'OLD'], def: 0 }, { id: 'strength', name: 'Strength', labels: ['GENTLE', 'NORMAL', 'STRONG'], def: 1 }, { id: 'isolate', name: 'Music out', labels: ['NO', 'YES'], def: 0 }] };

const CHAINS = (() => {
  const S = (k, v) => ({ k, v: v || {}, on: true });
  const FACTORY = [
    ['Phone or Video Call', 'Holes, noise and missing highs of a call.', 'Buchi, rumore e acuti mancanti di una chiamata.', [S('dropouts'), S('assist', { intent: 1 }), S('recovery'), S('loudness', { target: -16 })]],
    ['Podcast Voice', 'A close microphone, ready to publish at -16 LUFS.', 'Microfono vicino, pronto da pubblicare a -16 LUFS.', [S('mouth'), S('plosive'), S('noise', { noiseRed: 10 }), S('breath', { breathRed: 8 }), S('ess'), S('level'), S('loudness', { target: -16 })]],
    ['Interview on Location', 'Lapel microphone outdoors: clothes, wind, street, room.', 'Microfonino fuori dallo studio: vestiti, vento, strada, stanza.', [S('rustle'), S('wind'), S('plosive'), S('noise', { noiseRed: 14 }), S('reverb', { verbRed: 8 }), S('level'), S('loudness', { target: -16 })]],
    ['Radio Mic', 'Dropouts, whistles and hiss of a wireless microphone.', 'Buchi, fischi e fruscio di un radiomicrofono.', [S('dropouts'), S('feedback'), S('hum', { humAmount: 70 }), S('noise', { noiseRed: 10 }), S('ess', { essRange: 4 })]],
    ['Live Vocal', 'A singer on stage: feedback, pops, a little less hall.', 'Voce dal palco: inneschi, plosive, un po\' meno sala.', [S('feedback'), S('plosive'), S('noise', { noiseRed: 8 }), S('reverb', { verbRed: 6, verbTime: 1.2 }), S('ess', { essRange: 4 })]],
    ['Voice Out of Music', 'Takes the voice out of a song or from over a music bed.', 'Tira fuori la voce da una canzone o da sopra una base.', [S('isolate', { voice: 0, rest: -60 }), S('noise', { noiseRed: 8 }), S('ess', { essRange: 3 })]],
    ['Music Without Voice', 'Keeps the music and takes the voice away.', 'Tiene la musica e toglie la voce.', [S('isolate', { voice: -60, rest: 0 })]],
    ['Old Vinyl', 'Ticks, crackle, rumble and groove noise.', 'Tic, crepitio, rombo e rumore del solco.', [S('click', { clickSens: 55, clickWidth: 2 }), S('crackle'), S('hum', { humAmount: 70 }), S('noise', { noiseRed: 8 })]],
    ['Old Tape', 'Tilted heads, wavering speed, dropouts and hiss.', 'Testine storte, velocità che ondeggia, buchi e fruscio.', [S('azimuth'), S('dropouts'), S('wow'), S('hum', { humAmount: 70 }), S('noise', { noiseRed: 12 })]],
    ['Acoustic Guitar', 'Squeaks on the strings and hiss, the notes untouched.', 'Striscio sulle corde e fruscio, le note intatte.', [S('click', { clickSens: 35 }), S('guitar', { squeak: 18, pick: 0, amp: 6 }), S('noise', { noiseRed: 8, noiseSmooth: 65 })]],
    ['Field Recording', 'Wind, hum and hiss, gently: the place stays.', 'Vento, ronzio e fruscio, con delicatezza: il luogo resta.', [S('wind', { windRed: 18 }), S('click', { clickSens: 35 }), S('hum'), S('noise', { noiseRed: 7, noiseSmooth: 70 })]],
    ['Audiobook', 'Clean, close and even, at -19 LUFS with peaks under -3 dB.', 'Pulito, vicino e uniforme, a -19 LUFS con i picchi sotto -3 dB.', [S('mouth', { mouthSens: 60 }), S('plosive'), S('noise', { noiseRed: 12 }), S('breath', { breathRed: 12 }), S('ess'), S('level', { levelStrength: 60 }), S('loudness', { target: -19, ceiling: -3 })]],
    ['Assistant for Streaming', 'The assistant cleans, then -16 LUFS.', 'Pulisce l\'assistente, poi -16 LUFS.', [S('assist'), S('loudness', { target: -16 })]],
    ['Assistant for TV', 'The assistant cleans, then -23 LUFS.', 'Pulisce l\'assistente, poi -23 LUFS.', [S('assist'), S('loudness', { target: -23 })]]
  ].map(([name, en, it, steps]) => ({ name, en, it, steps }));

  let yours = [], cur = { name: '', steps: [] }, link = null, page = false, running = 0;
  const copy = x => JSON.parse(JSON.stringify(x));
  // valori completi: cio' che la catena non dice resta alla partenza del modulo, non a come sono ora le manopole
  const full = st => { const v = {}; for (const p of MODMAP[st.k].p) { const i = info(MODMAP[st.k], p); v[i.id] = i.def; } return Object.assign(v, st.v); };
  const ok = c => c && typeof c.name === 'string' && Array.isArray(c.steps) && c.steps.every(s => s && MODMAP[s.k]);
  async function read() { try { const j = JSON.parse(await store.get('chains') || '[]'); yours = Array.isArray(j) ? j.filter(ok) : []; } catch (e) { yours = []; } }

  // ---------- esecuzione
  // manda un comando e aspetta che il servizio abbia finito: null = fatto, se no il motivo
  function exec(d, cmd) {
    return new Promise(res => {
      d.wait = { started: false, err: null, res: e => { d.wait = null; res(e); } };
      Promise.resolve(send(cmd, d)).then(x => { if (x === false && d.wait) d.wait.res('the audio service is not running'); });
    });
  }
  function settle(d, ev) {  // chiamata da onEvent per ogni evento del servizio
    const w = d.wait; if (!w) return;
    if (ev.type === 'busy') { if (ev.on) w.started = true; else if (w.started) w.res(w.err); }
    else if (ev.type === 'error') { if (w.started) w.err = ev.message; else w.res(ev.message); }
    else if (ev.type === 'saved' || ev.type === 'loaded') w.res(null);
    else if (ev.type === 'service' && !ev.ok) w.res('the audio service stopped');
  }
  const SKIP = /nothing|no gaps|not found|no .* found|already|needs a stereo|is mono/i;
  async function steps(ch, d, show) {
    const list = ch.steps.filter(s => s.on !== false), sel = selCmd(d), notes = []; let done = 0;
    d.chain = { stop: false };
    for (let n = 0; n < list.length && !d.chain.stop; n++) {
      const st = list[n], m = MODMAP[st.k], v = full(st);
      d.chain.text = `${m.name.toUpperCase()} · ${n + 1} / ${list.length}`; d.busyText = d.chain.text; if (show) show(n, list.length, m.name);
      let cmd;
      if (st.k === 'assist') cmd = { cmd: 'assist', intent: v.intent, strength: v.strength, apply: true, isolate: v.isolate > .5, sel };
      else {
        if (st.k === 'noise' && v.noiseMode > .5 && !d.profile) v.noiseMode = 0;  // nessun rumore imparato su questo file: si segue da solo
        let why = ''; cmd = modCmd(st.k, 'apply', { v, d, sel, fail: t => { why = t; } });
        if (!cmd) { notes.push(m.name + ': ' + tr(why)); continue; }
      }
      const was = d.hist.pos; d.nextStep = { k: st.k, v: copy(v) };
      const err = await exec(d, cmd); d.nextStep = null;
      if (err === 'cancelled') { d.chain.stop = true; break; }
      if (err) { notes.push(m.name + ': ' + err); continue; }
      if (d.hist.pos > was) done++;
      if (st.k === 'timepitch' && v.time && sel.t1 > sel.t0) sel.t1 = sel.t0 + (sel.t1 - sel.t0) * v.time / 100;
    }
    const stop = d.chain.stop; d.chain = null; d.busyText = ''; if (isCur(d)) showBusy();
    return { done, notes, stop };
  }
  async function run(ch = cur) {
    const d = ST; if (!d || !d.file) { toast(PLUGIN ? 'Capture the track first' : 'Open a file first', null, true); return null; }
    if (d.busy || d.chain) return null;
    if (!ch.steps.some(s => s.on !== false)) { toast('The chain is empty: add tools with the + on their cards, or load one below', null, true); return null; }
    running++; paint();
    const r = await steps(ch, d, n => { running = n + 1; paint(); }); running = 0; paint();
    const nm = ch.name ? ch.name + ': ' : '';
    toast(nm + (r.stop ? T('stopped', 'fermata') + ', ' : '') + T(`${r.done} step${r.done === 1 ? '' : 's'} done`, `${r.done} pass${r.done === 1 ? 'o fatto' : 'i fatti'}`) + (r.notes.length ? '. ' + T('Left out: ', 'Saltati: ') + r.notes.join('; ') : ''), null, false, r.notes.length ? 9000 : 0);
    return r;
  }

  // ---------- tanti file: ognuno col suo servizio, uno dopo l'altro; il nuovo WAV va accanto all'originale e non copre niente
  const BATCH = new Map();
  async function many(list) {
    if (!cur.steps.some(s => s.on !== false)) { toast('The chain is empty: add tools with the + on their cards, or load one below', null, true); return; }
    if (!API) { toast('Open a file first', null, true); return; }
    const paths = [].concat(list || await API.open() || []); if (!paths.length) return;
    closeOvl(); const ch = copy(cur), o = el('div', 'ovl'), p = el('div', 'panel'); let stop = false, now = null;
    p.innerHTML = `<h2><img src="r.svg" alt="">${esc(ch.name || T('CHAIN', 'CATENA'))}</h2><p>${T('A new WAV is saved next to each file. The originals are never touched.', 'Accanto a ogni file si salva un WAV nuovo. Gli originali non si toccano mai.')}</p><div class="batch"></div><div class="acts"><button class="tb" id="bxGo">STOP</button></div>`;
    const rows = paths.map(x => { const r = el('div', 'brow', `<b>${esc(x.split(/[\\/]/).pop())}</b><span></span>`); r.title = x; p.querySelector('.batch').append(r); return r; });
    o.append(p); $('#app').append(o); o.classList.add('keep');
    const btn = p.querySelector('#bxGo'); btn.onclick = () => { if (stop || btn.dataset.end) { o.remove(); return; } stop = true; if (now) { if (now.chain) now.chain.stop = true; send({ cmd: 'cancel' }, now); } };
    let good = 0;
    for (let i = 0; i < paths.length && !stop; i++) {
      const say = (t, c) => { rows[i].className = 'brow ' + (c || 'now'); rows[i].lastChild.textContent = t; };
      say(T('opening…', 'apro…')); rows[i].scrollIntoView({ block: 'nearest' });
      const d = newState(await API.newDoc()); BATCH.set(d.id, d); now = d;
      try {
        let e = await exec(d, { cmd: 'open', path: paths[i] }); if (e) throw e;
        const r = await steps(ch, d, (n, N, name) => say(`${name} ${n + 1}/${N}`)); if (r.stop) { say(T('stopped', 'fermato'), 'bad'); break; }
        const out = await API.freeName(paths[i]); e = await exec(d, { cmd: 'save', path: out }); if (e) throw e;
        say('✓ ' + out.split(/[\\/]/).pop() + (r.notes.length ? ' · ' + T('left out: ', 'saltati: ') + r.notes.join('; ') : ''), 'ok'); rows[i].title = out; rows[i].onclick = () => API.reveal(out); good++;
      } catch (e) { say(String(e && e.message || e), 'bad'); }
      finally { BATCH.delete(d.id); API.closeDoc(d.id); now = null; }
    }
    btn.dataset.end = 1; btn.textContent = 'CLOSE'; toast(T(`${good} of ${paths.length} files done`, `${good} file su ${paths.length} fatti`));
    return good;
  }
  // eventi dei file nascosti
  function batchEvent(ev, d) {
    if (ev.type === 'loaded') Object.assign(d, { file: ev.path, fs: ev.fs, ch: ev.channels, dur: ev.seconds, t1: ev.seconds });
    else if (ev.type === 'history') { d.hist = ev; d.profile = ev.profile; if (ev.seconds) d.dur = ev.seconds; }
    else if (ev.type === 'busy') d.busy = ev.on;
    settle(d, ev);
  }

  // ---------- pagina
  const setPage = on => { page = on; $('#chainPage').style.display = on ? '' : 'none'; $('#modPage').style.display = on ? 'none' : ''; document.querySelectorAll('#sideTabs button').forEach((b, i) => b.classList.toggle('on', (i === 1) === on)); if (on) paint(); };
  function paint() {
    const n = $('#tabCount'); n.textContent = cur.steps.length || ''; if (!page) return;
    $('#chName').value = cur.name; $('#chName').placeholder = T('New chain', 'Catena nuova');
    const box = $('#chSteps'); box.innerHTML = '';
    let pos = 0;
    cur.steps.forEach((st, i) => {
      const m = MODMAP[st.k], on = st.on !== false; if (on) pos++;
      const r = el('div', 'step' + (on ? '' : ' off') + (link === st ? ' sel' : '') + (running && on && pos === running ? ' now' : ''), `<i></i>${icon(st.k, m.color)}<span>${esc(m.name)}</span><button>×</button>`);
      r.style.setProperty('--c', m.color); r.dataset.h = 'ch.step'; r.dataset.n = m.name; r.dataset.i = i;
      r.querySelector('i').onclick = e => { e.stopPropagation(); st.on = !on; paint(); };
      r.querySelector('button').onclick = e => { e.stopPropagation(); cur.steps.splice(i, 1); if (link === st) link = null; paint(); };
      r.onmousedown = e => { if (e.target.tagName !== 'SPAN' && e.target !== r) return; drag = { i, y: e.clientY, moved: false, st }; e.preventDefault(); };
      box.append(r);
    });
    if (!cur.steps.length) box.append(el('div', 'none', T('Add tools with the + on their cards,<br>or load a chain below.', 'Aggiungi attrezzi col + delle schede,<br>o carica una catena qui sotto.')));
    $('#chRun').disabled = !cur.steps.length; $('#chMany').style.display = PLUGIN ? 'none' : '';
    const lib = $('#chLib'); lib.innerHTML = '';
    const sec = (t, list, mine) => {
      lib.append(el('h3', '', t)); if (!list.length) lib.append(el('div', 'none', T('Nothing saved yet', 'Ancora niente di salvato')));
      list.forEach(c => {
        const r = el('div', 'lib' + (cur.name === c.name ? ' cur' : ''), `<span>${esc(c.name)}</span><em>${c.steps.length}</em>${mine ? '<button>×</button>' : ''}`);
        r.onclick = () => set(c); if (mine) { r.dataset.h = 'ch.load'; r.querySelector('button').dataset.h = 'ch.del'; r.querySelector('button').onclick = e => { e.stopPropagation(); del(c, e.target); }; }
        else { r.dataset.t = T(c.en, c.it) + ' ' + c.steps.map(s => MODMAP[s.k].name).join(' → '); r.dataset.n = c.name; }
        lib.append(r);
      });
    };
    sec(T('YOURS', 'LE TUE'), yours, true); sec(T('READY-MADE', 'GIÀ PRONTE'), FACTORY, false);
  }
  let drag = null;
  window.addEventListener('mousemove', e => {
    if (!drag) return; if (Math.abs(e.clientY - drag.y) > 4) drag.moved = true; if (!drag.moved) return;
    const rows = [...document.querySelectorAll('#chSteps .step')]; let j = rows.findIndex(r => { const b = r.getBoundingClientRect(); return e.clientY < b.top + b.height / 2; }); if (j < 0) j = rows.length;
    const i = cur.steps.indexOf(drag.st); if (j > i) j--; if (j !== i) { cur.steps.splice(i, 1); cur.steps.splice(j, 0, drag.st); paint(); }
  });
  window.addEventListener('mouseup', () => { const d = drag; drag = null; if (d && !d.moved) open(d.st); });

  // clic su un passo: la sua scheda; da li' in poi le manopole scrivono nel passo
  function open(st) {
    link = null; Object.assign(vals(st.k), full(st)); const c = openModule(st.k); c.sync(); if (c.refs) c.refs(); link = st; paint();
  }
  const touch = k => { if (link && link.k === k) link.v = copy(vals(k)); };
  const closed = k => { if (link && link.k === k) { link = null; paint(); } };
  const loose = k => { if (link && link.k === k) { link = null; paint(); } };  // aperta dall'elenco: manopole libere
  function set(c, name) { cur = { name: name != null ? name : c.name || '', steps: copy(c.steps).map(s => ({ k: s.k, v: s.v || {}, on: s.on !== false })) }; link = null; setPage(true); }
  function add(k, v) { const st = { k, v: copy(v || vals(k)), on: true }; cur.steps.push(st); link = CARDS.has(k) ? st : null; paint(); toast(T(`${MODMAP[k].name} added to the chain (step ${cur.steps.length})`, `${MODMAP[k].name} aggiunto alla catena (passo ${cur.steps.length})`)); }
  async function save() {
    if (!cur.steps.length) { toast('The chain is empty: add tools with the + on their cards, or load one below', null, true); return; }
    let name = $('#chName').value.trim();
    if (!name || FACTORY.some(c => c.name === name)) name = (name || T('My chain', 'La mia catena')) + (name ? T(' (mine)', ' (mia)') : '');
    await read();  // un'altra finestra o il plugin potrebbero averne salvate altre
    const c = { name, steps: cur.steps.map(s => { const x = copy(s); if (x.v.ref && typeof x.v.ref === 'string') delete x.v.ref; return x; }) }, i = yours.findIndex(y => y.name === name);
    if (i >= 0) yours[i] = c; else yours.push(c); yours.sort((a, b) => a.name.localeCompare(b.name));
    cur.name = name; store.set('chains', JSON.stringify(yours)); paint(); toast('Chain saved');
  }
  async function del(c, b) {
    if (!b.dataset.sure) { b.dataset.sure = 1; b.textContent = T('DELETE', 'CANCELLA'); b.classList.add('sure'); setTimeout(() => { if (b.isConnected) paint(); }, 3500); return; }
    await read(); yours = yours.filter(y => y.name !== c.name); store.set('chains', JSON.stringify(yours)); paint();
  }
  function history() {
    if (!ST.file || !ST.hist.pos) { toast('Nothing done yet on this file', null, true); return; }
    const l = (ST.rec || []).slice(0, ST.hist.pos).filter(Boolean); if (!l.length) { toast('This file was not edited with tools that fit a chain', null, true); return; }
    set({ name: '', steps: l });
  }
  // cronologia del file: a ogni passo il suo modulo coi valori (serve a FROM HISTORY)
  function record(d, ev) {
    const a = d.rec = (d.rec || []).slice(0, ev.steps.length);
    if (d.nextStep && ev.pos === ev.steps.length && ev.pos > d.hist.pos) { for (let i = 0; i < ev.pos; i++) if (!a[i] || a[i] === d.nextStep) a[i] = null; a[ev.pos - 1] = d.nextStep; }  // l'assistente puo' fare due passi: conta una volta
  }

  async function start() {
    $('#sideTabs').children[0].onclick = () => setPage(false); $('#sideTabs').children[1].onclick = () => setPage(true);
    $('#chName').oninput = e => { cur.name = e.target.value; }; $('#chName').onkeydown = e => { e.stopPropagation(); if (e.key === 'Enter') save(); };
    $('#chRun').onclick = () => run(); $('#chSave').onclick = save; $('#chNew').onclick = () => set({ name: '', steps: [] }); $('#chHist').onclick = history; $('#chMany').onclick = () => many();
    const s = $('#chAdd'); s.innerHTML = '<option value="">+ ADD A TOOL</option><option value="assist">Assistant</option>' + MODS.map(g => `<optgroup label="${esc(g.grp)}">` + g.mods.filter(m => !m.act).map(m => `<option value="${m.k}">${esc(m.name)}</option>`).join('') + '</optgroup>').join('');
    s.onchange = () => { if (s.value) { const st = { k: s.value, v: {}, on: true }; cur.steps.push(st); s.value = ''; open(st); } };
    await read(); paint();
  }
  return { FACTORY, start, set, add, run, many, open, touch, closed, loose, settle, record, batchEvent, batch: BATCH, paint, setPage, save, get cur() { return cur; }, get yours() { return yours; }, full };
})();
