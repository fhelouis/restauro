// FCP RESTAURO · EDITOR (Electron). L'audio non gira qui: e' il servizio nativo `restaurod` (C++), figlio dell'app,
// con comandi ed eventi a righe JSON su stdin/stdout. Se l'app si chiude, restaurod vede stdin chiuso ed esce.
// Un servizio per ogni file aperto: cosi' si ascolta o si lavora su uno mentre un altro elabora. Piu' finestre, ognuna coi suoi file.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
// avvio in sviluppo (da RESTAURO/editor): ../../VIXER/FCP-VIXER-app/node_modules/electron/dist/Electron.app/Contents/MacOS/Electron .
// prova automatica: RESTAURO_SELFTEST=<cartella> RESTAURO_SELFTEST_FILE=<file.wav> (RESTAURO_NULL_AUDIO=1: senza scheda audio)
'use strict';
const { app, BrowserWindow, ipcMain, dialog, shell, Menu } = require('electron');
const { spawn } = require('child_process');
const fs = require('fs'), path = require('path');
const account = require('./account');

app.setName('FCP RESTAURO');
if (process.env.RESTAURO_USERDATA) app.setPath('userData', process.env.RESTAURO_USERDATA);
const SELFTEST = process.env.RESTAURO_SELFTEST || '';
const SERVICE = process.platform === 'win32' ? 'restaurod.exe' : 'restaurod';
function servicePath() {
  const packed = path.join(process.resourcesPath || '', SERVICE);
  if (app.isPackaged && fs.existsSync(packed)) return packed;
  const cross = path.join(__dirname, '..', 'build', process.platform === 'win32' ? 'win-x64' : 'linux-x64', SERVICE);
  if (process.platform !== 'darwin' && fs.existsSync(cross)) return cross;
  return path.join(__dirname, '..', 'build', SERVICE);
}

let quitting = false, nextDoc = 1;
const pendingOpen = [];
const DOCS = new Map();   // id -> { id, win, child, buf, hello, restarts }
const DIRTY = new Set();  // finestre con modifiche non esportate
const stderr = [], waiters = [];
const settingsFile = () => path.join(app.getPath('userData'), 'settings.json');
const mainWin = () => BrowserWindow.getFocusedWindow() || BrowserWindow.getAllWindows()[0] || null;

function toUI(ev, win = mainWin(), id = null) { if (win && !win.isDestroyed()) win.webContents.send('rs-event', ev, id); }
function onLine(doc, line) {
  let ev; try { ev = JSON.parse(line); } catch (e) { return; }
  for (let i = waiters.length - 1; i >= 0; i--) if (waiters[i].type === ev.type && (!waiters[i].test || waiters[i].test(ev, doc))) { waiters[i].resolve(ev); waiters.splice(i, 1); }
  toUI(ev, doc.win, doc.id);
}
const waitFor = (type, ms = 120000, test = null) => new Promise((resolve, reject) => {
  const w = { type, resolve, test }; waiters.push(w);
  setTimeout(() => { const i = waiters.indexOf(w); if (i >= 0) { waiters.splice(i, 1); reject(new Error('timeout: ' + type)); } }, ms);
});

