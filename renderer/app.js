const api = window.debuggerAPI;

const REGISTER_NAMES = [
  'zero', 'ra', 'sp', 'gp', 'tp', 't0', 't1', 't2',
  's0', 's1', 'a0', 'a1', 'a2', 'a3', 'a4', 'a5',
  'a6', 'a7', 's2', 's3', 's4', 's5', 's6', 's7',
  's8', 's9', 's10', 's11', 't3', 't4', 't5', 't6',
  'pc'
];

const CSR_NAMES = [
  'mcause', 'mepc', 'mstatus', 'mtvec',
  'scause', 'sepc', 'sstatus', 'stvec',
  'mie', 'mip', 'mtval', 'stval'
];

let previousRegisters = {};
let breakpoints = new Set();
let isConnected = false;
let currentPC = 0x80000000;

document.addEventListener('DOMContentLoaded', () => {
  initializeRegisters();
  initializeCSRRegisters();
  bindEvents();
  setupEventListeners();
  logMessage('调试器已就绪。点击"启动模拟器"开始。', 'log');
});

function initializeRegisters() {
  const container = document.getElementById('registers-container');
  container.innerHTML = '';
  
  REGISTER_NAMES.forEach((name, index) => {
    const regItem = document.createElement('div');
    regItem.className = 'register-item';
    regItem.id = `reg-${name}`;
    regItem.innerHTML = `
      <span class="register-name">${name.padEnd(5)}</span>
      <span class="register-value" data-reg="${name}">0x00000000</span>
    `;
    container.appendChild(regItem);
    previousRegisters[name] = 0;
  });
}

function initializeCSRRegisters() {
  const container = document.getElementById('csr-container');
  container.innerHTML = '';
  
  CSR_NAMES.forEach(name => {
    const regItem = document.createElement('div');
    regItem.className = 'register-item';
    regItem.id = `csr-${name}`;
    regItem.innerHTML = `
      <span class="register-name">${name.padEnd(8)}</span>
      <span class="register-value" data-csr="${name}">0x00000000</span>
    `;
    container.appendChild(regItem);
  });
}

function bindEvents() {
  document.getElementById('btn-start').addEventListener('click', startSimulator);
  document.getElementById('btn-stop').addEventListener('click', stopSimulator);
  document.getElementById('btn-step').addEventListener('click', stepInstruction);
  document.getElementById('btn-continue').addEventListener('click', continueExecution);
  document.getElementById('btn-halt').addEventListener('click', haltExecution);
  document.getElementById('btn-refresh-regs').addEventListener('click', refreshRegisters);
  document.getElementById('btn-refresh-mem').addEventListener('click', refreshMemory);
  document.getElementById('btn-clear-console').addEventListener('click', clearConsole);
  document.getElementById('btn-send-gdb').addEventListener('click', sendGdbCommand);
  document.getElementById('btn-add-breakpoint').addEventListener('click', addBreakpointDialog);
  document.getElementById('btn-remove-all-breakpoints').addEventListener('click', removeAllBreakpoints);
  document.getElementById('btn-add-breakpoint-confirm').addEventListener('click', addBreakpointFromInput);
  document.getElementById('new-breakpoint-addr').addEventListener('keypress', (e) => {
    if (e.key === 'Enter') addBreakpointFromInput();
  });
  document.getElementById('gdb-command-input').addEventListener('keypress', (e) => {
    if (e.key === 'Enter') sendGdbCommand();
  });
  document.getElementById('file-load').addEventListener('change', loadProgram);
  document.getElementById('addr-goto').addEventListener('keypress', (e) => {
    if (e.key === 'Enter') gotoAddress();
  });
}

function setupEventListeners() {
  api.onSimulatorLog((data) => {
    logMessage(`[Simulator] ${data.trim()}`, 'log');
  });

  api.onSimulatorStarted((data) => {
    isConnected = true;
    updateStatus('connected', `已连接 (端口: ${data.port})`);
    setControlsEnabled(true);
    logMessage('模拟器已启动并连接成功！', 'log');
    refreshAll();
  });

  api.onSimulatorStopped(() => {
    isConnected = false;
    updateStatus('disconnected', '未连接');
    setControlsEnabled(false);
    logMessage('模拟器已停止。', 'error');
  });

  api.onSimulatorError((error) => {
    logMessage(`错误: ${error}`, 'error');
  });

  api.onGdbResponse((response) => {
    logMessage(`GDB 响应: ${response}`, 'response');
  });
}

