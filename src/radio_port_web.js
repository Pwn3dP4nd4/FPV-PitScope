// El adaptador RTL8812BU en la app web, para WebRadioPort (src/radio_port_web.cpp): la radio corre en su Worker y como
// llegar a ella esta en web/radio/link.js. Se enlaza con --pre-js, como serial_link_web.js.
// Con ?sim=grabacion.cs16 (y fpv-radio-sim.* al lado del Worker, que no se publica), el receptor simulado.

var kpRadio = (() => {
  // los de RadioPort::Open y RadioPort::Stage
  const RESULT = {ok: 0, notfound: 1, unsupported: 2, failed: 3};
  const STAGE = {usb3: 0, starting: 1};
  const kIsolating = 'pitscope-isolating';
  let to, link;  // link: promesa del RadioLink

  // Sin aislar no hay hilos: pasa en la primera visita, que no sirve el service worker (web/sw.js). Con el en marcha,
  // recargar basta, y el adaptador, que ya tiene permiso, se abre solo al volver. Una vez: si no vale, se dice
  async function isolate(ask) {
    if (!ask) throw Object.assign(new Error('not isolated'), {code: 'notfound'});  // sin pedirlo, no se recarga nada
    if (navigator.serviceWorker && !sessionStorage.getItem(kIsolating)) {
      const active = await Promise.race([navigator.serviceWorker.ready, new Promise((r) => setTimeout(r, 60000))]);
      if (active) {
        sessionStorage.setItem(kIsolating, '1');
        location.reload();
        await new Promise(() => {});
      }
    }
    throw new Error('the browser did not allow it yet: close every tab of this page and open it again');
  }

  function init(callbacks) {
    to = callbacks;
    if (globalThis.crossOriginIsolated) sessionStorage.removeItem(kIsolating);
    link = import('./radio/link.js').then(({RadioLink, onPlugged}) => {
      onPlugged(to.plugged);
      return new RadioLink({event: (e, json) => to.event(json), picture: to.picture, log: (t) => console.debug(t)},
                           new URLSearchParams(location.search).get('sim'));
    });
    link.catch(() => {});  // lo dice open
  }

  async function open(ask) {
    try {
      await (await link).connect({ask, isolate, stage: (s) => to.stage(STAGE[s])});
    } catch (e) {
      return to.opened(RESULT[e.code] ?? RESULT.failed, String(e.message || e));
    }
    kpSerial.keepAwake('radio', true);
    to.opened(RESULT.ok, '');
  }

  const send = async (command) => { (await link).command(command).catch(() => {}); };  // su error llega por event

  async function close() {
    kpSerial.keepAwake('radio', false);
    const l = await link.catch(() => null);
    if (l && l.ready) l.command('close').catch(() => {});
  }

  return {init, open, close, send};
})();
