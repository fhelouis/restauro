// FCP RESTAURO - l'editor dentro la DAW (plugin RESTAURO, pagina SPECTRUM). Si carica prima di app.js: se la pagina e'
// aperta dal plugin, window.restauro diventa la stessa forma di quella dell'app, con un file solo (la traccia registrata).
// CAPTURE registra la traccia mentre la DAW suona; IN TRACK fa sentire nel progetto la versione lavorata.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
'use strict';
(() => {
  const R = window.restauro;
  if (!R || !R.editor) return;
  const E = R.editor, h = { armed: false, recording: false, inTrack: true, timeline: false, t: -1 };
  const q = s => document.querySelector(s);
  window.restauro = {
    plugin: true,
    send: cmd => E.send(cmd), onEvent: fn => E.onEvent(ev => fn(ev, 1)),
    newDoc: async () => 1, closeDoc() {}, setDirty() {}, confirm: async () => true, open: async () => null, reveal() {},
    save: p => E.save(String(p).split(/[\\/]/).pop().replace('Captured track', 'Track')),
    loadSettings: async () => { try { return JSON.parse(await R.store('editor')); } catch (e) { return null; } },
    saveSettings: d => R.storeSet('editor', JSON.stringify(d)),
    info: () => R.info().then(v => ({ version: String(v.version).split(' ')[0] })),
    store: n => R.store(n), storeSet: (n, t) => R.storeSet(n, t),
    openUrl: R.openUrl, account: R.account, setAccount: R.setAccount
  };
  let asked = false;
  function show() {
    const b = q('#bCapture'); if (!b) return;
    b.classList.toggle('on', h.armed); b.classList.toggle('rec', h.recording);
    b.querySelector('span').textContent = h.recording ? 'STOP ' + h.seconds.toFixed(1) + ' s' : h.armed ? 'PRESS PLAY' : 'CAPTURE';
    const t = q('#bTrack'); t.classList.toggle('on', h.inTrack && h.timeline && h.rate); t.disabled = !h.timeline || !h.rate;
    t.title = h.timeline ? (h.rate ? 'On: the DAW plays this restored version in place of the track, in time. Off: the original'
      : 'The project sample rate changed: capture the track again') : 'Capture the track while the DAW plays to use it in the project';
    q('#eCap').textContent = h.armed ? (h.recording ? 'RECORDING…' : 'NOW PRESS PLAY IN YOUR DAW') : 'CAPTURE THE TRACK';
    q('#eMsg').textContent = h.missing ? tr('The captured audio of this project is not on this computer: capture the track again.') : '';
  }
  window.PLUGINUI = {
    start() {
      document.body.classList.add('plugin', 'nomac');
      const f = q('.file');
      f.innerHTML = `<button class="tb cap" id="bCapture" title="Press, then play the track in your DAW: it stops when the DAW stops"><i></i><span>CAPTURE</span></button>
        <button class="tb trk" id="bTrack"><i></i>IN TRACK</button><div class="fname" id="fname" style="display:none"></div>`;
      const live = el('button', 'tb', 'LIVE CHAIN'); live.id = 'bLive'; live.title = 'Back to the live modules of the plug-in'; live.onclick = () => { location.href = '../index.html'; };
      q('#bExport').before(live);
      const e = q('#empty');
      e.querySelector('h1').textContent = 'See your track'; e.querySelector('p').innerHTML = 'Press CAPTURE and play the track in your DAW. When the DAW stops, its spectrum opens here:<br>clean it with the Assistant or by hand, and the project plays the restored version, in time.';
      e.querySelector('.erow').innerHTML = '<button class="tb big" id="eCap"></button>'; e.append(el('p', 'bad', '')); e.lastChild.id = 'eMsg';
      q('#bCapture').onclick = q('#eCap').onclick = () => {
        if (!h.armed && ST && ST.file && ST.hist.steps.length && !asked) { asked = true; setTimeout(() => { asked = false; }, 5000); toast('A new capture replaces this one and its edits. Press CAPTURE again to continue', null, true); return; }
        send({ cmd: 'capture', on: !h.armed });
      };
      q('#bTrack').onclick = () => send({ cmd: 'inTrack', on: !h.inTrack });
      show();
    },
    host(ev) {
      Object.assign(h, ev); show();
      // dove comincia la cattura nel progetto e la griglia della DAW (tempo, metro, battute): il righello segue la DAW
      window.HOSTGRID = ev.timeline && typeof ev.start === 'number' ? Object.assign({ start: ev.start, tempo: 0 }, ev.grid || {}) : null;
      if (ST) { ST.hostT = ev.playing ? ev.t : -1; if (ST.file && !document.querySelector('.ovl')) draw(); }
    }
  };
})();