function startService(doc) {
  const exe = servicePath();
  if (!fs.existsSync(exe)) { toUI({ type: 'service', ok: false, error: 'restaurod not found: ' + exe }, doc.win, doc.id); return; }
  const args = process.env.RESTAURO_NULL_AUDIO ? ['--null-output'] : [];
  doc.buf = '';
  const child = doc.child = spawn(exe, args, { stdio: ['pipe', 'pipe', 'pipe'], windowsHide: true });
  child.stdin.on('error', () => {});
  child.stdout.setEncoding('utf8');
  child.stdout.on('data', d => { doc.buf += d; let i; while ((i = doc.buf.indexOf('\n')) >= 0) { const l = doc.buf.slice(0, i); doc.buf = doc.buf.slice(i + 1); if (l) onLine(doc, l); } });
  child.stderr.on('data', d => { stderr.push(String(d)); if (stderr.length > 50) stderr.shift(); });
  child.on('exit', () => {
    doc.child = null;
    if (quitting || !DOCS.has(doc.id)) return;
    toUI({ type: 'service', ok: false, error: 'the audio service stopped: open the file again', stderr: stderr.slice(-5).join('') }, doc.win, doc.id);
    if (doc.restarts++ < 3) setTimeout(() => { if (DOCS.has(doc.id)) { startService(doc); send(doc, { cmd: 'hello' }); } }, 800);
  });
}
function send(doc, cmd) {
  if (!doc || !doc.child || !doc.child.stdin.writable) return false;
  doc.child.stdin.write(JSON.stringify(cmd) + '\n');
  return true;
}
function closeService(doc) {
  DOCS.delete(doc.id);
  const c = doc.child; if (!c) return;
  try { c.stdin.end(); } catch (e) {}
  setTimeout(() => { if (c.exitCode === null) try { c.kill(); } catch (e) {} }, 1500);
}
const winOf = e => BrowserWindow.fromWebContents(e.sender);
const docOf = (e, id) => { const d = DOCS.get(id); return d && d.win === winOf(e) ? d : null; };
ipcMain.handle('rs-new', e => { const doc = { id: nextDoc++, win: winOf(e), child: null, buf: '', restarts: 0 }; DOCS.set(doc.id, doc); startService(doc); return doc.id; });
ipcMain.handle('rs-close', (e, id) => { const d = docOf(e, id); if (d) closeService(d); });
ipcMain.handle('rs-dirty', (e, on) => { const w = winOf(e); if (on) DIRTY.add(w); else DIRTY.delete(w); if (w.setDocumentEdited) w.setDocumentEdited(!!on); });
ipcMain.handle('rs-confirm', async (e, msg) => SELFTEST ? true : (await dialog.showMessageBox(winOf(e), { type: 'question', message: String(msg), buttons: ['Close', 'Cancel'], defaultId: 1, cancelId: 1 })).response === 0);

const audioExt = process.platform === 'darwin'
  ? ['wav', 'wave', 'aif', 'aiff', 'aifc', 'mp3', 'm4a', 'aac', 'mp4', 'flac', 'caf']
  : ['wav', 'wave', 'mp3', 'flac'];
