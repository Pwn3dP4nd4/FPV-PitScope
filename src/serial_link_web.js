// El puerto serie del ESP32-C5 en el navegador, para WebSerialLink (src/serial_link_web.cpp, que lo llama desde
// EM_JS). Se enlaza con --pre-js: lo de aqui queda en el ambito del modulo de Emscripten.
//
// Dos caminos con la misma forma (transporte: usbId, read() -> bytes o null al cerrarse, write(bytes), close()):
//   - Web Serial (Chrome y Edge de escritorio): el sistema ya tiene el driver CDC.
//   - WebUSB (Android): Chrome para Android tiene Web Serial, pero su selector no ve el USB del C5 (medido: Pixel 10,
//     Chrome 158, "no se han podido encontrar dispositivos compatibles"); por WebUSB si se ve y se habla CDC-ACM
//     directamente.
// Al abrir: la placa ya autorizada, sin preguntar (Web Serial y luego WebUSB); si no hay, con un gesto del usuario,
// el selector: el de WebUSB en Android, el de Web Serial en los demas.

var kpSerial = (() => {
  // el resultado de abrir, como lo espera serial_link_web.cpp
  const OK = 0, NOT_FOUND = 1, UNSUPPORTED = 2, FAILED = 3;
  const live = {};  // los transportes abiertos, por id del enlace
  const android = /Android/i.test(navigator.userAgent);

  const usbIdOf = (vid, pid) => ((vid || 0) << 16) | (pid || 0);

  // --- la pantalla encendida (Screen Wake Lock) mientras haya una placa abierta ---
  // En la pista el movil se deja quieto midiendo durante horas: si la pantalla se apaga, se bloquea y la pagina deja
  // de medir. El navegador la suelta al ocultar la pagina: al volver a verla se pide otra vez. Un solo pedido a la vez
  // (busy); al acabar, se mira de nuevo por si algo cambio mientras tanto
  const awake = (() => {
    let lock = null, busy = false;
    const wanted = () => Object.keys(live).length > 0 && document.visibilityState === 'visible';
    async function sync() {
      if (!('wakeLock' in navigator) || busy) return;
      busy = true;
      try {
        for (;;) {
          const held = !!lock && !lock.released;
          if (wanted() === held) break;
          if (held) {
            const l = lock;
            lock = null;
            await l.release();
          } else {
            lock = await navigator.wakeLock.request('screen');
          }
        }
      } catch (e) {  // denegado (p. ej. con poca bateria): se sigue sin el
        console.warn('wake lock:', e);
      } finally {
        busy = false;
      }
    }
    document.addEventListener('visibilitychange', sync);
    return sync;
  })();

  // --- Web Serial ---
  function serialTransport(port) {
    const info = port.getInfo();
    let reader, writer;
    return {
      usbId: usbIdOf(info.usbVendorId, info.usbProductId),
      async open() {
        // CDC: la velocidad no cuenta. bufferSize: Chrome lee como mucho eso de cada vez, y por defecto son 255
        // bytes; con el video comprimido del C5 (~770 kB/s) serian ~3000 lecturas por segundo, cada una un aviso a la
        // app, y la web no daba abasto (imagen rota y con poco detalle). 1 MiB: mas de 1 s de video de margen
        await port.open({baudRate: 115200, bufferSize: 1 << 20});
        reader = port.readable.getReader();
        writer = port.writable.getWriter();
      },
      async read() {
        const {value, done} = await reader.read();
        return done ? null : value;
      },
      write(bytes) { return writer.write(bytes); },  // en orden: el writer los encola
      setLines(dtr, rts) { return port.setSignals({dataTerminalReady: dtr, requestToSend: rts}); },
      async close() {  // lo escrito sale antes (writer.close espera), luego el puerto
        try { await reader.cancel(); } catch (e) {}
        try { reader.releaseLock(); } catch (e) {}
        try { await writer.close(); } catch (e) {}
        try { await port.close(); } catch (e) {}
      },
    };
  }

  // --- WebUSB, CDC-ACM ---
  // La interfaz de datos (clase 0x0A) con sus dos endpoints bulk, y la de control (clase 0x02) para DTR/RTS
  function cdcInterfaces(configuration) {
    let control = null, data = null;
    for (const itf of configuration.interfaces) {
      const alt = itf.alternates[0];
      if (alt.interfaceClass === 0x02 && control === null) control = itf.interfaceNumber;
      if (alt.interfaceClass !== 0x0a || data) continue;
      const bulk = (dir) => alt.endpoints.find((e) => e.type === 'bulk' && e.direction === dir);
      if (bulk('in') && bulk('out')) data = {number: itf.interfaceNumber, in: bulk('in'), out: bulk('out')};
    }
    return data ? {control, data} : null;
  }

  function usbTransport(device) {
    let cdc, queue = Promise.resolve();
    return {
      usbId: usbIdOf(device.vendorId, device.productId),
      async open() {
        await device.open();
        if (!device.configuration) await device.selectConfiguration(1);
        cdc = cdcInterfaces(device.configuration);
        if (!cdc) throw new Error('the board has no USB serial (CDC) interface');
        if (cdc.control !== null) await device.claimInterface(cdc.control);
        if (cdc.data.number !== cdc.control) await device.claimInterface(cdc.data.number);
        // DTR=1, RTS=0, como el polyfill de Google (lo que se probo en el movil). En el ESP32, RTS=1 con DTR=0
        // reinicia la placa: nunca esa combinacion
        if (cdc.control !== null)
          await device.controlTransferOut({requestType: 'class', recipient: 'interface', request: 0x22,
                                           value: 0x01, index: cdc.control});
      },
      setLines(dtr, rts) {  // SET_CONTROL_LINE_STATE: bit 0 DTR, bit 1 RTS
        if (cdc.control === null) return Promise.resolve();
        return device.controlTransferOut({requestType: 'class', recipient: 'interface', request: 0x22,
                                          value: (dtr ? 1 : 0) | (rts ? 2 : 0), index: cdc.control});
      },
      async read() {
        for (;;) {
          const r = await device.transferIn(cdc.data.in.endpointNumber, 16384);
          if (r.status === 'stall') { await device.clearHalt('in', cdc.data.in.endpointNumber); continue; }
          if (r.data && r.data.byteLength) return new Uint8Array(r.data.buffer, r.data.byteOffset, r.data.byteLength);
        }
      },
      write(bytes) {  // en orden: cada envio espera al anterior, aunque uno falle (el fallo va a quien escribe)
        const sent = queue.then(() => device.transferOut(cdc.data.out.endpointNumber, bytes)).then((r) => {
          if (r.status !== 'ok' || r.bytesWritten !== bytes.length)
            throw new Error(`USB ${r.status}, ${r.bytesWritten} of ${bytes.length} bytes`);
        });
        queue = sent.catch(() => {});
        return sent;
      },
      async close() {
        try { await queue; } catch (e) {}
        try { await device.close(); } catch (e) {}  // suelta las interfaces y corta el transferIn pendiente
      },
    };
  }

  // --- elegir ---
  // La placa ya autorizada (sin preguntar); null si no hay
  async function granted(vid) {
    if ('serial' in navigator) {
      const port = (await navigator.serial.getPorts()).find((p) => p.getInfo().usbVendorId === vid);
      if (port) return serialTransport(port);
    }
    if ('usb' in navigator) {
      const dev = (await navigator.usb.getDevices()).find((d) => d.vendorId === vid);
      if (dev) return usbTransport(dev);
    }
    return null;
  }

  // El selector del navegador (necesita el gesto del usuario); en Android, el de WebUSB
  async function choose(vid) {
    if ('usb' in navigator && (android || !('serial' in navigator)))
      return usbTransport(await navigator.usb.requestDevice({filters: [{vendorId: vid}]}));
    return serialTransport(await navigator.serial.requestPort({filters: [{usbVendorId: vid}]}));
  }

  const text = (e) => new TextEncoder().encode(String(e && e.message ? e.message : e));

  // Abrir y leer hasta que se cierre o se pierda. send(tipo, bytes, resultado, usbId): tipos en el orden de
  // WebSerialLink::Event (0 abierto, 1 datos, 2 perdido)
  async function open(id, vid, mayAsk, send) {
    if (!('serial' in navigator) && !('usb' in navigator)) return send(0, null, UNSUPPORTED, 0);
    let t;
    try {
      t = await granted(vid);
      if (!t) {
        // sin pedirlo o sin gesto (al abrir la pagina), sin preguntar: lo hara el clic de Conectar
        if (!mayAsk) return send(0, null, NOT_FOUND, 0);
        if (navigator.userActivation && !navigator.userActivation.isActive) return send(0, null, NOT_FOUND, 0);
        t = await choose(vid);
      }
    } catch (e) {
      return send(0, text(e), e && e.name === 'NotFoundError' ? NOT_FOUND : FAILED, 0);  // NotFound: no eligio
    }
    try {
      await t.open();
    } catch (e) {
      try { await t.close(); } catch (e2) {}
      return send(0, text(e), FAILED, t.usbId);
    }
    const st = live[id] = {t, closing: false};
    awake();
    send(0, null, OK, t.usbId);
    try {
      for (;;) {
        const bytes = await t.read();
        if (bytes === null) break;
        if (bytes.length) send(1, bytes, 0, 0);
      }
    } catch (e) {
      if (!st.closing) send(2, text(e), 0, 0);  // desenchufada
      return;
    }
    if (!st.closing) send(2, text('closed'), 0, 0);
  }

  // La placa ya autorizada que se enchufa: el navegador lo avisa (Web Serial en navigator.serial, con el evento
  // saliendo de la placa; WebUSB en navigator.usb), solo de las que ya se eligieron alguna vez. Sin esto, tras
  // desenchufarla habia que pulsar Conectar otra vez
  function watch(vid, plugged) {
    if ('serial' in navigator)
      navigator.serial.addEventListener('connect', (e) => {
        const port = e.port || e.target;
        if (port && port.getInfo && port.getInfo().usbVendorId === vid) plugged();
      });
    if ('usb' in navigator)
      navigator.usb.addEventListener('connect', (e) => { if (e.device && e.device.vendorId === vid) plugged(); });
  }

  // Lo que no se puede escribir, al log (la consola, en la web): antes se perdia sin decir nada, y una orden perdida
  // (p. ej. un STOP) deja la placa en otro estado sin que se sepa por que
  function write(id, bytes) {
    const st = live[id];
    if (!st) return;
    st.t.write(bytes).catch((e) => { if (!st.closing) console.warn('c5: escritura perdida:', e && e.message || e); });
  }

  // Reiniciar la placa en modo normal (SerialLink::resetBoard): DTR bajo, RTS 100 ms y suelto. Nunca DTR alto al
  // soltar RTS: el C5 se quedaria esperando firmware
  async function reset(id) {
    const st = live[id];
    if (!st) return;
    try {
      await st.t.setLines(false, true);
      await new Promise((r) => setTimeout(r, 100));
      await st.t.setLines(false, false);
    } catch (e) {}
  }

  function close(id) {  // sin esperar
    const st = live[id];
    if (!st) return;
    delete live[id];
    st.closing = true;
    st.t.close();
    awake();
  }

  // El adaptador (radio_port_web.js), abierto o no: tambien mantiene la pantalla encendida
  function keepAwake(what, on) {
    if (on) live[what] = {};
    else delete live[what];
    awake();
  }

  return {open, write, close, reset, watch, keepAwake, cdcInterfaces};
})();
