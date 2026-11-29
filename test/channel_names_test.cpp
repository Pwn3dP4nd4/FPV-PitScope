// Nombre de canal de un piloto (src/channel_names.h): analogico, HDZero y las demas senales digitales. Sin adaptador.
//   channel_names_test        sale con 1 si algun caso falla
#include <QCoreApplication>
#include <QDir>
#include <QSettings>

#include <cstdio>

#include "backend.h"
#include "channel_names.h"

namespace {
int failures = 0;

// el nombre con que sale en las listas un piloto en mhz; digital: Pilot::digital ("" = analogico)
void expectLabel(double mhz, const char *digital, const char *want) {
    Pilot p;
    p.freqMHz = mhz;
    p.digital = QString::fromLatin1(digital);
    p.name = QStringLiteral("E1");  // el que manda la radio no cuenta: lo decide chnames
    chnames::apply(p);
    const QString got = chnames::resolved(p).label();
    const bool ok = got == QLatin1String(want);
    std::printf("%-14s %.1f MHz: \"%s\"  %s\n", *digital ? digital : "analogico", mhz, qPrintable(got),
                ok ? "ok" : "FALLO");
    if (!ok) failures++;
}
}  // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    // los nombres de canal elegidos se guardan en el .ini: uno vacio, no el del usuario
    const QString ini = QDir::tempPath() + QStringLiteral("/channel_names_test");
    QDir(ini).removeRecursively();
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, ini);

    expectLabel(5769, "", "R4/A6/B3");
    expectLabel(5769, "hdzero", "R4");
    expectLabel(5740.8, "hdzero_narrow", "F1");
    expectLabel(5705, "hdzero", "E1");  // E1 de HDZero: 5705 (hd-zero/hdzero-vtx, src/common.h)
    expectLabel(5780, "hdzero", "");
    // DJI y las demas tienen sus propios canales: los de HDZero que caen cerca no son los suyos
    expectLabel(5705, "dji", "");
    expectLabel(5768.5, "dji", "");
    expectLabel(5804.5, "dji", "");
    expectLabel(5695, "digital", "");

    std::printf("\n%s\n", failures ? "HAY FALLOS" : "todo bien");
    return failures ? 1 : 0;
}
