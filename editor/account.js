// FCP RESTAURO · email obbligatoria, lato app (processo principale di Electron, solo Node).
// Stesse regole e stesso file del plugin (plugin/core/Account.cpp):
//   ~/Library/Application Support/FCP RESTAURO/account.json  { email, device, registered }
// chi inserisce l'email nell'app non la reinserisce nel plugin e viceversa.
// Registrazione: POST al server FCP (lista dei contatti per gli aggiornamenti) a ogni avvio, in sottofondo.
// Senza internet l'email viene accettata lo stesso (controllo locale) e la registrazione si ritenta all'avvio dopo.
// FCP_REGISTER_URL sostituisce l'indirizzo del server, FCP_RESTAURO_DIR la cartella (prove).
'use strict';
const fs = require('fs'), path = require('path'), crypto = require('crypto');

const DEFAULT_URL = 'https://script.google.com/macros/s/AKfycbzcNs9qtD67_cmCjNOPdhsZIZLbBZHByu_RTJFM9QLEScBsRMWdf1kpXIr1FefgTRA/exec';
const EMAIL_RE = /^[^\s@]+@[^\s@]+\.[^\s@]+$/;  // la stessa regola di validEmail in Account.cpp

const registerUrl = () => process.env.FCP_REGISTER_URL || DEFAULT_URL;
const normalize = e => String(e == null ? '' : e).trim().toLowerCase();
const validEmail = e => typeof e === 'string' && e.length > 0 && e.length <= 254 && EMAIL_RE.test(e);
const sharedDir = appData => process.env.FCP_RESTAURO_DIR || path.join(appData, 'FCP RESTAURO');
const accountFile = dir => path.join(dir, 'account.json');
const validDevice = s => typeof s === 'string' && /^[a-z0-9]{8}$/.test(s);

function load(dir) {
  try {
    const j = JSON.parse(fs.readFileSync(accountFile(dir), 'utf8'));
    return { email: normalize(j.email), device: typeof j.device === 'string' ? j.device : '', registered: j.registered === true };
  } catch (e) { return { email: '', device: '', registered: false }; }
}
function save(dir, d) {
  try {
    fs.mkdirSync(dir, { recursive: true });
    const f = accountFile(dir), tmp = f + '.tmp';
    fs.writeFileSync(tmp, JSON.stringify({ email: d.email || '', device: d.device || '', registered: !!d.registered }) + '\n');
    fs.renameSync(tmp, f);
    return true;
  } catch (e) { return false; }
}
function newDeviceId() {
  const abc = 'abcdefghijklmnopqrstuvwxyz0123456789';
  return Array.from(crypto.randomBytes(8), b => abc[b % 36]).join('');
}
function ensureDevice(d) { if (validDevice(d.device)) return false; d.device = newDeviceId(); return true; }
function osTag(platform = process.platform, arch = process.arch) {
  if (platform === 'darwin') return arch === 'arm64' ? 'mac_arm64' : 'mac_x64';
  if (platform === 'win32') return 'win';
  return 'linux';
}
function prefsLang(dir) {
  try { return JSON.parse(fs.readFileSync(path.join(dir, 'prefs.json'), 'utf8')).lang === 'it' ? 'it' : 'en'; } catch (e) { return 'en'; }
}
// Corpo della richiesta: solo questi campi, nessun altro dato personale
function registerBody({ email, device, version, os, lang }) {
  return JSON.stringify({ action: 'register', product: 'restauro', email, device, version, os, lang: lang === 'it' ? 'it' : 'en' });
}
function parseReply(text) {
  try {
    const j = JSON.parse(text);
    if (j && j.ok === true) return 'ok';
    if (j && j.error === 'invalid_email') return 'invalid_email';
  } catch (e) {}
  return 'failed';
}
// POST con tempo massimo; 'ok' | 'invalid_email' | 'failed' (offline, tempo scaduto, risposta illeggibile)
async function post(body, { fetch = globalThis.fetch, timeoutMs = 8000 } = {}) {
  if (typeof fetch !== 'function') return 'failed';
  const ctrl = new AbortController(), t = setTimeout(() => ctrl.abort(), timeoutMs);
  try {
    const r = await fetch(registerUrl(), { method: 'POST', headers: { 'Content-Type': 'text/plain;charset=utf-8' }, body, signal: ctrl.signal });
    return parseReply(await r.text());
  } catch (e) { return 'failed'; } finally { clearTimeout(t); }
}

// Email inserita dall'utente. { ok: true } registrata; { ok: true, offline: true } accettata senza conferma;
// { ok: false, error: 'invalid_email' } rifiutata (controllo locale o server): non viene salvata.
async function submit(dir, raw, { version, lang, fetch, timeoutMs = 8000 } = {}) {
  const email = normalize(raw);
  if (!validEmail(email)) return { ok: false, error: 'invalid_email' };
  const d = load(dir); ensureDevice(d);
  const r = await post(registerBody({ email, device: d.device, version, os: osTag(), lang }), { fetch, timeoutMs });
  if (r === 'invalid_email') return { ok: false, error: 'invalid_email' };
  d.email = email; d.registered = r === 'ok';
  save(dir, d);
  return r === 'ok' ? { ok: true } : { ok: true, offline: true };
}

// All'avvio: registra l'email salvata. 'none' se non c'e'; con 'invalid_email' l'email viene tolta dal file.
async function registerSaved(dir, { version, fetch, timeoutMs = 5000 } = {}) {
  const d = load(dir);
  if (!validEmail(d.email)) return 'none';
  if (ensureDevice(d)) save(dir, d);
  const email = d.email;
  const r = await post(registerBody({ email, device: d.device, version, os: osTag(), lang: prefsLang(dir) }), { fetch, timeoutMs });
  const now = load(dir);
  if (now.email !== email) return r;  // cambiata nel frattempo
  if (r === 'ok' && !now.registered) { now.registered = true; save(dir, now); }
  if (r === 'invalid_email') { now.email = ''; now.registered = false; save(dir, now); }
  return r;
}

module.exports = { DEFAULT_URL, registerUrl, normalize, validEmail, sharedDir, accountFile, load, save, newDeviceId, ensureDevice,
  osTag, prefsLang, registerBody, parseReply, post, submit, registerSaved };
