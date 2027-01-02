// Prueba del instalador de firmware de la web (web/c5-firmware) con placas simuladas, sin navegador ni placa:
//   node scripts/c5-installer-test.mjs
// La placa WTDKP4C5-S1 simulada contesta como el puente del P4 y el C5 (ordenes P4?, CAPS, OTA...), y esptool es uno
// que apunta lo que le piden. Sale con error si algo falla.
import {createHash} from 'node:crypto';
import {copyFileSync, mkdtempSync, rmSync, writeFileSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {dirname, join} from 'node:path';
import {fileURLToPath, pathToFileURL} from 'node:url';

// Los modulos de la pagina son .js sin package.json: node los quiere en una carpeta que diga que lo son
const web = join(dirname(fileURLToPath(import.meta.url)), '..', 'web', 'c5-firmware');
const dir = mkdtempSync(join(tmpdir(), 'c5-installer-'));
writeFileSync(join(dir, 'package.json'), '{"type": "module"}');
for (const f of ['installer.js', 'p4board.js']) copyFileSync(join(web, f), join(dir, f));
const {texts, readManifest} = await import(pathToFileURL(join(dir, 'installer.js')).href);
const {BoardError, elfOf, installBoard, readBoardManifest} = await import(pathToFileURL(join(dir, 'p4board.js')).href);
rmSync(dir, {recursive: true});

let fails = 0;
const check = (ok, what, seen = '') => {
  console.log(`${ok ? 'ok   ' : 'FALLO'} ${what}${ok ? '' : ': ' + JSON.stringify(seen)}`);
  if (!ok) fails++;
};
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);

// --- la release: dos chips, con imagenes pequenas ---
const files = {};
function part(name, offset, size, seed) {
  const data = Uint8Array.from({length: size}, (_, k) => ((k * k) >> 3) + seed);
  data.set([...new TextEncoder().encode('\nP4RESET\n'), 0x1b, 0x1b, 0x0a], size >> 1);  // lo que hay que escapar
  files[name] = data;
  const sum = (h) => createHash(h).update(data).digest('hex');
  return {name, offset, size, sha256: sum('sha256'), md5: sum('md5')};
}
const variant = (chip, id, version, seed) => ({chip, version, parts: [
  part(`w-${id}-bootloader.bin`, 0x2000, 2000, seed), part(`w-${id}-partition-table.bin`, 0x8000, 3072, seed),
  part(`w-${id}-ota-data.bin`, 0xf000, 8192, seed), part(`w-${id}-firmware.bin`, 0x20000, 20000, seed)]});
const manifest = {variants: {c5: variant('ESP32-C5', 'c5', '0.7.1-pitscope.4', 3),
                             p4: variant('ESP32-P4', 'p4', '0.8.1', 9)}};
const release = readBoardManifest(manifest);
const kNew = elfOf(files['w-c5-firmware.bin']), kOld = '00000000000000aa';

// --- la placa ---
// Un puerto serie por el USB del P4. Cada reinicio del P4 lo desconecta
class Board {
  constructor({bridge = '0.8.1', ota = true, mute = false, cut = 0, revision = 302, chip = 'ESP32-P4'} = {}) {
    Object.assign(this, {bridge, ota, mute, cut, revision, chip, running: kOld, other: null, pending: false});
    this.log = [];
    this.stopped = false;  // el P4, en manos de esptool
    this.port = this.makePort();
    this.adapter = {getInfo: () => ({usbVendorId: 0x1a86, usbProductId: 0x55d3}), chip: 'ESP32-C5'};
  }

  makePort() {
    const board = this;
    return {
      chip: this.chip,
      getInfo: () => ({usbVendorId: 0x303a, usbProductId: 0x1001}),
      async open() {
        if (this.readable) throw new Error('already open');
        board.opened = (board.opened || 0) + 1;
        this.readable = new ReadableStream({start(c) { board.out = c; }});
        this.writable = new WritableStream({write(bytes) { board.host(bytes); }});
      },
      async close() {
        if (this.readable.locked || this.writable.locked) throw new Error('locked');
        this.readable = this.writable = null;
      },
    };
  }

  say(text) { this.out.enqueue(new TextEncoder().encode(text)); }

  host(bytes) {
    if (!this.bridge || this.stopped) return;
    for (const b of bytes) {
      if (this.ota_) this.otaByte(b);
      else if (b === 0x0a) { const l = this.line || ''; this.line = ''; this.command(l); }
      else this.line = (this.line || '') + String.fromCharCode(b);
    }
  }

