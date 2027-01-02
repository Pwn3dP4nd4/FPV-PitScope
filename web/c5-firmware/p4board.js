// Instalador de la placa Wireless-Tag WTDKP4C5-S1 (un ESP32-C5 detras de un ESP32-P4), para index.html.
//
// Por el USB-C solo se llega al P4. Lo graba esptool-js; el C5 se actualiza a si mismo: el puente del P4 le pasa su
// firmware y el lo guarda en su otra ranura (ordenes OTA, docs/p4-bridge.md del fork). Si el nuevo no contesta, el
// siguiente reinicio vuelve al anterior.
//
// Un C5 que aun no sabe hacerlo (como viene de fabrica) se graba una vez por un adaptador serie en J7. El P4 se queda
// parado mientras tanto: su puente maneja el reinicio del C5.
//
// Sin DOM: la pagina pasa lo suyo en "ui", y las pruebas (scripts/c5-installer-test.mjs) una placa simulada.
import {loadImages, md5BySize, readVariant, restartChip} from './installer.js';

const kPiece = 1024;  // lo que el C5 guarda y confirma de cada vez (OTA_PIECE)
const kMinP4Revision = 300;  // el firmware es para el P4 v3.0 o posterior (modulo N16R32X)
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// Un fallo con texto propio en la pagina (kTexts de installer.js)
export class BoardError extends Error {
  constructor(key, values = {}) {
    super(key);
    this.key = key;
    this.values = values;
  }
}

// fw/manifest-wtdkp4c5-s1.json (tools/board_release.py del fork): lo que lleva cada chip
export function readBoardManifest(m) {
  const v = (m && m.variants) || {};
  return {p4: readVariant(v.p4, 'ESP32-P4'), c5: readVariant(v.c5, 'ESP32-C5')};
}

// La huella del firmware (su ELF), como la dice OTA?: de la cabecera de la imagen
export function elfOf(image) {
  return [...image.subarray(0xb0, 0xb8)].map((b) => b.toString(16).padStart(2, '0')).join('');
}

// Sin saltos de linea: el puente se queda las lineas que empiezan por P4, y uno suelto es que el PC se va
export function escaped(piece) {
  const out = [];
  for (const b of piece) {
    if (b === 0x0a) out.push(0x1b, 1);
    else if (b === 0x1b) out.push(0x1b, 2);
    else out.push(b);
  }
  return new Uint8Array(out);
}

// El protocolo de texto por el puerto serie del P4
export class Link {
  constructor(port) {
    this.port = port;
    this.text = '';
    this.closed = false;
    this.wake = () => {};  // de quien espera datos
  }

  async open() {
    await this.port.open({baudRate: 115200, bufferSize: 1 << 16});
    this.reader = this.port.readable.getReader();
    this.writer = this.port.writable.getWriter();
    this.pump = (async () => {
      try {
        for (;;) {
          const {value, done} = await this.reader.read();
          if (done) break;
          for (const b of value) this.text += String.fromCharCode(b);
          this.wake();
        }
      } catch (e) {}  // desenchufada
      this.closed = true;
      this.wake();
    })();
    return this;
  }

  write(data) { return this.writer.write(typeof data === 'string' ? new TextEncoder().encode(data) : data); }

  // La primera linea entera que empieza por start, o por ERR; null si no llega. Lo leido hasta ahi se olvida
  async line(start, ms) {
    const wanted = new RegExp(`(?:^|\\n)((?:ERR|${start.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')})[ -~]*)\\r?\\n`);
    for (const end = Date.now() + ms; ;) {
      const m = wanted.exec(this.text);
      if (m) {
        this.text = this.text.slice(m.index + m[0].length - 1);  // su salto de linea empieza la siguiente
        return m[1];
      }
      if (this.closed || Date.now() >= end) return null;
      // despierta al llegar algo: con la pestana detras, Chrome deja los temporizadores en uno por segundo
      await new Promise((r) => {
        const timer = setTimeout(r, end - Date.now());
        this.wake = () => { clearTimeout(timer); r(); };
      });
    }
  }

  async ask(command, start = 'OK', ms = 2000) {
    this.text = '';
    await this.write(command + '\n');
    return this.line(start, ms);
  }

