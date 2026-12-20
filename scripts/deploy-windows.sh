#!/usr/bin/env bash
# Windows (MSYS2 UCRT64): carpeta portable dist/FPV-PitScope con el .exe, Qt, libusb y las licencias
# de todo lo que se incluye (GPL/LGPL: el texto de cada licencia debe acompanar al binario).
#   scripts/deploy-windows.sh [build/msys2] [dist/FPV-PitScope]
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
BUILD=${1:-$ROOT/build/msys2}
OUT=${2:-$ROOT/dist/FPV-PitScope}
rm -rf "$OUT" && mkdir -p "$OUT"
cp "$BUILD/FPV-PitScope.exe" "$OUT/"
windeployqt6 --release --translations es --no-system-d3d-compiler --no-opengl-sw "$OUT/FPV-PitScope.exe" >/dev/null 2>&1 \
  || windeployqt --release --translations es "$OUT/FPV-PitScope.exe" >/dev/null
# DLL que windeployqt no copia (libusb y dependencias de MinGW): las que ldd resuelve en /ucrt64, tambien las de
# los plugins (imageformats/qjpeg.dll necesita libjpeg-8.dll)
for i in 1 2 3; do
  ldd "$OUT"/*.exe $(find "$OUT" -name '*.dll') 2>/dev/null | awk '/\/ucrt64\// {print $3}' | sort -u |
    while read -r d; do [ -f "$OUT/$(basename "$d")" ] || cp "$d" "$OUT/"; done
done
cp "$ROOT/README.md" "$ROOT/README.es.md" "$ROOT/LICENSE" "$OUT/"
# La marca de carpeta de release (src/self_update.h, kMarker): con ella la app se actualiza sola al pulsar Actualizar
cat > "$OUT/auto-update.txt" <<'TXT'
FPV-PitScope updates itself from this folder when you press Update (Options > Check for new versions).
Delete this file so that it never changes this folder.
FPV-PitScope se actualiza sola en esta carpeta al pulsar Actualizar (Opciones > Buscar versiones nuevas).
Borra este fichero para que no cambie nunca esta carpeta.
TXT
# Driver WinUSB del adaptador (sustituye a Zadig): Archivo > Instalar driver del adaptador
mkdir -p "$OUT/driver"
cp "$ROOT/scripts/windows-driver.ps1" "$ROOT/packaging/windows/driver/fpv-pitscope_winusb.inf" "$OUT/driver/"

scripts/collect-licenses.sh "$OUT"
# Comprobacion: ninguna DLL de la carpeta (plugins incluidos) depende de otra de /ucrt64 que no este dentro. Sin
# libjpeg-8.dll, qjpeg.dll no carga y las imagenes del informe de carrera salian vacias (visto el 2026-12-16)
missing=$(ldd "$OUT"/*.exe $(find "$OUT" -name '*.dll') 2>/dev/null | awk '/\/ucrt64\// {print $3}' | sort -u |
  while read -r d; do [ -f "$OUT/$(basename "$d")" ] || basename "$d"; done)
if [ -n "$missing" ]; then
  echo "FALTAN en $OUT:" $missing >&2
  exit 1
fi
echo "OK: $OUT"
