// Las lecturas del flujo por WebUSB (el contrato, en wifi-sdr src/bulkin_js.h): siempre `depth` transferIn() en el
// extremo 4, y cada paquete a su hueco del anillo. Deriva del worker de kepyur y de web/site/wsdr_bulkin.js de
// wifi-sdr (GPL-2.0).
//
// Chrome en Windows hace dos cosas que rompian el flujo (visto el 2026-12-24 con el adaptador: "trailer seq 51 != 0",
// "stray bank" y reinicios sin parar):
// - confirma lecturas fuera de orden (medido por wifi-sdr: 1 de cada 500). Acaban en el orden en que se pidieron, asi
//   que se entregan solo desde la mas antigua;
// - no corta las que esperan al soltar la interfaz: se llevarian los primeros paquetes del arranque siguiente. Son de
//   ese arranque, y no se piden de mas.
export function bulkReader(getModule, openedDevice, log) {
  let run = null;      // el arranque en marcha
  let starting = null; // el ultimo pedido (o parada): uno nuevo deja sin efecto al que aun espera el adaptador
  let reads = [];      // las pedidas y sin entregar, la mas antigua primero
  let keeps = false;   // este navegador no las corta: no esperarlas en cada parada

  const deliver = () => {
    while (reads[0]?.done) {
      const r = reads.shift();
      run?.take(r);  // sin arranque en marcha, es de uno anterior: se tira
    }
  };
  const post = (dev, bytes) => {
    const r = {dev, run, done: false};
    reads.push(r);
    const end = (what) => { Object.assign(r, what, {done: true}); deliver(); };
    dev.transferIn(4, bytes).then((res) => end({res}), (error) => end({error}));
  };

  async function start(ctl, done, len, status, buf, ring, depth, slot) {
    const {HEAP32: i32, HEAPU8: u8} = getModule();
    const mine = {};
    run = null;
    starting = mine;
    const dev = await openedDevice();
    if (starting !== mine) return;
    let n = 0;
    const put = (bytes, st) => {
      const k = n++ % ring;
      if (bytes) u8.set(bytes, buf + k * slot);
      i32[(len >> 2) + k] = bytes ? bytes.length : 0;
      i32[(status >> 2) + k] = st;
      Atomics.store(i32, (done >> 2) + k, 1);
      Atomics.notify(i32, (done >> 2) + k);
    };
    if (!dev) return put(null, 1);
    let failed = false;
    mine.take = (r) => {
      if (failed) return;
      const ok = r.res?.status === 'ok';
      if (ok) {
        put(new Uint8Array(r.res.data.buffer, r.res.data.byteOffset, r.res.data.byteLength), 0);
      } else if (r.run === mine) {  // la de un arranque anterior que falla no dice nada de este: se pide otra
        failed = true;
        log(`bulk-IN: ${r.error ?? r.res.status}`);
        return put(null, 1);
      }
      post(dev, slot);
    };
    run = mine;
    reads = reads.filter((r) => r.dev === dev);
    while (reads.length < depth) post(dev, slot);
  }

  const pending = () => reads.some((r) => !r.done);
  async function stop(ctl) {
    const mine = starting = {};
    run = null;
    const dev = await openedDevice();
    if (dev && !keeps && pending() && starting === mine) {
      try {  // WebUSB no cancela una lectura; soltar la interfaz las corta todas (menos en Windows)
        await dev.releaseInterface(0);
        await dev.claimInterface(0);
      } catch (e) {
        log(`bulk-IN abort: ${e}`);
      }
      const t0 = performance.now();
      while (pending() && performance.now() - t0 < 400) await new Promise((r) => setTimeout(r, 1));
      if (pending() && starting === mine) {
        keeps = true;
        log('bulk-IN: this browser keeps the stopped reads; the next run goes on with them');
      }
    }
    // siempre: el hilo del flujo lo espera para soltar su memoria
    const {HEAP32: i32} = getModule();
    Atomics.store(i32, ctl >> 2, 1);
    Atomics.notify(i32, ctl >> 2);
  }
  return {start, stop};
}