  async close() {
    try { await this.reader.cancel(); } catch (e) {}
    await this.pump;
    try { this.reader.releaseLock(); } catch (e) {}
    try { this.writer.releaseLock(); } catch (e) {}
    try { await this.port.close(); } catch (e) {}
  }
}

const is = (line, start) => !!line && line.startsWith(start);

// El firmware del C5: {state: 'new' | 'kept', elf}, o null si no contesta
async function c5Firmware(link) {
  const line = await link.ask('OTA?', 'OTA ota');
  const w = is(line, 'OTA ') ? line.split(' ') : [];
  return w[3] === 'elf' ? {state: w[2], elf: w[4]} : null;
}

// Que hay en la placa. bridge: la version del puente del P4, o null; answers: el C5 contesta (tras encenderse tarda un
// poco); c5: su firmware si sabe actualizarse, o null
export async function inspect(link) {
  await link.write('\nSTOP\n');  // un video que otro programa dejara en marcha
  await sleep(300);
  const p4 = await link.ask('P4?', 'P4 ', 1500);
  if (!is(p4, 'P4 ')) return {bridge: null, answers: false, c5: null};
  const bridge = p4.split(' ')[1];
  if (p4.split(' ').includes('P4RAW')) await link.ask('P4RAW 0 0');
  const caps = await link.ask('CAPS', 'CAPS ');
  const answers = is(caps, 'CAPS ');
  return {bridge, answers, c5: answers && caps.split(' ').includes('OTA') ? await c5Firmware(link) : null};
}

async function restartC5(link, ms) {
  await link.ask('P4RESET');
  for (const end = Date.now() + ms; Date.now() < end;) {
    await sleep(500);
    const fw = await c5Firmware(link);
    if (fw) return fw;
  }
  return null;
}

const answered = (line, start) => {
  if (!is(line, start)) throw new BoardError('c5Stopped', {e: line || 'no answer'});
};

// Manda la imagen al C5, que la guarda, la comprueba y la arranca; se confirma cuando contesta la nueva
export async function updateC5(link, image, progress, startMs = 12000) {
  const now = await c5Firmware(link);
  if (now && now.state === 'new') await link.ask('OTA KEEP');  // de una instalacion que se corto antes de confirmar
  link.text = '';
  await link.write(`OTA ${image.length}\n`);
  answered(await link.line('OTA ready', 5000), 'OTA ready');
  try {
    for (let at = 0; at < image.length; at += kPiece) {
      await link.write(escaped(image.subarray(at, at + kPiece)));
      answered(await link.line('+', 5000), '+');
      progress(Math.floor((100 * Math.min(at + kPiece, image.length)) / image.length));
    }
  } catch (e) {
    await link.write('\n').catch(() => {});  // el C5 lo deja en el acto
    throw e;
  }
  await link.write('\n');
  answered(await link.line('OTA done', 20000), 'OTA done');
  const fw = await restartC5(link, startMs);
  if (fw && fw.elf === elfOf(image)) {
    if (is(await link.ask('OTA KEEP'), 'OK')) return;
    throw new BoardError('c5Stopped', {e: 'OTA KEEP'});
  }
  if (!fw) await restartC5(link, startMs);  // sin confirmar: vuelve el de antes
  throw new BoardError('c5Back');
}

