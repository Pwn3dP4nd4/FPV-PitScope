#include "self_update.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>

#include <memory>

#include "log.h"
#include "net_limit.h"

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

// lo apartado que Windows no deja borrar (una DLL en uso si se puede cambiar de nombre): se borra al abrir otra vez
const QString kDropped = QStringLiteral(".dropped");

// Una instalacion en curso: los ficheros que cambia, y si ya habia uno (que pasa a .old)
struct Step {
    QString rel;
    bool hadOld;
};

QString journalPath(const QString &appDir) { return appDir + QLatin1Char('/') + QString::fromLatin1(kJournal); }

bool writeJournal(const QString &appDir, const QVector<Step> &steps) {
    QJsonArray files;
    for (const Step &s : steps) files.append(QJsonObject{{"file", s.rel}, {"old", s.hadOld}});
    QSaveFile f(journalPath(appDir));
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(files).toJson());
    return f.commit();
}

// el fichero que hay en path, fuera de ahi: borrado o, si esta en uso, con otro nombre
bool clear(const QString &path) {
    if (!QFile::exists(path) || QFile::remove(path)) return true;
    QFile::remove(path + kDropped);
    return QFile::rename(path, path + kDropped);
}

bool undo(const QString &appDir, const Step &s) {
    const QString to = appDir + QLatin1Char('/') + s.rel;
    if (!s.hadOld) return clear(to);
    if (!QFile::exists(to + kOld)) return QFile::exists(to);  // a este no se llego: sigue el de antes
    return clear(to) && QFile::rename(to + kOld, to);
}

// un fichero: el que habia, a .old; el nuevo, en su sitio
bool moveOne(const QString &from, const QString &to, bool had) {
    if (!QDir().mkpath(QFileInfo(to).absolutePath())) return false;
    return (!had || QFile::rename(to, to + kOld)) && QFile::rename(from, to);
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

bool install(const QString &appDir, const QString &from, const QString &last, const Progress &progress) {
    if (!recover(appDir)) return false;
    QStringList rels = filesIn(from);
    if (rels.removeOne(last)) rels << last;
    QVector<Step> steps;
    for (const QString &rel : rels) {
        const QString to = appDir + QLatin1Char('/') + rel;
        const QFileInfo at(to);
        // un .old de antes no puede quedar: recover lo tomaria por el de esta version
        if (at.isDir() || !clear(to + kOld)) {
            KP_LOGW("actualizar: no se puede poner %s; no se instala", qPrintable(rel));
            return false;
        }
        steps.push_back({rel, at.exists()});
    }
    if (!writeJournal(appDir, steps)) return false;
    int done = 0;
    for (const Step &s : steps) {
        if (moveOne(from + QLatin1Char('/') + s.rel, appDir + QLatin1Char('/') + s.rel, s.hadOld)) {
            if (progress) progress(++done, static_cast<int>(steps.size()));
            continue;
        }
        KP_LOGW("actualizar: no se puede poner %s; se deja como estaba", qPrintable(s.rel));
        recover(appDir);
        return false;
    }
    return QFile::remove(journalPath(appDir)) || (recover(appDir), false);
}

bool recover(const QString &appDir) {
    QFile f(journalPath(appDir));
    if (!f.exists()) return true;
    if (!f.open(QIODevice::ReadOnly)) return false;
    const QJsonArray files = QJsonDocument::fromJson(f.readAll()).array();
    f.close();
    bool ok = true;
    for (const QJsonValue &v : files) {
        const Step s{v.toObject().value(QLatin1String("file")).toString(),
                     v.toObject().value(QLatin1String("old")).toBool()};
        // el apunte es de la app, pero esta en su carpeta: nada de rutas que se salgan de ella
        if (s.rel.isEmpty() || QDir::isAbsolutePath(s.rel) || QDir::cleanPath(s.rel).startsWith(QLatin1String("..")))
            continue;
        if (undo(appDir, s)) continue;
        KP_LOGE("actualizar: no se puede devolver %s", qPrintable(s.rel));
        ok = false;
    }
    if (!ok) return false;
    KP_LOGW("actualizar: una instalacion a medias, deshecha");
    return f.remove();
}

void removeLeftovers(const QString &appDir) {
    if (!QFile::exists(appDir + QLatin1Char('/') + QString::fromLatin1(kMarker)) &&
        !QFile::exists(journalPath(appDir)))
        return;
    QDir(appDir + QStringLiteral("/.update")).removeRecursively();
    if (!recover(appDir)) return;  // los .old hacen falta
    for (const QString &rel : filesIn(appDir))
        if (rel.endsWith(kOld) || rel.endsWith(kDropped))
            QFile::remove(appDir + QLatin1Char('/') + rel);  // en uso aun: a la proxima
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
    limitReply(reply, kMaxPackageBytes);
    const auto save = [reply, file, hash] {  // si no cabe (disco lleno), QFile lo recuerda en error()
        const QByteArray chunk = reply->readAll();
        hash->addData(chunk);
        file->write(chunk);
    };
    connect(reply, &QNetworkReply::readyRead, this, save);
    connect(reply, &QNetworkReply::finished, this, [this, reply, file, hash, release, package, save] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) return fail(release.version, "sin descargar");
        save();
        file->close();
        if (file->error() != QFileDevice::NoError) return fail(release.version, "no se puede escribir el paquete");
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

bool Updater::installReady(const Progress &progress) {
    if (readyRoot_.isEmpty()) return false;
    const bool ok = install(appDir_, readyRoot_, exeName_, progress);
    readyRoot_.clear();
    QDir(staging()).removeRecursively();
    if (ok) KP_LOGI("actualizar: instalada");
    return ok;
}

}  // namespace updates
