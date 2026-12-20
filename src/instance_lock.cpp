#include "instance_lock.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

InstanceLock::InstanceLock(const QString &path, int waitMs) : lock_(path) {
    // sin caducar por tiempo: por defecto, un cerrojo de mas de 30 s se daria por caducado con la app aun abierta.
    // Caduca solo si la copia que lo tiene ya no vive
    lock_.setStaleLockTime(0);
    QDir().mkpath(QFileInfo(path).absolutePath());
    acquired_ = lock_.tryLock(waitMs);
}

qint64 InstanceLock::ownerPid() const {
    qint64 pid = 0;
    QString host, app;
    return lock_.getLockInfo(&pid, &host, &app) ? pid : 0;
}

QString appLockPath() {
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + QStringLiteral("/app.lock");
}
