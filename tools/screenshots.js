// FCP RESTAURO - schermate dell'interfaccia per manuali, sito, Factory e annunci (IT ed EN), con le misure finte del pannello
// (fuori dal plugin la grafica simula una voce: una esse ogni 0,8 s, a volte una t dopo).
// Uso (dalla cartella RESTAURO):
//   RESTAURO_LANGS=it RESTAURO_SHOTS=main,delta,stereo,wave,spectro,io,presets,email,about,help,small \
//     ../VIXER/FCP-VIXER-app/node_modules/electron/dist/Electron.app/Contents/MacOS/Electron tools/screenshots.js docs/manuale/shots
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
const { app, BrowserWindow } = require('electron');
const path = require('path'), fs = require('fs');
const out = path.resolve(process.argv[process.argv.length - 1]);
const LANGS = (process.env.RESTAURO_LANGS || 'en').split(',');  // RESTAURO_LANGS=it,en
const SHOTS = (process.env.RESTAURO_SHOTS || 'main').split(',');
const W = 1116, HFULL = 661, HSMALL = 438;
// stato per ogni schermata (dopo il preset di partenza)
const STATE = {
  main: '',
  delta: "document.querySelector('.pbtn').click();",
  stereo: "SCOPE.setView('stereo');",
  wave: "SCOPE.setView('wave');",
  spectro: "SCOPE.setView('spectro');",
  io: "H._emit({type:'layout', key:'5.1', channels:6, inOrder:'film', outOrder:'smpte'}); document.getElementById('ioBtn').click();",
  presets: "document.getElementById('presetName').click();",
  email: "showEmailGate({cancelable:true});",
  about: "showAbout();",
  help: "showHelp('lispGuard');",
  small: "UI.scope=false; applyScopeUi();",
};
const RESET = "closeMenus(); document.querySelectorAll('.ovl').forEach(o => o.remove()); if (V.delta > 0.5) document.querySelector('.pbtn').click(); SCOPE.setView('sono'); UI.scope=true; applyScopeUi(); showHelp(null); void 0";
const ui = 'file://' + path.join(__dirname, '..', 'ui', 'index.html');
const wait = ms => new Promise(r => setTimeout(r, ms));
// aspetta il momento in cui una esse viene tagliata, cosi' i LED delle bande e la lancetta si vedono
const ESS = `new Promise(r => { const t0 = performance.now(); (function k() { if ((METERS.cutDb > 2 && performance.now() - t0 > 400) || performance.now() - t0 > 3000) r(1); else requestAnimationFrame(k); })(); })`;
app.whenReady().then(async () => {
  fs.mkdirSync(out, { recursive: true });
  for (const lang of LANGS) {
    const w = new BrowserWindow({ width: W, height: HFULL, useContentSize: true, show: false, backgroundColor: '#f4eef4' });
    await w.loadURL(ui);
    await w.webContents.executeJavaScript(`localStorage.setItem('restauro.email','demo@example.com'); localStorage.setItem('restauro.lang','${lang}'); sessionStorage.setItem('restauro.nag','1'); localStorage.setItem('restauro.ui', JSON.stringify({scope:true, scopeView:'sono', scopeSrc:'out'}));`);
    await new Promise(r => { w.webContents.once('did-finish-load', r); w.webContents.reload(); });
    await wait(800);
    await w.webContents.executeJavaScript(`loadPreset(allPresets().find(p => p.name === 'Rap vocal hard esses')); void 0`);
    await wait(3500);  // lo spettrogramma si riempie
    for (const sh of SHOTS) {
      w.setContentSize(W, sh === 'small' ? HSMALL : HFULL); await wait(300);
      if (STATE[sh]) { await w.webContents.executeJavaScript(STATE[sh] + ' void 0'); await wait(sh.match(/stereo|wave|spectro|delta/) ? 2500 : 600); }
      if (!sh.match(/presets|email|about|io/)) await w.webContents.executeJavaScript(ESS);
      const img = await w.webContents.capturePage();
      fs.writeFileSync(path.join(out, sh === 'main' ? `restauro-window-${lang}.jpg` : `restauro-${sh}-${lang}.jpg`), img.toJPEG(88));
      console.log('ok', sh, lang);
      await w.webContents.executeJavaScript(RESET);
    }
    await w.webContents.executeJavaScript(`localStorage.clear(); sessionStorage.clear();`);
    w.destroy();
  }
  app.quit();
});
