#!/usr/bin/env bash
# Fuzzing (libFuzzer, con ASan y UBSan) de lo que entra de fuera: el puerto del ESP32-C5 (barrido y video) y el JSON de
# estado de la radio (test/fuzz). Solo Linux, con clang. Compila en build/fuzz y lanza cada objetivo un rato; sale con
# error si alguno encuentra un fallo, con la entrada que lo da en build/fuzz/crashes. El corpus se queda en
# build/fuzz/corpus y la siguiente vez sigue desde ahi.
#   scripts/fuzz.sh            FUZZ_SECONDS segundos cada objetivo (120 por defecto)
#   build/fuzz/c5_video_fuzz build/fuzz/crashes/<fichero>    repetir un fallo
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
SECS=${FUZZ_SECONDS:-120}
B=build/fuzz
[ -f third_party/kepyur/native/CMakeLists.txt ] && [ -f third_party/fpvdroid/native/dsp/video.cpp ] || scripts/update-deps.sh --init
CC=clang CXX=clang++ cmake -S . -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DKP_WITH_RADIO=OFF -DKP_FUZZ=ON
cmake --build "$B" --target c5_sweep_fuzz c5_video_fuzz radio_status_fuzz c5_fuzz_seeds

# Semillas, con el byte del tamano de los trozos delante (fuzz::inChunks): las capturas reales del barrido (sus
# primeros 20 kB, dos barridos y algo: entero, cada entrada tarda mas y se prueban menos), tramas de video bien hechas
# y una linea de estado completa
mkdir -p "$B/seeds/c5_sweep_fuzz" "$B/seeds/c5_video_fuzz" "$B/seeds/radio_status_fuzz" "$B/crashes"
for f in test/data/c5_sweep_r1.raw test/data/c5_sweep_r1_near.raw test/data/c5_sweep_r1_fm.raw; do
  { printf '\077'; head -c 20000 "$f"; } >"$B/seeds/c5_sweep_fuzz/$(basename "$f")"
done
"$B/c5_fuzz_seeds" "$B/seeds/c5_video_fuzz"
cp test/fuzz/radio_status.json "$B/seeds/radio_status_fuzz/"

failed=()
for t in c5_sweep_fuzz c5_video_fuzz radio_status_fuzz; do
  echo "==== $t ($SECS s)"
  mkdir -p "$B/corpus/$t"
  dict=()
  [ "$t" = radio_status_fuzz ] || dict=(-dict=test/fuzz/c5.dict)
  "$B/$t" -max_total_time="$SECS" -max_len=32768 -print_final_stats=1 "${dict[@]}" \
    -artifact_prefix="$B/crashes/$t-" "$B/corpus/$t" "$B/seeds/$t" || failed+=("$t")
done
echo
if [ ${#failed[@]} -gt 0 ]; then
  echo "FALLAN: ${failed[*]} (entradas en $B/crashes)" >&2
  exit 1
fi
echo "OK: sin fallos en $SECS s por objetivo"
