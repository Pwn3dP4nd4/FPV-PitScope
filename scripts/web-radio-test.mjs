// La pagina de pruebas de la radio (web/radio) en un Chrome sin ventana, con el receptor simulado: conecta, escanea y
// tiene que salir el piloto de la grabacion, visto en vivo. Comprueba lo que Node no: worker, hilos y pagina aislada.
//   node scripts/web-radio-test.mjs GRABACION.cs16     (FM en R4: digital_scan_test.js --write fm.cs16 fm 5769 20)
import {spawn} from 'node:child_process';
import {copyFileSync, existsSync, mkdtempSync, readFileSync, rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {fileURLToPath} from 'node:url';

const ROOT = fileURLToPath(new URL('..', import.meta.url));
const SITE = join(ROOT, 'build', 'web-radio', 'site');
const PORT = 8768;
const CHROME = process.env.CHROME ?? ['/usr/bin/google-chrome', '/usr/bin/chromium',
  'C:/Program Files/Google/Chrome/Application/chrome.exe'].find(existsSync);
const recording = process.argv[2];
if (!recording || !CHROME) {
  console.error(recording ? 'Falta Chrome (CHROME=...)' : 'uso: node scripts/web-radio-test.mjs GRABACION.cs16');
  process.exit(2);
}
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

const profile = mkdtempSync(join(tmpdir(), 'web-radio-'));
copyFileSync(recording, join(SITE, 'sim.cs16'));
const server = spawn(process.execPath, [join(ROOT, 'third_party/kepyur/web/serve.mjs'), PORT, SITE], {stdio: 'ignore'});
const chrome = spawn(CHROME, ['--headless=new', '--remote-debugging-port=0', `--user-data-dir=${profile}`,
  '--no-first-run', ...(process.env.CHROME_ARGS?.split(' ') ?? []), 'about:blank'], {stdio: 'ignore'});

// Chrome escribe en su perfil el puerto que ha elegido
async function debugPort() {
  for (let i = 0; i < 150; i++, await sleep(100)) {
    const f = join(profile, 'DevToolsActivePort');
    if (existsSync(f)) return readFileSync(f, 'utf8').split('\n')[0];
  }
  throw new Error('Chrome no arranca');
}

async function openPage(url) {
  const page = await (await fetch(`http://127.0.0.1:${await debugPort()}/json/new?${url}`, {method: 'PUT'})).json();
  const ws = new WebSocket(page.webSocketDebuggerUrl);
  await new Promise((resolve, reject) => { ws.onopen = resolve; ws.onerror = reject; });
  let id = 0;
  return (expression) => new Promise((resolve) => {
    const n = ++id;
    const on = ({data}) => {
      const m = JSON.parse(data);
      if (m.id !== n) return;
      ws.removeEventListener('message', on);
      resolve(m.result?.result?.value);
    };
    ws.addEventListener('message', on);
    ws.send(JSON.stringify({id: n, method: 'Runtime.evaluate', params: {expression, returnByValue: true}}));
  });
}

let failed = false;
async function until(evaluate, what, expression, seconds) {
  const t0 = Date.now();
  while (Date.now() - t0 < seconds * 1000) {
    if (await evaluate(expression)) return console.log(`ok     ${what} (${((Date.now() - t0) / 1000).toFixed(1)} s)`);
    await sleep(200);
  }
  failed = true;
  console.log(`FALLO  ${what}\n${await evaluate('document.body.innerText')}`);
}

try {
  const page = await openPage(`http://localhost:${PORT}/index.html?sim=sim.cs16`);
  const state = `document.getElementById('state').textContent`;
  await until(page, 'la radio arranca', `${state}.includes('press Connect')`, 30);
  await page(`document.getElementById('connect').click()`);
  await until(page, 'el receptor simulado se abre', `!document.getElementById('scan').disabled`, 20);
  await page(`document.getElementById('scan').click()`);
  await until(page, 'el escaneo encuentra R4 en 5769',
    `/^R4\\t576[89]\\.\\d\\t.*NTSC$/m.test(document.getElementById('pilots').innerText)`, 40);
  await until(page, 'y se queda viendolo, enganchado', `/^Watching 576[89].*video locked/.test(${state})`, 20);
  await page(`document.getElementById('vtx').value = 5769; document.getElementById('all').click()`);
  const report = `document.getElementById('report').textContent`;
  await until(page, 'la prueba completa acaba', `/^(done|stopped)/m.test(${report})`, 120);
  await until(page, 'el analizador da vueltas y ve R4', `/analyzer.* [1-9]\\d* sweeps.*R4 576[89]/.test(${report})`, 1);
  await until(page, 'el espectro tiene su pico en R4', `/^spectrum.*strongest 57(6[4-9]|7[0-4])/m.test(${report})`, 1);
  // antes y despues del analizador, con los dos wifi-sdr (aqui, el mismo simulado: se prueba el cambio)
  await until(page, 'el video se engancha a 20 MS/s las cuatro veces',
    `(${report}.match(/^video on 5769.*: locked, NTSC/gm) ?? []).length === 4`, 1);
  console.log(await page(report));
} catch (e) {
  failed = true;
  console.log(`FALLO  ${e.message}`);
} finally {
  const gone = new Promise((r) => chrome.once('exit', r));
  chrome.kill();
  server.kill();
  await Promise.race([gone, sleep(5000)]);
  rmSync(join(SITE, 'sim.cs16'), {force: true});
  rmSync(profile, {recursive: true, force: true, maxRetries: 10, retryDelay: 200});
}
process.exit(failed ? 1 : 0);
