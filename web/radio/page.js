// La pagina de pruebas (index.html): conecta el adaptador, escanea y mide el USB
import {ADAPTERS, isAdapter} from './adapters.js';

const $ = (id) => document.getElementById(id);
const sim = new URLSearchParams(location.search).get('sim');
const say = (text) => { $('state').textContent = text; };
const waiting = [];  // las ordenes se contestan de una en una y en orden

const enable = (on) => { for (const id of ['scan', 'all']) $(id).disabled = !on; };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
let last = {};  // el ultimo estado de la radio
const lines = [];
const FAULTS = /^stream: stray|^stream fault|stream restarted/;  // un flujo que no llega repite cientos de estas
const kFaultsKept = 5;  // de cada orden
let faults = 0;
function log(text) {
  if (/^devourer \[I\]/.test(text)) return;  // el arranque del chip: cientos de lineas que tapan lo demas
  if (text.startsWith('> ')) faults = 0;
  if (FAULTS.test(text) && ++faults > kFaultsKept) return;
  lines.push(text);
  $('log').textContent = lines.slice(-200).join('\n');
}

let worker;
function command(cmd) {
  log(`> ${cmd}`);
  worker.postMessage({cmd});
  return new Promise((resolve, reject) => waiting.push({resolve, reject}));
}

// al registro, una vez: cada prueba del USB acabada, cada fallo del flujo y los pilotos al cambiar (para copiarlo)
const logged = {};
function logOnce(what, text) {
  if (text && logged[what] !== text) log(`${what}: ${text}`);
  logged[what] = text;
}

function showStatus(st) {
  last = st;
  if (!st.open) return;
  logOnce('usb test', st.test?.done ? JSON.stringify(st.test) : '');
  logOnce('stream fault', st.last_fault);
  logOnce('pilots', (st.pilots ?? []).map((p) => `${p.name || '?'} ${p.mhz.toFixed(1)}`).join(', '));
  const what = st.mode === 'scan' ? `Scanning: step ${st.scan_step} of ${st.scan_steps}`
    : st.mode === 'watch' ? `Watching ${(st.watch_hz / 1e6).toFixed(1)} MHz${st.video?.locked ? ', video locked' : ''}`
    : st.mode === 'test' ? 'Testing the USB link' : 'Ready';
  say(st.rx_error ? `${what} (${st.rx_error})` : what);
  $('pilots').replaceChildren(...(st.pilots ?? []).map((p) => {
    const tr = document.createElement('tr');
    for (const v of [p.name || '?', p.mhz.toFixed(1), `${p.snr.toFixed(0)} dB`, p.digital || p.std || 'analog'])
      tr.insertCell().textContent = v;
    return tr;
  }));
}

function onMessage({data}) {
  if (data.log) log(data.log);
  if (data.fatal) say(`The radio could not start: ${data.fatal}`);
  if (data.ready) say(sim ? 'Simulated receiver: press Connect' : 'Press Connect and choose the adapter');
  if (data.event?.ev === 'status') showStatus(data.event.st);
  if (data.event?.ev === 'reply') {
    log(`< ${data.event.cmd}: ${data.event.text}`);
    const w = waiting.shift();
    if (data.event.ok) w.resolve(data.event.text);
    else w.reject(new Error(data.event.text));
  }
}

const paired = async () => (await navigator.usb.getDevices()).some(isAdapter);

// Tras pasar a USB 3 el adaptador se desconecta y vuelve. Si el navegador lo toma por otro, hay que elegirlo otra vez
function adapterBack(ms) {
  return new Promise((resolve) => {
    const end = (ok) => { clearTimeout(timer); navigator.usb.removeEventListener('connect', on); resolve(ok); };
    const on = (e) => { if (isAdapter(e.device)) end(true); };
    const timer = setTimeout(() => end(false), ms);
    navigator.usb.addEventListener('connect', on);
  });
}

