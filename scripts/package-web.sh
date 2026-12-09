#!/usr/bin/env bash
# Empaqueta la version web (lo que compila scripts/build-wasm.sh en build/wasm) en dist/web, lista para servir como
# estatica (GitHub Pages): la pagina de web/, el manifiesto, los iconos y el service worker con su lista de ficheros.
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

rm -rf "$OUT"
mkdir -p "$OUT/icons"
cp "$BUILD"/FPV-PitScope.js "$BUILD"/FPV-PitScope.wasm "$BUILD"/qtloader.js "$OUT/"
cp "$ROOT"/web/index.html "$ROOT"/web/manifest.webmanifest "$OUT/"
cp "$ROOT"/assets/icons/app-{64,256,512}.png "$OUT/icons/"

# La version: un resumen de todos los ficheros. Cambia con cualquier cambio (tambien sin commit), y asi el service
# worker es otro, se instala y guarda los nuevos en su propia cache
cd "$OUT"
FILES=$(find . -type f | sed 's|^\./||' | LC_ALL=C sort)
BUILD_ID=$(sha256sum $FILES | sha256sum | cut -c1-12)
LIST=$(printf '"./"'; for f in $FILES; do printf ', "%s"' "$f"; done)
sed -e "s|__BUILD__|$BUILD_ID|" -e "s|__FILES__|[$LIST]|" "$ROOT/web/sw.js" > sw.js
echo "dist/web: version $BUILD_ID, $(du -sh . | cut -f1)"
