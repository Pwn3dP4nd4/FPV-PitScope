#!/usr/bin/env bash
# Compila la version web de FPV-PitScope (Qt for WebAssembly) en build/wasm. La radio del adaptador
# va aparte: scripts/build-web-radio.sh.
#   scripts/build-wasm.sh
# Necesita (fuera del repo; la CI los instala igual):
#   - Qt for WebAssembly de un hilo, la misma version que el Qt de escritorio:
#       pip install aqtinstall && aqt install-qt all_os wasm 6.12.1 wasm_singlethread -O ~/Qt
#   - el Emscripten que pide ese Qt (QT_EMCC_RECOMMENDED_VERSION en su QtPublicWasmToolchainHelpers.cmake;
#     6.12: 5.0.5):
#       git clone https://github.com/emscripten-core/emsdk ~/emsdk
#       ~/emsdk/emsdk install 5.0.5 && ~/emsdk/emsdk activate 5.0.5
#   - un Qt de escritorio de la misma version para las herramientas (moc, rcc, lrelease): QT_HOST_PATH (el del
#     sistema si es esa version; si no, aqt install-qt linux desktop 6.12.1 linux_gcc_64 -> ~/Qt/6.12.1/gcc_64)
# Variables: QT_WASM (por defecto ~/Qt/6.12.1/wasm_singlethread), EMSDK (~/emsdk), QT_HOST_PATH (/usr).
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
QT_WASM=${QT_WASM:-$HOME/Qt/6.12.1/wasm_singlethread}
EMSDK=${EMSDK:-$HOME/emsdk}
QT_HOST_PATH=${QT_HOST_PATH:-/usr}
[ -d "$QT_WASM" ] || { echo "Falta Qt for WebAssembly en $QT_WASM (QT_WASM=...)" >&2; exit 1; }
[ -f "$EMSDK/emsdk_env.sh" ] || { echo "Falta emsdk en $EMSDK (EMSDK=...)" >&2; exit 1; }
# shellcheck disable=SC1091
source "$EMSDK/emsdk_env.sh" >/dev/null 2>&1
[ -f third_party/kepyur/native/CMakeLists.txt ] && [ -f third_party/fpvdroid/native/dsp/video.cpp ] || scripts/update-deps.sh --init

BUILD=build/wasm
# aqt deja qt-cmake sin permiso de ejecucion: con sh
sh "$QT_WASM/bin/qt-cmake" -S . -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release -DQT_HOST_PATH="$QT_HOST_PATH"
cmake --build "$BUILD" --target FPV-PitScope
echo
echo "OK: $ROOT/$BUILD/FPV-PitScope.html (servir la carpeta por HTTP, p. ej. python3 -m http.server -d $BUILD)"
