#!/usr/bin/env python3
# La version web sin red y al actualizarse (lo que hace web/sw.js), en un Chromium headless con un perfil temporal:
#   1. con red, el service worker guarda todos los ficheros y la app arranca, y pide que no se borren;
#   2. con el servidor parado, al recargar la app sale de la cache;
#   3. una version nueva se instala al lado y espera mientras la vieja tiene ventana; al cerrarla, la nueva toma el
#      mando y la cache vieja se borra;
#   4. con una version nueva esperando, la pagina avisa (como Betaflight; en carrera, al acabar) y su boton la pone ya:
#      se recarga con ella;
#   5. con una placa (falsa) abierta, la pantalla se mantiene encendida (tambien al volver a la pagina), y al
#      cerrarla se suelta; al enchufarla otra vez, la app la abre sola. Por WebUSB, lo que no se puede escribir queda
#      en el log;
#   6. un navegador sin Web Serial ni WebUSB lo dice y no carga la app;
#   7. en espanol, los textos de la pagina y el progreso de la carga (MB), y el error si no llega el .wasm.
#   8. lo que guarda la app: en Android se comparte; en un ordenador, o si compartir falla, se descarga.
#   9. con una placa ESP32-C5 simulada, la app la abre, mide (Start) y ve el piloto.
#      Con un ESP32-P4 delante, Detallada llega en H.264: la descomprime el navegador y se ve.
#  10. el manifiesto: capturas para instalarla y el acceso directo al instalador del firmware.
#  11. el adaptador, en la primera visita (sin aislar): al elegirlo, la pagina se recarga una vez, aislada, y lo abre.
#  12. con SIM=grabacion.cs16 (FM en R4), la app con el receptor simulado: lo abre, mide y evita el piloto.
#   scripts/web-offline-test.py [dist/web]
# Antes: scripts/build-wasm.sh, scripts/build-web-radio.sh y scripts/package-web.sh.
# Con SHOTS=carpeta, guarda alli las capturas del manifiesto (narrow.png y wide.png; van en web/screenshots).
# El navegador: CHROME (por defecto, google-chrome o chromium), con CHROME_ARGS de mas (la CI: --no-sandbox, que en
# Ubuntu 24.04 el sandbox de Chrome no arranca). Habla con el por CDP con un websocket minimo de la biblioteca
# estandar, para no instalar nada.
import base64, json, os, re, shutil, socket, struct, subprocess, sys, tempfile, time, urllib.request

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIST = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'dist', 'web')
# Antes Chrome: el Chromium de la CI no trae H.264, y sim_p4 lo necesita
CHROME = os.environ.get('CHROME') or shutil.which('google-chrome') or shutil.which('chromium')
PORT, DBG = 8767, 9333
SIM = os.environ.get('SIM')
SHOTS = os.environ.get('SHOTS')  # una carpeta: guarda ahi las capturas del manifiesto (sim_board)
failed = False


def check(ok, what, seen=None):
    global failed
    failed |= not ok
    print(f'{what:<70}{"ok" if ok else "FALLO"}')
    if not ok and seen is not None:
        print(f'    visto: {seen}')  # que se veia al fallar


class WS:
    def __init__(self, url):
        host, rest = url[len('ws://'):].split('/', 1)
        h, p = host.split(':')
        self.s = socket.create_connection((h, int(p)))
        key = base64.b64encode(os.urandom(16)).decode()
        self.s.sendall((f'GET /{rest} HTTP/1.1\r\nHost: {host}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
                        f'Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n').encode())
        buf = b''
        while b'\r\n\r\n' not in buf:
            buf += self.s.recv(4096)
        self.rest = buf.split(b'\r\n\r\n', 1)[1]
        self.n = 0

    def _read(self, n):
        while len(self.rest) < n:
            self.rest += self.s.recv(65536)
        out, self.rest = self.rest[:n], self.rest[n:]
        return out

    def send(self, method, params=None):
        self.n += 1
        data = json.dumps({'id': self.n, 'method': method, 'params': params or {}}).encode()
        mask = os.urandom(4)
        head = bytes([0x81])
        L = len(data)
        head += bytes([0x80 | L]) if L < 126 else bytes([0x80 | 126]) + struct.pack('>H', L) if L < 65536 else \
            bytes([0x80 | 127]) + struct.pack('>Q', L)
        self.s.sendall(head + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))
        while True:
            b1, b2 = self._read(2)
            L = b2 & 0x7f
            if L == 126: L = struct.unpack('>H', self._read(2))[0]
            elif L == 127: L = struct.unpack('>Q', self._read(8))[0]
            msg = json.loads(self._read(L))
            if msg.get('id') == self.n:
                return msg


def evaluate(ws, expr):  # con gesto: lo que se pulsa cuenta como un clic del usuario
    r = ws.send('Runtime.evaluate', {'expression': expr, 'awaitPromise': True, 'returnByValue': True,
                                     'userGesture': True})
    if 'exceptionDetails' in r['result']:  # p. ej. la pagina de error del navegador, sin la app
        return {'sw': None, 'waiting': False, 'keys': [], 'controlled': False, 'cached': 0, 'app': 'sin pagina'}
    return json.loads(r['result']['result']['value'])


