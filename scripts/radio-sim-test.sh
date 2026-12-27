#!/usr/bin/env bash
# Comprueba fpv::Radio (src/radio) sin adaptador: radio_sim reproduce una grabacion sintetica como si fuera el
# 8812BU (test/radio_sim.cpp, KP_SIM_FILE; digital_scan_test --write la genera) y se mira lo que lista. Cubre el
# escaneo (src/radio/radio.cpp: handle_scan, scan_step_done) y el analizador (survey, con la comprobacion de
# sincronismo y la de senales digitales tomando el paso de nuevo sin huecos). Sale con error si alguno falla.
# Tras scripts/build.sh, en la misma carpeta de compilacion (con KP_WITH_RADIO, el backend real):
#   scripts/radio-sim-test.sh                 (build/release en Linux, build/msys2 en la consola MSYS2 UCRT64)
#   scripts/radio-sim-test.sh build/demo      (otra carpeta)
#   scripts/radio-sim-test.sh build/web-radio/wasm   la radio para el navegador, con Node (tras build-web-radio.sh)
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
case "$(uname -s)" in
  MINGW*|MSYS*) BUILD=${1:-build/msys2} ;;
  *) BUILD=${1:-build/release} ;;
esac
[ -f "$BUILD/CMakeCache.txt" ] || { echo "No hay compilacion en $BUILD: ejecuta antes scripts/build.sh" >&2; exit 2; }
grep -q '^KP_WITH_RADIO:BOOL=ON' "$BUILD/CMakeCache.txt" || { echo "$BUILD no lleva la radio (--demo): nada que probar"; exit 0; }
cmake --build "$BUILD" --target radio_sim radio_stream_test scan_hop_test digital_scan_test hdz_watch_test
# con Emscripten los programas son .js y los ejecuta Node (JSPI: lo pide libusb, enlazada aunque aqui no se use)
RUN='' EXT=''
[ -f "$BUILD/radio_sim.js" ] && RUN="node --experimental-wasm-jspi" EXT=.js

SIM=$(mktemp -d)
trap 'rm -rf "$SIM"' EXIT
$RUN "$BUILD/digital_scan_test$EXT" --write "$SIM/fm.cs16" fm 5769 20 >/dev/null
$RUN "$BUILD/digital_scan_test$EXT" --write "$SIM/hdz.cs16" hdzero 5769 15 >/dev/null
$RUN "$BUILD/hdz_watch_test$EXT" --write "$SIM/hdz-video.cs16" -1e6  # un VTX HDZero de verdad (con video) en 5769
$RUN "$BUILD/digital_scan_test$EXT" --write "$SIM/dji10.cs16" dji10 5768.5 15 >/dev/null
$RUN "$BUILD/digital_scan_test$EXT" --write "$SIM/dji40.cs16" dji40 5770 15 >/dev/null

failed=()
# caso: nombre, grabacion, segundos, lo que tiene que salir en la ultima linea de estado (grep -E), argumentos
run() {
  local name=$1 rec=$2 secs=$3 want=$4
  shift 4
  echo "==== $name"
  local last
  last=$(KP_SIM_FILE="$SIM/$rec" timeout $((secs + 30)) $RUN "$BUILD/radio_sim$EXT" "$@" --seconds "$secs" 2>&1 |
         grep '^{"open"' | tail -1 || true)
  echo "${last:0:400}"
  if grep -qE "$want" <<<"$last"; then echo "ok"; else echo "FALLO: se esperaba $want"; failed+=("$name"); fi
}
# FM en R4: el escaneo lo lista (sincronismo de video) y se queda viendolo, enganchado
run "escaneo: FM en R4" fm.cs16 20 '"mode":"watch".*"locked":true.*"pilots":\[\{"mhz":576[89][^}]*"name":"R4","std":"NTSC"' --scan
# como la web (WebUSB no llega a 40 MS/s seguidos): el espectro de cada paso, a huecos, y cada candidato, a 20 MS/s
run "escaneo a 20 MS/s: FM en R4" fm.cs16 20 \
  '"mode":"watch".*"locked":true.*"pilots":\[\{"mhz":576[89][^}]*"name":"R4","std":"NTSC"' --scan --max-rate 2
# HDZero en R4, con video: llegan sus imagenes y dice su modo
run "HDZero en R4" hdz-video.cs16 8 '"locked":true.*"std":"HDZero 720p60","rate":(60|59[.]9)' --watch 5769 --hdzero
# el VTX, en 5769 (R4): su desplazamiento, sintonizado ahi, 4,5 MHz por debajo y 3,5 por encima (src/tuning_hint.h).
# Por encima no mas: con 4,5 el sincronismo de esta senal (8 MHz de desviacion) queda a -8,5 y no engancha
run "sintonia: en su sitio" fm.cs16 6 '"locked":true.*"off_mhz":-?[01][.]' --watch 5769
run "sintonia: el VTX, por encima" fm.cs16 6 '"locked":true.*"off_mhz":[45][.]' --watch 5764.5
run "sintonia: el VTX, por debajo" fm.cs16 6 '"locked":true.*"off_mhz":-3[.]' --watch 5772.5
run "sintonia: sin video no se sabe" hdz.cs16 6 '"locked":false[^}]*"colour":(true|false)[}]' --watch 5769
# el analizador lo lista sin sintonizarlo (el paso, otra vez sin huecos para el sincronismo)
run "analizador: FM en R4" fm.cs16 25 '"mode":"scan".*"pilots":\[\{"mhz":576[89][^}]*"name":"R4","std":"NTSC"' \
  --survey 5640 5950
