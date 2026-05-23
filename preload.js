const { contextBridge, ipcRenderer } = require('electron');

contextBridge.exposeInMainWorld('debuggerAPI', {
  startSimulator: (port) => ipcRenderer.invoke('start-simulator', port),
  stopSimulator: () => ipcRenderer.invoke('stop-simulator'),
  getRegisters: () => ipcRenderer.invoke('get-registers'),
  readMemory: (address, length) => ipcRenderer.invoke('read-memory', address, length),
  writeMemory: (address, data) => ipcRenderer.invoke('write-memory', address, data),
  step: () => ipcRenderer.invoke('step'),
  continue: () => ipcRenderer.invoke('continue'),
  halt: () => ipcRenderer.invoke('halt'),
  setBreakpoint: (address) => ipcRenderer.invoke('set-breakpoint', address),
  removeBreakpoint: (address) => ipcRenderer.invoke('remove-breakpoint', address),
  loadProgram: (elfPath) => ipcRenderer.invoke('load-program', elfPath),
  sendGdbCommand: (command) => ipcRenderer.invoke('gdb-command', command),

  onSimulatorLog: (callback) => {
    ipcRenderer.on('simulator-log', (_, data) => callback(data));
  },
  onSimulatorStarted: (callback) => {
    ipcRenderer.on('simulator-started', (_, data) => callback(data));
  },
  onSimulatorStopped: (callback) => {
    ipcRenderer.on('simulator-stopped', () => callback());
  },
  onSimulatorError: (callback) => {
    ipcRenderer.on('simulator-error', (_, error) => callback(error));
  },
  onGdbResponse: (callback) => {
    ipcRenderer.on('gdb-response', (_, response) => callback(response));
  }
});