async function startSimulator() {
  updateStatus('connecting', '正在连接...');
  logMessage('正在启动模拟器...', 'log');
  
  const result = await api.startSimulator(3333);
  if (!result.success) {
    updateStatus('disconnected', '未连接');
    logMessage(`启动失败: ${result.message}`, 'error');
  }
}

async function stopSimulator() {
  if (!isConnected) return;
  
  const result = await api.stopSimulator();
  if (result.success) {
    logMessage('正在停止模拟器...', 'log');
  }
}

async function stepInstruction() {
  if (!isConnected) return;
  
  const result = await api.step();
  if (result.success) {
    logMessage('单步执行', 'command');
    await refreshAll();
  } else {
    logMessage(`单步失败: ${result.error}`, 'error');
  }
}

async function continueExecution() {
  if (!isConnected) return;
  
  setControlsEnabled(false);
  logMessage('继续执行...', 'command');
  
  const result = await api.continue();
  if (result.success) {
    await refreshAll();
    
    if (breakpoints.has(currentPC)) {
      logMessage(`命中断点: 0x${currentPC.toString(16).padStart(8, '0')}`, 'response');
    } else {
      logMessage('执行已暂停（程序结束或手动暂停）', 'log');
    }
  } else {
    logMessage(`运行失败: ${result.error}`, 'error');
  }
  
  if (isConnected) {
    setControlsEnabled(true);
  }
}

async function haltExecution() {
  if (!isConnected) return;
  
  const result = await api.halt();
  if (result.success) {
    logMessage('暂停执行', 'command');
    await refreshAll();
  } else {
    logMessage(`暂停失败: ${result.error}`, 'error');
  }
}

async function refreshRegisters() {
  if (!isConnected) return;
  
  const result = await api.getRegisters();
  if (result.success && result.data) {
    parseRegisterData(result.data);
  }
}

function parseRegisterData(data) {
  const regCount = 33;
  const bytesPerReg = 4;
  
  for (let i = 0; i < regCount && i * 8 < data.length; i++) {
    const hexValue = data.substring(i * 8, i * 8 + 8);
    const littleEndianHex = hexValue.match(/.{2}/g).reverse().join('');
    const value = parseInt(littleEndianHex, 16);
    const regName = REGISTER_NAMES[i] || `x${i}`;
    
    updateRegisterValue(regName, value);
  }
}

function updateRegisterValue(name, value) {
  const regElement = document.querySelector(`[data-reg="${name}"]`);
  if (regElement) {
    const formattedValue = `0x${value.toString(16).padStart(8, '0')}`;
    regElement.textContent = formattedValue;
    
    const regItem = regElement.parentElement;
    if (previousRegisters[name] !== value) {
      regItem.classList.add('changed');
      setTimeout(() => regItem.classList.remove('changed'), 500);
      previousRegisters[name] = value;
    }
    
    if (name === 'pc') {
      currentPC = value;
      updateDisassemblyHighlight(value);
    }
  }
}

async function refreshMemory() {
  if (!isConnected) return;
  
  const addrInput = document.getElementById('mem-address');
  const lenInput = document.getElementById('mem-length');
  
  let address = parseInt(addrInput.value, 16);
  if (isNaN(address)) {
    address = 0x80000000;
  }
  
  let length = parseInt(lenInput.value, 10);
  if (isNaN(length) || length < 16) {
    length = 256;
  }
  
  const result = await api.readMemory(address, length);
  if (result.success && result.data) {
    renderMemory(address, result.data);
  }
}

function renderMemory(startAddress, hexData) {
  const container = document.getElementById('memory-container');
  container.innerHTML = '';
  
  const bytesPerRow = 16;
  const totalBytes = hexData.length / 2;
  
  for (let row = 0; row * bytesPerRow < totalBytes; row++) {
    const rowAddress = startAddress + row * bytesPerRow;
    const rowElement = document.createElement('div');
    rowElement.className = 'memory-row';
    
    let hexContent = '';
    let asciiContent = '';
    
    for (let col = 0; col < bytesPerRow; col++) {
      const byteIndex = row * bytesPerRow + col;
      if (byteIndex * 2 < hexData.length) {
        const byteHex = hexData.substring(byteIndex * 2, byteIndex * 2 + 2);
        hexContent += `<span>${byteHex}</span>`;
        
        const byteValue = parseInt(byteHex, 16);
        if (byteValue >= 32 && byteValue <= 126) {
          asciiContent += String.fromCharCode(byteValue);
        } else {
          asciiContent += '<span class="non-printable">.</span>';
        }
      } else {
        hexContent += '<span>  </span>';
        asciiContent += ' ';
      }
    }
    
    rowElement.innerHTML = `
      <span class="memory-address">0x${rowAddress.toString(16).padStart(8, '0')}</span>
      <span class="memory-hex">${hexContent}</span>
      <span class="memory-ascii">${asciiContent}</span>
    `;
    
    container.appendChild(rowElement);
  }
}

