#include "self_update.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QStandardPaths>

#include <memory>
#include <vector>

#include "log.h"

namespace updates {

namespace {
const QString kOld = QStringLiteral(".old");

// las rutas relativas de los ficheros de dir, en orden
QStringList filesIn(const QString &dir) {
    QStringList out;
    QDirIterator it(dir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) out << QDir(dir).relativeFilePath(it.next());
    out.sort();
    return out;
}

// QFileInfo::isWritable no sirve con carpetas en Windows (Archivos de programa sale escribible): se prueba
bool writable(const QString &dir) {
    QFile probe(dir + QStringLiteral("/.update-probe"));
    if (!probe.open(QIODevice::WriteOnly)) return false;
    probe.remove();
    return true;
}

// La carpeta con el ejecutable: la raiz (el zip de Windows) o su unica subcarpeta (el tar.gz de Linux). Un fichero,
// no QFile::exists: en Linux la carpeta del tar.gz se llama igual que el ejecutable (FPV-PitScope/FPV-PitScope)
QString packageRoot(const QString &dir, const QString &exeName) {
    const auto hasExe = [&exeName](const QString &d) { return QFileInfo(d + QLatin1Char('/') + exeName).isFile(); };
    if (hasExe(dir)) return dir;
    const QStringList subs = QDir(dir).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    if (subs.size() == 1 && hasExe(dir + QLatin1Char('/') + subs[0])) return dir + QLatin1Char('/') + subs[0];
    return {};
}

struct Moved {
    QString from, to;
    bool hadOld;  // habia uno en to: ahora es to.old
};

void undo(const std::vector<Moved> &done) {
    for (auto it = done.rbegin(); it != done.rend(); ++it) {
        QFile::rename(it->to, it->from);
        if (it->hadOld) QFile::rename(it->to + kOld, it->to);
    }
}

// un fichero: el que habia, a .old; el nuevo, en su sitio
bool moveOne(const QString &from, const QString &to, std::vector<Moved> &done) {
    if (!QDir().mkpath(QFileInfo(to).absolutePath()) || QFileInfo(to).isDir()) return false;
    const bool had = QFile::exists(to);
    if (had) {
        QFile::remove(to + kOld);  // de una actualizacion anterior que no se pudo borrar
        if (!QFile::rename(to, to + kOld)) return false;
    }
    if (!QFile::rename(from, to)) {
        if (had) QFile::rename(to + kOld, to);
        return false;
    }
    done.push_back({from, to, had});
    return true;
}
}  // namespace

bool canInstallIn(const QString &appDir) {
    return QFile::exists(appDir + QLatin1Char('/') + QString::fromLatin1(kMarker)) && writable(appDir) &&
           !tarProgram().isEmpty();
}

QString tarProgram() {
#ifdef Q_OS_WIN
    // el de System32 (bsdtar), no el primero del PATH (el de MSYS2 no abre zip)
    const QString tar = qEnvironmentVariable("SystemRoot") + QStringLiteral("/System32/tar.exe");
    return QFile::exists(tar) ? tar : QString();
#else
    return QStandardPaths::findExecutable(QStringLiteral("tar"));
#endif
}

bool install(const QString &appDir, const QString &from) {
    std::vector<Moved> done;
    for (const QString &rel : filesIn(from)) {
        if (moveOne(from + QLatin1Char('/') + rel, appDir + QLatin1Char('/') + rel, done)) continue;
        KP_LOGW("actualizar: no se puede poner %s; se deja como estaba", qPrintable(rel));
        undo(done);
        return false;
    }
    return true;
}

void removeLeftovers(const QString &appDir) {
    if (!QFile::exists(appDir + QLatin1Char('/') + QString::fromLatin1(kMarker))) return;
    QDir(appDir + QStringLiteral("/.update")).removeRecursively();
    for (const QString &rel : filesIn(appDir))
        if (rel.endsWith(kOld)) QFile::remove(appDir + QLatin1Char('/') + rel);  // en uso aun: a la proxima
}

Updater::Updater(const QString &appDir, const QString &exeName, QObject *parent)
    : QObject(parent), appDir_(appDir), exeName_(exeName), net_(new QNetworkAccessManager(this)) {}

QString Updater::staging() const { return appDir_ + QStringLiteral("/.update"); }

void Updater::fetch(const Release &release) {
    if (busy_ || release.asset.isEmpty()) return;
    busy_ = true;
    readyRoot_.clear();
    QDir(staging()).removeRecursively();
    QDir().mkpath(staging());
    const QString package = staging() + QLatin1Char('/') + release.asset.fileName();
    auto file = std::make_shared<QFile>(package);
    if (!file->open(QIODevice::WriteOnly)) return fail(release.version, "no se puede escribir el paquete");
    auto hash = std::make_shared<QCryptographicHash>(QCryptographicHash::Sha256);
    QNetworkRequest req(release.asset);
    req.setTransferTimeout(60 * 1000);  // sin recibir nada en un minuto
    QNetworkReply *reply = net_->get(req);
    connect(reply, &QNetworkReply::readyRead, this, [reply, file, hash] {
        const QByteArray chunk = reply->readAll();
        hash->addData(chunk);
        file->write(chunk);
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, file, hash, release, package] {
        reply->deleteLater();
        const QByteArray rest = reply->readAll();
        hash->addData(rest);
        file->write(rest);
        file->close();
        if (reply->error() != QNetworkReply::NoError) return fail(release.version, "sin descargar");
        if (hash->result() != release.sha256) return fail(release.version, "SHA-256 distinto");
        extract(package, release.version);
    });
}

void Updater::extract(const QString &package, const QString &version) {
    const QString out = staging() + QStringLiteral("/new");
    QDir().mkpath(out);
    auto *tar = new QProcess(this);
    connect(tar, &QProcess::finished, this, [this, tar, out, version](int code, QProcess::ExitStatus status) {
        tar->deleteLater();
        const QString root = packageRoot(out, exeName_);
        if (status != QProcess::NormalExit || code != 0 || root.isEmpty()) return fail(version, "paquete roto");
        readyRoot_ = root;
        busy_ = false;
        KP_LOGI("actualizar: %s descargada, lista para instalar", qPrintable(version));
        emit ready(version);
    });
    connect(tar, &QProcess::errorOccurred, this, [this, tar, version](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;  // los demas acaban en finished
        tar->deleteLater();
        fail(version, "sin tar");
    });
    tar->start(tarProgram(), {QStringLiteral("-xf"), package, QStringLiteral("-C"), out});
}

void Updater::fail(const QString &version, const char *why) {
    KP_LOGW("actualizar: %s: %s", qPrintable(version), why);
    QDir(staging()).removeRecursively();
    busy_ = false;
    emit failed(version);
}

bool Updater::installReady() {
    if (readyRoot_.isEmpty()) return false;
    const bool ok = install(appDir_, readyRoot_);
    readyRoot_.clear();
    QDir(staging()).removeRecursively();
    if (ok) KP_LOGI("actualizar: instalada");
    return ok;
}

}  // namespace updates
