// Captura del analizador de canales con el backend de demostracion (sin adaptador), para revisar la ventana:
//   analyzer_shot SALIDA.png [ANALOGICOS HDZERO [SEGUNDOS]] [--pin R1,R3,hdz:R6] [--race] [--auto N] [--history] [--history-window] [--autosave-menu] [--reports-menu] [--race-menu] [--idle] [--exclude R2,R7] [--menu R] [--stop] [--apply] [--mine R4/A6/B3]
//   [--qm TRADUCCION.qm] [--theme dark|light] [--tab N] [--cursor F] [--span F0,F1] [--wifi-names] [--colour-blind]
//   [--hold] [--compare] [--heat Ana=R1,Bea=hdz:R3]
// --heat: una manga guardada (src/heats.h), "Heat 1", con esos pilotos y canales, elegida en vez de --pin.
// --heats-dialog: la ventana de pilotos y mangas (boton del lapiz), abierta; su captura, SALIDA-heats.png. Con
// --rotorhazard, tras probar la conexion.
// --size ANCHOxALTO: el tamano de la ventana, como la pagina de un movil en la web (412x860: un Pixel en vertical).
// --pilot-history: el historial del primer piloto (con --heat y --stop, su carrera); su captura, SALIDA-pilot.png.
// --rotorhazard DIRECCION: un RotorHazard con el plugin fpvpitscope-rotorhazard (src/rotorhazard.h), elegido como
// manga: sus pilotos y canales, y su carrera.
// --colour-blind: Ver > Colores para daltonicos (src/analyzer_style.h). --legend: la leyenda del espectro abierta
// con su boton; --waterfall-legend: la de la cascada. --hold: la retencion de picos (Max hold) encendida al empezar.
// --compare: a los 0,9 s, lo de entonces como referencia (con --race, luego llega un intruso).
// (QT_QPA_PLATFORM=offscreen: sin pantalla). --pin: canales fijados (hdz: = HDZero); --race: escenario de carrera
// del backend de demo y el seguimiento de carrera activado; --stop: para la carrera 2 s antes de la captura (los
// cambios de canal para la siguiente, con Aplicar); --apply: pulsa Aplicar 1.5 s antes de la captura; --mine: pilotos marcados como mios en "En el aire"
// (su nombre o sus MHz, a los 2 s); --theme: tema propio (src/theme.h); --qm: textos traducidos (build/x/*_es.qm). Usa su
// propio .ini (en la carpeta temporal), no el del usuario. --tab: la pestana que se ve (0 canales, 1 carrera; el
// historial, con --history). --cursor: el raton sobre la grafica, a esa fraccion de su ancho (0.5: en medio). --span: el medidor de
// ancho, arrastrando de una fraccion del ancho de la grafica a la otra. --history-window: el
// Historial en su ventana aparte; su captura, SALIDA-history.png. --autosave-menu: el menu del engranaje del Historial
// (autoguardado), abierto; su captura, SALIDA-autosave.png. --wifi-names: la tarjeta WiFi del equipo, simulada, ve
// los AP del backend de demo (132 a 40 MHz y 165). --race-menu: el desplegable del boton de la carrera, abierto; su
// captura, SALIDA-race-menu.png. --reports-menu: el menu de los informes guardados del Historial, abierto; su captura,
// SALIDA-reports.png. --share: el menu de Export... y el aviso de compartir la medicion; sus capturas,
// SALIDA-export-menu.png y SALIDA-share.png.
#include <QApplication>
#include <QMenu>
#include <QDir>
#include <QEventLoop>
#include <QSettings>
#include <QThread>
#include <QTranslator>
#include <QTimer>

