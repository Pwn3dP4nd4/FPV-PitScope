# Contributing to FPV-PitScope

**English** · [Español](#contribuir-a-fpv-pitscope)

Thanks for helping! English or Spanish, both welcome. By taking part you accept the
[code of conduct](CODE_OF_CONDUCT.md).

## Without writing code

- [Hardware report](https://github.com/Pwn3dP4nd4/FPV-PitScope/issues/new?template=hardware_report.yml),
  [race day feedback](https://github.com/Pwn3dP4nd4/FPV-PitScope/issues/new?template=race_day_feedback.yml),
  [analyzer measurement](https://github.com/Pwn3dP4nd4/FPV-PitScope/issues/new?template=measurement.yml) or
  [bug report](https://github.com/Pwn3dP4nd4/FPV-PitScope/issues/new?template=bug_report.yml).
- Ideas and questions: [Discussions](https://github.com/Pwn3dP4nd4/FPV-PitScope/discussions).
- Security problems: in private, see [SECURITY.md](SECURITY.md).
- Translations: see [Translations](README.md#translations).

## Building and testing

[Building](README.md#building) explains how to clone (without `--recursive`) and build. For a large change, open a
discussion first. No adapter is needed for these, which the CI also runs:

```sh
scripts/build.sh             # Linux, or the MSYS2 UCRT64 console on Windows; --deps installs what it needs
scripts/run-tests.sh         # tests with synthetic signals
scripts/radio-sim-test.sh    # the radio, with synthetic recordings
```

## Code

[CLAUDE.md](CLAUDE.md) (in Spanish) has the full practices. In short:

- The smallest change that solves the problem, and each decision in one place.
- A failing test first, then the change. If only the adapter can test it, say so instead of writing a poor test.
- Logic in pure functions, outside the widgets. Windows are tested through their controls.
- New tests go in `CMakeLists.txt` and in the `TESTS` list of `scripts/run-tests.sh`.
- Comments in Spanish without accents (English in `src/radio` and `src/kp_ext`), lines of up to 120 columns.
- UI texts in English inside `tr()`, with their Spanish translation in `translations/FPV-PitScope_es.ts`.
- Don't modify the submodules in `third_party/`: improvements to kepyur or fpvDROID go to those projects.

## Commits and pull requests

- Small commits, each one checkable on its own. Messages in Spanish: a short title and, in the body, why, what and how
  it was tested. If you don't write Spanish, English is fine.
- Branch from `main`. The pull request has its title and description in English and then in Spanish; if you only write
  one of them, say so and we'll add the other.
- Say what you tested and what you didn't, above all with real hardware.
- Contributions are published under the project's license, [GPL-2.0](LICENSE).

---

# Contribuir a FPV-PitScope

¡Gracias por ayudar! En español o en inglés, como prefieras. Al participar aceptas el
[código de conducta](docs/codigo-de-conducta.md).

## Sin escribir código

- [Informe de hardware](https://github.com/Pwn3dP4nd4/FPV-PitScope/issues/new?template=hardware_report.yml),
  [opinión tras un día de carreras](https://github.com/Pwn3dP4nd4/FPV-PitScope/issues/new?template=race_day_feedback.yml),
  [medición del analizador](https://github.com/Pwn3dP4nd4/FPV-PitScope/issues/new?template=measurement.yml)
  o [aviso de un fallo](https://github.com/Pwn3dP4nd4/FPV-PitScope/issues/new?template=bug_report.yml).
- Ideas y preguntas: [Discussions](https://github.com/Pwn3dP4nd4/FPV-PitScope/discussions).
- Problemas de seguridad: en privado, ver [SECURITY.md](SECURITY.md#política-de-seguridad).
- Traducciones: ver [Traducciones](README.es.md#traducciones).

## Compilar y probar

[Compilar](README.es.md#compilar) explica cómo clonar (sin `--recursive`) y compilar. Si el cambio es grande, abre antes
una discusión. Esto no necesita adaptador, y es lo que también ejecuta la CI:

```sh
scripts/build.sh             # Linux, o la consola MSYS2 UCRT64 en Windows; --deps instala lo necesario
scripts/run-tests.sh         # pruebas con señales sintéticas
scripts/radio-sim-test.sh    # la radio, con grabaciones sintéticas
```

## Código

[CLAUDE.md](CLAUDE.md) tiene las prácticas completas. En resumen:

- El cambio más pequeño que resuelve el problema, y cada decisión en un solo sitio.
- Primero la prueba que falla y luego el cambio. Si solo se puede probar con el adaptador, dilo en vez de escribir una
  prueba mala.
- La lógica, en funciones puras fuera de los widgets. Las ventanas se prueban por sus controles.
- Las pruebas nuevas se añaden a `CMakeLists.txt` y a la lista `TESTS` de `scripts/run-tests.sh`.
- Comentarios en español sin tildes (en inglés en `src/radio` y `src/kp_ext`) y líneas de hasta 120 columnas.
- Textos de la interfaz en inglés dentro de `tr()`, con su traducción en `translations/FPV-PitScope_es.ts`.
- No modifiques los submódulos de `third_party/`: las mejoras de kepyur o fpvDROID van a esos proyectos.

## Commits y pull requests

- Commits pequeños, que se puedan comprobar por separado. Mensajes en español: título corto y, en el cuerpo, por qué,
  qué y cómo se ha probado.
- Crea la rama desde `main`. La pull request lleva título y descripción en inglés y luego en español; si solo escribes
  uno de los dos, dilo y añadimos el otro.
- Di qué has probado y qué no, sobre todo con hardware real.
- Las contribuciones se publican con la licencia del proyecto, [GPL-2.0](LICENSE).
