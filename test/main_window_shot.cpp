// Captura de la ventana principal con el backend de demostracion (sin adaptador), para revisar la ventana: conecta,
// escanea y se queda viendo el piloto de demo, como al abrir la app con --demo.
//   main_window_shot SALIDA.png [SEGUNDOS] [--theme dark|light] [--section video|channels|elrs] [--measure]
//                    [--collapsed] [--qm TRADUCCION.qm] [--size ANCHOxALTO] [--why]
//                    [--no-adapter] [--c5-only] [--mosaic N] [--vtx MHZ] [--update VERSION] [--phone-font]
//                    [--updating VERSION] [--about] [--web] [--click NOMBRE[,NOMBRE...]]
//                    [--pinned CLAVE[,CLAVE...]]
// --measure: empieza el analisis de esa seccion (con video, el de ELRS); --collapsed: la barra plegada;
// --why: el porque de ELRS, desplegado; --no-adapter: sin conectar; --c5-only: sin RTL8812BU, la demo hace de
// ESP32-C5 (como la version web: solo el analizador de 5,8 GHz); --mosaic N: Ver > Mosaico con N radios de demo (la
// primera hace de RTL8812BU y las demas de placas ESP32-C5, cada una viendo un canal); --vtx: el VTX esta en MHZ y
// se ve el 5769 (a los ~7 s, con 3 MHz o mas, sale el aviso de sintonia); --update: hay una version nueva;
// --updating: solo la ventana de progreso al actualizarse, a mitad;
// --about: la ventana Acerca de, en lugar de la app;
// --web: como la version web (un boton por radio, y se puede estrechar como un movil con --size);
// --phone-font: la letra de un movil en el navegador (12 pt y ancha; la de offscreen en Windows es estrecha).
// --pinned: canales fijados en la lista de pilotos ("hdz:R1,F4", src/pinned_channels.h).
// --click: ya conectado, un clic en esos botones (objectName), en orden: "manualHdzero,manual:R1" ve R1 en HDZero.
//          Si abre una ventana ("scanChannels", los canales a escanear), la captura es de ella.
// (QT_QPA_PLATFORM=offscreen: sin pantalla). Usa su propio .ini (en la carpeta temporal), no el del usuario.
#include <QApplication>
#include <QDir>
#include <QFont>
#include <QSettings>
#include <QThread>
#include <QTimer>
#include <QTranslator>

#include <cstdio>

#include "analyzer_driver.h"
#include "app_settings.h"
#include "elrs_analyzer.h"
#include "main_window.h"
#include "stub_backend.h"
#include "theme.h"
#include "update_progress.h"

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
    bool measure = false, collapsed = false, why = false, about = false, connect = true, c5Only = false, web = false;
    int mosaic = 1;
    QSize size(1280, 760);
    double vtx = 0;
    QString update, updating;
    QStringList clicks;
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
        else if (a == QLatin1String("--about")) about = true;
        else if (a == QLatin1String("--web")) web = true;
        else if (a == QLatin1String("--mosaic")) mosaic = qBound(1, next.toInt(), 5);
        else if (a == QLatin1String("--vtx")) vtx = next.toDouble();
        else if (a == QLatin1String("--update")) update = next;
        else if (a == QLatin1String("--updating")) updating = next;
        else if (a == QLatin1String("--click")) clicks = next.split(QLatin1Char(','));
        else if (a == QLatin1String("--pinned")) appSettings().setValue("video/pinnedChannels", next.split(','));
        else if (a == QLatin1String("--phone-font")) {
            QFont f = QApplication::font();
            f.setPointSize(12);
            f.setFamilies({QStringLiteral("DejaVu Sans"), QStringLiteral("Arial")});  // la de la web, si esta
            QApplication::setFont(f);
        }
        else if (a == QLatin1String("--qm") && tr.load(next)) QCoreApplication::installTranslator(&tr);
        else if (a == QLatin1String("--size"))
            size = QSize(next.section(QLatin1Char('x'), 0, 0).toInt(), next.section(QLatin1Char('x'), 1, 1).toInt());
    }
    if (!updating.isEmpty()) {
        UpdateProgress p(updating);
        p.setInstalled(3, 5);
        return p.grab().save(out) ? 0 : 1;
    }
    qRegisterMetaType<SurveyData>();
    qRegisterMetaType<RadioStatus>();
    qRegisterMetaType<Pilot>();
    qRegisterMetaType<QVector<Pilot>>();
    qRegisterMetaType<QVector<double>>();
    auto *backend = new StubBackend;
    backend->setVtx(vtx);
    QThread th;
    backend->moveToThread(&th);
    th.start();
    // las radios de mas del mosaico, cada una en su hilo como en la app
    QList<Backend *> extra;
    QList<QThread *> extraThreads;
    for (int i = 1; i < mosaic; ++i) {
        auto *b = new StubBackend;
        auto *t = new QThread;
        b->moveToThread(t);
        t->start();
        extra << b;
        extraThreads << t;
    }
    if (mosaic > 1) appSettings().setValue("video/mosaic", true);
    int rc = 0;
    {
        MainWindow w(c5Only ? nullptr : backend, c5Only ? QList<Backend *>{backend} : extra,
                     web ? MainWindow::Connect::PerRadio : MainWindow::Connect::All);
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
        if (!update.isEmpty()) w.offerUpdate(update, QStringLiteral("## Changes\n- Example"), true);
        if (measure) QTimer::singleShot(1500, &w, [&] {  // ya conectado
            if (section == QLatin1String("channels")) drive::start(*w.findChild<ChannelAnalyzer *>());
            else drive::start(*w.findChild<ElrsAnalyzer *>());
        });
        QTimer::singleShot(2000, &w, [&w, &clicks] {  // ya conectado y escaneado
            for (const QString &c : clicks) drive::find<QAbstractButton>(&w, qPrintable(c))->click();
        });
        QTimer::singleShot(1500, &w, [&extra] {  // ya abiertas: cada una, un canal (en la demo, la misma imagen)
            for (int i = 0; i < extra.size(); ++i) {
                Backend *b = extra[i];
                QMetaObject::invokeMethod(b, [b, i] { b->watch(5695 + 37 * i); });
            }
        });
        QTimer::singleShot(secs * 1000, &w, [&] {
            QWidget *shown = &w;
            if (about) {
                w.findChild<QAction *>(QStringLiteral("aboutAction"))->trigger();
                QCoreApplication::processEvents();
                shown = drive::find<QDialog>(&w, "about");
                if (shown->isFullScreen()) shown->resize(size);  // la pantalla de offscreen es otra
            }
            for (QDialog *d : w.findChildren<QDialog *>())  // la que haya abierto --click (scanChannels...)
                if (!about && d->isVisible()) shown = d;
            if (!shown->grab().save(out)) rc = 1;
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
    for (int i = 0; i < extra.size(); ++i) {
        Backend *b = extra[i];
        QMetaObject::invokeMethod(b, [b] {
            b->closeDevice();
            delete b;
        }, Qt::BlockingQueuedConnection);
        extraThreads[i]->quit();
        extraThreads[i]->wait();
        delete extraThreads[i];
    }
    return rc;
}
