// FCP RESTAURO · EDITOR · ponte verso il processo principale. Niente Node nel renderer: solo queste funzioni.
// Copyright (C) 2026 Feliciano Chiriaco - AGPL-3.0-only
const { contextBridge, ipcRenderer, webUtils } = require('electron');
contextBridge.exposeInMainWorld('restauro', {
  send: (cmd, id) => ipcRenderer.invoke('rs-send', cmd, id),
  newDoc: () => ipcRenderer.invoke('rs-new'),
  closeDoc: id => ipcRenderer.invoke('rs-close', id),
  setDirty: on => ipcRenderer.invoke('rs-dirty', on),
  confirm: msg => ipcRenderer.invoke('rs-confirm', msg),
  open: () => ipcRenderer.invoke('rs-open'),
  save: suggested => ipcRenderer.invoke('rs-save', suggested),
  loadSettings: () => ipcRenderer.invoke('rs-settings-load'),
  saveSettings: data => ipcRenderer.invoke('rs-settings-save', data),
  freeName: p => ipcRenderer.invoke('rs-free-name', p),
  store: name => ipcRenderer.invoke('rs-store-get', name),
  storeSet: (name, text) => ipcRenderer.invoke('rs-store-set', name, text),
  reveal: p => ipcRenderer.invoke('rs-reveal', p),
  info: () => ipcRenderer.invoke('rs-info'),
  pathForFile: f => { try { return webUtils.getPathForFile(f); } catch (e) { return ''; } },
  onEvent: fn => ipcRenderer.on('rs-event', (e, ev, id) => fn(ev, id)),
  openUrl: u => ipcRenderer.invoke('rs-open-url', u),
  account: () => ipcRenderer.invoke('rs-account-get'),
  setAccount: (email, lang) => ipcRenderer.invoke('rs-account-set', email, lang),
  supporter: email => ipcRenderer.invoke('rs-supporter', email),
  nag: () => ipcRenderer.invoke('rs-nag')
});