# con --shots, la comprobacion de su video deja una imagen suya (la prueba visual de la carrera); solo de los
# pilotos pedidos (los fijados): pidiendo otro canal, ninguna (y el VTX se sigue viendo)
echo "==== analizador: imagen de FM en R4"
out=$(KP_SIM_FILE="$SIM/fm.cs16" timeout 55 $RUN "$BUILD/radio_sim$EXT" --survey 5640 5950 --shots 5769 --seconds 25 2>&1 || true)
pics=$(grep 'picture of' <<<"$out" || true)
echo "$pics"
if grep -qE 'picture of 576[89]\.[0-9] MHz, 720x484' <<<"$pics" && [ "$(wc -l <<<"$pics")" = 1 ]; then echo "ok"
else echo "FALLO: se esperaba una imagen de 720x484 en 5768-5769 MHz"; failed+=("imagen del analizador"); fi
# el fijado se comprueba (y se fotografia) en cada barrido, no 1 de cada kSurveyRecheckSweeps como los demas: si no,
# la imagen del peor momento sale cada ~40 s. Medido con el adaptador (2026-12-03): 1 imagen en 10 barridos
echo "==== analizador: imagen del fijado en cada barrido"
sweeps=$(grep -oE '^survey: [0-9]+ sweep' <<<"$out" | grep -oE '[0-9]+' || echo 0)
tries=$(grep -cE 'survey: 576[89]\.[0-9] MHz picture (taken|none)' <<<"$out" || true)
echo "$sweeps barridos, $tries comprobaciones con imagen"
if [ "$sweeps" -ge 3 ] && [ "$tries" -ge $((sweeps - 1)) ]; then echo "ok"
else echo "FALLO: se esperaba una comprobacion con imagen por barrido"; failed+=("imagen en cada barrido"); fi
# el paso tomado otra vez sin huecos (misma frecuencia) reinicia el flujo a proposito: no cuenta como reinicio del
# paso. sim_receiver no reinicia por si solo, asi que aqui no tiene que salir ninguno. Antes salia uno por cada paso
# tomado otra vez: los bancos de antes del cambio no venian marcados como "a huecos" (el 8812BU si los marca) y la
# comprobacion empezaba con ellos (kStepRestarts reinicios en un paso lo saltan)
echo "==== analizador: el paso tomado otra vez no cuenta como reinicio"
again=$(grep -c 'taken again streaming' <<<"$out" || true)
extra=$(grep -c 'restarted during the step' <<<"$out" || true)
echo "$again pasos tomados otra vez, $extra reinicios contados"
if [ "$again" -ge 3 ] && [ "$extra" = 0 ]; then echo "ok"
else echo "FALLO: se esperaban pasos tomados otra vez sin reinicios contados"; failed+=("reinicio al tomar otra vez")
fi
# un fijado tan flojo que ya no hace joroba (FM a -2: ninguna; a 0, 10 dB) se comprueba igual en su canal: su video
# empeorando es lo que la carrera vigila. Medido con el adaptador (2026-12-03): al alejar el VTX, su joroba se perdio
# en menos de un barrido sin pasar por 6-12 dB, y la carrera no vio ningun empeoramiento ni guardo imagen
$RUN "$BUILD/digital_scan_test$EXT" --write "$SIM/fm-weak.cs16" fm 5769 -2 >/dev/null
echo "==== analizador: fijado sin joroba"
weak=$(KP_SIM_FILE="$SIM/fm-weak.cs16" timeout 55 $RUN "$BUILD/radio_sim$EXT" --survey 5640 5950 --shots 5769 --seconds 20 \
       2>&1 || true)
grep -E 'hump|picture' <<<"$weak" | head -3 || true
if grep -qE 'picture of 576[89]\.[0-9] MHz' <<<"$weak" &&
   grep '^{"open"' <<<"$weak" | tail -1 | grep -qE '"pilots":\[\{"mhz":57(6[6-9]|7[0-2])[^}]*"name":"R4"'; then echo "ok"
