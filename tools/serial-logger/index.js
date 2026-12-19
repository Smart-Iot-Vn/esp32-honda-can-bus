'use strict';

const fs = require('fs');
const path = require('path');
const readline = require('readline');
const { SerialPort } = require('serialport');
const { ReadlineParser } = require('@serialport/parser-readline');

function pad2(n) {
  return String(n).padStart(2, '0');
}

function pad3(n) {
  return String(n).padStart(3, '0');
}

function formatTime(d) {
  return `${pad2(d.getHours())}:${pad2(d.getMinutes())}:${pad2(d.getSeconds())}.${pad3(d.getMilliseconds())}`;
}

function formatFileStamp(d) {
  return `${d.getFullYear()}${pad2(d.getMonth() + 1)}${pad2(d.getDate())}_${pad2(d.getHours())}${pad2(d.getMinutes())}${pad2(d.getSeconds())}`;
}

function parseArgs(argv) {
  const opts = {
    port: 'COM9',
    baud: 115200,
    out: null,
    list: false,
    reconnect: true,
  };

  for (let i = 0; i < argv.length; i++) {
    const a = argv[i];
    if (a === '--list' || a === '-l') {
      opts.list = true;
    } else if (a === '--no-reconnect') {
      opts.reconnect = false;
    } else if ((a === '--port' || a === '-p') && argv[i + 1]) {
      opts.port = argv[++i];
    } else if ((a === '--baud' || a === '-b') && argv[i + 1]) {
      opts.baud = Number(argv[++i]) || 115200;
    } else if ((a === '--out' || a === '-o') && argv[i + 1]) {
      opts.out = argv[++i];
    } else if (!a.startsWith('-') && /^COM\d+$/i.test(a)) {
      opts.port = a.toUpperCase();
    }
  }
  return opts;
}

async function listPorts() {
  const ports = await SerialPort.list();
  if (ports.length === 0) {
    console.log('Khong tim thay cong COM nao.');
    return;
  }
  console.log('Danh sach cong COM:');
  for (const p of ports) {
    const info = [p.friendlyName, p.manufacturer, p.serialNumber].filter(Boolean).join(' | ');
    console.log(`  - ${p.path}${info ? ` (${info})` : ''}`);
  }
}

async function main() {
  const opts = parseArgs(process.argv.slice(2));

  if (opts.list) {
    await listPorts();
    return;
  }

  const projectRoot = path.resolve(__dirname, '..', '..');
  const logDir = path.join(projectRoot, 'log');
  if (!fs.existsSync(logDir)) {
    fs.mkdirSync(logDir, { recursive: true });
  }

  const defaultName = `${opts.port.toLowerCase()}_${formatFileStamp(new Date())}.log`;
  const logPath = opts.out ? path.resolve(opts.out) : path.join(logDir, defaultName);
  fs.mkdirSync(path.dirname(logPath), { recursive: true });

  const logStream = fs.createWriteStream(logPath, { flags: 'a', encoding: 'utf8' });

  const writeBoth = (text) => {
    console.log(text);
    logStream.write(text + '\n');
  };

  console.log(`=== ESP32 Serial Logger ===`);
  console.log(`Port : ${opts.port} @ ${opts.baud} bps`);
  console.log(`File : ${logPath}`);
  console.log(`Lenh : Go lenh (vd: stat, help, tx ...) roi Enter | Nhan Ctrl+C de thoat\n`);

  let port = null;
  let closing = false;
  let reconnectTimer = null;

  const rl = readline.createInterface({
    input: process.stdin,
    crlfDelay: Infinity,
  });

  rl.on('line', (line) => {
    if (port && port.isOpen) {
      port.write(line + '\n');
    } else {
      console.log('[Logger] Port chua mo, khong gui duoc lenh.');
    }
  });

  const connect = () => {
    if (closing) return;

    port = new SerialPort({
      path: opts.port,
      baudRate: opts.baud,
      autoOpen: false,
    });

    const parser = port.pipe(new ReadlineParser({ delimiter: '\n' }));

    parser.on('data', (rawLine) => {
      const clean = rawLine.replace(/\r$/, '');
      const stamped = `${formatTime(new Date())} > ${clean}`;
      writeBoth(stamped);
    });

    port.on('open', () => {
      // Giu DTR=0, RTS=0 de khong reset ESP32-C3 Super Mini qua USB-Serial/JTAG
      port.set({ dtr: false, rts: false }, (err) => {
        if (err) {
          console.error(`[Logger] Canh bao set DTR/RTS: ${err.message}`);
        }
      });
      writeBoth(`${formatTime(new Date())} > [Logger] Da ket noi ${opts.port}`);
    });

    port.on('error', (err) => {
      console.error(`${formatTime(new Date())} > [Logger] Loi ${opts.port}: ${err.message}`);
      scheduleReconnect();
    });

    port.on('close', () => {
      if (!closing) {
        writeBoth(`${formatTime(new Date())} > [Logger] Mat ket noi ${opts.port}`);
        scheduleReconnect();
      }
    });

    port.open((err) => {
      if (err) {
        console.error(`${formatTime(new Date())} > [Logger] Khong mo duoc ${opts.port}: ${err.message}`);
        scheduleReconnect();
      }
    });
  };

  const scheduleReconnect = () => {
    if (closing || !opts.reconnect || reconnectTimer) return;
    reconnectTimer = setTimeout(() => {
      reconnectTimer = null;
      connect();
    }, 2000);
  };

  const shutdown = () => {
    if (closing) return;
    closing = true;
    if (reconnectTimer) clearTimeout(reconnectTimer);
    rl.close();

    const finish = () => {
      logStream.end(() => {
        console.log(`\nDa luu log tai: ${logPath}`);
        process.exit(0);
      });
    };

    if (port && port.isOpen) {
      port.close(() => finish());
    } else {
      finish();
    }
  };

  process.on('SIGINT', shutdown);
  connect();
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});
