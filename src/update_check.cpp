#include "update_check.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTimer>
#include <QVersionNumber>

#include "app_name.h"
#include "net_limit.h"

namespace updates {

namespace {
// el paquete que acaba en suffix, si viene de las releases de este repo (https) y con su SHA-256
void readAsset(const QJsonArray &assets, const QString &suffix, Release &r) {
    const QString from = QString::fromLatin1(kRepoUrl) + QStringLiteral("/releases/download/");
    static const QRegularExpression digest(QStringLiteral("^sha256:([0-9a-f]{64})$"));
    for (const QJsonValue &v : assets) {
        const QJsonObject a = v.toObject();
        const QString url = a.value(QStringLiteral("browser_download_url")).toString();
        if (!a.value(QStringLiteral("name")).toString().endsWith(suffix) || !url.startsWith(from)) continue;
        const auto m = digest.match(a.value(QStringLiteral("digest")).toString());
        if (!m.hasMatch()) return;
        r.asset = QUrl(url);
        r.sha256 = QByteArray::fromHex(m.captured(1).toLatin1());
        return;
    }
}
}  // namespace

std::optional<Release> latestRelease(const QByteArray &json, const QString &suffix) {
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    // viene de fuera: solo numeros (lo que sale en el aviso no puede traer nada mas)
    static const QRegularExpression version(QStringLiteral("^v?(\\d{1,4}(\\.\\d{1,4}){1,3})$"));
    const auto m = version.match(o.value(QStringLiteral("tag_name")).toString());
    if (!m.hasMatch()) return std::nullopt;
    Release r{m.captured(1), {}, {}, o.value(QStringLiteral("body")).toString().left(kMaxNotes)};
    readAsset(o.value(QStringLiteral("assets")).toArray(), suffix, r);
    return r;
}

QString assetSuffix() {
#ifdef Q_OS_WIN
    return QStringLiteral("-windows-x64.zip");
#else
    return QStringLiteral("-linux-x64.tar.gz");
#endif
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

void Checker::stop() { timer_->stop(); }

void Checker::ask() {
    QNetworkRequest req(url_);
    // GitHub rechaza las preguntas sin User-Agent; solo el nombre y la version de la app
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("%1/%2").arg(QString::fromLatin1(kAppName), current_));
    req.setRawHeader("Accept", "application/vnd.github+json");
    req.setTransferTimeout(30 * 1000);
    QNetworkReply *reply = net_->get(req);
    limitReply(reply, kMaxJsonReply);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) return;  // sin red: ya preguntara otra vez
        const auto r = latestRelease(reply->readAll(), assetSuffix());
        if (!r || !isNewer(r->version, current_) || r->version == told_) return;
        told_ = r->version;
        emit available(*r);
    });
}

}  // namespace updates
