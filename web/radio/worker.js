// El Worker de la radio (radio_web.cpp). Deriva de web/app/public/worker.js de kepyur (GPL-2.0). Su hilo sirve las
// llamadas USB de libusb y las lecturas del flujo: nunca se bloquea.
//   pagina -> worker: {cmd: 'scan'}, {taken: true} (ya tiene la ultima imagen de video: puede venir otra)
//   worker -> pagina: {ready: true}, {fatal: texto}, {event: JSON}, {picture: {...}} (radio_web.cpp), {log: texto}
// Con ?sim=URL (una grabacion .cs16), el receptor simulado en lugar del adaptador.
import {ADAPTERS} from './adapters.js';
import {ADAPTERS as READ_FROM, wsdrBulkIn} from './wsdr_bulkin.js';  // de wifi-sdr (web/site)

const params = new URL(self.location.href).searchParams;
const sim = params.get('sim');
const log = (text) => self.postMessage({log: text});
let mod = null;
const queue = [];

function run(text) {
  const p = mod.stringToNewUTF8(text);
  mod._radio_cmd(p);
  mod._free(p);
}
self.onmessage = ({data}) => {
  if (data.taken) mod._radio_frame_taken();
  else if (mod) run(data.cmd);
  else queue.push(data.cmd);
};

// el lector solo lee de los que conoce, y le falta el Linksys
for (const {vendorId: v, productId: p} of ADAPTERS)
  if (!READ_FROM.some((a) => a[0] === v && a[1] === p)) READ_FROM.push([v, p]);

try {
  const {default: createRadio} = await import(sim ? './fpv-radio-sim.js' : './fpv-radio.js');
  const m = await createRadio({
    ...wsdrBulkIn(() => mod, log), print: log, printErr: log,
    onEvent: (json) => self.postMessage({event: json}),
    onPicture: (picture) => self.postMessage({picture}, [picture.pixels.buffer]),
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
