#pragma once
#include <QString>

// Donde instalar el firmware del ESP32-C5: el instalador de pitscope-c5 (el fork de ESPsoup de esta app) en la version
// web, web/c5-firmware, con la release fijada en scripts/c5-firmware.env y copia de la flash antes si se quiere. Va por
// Web Serial: en Chrome o Edge de un ordenador. En el aviso de firmware incompatible (C5Backend) y en Ayuda
// (MainWindow), que se compila aunque no haya C5 (sin Qt SerialPort). La app tambien funciona con ESPsoup (por CAPS)
inline QString c5FirmwareUrl() { return QStringLiteral("https://pwn3dp4nd4.com/FPV-PitScope/c5-firmware/"); }
