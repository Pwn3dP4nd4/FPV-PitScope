#!/usr/bin/env bash
# Compila FPV-PitScope. Linux, o Windows dentro de la consola "MSYS2 UCRT64".
#   scripts/build.sh            backend real (adaptador RTL8812BU)
#                               Linux:   build/release/FPV-PitScope
#                               Windows: dist/FPV-PitScope/FPV-PitScope.exe (compila en build/msys2,
#                                        cuyo .exe no lleva las DLL al lado y solo abre desde la consola de MSYS2)
#   scripts/build.sh --demo     solo GUI + backend simulado (sin binutils MIPS ni libusb)
#   scripts/build.sh --deps     instalar antes las dependencias del sistema (apt / pacman)
#   scripts/build.sh --sanitize solo Linux: con AddressSanitizer, UBSan y las comprobaciones de libstdc++, en
#                               build/asan (luego: scripts/run-tests.sh build/asan, con las opciones del job
#                               sanitizers de .github/workflows/build.yml). El gcc de MSYS2 no trae ASan
#   scripts/build.sh --sanitize=thread  igual, con ThreadSanitizer, en build/tsan (luego:
#                               scripts/radio-sim-test.sh build/tsan). No se puede juntar con ASan
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
RADIO=ON
DEPS=0
SANITIZE=
for a in "$@"; do
  case "$a" in
    --demo) RADIO=OFF ;;
    --deps) DEPS=1 ;;
    --sanitize|--sanitize=address) SANITIZE=address ;;
    --sanitize=thread) SANITIZE=thread ;;
    *) echo "uso: $0 [--demo] [--deps] [--sanitize[=address|thread]]" >&2; exit 2 ;;
  esac
done

case "$(uname -s)" in
  MINGW*|MSYS*) OS=windows ;;
  Linux) OS=linux ;;
  *) OS=other ;;
esac
[ -z "$SANITIZE" ] || [ "$OS" = linux ] || { echo "--sanitize: solo en Linux (MSYS2 no lo trae)" >&2; exit 2; }

if [ "$DEPS" = 1 ]; then
  if [ "$OS" = windows ]; then
    [ "${MSYSTEM:-}" = UCRT64 ] || { echo "Abre la consola 'MSYS2 UCRT64'" >&2; exit 1; }
    pacman -S --needed --noconfirm git make curl tar xz vim \
      mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,pkgconf,python,qt6-base,qt6-tools,qt6-translations,qt6-serialport,libusb}
  elif command -v apt-get >/dev/null; then
    sudo apt-get update
    sudo apt-get install -y build-essential cmake ninja-build pkg-config python3 git xxd qt6-base-dev \
      qt6-tools-dev qt6-l10n-tools qt6-translations-l10n libusb-1.0-0-dev binutils-mipsel-linux-gnu libgl1-mesa-dev \
      libavformat-dev libavcodec-dev libavutil-dev qt6-serialport-dev
  elif command -v dnf >/dev/null; then
    sudo dnf install -y gcc-c++ cmake ninja-build pkgconf python3 git vim-common qt6-qtbase-devel qt6-qtserialport-devel qt6-linguist qt6-qttranslations libusb1-devel \
      ffmpeg-free-devel make curl texinfo
  elif command -v pacman >/dev/null; then
    sudo pacman -S --needed --noconfirm base-devel cmake ninja pkgconf python git vim qt6-base qt6-tools qt6-translations qt6-serialport libusb ffmpeg
  else
    echo "Gestor de paquetes no reconocido: instala Qt6 (Widgets), libusb-1.0, cmake, ninja, xxd y FFmpeg (libavcodec, para grabar video)." >&2
  fi
fi

[ -f third_party/kepyur/native/CMakeLists.txt ] && [ -f third_party/fpvdroid/native/dsp/video.cpp ] || scripts/update-deps.sh --init

ARGS=(-DKP_WITH_RADIO=$RADIO)
if [ "$RADIO" = ON ]; then
  PREFIX=$(scripts/get-mips-binutils.sh || BUILD_ANYWAY=1 scripts/get-mips-binutils.sh)
  ARGS+=(-DKEPYUR_MIPS_PREFIX="$PREFIX")
fi
BUILD=build/release
[ "$OS" = windows ] && BUILD=build/msys2  # no "release": su .exe no es el que se abre con doble clic (ese va a dist/)
[ "$RADIO" = OFF ] && BUILD=build/demo
TYPE=Release
if [ -n "$SANITIZE" ]; then
  # Un error de memoria o un comportamiento indefinido para la prueba en el acto, con la pila (frame pointer); o,
  # con thread, las carreras entre hilos (el DSP, el decodificador y el receptor de fpv::Radio)
  TYPE=RelWithDebInfo
  if [ "$SANITIZE" = thread ]; then
    BUILD=build/tsan
    LINK=-fsanitize=thread
    SAN="$LINK -fno-omit-frame-pointer"
  else
    BUILD=build/asan
    LINK=-fsanitize=address,undefined
    SAN="$LINK -fno-sanitize-recover=all -fno-omit-frame-pointer -D_GLIBCXX_ASSERTIONS"
  fi
  ARGS+=(-DCMAKE_C_FLAGS="$SAN" -DCMAKE_CXX_FLAGS="$SAN" -DCMAKE_EXE_LINKER_FLAGS="$LINK"
         -DCMAKE_SHARED_LINKER_FLAGS="$LINK")
fi
cmake -S . -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=$TYPE "${ARGS[@]}"
cmake --build "$BUILD" --target FPV-PitScope
if [ "$OS" = windows ]; then
  # Carpeta autocontenida (Qt, libusb, runtime): el .exe se abre con doble clic, sin MSYS2 ni consola
  OUTDIR=dist/FPV-PitScope
  [ "$RADIO" = OFF ] && OUTDIR=dist/FPV-PitScope-demo
  scripts/deploy-windows.sh "$BUILD" "$OUTDIR"
  echo
  echo "OK: $ROOT/$OUTDIR/FPV-PitScope.exe  (doble clic para abrir)"
else
  echo
  echo "OK: $ROOT/$BUILD/FPV-PitScope   (instalar con menu e icono: sudo cmake --install $BUILD)"
fi
exit 0
