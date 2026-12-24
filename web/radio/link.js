// La radio vista desde una pagina: el Worker y como se llega al adaptador (permiso, USB 3, arrancar el chip). Lo usan
// la app (src/radio_port_web.js) y la pagina de pruebas (page.js).
import {ADAPTERS, isAdapter} from './adapters.js';

const paired = async () => (await navigator.usb.getDevices()).some(isAdapter);

// code: 'notfound' (sin permiso, o el usuario no eligio), 'unsupported' (sin WebUSB) o 'failed'
const failure = (code, text) => Object.assign(new Error(text), {code});

export class RadioLink {
  // on: {event(objeto, json), picture(imagen), log(texto)}. sim: una grabacion .cs16, para el receptor simulado
  constructor(on, sim = null) {
    this.on = on;
    this.sim = sim;
    this.waiting = [];  // las ordenes se contestan de una en una y en orden
    this.ready = null;
  }

  start() {  // el Worker, una vez; si no arranca, el siguiente intento lo crea otra vez
    this.ready ??= new Promise((resolve, reject) => {
      const url = new URL('worker.js', import.meta.url);
      if (this.sim) url.searchParams.set('sim', new URL(this.sim, location.href));
      const worker = this.worker = new Worker(url, {type: 'module'});
      const fail = (text) => {
        worker.terminate();
        this.ready = null;
        const e = failure('failed', `The radio could not start: ${text}`);
        reject(e);
        for (const w of this.waiting.splice(0)) w.reject(e);
      };
      worker.onerror = (e) => fail(e.message);
      worker.onmessage = ({data}) => {
        if (data.ready) resolve();
        else if (data.fatal) fail(data.fatal);
        else if (data.log) this.on.log(data.log);
        else if (data.picture) {
          if (!data.picture.shot) worker.postMessage({taken: true});
          this.on.picture(data.picture);
        } else if (data.event) this.#event(data.event);
      };
    });
    return this.ready;
  }

  #event(json) {
    const e = JSON.parse(json);
    this.on.event(e, json);
    if (e.ev !== 'reply') return;
    const w = this.waiting.shift();
    if (e.ok) w.resolve(e.text);
    else w.reject(failure('failed', e.text));
  }

  command(cmd) {
    this.on.log(`> ${cmd}`);
    this.worker.postMessage({cmd});
    return new Promise((resolve, reject) => this.waiting.push({resolve, reject}));
  }

  // Tras pasar a USB 3 el adaptador se desconecta y vuelve. Si el navegador lo toma por otro, hay que elegirlo otra vez
  #back(ms) {
    return new Promise((resolve) => {
      const end = (ok) => { clearTimeout(timer); navigator.usb.removeEventListener('connect', on); resolve(ok); };
      const on = (e) => { if (isAdapter(e.device)) end(true); };
      const timer = setTimeout(() => end(false), ms);
      navigator.usb.addEventListener('connect', on);
    });
  }

  // Abrir el adaptador: el que ya tiene permiso o, con ask y el gesto del usuario, el que elija. stage('usb3' |
  // 'starting') dice por donde va. isolate: lo que hacer si la pagina no esta aislada (sin eso no hay hilos)
  async connect({ask, stage, isolate}) {
    if (!this.sim) {
      if (!navigator.usb) throw failure('unsupported', 'This browser has no WebUSB');
      if (!(await paired())) {
        if (!ask || !navigator.userActivation.isActive) throw failure('notfound', 'No adapter');
        try {
          await navigator.usb.requestDevice({filters: ADAPTERS});
        } catch (e) {
          throw failure(e.name === 'NotFoundError' ? 'notfound' : 'failed', e.message);
        }
      }
    }
    if (!crossOriginIsolated) await isolate(ask);
    await this.start();
    if (!this.sim) {
      stage('usb3');
      const back = this.#back(8000);
      if ((await this.command('usb3')) === 'requested' && !(await back && await paired()))
        throw failure('failed', 'The adapter came back as a new device: press Connect and choose it again');
    }
    stage('starting');
    return this.command('open');
  }
}

// Cada vez que se enchufa un adaptador que ya tiene permiso
export function onPlugged(plugged) {
  navigator.usb?.addEventListener('connect', (e) => { if (isAdapter(e.device)) plugged(); });
}
