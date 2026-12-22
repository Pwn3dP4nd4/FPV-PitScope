# Security policy

**English** · [Español](#política-de-seguridad)

## Supported versions

Only the [latest release](https://github.com/Pwn3dP4nd4/FPV-PitScope/releases/latest) and the published
[web version](https://pwn3dp4nd4.com/FPV-PitScope/) get security fixes. Please check that the problem is still there.

## Reporting a vulnerability

**Don't put the details in a public issue, discussion or pull request.**

1. Use [**Report a vulnerability**](https://github.com/Pwn3dP4nd4/FPV-PitScope/security/advisories/new), in the
   *Security* tab: only the maintainer sees it.
2. If that page is not available, open an [issue](https://github.com/Pwn3dP4nd4/FPV-PitScope/issues/new) that only says
   you want to report a security problem, and you will get a private way to send it.

Include the version, the operating system, how to reproduce it and what an attacker could do. English or Spanish. This
is a spare-time project: there is no fixed response time and no bug bounty.

## What counts

For example: the app's updater, the Windows driver installer (`scripts/windows-driver.ps1`), the data read from an
ESP32-C5 board or from RotorHazard, saved reports, and the web version with its firmware installer.

Problems in the projects this app uses (kepyur, fpvDROID, wifi-sdr, Qt...) are best reported to them; tell us too if
they affect FPV-PitScope. For the board's firmware, go to
[fpvpitscope-c5-firmware](https://github.com/Pwn3dP4nd4/fpvpitscope-c5-firmware). Crashes and errors with no security
impact are normal [bug reports](https://github.com/Pwn3dP4nd4/FPV-PitScope/issues/new?template=bug_report.yml).

---

# Política de seguridad

## Versiones con soporte

Solo reciben arreglos de seguridad la [última versión](https://github.com/Pwn3dP4nd4/FPV-PitScope/releases/latest) y la
[versión web](https://pwn3dp4nd4.com/FPV-PitScope/) publicada. Comprueba antes que el problema sigue ahí.

## Avisar de una vulnerabilidad

**No pongas los detalles en una issue, una discusión o una pull request: son públicas.**

1. Usa [**Report a vulnerability**](https://github.com/Pwn3dP4nd4/FPV-PitScope/security/advisories/new), en la pestaña
   *Security*: solo lo ve quien mantiene el proyecto.
2. Si esa página no está disponible, abre una [issue](https://github.com/Pwn3dP4nd4/FPV-PitScope/issues/new) que solo
   diga que quieres avisar de un problema de seguridad, y se te dará una forma privada de enviarlo.

Incluye la versión, el sistema operativo, cómo reproducirlo y qué podría hacer un atacante. En español o en inglés. Es
un proyecto hecho en ratos libres: no hay plazo fijo de respuesta ni recompensas.

## Qué cuenta

Por ejemplo: el actualizador de la app, el instalador del driver de Windows (`scripts/windows-driver.ps1`), los datos que
llegan de una placa ESP32-C5 o de RotorHazard, los informes guardados y la versión web con su instalador de firmware.

Los problemas de los proyectos que usa esta app (kepyur, fpvDROID, wifi-sdr, Qt...) es mejor comunicarlos allí; avisa
también aquí si afectan a FPV-PitScope. Para el firmware de la placa, ve a
[fpvpitscope-c5-firmware](https://github.com/Pwn3dP4nd4/fpvpitscope-c5-firmware). Los cierres y errores sin efecto en la
seguridad son [fallos normales](https://github.com/Pwn3dP4nd4/FPV-PitScope/issues/new?template=bug_report.yml).
