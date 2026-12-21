#pragma once
// La conexion con RotorHazard (src/rotorhazard.h): pregunta a su plugin por el estado cada kPollMs, de una en una,
// y dice lo que contesta (replied) o que no contesta (unreachable). Solo en el escritorio: la version web va por
// https y el navegador no deja pedir a un http:// de la red local.
#include <QObject>
#include <QString>

#include "rotorhazard.h"

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

namespace rotorhazard {

// medio segundo: la carrera empieza y para con un retraso que no se nota, y el plugin solo lee lo que ya tiene
constexpr int kPollMs = 500;
// sin respuesta en esto, no contesta (en la red local contesta en milisegundos)
constexpr int kTimeoutMs = 2000;

class Link : public QObject {
    Q_OBJECT
public:
    explicit Link(QObject *parent = nullptr);
    // base: la de baseUrl ("http://host:5000"); vacia, deja de preguntar
    void setBase(const QString &base);
    QString base() const { return base_; }

signals:
    void replied(const rotorhazard::Reply &reply);
    void unreachable(const QString &why);

private:
    void ask();

    QString base_;
    QNetworkAccessManager *net_;
    QTimer *timer_;
    QNetworkReply *pending_ = nullptr;
};

}  // namespace rotorhazard
