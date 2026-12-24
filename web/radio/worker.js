// El Worker de la radio (radio_web.cpp). Deriva de web/app/public/worker.js de kepyur (GPL-2.0). Su hilo sirve las
// llamadas USB de libusb y las lecturas del flujo: nunca se bloquea.
//   pagina -> worker: {cmd: 'scan'}
//   worker -> pagina: {ready: true}, {fatal: texto}, {event: {ev: 'reply' | 'status', ...}}, {log: texto}
// Con ?sim=URL (una grabacion .cs16), el receptor simulado en lugar del adaptador. Con ?alt, la radio compilada con el
// otro wifi-sdr (scripts/build-web-radio.sh, ALT_KEPYUR), que trae su propio lector.
import {isAdapter} from './adapters.js';
import {bulkReader} from './bulkin.js';

const params = new URL(self.location.href).searchParams;
const sim = params.get('sim');
const alt = params.has('alt') && !sim;
const log = (text) => self.postMessage({log: text});
let mod = null;
const queue = [];

function run(text) {
  const p = mod.stringToNewUTF8(text);
  mod._radio_cmd(p);
  mod._free(p);
}
self.onmessage = ({data}) => (mod ? run(data.cmd) : queue.push(data.cmd));

const opened = async () => (await navigator.usb.getDevices()).find((d) => d.opened && isAdapter(d));

try {
  const {default: createRadio} =
    await import(sim ? './fpv-radio-sim.js' : alt ? './alt/fpv-radio.js' : './fpv-radio.js');
  let bulk;
  if (alt) {
    bulk = (await import('./alt/wsdr_bulkin.js')).wsdrBulkIn(() => mod, log);
  } else {
    const {start, stop} = bulkReader(() => mod, opened, log);
    bulk = {wsdrBulkStart: start, wsdrBulkStop: stop};
  }
  const m = await createRadio({
    ...bulk, print: log, printErr: log,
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
