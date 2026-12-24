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
const FAULTS = /^stream: (stray|bank)|chip skipped|^stream fault|stream restarted/;  // un flujo que no llega repite cientos de estas
const kFaultsKept = 5;  // de cada orden
const kDiagKept = 10;  // lineas "diag:" (cmake/kepyur_patches.cmake), de cada orden
let faults = 0;
let diags = 0;
function log(text) {
  if (/^devourer \[I\]/.test(text)) return;  // el arranque del chip: cientos de lineas que tapan lo demas
  if (text.startsWith('> ')) faults = diags = 0;
  if (text.startsWith('diag:') && ++diags > kDiagKept) return;
  if (FAULTS.test(text) && ++faults > kFaultsKept) return;
  lines.push(text);
  $('log').textContent = lines.slice(-200).join('\n');
}

let worker;
let running = false;  // el wifi-sdr del worker en marcha: false el de la app, true el otro (?alt)
let onReady;
function startWorker(alt) {
  worker?.terminate();
  waiting.splice(0);
  last = {};
  running = alt;
  log(`== wifi-sdr ${alt ? 'alt' : 'app'}`);
  const query = new URLSearchParams(location.search);
  if (alt) query.set('alt', '1');
  worker = new Worker(`worker.js?${query}`, {type: 'module'});
  worker.onmessage = onMessage;
  worker.onerror = (e) => say(`The radio could not start: ${e.message}`);
  return new Promise((resolve) => { onReady = resolve; });
}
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
  if (data.fatal) {
    say(`The radio could not start: ${data.fatal}`);
    log(`fatal: ${data.fatal}`);
  }
  if (data.ready) {
    say(sim ? 'Simulated receiver: press Connect' : 'Press Connect and choose the adapter');
    onReady();
  }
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

async function video(mhz, when) {
  say(`Video on ${mhz} MHz, ${when}: 8 s…`);
  await command('watchrate 2');
  const r0 = last.restarts ?? 0;
  await command(`watch ${mhz} 0`);
  await sleep(8000);
  const v = last.video ?? {};
  report(`video on ${mhz} at 20 MS/s, ${when}: ${v.locked ? 'locked' : 'not locked'}, ${v.std || '?'}, ` +
    `${v.fps?.toFixed(0) ?? 0} fps, SNR ${last.snr_db?.toFixed(0) ?? '?'} dB, ${last.restarts - r0} restarts`);
  await command('idle');
}

async function analyzer(mhz) {
  say('Analyzer: 15 s…');
  const r0 = last.restarts ?? 0;
  await command('survey 5470 5950');
  await sleep(15000);
  const list = (last.pilots ?? []).map((p) => `${p.name || '?'} ${p.mhz.toFixed(1)}`).join(', ');
  report(`analyzer, 15 s: ${last.sweeps ?? 0} sweeps, ${last.restarts - r0} restarts, pilots: ${list || 'none'}`);
  report(`spectrum, dB over the noise: ${await command(`peaks ${mhz}`)}`);
  await command('idle');
}

// El video antes y despues del analizador (con el adaptador, 2026-12-24, despues no se enganchaba: por si es lo que el
// analizador deja puesto), y todo con cada wifi-sdr: con el de la web de kepyur ese VTX si se ve
async function fullTest() {
  results.splice(0);
  const mhz = Number($('vtx').value);
  report(navigator.userAgent);
  for (const alt of [false, true]) {
    say('Starting the chip (~5 s)…');
    if (alt !== running) {
      await command('close');
      await startWorker(alt);
    }
    if (!last.open) await command('open');
    report(`\n== wifi-sdr ${alt ? 'of the kepyur page' : 'of this app'}`);
    await video(mhz, 'first');
    await analyzer(mhz);
    await video(mhz, 'after the analyzer');
  }
  report('\ndone: press Copy report');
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
else startWorker(false);