async function refreshAll() {
  await Promise.allSettled([
    refreshRegisters(),
    refreshMemory(),
    updateDisassembly()
  ]);
}

function updateDisassembly() {
  const container = document.getElementById('disassembly-container');
  container.innerHTML = '';
  
  const sampleInstructions = [
    { addr: 0x80000000, hex: '00002197', mnemonic: 'auipc', operands: 'gp,0x0' },
    { addr: 0x80000004, hex: '80018193', mnemonic: 'addi', operands: 'gp,gp,-2048' },
    { addr: 0x80000008, hex: '00000593', mnemonic: 'li', operands: 'a1,0' },
    { addr: 0x8000000c, hex: '00a00613', mnemonic: 'li', operands: 'a2,10' },
    { addr: 0x80000010, hex: '00c58663', mnemonic: 'beq', operands: 'a1,a2,loop_end' },
    { addr: 0x80000014, hex: '00158593', mnemonic: 'addi', operands: 'a1,a1,1' },
    { addr: 0x80000018, hex: 'ff9ff06f', mnemonic: 'j', operands: '0x80000010' },
    { addr: 0x8000001c, hex: '0000006f', mnemonic: 'j', operands: '.' },
    { addr: 0x80000020, hex: '00000013', mnemonic: 'nop', operands: '' },
    { addr: 0x80000024, hex: '00000013', mnemonic: 'nop', operands: '' },
    { addr: 0x80000028, hex: '00000013', mnemonic: 'nop', operands: '' },
    { addr: 0x8000002c, hex: '00000013', mnemonic: 'nop', operands: '' },
  ];
  
  sampleInstructions.forEach(inst => {
    const line = document.createElement('div');
    line.className = 'disasm-line';
    line.dataset.addr = `0x${inst.addr.toString(16)}`;
    
    if (breakpoints.has(inst.addr)) {
      line.classList.add('breakpoint');
    }
    if (inst.addr === currentPC) {
      line.classList.add('current');
    }
    
    line.innerHTML = `
      <span class="disasm-breakpoint">${breakpoints.has(inst.addr) ? '●' : ''}</span>
      <span class="disasm-address">0x${inst.addr.toString(16).padStart(8, '0')}</span>
      <span class="disasm-hex">${inst.hex}</span>
      <span class="disasm-mnemonic">${inst.mnemonic}</span>
      <span class="disasm-operands">${inst.operands}</span>
    `;
    
    line.addEventListener('click', () => toggleBreakpoint(inst.addr));
    line.addEventListener('dblclick', () => {
      document.getElementById('mem-address').value = `0x${inst.addr.toString(16)}`;
      refreshMemory();
    });
    
    container.appendChild(line);
  });
}

function updateDisassemblyHighlight(pc) {
  document.querySelectorAll('.disasm-line').forEach(line => {
    line.classList.remove('current');
    const lineAddr = parseInt(line.dataset.addr, 16);
    if (lineAddr === pc) {
      line.classList.add('current');
      line.scrollIntoView({ behavior: 'smooth', block: 'center' });
    }
  });
}

function toggleBreakpoint(address) {
  if (breakpoints.has(address)) {
    removeBreakpoint(address);
  } else {
    addBreakpoint(address);
  }
}

async function addBreakpoint(address) {
  if (!isConnected) return;
  
  const result = await api.setBreakpoint(address);
  if (result.success) {
    breakpoints.add(address);
    updateBreakpointsList();
    updateDisassembly();
    logMessage(`已添加断点: 0x${address.toString(16)}`, 'log');
  } else {
    logMessage(`添加断点失败: ${result.error}`, 'error');
  }
}

async function removeBreakpoint(address) {
  if (!isConnected) return;
  
  const result = await api.removeBreakpoint(address);
  if (result.success) {
    breakpoints.delete(address);
    updateBreakpointsList();
    updateDisassembly();
    logMessage(`已移除断点: 0x${address.toString(16)}`, 'log');
  } else {
    logMessage(`移除断点失败: ${result.error}`, 'error');
  }
}

async function removeAllBreakpoints() {
  const addresses = [...breakpoints];
  for (const addr of addresses) {
    await removeBreakpoint(addr);
  }
}