// Email obbligatoria (account.js): senza un'email valida il servizio riceve solo "hello".
let accountOk = false;
ipcMain.handle('rs-send', (e, cmd, id) => (accountOk || (cmd && cmd.cmd === 'hello')) ? send(docOf(e, id), cmd) : false);
ipcMain.handle('rs-open', async e => {
  const r = await dialog.showOpenDialog(winOf(e), { title: 'Open audio', properties: ['openFile', 'multiSelections'], filters: [{ name: 'Audio', extensions: audioExt }] });
  return r.canceled ? null : r.filePaths;
});
ipcMain.handle('rs-save', async (e, suggested) => {
  const r = await dialog.showSaveDialog(winOf(e), { title: 'Export', defaultPath: suggested, filters: [{ name: 'WAV', extensions: ['wav'] }] });
  return r.canceled ? null : r.filePath;
});
ipcMain.handle('rs-settings-load', () => { try { return JSON.parse(fs.readFileSync(settingsFile(), 'utf8')); } catch (e) { return null; } });
ipcMain.handle('rs-settings-save', (e, data) => {
  try {
    fs.mkdirSync(path.dirname(settingsFile()), { recursive: true });
    const tmp = settingsFile() + '.tmp';
    fs.writeFileSync(tmp, JSON.stringify(data, null, 1));
    fs.renameSync(tmp, settingsFile());
    return true;
  } catch (e) { return false; }
});
const sharedDir = () => account.sharedDir(app.getPath('appData'));
// file comuni con i plugin (stessa cartella di account.json): lingua e catene
const storeFile = n => ['lang', 'chains', 'guide-editor'].includes(n) ? path.join(sharedDir(), n + '.json') : null;
ipcMain.handle('rs-store-get', (e, n) => { try { return fs.readFileSync(storeFile(n), 'utf8'); } catch (x) { return null; } });
ipcMain.handle('rs-store-set', (e, n, text) => { try { const f = storeFile(n); fs.mkdirSync(path.dirname(f), { recursive: true }); fs.writeFileSync(f + '.tmp', String(text)); fs.renameSync(f + '.tmp', f); return true; } catch (x) { return false; } });
// MANY FILES: nome libero accanto all'originale, senza coprire niente
ipcMain.handle('rs-free-name', (e, p) => { const x = path.parse(String(p)); let f, n = 1; do { f = path.join(x.dir, x.name + ' restored' + (n > 1 ? ' ' + n : '') + '.wav'); n++; } while (fs.existsSync(f)); return f; });
const netFetch = (...a) => require('electron').net.fetch(...a);
const accountVersion = () => app.getVersion() + ' (editor)';
// email gia' data a PRECISION o a FCP Factory: vale anche qui (come nel plugin, Account.cpp)
function adoptOtherEmail() {
  const a = account.load(sharedDir());
  if (account.validEmail(a.email)) return;
  const appData = app.getPath('appData');
  for (const f of [path.join(appData, 'FCP PRECISION', 'account.json'), path.join(appData, 'FCP Factory', 'factory.json')]) {
    try {
      const e = account.normalize(JSON.parse(fs.readFileSync(f, 'utf8')).email);
      if (account.validEmail(e)) { a.email = e; a.registered = false; account.ensureDevice(a); account.save(sharedDir(), a); return; }
    } catch (x) {}
  }
}
ipcMain.handle('rs-account-get', () => {
  const a = account.load(sharedDir()); accountOk = account.validEmail(a.email);
  return { email: accountOk ? a.email : '', valid: accountOk };
});
ipcMain.handle('rs-account-set', async (e, email, lang) => {
  const r = await account.submit(sharedDir(), email, { version: accountVersion(), lang, fetch: netFetch, timeoutMs: 8000 });
  if (r.ok) accountOk = true;
  return r;
});
// finestra di sostegno: una volta per ogni avvio dell'app, anche con piu' finestre; mai nella prova automatica
let nagShown = false;
ipcMain.handle('rs-supporter', (e, email) => account.supporter(sharedDir(), email, { version: accountVersion(), fetch: netFetch, onUpdate: sup => { for (const w of BrowserWindow.getAllWindows()) toUI({ type: 'supporter', sup }, w); } }));
ipcMain.handle('rs-nag', () => { if (nagShown || SELFTEST) return false; return nagShown = true; });
function registerAtStart() {
  adoptOtherEmail();
  accountOk = account.validEmail(account.load(sharedDir()).email);
  if (!accountOk) return;
  account.registerSaved(sharedDir(), { version: accountVersion(), fetch: netFetch, timeoutMs: 5000 }).then(r => {
    if (r === 'invalid_email') { accountOk = false; for (const w of BrowserWindow.getAllWindows()) toUI({ type: 'account', valid: false, error: 'invalid_email' }, w); }
  }).catch(() => {});
}
ipcMain.handle('rs-open-url', (e, u) => { if (/^https:\/\//.test(String(u))) shell.openExternal(u); });
ipcMain.handle('rs-reveal', (e, p) => { if (p && fs.existsSync(p)) shell.showItemInFolder(p); });
ipcMain.handle('rs-info', () => ({ version: app.getVersion(), platform: process.platform, selftest: !!SELFTEST, pending: pendingOpen.splice(0) }));

function createWindow() {
  const last = mainWin(), b = last && last.getBounds();
  const win = new BrowserWindow({
    ...(b ? { x: b.x + 28, y: b.y + 28 } : {}),
    width: 1440, height: 900, minWidth: 980, minHeight: 620, backgroundColor: '#0A0D0F', title: 'FCP RESTAURO',
    ...(process.platform === 'darwin' ? { titleBarStyle: 'hiddenInset' } : { autoHideMenuBar: true, ...(app.isPackaged ? { icon: path.join(process.resourcesPath, 'icon.png') } : {}) }), show: !SELFTEST,
    webPreferences: { preload: path.join(__dirname, 'preload.js'), contextIsolation: true, nodeIntegration: false, sandbox: true }
  });
  win.loadFile(path.join(__dirname, 'ui', 'index.html'));
  win.webContents.setWindowOpenHandler(({ url }) => { if (/^https:\/\//.test(url)) shell.openExternal(url); return { action: 'deny' }; });
  win.on('close', e => {
    if (SELFTEST || !DIRTY.has(win)) return;
    const r = dialog.showMessageBoxSync(win, { type: 'question', message: 'Some files have changes you have not exported.', buttons: ['Close without exporting', 'Cancel'], defaultId: 1, cancelId: 1 });
    if (r === 1) { quitting = false; e.preventDefault(); }
  });
  win.on('closed', () => { DIRTY.delete(win); for (const d of [...DOCS.values()]) if (d.win === win) closeService(d); });
  win.webContents.on('will-navigate', (e, url) => { if (!url.startsWith('file://')) e.preventDefault(); });
  return win;
}

// menu dell'app (Mac): le scorciatoie le gestisce l'interfaccia; qui solo quelle di sistema
function buildMenu() {
  const isMac = process.platform === 'darwin';
  const ui = cmd => () => toUI({ type: 'menu', cmd });
  const tpl = [
    ...(isMac ? [{ role: 'appMenu' }] : []),
    { label: 'File', submenu: [
      { label: 'New Window', accelerator: 'CmdOrCtrl+N', click: () => createWindow() },
      { label: 'Open…', accelerator: 'CmdOrCtrl+O', click: ui('open') },
      { label: 'Export…', accelerator: 'CmdOrCtrl+S', click: ui('export') },
      { type: 'separator' }, { label: 'Close File', accelerator: 'CmdOrCtrl+W', click: ui('closeTab') }, isMac ? { role: 'close', accelerator: 'Shift+CmdOrCtrl+W' } : { role: 'quit' }] },
    { label: 'Edit', submenu: [
      { label: 'Undo', accelerator: 'CmdOrCtrl+Z', click: ui('undo') },
      { label: 'Redo', accelerator: 'Shift+CmdOrCtrl+Z', click: ui('redo') },
      { type: 'separator' },
      { label: 'Select All', accelerator: 'CmdOrCtrl+A', click: ui('selectAll') },
      { role: 'copy' }, { role: 'paste' }] },
    { label: 'View', submenu: [{ label: 'Compare Two Files (C)', click: ui('compare') }, { label: 'Switch A/B (X)', click: ui('switchAB') }, { type: 'separator' }, { role: 'togglefullscreen' }, { role: 'toggleDevTools' }] },
    { role: 'windowMenu' }
  ];
  Menu.setApplicationMenu(Menu.buildFromTemplate(tpl));
}

async function selftest() {
  const win = BrowserWindow.getAllWindows()[0];
  const out = SELFTEST; fs.mkdirSync(out, { recursive: true });
  const file = process.env.RESTAURO_SELFTEST_FILE;
  const result = { steps: [] };
  const step = (name, data) => result.steps.push({ name, ...data });
  const shot = async name => { const img = await win.webContents.capturePage(); fs.writeFileSync(path.join(out, name), img.toPNG()); };
  const js = code => win.webContents.executeJavaScript(code);
  const wait = ms => new Promise(r => setTimeout(r, ms));
  try {
    if (!file) throw new Error('RESTAURO_SELFTEST_FILE missing');
    const loaded = waitFor('loaded');
    await js(`window.__restauro.load(${JSON.stringify(file)})`);
    const l = await loaded; step('load', { seconds: l.seconds, channels: l.channels });
    await waitFor('view', 30000); await wait(800);
    await shot('1-open.png');
    await js('window.__restauro.select({t0:1,t1:1.6,f0:1500,f1:7000})');
    await js('window.__restauro.openModule("repair")');
    await wait(500); await shot('2-selection-module.png');
    const h1 = waitFor('history');
    await js('window.__restauro.render("repair")');
    step('repair', { steps: (await h1).steps });
    await js('window.__restauro.openModule("hum")'); await js('window.__restauro.openModule("noise")');
    await js('window.__restauro.select(null)');
    const a = waitFor('assist', 240000);
    await js('window.__restauro.assistant(true)');
    const r = await a; step('assist', { applied: r.applied, intent: r.report.intent, findings: r.report.findings });
    await waitFor('view', 30000).catch(() => null); await wait(1000);
    await shot('3-assistant.png');
    // moduli della seconda serie: la rete di Voice Isolate arriva dal pacchetto dell'app
    for (const m of ['isolate', 'wind', 'loudness', 'phase', 'azimuth']) {
      const h = waitFor('history', 240000), t = Date.now();
      await js(`window.__restauro.render('${m}')`);
      const e = await h.catch(x => ({ error: String(x) })); step(m, { last: e.steps && e.steps[e.steps.length - 1], ms: Date.now() - t, error: e.error });
      await wait(400);
    }
    await shot('7-second-series.png');
    await js('for (const c of [...CARDS.values()]) c.close()');
    for (const [m, v] of [['rustle', {}], ['recovery', { mode: 1, cut: 7000 }], ['deconstruct', { noise: -12 }], ['timepitch', { time: 110, pitch: 1 }]]) {
      await js(`openModule('${m}'); Object.assign(vals('${m}'), ${JSON.stringify(v)}); cardOf('${m}').sync(); true`);
      const h = waitFor('history', 240000), t = Date.now();
      await js(`window.__restauro.render('${m}')`);
      const e = await h.catch(x => ({ error: String(x) })); step(m, { last: e.steps && e.steps[e.steps.length - 1], seconds: e.seconds, ms: Date.now() - t, error: e.error });
      await wait(600);
    }
    step('dur', await js('window.__restauro.summary().dur'));
    await shot('8-third-series.png');
    // quarta serie, selezioni dove servono
    await js('for (const c of [...CARDS.values()]) c.close()');
    for (const [m, v, sel] of [['dropouts', {}], ['feedback', {}], ['guitar', { squeak: 18 }], ['eq', { lowDb: -3, highDb: 2 }], ['channels', { width: 140 }], ['contour', { end: 1.5 }, { t0: 1, t1: 2.2, f0: 0, f1: 0 }], ['signal', { hz: 1000 }, { t0: 2.5, t1: 2.8, f0: 0, f1: 0 }]]) {
      await js(`window.__restauro.select(${JSON.stringify(sel || null)}); openModule('${m}'); Object.assign(vals('${m}'), ${JSON.stringify(v)}); cardOf('${m}').sync(); true`);
      const b = waitFor('busy', 240000, e => !e.on), er = waitFor('error', 240000).then(e => e.message).catch(() => ''), t = Date.now(); let msg = '';
      er.then(x => { msg = x; });
      await js(`window.__restauro.render('${m}')`); await b.catch(() => {}); await wait(500);
      const h = await js('window.__restauro.summary().hist'); step(m, { last: h[h.length - 1], ms: Date.now() - t, error: msg || undefined });
    }
    { const b = waitFor('similar', 60000); await js('window.__restauro.select({t0:2.5,t1:2.8,f0:0,f1:0}); openModule("similar"); findAlike(); true'); const e = await b.catch(x => ({ error: String(x) })); step('similar', { found: e.list && e.list.length, error: e.error }); }
    await shot('10-fourth-series.png');
    // a parole, in italiano e in inglese: si guarda la catena, poi si esegue
    await js('for (const c of [...CARDS.values()]) c.close(); window.__restauro.select(null)');
    for (const [i, t] of ["C'\u00e8 un ronzio e troppa stanza. La voce la voglio pi\u00f9 calda, non toccare i respiri.", 'Remove the hiss but keep the breaths, for a podcast'].entries()) {
      const a = waitFor('assist', 240000); await js(`window.__restauro.say(${JSON.stringify(t)}, false)`); await a; await wait(600);
      step('say', { text: t, chain: await js('window.__restauro.picked()') }); await shot(`11-words-${i + 1}.png`);
    }
    await js("document.querySelector('#asO').click()"); await wait(300);
    { const t = Date.now(), r = await js('CHAINS.run()'); step('chain from words', { ms: Date.now() - t, ...r, hist: await js('window.__restauro.summary().hist.slice(-8)') }); await wait(800); await shot('12-chains.png'); }
    for (const n of ['Old Tape', 'Interview on Location', 'Phone or Video Call']) { const t = Date.now(), r = await js(`window.__restauro.chain('${n}')`); step('chain ' + n, { ms: Date.now() - t, ...r }); }
    { // tanti file: copie nella cartella della prova
      const dir = path.join(out, 'many'); fs.mkdirSync(dir, { recursive: true }); const fl = ['uno.wav', 'due.wav'].map(x => path.join(dir, x)); for (const f of fl) fs.copyFileSync(file, f);
      const t = Date.now(), good = await js(`CHAINS.set(CHAINS.FACTORY[1]); CHAINS.many(${JSON.stringify(fl)})`); await shot('13-many.png');
      step('many files', { good, ms: Date.now() - t, made: fs.readdirSync(dir), left: DOCS.size }); await js("document.querySelector('#bxGo').click(); CHAINS.setPage(false)");
    }
    await js("$('#history').scrollTop = 0"); await wait(200);
    const exp = path.join(out, 'export-test.wav');
    const sv = waitFor('saved');
    await js(`window.__restauro.exportTo(${JSON.stringify(exp)})`);
    await sv; step('export', { size: fs.statSync(exp).size });
    // secondo file: confronto uno sopra l'altro, scambio A/B, colori
    if (process.env.RESTAURO_SELFTEST_FILE2) {
      const l2 = waitFor('loaded'); await js(`window.__restauro.load(${JSON.stringify(process.env.RESTAURO_SELFTEST_FILE2)})`); await l2;
      await waitFor('view', 30000); await js('window.__restauro.compare()'); await wait(1500); await shot('5-compare.png');
      { const h = waitFor('history', 240000), t = Date.now(); await js("window.__restauro.render('bleed')"); const e = await h.catch(x => ({ error: String(x) })); step('bleed', { last: e.steps && e.steps[e.steps.length - 1], ms: Date.now() - t, error: e.error }); await wait(600); await shot('9-bleed.png'); }
      step('compare', { switched: await js('window.__restauro.switchAB()'), summary: await js('window.__restauro.summary()') });
      for (const m of ['ember', 'grey', 'patina']) { await js(`window.__restauro.map('${m}')`); await wait(300); await shot(`6-map-${m}.png`); }
      await js('window.__restauro.compare()'); await wait(600);
    }
    for (const w of [1000, 1280]) { win.setContentSize(w, 700); await wait(700); await shot(`4-width-${w}.png`); }
    result.ui = await js('window.__restauro.summary()');
    result.ok = true;
  } catch (err) {
    result.ok = false; result.error = String(err && err.stack || err);
    try { await shot('error.png'); } catch (e) {}
  }
  result.serviceStderr = stderr.join('');
  fs.writeFileSync(path.join(out, 'selftest.json'), JSON.stringify(result, null, 1));
  quitting = true; app.quit();
}

app.on('open-file', (e, p) => { e.preventDefault(); if (mainWin() && !mainWin().webContents.isLoading()) toUI({ type: 'menu', cmd: 'openPath', path: p }); else pendingOpen.push(p); });
app.whenReady().then(() => {
  registerAtStart();
  buildMenu();
  const win = createWindow();
  if (SELFTEST) win.webContents.once('did-finish-load', () => setTimeout(selftest, 1500));
});
app.on('activate', () => { if (app.isReady() && !BrowserWindow.getAllWindows().length) createWindow(); });
app.on('window-all-closed', () => app.quit());
app.on('will-quit', () => { quitting = true; for (const d of [...DOCS.values()]) closeService(d); });
