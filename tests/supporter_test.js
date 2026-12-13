// Stato del supporter con un server finto: app RESTAURO (editor/account.js) e plugin RESTAURO e CORISTA (autoSupporter in ui/about.js).
// Uso: ELECTRON_RUN_AS_NODE=1 <Electron> RESTAURO/tests/supporter_test.js
'use strict';
const fs = require('fs'), os = require('os'), path = require('path'), vm = require('vm');
const A = require('../editor/account.js'), root = path.join(__dirname, '../..');
const wait = ms => new Promise(r => setTimeout(r, ms)), H = 3600e3, ago = h => new Date(Date.now() - h * H).toISOString();
let bad = 0; const ok = (c, m) => { console.log((c ? 'ok    ' : 'FAIL  ') + m); if (!c) bad++; };
const YES = { ok: true, donor: true, label: 'Supporter FCP All Access' }, NO = { ok: true, donor: false, products: ['sath'] };

async function app() {
  const run = async (lic, reply, ms, waitMs = 60) => {
    const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'rsup-')); A.save(dir, { email: 'a@b.it', device: 'abcdefgh', registered: true });
    if (lic) fs.writeFileSync(A.licenseFile(dir), JSON.stringify(lic));
    let asked = 0, upd = null; const t0 = Date.now();
    const r = await A.supporter(dir, '', { version: 't', waitMs, onUpdate: x => { upd = x; }, fetch: async () => { asked++; await wait(ms); if (!reply) throw new Error('offline'); return { text: async () => JSON.stringify(reply) }; } });
    const took = Date.now() - t0; await wait(ms + 60);
    return { r, asked, upd, took, now: A.loadLicense(dir) };
  };
  const old = { email: 'a@b.it', licensed: true, label: 'Supporter FCP RESTAURO' };
  let x = await run(null, YES, 5); ok(x.r.licensed && x.r.label === YES.label, 'app: supporter riconosciuto subito');
  x = await run(null, YES, 200); ok(!x.r.licensed && x.took < 150 && x.upd && x.upd.licensed && x.now.licensed, 'app: risposta lenta usata dopo');
  x = await run(null, NO, 5); ok(!x.r.licensed && !x.upd && !x.now.licensed, 'app: chi non sostiene RESTAURO vede la finestra');
  x = await run(null, null, 5); ok(!x.r.licensed && x.r.reply === false, 'app: senza rete');
  x = await run({ ...old, checked: ago(1) }, YES, 5); ok(x.asked === 0 && x.r.label === old.label, 'app: controllato da un\'ora, non richiede');
  x = await run({ ...old, checked: ago(13) }, YES, 100); ok(x.took < 60 && x.r.licensed && x.upd && x.now.label === YES.label, 'app: scritta vecchia aggiornata in sottofondo');
  x = await run({ ...old, checked: ago(13) }, NO, 5); ok(x.now.label === old.label && x.now.licensed, 'app: risposta negativa, resta supporter');
  x = await run({ ...old, checked: ago(13) }, null, 5); ok(x.r.licensed && x.now.label === old.label, 'app: senza rete, resta supporter');
  x = await run({ ...old, checked: ago(13) }, { ok: true, donor: true }, 5); ok(x.now.label === old.label, 'app: risposta senza scritta, tiene quella vecchia');
}
async function plugin(N) {
  const src = fs.readFileSync(path.join(root, N, 'ui/about.js'), 'utf8'), i = src.indexOf('async function autoSupporter'), fn = src.slice(i, src.indexOf('\n}\n', i) + 3);
  const run = async (lic, reply, ms) => {
    const c = { LIC: lic, ACCOUNT: { email: 'a@b.it' }, VERSION: 't', saved: 0, closed: 0, body: null, JSON, Date, String, Array, Math, Promise, setTimeout: (f, t) => setTimeout(f, t / 50) };
    c.saveLic = () => c.saved++; c.document = { querySelector: () => ({ __close: () => c.closed++ }) };
    c.B = { licensePost: async b => { c.body = b; await wait(ms); return reply ? JSON.stringify(reply) : ''; } };
    vm.createContext(c); const t0 = Date.now(); await vm.runInContext(fn + ';autoSupporter()', c); c.took = Date.now() - t0; c.first = c.LIC && c.LIC.licensed; await wait(ms + 40); return c;
  };
  const old = { email: 'a@b.it', licensed: true, label: 'Vecchia' };
  let x = await run(null, YES, 5); ok(x.first && x.LIC.label === YES.label && x.body.product === N.toLowerCase(), N + ': riconosciuto subito, prodotto giusto');
  x = await run(null, YES, 200); ok(!x.first && x.LIC.licensed && x.closed === 1, N + ': risposta lenta chiude la finestra');
  x = await run(null, NO, 5); ok(!x.LIC && !x.saved, N + ': non supporter');
  x = await run({ ...old, checked: ago(1) }, YES, 5); ok(!x.body, N + ': controllato da poco');
  x = await run({ ...old, checked: ago(13) }, YES, 60); ok(x.took < 50 && x.LIC.label === YES.label, N + ': scritta aggiornata in sottofondo');
  x = await run({ ...old, checked: ago(13) }, null, 5); ok(x.LIC.label === 'Vecchia', N + ': senza rete resta tutto com\'e\'');
  ok(src.includes('30 € con una sola donazione') && src.includes('30 € in a single donation') && !/in tutto\.'/.test(src), N + ': testo dei 30 €');
}
(async () => { await app(); await plugin('RESTAURO'); await plugin('CORISTA'); console.log(bad ? bad + ' ERRORI' : 'TUTTO A POSTO'); process.exit(bad ? 1 : 0); })();
