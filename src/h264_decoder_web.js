// El decodificador H.264 del navegador (WebCodecs), para H264Decoder en la web (src/h264_decoder_web.cpp, que lo llama
// desde EM_JS). Se enlaza con --pre-js: lo de aqui queda en el ambito del modulo de Emscripten.
//
// Cada campo que entra da un aviso, send(key, nv12 o null), cuando el navegador lo tiene hecho: null si no se pudo.

var kpH264 = (() => {
  const live = {};  // los decodificadores abiertos, por id

  const supported = () => typeof VideoDecoder === 'function' && typeof EncodedVideoChunk === 'function';

  // El puente empieza cada imagen entera por su SPS (00 00 00 01 67): de ahi salen el perfil y el nivel que pide
  // WebCodecs. Vacio: un campo predicho del anterior
  function codecOf(bytes) {
    const at = bytes[2] === 1 ? 3 : 4;
    if (bytes.length < at + 4 || bytes[0] || bytes[1] || bytes[at - 1] !== 1 || (bytes[at] & 31) !== 7) return '';
    return 'avc1.' + [1, 2, 3].map((k) => bytes[at + k].toString(16).padStart(2, '0')).join('');
  }

  // Los planos tal cual: con copyTo en RGB el navegador supondria los niveles de la television (16-235), y los del P4
  // van de 0 a 255. Solo los formatos en que da un campo de estos; otro (o ninguno: la imagen se quedo en la grafica),
  // no
  async function nv12Of(frame, width, height) {
    const r = frame.visibleRect;
    if (!r || r.width !== width || r.height !== height || !['I420', 'NV12'].includes(frame.format)) return null;
    const from = new Uint8Array(frame.allocationSize()), planes = await frame.copyTo(from);
    const out = new Uint8Array(width * height * 3 / 2);
    const rows = (plane, n, to) => {
      for (let y = 0; y < n; y++)
        out.set(from.subarray(plane.offset + y * plane.stride).subarray(0, width), to + y * width);
    };
    rows(planes[0], height, 0);
    if (frame.format === 'NV12') {
      rows(planes[1], height / 2, width * height);
      return out;
    }
    for (let y = 0, to = width * height; y < height / 2; y++) {
      let u = planes[1].offset + y * planes[1].stride, v = planes[2].offset + y * planes[2].stride;
      for (let x = 0; x < width; x += 2) { out[to++] = from[u++]; out[to++] = from[v++]; }
    }
    return out;
  }

  function open(id, width, height, send) { live[id] = {width, height, send, waiting: new Set(), decoder: null}; }

  function answer(st, key, nv12) {
    if (st.waiting.delete(key)) st.send(key, nv12);
  }

  // Lo que esperaba, perdido; el siguiente campo entero abre otro decodificador
  function broken(st, decoder, error) {
    if (st.decoder !== decoder) return;  // de uno anterior
    console.warn('h264:', error && error.message || error);
    st.decoder = null;
    for (const key of [...st.waiting]) answer(st, key, null);
  }

  function start(st, codec) {
    const d = new VideoDecoder({
      output: async (frame) => {
        let nv12 = null;
        try {
          nv12 = await nv12Of(frame, st.width, st.height);
        } catch (e) {
          console.warn('h264:', e.message);
        } finally {
          frame.close();
        }
        answer(st, frame.timestamp, nv12);
      },
      error: (e) => broken(st, d, e),
    });
    d.configure({codec, codedWidth: st.width, codedHeight: st.height, optimizeForLatency: true});
    return d;
  }

  function decode(id, key, bytes) {
    const st = live[id];
    if (!st) return;
    st.waiting.add(key);
    const codec = codecOf(bytes);
    try {
      if (!st.decoder && codec) st.decoder = start(st, codec);
      if (!st.decoder) return answer(st, key, null);
      st.decoder.decode(new EncodedVideoChunk({type: codec ? 'key' : 'delta', timestamp: key, data: bytes}));
    } catch (e) {
      broken(st, st.decoder, e);
      answer(st, key, null);
    }
  }

  function close(id) {
    const st = live[id];
    delete live[id];
    if (!st) return;
    st.waiting.clear();
    const d = st.decoder;
    st.decoder = null;
    if (d && d.state !== 'closed') d.close();
  }

  return {supported, open, decode, close};
})();
