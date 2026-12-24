// La pagina de pruebas (index.html): conecta el adaptador, escanea y mide el USB
import {ADAPTERS, isAdapter} from './adapters.js';

const $ = (id) => document.getElementById(id);
const sim = new URLSearchParams(location.search).get('sim');
const say = (text) => { $('state').textContent = text; };
const waiting = [];  // las ordenes se contestan de una en una y en orden

const enable = (on) => { for (const id of ['scan', 'test20', 'test40']) $(id).disabled = !on; };
const lines = [];
function log(text) {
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
  if (!st.open) return;
  logOnce('usb test', st.test?.done ? JSON.stringify(st.test) : '');
  logOnce('stream fault', st.last_fault);
  logOnce('pilots', (st.pilots ?? []).map((p) => `${p.name || '?'} ${p.mhz.toFixed(1)}`).join(', '));
  const what = st.mode === 'scan' ? `Scanning: step ${st.scan_step} of ${st.scan_steps}`
    : st.mode === 'watch' ? `Watching ${(st.watch_hz / 1e6).toFixed(1)} MHz${st.video?.locked ? ', video locked' : ''}`
    : st.mode === 'test' ? 'Testing the USB link' : 'Ready';
  say(st.rx_error ? `${what} (${st.rx_error})` : what);
  if (st.test) $('usb').textContent = JSON.stringify(st.test);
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
  $('usb').textContent = usb;
  enable(true);
}

$('connect').onclick = async () => {
  $('connect').disabled = true;
  try {
    await connect();
  } catch (e) {
    say(`Could not connect: ${e.message}`);
  }
  $('connect').disabled = false;
};
const send = (cmd) => () => command(cmd).catch((e) => say(`${cmd}: ${e.message}`));
$('scan').onclick = send('scan');
$('test20').onclick = send('test 2 20');
$('test40').onclick = send('test 1 20');

if (!sim && !navigator.usb) say('This browser has no WebUSB: use Chrome or Edge');
else if (!crossOriginIsolated) say('The page is not cross-origin isolated (COOP/COEP): serve it with the script');
else {
  worker = new Worker(`worker.js${location.search}`, {type: 'module'});
  worker.onmessage = onMessage;
  worker.onerror = (e) => say(`The radio could not start: ${e.message}`);
}
