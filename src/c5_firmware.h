#pragma once
#include <QString>

// Donde instalar el firmware ESPsoup en el ESP32-C5: la app web de ESPsoup, en su pestana Device (?tab=device), que
// abre Firmware > instalar, actualizar o hacer copia (con copia antes y verificacion). Va por Web Serial: en Chrome o
// Edge de un ordenador. En el aviso de firmware incompatible (C5Backend) y en Ayuda (MainWindow), que se compila
// aunque no haya C5 (sin Qt SerialPort). Sin traducir: esa app elige sola el idioma
inline QString c5FirmwareUrl() { return QStringLiteral("https://app.espsoup.com/?tab=device"); }