def serve(d):  # y espera a que conteste: si se recarga antes, la pagina sale de la cache y no ve la version nueva
    p = subprocess.Popen([sys.executable, '-m', 'http.server', str(PORT), '--bind', '127.0.0.1', '-d', d],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    for _ in range(150):  # hasta 30 s
        try:
            urllib.request.urlopen(f'http://127.0.0.1:{PORT}/sw.js', timeout=1)
            return p
        except OSError:
            time.sleep(0.2)
    sys.exit(f'el servidor de {d} no contesta')


def until(ws, expr, ok, secs=60):  # la app tarda en arrancar (20 MB de wasm): mira cada medio segundo
    end = time.time() + secs
    while True:
        v = evaluate(ws, expr)
        if ok(v) or time.time() > end:
            return v
        time.sleep(0.5)


# lo que se mira de la pagina: el service worker, sus caches y si la app (Qt) se ve
# con la pagina controlada, ready espera al service worker activo (getRegistration puede darlo a medias)
STATE = '''(async () => { const sw = navigator.serviceWorker;
  const reg = sw.controller ? await sw.ready : await sw.getRegistration();
  const keys = await caches.keys(); const c = keys.length ? await (await caches.open(keys[0])).keys() : [];
  return JSON.stringify({sw: reg && reg.active ? reg.active.state : null, waiting: !!(reg && reg.waiting), keys,
    controlled: !!navigator.serviceWorker.controller, mark: window.mark || 0,
    isolated: self.crossOriginIsolated,
    banner: !(document.querySelector('#update') || {hidden: true}).hidden,
    cached: c.length, app: getComputedStyle(document.querySelector('#screen')).display}); })()'''

# Lo que la pagina pide al navegador y aqui no se ve de otra forma, contado en window.spy antes de que cargue: el
# almacenamiento persistente (Chrome lo concede o no segun lo que se use la web, y headless no lo concede nunca)
SPY = '''window.spy = {persist: 0};
  if (navigator.storage && navigator.storage.persist) {
    const persist = navigator.storage.persist.bind(navigator.storage);
    navigator.storage.persist = () => { window.spy.persist++; return persist(); };
  }'''


# El instalador del firmware del C5 (web/c5-firmware), sin red: sale de la cache, lee la release (la version en la
# pagina, las imagenes con su SHA256) y rechaza un manifiesto o una imagen que no son los suyos. Sin placa: el
# flasheo con esptool-js se prueba a mano con el adaptador, y lo demas en scripts/c5-installer-test.mjs
INSTALLER = '''(async () => {
  const m = await import('./installer.js'), out = {};
  out.version = document.getElementById('version').textContent;
  out.status = document.getElementById('status').textContent;
  const man = await (await fetch('fw/manifest.json')).json(), rel = m.readManifest(man);
  const get = async (n) => new Uint8Array(await (await fetch('fw/' + n)).arrayBuffer());
  const files = await m.loadImages(rel.parts, get);
  out.images = files.map((f) => f.address + ':' + f.data.length);
  out.md5 = m.md5BySize(rel.parts)(files[0].data) === rel.parts[0].md5;
  const bad = async (f) => { try { await f(); return 'aceptado'; } catch (e) { return e.message; } };
  const other = JSON.parse(JSON.stringify(man)); other.variants.esp32c5.chip = 'ESP32-C6';
  out.chip = await bad(() => m.readManifest(other));
  const overlap = JSON.parse(JSON.stringify(man)); overlap.variants.esp32c5.parts[1].offset = 8200;
  out.overlap = await bad(() => m.readManifest(overlap));
  const flip = async (n) => { const d = await get(n); d[100] ^= 1; return d; };
  out.damaged = await bad(() => m.loadImages(rel.parts, flip));
  out.es = m.texts('es-ES')('version', {v: '1'});
  const choose = (v) => document.getElementById(v).click();
  const install = () => document.getElementById('install').textContent;
  choose('es'); out.spanish = [install(), localStorage.getItem('c5-firmware-language')];
  choose('en'); out.english = install();
  localStorage.removeItem('c5-firmware-language');
  // la placa con ESP32-P4: se ofrece si la release la lleva, con las imagenes de los dos chips
  out.boards = !document.getElementById('boards').hidden;
  const p4 = await fetch('fw/manifest-wtdkp4c5-s1.json');
  if (p4.ok) {
    const both = (await import('./p4board.js')).readBoardManifest(await p4.json());
    out.p4 = (await m.loadImages([...both.p4.parts, ...both.c5.parts], get)).length;
  }
  return JSON.stringify(out); })()'''


def c5_installer(ws, url):
    ws.send('Page.navigate', {'url': url + 'c5-firmware/'})
    shown = '''(async () => JSON.stringify({version: (document.getElementById('version') || {}).textContent}))()'''
    v = until(ws, shown, lambda v: bool(v.get('version')), 20)
    r = evaluate(ws, INSTALLER) if v.get('version') else v
    want = os.path.join(DIST, 'c5-firmware', 'fw', 'manifest.json')
    with open(want) as f:
        man = json.load(f)['variants']['esp32c5']
    check(r.get('version') == 'Firmware ' + man['version'],
          'instalador sin red: sale de la cache con la version de la release', r)
    check(r.get('images') == [f"{p['offset']}:{p['size']}" for p in man['parts']] and r.get('md5'),
          'instalador: las imagenes de la release, con su SHA256 y su MD5', r)
    check(r.get('chip') == 'no ESP32-C5 variant' and r.get('overlap') == 'overlapping images' and
          'SHA256 does not match' in r.get('damaged', ''),
          'instalador: rechaza otro chip, solapes e imagenes danadas', r)
    check(r.get('es') == 'Firmware 1', 'instalador: textos en espanol', r)
    check(r.get('spanish') == ['Conectar e instalar', 'es'] and r.get('english') == 'Connect and install',
          'instalador: el idioma se elige en la pagina y se recuerda', r)
    has_p4 = os.path.isfile(os.path.join(DIST, 'c5-firmware', 'fw', 'manifest-wtdkp4c5-s1.json'))
    check(r.get('boards') == has_p4 and r.get('p4') == (8 if has_p4 else None),
          'instalador: la WTDKP4C5-S1 se ofrece solo si la release la lleva, con sus imagenes', r)
    ws.send('Page.navigate', {'url': url})
    until(ws, STATE, lambda s: s['app'] == 'block')


# Una placa autorizada de antes (Web Serial) que no contesta: la app la abre sola al cargar, le pregunta, la reinicia
# y, sin respuesta, la cierra (src/c5_backend.cpp, unos 5 s). Y la pantalla encendida (Screen Wake Lock), contada:
# pedida mientras la placa esta abierta y soltada al cerrarla. Con la placa de verdad se prueba a mano
BOARD = '''window.board = {locks: 0, held: 0, writes: 0, opens: 0};
  Object.defineProperty(navigator, 'wakeLock', {configurable: true, value: {request: async () => {
    window.board.locks++; window.board.held++;
    const l = new EventTarget();
    l.type = 'screen'; l.released = false;
    l.release = async () => { if (l.released) return; l.released = true; window.board.held--;
                              l.dispatchEvent(new Event('release')); };
    return window.board.last = l; }}});
  // lo que hace el navegador al ocultar la pagina (la suelta) y al volver a verla
  window.board.hideAndBack = async () => {
    await window.board.last.release(); document.dispatchEvent(new Event('visibilitychange')); };
  let unplug = null;
  const port = {
    getInfo: () => ({usbVendorId: 0x303a, usbProductId: 0x1001}),
    open: async () => { window.board.opens++; }, close: async () => {}, setSignals: async () => {},
    readable: {getReader: () => ({read: () => new Promise((r) => { unplug = () => r({done: true}); }),
                                  cancel: async () => { if (unplug) unplug(); }, releaseLock: () => {}})},
    writable: {getWriter: () => ({write: async () => { window.board.writes++; }, close: async () => {}})},
  };
  const serial = new EventTarget();  // el navegador avisa en el de cada placa autorizada que se enchufa
  serial.getPorts = async () => [port];
  serial.requestPort = async () => port;
  Object.defineProperty(navigator, 'serial', {configurable: true, value: serial});
  // como la avisa el navegador al enchufarla (el evento sale de la placa y llega a navigator.serial)
  window.board.plug = () => { const e = new Event('connect'); e.port = port; serial.dispatchEvent(e); };'''


def board_session(ws, url):
    added = ws.send('Page.addScriptToEvaluateOnNewDocument', {'source': BOARD})['result']['identifier']
    ws.send('Page.navigate', {'url': url})
    seen = 'JSON.stringify(window.board || {})'
    b = until(ws, seen, lambda b: b.get('held', 0) > 0, 30)
    check(b.get('writes', 0) > 0 and b.get('held') == 1,
          'placa abierta: pide la pantalla encendida (una vez)', b)
    evaluate(ws, '(async () => { await window.board.hideAndBack(); return "{}"; })()')
    b = until(ws, seen, lambda b: b.get('held') == 1, 3)
    check(b.get('locks') == 2 and b.get('held') == 1, 'placa abierta: al volver a la pagina, la pide otra vez', b)
    b = until(ws, seen, lambda b: b.get('writes', 0) > 0 and b.get('held') == 0, 30)
    check(b.get('locks', 0) >= 1 and b.get('held') == 0, 'placa cerrada: suelta la pantalla', b)
    evaluate(ws, 'window.board.plug(); "{}"')
    b = until(ws, seen, lambda b: b.get('opens', 0) >= 2, 10)
    check(b.get('opens') == 2, 'placa enchufada otra vez: la app la abre sola', b)
    ws.send('Page.removeScriptToEvaluateOnNewDocument', {'identifier': added})


# Un navegador sin Web Serial ni WebUSB (Firefox, Safari, iPhone): no puede hablar con la placa. Lo dice antes de
# cargar la app (unos 20 MB) y no la carga
NO_SERIAL = """delete Navigator.prototype.serial; delete Navigator.prototype.usb;"""
SHOWN = """JSON.stringify({status: document.querySelector('#status').textContent, qt: typeof qtLoad,
  loaded: performance.getEntriesByType('resource').map((r) => r.name.split('/').pop())
    .filter((n) => n.startsWith('FPV-PitScope') || n === 'qtloader.js')})"""


def unsupported_browser(ws, url):
    added = ws.send('Page.addScriptToEvaluateOnNewDocument', {'source': NO_SERIAL})['result']['identifier']
    ws.send('Page.navigate', {'url': url})
    s = until(ws, SHOWN, lambda s: 'Chrome' in s.get('status', ''), 10)
    time.sleep(2)  # lo que se fuera a cargar, ya pedido
    s = evaluate(ws, SHOWN)
    check('Chrome' in s.get('status', '') and 'Web Serial' in s.get('status', ''),
          'navegador sin Web Serial ni WebUSB: lo dice, con donde abrirla', s)
    check(s.get('qt') == 'undefined' and s.get('loaded') == [],
          'navegador sin Web Serial ni WebUSB: no carga la app', s)
    ws.send('Page.removeScriptToEvaluateOnNewDocument', {'identifier': added})


# La placa por WebUSB (Android) que rechaza lo que se le escribe (stall): antes se perdia sin decir nada; ahora queda
# en la consola (el log de la web). Sin Web Serial que ofrezca placa: la app va a WebUSB
USB_BOARD = """window.usbFake = {outs: 0, warns: []};
  const warn = console.warn;
  console.warn = (...a) => { window.usbFake.warns.push(a.map(String).join(' ')); warn(...a); };
  let pending = null;
  const ep = (dir, n) => ({endpointNumber: n, direction: dir, type: 'bulk'});
  const device = {vendorId: 0x303a, productId: 0x1001,
    configuration: {interfaces: [
      {interfaceNumber: 0, alternates: [{interfaceClass: 0x02, endpoints: []}]},
      {interfaceNumber: 1, alternates: [{interfaceClass: 0x0a, endpoints: [ep('in', 1), ep('out', 2)]}]}]},
    open: async () => {}, selectConfiguration: async () => {}, claimInterface: async () => {},
    controlTransferOut: async () => ({status: 'ok', bytesWritten: 0}),
    clearHalt: async () => {},
    transferIn: () => new Promise((ok, fail) => { pending = fail; }),
    transferOut: async () => { window.usbFake.outs++; return {status: 'stall', bytesWritten: 0}; },
    close: async () => { if (pending) pending(new Error('closed')); }};
  const usb = new EventTarget();
  usb.getDevices = async () => [device];
  usb.requestDevice = async () => device;
  Object.defineProperty(navigator, 'usb', {configurable: true, value: usb});
  const serial = new EventTarget();
  serial.getPorts = async () => [];
  Object.defineProperty(navigator, 'serial', {configurable: true, value: serial});"""


def usb_write_errors(ws, url):
    added = ws.send('Page.addScriptToEvaluateOnNewDocument', {'source': USB_BOARD})['result']['identifier']
    ws.send('Page.navigate', {'url': url})
    seen = 'JSON.stringify(window.usbFake || {})'
    u = until(ws, seen, lambda u: u.get('outs', 0) > 0 and any('stall' in w for w in u.get('warns', [])), 30)
    check(u.get('outs', 0) > 0 and any('stall' in w for w in u.get('warns', [])),
          'WebUSB: una escritura rechazada queda en el log', u)
    ws.send('Page.removeScriptToEvaluateOnNewDocument', {'identifier': added})


# Los textos de la pagina en espanol (con el navegador en espanol) y el progreso de la carga de la app, en MB: lo que
# dice #status, en orden, desde que se crea. FAIL_WASM: sin el .wasm (la red se corta a media descarga)
SPANISH = """Object.defineProperty(Navigator.prototype, 'language', {configurable: true, get: () => 'es-ES'});
  window.texts = [];
  new MutationObserver(() => {
    const s = document.getElementById('status');
    if (s && window.texts[window.texts.length - 1] !== s.textContent) window.texts.push(s.textContent);
  }).observe(document, {subtree: true, childList: true, characterData: true});"""
FAIL_WASM = """const fetchFirst = window.fetch;
  window.fetch = (u, ...a) => String(u.url || u).endsWith('.wasm') ? Promise.reject(new TypeError('sin red'))
                                                                     : fetchFirst(u, ...a);"""
TEXTS = """JSON.stringify({texts: window.texts || [],
  app: getComputedStyle(document.querySelector('#screen')).display})"""


def page_texts(ws, url):
    # GitHub Pages sirve el .wasm comprimido: su Content-Length no es el tamaño. El total lo pone package-web.sh
    with open(os.path.join(DIST, 'index.html'), encoding='utf-8') as f:
        page = f.read()
    size = os.path.getsize(os.path.join(DIST, 'FPV-PitScope.wasm'))
    check(f"Number('{size}')" in page, 'empaquetada: la pagina sabe cuanto ocupa el .wasm', size)
    added = [ws.send('Page.addScriptToEvaluateOnNewDocument', {'source': SPANISH})['result']['identifier']]
    ws.send('Page.navigate', {'url': url})
    s = until(ws, TEXTS, lambda s: s['app'] == 'block')
    check(s['app'] == 'block' and 'Cargando…' in s['texts'],
          'en espanol: mientras carga, Cargando', s)
    check(any(re.fullmatch(r'Cargando… \d+ de \d+ MB', x) for x in s['texts']),
          'en espanol: el progreso de la carga, en MB', s)
    added.append(ws.send('Page.addScriptToEvaluateOnNewDocument', {'source': FAIL_WASM})['result']['identifier'])
    ws.send('Page.navigate', {'url': url})
    s = until(ws, TEXTS, lambda s: any('No se ha podido' in x for x in s['texts']), 20)
    check(any(x.startswith('No se ha podido iniciar la app') for x in s['texts']) and s['app'] != 'block',
          'en espanol: sin el .wasm, no se ha podido iniciar', s)
    for a in added:
        ws.send('Page.removeScriptToEvaluateOnNewDocument', {'identifier': a})


# Guardar desde la app (window.pitscopeSave: el informe, los datos, el espectro): en Android, el menu de compartir del
# sistema (WhatsApp, Telegram...); en un ordenador, o si compartir falla, una descarga. Cancelar al compartir no
# descarga nada. navigator.share y las descargas (el clic en un enlace), falsos y contados
SAVING = """window.saving = {shared: [], downloaded: [], fail: null, android: true};
  Object.defineProperty(Navigator.prototype, 'userAgent', {configurable: true,
    get: () => window.saving.android ? 'Mozilla/5.0 (Linux; Android 16; Pixel 10)' : 'Mozilla/5.0 (Windows NT 10.0)'});
  Navigator.prototype.canShare = (d) => !!(d && d.files && d.files.length);
  Navigator.prototype.share = async (d) => {
    if (window.saving.fail) throw new DOMException('fake', window.saving.fail);
    window.saving.shared.push(d.files.map((f) => `${f.name} ${f.type} ${f.size}`).join());
  };
  HTMLAnchorElement.prototype.click = function () {
    if (this.download) window.saving.downloaded.push(this.download);
  };"""


def saving(ws, url):
    added = ws.send('Page.addScriptToEvaluateOnNewDocument', {'source': SAVING})['result']['identifier']
    ws.send('Page.navigate', {'url': url})
    until(ws, STATE, lambda s: s['app'] == 'block')
    save = lambda fail, android, name='carrera-1.html', type='text/html': evaluate(ws, f"""(async () => {{
      window.saving.fail = {json.dumps(fail)}; window.saving.android = {json.dumps(android)};
      window.saving.shared = []; window.saving.downloaded = [];
      window.pitscopeSave(new TextEncoder().encode('<p>1</p>'), {json.dumps(name)}, {json.dumps(type)});
      await new Promise((r) => setTimeout(r, 300));
      return JSON.stringify({{shared: window.saving.shared, downloaded: window.saving.downloaded}}); }})()""")
    s = save(None, True)
    check(s.get('shared') == ['carrera-1.html text/html 8'] and s.get('downloaded') == [],
          'guardar en Android: se comparte (el fichero, con su nombre y tipo)', s)
    s = save('AbortError', True)
    check(s.get('shared') == [] and s.get('downloaded') == [], 'guardar en Android: cancelado, nada', s)
    s = save('NotAllowedError', True)
    check(s.get('downloaded') == ['carrera-1.html'], 'guardar en Android: si compartir falla, se descarga', s)
    s = save(None, True, 'medicion-1.json', 'application/json')
    check(s.get('shared') == [] and s.get('downloaded') == ['medicion-1.json'],
          'guardar en Android: un .json se descarga, sin intentar compartirlo', s)
    s = save(None, False)
    check(s.get('shared') == [] and s.get('downloaded') == ['carrera-1.html'],
          'guardar en un ordenador: se descarga', s)
    ws.send('Page.removeScriptToEvaluateOnNewDocument', {'identifier': added})


# Una placa ESP32-C5 simulada por Web Serial, que contesta como el firmware (src/c5_sweep.h): INFO, CAPS, FWOPT?, GAIN
# y, por cada SWEEP, un barrido (pasos SWP con su CRC32 y END SWEEP) con el suelo a -60 dB y un piloto en 5800 MHz
# (F4) 30 dB por encima. Asi la app mide de verdad en el navegador, sin placa. El boton Start se pulsa por la capa de
# accesibilidad de Qt (su boton "Enable Screen Reader" crea un elemento por control, con su nombre); su sitio en la
# pagina no es el del control, y las opciones de los menus no llevan nombre: Export no se alcanza asi
SIM_BOARD = r"""window.sim = {cmds: [], log: [], sweeps: 0};
  // la app en ingles (Emscripten le da el idioma de navigator.languages): como el manifiesto y los nombres de los
  // botones que se pulsan
  Object.defineProperty(Navigator.prototype, 'languages', {configurable: true, get: () => ['en-US']});
  Object.defineProperty(Navigator.prototype, 'language', {configurable: true, get: () => 'en-US'});
  for (const k of ['log', 'info', 'warn', 'error']) {
    const f = console[k];
    console[k] = (...a) => { window.sim.log.push(a.map(String).join(' ')); f(...a); };
  }
  const crcTable = Array.from({length: 256}, (_, n) => {
    let c = n;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    return c >>> 0;
  });
  const crc32 = (b) => { let c = 0xffffffff; for (const x of b) c = crcTable[(c ^ x) & 0xff] ^ (c >>> 8);
                         return (c ^ 0xffffffff) >>> 0; };
  const enc = new TextEncoder();
  let push = null, queue = [], sweeping = null, inbuf = '';
  const send = (bytes) => { if (push) { const p = push; push = null; p({value: bytes, done: false}); }
                            else queue.push(bytes); };
  // un paso de SWEEP: suelo de -60 dB y un piloto en 5800 MHz, 30 dB por encima (unos +-4 MHz)
  const step = (mhz, nfft, fs) => {
    const data = new Uint8Array(2 * nfft), dv = new DataView(data.buffer);
    for (let k = 0; k < nfft; k++) {
      const f = mhz + (k - nfft / 2) * fs / nfft;
      const db = -60 + Math.random() + 30 * Math.exp(-(((f - 5800) / 3) ** 2));
      dv.setInt16(2 * k, Math.round(db * 100), true);
    }
    const head = enc.encode(`SWP ${mhz} ${nfft} ${crc32(data).toString(16).padStart(8, '0')} 4321\n`);
    const out = new Uint8Array(head.length + data.length);
    out.set(head); out.set(data, head.length);
    return out;
  };
  // un campo NTSC del ESP32-P4 en H.264 (test/c5_vfl.h, h264Frame): las barras de color, siempre una imagen entera
  let fields = null, seq = 0;
  const field = () => {
    const data = Uint8Array.from(atob(window.simP4), (c) => c.charCodeAt(0)), k = seq++;
    const head = enc.encode(`VFH ${k} 123456 240 544 0 ${crc32(data).toString(16)} 40 ${k & 255} ${28 + 2 * (k % 2)} ` +
                            `-2100 350 ${data.length}\n`);
    const out = new Uint8Array(head.length + data.length);
    out.set(head); out.set(data, head.length);
    send(out);
  };
  const reply = (line) => {
    window.sim.cmds.push(line);
    const w = line.split(' ');
    if (w[0] === 'STOP') { clearTimeout(sweeping); sweeping = null; clearInterval(fields); }
    else if (w[0] === 'INFO') send(enc.encode('C5SDR sim\n'));
    else if (w[0] === 'CAPS')
      send(enc.encode(window.simP4 ? 'CAPS SWEEP DEMODFM VFMCOLOR VFMZ VFMBS VFM256 VFMRAW\n' : 'CAPS SWEEP\n'));
    else if (line === 'P4?') send(enc.encode('P4 0.8.1 usb caps P4JPEG P4RAW P4H264 link_khz 40000\n'));
    else if (/^(FREQ|VFMZ|P4)/.test(line)) send(enc.encode('OK\n'));
    else if (line === 'VFMRAW') { send(enc.encode('OK VFMRAW 2048 24 3\n')); fields = setInterval(field, 1000 / 60); }
    else if (w[0] === 'FWOPT?') send(enc.encode('FWOPT sim\n'));
    else if (w[0] === 'GAIN') send(enc.encode('OK\n'));
    else if (w[0] === 'SWEEP') {
      const [lo, hi, st, , nfft] = w.slice(1).map(Number);
      sweeping = setTimeout(() => {  // uno por orden, como el firmware (~95 ms)
        let n = 0;
        for (let f = lo; f <= hi; f += st, n++) send(step(f, nfft, 80));
        send(enc.encode(`END SWEEP ${n} 95000\n`));
        window.sim.sweeps++;
      }, 95);
    }
  };
  const port = {
    getInfo: () => ({usbVendorId: 0x303a, usbProductId: 0x1001}),
    open: async () => {}, close: async () => { clearTimeout(sweeping); }, setSignals: async () => {},
    readable: {getReader: () => ({
      read: () => queue.length ? Promise.resolve({value: queue.shift(), done: false})
                               : new Promise((r) => { push = r; }),
      cancel: async () => { if (push) push({done: true}); }, releaseLock: () => {}})},
    writable: {getWriter: () => ({write: async (b) => {
      inbuf += new TextDecoder().decode(b);
      let i;
      while ((i = inbuf.indexOf('\n')) >= 0) { reply(inbuf.slice(0, i)); inbuf = inbuf.slice(i + 1); }
    }, close: async () => {}})},
  };
  const serial = new EventTarget();
  serial.getPorts = async () => [port];
  serial.requestPort = async () => port;
  Object.defineProperty(navigator, 'serial', {configurable: true, value: serial});"""
# todos los elementos de la app, tambien los de su shadow DOM (la capa de accesibilidad de Qt va ahi)
APP_ELEMENTS = """(function all(root) { let out = [];
  for (const e of root.querySelectorAll('*')) { out.push(e); if (e.shadowRoot) out = out.concat(all(e.shadowRoot)); }
  return out; })(document.querySelector('#screen'))"""


def press(ws, label):  # el primer boton (o casilla) con ese nombre (expresion regular); cuantos hay
    return evaluate(ws, f"""(() => {{ const b = {APP_ELEMENTS}.filter((e) =>
      (e.tagName === 'BUTTON' || e.type === 'checkbox') && /{label}/.test(e.getAttribute('aria-label') || e.textContent));
      if (b.length) b[0].click(); return JSON.stringify(b.length); }})()""")


# Un adaptador que el usuario aun no ha elegido; elegido, el navegador lo recuerda (tambien tras recargar). El Worker
# no lo ve (su navigator.usb es el de verdad): se mira hasta que se le pide a la radio, no que se abra
ENGLISH = """Object.defineProperty(Navigator.prototype, 'languages', {configurable: true, get: () => ['en-US']});
  Object.defineProperty(Navigator.prototype, 'language', {configurable: true, get: () => 'en-US'});"""
ADAPTER = ENGLISH + """window.adapter = {asked: 0, workers: []};
  const device = {vendorId: 0x0bda, productId: 0xb812};
  const usb = new EventTarget();
  usb.getDevices = async () => localStorage.getItem('test-granted') ? [device] : [];
  usb.requestDevice = async () => { window.adapter.asked++; localStorage.setItem('test-granted', '1'); return device; };
  Object.defineProperty(navigator, 'usb', {configurable: true, value: usb});
  window.Worker = class extends Worker {
    constructor(url, o) { super(url, o); window.adapter.workers.push(String(url).split('/').pop()); }
  };"""


def first_visit(ws):
    seen = 'JSON.stringify(Object.assign({isolated: self.crossOriginIsolated, mark: window.mark || 0}, window.adapter))'
    a = evaluate(ws, seen)
    check(not a['isolated'] and a['asked'] == 0 and a['workers'] == [],
          'adaptador, primera visita: sin aislar, y no se pregunta sin pulsar', a)
    press(ws, 'Screen Reader')
    evaluate(ws, "window.mark = 1; '{}'")
    n = until(ws, 'JSON.stringify(%s.filter((e) => e.tagName === "BUTTON").length)' % APP_ELEMENTS, lambda n: n > 1, 10)
    pressed = press(ws, '^Adapter$')
    a = until(ws, seen, lambda a: a.get('isolated') and a.get('workers'), 60)
    # al menos uno: ~1 s despues de activarla, la capa de accesibilidad de Qt pone otra copia del boton, sin colocar en
    # la ventana (medido: en la CI, mas lenta, ya estaba al pulsar)
    check(pressed >= 1 and a.get('isolated') and a.get('mark') == 0 and a.get('workers') == ['worker.js'],
          'adaptador, elegido: la pagina se recarga aislada y abre la radio sola', dict(a, pressed=pressed, buttons=n))


# La app con el receptor simulado de radio_sim (una grabacion) en lugar del adaptador: fpv-radio-sim.* y la grabacion,
# al lado del Worker de esta copia (no se publican)
CONSOLE = ENGLISH + """window.logged = [];
  for (const k of ['log', 'debug', 'info', 'warn', 'error']) {
    const first = console[k];
    console[k] = (...a) => { window.logged.push(a.map(String).join(' ')); first(...a); };
  }"""


# El engranaje de los canales a escanear: con exec() la app se paraba (Qt wasm, un hilo). Abierto, contesta: se quitan
# todos, se marca uno y el boton de escanear lo dice
def scan_channels(ws):
    buttons = f"""JSON.stringify({APP_ELEMENTS}.filter((e) => e.tagName === 'BUTTON')
      .map((e) => e.getAttribute('aria-label') || e.textContent))"""
    gear = press(ws, '\u2699')
    opened = until(ws, buttons, lambda b: 'None' in b, 10)
    press(ws, '^None$')
    evaluate(ws, f"""(() => {{ const c = {APP_ELEMENTS}.find((e) => e.type === 'checkbox' &&
      e.getAttribute('aria-label') === 'R4 5769'); if (c) c.click(); return '0'; }})()""")
    time.sleep(1)
    press(ws, '^OK$')
    after = until(ws, buttons, lambda b: 'Scan 1 channel' in b, 10)
    check(gear and 'None' in opened and 'Scan 1 channel' in after,
          'canales a escanear: la ventana se abre, se elige uno y la app sigue', after)


# Viendo al piloto simulado, Captura baja un PNG: antes se guardaba en el disco del navegador, que no se ve. La lista de
# pilotos y las secciones se pulsan en su sitio, con una ventana de ordenador
def snapshot(ws):
    def click(x, y):
        for kind in ('mousePressed', 'mouseReleased'):
            ws.send('Input.dispatchMouseEvent', {'type': kind, 'x': x, 'y': y, 'button': 'left', 'clickCount': 1})
        time.sleep(1)
    ws.send('Emulation.setDeviceMetricsOverride', {'width': 1280, 'height': 760, 'deviceScaleFactor': 1,
                                                   'mobile': False})
    time.sleep(1)
    press(ws, '^Stop$')
    time.sleep(2)
    click(60, 247)   # Video
    click(300, 150)  # el piloto
    evaluate(ws, """(() => { window.saves = []; window.pitscopeSave = async (bytes, name, type) => {
      const b = await createImageBitmap(new Blob([bytes], {type}));
      const c = new OffscreenCanvas(b.width, b.height).getContext('2d'); c.drawImage(b, 0, 0);
      const px = c.getImageData(0, 0, b.width, b.height).data, tones = new Set();
      for (let i = 0; i < px.length; i += 4) tones.add(px[i]);
      window.saves.push({name, type, width: b.width, height: b.height, tones: tones.size}); };
      return '0'; })()""")
    saves = []
    for _ in range(10):  # sin imagen aun no hay nada que capturar
        time.sleep(1)
        press(ws, '^Snapshot$')
        time.sleep(0.5)
        saves = evaluate(ws, 'JSON.stringify(window.saves)')
        if saves: break
    s = saves[0] if saves else {}
    check(re.fullmatch(r'fpv-\d{8}-\d{6}-\S+\.png', s.get('name', '')) and s['type'] == 'image/png' and
          s['width'] >= 640 and s['tones'] > 20, 'captura: baja un PNG con la imagen del piloto', saves)
    if SHOTS:
        png = ws.send('Page.captureScreenshot', {'format': 'png'})['result']['data']
        with open(os.path.join(SHOTS, 'video.png'), 'wb') as f:
            f.write(base64.b64decode(png))
    ws.send('Emulation.clearDeviceMetricsOverride')


def sim_adapter(ws, url, served):
    site = os.path.join(ROOT, 'build', 'web-radio', 'site')
    for f in ('fpv-radio-sim.js', 'fpv-radio-sim.wasm'):
        shutil.copy(os.path.join(site, f), os.path.join(served, 'radio'))
    shutil.copy(SIM, os.path.join(served, 'sim.cs16'))
    added = ws.send('Page.addScriptToEvaluateOnNewDocument', {'source': CONSOLE})['result']['identifier']
    ws.send('Page.navigate', {'url': url + '?sim=sim.cs16'})
    log = """JSON.stringify((window.logged || [])
      .filter((l) => /^> |analizador|radio/.test(l)).slice(-25))"""
    s = until(ws, log, lambda s: '> open' in s, 60)
    check('> open' in s, 'adaptador simulado: la app lo abre al cargar', s)
    press(ws, 'Screen Reader')
    time.sleep(3)
    scan_channels(ws)  # antes de medir: midiendo, el boton esta apagado
    started = press(ws, '^Start analysis$')
    # lo que ha medido se ve en lo que recomienda: ningun canal a menos de 20 MHz del piloto
    advice = lambda s: next((l for l in s if 'recomendacion (barrido' in l), '')
    s = until(ws, log, advice, 60)
    mhz = [int(m) for m in re.findall(r'(\d{4}) MHz', advice(s))]
    check(started and len(mhz) == 4 and all(abs(m - 5769) >= 20 for m in mhz),
          'adaptador simulado: con Start, mide y recomienda lejos del piloto de 5769 MHz', dict(log=s, started=started))
    if SHOTS:
        png = ws.send('Page.captureScreenshot', {'format': 'png'})['result']['data']
        with open(os.path.join(SHOTS, 'adapter.png'), 'wb') as f:
            f.write(base64.b64decode(png))
    snapshot(ws)
    ws.send('Page.removeScriptToEvaluateOnNewDocument', {'identifier': added})


def png_size(path):  # ancho y alto de un PNG (su cabecera IHDR)
    with open(path, 'rb') as f:
        head = f.read(24)
    return struct.unpack('>II', head[16:24]) if head[:8] == b'\x89PNG\r\n\x1a\n' else None


# El manifiesto, empaquetado: lo que muestra Android al instalarla (capturas, de movil y de ordenador, del tamano que
# dicen) y su acceso directo al instalador del firmware, que esta en dist y en la lista del service worker (sin red)
def manifest():
    with open(os.path.join(DIST, 'manifest.webmanifest'), encoding='utf-8') as f:
        m = json.load(f)
    with open(os.path.join(DIST, 'sw.js'), encoding='utf-8') as f:
        sw = f.read()
    shots = m.get('screenshots', [])
    seen = {s.get('form_factor'): (s.get('sizes'), png_size(os.path.join(DIST, s['src'])) and
                                   'x'.join(map(str, png_size(os.path.join(DIST, s['src'])))))
            for s in shots if os.path.isfile(os.path.join(DIST, s.get('src', '')))}
    check(len(shots) == 2 and set(seen) == {'narrow', 'wide'} and all(a == b for a, b in seen.values()),
          'manifiesto: capturas de movil y de ordenador, del tamano que dicen', seen or shots)
    urls = [s.get('url', '') for s in m.get('shortcuts', [])]
    check('c5-firmware/' in urls and os.path.isfile(os.path.join(DIST, 'c5-firmware', 'index.html'))
          and '"c5-firmware/"' in sw, 'manifiesto: acceso directo al instalador del firmware (sin red)', urls)


def sim_board(ws, url):
    added = ws.send('Page.addScriptToEvaluateOnNewDocument', {'source': SIM_BOARD})['result']['identifier']
    ws.send('Page.navigate', {'url': url})
    seen = 'JSON.stringify(window.sim ? {cmds: window.sim.cmds, sweeps: window.sim.sweeps, log: window.sim.log} : {})'
    s = until(ws, seen, lambda s: 'GAIN' in ' '.join(s.get('cmds', [])), 60)
    check([c.split(' ')[0] for c in s.get('cmds', [])] == ['STOP', 'INFO', 'CAPS', 'FWOPT?', 'GAIN'],
          'placa simulada: la app la abre (INFO, CAPS, FWOPT?, GAIN)', s)
    press(ws, 'Screen Reader')
    time.sleep(2)
    started = press(ws, '^Start analysis$')
    s = until(ws, seen, lambda s: s.get('sweeps', 0) >= 5 and any('en el aire: F4' in l for l in s['log']), 30)
    check(started and s.get('sweeps', 0) >= 5 and 'SWEEP 5620 5970 20 0 256 8' in s['cmds'],
          'placa simulada: con Start, la app barre 5,8 GHz', dict(s, started=started))
    check(any('en el aire: F4 5800' in l for l in s.get('log', [])),
          'placa simulada: ve el piloto de 5800 MHz (F4)', s.get('log'))
    if SHOTS:  # las capturas del manifiesto (web/screenshots): un movil en vertical y un ordenador
        for name, w, h in (('narrow', 412, 860), ('wide', 1280, 760)):
            ws.send('Emulation.setDeviceMetricsOverride', {'width': w, 'height': h, 'deviceScaleFactor': 1,
                                                           'mobile': name == 'narrow'})
            time.sleep(6)  # que se recoloque y lleve unos barridos
            png = ws.send('Page.captureScreenshot', {'format': 'png'})['result']['data']
            with open(os.path.join(SHOTS, f'{name}.png'), 'wb') as f:
                f.write(base64.b64decode(png))
        ws.send('Emulation.clearDeviceMetricsOverride')
    ws.send('Page.removeScriptToEvaluateOnNewDocument', {'identifier': added})


# Lo que pinta la app: cuantos puntos hay de cada una de las barras de color (al 75 %), sobre todo lo demas
COLOURS = f"""(async () => {{
  const canvas = {APP_ELEMENTS}.filter((e) => e.tagName === 'CANVAS').sort((a, b) => b.width - a.width)[0];
  if (!canvas) return JSON.stringify([]);
  const c = new OffscreenCanvas(canvas.width, canvas.height).getContext('2d');
  c.drawImage(canvas, 0, 0);
  const p = c.getImageData(0, 0, canvas.width, canvas.height).data, n = Array(8).fill(0);
  for (let i = 0; i < p.length; i += 4) {{
    const on = [0, 1, 2].map((k) => Math.abs(p[i + k] - 191) < 16 ? 1 : p[i + k] < 16 ? 0 : 9);
    if (!on.includes(9)) n[on[0] * 4 + on[1] * 2 + on[2]]++;
  }}
  return JSON.stringify(n);
}})()"""


# La placa con el ESP32-P4 y la imagen detallada elegida: Scan encuentra el piloto y pasa a verlo
def sim_p4(ws, url):
    with open(os.path.join(ROOT, 'test', 'data', 'p4_bars.h264'), 'rb') as f:
        bars = base64.b64encode(f.read()).decode()
    picture = "localStorage.setItem('qt-v0-FPV--PitScope-FPV--PitScope-video/c5Picture', 'full');"  # QSettings
    added = [ws.send('Page.addScriptToEvaluateOnNewDocument', {'source': s})['result']['identifier']
             for s in (f"window.simP4 = '{bars}'; {picture}", SIM_BOARD)]
    ws.send('Page.navigate', {'url': url})
    seen = 'JSON.stringify(window.sim ? {cmds: window.sim.cmds, log: window.sim.log.slice(-25)} : {})'
    until(ws, seen, lambda s: 'GAIN' in ' '.join(s.get('cmds', [])), 60)
    press(ws, 'Screen Reader')
    time.sleep(2)
    press(ws, '^Video$')
    press(ws, '^Scan')
    s = until(ws, seen, lambda s: 'VFMRAW' in s.get('cmds', []), 40)
    check('P4H264 400 40 102' in s.get('cmds', []) and 'VFMRAW' in s['cmds'],
          'placa con ESP32-P4: Detallada, en H.264', s)
    n = until(ws, COLOURS, lambda n: n and min(n) > 1000, 15)
    s = evaluate(ws, seen)
    check(n and min(n) > 1000, 'placa con ESP32-P4: el navegador la descomprime y se ven las barras', dict(s, n=n))
    check('P4RAW 850 60 102' not in s['cmds'], 'placa con ESP32-P4: sin pasar a JPEG', s)
    for a in added: ws.send('Page.removeScriptToEvaluateOnNewDocument', {'identifier': a})


if not CHROME:
    sys.exit('Falta Chromium o Chrome (CHROME=...)')
# lo que guarda el service worker: todo menos sw.js, y cada carpeta con index.html tambien por su nombre ("./" se
# cuenta aparte, en las comprobaciones: files + 1)
files = sum(len(f) - ('sw.js' in f) + ('index.html' in f) for _, _, f in os.walk(DIST)) - 1
work = tempfile.mkdtemp()
profile = os.path.join(work, 'perfil')
with open(os.path.join(DIST, 'sw.js')) as f:
    build = f.read().split("const BUILD = '", 1)[1].split("'", 1)[0]


# una version nueva: la misma, con otro nombre de version en sw.js (basta para que el navegador la instale), y de
# mas tarde, como en una publicacion de verdad: Chrome pregunta con If-Modified-Since (en segundos), y si se acaba de
# empaquetar (la CI) las dos fechas pueden caer en el mismo segundo: 304, y la version nueva no se ve
def version(name, minutes):
    d = os.path.join(work, name)
    shutil.copytree(DIST, d)
    sw = os.path.join(d, 'sw.js')
    with open(sw) as f:
        text = f.read()
    with open(sw, 'w') as f:
        f.write(text.replace(build, name))
    later = os.path.getmtime(os.path.join(DIST, 'sw.js')) + 60 * minutes
    os.utime(sw, (later, later))
    return d


newer, newest = version('nueva', 1), version('otra', 2)
server = serve(DIST)
log = open(os.path.join(work, 'chrome.log'), 'w+')
chrome = subprocess.Popen([CHROME, '--headless=new', f'--remote-debugging-port={DBG}', f'--user-data-dir={profile}',
                           '--no-first-run', *os.environ.get('CHROME_ARGS', '').split(), 'about:blank'],
                          stdout=log, stderr=subprocess.STDOUT)
try:
    targets = None
    for _ in range(150):  # hasta 30 s
        try:
            targets = json.load(urllib.request.urlopen(f'http://127.0.0.1:{DBG}/json'))
            break
        except OSError:
            if chrome.poll() is not None: break
            time.sleep(0.2)
    if targets is None:  # no ha arrancado: lo que dijo, y fuera
        log.seek(0)
        sys.exit(f'{CHROME} no arranca (sale con {chrome.poll()}):\n{log.read()[-3000:]}')
    ws = WS(next(t for t in targets if t['type'] == 'page')['webSocketDebuggerUrl'])
    print('navegador:', ws.send('Browser.getVersion')['result']['product'])
    url = f'http://127.0.0.1:{PORT}/'
    old = 'fpv-pitscope-' + build

    ws.send('Page.enable')
    ws.send('Page.addScriptToEvaluateOnNewDocument', {'source': SPY})
    adapter = ws.send('Page.addScriptToEvaluateOnNewDocument', {'source': ADAPTER})['result']['identifier']
    ws.send('Page.navigate', {'url': url})
    # espera a todo lo que se comprueba: los ficheros pueden estar ya en la cache antes de que el worker se active
    installed = lambda s: s['sw'] == 'activated' and s['keys'] == [old] and s['cached'] == files + 1
    s = until(ws, STATE, lambda s: s['app'] == 'block' and installed(s))
    check(s['app'] == 'block', 'con red: la app arranca', s)
    check(installed(s),
          f'con red: el service worker guarda los {files + 1} ficheros', s)
    # la primera vez el service worker toma el mando de la pagina (clients.claim): no es una version nueva
    time.sleep(2)
    s = evaluate(ws, STATE)
    check(not s['banner'], 'con red: la primera vez no avisa de version nueva', s)
    asked = evaluate(ws, 'JSON.stringify(window.spy.persist)')
    check(isinstance(asked, int) and asked >= 1, 'con red: pide almacenamiento persistente (que no se borre)', asked)

    first_visit(ws)
    ws.send('Page.removeScriptToEvaluateOnNewDocument', {'identifier': adapter})

    server.terminate(); server.wait()
    ws.send('Page.reload', {})
    s = until(ws, STATE, lambda s: s['app'] == 'block')
    check(s['app'] == 'block', 'sin red: al recargar, la app sale de la cache', s)
    check(s['isolated'], 'servida por el service worker: aislada (la radio usa hilos con memoria compartida)', s)
    c5_installer(ws, url)

    server = serve(newer)
    ws.send('Page.reload', {})
    until(ws, STATE, lambda s: s['app'] == 'block')
    # que Chrome busque la version nueva ya: al navegar lo hace cuando le parece (en la CI, a veces nunca dentro de
    # la prueba), y lo que se prueba es que hace con ella nuestro service worker, no cuando la busca Chrome
    # que paso con la busqueda: el error de update(), o los estados del worker nuevo hasta que se queda quieto
    UPDATE = '''(async () => { const reg = await navigator.serviceWorker.getRegistration(); const seen = [];
      try { await reg.update(); } catch (e) { return JSON.stringify({error: String(e)}); }
      const w = reg.installing || reg.waiting; if (!w) return JSON.stringify({found: false});
      seen.push(w.state);
      await new Promise((ok) => { const t = setTimeout(ok, 30000);
        w.addEventListener('statechange', () => { seen.push(w.state);
          if (w.state !== 'installing') { clearTimeout(t); ok(); } }); });
      return JSON.stringify({found: true, states: seen}); })()'''
    update = evaluate(ws, UPDATE)
    s = until(ws, STATE, lambda s: s['waiting'] and len(s['keys']) == 2 and s['banner'])
    check(s['waiting'] and s['app'] == 'block' and sorted(s['keys']) == sorted([old, 'fpv-pitscope-nueva']),
          'version nueva: se instala al lado y espera (la vieja tiene ventana)', dict(s, update=update))
    check(s['banner'], 'version nueva: la pagina avisa', s)
    # actualizar recarga la pagina: en carrera (la app lo dice con pitscope-racing) el aviso espera a que acabe
    racing = lambda on: evaluate(ws, "window.dispatchEvent(new CustomEvent('pitscope-racing', {detail: %s})); '{}'"
                                 % ('true' if on else 'false'))
    racing(True)
    s = evaluate(ws, STATE)
    check(not s['banner'] and s['waiting'], 'version nueva, en carrera: el aviso espera', s)
    racing(False)
    s = evaluate(ws, STATE)
    check(s['banner'], 'version nueva, acabada la carrera: avisa', s)
    evaluate(ws, "document.querySelector('#update-later').click(); '{}'")
    racing(True)
    racing(False)
    s = evaluate(ws, STATE)
    check(not s['banner'], 'version nueva, con Mas tarde: tras una carrera no vuelve a avisar', s)
    ws.send('Page.navigate', {'url': 'about:blank'})  # se cierra la unica ventana de la version vieja
    time.sleep(3)
    ws.send('Page.navigate', {'url': url})
    s = until(ws, STATE, lambda s: s['keys'] == ['fpv-pitscope-nueva'] and s['app'] == 'block')
    check(s['keys'] == ['fpv-pitscope-nueva'] and s['app'] == 'block' and not s['waiting'],
          'version nueva: al cerrar la vieja, toma el mando y borra su cache', s)
    check(not s['banner'], 'version nueva: ya puesta, no avisa', s)

    server.terminate(); server.wait()
    server = serve(newest)
    evaluate(ws, UPDATE)
    s = until(ws, STATE, lambda s: s['waiting'] and s['banner'])
    check(s['banner'], 'otra version: la pagina avisa', s)
    # la marca se pierde al recargar: asi se ve que es otra pagina, no la misma con otro service worker
    evaluate(ws, "window.mark = 1; document.querySelector('#update-now').click(); '{}'")
    done = lambda s: s['keys'] == ['fpv-pitscope-otra'] and s['app'] == 'block' and s['controlled'] and not s['mark']
    s = until(ws, STATE, done)
    check(done(s) and not s['waiting'] and not s['banner'],
          'otra version: el boton la pone ya y recarga; borra la cache vieja', s)

    board_session(ws, url)
    usb_write_errors(ws, url)
    unsupported_browser(ws, url)
    page_texts(ws, url)
    saving(ws, url)
    sim_board(ws, url)
    sim_p4(ws, url)
    if SIM: sim_adapter(ws, url, newest)
    manifest()
finally:
    chrome.terminate(); chrome.wait()
    if server.poll() is None: server.terminate()
    shutil.rmtree(work, ignore_errors=True)
print('FALLAN algunos casos' if failed else 'TODO OK')
sys.exit(1 if failed else 0)
