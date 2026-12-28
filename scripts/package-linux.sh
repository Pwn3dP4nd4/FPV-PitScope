#!/usr/bin/env bash
# Linux: carpeta dist/FPV-PitScope-linux con el binario, licencia, avisos, regla udev, .desktop e icono.
#   scripts/package-linux.sh [build/release]
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUILD=${1:-$ROOT/build/release}
OUT=$ROOT/dist/FPV-PitScope-linux
rm -rf "$OUT" && mkdir -p "$OUT"
install -m 755 "$BUILD/FPV-PitScope" "$OUT/"
cp "$ROOT/LICENSE" "$ROOT/README.md" "$ROOT/README.es.md" "$ROOT/packaging/linux/60-kepyur.rules" \
   "$ROOT/packaging/linux/FPV-PitScope.desktop" "$OUT/"
cp "$ROOT/assets/icons/app-256.png" "$OUT/FPV-PitScope.png"
# La marca de carpeta de release (src/self_update.h, kMarker): con ella la app se actualiza sola al pulsar Actualizar
cat > "$OUT/auto-update.txt" <<'TXT'
FPV-PitScope updates itself from this folder when you press Update (Options > Check for new versions).
Delete this file so that it never changes this folder.
FPV-PitScope se actualiza sola en esta carpeta al pulsar Actualizar (Opciones > Buscar versiones nuevas).
Borra este fichero para que no cambie nunca esta carpeta.
TXT
cat > "$OUT/THIRD-PARTY-NOTICES.txt" <<'TXT'
FPV-PitScope - GPL-2.0 (LICENSE). Source / codigo fuente:
  https://github.com/Pwn3dP4nd4/FPV-PitScope (tag of this release / etiqueta de esta version), which
  includes kepyur, fpvDROID, wifi-sdr and devourer (GPL-2.0) as git submodules.
Qt 6 (LGPL-3.0) and libusb (LGPL-2.1) are the system's own shared libraries (not included here). Video recording
runs the system's ffmpeg program (LGPL-2.1+ or GPL depending on the distribution's build; not included here).
Qt 6 (LGPL-3.0) y libusb (LGPL-2.1) son las bibliotecas compartidas del sistema (no se incluyen aqui). La grabacion
de video lanza el programa ffmpeg del sistema (LGPL-2.1+ o GPL segun la compilacion de la distribucion; no se incluye).
TXT
cat "$ROOT/packaging/HDZERO-OSD-FONT.txt" >> "$OUT/THIRD-PARTY-NOTICES.txt"
echo "OK: $OUT"
