// Nombre de canal de un piloto (src/channel_names.h): analogico, HDZero y las demas senales digitales. Sin adaptador.
//   channel_names_test        sale con 1 si algun caso falla
#include <QCoreApplication>
#include <QDir>
#include <QSettings>

#include <cmath>
#include <cstdio>

#include "backend.h"
#include "channel_names.h"

namespace {
int failures = 0;

void check(bool ok, const char *what) {
    std::printf("%-60s %s\n", what, ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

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

    // que HDZero se puede ver y en que frecuencia: la del canal (el decodificador la necesita a 1-2 MHz), en los dos
    // anchos y solo con canal
    const auto watchable = [](const char *kind, double mhz, const char *name) {
        Pilot p;
        p.digital = QString::fromLatin1(kind);
        p.freqMHz = mhz;
        p.name = QString::fromLatin1(name);
        return chnames::hdzeroWatchMHz(p);
    };
    check(watchable("hdzero", 5657.2, "R1") == 5658, "HDZero en R1: se ve en 5658, no en lo medido");
    check(watchable("hdzero", 5705.4, "E1") == 5705, "HDZero en E1: 5705");
    check(watchable("hdzero_narrow", 5740.8, "F1") == 5740, "HDZero estrecho en F1: 5740");
    check(watchable("hdzero", 5780, "") == 0, "HDZero sin canal: no");
    check(watchable("dji", 5768.5, "") == 0 && watchable("", 5769, "R4") == 0, "DJI y analogico: no");
    // los canales de HDZero (el canal manual de Video solo deja elegir esos): R, L, E1, F1, F2 y F4
    check(chnames::hdzeroChannel(QStringLiteral("R1")) && chnames::hdzeroChannel(QStringLiteral("L8")) &&
              chnames::hdzeroChannel(QStringLiteral("E1")) && chnames::hdzeroChannel(QStringLiteral("F4")),
          "canales de HDZero: R, L, E1, F4");
    check(!chnames::hdzeroChannel(QStringLiteral("E2")) && !chnames::hdzeroChannel(QStringLiteral("F3")) &&
              !chnames::hdzeroChannel(QStringLiteral("A1")) && !chnames::hdzeroChannel(QStringLiteral("B8")) &&
              !chnames::hdzeroChannel(QString()),
          "canales de HDZero: ni E2, ni F3, ni A ni B");

    // desviado de su canal: el VTX puede haberse calentado (mas de kDriftMHz del elegido o del mas cercano)
    const auto drift = [](double mhz, const char *digital = "") {
        Pilot p;
        p.freqMHz = mhz;
        p.digital = QString::fromLatin1(digital);
        chnames::apply(p);
        return chnames::drift(p);
    };
    check(!chnames::maybeHot(drift(5769)) && drift(5769).channel == QLatin1String("R4"),
          "desvio: en R4, nada");
    check(!chnames::maybeHot(drift(5809.5)), "desvio: a 0,5 MHz de B5, nada");
    check(!chnames::maybeHot(drift(5774)), "desvio: a 3 MHz de B3, aun nada");
    const chnames::Drift b3 = drift(5775);
    check(chnames::maybeHot(b3) && b3.channel == QLatin1String("B3") && std::abs(b3.mhz - 4) < 1e-9,
          "desvio: a +4 MHz de B3, puede estar caliente");
    check(!chnames::maybeHot(drift(5775, "hdzero")) && !chnames::maybeHot(drift(5775, "dji")),
          "desvio: solo analogico");
    chnames::choose(QStringLiteral("F4"));
    const chnames::Drift f4 = drift(5804);
    check(chnames::maybeHot(f4) && f4.channel == QLatin1String("F4"),
          "desvio: respecto al canal elegido (F4, 5800), no al mas cercano (A4, 5805)");

    // El canal elegido no se pierde por una medida en el borde de kWindowMHz: con el VTX en 5843 (R6) y B7 (5847)
    // elegido, el adaptador midio la portadora entre 5842,6 y 5843,3 (prueba del 20/12/2026). Por debajo de 5843 B7
    // quedaba fuera, el piloto pasaba a llamarse R6, el fijado B7 se quedaba sin piloto y su senal contaba como ajena
    chnames::choose(QStringLiteral("B7"));
    const auto named = [](double mhz) {
        Pilot p;
        p.freqMHz = mhz;
        chnames::apply(p);
        return chnames::resolved(p);
    };
    check(named(5843.1).name == QLatin1String("B7") && named(5843.1).chosen, "elegido B7: en 5843,1, B7");
    check(named(5842.6).name == QLatin1String("B7") && named(5842.6).chosen &&
              named(5842.6).alternatives.contains(QLatin1String("R6")),
          "elegido B7: en 5842,6 (a 4,4 MHz) sigue siendo B7, con R6 de alternativa");
    check(named(5841.5).name == QLatin1String("R6") && !named(5841.5).chosen,
          "elegido B7: en 5841,5 (a 5,5 MHz), ya R6");
    check(named(5838.5).alternatives.isEmpty() || !named(5838.5).alternatives.contains(QLatin1String("B7")),
          "elegido B7: a 8,5 MHz no sale de alternativa");

    std::printf("\n%s\n", failures ? "HAY FALLOS" : "todo bien");
    return failures ? 1 : 0;
}
