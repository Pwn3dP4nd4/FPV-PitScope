// Instalador del firmware pitscope-c5 en un ESP32-C5, desde el navegador (Web Serial: Chrome o Edge de un ordenador).
// Lo empaqueta scripts/package-web.sh en dist/web/c5-firmware/ con el firmware de una release del fork
// (fw/manifest.json y sus imagenes) y esptool-js (esptool.js, de Espressif, third_party/esptool-js).
//
// Lo que se escribe es la release tal cual: cada imagen se comprueba con su SHA256 del manifiesto antes de escribir y,
// escrita, la placa calcula su MD5 y se compara con el del manifiesto. Modo, frecuencia y tamano de flash en "keep":
// esptool-js no toca la cabecera del bootloader (si la tocara, el MD5 ya no seria el de la release).
//
// Las funciones puras (texto, manifiesto, comprobaciones) se exportan para c5-installer-test.

export const kEspressifVid = 0x303a;  // el USB nativo del C5 (USB Serial/JTAG)
export const kChip = 'ESP32-C5';

const kTexts = {
  en: {
    title: 'Install the pitscope-c5 firmware on an ESP32-C5',
    intro: 'The firmware of FPV-PitScope for the ESP32-C5 board: analyzer, scan and analog video (compressed, ' +
      'with colour). Connect the board by its native USB port.',
    version: 'Firmware {v}',
    noSerial: 'This browser cannot talk to the board (no Web Serial): open this page in Chrome or Edge on a computer.',
    badManifest: 'The firmware files of this page are damaged: {e}',
    backup: 'Download a backup of the whole flash first (about 1 minute for 8 MB)',
    install: 'Connect and install',
    connecting: 'Connecting… (if the board does not answer, hold BOOT while plugging it in)',
    chip: 'Board: {c}',
    wrongChip: 'This board is a {c}, not an ESP32-C5: nothing was written.',
    reading: 'Backup: {p} %',
    saved: 'Backup saved as {f}.',
    writing: 'Writing {f}: {p} %',
    done: 'Done: pitscope-c5 {v} is installed and the board restarted. Open FPV-PitScope and connect.',
    failed: 'It did not work: {e}. Unplug the board, plug it in again and retry.',
    cancelled: 'No board was chosen.',
    back: 'Back to FPV-PitScope',
    source: 'Source code and releases',
  },
  es: {
    title: 'Instalar el firmware pitscope-c5 en un ESP32-C5',
    intro: 'El firmware de FPV-PitScope para la placa ESP32-C5: analizador, escaneo y vídeo analógico (comprimido, ' +
      'en color). Conecta la placa por su USB nativo.',
    version: 'Firmware {v}',
    noSerial: 'Este navegador no puede hablar con la placa (no tiene Web Serial): abre esta página en Chrome o Edge ' +
      'de un ordenador.',
    badManifest: 'Los ficheros del firmware de esta página están dañados: {e}',
    backup: 'Descargar antes una copia de toda la flash (cerca de 1 minuto para 8 MB)',
    install: 'Conectar e instalar',
    connecting: 'Conectando… (si la placa no contesta, mantén BOOT pulsado al enchufarla)',
    chip: 'Placa: {c}',
    wrongChip: 'Esta placa es un {c}, no un ESP32-C5: no se ha escrito nada.',
    reading: 'Copia: {p} %',
    saved: 'Copia guardada como {f}.',
    writing: 'Escribiendo {f}: {p} %',
    done: 'Hecho: pitscope-c5 {v} está instalado y la placa se ha reiniciado. Abre FPV-PitScope y conecta.',
    failed: 'No ha funcionado: {e}. Desenchufa la placa, vuelve a enchufarla y reinténtalo.',
    cancelled: 'No se ha elegido ninguna placa.',
    back: 'Volver a FPV-PitScope',
    source: 'Código fuente y versiones',
  },
};

