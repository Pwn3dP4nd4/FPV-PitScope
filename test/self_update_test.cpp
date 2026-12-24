// Actualizarse sola (src/self_update.h): en que carpetas, instalar con vuelta atras, limpiar lo que queda, y descargar,
// comprobar y descomprimir un paquete de verdad (hecho con tar, servido como file://).
//   self_update_test        sale con 1 si algun caso falla
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QProcess>
#include <QSignalSpy>
#include <QTemporaryDir>

#include <cstdio>
#include <string>

#include "self_update.h"
#include "update_check.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-66s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

#ifdef Q_OS_WIN
const QString kExe = QStringLiteral("FPV-PitScope.exe");
#else
const QString kExe = QStringLiteral("FPV-PitScope");
#endif

void write(const QString &path, const QByteArray &data) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (f.open(QIODevice::WriteOnly)) f.write(data);
}

QByteArray read(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("(no esta)");
}

// lo que hay en una carpeta, con rutas relativas
QStringList files(const QString &dir) {
    QStringList out;
    QDirIterator it(dir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) out << QDir(dir).relativeFilePath(it.next());
    out.sort();
    return out;
}

// una carpeta de release: el ejecutable, una biblioteca en una subcarpeta y la marca
void makeRelease(const QString &dir, const QByteArray &version) {
    write(dir + QLatin1Char('/') + kExe, "exe " + version);
    write(dir + QStringLiteral("/plugins/lib.dll"), "lib " + version);
    write(dir + QLatin1Char('/') + QString::fromLatin1(updates::kMarker), "marca");
}

void where() {
    QTemporaryDir dir;
    check(!updates::canInstallIn(dir.path()), "donde: sin la marca de release, no (una compilacion de desarrollo)");
    makeRelease(dir.path(), "1");
    check(updates::canInstallIn(dir.path()) == !updates::tarProgram().isEmpty(),
          "donde: carpeta de release escribible, si (con tar)");
    check(!updates::tarProgram().isEmpty(), "donde: hay tar en este sistema");
}

void installing() {
    QTemporaryDir app, next;
    makeRelease(app.path(), "1");
    write(app.filePath(QStringLiteral("user.txt")), "mio");
    makeRelease(next.path(), "2");
    write(next.filePath(QStringLiteral("plugins/new.dll")), "nueva");
    check(updates::install(app.path(), next.path()), "instalar: sale bien");
    check(read(app.filePath(kExe)) == "exe 2" && read(app.filePath(QStringLiteral("plugins/lib.dll"))) == "lib 2" &&
              read(app.filePath(QStringLiteral("plugins/new.dll"))) == "nueva",
          "instalar: los ficheros nuevos en su sitio");
    check(read(app.filePath(QStringLiteral("user.txt"))) == "mio", "instalar: lo que no viene en el paquete, se queda");
    check(read(app.filePath(kExe + QStringLiteral(".old"))) == "exe 1", "instalar: el viejo, al lado (.old)");
    updates::removeLeftovers(app.path());
    check(!files(app.path()).join(QLatin1Char(' ')).contains(QStringLiteral(".old")),
          "al abrir la nueva: se borran los .old");

    // algo no se puede poner (aqui, un fichero donde el paquete trae una carpeta): todo como estaba
    QTemporaryDir app2, bad;
    makeRelease(app2.path(), "1");
    write(app2.filePath(QStringLiteral("zz")), "fichero");
    makeRelease(bad.path(), "2");
    write(bad.filePath(QStringLiteral("zz/dentro.txt")), "x");
    const QStringList before = files(app2.path());
    check(!updates::install(app2.path(), bad.path()), "instalar: si algo falla, lo dice");
    check(files(app2.path()) == before && read(app2.filePath(kExe)) == "exe 1",
          "instalar: si algo falla, todo como estaba");
}

// La instalacion se corta a mitad (la app cerrada, un apagon): al abrir, la version de antes entera
void interrupted() {
    QTemporaryDir app, next;
    makeRelease(app.path(), "1");
    makeRelease(next.path(), "2");
    write(next.filePath(QStringLiteral("plugins/new.dll")), "nueva");
    const QStringList before = files(app.path());
    check(updates::install(app.path(), next.path()), "cortada: (se instala, para dejarla como a medias)");
    // como si se hubiera cortado antes de llegar al ejecutable: sin la marca de acabada
    QFile::remove(app.filePath(kExe));
    QFile::rename(app.filePath(kExe + QStringLiteral(".old")), app.filePath(kExe));
    write(app.filePath(QString::fromLatin1(updates::kJournal)),
          "[{\"file\":\"auto-update.txt\",\"old\":true},{\"file\":\"plugins/lib.dll\",\"old\":true},"
          "{\"file\":\"plugins/new.dll\",\"old\":false},{\"file\":\"" + kExe.toUtf8() + "\",\"old\":true},"
          "{\"file\":\"../fuera.txt\",\"old\":false}]");
    write(QDir(app.path()).absoluteFilePath(QStringLiteral("../fuera.txt")), "de otro");
    updates::removeLeftovers(app.path());
    check(files(app.path()) == before && read(app.filePath(kExe)) == "exe 1" &&
              read(app.filePath(QStringLiteral("plugins/lib.dll"))) == "lib 1",
          "cortada: al abrir, la version de antes entera");
    const QString outside = QDir(app.path()).absoluteFilePath(QStringLiteral("../fuera.txt"));
    check(read(outside) == "de otro", "cortada: nada fuera de su carpeta");
    QFile::remove(outside);

    // un .old de una actualizacion anterior no se toma por el de esta
    write(app.filePath(kExe + QStringLiteral(".old")), "exe 0");
    QTemporaryDir bad;
    makeRelease(bad.path(), "2");
    write(app.filePath(QStringLiteral("zz")), "fichero");
    write(bad.filePath(QStringLiteral("zz/dentro.txt")), "x");
    check(!updates::install(app.path(), bad.path()) && read(app.filePath(kExe)) == "exe 1",
          "un .old de antes: no vuelve al deshacer");
}

