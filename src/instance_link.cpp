#include "instance_link.h"
#include "app_name.h"

#include <QCryptographicHash>
#include <QLocalServer>
#include <QLocalSocket>
#include <QStandardPaths>

namespace {
constexpr int kWaitMs = 1000;  // conectar y entregar, en la misma maquina: al momento si la primera responde
const QByteArray kShow = QByteArrayLiteral("show ");
}  // namespace

InstanceLink::InstanceLink(QObject *parent) : QObject(parent), server_(new QLocalServer(this)) {
    server_->setSocketOptions(QLocalServer::UserAccessOption);  // solo este usuario
    connect(server_, &QLocalServer::newConnection, this, [this] {
        while (QLocalSocket *s = server_->nextPendingConnection()) {
            connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
            // una linea: "show <permiso>"; lo demas no es de la app y se ignora
            connect(s, &QLocalSocket::readyRead, this, [this, s] {
                if (!s->canReadLine()) return;
                const QByteArray line = s->readLine().trimmed();
                if (line.startsWith(kShow.trimmed()))
                    emit showRequested(QString::fromUtf8(line.mid(kShow.size()).trimmed()));
                s->disconnectFromServer();
            });
        }
    });
}

bool InstanceLink::listen(const QString &name) {
    QLocalServer::removeServer(name);
    return server_->listen(name);
}

bool InstanceLink::askToShow(const QString &name, const QString &activationToken) {
    QLocalSocket s;
    s.connectToServer(name);
    if (!s.waitForConnected(kWaitMs)) return false;
    s.write(kShow + activationToken.toUtf8() + '\n');
    if (!s.waitForBytesWritten(kWaitMs)) return false;
    // la primera cierra al leerlo: si no lo hace (colgada), no se ha mostrado
    return s.state() == QLocalSocket::UnconnectedState || s.waitForDisconnected(kWaitMs);
}

QString appLinkName() {
    const QByteArray where = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation).toUtf8();
    return QStringLiteral("%1-%2").arg(QLatin1String(kAppName),
                                       QString::fromLatin1(QCryptographicHash::hash(where, QCryptographicHash::Sha1)
                                                               .toHex()
                                                               .left(12)));
}
