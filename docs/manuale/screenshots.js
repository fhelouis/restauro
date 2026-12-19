// FCP RESTAURO - immagini per manuali, sito e Factory (shots/restauro-<nome>-<lingua>.jpg) dall'interfaccia vera dell'editor
// (editor/ui), col motore finto DEMO di app.js (audio e spettro di prova). Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
// Uso (dalla cartella RESTAURO):
//   ../VIXER/FCP-VIXER-app/node_modules/electron/dist/Electron.app/Contents/MacOS/Electron docs/manuale/screenshots.js
const { app, BrowserWindow } = require('electron');
const path = require('path'), fs = require('fs'), os = require('os');
const out = path.join(__dirname, 'shots'), ED = path.join(__dirname, '..', '..', 'editor', 'ui');
const url = f => 'file://' + path.join(ED, f).split(path.sep).map(encodeURIComponent).join('/');
const params = JSON.parse(fs.readFileSync(path.join(ED, 'params.json'), 'utf8'));
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'rs-shot-'));
const wait = ms => new Promise(r => setTimeout(r, ms));
const MINI = ['noise', 'hum', 'mouth', 'ess', 'plosive', 'reverb', 'breath', 'level'];

// ponte finto per la pagina dentro la DAW (plugin.js) e per i moduli staccati (mini.js)
fs.writeFileSync(path.join(tmp, 'daw.js'), `
  window.restauro = { editor: { send: c => { if (window.__send) window.__send(c); return Promise.resolve(true); }, onEvent: fn => { window.__on = fn; }, save: () => {} },
    account: async () => ({ valid: true }), setAccount: async () => ({ ok: true }), info: async () => ({ version: '1.4.3' }),
    store: async n => n === 'lang' ? localStorage.getItem('restauro.lang') : null, storeSet: () => {}, openUrl: () => {} };`);
fs.writeFileSync(path.join(tmp, 'mini.js'), `
  let on = null, t = 0;
  const b64 = a => { const u = new Uint8Array(a.buffer); let s = ''; for (const x of u) s += String.fromCharCode(x); return btoa(s); };
  function feed() {
    const i = new Float32Array(1600), o = new Float32Array(1600);
    for (let k = 0; k < 1600; k++, t++) { const e = Math.max(0, Math.sin(t / 9000)), v = e * .3 * (Math.sin(t * .02) + .6 * Math.sin(t * .04) + .3 * Math.sin(t * .13)), n = .02 * (Math.random() - .5);
      i[k] = v + n; o[k] = v + n * .12; }
    on({ type: 'audio', sr: 48000, il: b64(i), ir: b64(i), ol: b64(o), or: b64(o) });
    on({ type: 'meters', m: { latency: 0, humHz: 50, humDb: -52, noiseDb: -61, levelDb: 2.1, pauseDb: -8, voiceHz: 118, events: Array(14).fill(7), mod: Array(14).fill(2) } });
  }
  window.restauro = { account: async () => ({ valid: true }), setAccount: async () => ({ ok: true }), store: async () => null, openUrl: () => {},
    onEvent: fn => { on = fn; }, send: c => { if (c.type === 'info') setTimeout(() => { on({ type: 'info', params: ${JSON.stringify(params)} }); setInterval(feed, 33); }, 50); } };`);

async function open(file, w, h, preload, lang, query) {
  const win = new BrowserWindow({ width: w, height: h, useContentSize: true, show: false, backgroundColor: '#0A0D0F',
    webPreferences: preload ? { preload: path.join(tmp, preload), contextIsolation: false, sandbox: false, backgroundThrottling: false } : { backgroundThrottling: false } });
  await win.loadURL(url(file) + (query || ''));
  await win.webContents.executeJavaScript(`localStorage.setItem('restauro.lang','${lang}'); void 0`);
  await new Promise(r => { win.webContents.once('did-finish-load', r); win.webContents.reload(); });
  await wait(900);
  return win;
}
const js = (win, code) => win.webContents.executeJavaScript(code + '; void 0');
const snap = async win => (await win.webContents.capturePage());
const save = (img, name, lang) => { fs.writeFileSync(path.join(out, `restauro-${name}-${lang}.jpg`), img.toJPEG(90)); console.log('shot', name, lang); };
const hello = JSON.stringify({ type: 'hello', params });

async function editor(name, lang) {
  const daw = name === 'daw';
  const win = await open('index.html', 1440, 900, daw ? 'daw.js' : null, lang);
  if (daw) {
    await js(win, `window.__send = c => { if (c.cmd !== 'hello') DEMO.send(c, ST); }; window.__on(${hello}); DEMO.send({ cmd: 'open', path: 'Captured track.wav' }, ST)`);
    await wait(700);
    await js(win, `window.__on({ type: 'host', armed: false, recording: false, inTrack: true, timeline: true, rate: true, playing: false, t: -1, seconds: 24 })`);
  } else {
    await js(win, `onEvent(${hello}, ST.id); window.__restauro.load('Interview.wav')`);
  }
  await wait(900);
  await js(win, `window.__restauro.select({ t0: 8.6, t1: 9.9, f0: 1200, f1: 7000 })`);
  if (name === 'window') await js(win, `window.__restauro.openModule('noise')`);
  if (name === 'assistant') await js(win, `window.__restauro.select(null); window.__restauro.say(${JSON.stringify(lang === 'it' ? 'C\'è un ronzio e troppa stanza' : 'There is a hum and too much room')}, false)`);
  if (name === 'chains') await js(win, `CHAINS.set(CHAINS.FACTORY[1], CHAINS.FACTORY[1].name)`);
  await wait(2500);
  save(await snap(win), name, lang);
  await js(win, 'localStorage.clear()');
  win.destroy();
}

async function modules(lang) {
  const tiles = [];
  for (const m of MINI) {
    const win = await open('mini/index.html', 300, 330, 'mini.js', lang, '?m=' + m);
    await wait(2600);
    const h = await win.webContents.executeJavaScript(`document.getElementById('mini').offsetHeight`);
    win.setContentSize(300, h); await wait(700);
    tiles.push((await snap(win)).toDataURL());
    win.destroy();
  }
  const page = path.join(tmp, 'grid.html');
  fs.writeFileSync(page, `<!DOCTYPE html><body style="margin:0;background:#151B1E;display:grid;grid-template-columns:repeat(4,300px);gap:16px;padding:20px;align-items:start">` +
    tiles.map(t => `<img src="${t}" style="width:300px;border-radius:8px;box-shadow:0 6px 22px rgba(0,0,0,.5)">`).join('') + '</body>');
  const win = new BrowserWindow({ width: 1288, height: 700, useContentSize: true, show: false });
  await win.loadFile(page); await wait(600);
  const h = await win.webContents.executeJavaScript('document.body.scrollHeight');
  win.setContentSize(1288, h); await wait(600);
  save(await snap(win), 'modules', lang);
  win.destroy();
}

app.on('window-all-closed', () => {});
app.whenReady().then(async () => {
  fs.mkdirSync(out, { recursive: true });
  try {
    for (const lang of ['it', 'en']) {
      for (const name of ['window', 'assistant', 'chains', 'daw']) await editor(name, lang);
      await modules(lang);
    }
  } catch (e) { console.error('ERRORE', e); process.exitCode = 1; }
  fs.rmSync(tmp, { recursive: true, force: true });
  app.quit();
});
