// FCP RESTAURO EDITOR · icona 1024 PNG da ui/icon.svg a build/icon.png (lanciare con Electron)
const { app, BrowserWindow } = require('electron'); const fs = require('fs'), path = require('path');
const B = path.join(__dirname, '..', 'ui');
app.whenReady().then(async () => {
  const win = new BrowserWindow({ show: false, width: 1024, height: 1024, useContentSize: true, transparent: true, backgroundColor: '#00000000', webPreferences: { offscreen: true } });
  const tmp = path.join(require('os').tmpdir(), 'restauro-icon-' + Date.now() + '.html');
  fs.writeFileSync(tmp, '<meta charset=utf-8><style>html,body{margin:0;background:transparent}</style>' + fs.readFileSync(path.join(B, 'icon.svg'), 'utf8'));
  await win.loadFile(tmp); fs.rmSync(tmp, { force: true }); await new Promise(r => setTimeout(r, 700));
  const png = (await win.webContents.capturePage({ x: 0, y: 0, width: 1024, height: 1024 })).toPNG();
  fs.mkdirSync(path.join(__dirname, '..', 'build'), { recursive: true });
  fs.writeFileSync(path.join(__dirname, '..', 'build', 'icon.png'), png);
  console.log('icona 1024:', png.length, 'byte'); app.quit();
});
