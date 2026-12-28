#!/usr/bin/env bash
# Dependencias upstream (submodulos git, sin forks; los anadidos a kepyur se aplican al compilar sobre copias,
# ver cmake/kepyur_patches.cmake, sin tocar el submodulo):
#   third_party/kepyur                                  -> github.com/gilankpam/kepyur (main)
#     third_party/libusb, third_party/wifi-sdr          -> las versiones que kepyur tiene fijadas
#     third_party/fpvDROID                              -> la que kepyur tiene fijada (desde kepyur 8f5d4e4)
#       external/devourer                               -> la version que wifi-sdr tiene fijada
#   third_party/fpvdroid                                -> github.com/Auburn/fpvDROID (los decodificadores de video)
#   web/radio/third_party/wifi-sdr                      -> solo la radio del navegador; lo trae build-web-radio.sh y se
#                                                          cambia a mano (no lo mueve este guion)
#
# Solo kepyur y fpvDROID se siguen "a la ultima"; wifi-sdr/devourer/libusb van en las versiones que kepyur ha probado.
#
#   scripts/update-deps.sh --init     primera vez tras clonar (versiones fijadas en este repo)
#   scripts/update-deps.sh            traer lo ultimo de kepyur (y lo que el fije) y fpvDROID, mostrar los cambios
#   scripts/update-deps.sh --latest   ademas, wifi-sdr y devourer a la ultima de sus ramas (experimental)
#
# Despues: recompilar y, si funciona, git commit -am "deps: kepyur <hash>".
# No se inicializan los submodulos reference/* de devourer (drivers de referencia, GBs, no hacen falta).
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
MODE=${1:-update}
K=third_party/kepyur
F=third_party/fpvdroid  # solo se compila su native/dsp y el OSD: sus submodulos no hacen falta

nested() {
  git -C "$K" submodule sync --quiet
  git -C "$K" submodule update --init third_party/libusb third_party/wifi-sdr
  # desde kepyur 8f5d4e4 su decodificador analogico es el de fpvDROID, en un submodulo suyo (native/layered/module.cmake
  # lo pide al configurar); sin sus submodulos: solo usa native/dsp
  if git config -f "$K/.gitmodules" submodule.third_party/fpvDROID.path >/dev/null; then
    git -C "$K" submodule update --init third_party/fpvDROID
  fi
  git -C "$K/third_party/wifi-sdr" submodule sync --quiet
  git -C "$K/third_party/wifi-sdr" submodule update --init external/devourer
}

case "$MODE" in
  --init)
    git submodule sync --quiet
    git submodule update --init "$K" "$F"
    nested ;;
  update|--latest)
    # la version fijada en este repo (no "git -C $K": sin inicializar, p.ej. en el CI, $K no es un repo y git
    # respondia con el commit de este repo)
    old=$(git rev-parse --short "HEAD:$K" 2>/dev/null || echo none)
    git submodule update --init --remote "$K" "$F"
    nested
    if [ "$MODE" = --latest ]; then
      git -C "$K/third_party/wifi-sdr" fetch origin
      br=$(git config -f "$K/.gitmodules" submodule.third_party/wifi-sdr.branch || echo kepyur-android)
      git -C "$K/third_party/wifi-sdr" checkout --quiet "origin/$br"
      git -C "$K/third_party/wifi-sdr/external/devourer" fetch origin
      git -C "$K/third_party/wifi-sdr/external/devourer" checkout --quiet origin/HEAD
      echo "AVISO: wifi-sdr/devourer fuera de las versiones fijadas por kepyur."
    fi
    new=$(git -C "$K" rev-parse --short HEAD)
    echo "kepyur: $old -> $new"
    echo "fpvDROID: $(git rev-parse --short "HEAD:$F" 2>/dev/null || echo none) -> $(git -C "$F" rev-parse --short HEAD)"
    if [ "$old" != none ] && [ "$old" != "$new" ]; then
      git -C "$K" log --oneline "$old..$new" | head -30 || echo "(sin historial entre $old y $new)"
    fi
    git submodule status --recursive 2>/dev/null | grep -v reference/ || true ;;
  *) echo "uso: $0 [--init | --latest]" >&2; exit 2 ;;
esac