#include "analyzer_driver.h"
#include "app_settings.h"
#include "heats.h"
#include "pilot_log.h"
#include "rotorhazard.h"
#include "stub_backend.h"
#include "theme.h"
#include "wifi_scanner.h"

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QStringList pos, pins, mine, excl, heat;
    int menuBand = -1;  // --menu R: abre el desplegable de canales de esa banda
    bool legend = false, waterfallLegend = false;
    bool race = false, stop = false, apply = false, history = false, historyWindow = false, autosaveMenu = false,
         reportsMenu = false;
    bool heatsDialog = false;  // --heats-dialog (SALIDA-heats.png)
    QSize size;  // --size ANCHOxALTO: como la pagina de un movil (412x860, un Pixel en vertical)
    bool pilotHistory = false;  // --pilot-history (SALIDA-pilot.png)
    QString rotorHazard;        // --rotorhazard DIRECCION
    bool raceMenu = false;  // --race-menu: el desplegable del boton de la carrera (SALIDA-race-menu.png)
    bool share = false;  // --share (SALIDA-export-menu.png y SALIDA-share.png)
    bool idle = false;  // --idle: sin empezar el analisis
    int tab = -1;  // --tab N
    int autoN = -1;  // --auto N: armar el auto-inicio (0 = todos los fijados) en vez de --race
    double cursor = -1;  // --cursor F
    QStringList span;    // --span F0,F1
    bool wifiNames = false;
    bool hold = false;  // --hold
    bool compare = false;  // --compare
    theme::Theme look = theme::Theme::System;
    QTranslator tr;
    for (int i = 1; i < argc; i++) {
        const QString a = QString::fromLocal8Bit(argv[i]);
        if (a == QLatin1String("--race")) race = true;
        else if (a == QLatin1String("--legend")) legend = true;
        else if (a == QLatin1String("--waterfall-legend")) waterfallLegend = true;
        else if (a == QLatin1String("--colour-blind")) setColourBlind(true);
        else if (a == QLatin1String("--auto") && i + 1 < argc) {
            autoN = QString::fromLocal8Bit(argv[++i]).toInt();
            race = true;
        } else if (a == QLatin1String("--history")) history = true;
        else if (a == QLatin1String("--history-window")) historyWindow = true;
        else if (a == QLatin1String("--autosave-menu")) autosaveMenu = true;
        else if (a == QLatin1String("--reports-menu")) reportsMenu = true;
        else if (a == QLatin1String("--race-menu")) raceMenu = true;
        else if (a == QLatin1String("--heats-dialog")) heatsDialog = true;
        else if (a == QLatin1String("--pilot-history")) pilotHistory = true;
        else if (a == QLatin1String("--rotorhazard") && i + 1 < argc) rotorHazard = QString::fromLocal8Bit(argv[++i]);
        else if (a == QLatin1String("--share")) share = true;
        else if (a == QLatin1String("--idle")) idle = true;
        else if (a == QLatin1String("--wifi-names")) wifiNames = true;
        else if (a == QLatin1String("--hold")) hold = true;
        else if (a == QLatin1String("--compare")) compare = true;
        else if (a == QLatin1String("--size") && i + 1 < argc) {
            const QString n = QString::fromLocal8Bit(argv[++i]);
            size = QSize(n.section(QLatin1Char('x'), 0, 0).toInt(), n.section(QLatin1Char('x'), 1, 1).toInt());
        } else if (a == QLatin1String("--tab") && i + 1 < argc) tab = QString::fromLocal8Bit(argv[++i]).toInt();
        else if (a == QLatin1String("--cursor") && i + 1 < argc) cursor = QString::fromLocal8Bit(argv[++i]).toDouble();
        else if (a == QLatin1String("--span") && i + 1 < argc) span = QString::fromLocal8Bit(argv[++i]).split(',');
        else if (a == QLatin1String("--exclude") && i + 1 < argc)
            excl = QString::fromLocal8Bit(argv[++i]).split(QLatin1Char(','), Qt::SkipEmptyParts);
        else if (a == QLatin1String("--menu") && i + 1 < argc)
            menuBand = QString::fromLatin1("ABEFRL").indexOf(QString::fromLocal8Bit(argv[++i]).left(1));
        else if (a == QLatin1String("--apply")) apply = true;
        else if (a == QLatin1String("--stop")) stop = true;
        else if (a == QLatin1String("--heat") && i + 1 < argc)
            heat = QString::fromLocal8Bit(argv[++i]).split(QLatin1Char(','), Qt::SkipEmptyParts);
        else if (a == QLatin1String("--pin") && i + 1 < argc)
            pins = QString::fromLocal8Bit(argv[++i]).split(QLatin1Char(','), Qt::SkipEmptyParts);
        else if (a == QLatin1String("--theme") && i + 1 < argc)
            look = theme::parse(QString::fromLocal8Bit(argv[++i]));
        else if (a == QLatin1String("--mine") && i + 1 < argc)
            mine = QString::fromLocal8Bit(argv[++i]).split(QLatin1Char(','), Qt::SkipEmptyParts);
        else if (a == QLatin1String("--qm") && i + 1 < argc) {
            if (tr.load(QString::fromLocal8Bit(argv[++i]))) QCoreApplication::installTranslator(&tr);
        } else pos << a;
    }
    if (pos.isEmpty()) return 2;
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, QDir::tempPath() + QStringLiteral("/analyzer_shot"));
    // los informes que se guardan solos al acabar una carrera, ahi tambien (no en los Documentos del usuario)
    appSettings().setValue("history/autosaveDir", QDir::tempPath() + QStringLiteral("/analyzer_shot/carreras"));
    theme::apply(look);  // tras setPath: guarda el ajuste en el .ini de la captura
    heats::Roster roster;  // tambien sin --heat: las de una captura anterior no se quedan
    if (!heat.isEmpty()) {
        const QString id = heats::addHeat(roster, QStringLiteral("Heat 1"));
        for (const QString &p : heat) {
            const QString ch = p.section(QLatin1Char('='), 1);
            const bool hdz = ch.startsWith(QLatin1String("hdz:"));
            heats::assign(roster, id, heats::addPilot(roster, p.section(QLatin1Char('='), 0, 0)),
                          hdz ? ch.mid(4) : ch, hdz);
        }
    }
    heats::save(appSettings(), roster);
    appSettings().remove(QLatin1String(pilotlog::kSettingsKey));  // el historial por piloto, solo el de esta captura
    if (rotorHazard.isEmpty()) appSettings().remove(QLatin1String(rotorhazard::kSettingsKey));
    else appSettings().setValue(QLatin1String(rotorhazard::kSettingsKey), rotorHazard);
    qRegisterMetaType<SurveyData>();
    qRegisterMetaType<RadioStatus>();
    StubBackend backend;
    backend.setRaceDemo(race);
    QThread th;
    backend.moveToThread(&th);
    th.start();
    ChannelAnalyzer w(&backend);
    WifiScanner scan([] {
        return std::optional(std::vector<wifinames::Bss>{{"Club_5G", 5660, -55}, {"Cafe", 5825, -75}});
    });
    if (wifiNames) w.setWifiScanner(&scan);
    w.setAdapterOpen(true);
    drive::setPinned(w, pins);  // tambien sin --pin: lo de una captura anterior no se queda
    if (!heat.isEmpty()) drive::chooseHeat(w, QStringLiteral("Heat 1"));
    if (!rotorHazard.isEmpty()) drive::chooseHeat(w, QStringLiteral("RotorHazard"));
    if (size.isValid()) {
        w.resize(size);
        w.setShape(screenShape(size));
    }
    w.show();
    const QString out = pos[0];
    const int na = pos.size() > 2 ? pos[1].toInt() : -1, nh = pos.size() > 2 ? pos[2].toInt() : -1;
    const int secs = pos.size() > 3 ? pos[3].toInt() : 4;
    QTimer::singleShot(200, &w, [&] {
        drive::setCounts(w, na, nh);
        drive::setExcluded(w, excl);  // tambien sin --exclude: lo de una captura anterior no se queda
        if (menuBand >= 0) drive::openChannelMenu(w, "ABEFRL"[menuBand]);
        if (idle) return;
        if (autoN >= 0) drive::arm(w, autoN);  // arranca el analisis y espera a los pilotos
        else {
            drive::start(w);
            if (race) drive::setRace(w, true);
        }
        if (hold) drive::find<QToolButton>(&w, "peakHold")->click();
    });
    if (compare) QTimer::singleShot(900, &w, [&] { drive::find<QToolButton>(&w, "compare")->click(); });
    // cuando ya se ven los pilotos (empezar borra los marcados)
    if (!mine.isEmpty()) QTimer::singleShot(2000, &w, [&] { drive::setMine(w, mine); });
    if (stop) QTimer::singleShot(secs * 1000 - 2000, &w, [&] { drive::setRace(w, false); });
    if (apply) QTimer::singleShot(secs * 1000 - 1500, &w, [&] { drive::apply(w); });
    QTimer::singleShot(secs * 1000, &w, [&] {
        if (history) drive::showHistory(w);
        if (tab >= 0) drive::find<QTabWidget>(&w, "tabs")->setCurrentIndex(tab);
        QCoreApplication::processEvents();  // lo que aparece al cambiar de pestana se coloca en la vuelta siguiente
        if (span.size() == 2) drive::dragFraction(drive::view(w), span[0].toDouble(), span[1].toDouble());
        if (cursor >= 0) drive::moveMouse(drive::view(w), int(cursor * drive::view(w)->width()));
        // el desplegable de canales es otra ventana: su propia captura (SALIDA-menu.png)
        if (QWidget *pop = QApplication::activePopupWidget()) {
            QString m = out;
            pop->grab().save(m.replace(QStringLiteral(".png"), QStringLiteral("-menu.png")));
        }
        if (autosaveMenu) {
            drive::showHistory(w);
            auto *gear = drive::find<QToolButton>(&w, "historyAutosave");
            QMenu *m = gear->menu();
            m->popup(gear->mapToGlobal(QPoint(0, gear->height())));
            QString a = out;
            m->grab().save(a.replace(QStringLiteral(".png"), QStringLiteral("-autosave.png")));
            m->hide();
        }
        if (reportsMenu) {
            drive::showHistory(w);
            auto *b = drive::find<QToolButton>(&w, "historyReports");
            QMenu *m = b->menu();
            m->popup(b->mapToGlobal(QPoint(0, b->height())));  // aboutToShow: la lista, en ese momento
            QString a = out;
            m->grab().save(a.replace(QStringLiteral(".png"), QStringLiteral("-reports.png")));
            m->hide();
        }
        if (raceMenu) {
            drive::find<QTabWidget>(&w, "tabs")->setCurrentIndex(1);
            auto *arrow = drive::find<QToolButton>(&w, "raceMode");
            QMenu *m = arrow->menu();
            m->popup(arrow->mapToGlobal(QPoint(0, arrow->height())));
            QString a = out;
            m->grab().save(a.replace(QStringLiteral(".png"), QStringLiteral("-race-menu.png")));
            m->hide();
        }
        if (share) {
            auto *button = drive::find<QToolButton>(&w, "exportSpectrum");
            QMenu *m = button->menu();
            m->popup(button->mapToGlobal(QPoint(0, button->height())));
            QString a = out;
            m->grab().save(a.replace(QStringLiteral(".png"), QStringLiteral("-export-menu.png")));
            m->hide();
            drive::find<QAction>(&w, "shareMeasurement")->trigger();
            auto *notice = drive::find<QDialog>(&w, "shareNotice");
            QApplication::processEvents();
            if (notice->isFullScreen()) notice->resize(size);  // la pantalla de offscreen es otra
            QApplication::processEvents();  // que se recoloque
            a = out;
            notice->grab().save(a.replace(QStringLiteral(".png"), QStringLiteral("-share.png")));
            drive::find<QPushButton>(notice, "cancelMeasurement")->click();
        }
        if (heatsDialog) {
            QString a = out;
            a.replace(QStringLiteral(".png"), QStringLiteral("-heats.png"));
            drive::editHeats(w, [a](QDialog &d) {
                auto *test = drive::find<QPushButton>(&d, "rotorHazardTest");
                if (test->isEnabled()) {  // con direccion; apagado mientras prueba
                    test->click();
                    while (!test->isEnabled()) QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
                    QEventLoop settle;  // la ventana hace sitio al resultado: no basta una vuelta de eventos
                    QTimer::singleShot(100, &settle, &QEventLoop::quit);
                    settle.exec();
                }
                d.grab().save(a);
            }, false);
        }
        if (pilotHistory) {
            QString a = out;
            a.replace(QStringLiteral(".png"), QStringLiteral("-pilot.png"));
            drive::editHeats(w, [a](QDialog &d) {
                drive::find<QListWidget>(&d, "pilots")->setCurrentRow(0);
                drive::find<QPushButton>(&d, "pilotHistory")->click();  // se abre sin bloquear
                if (auto *h = qobject_cast<QDialog *>(QApplication::activeModalWidget()); h && h != &d) {
                    h->grab().save(a);
                    h->reject();
                }
            }, false);
        }
        if (legend) drive::find<QToolButton>(&w, "legendButton")->click();
        if (waterfallLegend) drive::find<QToolButton>(&w, "waterfallLegendButton")->click();
        if (historyWindow) {
            drive::toggleHistoryWindow(w);
            QString h = out;
            drive::find<QWidget>(&w, "history")->window()->grab().save(
                h.replace(QStringLiteral(".png"), QStringLiteral("-history.png")));
        }
        w.grab().save(out);
        w.close();
        app.quit();
    });
    const int rc = app.exec();
    QMetaObject::invokeMethod(&backend, [&] { backend.stopSurvey(); }, Qt::BlockingQueuedConnection);
    th.quit();
    th.wait();
    return rc;
}