function addBreakpointDialog() {
  const addrStr = prompt('请输入断点地址 (十六进制，如 0x80000010):');
  if (addrStr) {
    const address = parseInt(addrStr, 16);
    if (!isNaN(address)) {
      addBreakpoint(address);
    }
  }
}

function addBreakpointFromInput() {
  const input = document.getElementById('new-breakpoint-addr');
  const addrStr = input.value.trim();
  
  if (!addrStr) {
    logMessage('请输入断点地址', 'error');
    return;
  }
  
  let address;
  if (addrStr.startsWith('0x') || addrStr.startsWith('0X')) {
    address = parseInt(addrStr, 16);
  } else {
    address = parseInt(addrStr, 16);
  }
  
  if (isNaN(address)) {
    logMessage('无效的地址格式，请输入十六进制地址', 'error');
    return;
  }
  
  if (breakpoints.has(address)) {
    logMessage(`断点已存在: 0x${address.toString(16)}`, 'error');
    return;
  }
  
  addBreakpoint(address);
  input.value = '';
}

function updateBreakpointsList() {
  const container = document.getElementById('breakpoints-list');
  
  if (breakpoints.size === 0) {
    container.innerHTML = '<p class="empty-text">暂无断点</p>';
    return;
  }
  
  container.innerHTML = '';
  [...breakpoints].sort((a, b) => a - b).forEach(addr => {
    const item = document.createElement('div');
    item.className = 'breakpoint-item';
    item.innerHTML = `
      <span class="breakpoint-addr">0x${addr.toString(16).padStart(8, '0')}</span>
      <span class="breakpoint-remove" data-addr="${addr}">✕</span>
    `;
    item.querySelector('.breakpoint-remove').addEventListener('click', () => removeBreakpoint(addr));
    container.appendChild(item);
  });
}

function gotoAddress() {
  const input = document.getElementById('addr-goto');
  const addrStr = input.value.trim();
  if (addrStr) {
    const address = parseInt(addrStr, 16);
    if (!isNaN(address)) {
      document.getElementById('mem-address').value = `0x${address.toString(16)}`;
      refreshMemory();
    }
  }
}

async function sendGdbCommand() {
  if (!isConnected) return;
  
  const input = document.getElementById('gdb-command-input');
  const command = input.value.trim();
  
  if (!command) return;
  
  logMessage(`> ${command}`, 'command');
  input.value = '';
  
  const result = await api.sendGdbCommand(command);
  if (result.success) {
    logMessage(`< ${result.response}`, 'response');
    
    if (command === 'g') {
      parseRegisterData(result.response);
    } else if (command.startsWith('m')) {
      const match = command.match(/m([0-9a-fA-F]+),([0-9a-fA-F]+)/);
      if (match) {
        renderMemory(parseInt(match[1], 16), result.response);
      }
    }
  } else {
    logMessage(`错误: ${result.error}`, 'error');
  }
}

function loadProgram(event) {
  const file = event.target.files[0];
  if (file) {
    logMessage(`已选择文件: ${file.name}`, 'log');
    api.loadProgram(file.path);
  }
  event.target.value = '';
}

function logMessage(message, type = 'log') {
  const consoleOutput = document.getElementById('console-output');
  const line = document.createElement('div');
  line.className = `console-line ${type}`;
  
  const timestamp = new Date().toLocaleTimeString();
  line.innerHTML = `<span style="color: #888; margin-right: 8px;">[${timestamp}]</span>${message}`;
  
  consoleOutput.appendChild(line);
  consoleOutput.scrollTop = consoleOutput.scrollHeight;
}

function clearConsole() {
  document.getElementById('console-output').innerHTML = '';
}

function updateStatus(status, text) {
  const dot = document.getElementById('status-dot');
  const txt = document.getElementById('status-text');
  
  dot.className = `status-dot status-${status}`;
  txt.textContent = text;
}

function setControlsEnabled(enabled) {
  document.getElementById('btn-start').disabled = enabled;
  document.getElementById('btn-stop').disabled = !enabled;
  document.getElementById('btn-continue').disabled = !enabled;
  document.getElementById('btn-step').disabled = !enabled;
  document.getElementById('btn-halt').disabled = !enabled;
  document.getElementById('btn-refresh-regs').disabled = !enabled;
  document.getElementById('btn-refresh-mem').disabled = !enabled;
  document.getElementById('btn-add-breakpoint').disabled = !enabled;
  document.getElementById('btn-remove-all-breakpoints').disabled = !enabled;
  document.getElementById('btn-send-gdb').disabled = !enabled;
  document.getElementById('gdb-command-input').disabled = !enabled;
}
