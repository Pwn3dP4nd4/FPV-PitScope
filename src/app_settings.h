#pragma once
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QString>

#include "app_name.h"

// Copia el .ini del nombre anterior al del nombre nuevo si este aun no existe (la primera vez tras el cambio de
// nombre). El anterior se deja: si se vuelve a la version vieja, sigue con sus ajustes. Devuelve si copio.
inline bool copyLegacySettings(const QString &legacyPath, const QString &path) {
    if (QFile::exists(path) || !QFile::exists(legacyPath)) return false;
    QDir().mkpath(QFileInfo(path).absolutePath());
    return QFile::copy(legacyPath, path);
}

// El .ini de la aplicacion: %APPDATA%\FPV-PitScope (Windows) o ~/.config/FPV-PitScope (Linux). En el navegador, el
// localStorage de la pagina: un .ini iria a la memoria de la pagina y se perderia al recargarla (medido).
// Uno solo por proceso (inline: la misma variable estatica en todas las unidades), compartido por la ventana
// principal, los analizadores y los nombres de canal: lo que escribe uno lo ven los demas.
inline QSettings &appSettings() {
#ifdef Q_OS_WASM
    // WebLocalStorageFormat, no WebIndexedDBFormat: es sincrono (IndexedDB carga despues) y los ajustes son pocos
    static QSettings s(QSettings::WebLocalStorageFormat, QSettings::UserScope, QString::fromLatin1(kAppName),
                       QString::fromLatin1(kAppName));
    return s;
#else
    static const bool copied = [] {
        const auto iniOf = [](const char *name) {
            return QSettings(QSettings::IniFormat, QSettings::UserScope, QString::fromLatin1(name),
                             QString::fromLatin1(name)).fileName();
        };
        return copyLegacySettings(iniOf(kLegacyAppName), iniOf(kAppName));
    }();
    (void)copied;
    static QSettings s(QSettings::IniFormat, QSettings::UserScope, QString::fromLatin1(kAppName),
                       QString::fromLatin1(kAppName));
    return s;
#endif
}

// "Recordar" del analizador de 5,8 GHz: cuantos segundos promedia. Hasta la v0.23 se elegia en barridos, de ~3 s
// entonces (analyzer/memory: 5, 10, 20 o 40); el ajuste viejo se deja, por si se vuelve a esa version
inline int analyzerMemoryS(const QSettings &s) {
    return s.value("analyzer/memoryS", 3 * s.value("analyzer/memory", 20).toInt()).toInt();
}
// Lo mismo para la "Media" del analizador ELRS (elrs/memory), con sus barridos de ~0,5 s: 5 (2,5 s) pasan a 3 s
inline int elrsMemoryS(const QSettings &s) {
    return s.value("elrs/memoryS", (s.value("elrs/memory", 20).toInt() + 1) / 2).toInt();
}
