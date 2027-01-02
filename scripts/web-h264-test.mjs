// El decodificador H.264 de la web (src/h264_decoder_web.js) en un Chrome sin ventana, con campos que comprimio el
// ESP32-P4 (test/data): cada campo da su imagen sin esperar al siguiente, con sus colores, y uno roto lo dice.
//   node scripts/web-h264-test.mjs [campos.h264 ...]     (otros ficheros: cuantas imagenes salen y lo que tardan)
import {spawn} from 'node:child_process';
import {existsSync, mkdtempSync, readFileSync, rmSync} from 'node:fs';
import {createServer} from 'node:http';
import {tmpdir} from 'node:os';
import {basename, join} from 'node:path';
import {fileURLToPath} from 'node:url';

const ROOT = fileURLToPath(new URL('..', import.meta.url));
const CHROME = process.env.CHROME ?? ['/usr/bin/google-chrome', '/usr/bin/chromium',
  'C:/Program Files/Google/Chrome/Application/chrome.exe'].find(existsSync);
if (!CHROME) {
  console.error('Falta Chrome (CHROME=...)');
  process.exit(2);
}
const extra = process.argv.slice(2);
const files = {'decoder.js': join(ROOT, 'src/h264_decoder_web.js')};
for (const f of ['p4_bars.h264', 'p4_predicted.h264']) files[f] = join(ROOT, 'test/data', f);
for (const f of extra) files[basename(f)] = f;

// En la pagina. Un fichero .h264 son sus imagenes seguidas: cada una acaba en su NAL de imagen (tipo 1 o 5)
async function inPage(extraNames) {
  const W = 544, H = 240, out = [];
  const check = (ok, what, seen) => out.push({ok: !!ok, what, seen});
  const pictures = async (name) => {
    const b = new Uint8Array(await (await fetch(name)).arrayBuffer()), starts = [];
    for (let i = 0; i + 3 < b.length; i++)  // con 3 ceros o con 2
      if (!b[i] && !b[i + 1] && b[i + 2] === 1) starts.push({at: i && !b[i - 1] ? i - 1 : i, type: b[i + 3] & 31});
    const list = [];
    let from = 0;
    starts.forEach((s, k) => {
      if (![1, 5].includes(s.type)) return;
      const end = starts[k + 1]?.at ?? b.length;
      list.push(b.slice(from, end));
      from = end;
    });
    return list;
  };
  let nextId = 1;
  const opened = () => {
    const id = nextId++, wait = new Map();
    kpH264.open(id, W, H, (key, nv12) => { wait.get(key)?.(nv12); wait.delete(key); });
    return {
      id,
      // undefined: no ha llegado nada en 2 s
      decode: (key, bytes) => Promise.race([new Promise((r) => { wait.set(key, r); kpH264.decode(id, key, bytes); }),
                                            new Promise((r) => setTimeout(r, 2000))]),
    };
  };
  const yuv = (p, x, y) => [p[y * W + x], p[W * H + (y >> 1) * W + (x & ~1)], p[W * H + (y >> 1) * W + (x | 1)]];
  const near = (a, b) => a.every((v, k) => Math.abs(v - b[k]) <= 12);

  check(kpH264.supported(), 'el navegador tiene WebCodecs');
  const bars = await opened().decode(7, (await pictures('p4_bars.h264'))[0]);
  // blanco, amarillo, cian, verde, magenta, rojo, azul y negro al 75 %, con los niveles de 0 a 255 (video_bars del P4)
  const want = [[191, 128, 128], [169, 32, 143], [134, 160, 32], [112, 64, 48], [79, 192, 208], [57, 96, 223],
                [22, 223, 112], [0, 128, 128]];
  const seen = bars && want.map((_, k) => yuv(bars, 34 + 68 * k, 120));
  check(seen && seen.every((c, k) => near(c, want[k])), 'las barras de color del P4, con sus niveles', seen);

  const fields = await pictures('p4_predicted.h264'), d = opened();
  const got = [];
  for (let k = 0; k < fields.length; k++) got.push(await d.decode(k, fields[k]));  // sin darle el siguiente
  check(fields.length > 2 && got.every((p) => p && p.length === W * H * 1.5),
        'cada campo sale sin esperar al siguiente', got.map((p) => p && p.length));
  check(got.every((p) => p) && !near(yuv(got[0], 200, 100), yuv(got[1], 200, 100)), 'y cada uno es distinto');

  check(await opened().decode(0, fields[1]) === null, 'un campo predicho sin el entero de antes: no sale');
  const bad = opened(), junk = fields[0].slice();
  junk.fill(0xff, 40);
  await bad.decode(0, junk);
  check(await bad.decode(1, new Uint8Array(200).fill(120)) === null, 'un campo que no es H.264: lo dice');
  check(!!await bad.decode(2, fields[0]), 'y el siguiente entero vuelve a salir');
  const closed = opened();
  let late = false;
  closed.decode(0, fields[0]).then((p) => { late ||= !!p; });
  kpH264.close(closed.id);
  await new Promise((r) => setTimeout(r, 300));
  check(!late, 'cerrado: ya no avisa');

  for (const name of extraNames) {
    const list = await pictures(name), e = opened(), ms = [];
    let n = 0;
    for (let k = 0; k < list.length; k++) {
      const t = performance.now(), p = await e.decode(k, list[k]);
      ms.push(performance.now() - t);
      if (p) n++;
      else break;
    }
    ms.sort((a, b) => a - b);
    check(n === list.length, `${name}: ${n} de ${list.length} imagenes, ${ms[ms.length >> 1].toFixed(1)} ms cada una ` +
                             `(la mas lenta, ${ms.at(-1).toFixed(1)})`);
  }
  return out;
}

