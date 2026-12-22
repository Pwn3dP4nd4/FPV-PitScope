#pragma once
#include <QFile>
#include <QFileInfo>
#include <QString>

inline constexpr qint64 kMaxLogBytes = 10 * 1024 * 1024;

// El log se abre siempre anadiendo: al pasar de max se aparta en <path>.1 (el apartado antes se borra) y se empieza
// otro. Asi ocupa como mucho unas dos veces max. Devuelve si lo aparto (otra copia de la app abierta puede tenerlo
// cogido en Windows: a la proxima)
inline bool rotateLog(const QString &path, qint64 max = kMaxLogBytes) {
    if (QFileInfo(path).size() <= max) return false;
    const QString old = path + QStringLiteral(".1");
    QFile::remove(old);
    return QFile::rename(path, old);
}
