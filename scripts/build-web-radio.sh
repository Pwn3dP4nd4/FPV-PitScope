#!/usr/bin/env bash
# Compila la radio (fpv::Radio, el RTL8812BU por WebUSB) para el navegador en build/web-radio (web/radio).
#   scripts/build-web-radio.sh            la pagina de pruebas, en build/web-radio/site
#   scripts/build-web-radio.sh --tests    ademas, las pruebas sin adaptador (scripts/radio-sim-test.sh
#                                         build/web-radio/wasm y scripts/web-radio-test.mjs)
# Para abrirla: node third_party/kepyur/web/serve.mjs 8080 build/web-radio/site
#   http://localhost:8080/index.html en Chrome o Edge
# (ese servidor pone las cabeceras COOP/COEP que piden los hilos; la app web aun no la usa).
# ALT_KEPYUR=<arbol de kepyur con otro wifi-sdr>: compila ademas la radio con ese, para compararlas en la pagina.
# Necesita el Emscripten de scripts/build-wasm.sh (EMSDK, por defecto ~/emsdk), los binutils MIPS (como
# scripts/build.sh), cmake, ninja, pkg-config y xxd. En Windows, desde la consola MSYS2 UCRT64.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
TESTS=()
case "${1:-}" in
  '') ;;
  --tests) TESTS=(radio_sim radio_stream_test digital_scan_test hdz_watch_test web_halt_test) ;;
  *) echo "uso: $0 [--tests]" >&2; exit 2 ;;
esac
EMSDK=${EMSDK:-$HOME/emsdk}
[ -f "$EMSDK/emsdk_env.sh" ] || { echo "Falta emsdk en $EMSDK (EMSDK=...)" >&2; exit 1; }
[ -f third_party/kepyur/third_party/wifi-sdr/external/devourer/CMakeLists.txt ] &&
  [ -f third_party/fpvdroid/native/dsp/video.cpp ] || scripts/update-deps.sh --init
PREFIX=$(scripts/get-mips-binutils.sh || BUILD_ANYWAY=1 scripts/get-mips-binutils.sh)

TOOLCHAIN=$EMSDK/upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake
OUT=$ROOT/build/web-radio
case "$(uname -s)" in MINGW*|MSYS*) TOOLCHAIN=$(cygpath -m "$TOOLCHAIN"); OUT=$(cygpath -m "$OUT") ;; esac
COMMON=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$TOOLCHAIN")

cmake -S third_party/kepyur/web/libusb -B "$OUT/libusb" "${COMMON[@]}" -DCMAKE_INSTALL_PREFIX="$OUT/prefix" \
  -DLIBUSB_SRC="$PWD/third_party/kepyur/third_party/libusb" -DWSDR_EXC_FLAGS="-fwasm-exceptions;-pthread"
cmake --build "$OUT/libusb"
cmake --install "$OUT/libusb" >/dev/null

# devourer busca libusb con pkg-config: la de arriba (la del sistema la aparta Emscripten.cmake)
export PKG_CONFIG_PATH=$OUT/prefix/lib/pkgconfig
cmake -S web/radio -B "$OUT/wasm" "${COMMON[@]}" -DLIBUSB_PREFIX="$OUT/prefix" -DKEPYUR_MIPS_PREFIX="$PREFIX"
cmake --build "$OUT/wasm" --target fpv-radio fpv-radio-sim ${TESTS[@]+"${TESTS[@]}"}

rm -rf "$OUT/site"
mkdir -p "$OUT/site"
cp web/radio/{index.html,page.js,worker.js,bulkin.js,adapters.js} "$OUT"/wasm/fpv-radio{,-sim}.{js,wasm} "$OUT/site/"
if [ -n "${ALT_KEPYUR:-}" ]; then
  cmake -S web/radio -B "$OUT/alt" "${COMMON[@]}" -DLIBUSB_PREFIX="$OUT/prefix" -DKEPYUR_MIPS_PREFIX="$PREFIX" \
    -DKEPYUR_DIR="$ALT_KEPYUR"
  cmake --build "$OUT/alt" --target fpv-radio
  mkdir -p "$OUT/site/alt"
  cp "$OUT"/alt/fpv-radio.{js,wasm} "$ALT_KEPYUR/third_party/wifi-sdr/web/site/wsdr_bulkin.js" "$OUT/site/alt/"
fi
ls -l "$OUT/site"
echo "OK: node third_party/kepyur/web/serve.mjs 8080 $OUT/site  ->  http://localhost:8080/index.html"
