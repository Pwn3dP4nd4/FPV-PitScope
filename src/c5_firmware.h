#pragma once
#include "app_name.h"

#include <QCoreApplication>
#include <QString>

// Como instalar el firmware ESPsoup en el ESP32-C5: la seccion del README en el idioma de la app (en espanol, la del
// README.es.md). En el aviso de firmware incompatible (C5Backend) y en Ayuda (MainWindow), que se compila aunque no
// haya C5 (sin Qt SerialPort). Contexto "C5Backend": donde ya estaba su traduccion
inline QString c5FirmwareUrl() {
    return QString::fromLatin1(kRepoUrl) +
           QCoreApplication::translate("C5Backend", "/blob/main/README.md#esp32-c5-board-espsoup-firmware");
}
