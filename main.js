const { app, BrowserWindow, ipcMain } = require('electron');
const path = require('path');
const net = require('net');
const { spawn } = require('child_process');

let mainWindow;
let simulatorProcess = null;
let gdbSocket = null;
let isSimulatorRunning = false;
let gdbBuffer = '';
let commandQueue = [];
let isCommandPending = false;

function createWindow() {
  mainWindow = new BrowserWindow({
    width: 1400,
    height: 900,
    minWidth: 1000,
    minHeight: 600,
    webPreferences: {
      preload: path.join(__dirname, 'preload.js'),
      contextIsolation: true,
      nodeIntegration: false
    }
  });

  mainWindow.loadFile(path.join(__dirname, 'renderer', 'index.html'));
  mainWindow.webContents.openDevTools();
}

app.whenReady().then(() => {
  createWindow();

  app.on('activate', () => {
    if (BrowserWindow.getAllWindows().length === 0) {
      createWindow();
    }
  });
});

app.on('window-all-closed', () => {
  stopSimulator();
  if (process.platform !== 'darwin') {
    app.quit();
  }
});

ipcMain.handle('start-simulator', async (event, port = 3333) => {
  if (isSimulatorRunning) {
    return { success: false, message: 'Simulator already running' };
  }

  try {
    let simPath = path.join(__dirname, 'simulator', 'build', 'riscv-simulator.exe');
    const fs = require('fs');
    if (!fs.existsSync(simPath)) {
      simPath = path.join(__dirname, 'simulator', 'build', 'Release', 'riscv-simulator.exe');
    }
    simulatorProcess = spawn(simPath, ['--port', port.toString(), '--debug']);

    simulatorProcess.stdout.on('data', (data) => {
      console.log(`[Simulator] ${data}`);
      mainWindow.webContents.send('simulator-log', data.toString());
    });

    simulatorProcess.stderr.on('data', (data) => {
      console.error(`[Simulator Error] ${data}`);
      mainWindow.webContents.send('simulator-log', `ERROR: ${data.toString()}`);
    });

    simulatorProcess.on('close', (code) => {
      console.log(`Simulator exited with code ${code}`);
      isSimulatorRunning = false;
      if (gdbSocket) {
        gdbSocket.destroy();
        gdbSocket = null;
      }
      mainWindow.webContents.send('simulator-stopped');
    });

    await new Promise(resolve => setTimeout(resolve, 1000));

    gdbBuffer = '';
    commandQueue = [];
    isCommandPending = false;

    gdbSocket = new net.Socket();
    gdbSocket.setNoDelay(true);

    gdbSocket.connect(port, '127.0.0.1', () => {
      console.log('Connected to GDB server');
      isSimulatorRunning = true;
      mainWindow.webContents.send('simulator-started', { port });
    });

    gdbSocket.on('data', (data) => {
      gdbBuffer += data.toString();
      processGdbResponses();
    });

    gdbSocket.on('error', (err) => {
      console.error('GDB socket error:', err);
      mainWindow.webContents.send('simulator-error', err.message);
      rejectAllCommands(err.message);
    });

    gdbSocket.on('close', () => {
      console.log('GDB connection closed');
      gdbSocket = null;
      rejectAllCommands('Connection closed');
    });

    return { success: true, port };
  } catch (error) {
    return { success: false, message: error.message };
  }
});

ipcMain.handle('stop-simulator', async () => {
  stopSimulator();
  return { success: true };
});

function stopSimulator() {
  rejectAllCommands('Simulator stopped');
  if (gdbSocket) {
    gdbSocket.destroy();
    gdbSocket = null;
  }
  if (simulatorProcess) {
    simulatorProcess.kill();
    simulatorProcess = null;
  }
  isSimulatorRunning = false;
  gdbBuffer = '';
}

function processGdbResponses() {
  while (gdbBuffer.length > 0) {
    if (gdbBuffer.startsWith('+')) {
      gdbBuffer = gdbBuffer.slice(1);
      continue;
    }
    if (gdbBuffer.startsWith('-')) {
      gdbBuffer = gdbBuffer.slice(1);
      continue;
    }
    const dollarIdx = gdbBuffer.indexOf('$');
    const hashIdx = gdbBuffer.indexOf('#');
    if (dollarIdx !== -1 && hashIdx !== -1 && hashIdx + 2 < gdbBuffer.length) {
      const packet = gdbBuffer.slice(dollarIdx + 1, hashIdx);
      gdbBuffer = gdbBuffer.slice(hashIdx + 3);

      if (commandQueue.length > 0 && isCommandPending) {
        const cmd = commandQueue.shift();
        isCommandPending = false;
        if (cmd.resolve) {
          cmd.resolve(packet);
        }
        if (cmd.timeoutId) {
          clearTimeout(cmd.timeoutId);
        }
      }

      mainWindow.webContents.send('gdb-response', packet);

      processNextCommand();
    } else {
      break;
    }
  }
}