else echo "FALLO: se esperaba R4 listado y con imagen aunque no haga joroba"; failed+=("fijado sin joroba"); fi
# un fijado cuyo VTX esta fuera de su canal: se comprueba donde esta el VTX, no en el centro del canal. Medido con el
# adaptador (2026-12-21, B7 5847 fijado, el VTX en 5843): la comprobacion en 5847 enganchaba su video a 4 MHz, la
# radio listaba un "B7 5847" ademas de R6 y la carrera tomaba el R6 de verdad como otro encima de su canal
echo "==== analizador: fijado con el VTX fuera de su canal"
off=$(KP_SIM_CENTRE=5844e6 KP_SIM_FILE="$SIM/fm.cs16" timeout 60 $RUN "$BUILD/radio_sim$EXT" --survey 5623 5952 --shots 5847 \
      --seconds 25 2>&1 || true)
grep -E 'picture of|^\{"open"' <<<"$off" | tail -2 | cut -c1-200 || true
if grep -qE 'picture of 584[23]\.[0-9] MHz' <<<"$off" && ! grep -q '5847\.0 MHz picture' <<<"$off" &&
   grep '^{"open"' <<<"$off" | tail -1 | grep -qE '"pilots":\[\{"mhz":584[23][^}]*"name":"R6"[^}]*\}\]'; then echo "ok"
else echo "FALLO: se esperaba la imagen en 5843 (no en 5847) y solo R6"; failed+=("fijado fuera de su canal"); fi
echo "==== analizador: imagen pedida de otro canal"
other=$(KP_SIM_FILE="$SIM/fm.cs16" timeout 55 $RUN "$BUILD/radio_sim$EXT" --survey 5640 5950 --shots 5806 --seconds 25 2>&1 |
        grep -E 'picture|^\{"open"' | tail -3 || true)
if ! grep -q 'picture' <<<"$other" && grep -qE '"pilots":\[\{"mhz":576[89]' <<<"$other"; then echo "ok"
else echo "FALLO: pidiendo R5, ni imagen de R4 ni dejar de listarlo"; failed+=("imagen de otro canal"); fi
# HDZero en R4 con las senales digitales: su tiempo de trama, tambien con el paso tomado otra vez sin huecos
run "analizador: HDZero en R4" hdz.cs16 25 '"pilots":\[\{"mhz":57[67][0-9][^}]*"digital":"hdzero' \
  --survey 5640 5950 --digital
# DJI de 10 y 40 MHz: sin el paso tomado otra vez sin huecos no se mide su trama. El de 40, solo en el analizador (que
# pida otra vez el paso que llena): sim_receiver gira la grabacion sin filtrarla y lo que sale por un borde de sus
# 40 MHz entra por el otro. En el escaneo esa copia pone un paso de mas en medio (5736); lo prueba digital_scan_test
run "analizador: DJI 10 MHz" dji10.cs16 25 '"pilots":\[\{"mhz":576[89][^}]*"digital":"dji","bw":(8|9|10)[.,}]' \
  --survey 5640 5950 --digital
run "analizador: DJI 40 MHz" dji40.cs16 25 '"pilots":\[\{"mhz":57(69|70)[^}]*"digital":"dji","bw":3[4-9][.}]' \
  --survey 5640 5950 --digital
run "escaneo: DJI 10 MHz" dji10.cs16 20 '"pilots":\[\{"mhz":576[89][^}]*"digital":"dji","bw":(8|9|10)[.,}]' \
  --scan --digital
# una senal que tampoco cabe en el paso que se le anade (Radio::add_cut_steps): cada paso anadido, una sola vez
echo "==== escaneo: DJI 40 MHz, pasos anadidos sin repetir"
steps=$(KP_SIM_FILE="$SIM/dji40.cs16" timeout 50 $RUN "$BUILD/radio_sim$EXT" --scan --digital --seconds 20 2>&1 |
        grep -o 'extra step at [0-9.]*' || true)
sort <<<"$steps" | uniq -c
if [ -n "$steps" ] && [ -z "$(sort <<<"$steps" | uniq -d)" ]; then echo "ok"
else echo "FALLO: pasos repetidos (o ninguno)"; failed+=("pasos anadidos"); fi
echo "==== cambio de frecuencia rapido del escaneo (scan_hop_test)"
if $RUN "$BUILD/scan_hop_test$EXT" 2>/dev/null; then echo "ok"
else echo "FALLO: scan_hop_test"; failed+=("scan_hop_test"); fi
echo "==== ordenes y reinicios del flujo (radio_stream_test)"
if $RUN "$BUILD/radio_stream_test$EXT" "$SIM/fm.cs16" 2>/dev/null; then echo "ok"
else echo "FALLO: radio_stream_test"; failed+=("radio_stream_test"); fi
run "escaneo a 20 MS/s: HDZero en R4" hdz.cs16 20 '"pilots":\[\{"mhz":57[67][0-9][^}]*"digital":"hdzero' \
  --scan --digital --max-rate 2
run "escaneo: HDZero en R4" hdz.cs16 20 '"pilots":\[\{"mhz":57[67][0-9][^}]*"digital":"hdzero' --scan --digital

echo
if [ ${#failed[@]} -gt 0 ]; then
  echo "FALLAN: ${failed[*]}" >&2
  exit 1
fi
echo "OK: radio_sim"
