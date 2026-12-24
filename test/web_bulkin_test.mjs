// Las lecturas USB de la radio en el navegador (web/radio/bulkin.js) con un adaptador falso que hace lo que Chrome en
// Windows: confirma lecturas fuera de orden y no las corta al soltar la interfaz.
//   node test/web_bulkin_test.mjs   (Node 22 o mas)
import {bulkReader} from '../web/radio/bulkin.js';

let failed = false;
function check(what, ok, seen) {
  failed ||= !ok;
  console.log(`${what.padEnd(76)} ${ok ? 'ok' : `FALLO (${seen})`}`);
}
const tick = () => new Promise((r) => setTimeout(r, 0));

const RING = 8, DEPTH = 4, SLOT = 16;
const CTL = 0, DONE = 16, LEN = 64, STATUS = 128, BUF = 256;

// Cada paquete lleva un numero; va a la lectura pedida mas antigua, como en el extremo de verdad
class FakeAdapter {
  constructor(aborts) { this.aborts = aborts; this.reads = []; this.settled = []; }
  transferIn(ep, bytes) {
    return new Promise((resolve, reject) => this.reads.push({resolve, reject, bytes}));
  }
  arrive(value) {
    const r = this.reads.shift();
    this.settled.push(() => r.resolve({status: 'ok', data: new DataView(new Uint8Array([value]).buffer)}));
  }
  // las confirma en ese orden (posiciones de lo que ha llegado)
  async settle(order = this.settled.map((_, i) => i)) {
    const s = this.settled;
    this.settled = [];
    for (const i of order) { s[i](); await tick(); }
  }
  async releaseInterface() {
    if (this.aborts) for (const r of this.reads.splice(0)) r.reject(new Error('AbortError'));
  }
  async claimInterface() {}
}

function setup(aborts) {
  const buffer = new SharedArrayBuffer(1024);
  const mod = {HEAP32: new Int32Array(buffer), HEAPU8: new Uint8Array(buffer)};
  const dev = new FakeAdapter(aborts);
  const logs = [];
  const reader = bulkReader(() => mod, async () => dev, (t) => logs.push(t));
  let head = 0;
  return {
    dev, logs, mod,
    async start() {
      mod.HEAP32.fill(0);
      head = 0;
      reader.start(CTL, DONE, LEN, STATUS, BUF, RING, DEPTH, SLOT);
      await tick();
    },
    async stop() {
      mod.HEAP32[CTL >> 2] = 0;
      await reader.stop(CTL);
      return mod.HEAP32[CTL >> 2] === 1;
    },
    // lo que lee el hilo del flujo: los paquetes listos, en el orden del anillo; -1: un error
    received() {
      const out = [];
      for (; mod.HEAP32[(DONE >> 2) + head % RING]; head++) {
        const k = head % RING;
        out.push(mod.HEAP32[(STATUS >> 2) + k] ? -1 : mod.HEAPU8[BUF + k * SLOT]);
        mod.HEAP32[(DONE >> 2) + k] = 0;
      }
      return String(out);
    },
  };
}

{
  const t = setup(true);
  await t.start();
  check('al empezar pide todas las lecturas', t.dev.reads.length === DEPTH, t.dev.reads.length);
  for (const v of [1, 2, 3]) t.dev.arrive(v);
  await t.dev.settle([1, 2, 0]);
  const got = t.received();
  check('confirmadas fuera de orden, llegan en el orden del adaptador', got === '1,2,3', got);
  check('y vuelve a haber las mismas en espera', t.dev.reads.length === DEPTH, t.dev.reads.length);
  for (const v of [4, 5, 6, 7]) t.dev.arrive(v);
  await t.dev.settle([3, 0, 1, 2]);
  for (const v of [8, 9, 10]) t.dev.arrive(v);
  await t.dev.settle();
  const more = t.received();
  check('el anillo da la vuelta', more === '4,5,6,7,8,9,10', more);
}
{
  const t = setup(true);
  await t.start();
  check('parar: se corta y se avisa', await t.stop() && t.dev.reads.length === 0, t.dev.reads.length);
  await t.start();
  t.dev.arrive(1);
  await t.dev.settle();
  const got = t.received();
  check('al empezar otra vez, solo lo nuevo', got === '1' && t.dev.reads.length === DEPTH, got);
}
{
  const t = setup(false);
  await t.start();
  check('parar cuando no se pueden cortar: avisa igual', await t.stop(), 'sin aviso');
  t.dev.arrive(90);  // de la vez anterior, mientras esta parado
  await t.dev.settle();
  await t.start();
  check('las que quedaban en espera sirven: no se piden de mas', t.dev.reads.length === DEPTH, t.dev.reads.length);
  for (const v of [1, 2, 3, 4]) t.dev.arrive(v);
  await t.dev.settle([1, 0, 2, 3]);
  const got = t.received();
  check('y los primeros paquetes no se pierden', got === '1,2,3,4', got);
}
{
  const t = setup(true);
  await t.start();
  t.dev.reads.shift().reject(new Error('disconnected'));
  await tick();
  const got = t.received();
  check('una lectura que falla llega como error', got === '-1' && t.logs.length === 1, `${got} / ${t.logs}`);
}
process.exit(failed ? 1 : 0);
