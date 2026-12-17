// Una sola copia de la app abierta (src/instance_lock.h): la primera se queda el cerrojo; otra, mientras la primera
// siga viva, no, y sabe quien lo tiene; si la primera murio sin soltarlo, el cerrojo caducado no impide abrir. Y
// otra copia le pide a la primera que se muestre (src/instance_link.h), con el permiso de activacion del escritorio.
//   instance_lock_test        todos los casos; sale con 1 si alguno falla
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>

#include <cstdio>
#include <string>

#include "instance_link.h"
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
    // "briefly RUTA": la copia vieja tras pulsar Actualizar, que aun tarda un poco en cerrarse
    if (argc == 3 && std::string(argv[1]) == "briefly") {
        InstanceLock held(QString::fromLocal8Bit(argv[2]));
        QThread::msleep(800);
        return held.acquired() ? 0 : 2;
    }
    // "ask NOMBRE PERMISO": otra copia que le pide a la primera que se muestre (sale con 0 si la primera lo leyo)
    if (argc == 4 && std::string(argv[1]) == "ask")
        return InstanceLink::askToShow(QString::fromLocal8Bit(argv[2]), QString::fromLocal8Bit(argv[3])) ? 0 : 1;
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

    // tras actualizarse, la copia nueva espera a que la vieja suelte el cerrojo (src/main.cpp, --after-update)
    const QString updating = dir.filePath(QStringLiteral("updating.lock"));
    QProcess old;
    old.start(QCoreApplication::applicationFilePath(), {QStringLiteral("briefly"), updating});
    t.restart();
    while (!QFile::exists(updating) && t.elapsed() < 5000) QThread::msleep(20);
    {
        InstanceLock now(updating);
        check(!now.acquired(), "actualizar: con la vieja aun abierta, sin esperar, no");
    }
    InstanceLock waiting(updating, 10000);
    check(waiting.acquired(), "actualizar: esperando, en cuanto se cierra la vieja, si");
    old.waitForFinished();

    // la primera escucha; otra le pide que se muestre, con su permiso de activacion (Wayland: XDG_ACTIVATION_TOKEN)
    const QString name = QStringLiteral("instance_lock_test-%1").arg(QCoreApplication::applicationPid());
    InstanceLink primary;
    check(primary.listen(name), "la primera copia escucha");
    QStringList asked;
    QObject::connect(&primary, &InstanceLink::showRequested, [&](const QString &token) { asked << token; });
    // otra copia (un proceso hijo) se lo pide; esta atiende mientras tanto, como la app
    const auto ask = [](const QString &to, const QString &token) {
        QProcess p;
        p.start(QCoreApplication::applicationFilePath(), {QStringLiteral("ask"), to, token});
        while (!p.waitForFinished(10)) QCoreApplication::processEvents();
        QCoreApplication::processEvents();
        return p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
    };
    check(ask(name, QStringLiteral("tok-123")), "otra copia se lo pide, y la primera lo lee");
    check(asked == QStringList{QStringLiteral("tok-123")}, "la primera lo recibe, con el permiso");
    check(ask(name, QString()) && asked.size() == 2 && asked[1].isEmpty(), "sin permiso tambien");
    check(!ask(name + QStringLiteral("-nadie"), QString()), "sin primera escuchando: no");
    {
        // la primera, colgada: acepta la conexion pero no lee
        InstanceLink hung;
        const QString hungName = name + QStringLiteral("-colgada");
        hung.listen(hungName);
        check(!InstanceLink::askToShow(hungName, QString()), "con la primera colgada: no (no se ha mostrado)");
    }
    check(!appLinkName().isEmpty() && appLinkName() == appLinkName(), "el nombre del canal: fijo para el usuario");
    return failures == 0 ? 0 : 1;
}
