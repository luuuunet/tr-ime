const { contextBridge, ipcRenderer } = require('electron')

contextBridge.exposeInMainWorld('trDesktop', {
  platform: process.platform,
  hotkey: 'Ctrl+Shift+Space',
  commit: (text) => ipcRenderer.invoke('desktop:commit', text),
  hide: () => ipcRenderer.invoke('desktop:hide'),
  summon: () => ipcRenderer.invoke('desktop:summon'),
  hotwords: () => ipcRenderer.invoke('desktop:hotwords'),
  onInsert: (handler) => {
    const listener = (_event, text) => handler(text)
    ipcRenderer.on('desktop:insert', listener)
    return () => ipcRenderer.removeListener('desktop:insert', listener)
  },
  onFocus: (handler) => {
    const listener = () => handler()
    ipcRenderer.on('desktop:focus', listener)
    return () => ipcRenderer.removeListener('desktop:focus', listener)
  },
})
