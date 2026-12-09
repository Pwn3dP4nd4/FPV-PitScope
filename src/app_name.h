#pragma once

// El nombre de la aplicacion, igual en todas partes: titulo de la ventana, .ini, log, carpetas de grabaciones y
// capturas, .desktop y acceso directo. Los ficheros de fuera de C++ (CMake, scripts, INF) lo repiten a mano.
inline constexpr char kAppName[] = "FPV-PitScope";
inline constexpr char kRepoUrl[] = "https://github.com/Pwn3dP4nd4/FPV-PitScope";  // Ayuda > Manual, Acerca de, avisos

// El nombre hasta la 0.14 (FPVDesktopWiFiReceiver): de su .ini se copian los ajustes la primera vez
inline constexpr char kLegacyAppName[] = "FPVDesktopWiFiReceiver";
