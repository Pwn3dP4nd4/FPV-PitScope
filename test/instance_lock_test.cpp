// Una sola copia de la app abierta (src/instance_lock.h): la primera se queda el cerrojo; otra, mientras la primera
// siga viva, no, y sabe quien lo tiene; si la primera murio sin soltarlo, el cerrojo caducado no impide abrir.
//   instance_lock_test        todos los casos; sale con 1 si alguno falla
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>

#include <cstdio>
#include <string>

#include "instance_lock.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-60s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}
}  // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    // "hold RUTA": otra copia que se queda el cerrojo hasta que la matan (como si la app se colgara o se cayera)
    if (argc == 3 && std::string(argv[1]) == "hold") {
        InstanceLock held(QString::fromLocal8Bit(argv[2]));
        if (!held.acquired()) return 2;
        for (;;) QThread::sleep(1);
    }
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("app.lock"));
    {
        InstanceLock first(path);
        check(first.acquired(), "la primera copia se queda el cerrojo");
        InstanceLock second(path);
        check(!second.acquired(), "otra copia, con la primera abierta: no");
        check(second.ownerPid() == QCoreApplication::applicationPid(), "y sabe que copia lo tiene (su pid)");
    }
    {
        InstanceLock again(path);
        check(again.acquired(), "cerrada la primera, otra ya puede");
    }

    // una copia que muere sin soltarlo (SIGKILL): el fichero se queda, pero su pid ya no vive
    const QString crashed = dir.filePath(QStringLiteral("crashed.lock"));
    QProcess other;
    other.start(QCoreApplication::applicationFilePath(), {QStringLiteral("hold"), crashed});
    QElapsedTimer t;
    t.start();
    while (!QFile::exists(crashed) && t.elapsed() < 5000) QThread::msleep(20);
    {
        InstanceLock whileAlive(crashed);
        check(QFile::exists(crashed) && !whileAlive.acquired(), "con la otra copia viva: no");
    }
    other.kill();
    other.waitForFinished();
    check(QFile::exists(crashed), "muerta de golpe: su cerrojo se queda en el disco");
    InstanceLock afterCrash(crashed);
    check(afterCrash.acquired(), "pero esta caducado: la app se abre");
    return failures == 0 ? 0 : 1;
}
