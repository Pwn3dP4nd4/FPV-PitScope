// Captura de la ventana principal con el backend de demostracion (sin adaptador), para revisar la ventana: conecta,
// escanea y se queda viendo el piloto de demo, como al abrir la app con --demo.
//   main_window_shot SALIDA.png [SEGUNDOS] [--theme dark|light] [--section video|channels|elrs] [--measure]
//                    [--collapsed] [--qm TRADUCCION.qm] [--size ANCHOxALTO] [--why]
//                    [--no-adapter] [--c5-only]
// --measure: empieza el analisis de esa seccion (con video, el de ELRS); --collapsed: la barra plegada;
// --why: el porque de ELRS, desplegado; --no-adapter: sin conectar; --c5-only: sin RTL8812BU, la demo hace de
// ESP32-C5 (como la version web: solo el analizador de 5,8 GHz).
// (QT_QPA_PLATFORM=offscreen: sin pantalla). Usa su propio .ini (en la carpeta temporal), no el del usuario.
#include <QApplication>
#include <QDir>
#include <QSettings>
#include <QThread>
#include <QTimer>
#include <QTranslator>

#include <cstdio>

#include "analyzer_driver.h"
#include "elrs_analyzer.h"
#include "main_window.h"
#include "stub_backend.h"
#include "theme.h"

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    if (argc < 2) {
        std::fprintf(stderr, "uso: main_window_shot SALIDA.png [SEGUNDOS]\n");
        return 2;
    }
    const QString out = QString::fromLocal8Bit(argv[1]);
    const int secs = argc > 2 ? std::atoi(argv[2]) : 6;
    // un .ini nuevo cada vez: la geometria y los ajustes de una captura anterior no cuentan
    const QString ini = QDir::tempPath() + QStringLiteral("/main_window_shot");
    QDir(ini).removeRecursively();
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, ini);
    QString section = QStringLiteral("video");
    bool measure = false, collapsed = false, why = false, connect = true, c5Only = false;
    QSize size(1280, 760);
    QTranslator tr;
    for (int i = 3; i < argc; i++) {
        const QString a = QString::fromLocal8Bit(argv[i]);
        const QString next = i + 1 < argc ? QString::fromLocal8Bit(argv[i + 1]) : QString();
        if (a == QLatin1String("--theme")) theme::apply(theme::parse(next));  // tras setPath: va al .ini de la captura
        else if (a == QLatin1String("--section")) section = next;
        else if (a == QLatin1String("--measure")) measure = true;
        else if (a == QLatin1String("--collapsed")) collapsed = true;
        else if (a == QLatin1String("--why")) why = true;
        else if (a == QLatin1String("--no-adapter")) connect = false;
        else if (a == QLatin1String("--c5-only")) c5Only = true;
        else if (a == QLatin1String("--qm") && tr.load(next)) QCoreApplication::installTranslator(&tr);
        else if (a == QLatin1String("--size"))
            size = QSize(next.section(QLatin1Char('x'), 0, 0).toInt(), next.section(QLatin1Char('x'), 1, 1).toInt());
    }
    qRegisterMetaType<SurveyData>();
    qRegisterMetaType<RadioStatus>();
    qRegisterMetaType<Pilot>();
    qRegisterMetaType<QVector<Pilot>>();
    qRegisterMetaType<QVector<double>>();
    auto *backend = new StubBackend;
    QThread th;
    backend->moveToThread(&th);
    th.start();
    int rc = 0;
    {
        MainWindow w(c5Only ? nullptr : backend, c5Only ? QList<Backend *>{backend} : QList<Backend *>{});
        w.setWindowState(Qt::WindowNoState);  // en la pantalla de offscreen (800x800) se abre maximizada
        w.resize(size);
        w.show();
        if (collapsed) drive::find<QToolButton>(&w, "navToggle")->click();
        drive::find<QToolButton>(&w, qPrintable(QStringLiteral("nav:") + section))->click();
        if (connect) QTimer::singleShot(0, &w, [&w, &section] {
            w.startup(true, 0, true);  // pasa a Video: volver a la seccion pedida
            drive::find<QToolButton>(&w, qPrintable(QStringLiteral("nav:") + section))->click();
        });
        if (why) drive::find<QToolButton>(&w, "whyToggle")->click();
        if (measure) QTimer::singleShot(1500, &w, [&] {  // ya conectado
            if (section == QLatin1String("channels")) drive::start(*w.findChild<ChannelAnalyzer *>());
            else drive::start(*w.findChild<ElrsAnalyzer *>());
        });
        QTimer::singleShot(secs * 1000, &w, [&] {
            if (!w.grab().save(out)) rc = 1;
            w.close();
            app.quit();
        });
        app.exec();
    }
    QMetaObject::invokeMethod(backend, [backend] {
        backend->closeDevice();
        delete backend;
    }, Qt::BlockingQueuedConnection);
    th.quit();
    th.wait();
    return rc;
}