async function connect() {
  if (!sim) {
    if (!(await paired())) await navigator.usb.requestDevice({filters: ADAPTERS});
    say('Switching the adapter to USB 3…');
    const back = adapterBack(8000);
    if ((await command('usb3')) === 'requested' && !(await back && await paired()))
      return say('The adapter came back as a new device: press Connect and choose it again');
  }
  say('Starting the chip (~5 s)…');
  const usb = await command('open');
  report(`adapter: ${usb}`);
  enable(true);
}

const results = [];
function report(text) {
  results.push(text);
  $('report').textContent = results.join('\n');
}

async function until(done, seconds) {
  const end = performance.now() + seconds * 1000;
  while (!done() && performance.now() < end) await sleep(100);
  return done();
}

async function usbTest(name, rate, seconds) {
  say(`USB test at ${name}: ${seconds} s…`);
  const before = JSON.stringify(last.test);
  await command(`test ${rate} ${seconds}`);
  const ended = await until(() => last.test?.done && JSON.stringify(last.test) !== before, seconds + 15);
  if (!ended) return report(`USB ${name}: no result (${last.last_fault || 'no data came'})`);
  const t = last.test;
  const share = (100 * t.banks / t.expected).toFixed(1);
  // t.restarts cuenta desde que se abrio el adaptador; los de la prueba, uno menos que sus tramos
  report(`USB ${name}: ${share} % of the data, ${t.stream_runs - 1} restarts, ${t.seq_gaps} gaps`);
}

// Si el USB lleva el flujo a 20 MS/s, si el analizador da vueltas y si el video de un VTX se engancha a 20. A 40 no se
// prueba: medido en Chrome en Windows (2026-12-24), cada banco tarda ~245 us en salir y hay uno cada 205
async function fullTest() {
  results.splice(1);  // queda la linea del adaptador
  const mhz = Number($('vtx').value);
  report(navigator.userAgent);
  await usbTest('20 MS/s', 2, 20);
  let r0 = last.restarts;
  await command('survey 5470 5950');
  await sleep(20000);
  const list = (last.pilots ?? []).map((p) => `${p.name || '?'} ${p.mhz.toFixed(1)}`).join(', ');
  report(`analyzer, 20 s: ${last.sweeps ?? 0} sweeps, ${last.restarts - r0} restarts, pilots: ${list || 'none'}`);
  report(`spectrum, dB over the noise: ${await command(`peaks ${mhz}`)}`);
  await command('watchrate 2');
  r0 = last.restarts;
  await command(`watch ${mhz} 0`);
  await sleep(12000);
  const v = last.video ?? {};
  report(`video on ${mhz} at 20 MS/s: ${v.locked ? 'locked' : 'not locked'}, ${v.std || '?'}, ` +
    `${v.fps?.toFixed(0) ?? 0} fps, SNR ${last.snr_db?.toFixed(0) ?? '?'} dB, ${last.restarts - r0} restarts`);
  await command('idle');
  await command('watchrate 1');
  report('done: press Copy report');
}

$('all').onclick = async () => {
  enable(false);
  $('copy').disabled = true;
  try {
    await fullTest();
  } catch (e) {
    report(`stopped: ${e.message}`);
  }
  $('copy').disabled = false;  // solo entero: a medias se copio una vez sin el analizador ni el video
  enable(true);
};
$('copy').onclick = () => navigator.clipboard.writeText(`${results.join('\n')}\n\n${lines.join('\n')}`);
$('connect').onclick = async () => {
  $('connect').disabled = true;
  try {
    await connect();
  } catch (e) {
    say(`Could not connect: ${e.message}`);
  }
  $('connect').disabled = false;
};
$('scan').onclick = () => command('scan').catch((e) => say(`scan: ${e.message}`));

if (!sim && !navigator.usb) say('This browser has no WebUSB: use Chrome or Edge');
else if (!crossOriginIsolated) say('The page is not cross-origin isolated (COOP/COEP): serve it with the script');
else {
  worker = new Worker(`worker.js${location.search}`, {type: 'module'});
  worker.onmessage = onMessage;
  worker.onerror = (e) => say(`The radio could not start: ${e.message}`);
}
