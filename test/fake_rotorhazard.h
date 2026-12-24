#pragma once
// Un RotorHazard falso para las pruebas: un servidor HTTP local que contesta a cualquier GET con body (el JSON del
// plugin fpvpitscope-rotorhazard, o lo que se quiera probar). Sin RotorHazard ni red de verdad.
#include <QByteArray>
#include <QHostAddress>
#include <QString>
#include <QTcpServer>
#include <QTcpSocket>

class FakeRotorHazard : public QTcpServer {
public:
    QByteArray body;
    QByteArray status = "200 OK";  // "404 NOT FOUND": RotorHazard sin el plugin
    int requests = 0;
    QByteArray lastPath;
    bool sayLength = true;  // false: sin Content-Length (el cuerpo acaba al cerrar)

    FakeRotorHazard() {
        connect(this, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *s = nextPendingConnection()) {
                connect(s, &QTcpSocket::readyRead, s, [this, s] {
                    const QByteArray req = s->readAll();
                    if (!req.contains("\r\n\r\n")) return;
                    requests++;
                    lastPath = req.split(' ').value(1);
                    s->write("HTTP/1.1 " + status + "\r\nContent-Type: application/json\r\nConnection: close\r\n");
                    if (sayLength) s->write("Content-Length: " + QByteArray::number(body.size()) + "\r\n");
                    s->write("\r\n" + body);
                    s->disconnectFromHost();
                });
                connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
            }
        });
        listen(QHostAddress::LocalHost);
    }
    QString address() const { return QStringLiteral("127.0.0.1:%1").arg(serverPort()); }
};

// el estado del plugin: manga, estado y los puestos "Ana=5658,=5732,Bea=5843" (sin nombre: puesto libre). Con
// elapsedMs, el reloj de su carrera y las vueltas de cada puesto (laps, por orden: el JSON de cada lista)
inline QByteArray rhState(const QString &heat, const QString &status, const QString &seats, int elapsedMs = -1,
                          const QList<QByteArray> &laps = {}) {
    QByteArray s = "{\"format\": 1, \"plugin\": \"0.1.0\", \"heat\": ";
    s += heat.isEmpty() ? QByteArray("null") : "{\"id\": 1, \"name\": \"" + heat.toUtf8() + "\"}";
    s += ", \"status\": \"" + status.toUtf8() + "\"";
    if (elapsedMs >= 0) s += ", \"elapsed_ms\": " + QByteArray::number(elapsedMs);
    s += ", \"seats\": [";
    const QStringList list = seats.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (int i = 0; i < list.size(); i++) {
        const QString who = list[i].section(QLatin1Char('='), 0, 0), mhz = list[i].section(QLatin1Char('='), 1);
        s += (i ? ", " : "") + QByteArray("{\"seat\": ") + QByteArray::number(i) + ", \"pilot\": " +
             (who.isEmpty() ? QByteArray("null") : "{\"id\": " + QByteArray::number(i + 1) + ", \"callsign\": \"" +
                                                       who.toUtf8() + "\", \"name\": \"\"}") +
             ", \"frequency\": " + mhz.toUtf8() + ", \"band\": null, \"channel\": null" +
             (laps.value(i).isEmpty() ? QByteArray() : ", \"laps\": " + laps[i]) + "}";
    }
    return s + "]}";
}