// el paquete como lo publica la CI: zip con los ficheros en la raiz (Windows), tar.gz con la carpeta (Linux)
QString makePackage(const QString &dir) {
    const QString root = dir + QStringLiteral("/FPV-PitScope");
    makeRelease(root, "2");
    const bool zip = updates::assetSuffix().endsWith(QStringLiteral(".zip"));
    const QString out = dir + QStringLiteral("/pkg") + updates::assetSuffix();
    const QStringList args = zip ? QStringList{QStringLiteral("-a"), QStringLiteral("-cf"), out, QStringLiteral("-C"),
                                               root, QStringLiteral(".")}
                                 : QStringList{QStringLiteral("-czf"), out, QStringLiteral("-C"), dir,
                                               QStringLiteral("FPV-PitScope")};
    QProcess::execute(updates::tarProgram(), args);
    return out;
}

void fetching() {
    QTemporaryDir app, server;
    makeRelease(app.path(), "1");
    const QString pkg = makePackage(server.path());
    const QByteArray sha = QCryptographicHash::hash(read(pkg), QCryptographicHash::Sha256);
    {
        updates::Updater u(app.path(), kExe);
        QSignalSpy ready(&u, &updates::Updater::ready), failed(&u, &updates::Updater::failed);
        u.fetch({QStringLiteral("0.20.0"), QUrl::fromLocalFile(pkg), QByteArray(32, 'x')});
        failed.wait(10000);
        check(failed.size() == 1 && ready.isEmpty(), "descargar: SHA-256 distinto, falla");
        check(!u.installReady() && read(app.filePath(kExe)) == "exe 1", "descargar: tras fallar, nada que instalar");
    }
    updates::Updater u(app.path(), kExe);
    QSignalSpy ready(&u, &updates::Updater::ready);
    u.fetch({QStringLiteral("0.20.0"), QUrl::fromLocalFile(pkg), sha});
    ready.wait(10000);
    check(ready.size() == 1 && ready.value(0).value(0).toString() == QStringLiteral("0.20.0"),
          "descargar: comprobada y descomprimida, lista");
    check(read(app.filePath(kExe)) == "exe 1", "descargar: aun sin instalar (hasta pulsar Actualizar)");
    QList<int> done;  // lo que ensena la barra (src/update_progress.h)
    int total = 0;
    const auto progress = [&](int n, int of) {
        done << n;
        total = of;
    };
    check(u.installReady(progress) && read(app.filePath(kExe)) == "exe 2" &&
              read(app.filePath(QStringLiteral("plugins/lib.dll"))) == "lib 2",
          "Actualizar: instalada");
    check(total == 3 && done == QList<int>{1, 2, 3}, "Actualizar: dice como va, fichero a fichero");
    updates::removeLeftovers(app.path());
    check(files(app.path()) == files(server.path() + QStringLiteral("/FPV-PitScope")),
          "al abrir la nueva: igual que el paquete, sin restos de la descarga");
}

// El tar.gz de Linux trae la carpeta FPV-PitScope/ con el ejecutable FPV-PitScope dentro: carpeta y ejecutable con el
// mismo nombre. Aqui, con ese mismo nombre en todos los sistemas (en Windows, una carpeta FPV-PitScope.exe)
void sameNameFolder() {
    QTemporaryDir app, server;
    makeRelease(app.path(), "1");
    makeRelease(server.path() + QLatin1Char('/') + kExe, "2");
    const QString pkg = server.path() + QStringLiteral("/pkg.tar.gz");
    QProcess::execute(updates::tarProgram(), {QStringLiteral("-czf"), pkg, QStringLiteral("-C"), server.path(), kExe});
    updates::Updater u(app.path(), kExe);
    QSignalSpy ready(&u, &updates::Updater::ready);
    u.fetch({QStringLiteral("0.20.0"), QUrl::fromLocalFile(pkg),
             QCryptographicHash::hash(read(pkg), QCryptographicHash::Sha256)});
    ready.wait(10000);
    check(ready.size() == 1 && u.installReady() && read(app.filePath(kExe)) == "exe 2",
          "carpeta con el nombre del ejecutable (tar.gz de Linux): instalada");
}
}  // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    where();
    installing();
    interrupted();
    fetching();
    sameNameFolder();
    std::printf("\n%s\n", failures ? "FALLAN algunos casos" : "OK");
    return failures ? 1 : 0;
}
