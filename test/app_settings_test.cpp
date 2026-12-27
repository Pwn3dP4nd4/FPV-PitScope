// Ajustes de la aplicacion (src/app_settings.h) tras el cambio de nombre: el .ini del nombre anterior se copia al
// nuevo la primera vez, y nunca pisa uno que ya exista.
//   app_settings_test       sale con 1 si algun caso falla
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSettings>

#include <cstdio>
#include <string>

#include "app_settings.h"
#include "log_file.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-66s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

QSettings iniOf(const char *name) {
    return QSettings(QSettings::IniFormat, QSettings::UserScope, QString::fromLatin1(name), QString::fromLatin1(name));
}
}  // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QDir root(QDir::tempPath() + QStringLiteral("/app_settings_test"));
    root.removeRecursively();
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.path());

    // un usuario de la version anterior: su .ini con el nombre viejo
    {
        QSettings old = iniOf(kLegacyAppName);
        old.setValue("ui/lang", "es");
        old.setValue("analyzer/memory", 20);
    }
    const QString oldPath = iniOf(kLegacyAppName).fileName();
    const QString newPath = iniOf(kAppName).fileName();
    check(QString::fromLatin1(kAppName) == QStringLiteral("FPV-PitScope"), "la app se llama FPV-PitScope");
    check(newPath.contains(QStringLiteral("FPV-PitScope")), "el .ini nuevo lleva el nombre nuevo");

    QSettings &s = appSettings();
    check(s.fileName() == newPath, "appSettings() usa el .ini del nombre nuevo");
    check(s.value("ui/lang").toString() == QStringLiteral("es"), "conserva el idioma del .ini anterior");
    check(s.value("analyzer/memory").toInt() == 20, "conserva los demas ajustes del .ini anterior");
    check(analyzerMemoryS(s) == 60, "Recordar 20 barridos (hasta la v0.23): 60 s");
    s.setValue("analyzer/memory", 5);
    check(analyzerMemoryS(s) == 15, "y 5, 15 s");
    s.setValue("analyzer/memoryS", 120);
    check(analyzerMemoryS(s) == 120, "elegido ya en segundos: ese");
    s.remove("analyzer/memory");
    s.remove("analyzer/memoryS");
    check(analyzerMemoryS(s) == 60, "sin elegir: 60 s");
    // la media de ELRS: sus barridos eran de ~0,5 s
    check(elrsMemoryS(s) == 10, "ELRS sin elegir: 10 s");
    s.setValue("elrs/memory", 40);
    check(elrsMemoryS(s) == 20, "ELRS, 40 barridos: 20 s");
    s.setValue("elrs/memory", 5);
    check(elrsMemoryS(s) == 3, "ELRS, 5 barridos (2,5 s): la opcion de 3 s");
    s.setValue("elrs/memoryS", 20);
    check(elrsMemoryS(s) == 20, "ELRS, elegido ya en segundos: ese");
    check(QFile::exists(oldPath), "el .ini anterior no se borra (volver a la version vieja)");

    // con el .ini nuevo ya escrito, el anterior no lo pisa
    {
        QSettings old = iniOf(kLegacyAppName);
        old.setValue("ui/lang", "en");
    }
    s.setValue("ui/lang", "es");
    s.sync();
    check(!copyLegacySettings(oldPath, newPath), "con el .ini nuevo, no se copia el anterior");
    check(iniOf(kAppName).value("ui/lang").toString() == QStringLiteral("es"), "y el nuevo queda como estaba");

    // sin .ini anterior (instalacion nueva) no se crea nada
    const QString none = root.filePath(QStringLiteral("nada/nada.ini"));
    const QString fresh = root.filePath(QStringLiteral("nuevo/nuevo.ini"));
    check(!copyLegacySettings(none, fresh) && !QFile::exists(fresh), "sin .ini anterior no se crea ninguno");

    // el log: al pasar del limite se aparta en .1 y se empieza otro
    const QString log = root.filePath(QStringLiteral("app.log"));
    const auto put = [&](const char *text) {
        QFile f(log);
        if (f.open(QIODevice::WriteOnly)) f.write(text);
    };
    const auto kept = [&] {
        QFile f(log + QStringLiteral(".1"));
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    };
    put("12345");
    check(!rotateLog(log, 5) && QFile::exists(log) && kept().isEmpty(), "log por debajo del limite: sigue");
    put("123456");
    check(rotateLog(log, 5) && !QFile::exists(log) && kept() == "123456", "log por encima: se aparta en .1");
    put("abcdefg");
    check(rotateLog(log, 5) && kept() == "abcdefg", "otra vez por encima: solo queda el ultimo apartado");

    root.removeRecursively();
    std::printf("%s\n", failures ? "HAY FALLOS" : "TODO OK");
    return failures ? 1 : 0;
}