function processNextCommand() {
  if (isCommandPending || commandQueue.length === 0) {
    return;
  }

  if (!gdbSocket || !gdbSocket.writable) {
    rejectAllCommands('Not connected to simulator');
    return;
  }

  const cmd = commandQueue[0];
  isCommandPending = true;

  let checksum = 0;
  for (let i = 0; i < cmd.command.length; i++) {
    checksum += cmd.command.charCodeAt(i);
  }
  checksum = (checksum & 0xff).toString(16).padStart(2, '0');
  const packet = `$${cmd.command}#${checksum}`;

  cmd.timeoutId = setTimeout(() => {
    const idx = commandQueue.indexOf(cmd);
    if (idx !== -1) {
      commandQueue.splice(idx, 1);
    }
    isCommandPending = false;
    if (cmd.reject) {
      cmd.reject(new Error('Command timeout'));
    }
    processNextCommand();
  }, 3000);

  gdbSocket.write(packet);
}

function sendGdbCommand(command) {
  return new Promise((resolve, reject) => {
    if (!gdbSocket || !gdbSocket.writable) {
      reject(new Error('Not connected to simulator'));
      return;
    }

    commandQueue.push({
      command,
      resolve,
      reject,
      timeoutId: null
    });

    processNextCommand();
  });
}

function rejectAllCommands(errorMsg) {
  while (commandQueue.length > 0) {
    const cmd = commandQueue.shift();
    if (cmd.timeoutId) {
      clearTimeout(cmd.timeoutId);
    }
    if (cmd.reject) {
      cmd.reject(new Error(errorMsg));
    }
  }
  isCommandPending = false;
}

ipcMain.handle('gdb-command', async (event, command) => {
  try {
    const response = await sendGdbCommand(command);
    return { success: true, response };
  } catch (error) {
    return { success: false, error: error.message };
  }
});

ipcMain.handle('get-registers', async () => {
  try {
    const response = await sendGdbCommand('g');
    return { success: true, data: response };
  } catch (error) {
    return { success: false, error: error.message };
  }
});

ipcMain.handle('read-memory', async (event, address, length) => {
  try {
    const addrHex = address.toString(16);
    const lenHex = length.toString(16);
    const response = await sendGdbCommand(`m${addrHex},${lenHex}`);
    return { success: true, data: response };
  } catch (error) {
    return { success: false, error: error.message };
  }
});

ipcMain.handle('write-memory', async (event, address, data) => {
  try {
    const addrHex = address.toString(16);
    const dataHex = Buffer.from(data).toString('hex');
    const response = await sendGdbCommand(`M${addrHex},${dataHex.length / 2}:${dataHex}`);
    return { success: true, response };
  } catch (error) {
    return { success: false, error: error.message };
  }
});

ipcMain.handle('step', async () => {
  try {
    const response = await sendGdbCommand('s');
    return { success: true, response };
  } catch (error) {
    return { success: false, error: error.message };
  }
});

ipcMain.handle('continue', async () => {
  try {
    const response = await sendGdbCommand('c');
    return { success: true, response };
  } catch (error) {
    return { success: false, error: error.message };
  }
});

ipcMain.handle('halt', async () => {
  try {
    if (gdbSocket) {
      gdbSocket.write('\x03');
    }
    return { success: true };
  } catch (error) {
    return { success: false, error: error.message };
  }
});

ipcMain.handle('set-breakpoint', async (event, address) => {
  try {
    const addrHex = address.toString(16);
    const response = await sendGdbCommand(`Z0,${addrHex},4`);
    return { success: response === 'OK', response };
  } catch (error) {
    return { success: false, error: error.message };
  }
});

ipcMain.handle('remove-breakpoint', async (event, address) => {
  try {
    const addrHex = address.toString(16);
    const response = await sendGdbCommand(`z0,${addrHex},4`);
    return { success: response === 'OK', response };
  } catch (error) {
    return { success: false, error: error.message };
  }
});

ipcMain.handle('load-program', async (event, elfPath) => {
  try {
    const response = await sendGdbCommand(`vFile:open:${Buffer.from(elfPath).toString('hex')},0,0`);
    return { success: true, response };
  } catch (error) {
    return { success: false, error: error.message };
  }
});
