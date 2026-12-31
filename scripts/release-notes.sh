#!/usr/bin/env bash
# Notas de la release de una etiqueta: docs/release-notes/<etiqueta>.md (escritas a mano en la PR que sube la version:
# "## What's new in vX" y "## Novedades de vX", cada punto «**Titulo.** frase para el usuario» y uno ultimo con lo
# probado; lo que falta por probar va en la PR, no aqui) y, debajo, como instalarla. La app ensena este texto entero en «Novedades» del aviso de version.
# Sale con error si faltan: sin ellas la release saldria con una lista de PR (lo que daba --generate-notes).
#   scripts/release-notes.sh v0.21.0 [propietario/repo]   (las notas, por la salida)
#   scripts/release-notes.sh --check                      (que esten las de la version de CMakeLists.txt)
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
if [ "${1:-}" = --check ]; then
  version=$(sed -nE 's/^project\(FPV-PitScope VERSION ([0-9.]+).*/\1/p' "$ROOT/CMakeLists.txt")
  set -- "v$version"
  check=1
fi
tag=${1:?uso: scripts/release-notes.sh <etiqueta> [propietario/repo] | --check}
repo=${2:-Pwn3dP4nd4/FPV-PitScope}
notes="$ROOT/docs/release-notes/$tag.md"
if ! grep -q "^## What's new in $tag\$" "$notes" 2>/dev/null || ! grep -q "^## Novedades de $tag\$" "$notes"; then
  echo "Faltan las notas de $tag: docs/release-notes/$tag.md, con \"## What's new in $tag\" y" \
       "\"## Novedades de $tag\" (como docs/release-notes/v0.20.0.md)" >&2
  exit 1
fi
[ -n "${check:-}" ] && { echo "notas de $tag: ok"; exit 0; }
cat "$notes"
cat <<NOTES

**English** — **Windows 10/11 x64:** unzip and double-click \`FPV-PitScope.exe\`. The first time, install the adapter's WinUSB driver from the app (File > Install adapter driver; [README](https://github.com/$repo/blob/main/README.md#windows-1011), step 3). **Linux x64:** binary that needs the system's Qt 6 and libusb, and the ffmpeg program to record video (any version), plus the udev rule from the README.

**Español** — **Windows 10/11 x64:** descomprime y abre \`FPV-PitScope.exe\` con doble clic. La primera vez, instala el driver WinUSB del adaptador desde la app (Archivo > Instalar driver del adaptador; [README](https://github.com/$repo/blob/main/README.es.md#windows-1011), paso 3). **Linux x64:** binario que necesita Qt 6 y libusb del sistema, y el programa ffmpeg para grabar vídeo (cualquier versión), y la regla udev del README.
NOTES