const page = `<!doctype html><script src="decoder.js"></script><script>
(${inPage})(${JSON.stringify(extra.map((f) => basename(f)))})
  .catch((e) => [{ok: false, what: 'la pagina', seen: String(e.stack)}])
  .then((r) => fetch('result', {method: 'POST', body: JSON.stringify(r)}));</script>`;
const profile = mkdtempSync(join(tmpdir(), 'web-h264-'));
let chrome;
const results = await new Promise((resolve) => {
  const server = createServer((req, res) => {
    const name = req.url.slice(1);
    if (req.method === 'POST') {
      let body = '';
      req.on('data', (d) => { body += d; }).on('end', () => { res.end(); server.close(); resolve(JSON.parse(body)); });
    } else if (!name) {
      res.setHeader('Content-Type', 'text/html').end(page);
    } else if (files[name]) {
      res.setHeader('Content-Type', name.endsWith('.js') ? 'text/javascript' : 'application/octet-stream');
      res.end(readFileSync(files[name]));
    } else {
      res.writeHead(404).end();
    }
  }).listen(0, '127.0.0.1', () => {  // localhost: WebCodecs pide un sitio seguro
    chrome = spawn(CHROME, ['--headless=new', `--user-data-dir=${profile}`, '--no-first-run',
      ...(process.env.CHROME_ARGS?.split(' ') ?? []), `http://127.0.0.1:${server.address().port}/`], {stdio: 'ignore'});
  });
  setTimeout(() => resolve([{ok: false, what: 'Chrome no contesta en 60 s'}]), 60000).unref();
});
const gone = new Promise((r) => chrome.on('exit', r));
chrome.kill();
await Promise.race([gone, new Promise((r) => setTimeout(r, 3000))]);
try {
  rmSync(profile, {recursive: true, force: true, maxRetries: 10, retryDelay: 200});
} catch (e) {}  // Windows lo suelta tarde
for (const r of results) {
  console.log(`${r.what.padEnd(70)} ${r.ok ? 'ok' : 'FALLO'}`);
  if (!r.ok && r.seen !== undefined) console.log('    visto:', JSON.stringify(r.seen));
}
process.exit(results.length && results.every((r) => r.ok) ? 0 : 1);
