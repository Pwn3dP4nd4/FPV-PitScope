#include "rotorhazard_link.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

#include "net_limit.h"

namespace rotorhazard {

Link::Link(QObject *parent) : QObject(parent), net_(new QNetworkAccessManager(this)), timer_(new QTimer(this)) {
    timer_->setInterval(kPollMs);
    connect(timer_, &QTimer::timeout, this, &Link::ask);
}

void Link::setBase(const QString &base) {
    if (base == base_) return;
    base_ = base;
    if (pending_) {
        pending_->disconnect(this);  // la respuesta de la direccion de antes ya no cuenta
        pending_->abort();
        pending_ = nullptr;
    }
    if (base_.isEmpty()) {
        timer_->stop();
        return;
    }
    timer_->start();
    ask();
}

void Link::ask() {
    if (pending_ || base_.isEmpty()) return;  // de una en una: si tarda, se espera a esa
    QNetworkRequest req(QUrl(stateUrl(base_)));
    req.setTransferTimeout(kTimeoutMs);
    pending_ = net_->get(req);
    limitReply(pending_, kMaxJsonReply);
    connect(pending_, &QNetworkReply::finished, this, [this, r = pending_] {
        r->deleteLater();
        pending_ = nullptr;
        // un 404 es RotorHazard sin el plugin: contesta, y parse dice que no es su pagina
        if (r->error() != QNetworkReply::NoError && r->error() != QNetworkReply::ContentNotFoundError) {
            emit unreachable(r->errorString());
            return;
        }
        emit replied(parse(r->readAll()));
    });
}

}  // namespace rotorhazard
