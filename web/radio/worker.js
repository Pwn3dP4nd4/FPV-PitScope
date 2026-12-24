// El Worker de la radio (radio_web.cpp). Deriva de web/app/public/worker.js de kepyur (GPL-2.0). Su hilo sirve las
// llamadas USB de libusb y las lecturas del flujo: nunca se bloquea.
//   pagina -> worker: {cmd: 'scan'}
//   worker -> pagina: {ready: true}, {fatal: texto}, {event: {ev: 'reply' | 'status', ...}}, {log: texto}
// Con ?sim=URL (una grabacion .cs16), el receptor simulado en lugar del adaptador.
import {isAdapter} from './adapters.js';

const sim = new URL(self.location.href).searchParams.get('sim');
const log = (text) => self.postMessage({log: text});
let mod = null;
const queue = [];

function run(text) {
  const p = mod.stringToNewUTF8(text);
  mod._radio_cmd(p);
  mod._free(p);
}
self.onmessage = ({data}) => (mod ? run(data.cmd) : queue.push(data.cmd));

// Las lecturas del flujo (el contrato, en wifi-sdr src/bulkin_js.h): siempre `depth` transferIn() en el extremo 4;
// cada una que acaba va al hueco siguiente del anillo, se marca y se pide otra
const bulk = {run: 0, inflight: 0};
const opened = async () => (await navigator.usb.getDevices()).find((d) => d.opened && isAdapter(d));

async function wsdrBulkStart(ctl, done, len, status, buf, ring, depth, slot) {
  const run = ++bulk.run;
  const i32 = mod.HEAP32, u8 = mod.HEAPU8;
  let n = 0;
  const put = (bytes, st) => {
    const k = n++ % ring;
    if (bytes) u8.set(bytes, buf + k * slot);
    i32[(len >> 2) + k] = bytes ? bytes.length : 0;
    i32[(status >> 2) + k] = st;
    Atomics.store(i32, (done >> 2) + k, 1);
    Atomics.notify(i32, (done >> 2) + k);
  };
  const dev = await opened();
  if (run !== bulk.run) return;
  if (!dev) return put(null, 1);
  const submit = () => {
    bulk.inflight++;
    dev.transferIn(4, slot).then((r) => {
      bulk.inflight--;
      if (run !== bulk.run) return;
      put(new Uint8Array(r.data.buffer, r.data.byteOffset, r.data.byteLength), r.status === 'ok' ? 0 : 1);
      submit();
    }, (e) => {
      bulk.inflight--;
      if (run !== bulk.run) return;
      log(`bulk-IN: ${e}`);
      put(null, 1);
    });
  };
  for (let i = 0; i < depth; i++) submit();
}

async function wsdrBulkStop(ctl) {
  const run = ++bulk.run;  // lo que acabe de la vez anterior ya no cuenta
  const dev = await opened();
  if (dev && bulk.inflight > 0) {
    try {  // WebUSB no cancela una lectura; soltar la interfaz las corta todas
      await dev.releaseInterface(0);
      await dev.claimInterface(0);
    } catch (e) {
      log(`bulk-IN abort: ${e}`);
    }
  }
  const t0 = performance.now();
  while (bulk.inflight > 0 && performance.now() - t0 < 800) await new Promise((r) => setTimeout(r, 1));
  if (run !== bulk.run) return;
  Atomics.store(mod.HEAP32, ctl >> 2, 1);
  Atomics.notify(mod.HEAP32, ctl >> 2);
}

try {
  const {default: createRadio} = await import(sim ? './fpv-radio-sim.js' : './fpv-radio.js');
  const m = await createRadio({
    wsdrBulkStart, wsdrBulkStop, print: log, printErr: log,
    onEvent: (json) => self.postMessage({event: JSON.parse(json)}),
    preRun: [(M) => { if (sim) M.ENV.KP_SIM_FILE = '/sim.cs16'; }],
  });
  if (sim) {
    const r = await fetch(sim);
    if (!r.ok) throw new Error(`${sim}: ${r.status}`);
    m.FS.writeFile('/sim.cs16', new Uint8Array(await r.arrayBuffer()));
  }
  m._radio_init();
  mod = m;
  self.postMessage({ready: true});
  for (const c of queue.splice(0)) run(c);
} catch (e) {
  self.postMessage({fatal: String(e?.message ?? e)});
}
