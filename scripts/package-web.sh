#!/usr/bin/env bash
# Empaqueta la version web (lo que compilan scripts/build-wasm.sh en build/wasm y scripts/build-web-radio.sh en
# build/web-radio) en dist/web, lista para servir como estatica (GitHub Pages): la pagina de web/, el manifiesto, los
# iconos y el service worker con su lista de ficheros.
#   scripts/package-web.sh [carpeta de build/wasm] [salida]
# Para probarla: python3 -m http.server -d dist/web 8000 y abrir http://localhost:8000 en Chrome o Edge (Web Serial
# y el service worker piden https o localhost).
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${1:-$ROOT/build/wasm}
OUT=${2:-$ROOT/dist/web}
for f in FPV-PitScope.js FPV-PitScope.wasm qtloader.js; do
    [ -f "$BUILD/$f" ] || { echo "Falta $BUILD/$f: compila antes con scripts/build-wasm.sh" >&2; exit 1; }
done
RADIO=$ROOT/build/web-radio/site
[ -f "$RADIO/fpv-radio.wasm" ] || { echo "Falta $RADIO: compila antes con scripts/build-web-radio.sh" >&2; exit 1; }

rm -rf "$OUT"
mkdir -p "$OUT/icons"
cp "$BUILD"/FPV-PitScope.js "$BUILD"/FPV-PitScope.wasm "$BUILD"/qtloader.js "$OUT/"
cp "$ROOT"/web/index.html "$ROOT"/web/manifest.webmanifest "$OUT/"
# lo que ocupa el .wasm, para la barra de carga: GitHub Pages lo sirve comprimido y su Content-Length no lo dice
sed -i "s/__WASM_BYTES__/$(wc -c < "$OUT/FPV-PitScope.wasm" | tr -d ' ')/" "$OUT/index.html"
cp "$ROOT"/assets/icons/app-{64,256,512,maskable-512}.png "$OUT/icons/"
# la radio del adaptador (src/radio_port_web.js la busca ahi): sin la pagina de pruebas ni el receptor simulado
mkdir -p "$OUT/radio"
cp "$RADIO"/{link,worker,adapters,wsdr_bulkin,fpv-radio}.js "$RADIO/fpv-radio.wasm" "$OUT/radio/"
# las capturas que muestra Android al instalarla (las saca scripts/web-offline-test.py con SHOTS=web/screenshots)
mkdir -p "$OUT/screenshots"
cp "$ROOT"/web/screenshots/{narrow,wide}.png "$OUT/screenshots/"

# El instalador del firmware del C5 (web/c5-firmware): su pagina, esptool-js y la release fijada en
# scripts/c5-firmware.env, bajada una vez a build/c5-firmware/<etiqueta> y comprobada (su SHA256SUMS con el hash fijado,
# cada fichero con SHA256SUMS). Asi la web lo tiene sin red y sin depender de las cabeceras CORS de GitHub
. "$ROOT/scripts/c5-firmware.env"
FW="$ROOT/build/c5-firmware/$C5_FIRMWARE_TAG"
pinned() { (cd "$FW" 2>/dev/null && echo "$C5_FIRMWARE_SUMS_SHA256  SHA256SUMS" | sha256sum -c --quiet - 2>/dev/null); }
if ! (pinned && cd "$FW" && sha256sum -c --quiet SHA256SUMS 2>/dev/null); then
    rm -rf "$FW" && mkdir -p "$FW"
    base="https://github.com/$C5_FIRMWARE_REPO/releases/download/$C5_FIRMWARE_TAG"
    curl -fsSL -o "$FW/SHA256SUMS" "$base/SHA256SUMS"
    pinned || { echo "SHA256SUMS de $C5_FIRMWARE_TAG no es el fijado en scripts/c5-firmware.env" >&2; exit 1; }
    for f in $(awk '{print $2}' "$FW/SHA256SUMS"); do curl -fsSL -o "$FW/$f" "$base/$f"; done
    (cd "$FW" && sha256sum -c --quiet SHA256SUMS)
fi
mkdir -p "$OUT/c5-firmware/fw"
cp "$ROOT"/web/c5-firmware/index.html "$ROOT"/web/c5-firmware/installer.js "$OUT/c5-firmware/"
cp "$ROOT"/third_party/esptool-js/esptool.js "$OUT/c5-firmware/"
cp "$ROOT"/third_party/esptool-js/LICENSE "$OUT/c5-firmware/esptool-js-LICENSE.txt"
# lo que lee el instalador (manifest.json y las imagenes) y lo que dice de donde sale (README.md, con el commit
# del codigo, y SHA256SUMS); flash_args sobra
cp "$FW"/manifest.json "$FW"/SHA256SUMS "$FW"/README.md "$FW"/*.bin "$OUT/c5-firmware/fw/"

# La version: un resumen de todos los ficheros. Cambia con cualquier cambio (tambien sin commit), y asi el service
# worker es otro, se instala y guarda los nuevos en su propia cache
cd "$OUT"
FILES=$(find . -type f | sed 's|^\./||' | LC_ALL=C sort)
BUILD_ID=$(sha256sum $FILES | sha256sum | cut -c1-12)
# y cada carpeta con index.html por su nombre ("./", "c5-firmware/"): es lo que pide el navegador al abrirla
LIST=$(printf '"./"'; for f in $FILES; do
    printf ', "%s"' "$f"
    case $f in */index.html) printf ', "%s/"' "${f%/index.html}" ;; esac
done)
sed -e "s|__BUILD__|$BUILD_ID|" -e "s|__FILES__|[$LIST]|" "$ROOT/web/sw.js" > sw.js
echo "dist/web: version $BUILD_ID, $(du -sh . | cut -f1)"