// Los textos en el idioma del navegador (espanol o, si no, ingles), con {x} sustituidos
export function texts(language) {
  const t = kTexts[String(language || '').toLowerCase().startsWith('es') ? 'es' : 'en'];
  return (key, values = {}) => t[key].replace(/\{(\w+)\}/g, (_, k) => String(values[k] ?? ''));
}

// Lo que se escribe, leido de fw/manifest.json (tools/espsoup_release.py del fork): version, ajustes de flash y las
// partes con su direccion, tamano, SHA256 y MD5. Lanza un Error si falta algo o no cuadra.
export function readManifest(m) {
  const v = m && m.variants && m.variants.esp32c5;
  if (!v || v.chip !== kChip) throw new Error('no ESP32-C5 variant');
  if (typeof v.version !== 'string' || !v.version) throw new Error('no version');
  if (!Array.isArray(v.parts) || !v.parts.length) throw new Error('no images');
  const parts = v.parts.map((p) => {
    if (typeof p.name !== 'string' || !/^[A-Za-z0-9][A-Za-z0-9_.-]*\.bin$/.test(p.name)) throw new Error('bad name');
    if (!Number.isInteger(p.offset) || p.offset < 0 || !Number.isInteger(p.size) || p.size <= 0)
      throw new Error('bad offset or size: ' + p.name);
    // esptool-js rellena cada imagen hasta un multiplo de 4 antes de calcular su MD5: asi es la misma que la release
    if (p.size % 4) throw new Error('size not a multiple of 4: ' + p.name);
    if (!/^[0-9a-f]{64}$/.test(p.sha256) || !/^[0-9a-f]{32}$/.test(p.md5)) throw new Error('bad hashes: ' + p.name);
    return {name: p.name, offset: p.offset, size: p.size, sha256: p.sha256, md5: p.md5};
  });
  const sorted = [...parts].sort((a, b) => a.offset - b.offset);
  for (let i = 1; i < sorted.length; i++)
    if (sorted[i].offset < sorted[i - 1].offset + sorted[i - 1].size) throw new Error('overlapping images');
  if (new Set(parts.map((p) => p.size)).size !== parts.length) throw new Error('two images of the same size');
  return {version: v.version, parts};
}

export function hex(buffer) {
  return [...new Uint8Array(buffer)].map((b) => b.toString(16).padStart(2, '0')).join('');
}

// Las imagenes de las partes (fetchBytes(nombre) -> Uint8Array), cada una con su tamano y su SHA256. Lanza un Error si
// alguna no es la de la release.
export async function loadImages(parts, fetchBytes) {
  const out = [];
  for (const p of parts) {
    const data = await fetchBytes(p.name);
    if (data.length !== p.size) throw new Error(`${p.name}: ${data.length} bytes instead of ${p.size}`);
    const sum = hex(await crypto.subtle.digest('SHA-256', data));
    if (sum !== p.sha256) throw new Error(`${p.name}: SHA256 does not match`);
    out.push({data, address: p.offset});
  }
  return out;
}

// El MD5 de la release de una imagen, por su tamano (unico en el manifiesto): lo que esptool-js compara con el que
// calcula la placa tras escribirla
export function md5BySize(parts) {
  const bySize = new Map(parts.map((p) => [p.size, p.md5]));
  return (image) => {
    const md5 = bySize.get(image.length);
    if (!md5) throw new Error('unexpected image of ' + image.length + ' bytes');
    return md5;
  };
}

// Arranca lo grabado, con un pulso de RTS. El after('hard_reset') de esptool-js 0.7.1 solo lo suelta: sin activarlo
// antes, el chip se queda en el modo de grabacion (visto en la WTDKP4C5-S1)
export async function restartChip(loader) {
  await loader.transport.setRTS(true);
  await new Promise((r) => setTimeout(r, 200));
  await loader.transport.setRTS(false);
}

export function backupName(date = new Date()) {
  const d = date.toISOString().replace(/[-:]/g, '').replace(/\..*/, '').replace('T', '-');
  return `esp32c5-backup-${d}.bin`;
}