  command(line) {
    const silent = (this.mute && this.running === kNew) || Date.now() < (this.c5At || 0);
    if (line === 'P4?') this.say(`P4 ${this.bridge} usb jtag caps P4JPEG P4RAW link_khz 40000\n`);
    else if (line === 'P4RESET') { this.say('OK\n'); this.restartC5(); }
    else if (line.startsWith('P4')) this.say('OK\n');
    else if (!line || line === 'STOP' || silent) return;
    else if (line === 'CAPS') this.say(`CAPS SPEC ${this.ota ? 'OTA ' : ''}VFMRAW\n`);
    else if (line === 'OTA?') this.say(`OTA ota_0 ${this.pending ? 'new' : 'kept'} elf ${this.running} room 1966080\n`);
    else if (line === 'OTA KEEP') { this.pending = false; this.say('OK\n'); }
    else if (line.startsWith('OTA ')) {
      this.ota_ = {size: +line.slice(4), got: [], esc: false};
      this.say('OTA ready\n');
    }
    else this.say('ERR command\n');
  }

  otaByte(b) {
    const o = this.ota_;
    if (o.got.length === o.size) {
      this.ota_ = null;
      if (b !== 0x0a) return this.say('ERR ota_data 0x3\n');
      this.image = Uint8Array.from(o.got);
      this.next = elfOf(this.image);
      return this.say('OTA done\n');
    }
    if (b === 0x0a) { this.ota_ = null; return this.say('ERR ota_data 0x2\n'); }
    if (b === 0x1b && !o.esc) { o.esc = true; return; }
    o.got.push(o.esc ? (b === 1 ? 0x0a : 0x1b) : b);
    o.esc = false;
    if (this.cut && o.got.length >= this.cut) { this.ota_ = null; this.cut = 0; return this.say('ERR ota_data 0x4\n'); }
    if (o.got.length % 1024 === 0 || o.got.length === o.size) this.say('+\n');
  }

  restartC5() {
    if (this.next) { this.back = this.running; this.running = this.next; this.next = null; this.pending = true; }
    else if (this.pending) { this.running = this.back; this.pending = false; }
  }

  // esptool-js, para un puerto de la placa
  loader(port) {
    const board = this, isP4 = port !== board.adapter, id = isP4 ? 'p4' : 'c5';
    return {
      async main() {
        if (isP4) board.stopped = true;
        else if (!board.stopped) throw new Error('the P4 is holding the reset of the C5');
        board.log.push('connect ' + id);
        this.chip = {CHIP_NAME: port.chip, getChipRevision: async () => board.revision};
      },
      async detectFlashSize() { return '4MB'; },
      flashSizeBytes: () => 4096,
      async readFlash(from, size) { return new Uint8Array(size); },
      async writeFlash({fileArray, calculateMD5Hash}) {
        for (const f of fileArray)
          if (calculateMD5Hash(f.data) !== createHash('md5').update(f.data).digest('hex')) throw new Error('MD5');
        board.log.push(`write ${id} ${fileArray.map((f) => f.address.toString(16)).join(' ')}`);
        if (isP4) board.bridge = '0.8.1';
        else { board.ota = true; board.running = kNew; }
      },
      async after() {},  // como el de verdad: solo suelta RTS, y sin haberlo activado no reinicia nada
      transport: {
        async setRTS(on) {  // RTS es el reinicio del chip: arranca al soltarlo
          const pulse = this.rts && !on;
          this.rts = on;
          if (!pulse) return;
          board.log.push('reset ' + id);
          if (!isP4) return;
          board.stopped = false;
          board.port = board.makePort();  // vuelve al USB como otro puerto
          board.c5At = Date.now() + 2500;  // el C5 tarda mas que el puente
        },
      },
    };
  }

  async install(adapter = null, more = {}) {
    const shown = new Set(), saved = [];
    const ui = {
      serial: {getPorts: async () => [this.adapter, this.port]},
      loader: (p) => this.loader(p), disconnect: async () => {}, fetchBytes: async (n) => files[n],
      status: (key, values) => { shown.add(key); for (const l of ['en', 'es']) texts(l)(key, values); },
      progress: () => {}, backup: false, save: (bytes, chip) => saved.push(chip), ...more};
    try { this.result = await installBoard(ui, release, this.first || (this.first = this.port), adapter); }
    catch (e) { this.result = e instanceof BoardError ? e.key : String(e); }
    return {result: this.result, saved, shown};
  }
}
const kWriteP4 = 'write p4 2000 8000 f000 20000', kWriteC5 = 'write c5 2000 8000 f000 20000';