// Instala los dos firmwares. ui: {serial, loader(port) -> ESPLoader, disconnect(loader), fetchBytes, status(clave,
// valores), progress(%), backup (o no) y save(bytes, chip)}. Sin adapter, todo por el USB-C; devuelve 'adapter', sin
// haber escrito nada, si el C5 aun no sabe actualizarse. Con el, los dos chips con esptool.
export async function installBoard(ui, release, port, adapter = null) {
  const images = {p4: await loadImages(release.p4.parts, ui.fetchBytes),
                  c5: await loadImages(release.c5.parts, ui.fetchBytes)};
  const c5Image = images.c5[release.c5.parts.findIndex((p) => p.name.endsWith('-firmware.bin'))].data;

  // Tras reiniciarse, el P4 desaparece del USB y vuelve: el mismo puerto u otro igual ya autorizado
  const {usbVendorId, usbProductId} = port.getInfo();
  const ports = async () => {
    const same = (await ui.serial.getPorts()).filter((p) => p.getInfo().usbVendorId === usbVendorId &&
                                                            p.getInfo().usbProductId === usbProductId);
    return same.includes(port) ? [port] : same;
  };
  // El puente, cuando lo que hay en la placa cumple ready; null si no llega
  const bridge = async (ms, ready) => {
    for (const end = Date.now() + ms; ;) {
      for (const p of await ports()) {
        const link = new Link(p);
        try {
          await link.open();
          // sin cerrarlo mientras siga ahi: el puente, y luego el C5, tardan en arrancar
          for (const stay = Date.now() + 10000; !link.closed && Date.now() < Math.min(stay, end);) {
            const found = await inspect(link);
            if (ready(found)) return {link, ...found};
            await sleep(300);
          }
        } catch (e) {}  // aun no esta
        await link.close();
      }
      if (Date.now() >= end) return null;
      await sleep(500);
    }
  };

  const connect = async (p, chip) => {
    ui.status(chip === 'ESP32-P4' ? 'connectingP4' : 'connectingC5');
    const loader = ui.loader(p);
    try {
      await loader.main();
      if (loader.chip.CHIP_NAME !== chip) throw new BoardError('otherChip', {c: loader.chip.CHIP_NAME, w: chip});
      if (chip === 'ESP32-P4' && (await loader.chip.getChipRevision(loader)) < kMinP4Revision)
        throw new BoardError('oldP4');
      return loader;
    } catch (e) {
      await ui.disconnect(loader);
      throw e;
    }
  };
  const backup = async (loader, chip) => {
    const size = loader.flashSizeBytes(await loader.detectFlashSize());
    if (!(size > 0)) throw new Error('flash size not detected');
    ui.save(await loader.readFlash(0, size, (_, got, total) => {
      const p = Math.floor((100 * got) / total);
      ui.progress(p);
      ui.status('reading', {p});
    }), chip);
  };
  const write = (loader, chip) => loader.writeFlash({
    fileArray: images[chip], flashMode: 'keep', flashFreq: 'keep', flashSize: 'keep', eraseAll: false, compress: true,
    calculateMD5Hash: md5BySize(release[chip].parts),
    reportProgress: (i, written, total) => {
      const p = Math.floor((100 * written) / total);
      ui.progress(p);
      ui.status('writing', {f: release[chip].parts[i].name, p});
    },
  });
  const restart = async (loader) => {
    try { await restartChip(loader); } finally { await ui.disconnect(loader); }
  };
  const p4Port = async () => (await ports())[0] || port;

  if (adapter) {
    const p4 = await connect(await p4Port(), 'ESP32-P4');  // parado desde aqui hasta el final
    try {
      const c5 = await connect(adapter, 'ESP32-C5');
      try {
        if (ui.backup) {
          await backup(p4, 'p4');
          await backup(c5, 'c5');
        }
        await write(p4, 'p4');
        await write(c5, 'c5');
      } finally {
        await restart(c5);
      }
    } finally {
      await restart(p4);
    }
  } else {
    ui.status('looking');
    const found = await bridge(6000, (f) => f.answers);
    if (found) await found.link.close();
    const c5 = found && found.c5;
    if (!c5 || found.bridge !== release.p4.version) {
      const p4 = await connect(await p4Port(), 'ESP32-P4');
      try {
        if (c5) {
          if (ui.backup) await backup(p4, 'p4');
          await write(p4, 'p4');
        }
      } finally {
        await restart(p4);
      }
      if (!c5) return 'adapter';
    }
  }

  ui.status('restarting');
  const now = await bridge(25000, (f) => f.c5);
  if (!now) throw new BoardError('noBridge');
  try {
    if (now.bridge !== release.p4.version) throw new BoardError('noBridge');
    if (now.c5.elf !== elfOf(c5Image)) {
      await updateC5(now.link, c5Image, (p) => {
        ui.progress(p);
        ui.status('updatingC5', {p});
      });
    }
  } finally {
    await now.link.close();
  }
  return 'done';
}
