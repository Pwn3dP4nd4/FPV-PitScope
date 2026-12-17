#include "update_check.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTimer>
#include <QVersionNumber>

#include "app_name.h"

namespace updates {

std::optional<QString> latestVersion(const QByteArray &json) {
    const QString tag = QJsonDocument::fromJson(json).object().value(QStringLiteral("tag_name")).toString();
    // viene de fuera: solo numeros (lo que sale en el aviso no puede traer nada mas)
    static const QRegularExpression version(QStringLiteral("^v?(\\d{1,4}(\\.\\d{1,4}){1,3})$"));
    const auto m = version.match(tag);
    if (!m.hasMatch()) return std::nullopt;
    return m.captured(1);
}

bool isNewer(const QString &version, const QString &current) {
    return QVersionNumber::fromString(version) > QVersionNumber::fromString(current);
}

QUrl Checker::latestApiUrl() {
    // kRepoUrl es https://github.com/<repo>: la API, en api.github.com/repos/<repo>
    const QString repo = QUrl(QString::fromLatin1(kRepoUrl)).path();
    return QUrl(QStringLiteral("https://api.github.com/repos") + repo + QStringLiteral("/releases/latest"));
}

Checker::Checker(const QString &current, const QUrl &url, QObject *parent)
    : QObject(parent), current_(current), url_(url), net_(new QNetworkAccessManager(this)), timer_(new QTimer(this)) {
    timer_->setInterval(60 * 60 * 1000);  // cada hora, como la web; GitHub deja 60 preguntas por hora sin cuenta
    connect(timer_, &QTimer::timeout, this, &Checker::ask);
}

void Checker::start() {
    ask();
    timer_->start();
}

void Checker::ask() {
    QNetworkRequest req(url_);
    // GitHub rechaza las preguntas sin User-Agent; solo el nombre y la version de la app
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("%1/%2").arg(QString::fromLatin1(kAppName), current_));
    req.setRawHeader("Accept", "application/vnd.github+json");
    req.setTransferTimeout(30 * 1000);
    QNetworkReply *reply = net_->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) return;  // sin red: ya preguntara otra vez
        const auto v = latestVersion(reply->readAll());
        if (!v || !isNewer(*v, current_) || *v == told_) return;
        told_ = *v;
        emit available(*v);
    });
}

}  // namespace updates
