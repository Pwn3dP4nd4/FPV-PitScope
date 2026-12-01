#!/usr/bin/env bash
# wifi-sdr assembles its on-chip MIPS16e2 programs with GNU binutils for mipsel-linux-gnu.
#   Linux (Debian/Ubuntu): sudo apt install binutils-mipsel-linux-gnu   (this script only checks for it)
#   Windows (MSYS2 UCRT64): no package exists, so this script builds GNU binutils once into
#                           tools/mipsel-binutils/ (about 5-10 minutes, ~150 MB while building).
# Prints the prefix to use (".../mipsel-linux-gnu-") on stdout; the build scripts pass it to CMake.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
VER=${BINUTILS_VERSION:-2.43.1}
# SHA-512 de binutils-2.43.1.tar.xz: el mismo en Buildroot, Alpine y crosstool-ng. Otra version necesita el suyo
SHA512=${BINUTILS_SHA512:-}
if [ "$VER" = 2.43.1 ]; then
  SHA512=20977ad17729141a2c26d358628f44a0944b84dcfefdec2ba029c2d02f40dfc41cc91c0631044560d2bd6f9a51e1f15846b4b311befbe14f1239f14ff7d57824
fi
DEST="$ROOT/tools/mipsel-binutils"

if command -v mipsel-linux-gnu-as >/dev/null 2>&1; then
  echo "$(dirname "$(command -v mipsel-linux-gnu-as)")/mipsel-linux-gnu-"
  exit 0
fi
if [ -x "$DEST/bin/mipsel-linux-gnu-as" ] || [ -x "$DEST/bin/mipsel-linux-gnu-as.exe" ]; then
  echo "$DEST/bin/mipsel-linux-gnu-"
  exit 0
fi

case "$(uname -s)" in
  Linux)
    echo "Falta mipsel-linux-gnu-as. Instala: sudo apt install binutils-mipsel-linux-gnu" \
         "(Fedora: dnf install binutils-mips64-linux-gnu no sirve; usa este script con BUILD_ANYWAY=1)" >&2
    [ "${BUILD_ANYWAY:-0}" = 1 ] || exit 1 ;;
esac

for t in make gcc curl tar sha512sum; do
  command -v $t >/dev/null || { echo "Falta '$t' (MSYS2: pacman -S make mingw-w64-ucrt-x86_64-gcc)" >&2; exit 1; }
done

WORK="$ROOT/tools/.binutils-build"
mkdir -p "$WORK"
cd "$WORK"
TARBALL="binutils-$VER.tar.xz"
if [ ! -f "$TARBALL" ]; then
  echo "Descargando $TARBALL de ftp.gnu.org ..." >&2
  curl -fL --retry 3 -o "$TARBALL.part" "https://ftp.gnu.org/gnu/binutils/$TARBALL" >&2
  mv "$TARBALL.part" "$TARBALL"
fi
[ -n "$SHA512" ] || { echo "Falta BINUTILS_SHA512: el SHA-512 de $TARBALL" >&2; exit 1; }
if ! echo "$SHA512 *$TARBALL" | sha512sum -c - >/dev/null 2>&1; then
  echo "ERROR: $TARBALL no es el esperado (SHA-512 distinto): se borra y no se compila" >&2
  rm -f "$TARBALL"
  exit 1
fi
rm -rf "binutils-$VER" obj
# MSYS2 tar may fail to create symlinks in test dirs on Windows; they are not needed. Any other error is a real one.
if ! LC_ALL=C tar -xf "$TARBALL" 2>tar.log; then
  if grep -vE 'Cannot create symlink|Exiting with failure status due to previous errors' tar.log >&2 ||
     ! grep -q 'Cannot create symlink' tar.log; then
    echo "ERROR: no se ha podido extraer $TARBALL" >&2
    exit 1
  fi
fi
mkdir obj && cd obj
echo "Compilando binutils $VER (target mipsel-linux-gnu) ..." >&2
"../binutils-$VER/configure" --target=mipsel-linux-gnu --prefix="$DEST" \
  --disable-nls --disable-werror --disable-gdb --disable-gdbserver --disable-sim --disable-gprofng \
  --disable-libctf --disable-gold --without-zstd --disable-plugins MAKEINFO=true \
  CFLAGS="-O2 -std=gnu17" >&2  # GCC >= 15 compila en C23 por defecto; binutils 2.43 necesita gnu17
make -j"$(nproc)" MAKEINFO=true all-gas all-ld all-binutils >&2
make MAKEINFO=true install-gas install-ld install-binutils >&2
cd "$ROOT" && rm -rf "$WORK"
echo "$DEST/bin/mipsel-linux-gnu-"
