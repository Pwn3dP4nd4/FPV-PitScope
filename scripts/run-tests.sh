#!/usr/bin/env bash
# Compila y ejecuta los bancos de prueba que no necesitan adaptador (senales sinteticas). Sale con error si alguno
# falla. Tras scripts/build.sh, en la misma carpeta de compilacion:
#   scripts/run-tests.sh                 (build/release en Linux, build/msys2 en la consola MSYS2 UCRT64)
#   scripts/run-tests.sh build/demo      (otra carpeta)
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"
case "$(uname -s)" in
  MINGW*|MSYS*) BUILD=${1:-build/msys2} ;;
  *) BUILD=${1:-build/release} ;;
esac
[ -f "$BUILD/CMakeCache.txt" ] || { echo "No hay compilacion en $BUILD: ejecuta antes scripts/build.sh" >&2; exit 2; }
# reopen_test y wedge_test no estan: necesitan el adaptador (se compilan con -DKP_WITH_RADIO y se lanzan a mano)
TESTS=(app_settings_test receivers_test mosaic_layout_test c5_sweep_test c5_video_test c5_backend_test wifi_names_test channel_advisor_test elrs_advisor_test elrs_window_test race_monitor_test race_report_test analyzer_logic_test survey_test waterfall_test digital_scan_test video_params_test hdz_watch_test hdz_gain_test video_recorder_test radio_status_test instance_lock_test channel_names_test status_text_test driver_install_test theme_test pilot_card_test main_window_test web_icon_test)
cmake --build "$BUILD" --target "${TESTS[@]}"
# con --sanitize (build/asan): las fugas de terceros que no son nuestras, cada una con su motivo en test/lsan.supp
export LSAN_OPTIONS=${LSAN_OPTIONS:-suppressions=$ROOT/test/lsan.supp}
failed=()
for t in "${TESTS[@]}"; do
  echo "==== $t"
  "$BUILD/$t" || failed+=("$t")
done
echo
if [ ${#failed[@]} -gt 0 ]; then
  echo "FALLAN: ${failed[*]}" >&2
  exit 1
fi
echo "OK: ${TESTS[*]}"
