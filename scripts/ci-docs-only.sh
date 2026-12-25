#!/usr/bin/env bash
# Sale con 0 si entre BASE y HEAD solo cambia documentacion (la CI no compila, build.yml) y con 1 si no.
# Ante la duda (sin cambios, BASE que no existe, un fichero borrado o movido), 1: se compila.
#   scripts/ci-docs-only.sh BASE
set -euo pipefail
base=${1:?uso: scripts/ci-docs-only.sh BASE}
changes=$(git -c core.quotePath=false diff --name-status --no-renames "$base" HEAD) || exit 1
[ -n "$changes" ] || { echo "sin cambios: se compila"; exit 1; }
while IFS=$'\t' read -r status path; do
  case "$status" in A|M) ;; *) echo "$status $path: se compila"; exit 1;; esac
  case "$path" in
    docs/release-notes/*) ;;   # las comprueba el job linux y salen en la release
    docs/*) continue;;
    .github/*/*) ;;
    .github/*.md) continue;;
    */*) ;;
    *.md) continue;;
  esac
  echo "$path: se compila"
  exit 1
done <<< "$changes"
echo "solo documentacion: no se compila"
