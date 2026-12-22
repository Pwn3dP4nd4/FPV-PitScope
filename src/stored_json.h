#pragma once
#include <QByteArray>
#include <QJsonDocument>
#include <QLatin1String>
#include <QSettings>
#include <QString>

#include "log.h"

// lo guardado en key no se puede leer (hasta que se vuelva a guardar): la ventana lo dice
inline bool isDamaged(const QByteArray &json) { return !json.isEmpty() && !QJsonDocument::fromJson(json).isObject(); }
inline bool isDamaged(const QSettings &s, const char *key) {
    return isDamaged(s.value(QLatin1String(key)).toByteArray());
}

// Un JSON guardado en un ajuste (las mangas, el registro de pilotos). Uno que no se puede leer se tomaba por vacio y al
// guardar otra vez se perdia: antes de eso queda una copia en <key>Damaged, para recuperarlo a mano.
inline QByteArray readStoredJson(QSettings &s, const char *key) {
    const QString name = QLatin1String(key), kept = name + QLatin1String("Damaged");
    const QByteArray json = s.value(name).toByteArray();
    if (!isDamaged(json)) return json;
    if (s.value(kept).toByteArray() != json) {
        s.setValue(kept, QString::fromUtf8(json));
        KP_LOGE("ajustes: %s esta danado y no se puede leer; copia en %s", key, qPrintable(kept));
    }
    return {};
}
