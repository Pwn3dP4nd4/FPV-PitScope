// Captura del analizador de 2,4 GHz (ELRS) con el backend de demostracion (sin adaptador), para revisar la ventana:
//   elrs_shot SALIDA.png [SEGUNDOS] [--qm TRADUCCION.qm] [--use 0|1|2] [--eu] [--pilots N] [--cursor F] [--span F0,F1]
//   [--theme dark|light] [--wifi-names] [--colour-blind]
// --colour-blind: Ver > Colores para daltonicos (src/analyzer_style.h).
// (QT_QPA_PLATFORM=offscreen: sin pantalla). --wifi-names: la tarjeta WiFi del equipo, simulada, ve los AP del
// backend de demo (1, 6 y 11; el del 11 oculto). --cursor: el raton sobre la grafica, a esa fraccion de su ancho.
// --span: el medidor de ancho, arrastrando de una fraccion del ancho de la grafica a la otra. Usa su propio .ini (en
// la carpeta temporal), no el del usuario.
#include <QApplication>
#include <QDir>
#include <QSettings>
#include <QThread>
#include <QTimer>
#include <QTranslator>

#include <cstdio>

#include "analyzer_driver.h"
#include "app_name.h"
#include "elrs_analyzer.h"
#include "stub_backend.h"
#include "theme.h"
#include "wifi_scanner.h"

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QStringList pos;
    QTranslator tr;
    int use = 1;
    bool eu = false;
    int pilots = 0;
    double cursor = -1;
    QStringList span;  // --span F0,F1
    bool wifiNames = false;
    theme::Theme look = theme::Theme::System;
    for (int i = 1; i < argc; i++) {
        const QString a = QString::fromLocal8Bit(argv[i]);
        if (a == QLatin1String("--qm") && i + 1 < argc) {
            if (tr.load(QString::fromLocal8Bit(argv[++i]))) QCoreApplication::installTranslator(&tr);
        } else if (a == QLatin1String("--use") && i + 1 < argc) use = QString::fromLocal8Bit(argv[++i]).toInt();
        else if (a == QLatin1String("--eu")) eu = true;
        else if (a == QLatin1String("--colour-blind")) setColourBlind(true);
        else if (a == QLatin1String("--wifi-names")) wifiNames = true;
        else if (a == QLatin1String("--cursor") && i + 1 < argc) cursor = QString::fromLocal8Bit(argv[++i]).toDouble();
        else if (a == QLatin1String("--span") && i + 1 < argc) span = QString::fromLocal8Bit(argv[++i]).split(',');
        else if (a == QLatin1String("--theme") && i + 1 < argc) look = theme::parse(QString::fromLocal8Bit(argv[++i]));
        else if (a == QLatin1String("--pilots") && i + 1 < argc) pilots = QString::fromLocal8Bit(argv[++i]).toInt();
        else pos << a;
    }
    if (pos.isEmpty()) return 2;
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, QDir::tempPath() + QStringLiteral("/elrs_shot"));
    theme::apply(look);  // tras setPath: guarda el ajuste en el .ini de la captura
    {
        QSettings s(QSettings::IniFormat, QSettings::UserScope, QString::fromLatin1(kAppName),
                    QString::fromLatin1(kAppName));
        s.setValue("elrs/use", use);
        s.setValue("elrs/region", eu ? 1 : 0);
        s.setValue("elrs/pilots", pilots);
    }
    qRegisterMetaType<SurveyData>();
    qRegisterMetaType<RadioStatus>();
    StubBackend backend;
    QThread th;
    backend.moveToThread(&th);
    th.start();
    ElrsAnalyzer w(&backend);
    WifiScanner scan([] {
        return std::optional(
            std::vector<wifinames::Bss>{{"Club_WiFi", 2412, -60}, {"Pits", 2437, -45}, {"", 2462, -70}});
    });
    if (wifiNames) w.setWifiScanner(&scan);
    w.setAdapterOpen(true);
    w.show();
    const QString out = pos[0];
    const int secs = pos.size() > 1 ? pos[1].toInt() : 5;
    QTimer::singleShot(200, &w, [&] { drive::start(w); });
    QTimer::singleShot(secs * 1000, &w, [&] {
        auto *v = w.findChild<ElrsView *>();
        if (span.size() == 2) drive::dragFraction(v, span[0].toDouble(), span[1].toDouble());
        if (cursor >= 0) drive::moveMouse(v, int(cursor * v->width()));
        w.grab().save(out);
        std::printf("%s\n\n%s\n", qPrintable(drive::lua(w)), qPrintable(drive::tips(w)));
        app.quit();
    });
    const int rc = app.exec();
    th.quit();
    th.wait();
    return rc;
}
