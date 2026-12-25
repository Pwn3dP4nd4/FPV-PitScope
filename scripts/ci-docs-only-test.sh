#!/usr/bin/env bash
# Prueba de scripts/ci-docs-only.sh en un repositorio temporal: que cambios dejan a la CI sin compilar.
set -euo pipefail
SCRIPT="$(cd "$(dirname "$0")" && pwd)/ci-docs-only.sh"
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
cd "$T"
git init -q
git config user.name test
git config user.email test@example.invalid
git config core.autocrlf false
mkdir -p docs/img docs/release-notes src web third_party/lib .github/workflows
for f in README.md CLAUDE.md docs/guia.md docs/img/a.png docs/release-notes/v1.md src/a.cpp web/a.js \
         third_party/lib/README.md .github/PULL_REQUEST_TEMPLATE.md .github/workflows/build.yml LICENSE; do
  echo base > "$f"
done
git add -A
git commit -qm base
BASE=$(git rev-parse HEAD)

fail=0
# check ESPERADO DESCRIPCION: compara BASE con lo que haya en la carpeta y la deja como estaba
check() {
  git add -A
  git commit -qm cambio --allow-empty
  local got=code
  if bash "$SCRIPT" "${3:-$BASE}" >/dev/null 2>&1; then got=docs; fi
  if [ "$got" = "$1" ]; then echo "ok    $2"; else echo "FALLO $2: $got, y se esperaba $1"; fail=1; fi
  git reset -q --hard "$BASE"
}

echo x > README.md; echo x > docs/img/nueva.webp;           check docs "README e imagen nueva de docs"
echo x > docs/guia.md; echo x > .github/PULL_REQUEST_TEMPLATE.md; check docs "documentacion y plantilla de PR"
echo x > "docs/con espacio y ñ.md";                         check docs "nombre con espacios y ñ"
echo x > src/a.cpp;                                         check code "codigo"
echo x > README.md; echo x > src/a.cpp;                     check code "README y codigo"
echo x > web/a.js;                                          check code "web"
echo x > .github/workflows/build.yml;                       check code "la propia CI"
echo x > docs/release-notes/v1.md;                          check code "notas de la version (las comprueba linux)"
echo x > third_party/lib/README.md;                         check code "README de terceros (va en la web)"
echo x > LICENSE;                                           check code "LICENSE (va en los paquetes)"
rm README.md;                                               check code "README borrado (va en los paquetes)"
git mv src/a.cpp docs/a.md;                                 check code "codigo movido a docs"
                                                            check code "sin cambios"
echo x > README.md;                                         check code "base que no existe" 0000000000000000000000000000000000000000
exit $fail