// --- lo que hace con cada placa; a la vez, que casi todo son esperas ---
await Promise.all([
  (async () => {
    const b = new Board(), r = await b.install();
    check(r.result === 'done' && b.running === kNew && !b.pending,
          'puente al dia: el C5 se actualiza por el USB-C y se confirma', r);
    check(b.log.length === 0, 'puente al dia: el P4 no se graba', b.log);
    check(same([...b.image], [...files['w-c5-firmware.bin']]),
          'el firmware llega entero, con saltos de linea y escapes dentro');
    await b.install();
    b.image = null;
    const again = await b.install();
    check(again.result === 'done' && !b.image, 'con todo al dia no se vuelve a escribir nada', again);
  })(),
  (async () => {
    const b = new Board({bridge: '0.8.0'}), r = await b.install(null, {backup: true});
    check(r.result === 'done' && b.running === kNew && same(b.log, ['connect p4', kWriteP4, 'reset p4']),
          'puente viejo: primero el P4, que vuelve como otro puerto, y luego el C5', [r.result, b.log]);
    check(b.opened === 2, 'y el puerto no se cierra y se abre mientras se espera al C5', b.opened);
    check(same(r.saved, ['p4']), 'copia del P4 antes de grabarlo', r.saved);
  })(),
  ...[{bridge: null}, {bridge: '0.7.2', ota: false}].map(async (how) => {
    const b = new Board(how), r = await b.install();
    check(r.result === 'adapter' && same(b.log, ['connect p4', 'reset p4']),
          `C5 que no sabe actualizarse (puente ${how.bridge}): pide el adaptador sin escribir nada`, [r.result, b.log]);
    b.log = [];
    const a = await b.install(b.adapter, {backup: true});
    check(a.result === 'done' && same(a.saved, ['p4', 'c5']) &&
          same(b.log, ['connect p4', 'connect c5', kWriteP4, kWriteC5, 'reset c5', 'reset p4']),
          'con el adaptador: el P4, parado mientras se graba el C5', [a.result, b.log]);
  }),
  (async () => {
    const b = new Board({bridge: null});
    b.adapter.chip = 'ESP32-S3';
    const r = await b.install(b.adapter);
    check(r.result === 'otherChip' && same(b.log, ['connect p4', 'connect c5', 'reset p4']),
          'adaptador en otra placa: no se escribe ninguno de los dos', [r.result, b.log]);
  })(),
  (async () => {
    const b = new Board({bridge: null, revision: 103}), r = await b.install();
    check(r.result === 'oldP4' && !b.log.some((l) => l.startsWith('write')),
          'P4 anterior al v3.0: no se escribe', [r.result, b.log]);
    const c = new Board({bridge: null, chip: 'ESP32-C5'}), s = await c.install();
    check(s.result === 'otherChip', 'una placa con solo un C5: no es esta', s.result);
  })(),
  (async () => {
    const b = new Board({cut: 5000}), r = await b.install();
    check(r.result === 'c5Stopped' && b.running === kOld,
          'el C5 corta la actualizacion: conserva el firmware', r.result);
    const again = await b.install();
    check(again.result === 'done' && b.running === kNew, 'y al reintentarlo entra', again.result);
  })(),
  (async () => {
    const b = new Board({mute: true}), r = await b.install();
    check(r.result === 'c5Back' && b.running === kOld && !b.pending,
          'firmware que no contesta: vuelve el anterior', r.result);
  })(),
]);

// --- manifiestos y textos ---
const bad = (f) => { try { f(); return 'aceptado'; } catch (e) { return e.message; } };
check(bad(() => readBoardManifest({variants: {c5: manifest.variants.c5}})) === 'no ESP32-P4 variant',
      'manifiesto sin el P4: no vale');
check(bad(() => readManifest({variants: {esp32c5: manifest.variants.p4}})) === 'no ESP32-C5 variant',
      'manifiesto del C5 con otro chip: no vale');
for (const key of ['introP4', 'needAdapter', 'otherChip', 'oldP4', 'c5Stopped', 'c5Back', 'noBridge', 'doneP4'])
  check(texts('en')(key) !== texts('es')(key), 'texto en ingles y en espanol: ' + key);

console.log(fails ? `\n${fails} fallos` : '\nOK');
process.exit(fails ? 1 : 0);
