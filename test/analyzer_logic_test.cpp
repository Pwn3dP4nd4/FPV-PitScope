// Logica de la ventana del analizador (src/channel_analyzer.cpp) con un backend falso, sin pantalla ni adaptador:
//   analyzer_logic_test        todos los casos; sale con 1 si alguno falla
// Lo que no cubren race_monitor_test ni channel_advisor_test: el ritmo de los barridos (el backend real manda el
// espectro cada segundo y un barrido tarda ~3 s), parar y volver a empezar con la respuesta del backend en cola, y el
// auto-inicio y fin automatico de la carrera con su aviso. Usa su propio .ini (carpeta temporal).
#include <QApplication>
#include <QDesktopServices>
#include <QScrollArea>
#include <QFileInfo>
#include <QUrl>
#include <QUrlQuery>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <QTextDocument>
#include <QLabel>
#include <QLineEdit>
#include <QTest>
#include <QLocale>
#include <QPainter>
#include <QTimer>
#include <QTreeWidget>
#include <QListWidget>
#include <QScrollBar>
#include <QTabWidget>

#include <algorithm>
#include <memory>
#include <cstdio>
#include <string>

#include "analyzer_driver.h"
#include "app_settings.h"
#include "analyzer_style.h"  // kAnalogColour
#include "channel_names.h"
#include "fake_rotorhazard.h"
#include "heats.h"
#include "log.h"
#include "pilot_log.h"
#include "race_history.h"
#include "wifi_scanner.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-72s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}
// y, si falla, lo que se veia
void check(bool ok, const std::string &what, const QString &seen) {
    check(ok, what);
    if (!ok) std::printf("    visto: %s\n", qUtf8Printable(seen));
}

// Backend sin radio: recuerda las ordenes. stopSurvey responde en cola (como el real, en su hilo) si queued
class FakeBackend : public Backend {
public:
    bool queued = true;
    int starts = 0, stops = 0;
    QVector<QPair<double, double>> shots;  // setSurveyShots
    QString name() const override { return QStringLiteral("fake"); }
    void openDevice() override {}
    void closeDevice() override {}
    void startScan() override {}
    void setScanChannels(const QVector<double> &, const QVector<double> &) override {}
    void watch(double) override {}
    void stop() override {}
    void startSurvey(double, double) override { starts++; }
    void setSurveyShots(const QVector<QPair<double, double>> &bands) override { shots = bands; }
    void stopSurvey() override {
        stops++;
        if (queued) QTimer::singleShot(0, this, [this] { emit surveyStopped(); });
        else emit surveyStopped();
    }
};

const double kR1 = 5658, kR3 = 5732, kR6 = 5843, kR8 = 5917;

Pilot pilot(double mhz, double snr = 25) {
    Pilot p;
    p.freqMHz = mhz;
    p.snrDb = snr;
    p.ageS = 0;
    return p;
}

Pilot digital(double mhz, const char *kind, double bw = 18) {
    Pilot p = pilot(mhz);
    p.digital = QString::fromLatin1(kind);
    p.bwMHz = bw;
    return p;
}

// los de "En el aire" que se ven y cuentan como mios (marcados o en un canal fijado), por su texto
QStringList mineShown(const ChannelAnalyzer &w) {
    QStringList out;
    const auto *air = drive::find<QListWidget>(&w, "onTheAir");
    for (int i = 0; i < air->count(); i++)
        if (air->item(i)->checkState() == Qt::Checked && air->item(i)->toolTip().startsWith(QStringLiteral("On the air")))
            out << air->item(i)->text().section(QStringLiteral(" MHz"), 0, 0);
    return out;
}

// dos filas de "En el aire" con el mismo icono (su estado y, al lado, la chincheta o el termometro si los llevan)
bool sameIcon(const QListWidgetItem *a, const QListWidgetItem *b) {
    const QSize sz(32, 16);
    return a->icon().pixmap(sz).toImage() == b->icon().pixmap(sz).toImage();
}

// un espectro llano con estos pilotos encima
SurveyData survey(int sweeps, const QVector<Pilot> &pilots) {
    SurveyData d;
    d.sweeps = sweeps;
    for (double f = 5600.078; f < 5960; f += 0.15625) {
        SpectrumPoint b{f, 0.5f, 3.f, 0.f};
        for (const Pilot &p : pilots)
            if (std::abs(f - p.freqMHz) < 8) b = SpectrumPoint{f, 25.f, 25.f, 1.f};
        d.bins.push_back(b);
    }
    d.pilots = pilots;
    return d;
}

QStringList loggedAdvice;  // lo que logAdvice escribe en el log (set_log_sink no admite capturas)

// con redes WiFi en estos canales (centros, MHz): a rafagas en su ancho ocupado, sin trafico (solo beacons)
SurveyData withWifi(int sweeps, const QVector<double> &wifi) {
    SurveyData d = survey(sweeps, {});
    for (SpectrumPoint &b : d.bins)
        for (double c : wifi)
            if (std::abs(b.mhz - c) < 8.3) b = SpectrumPoint{b.mhz, 0.8f, 25.f, 0.05f};
    return d;
}

// una imagen de video de un piloto analogico, como las de la comprobacion de su video (Backend::setSurveyShots)
PilotShot shot(double mhz, double snr) {
    QImage img(720, 480, QImage::Format_RGBX8888);
    img.fill(QColor::fromHsv(int(snr * 10) % 360, 200, 200));
    return PilotShot{mhz, float(snr), img};
}

// Abrir un fichero o una URL, sin navegador: la apunta (QDesktopServices::setUrlHandler)
class UrlCatcher : public QObject {
    Q_OBJECT
public:
    QList<QUrl> opened;
public slots:
    void open(const QUrl &u) { opened << u; }
};

void open(FakeBackend &b) {
    RadioStatus s;
    s.open = true;
    emit b.statusChanged(s);
}
}  // namespace

int main(int argc, char **argv) {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QTemporaryDir ini;
    // sin carpeta temporal (TMP/TEMP sin poner o sin permiso: en Windows cae en C:\Windows) todas las de la prueba
    // quedan vacias: el .ini, los informes y lo exportado irian a las carpetas del usuario, y el segundo Export se
    // quedaba esperando a "el fichero ya existe". Mejor parar y decirlo
    if (!ini.isValid()) {
        std::fprintf(stderr, "No se puede crear una carpeta temporal en %s (%s): pon TMP y TEMP a una carpeta "
                     "escribible\n", qUtf8Printable(QDir::tempPath()), qUtf8Printable(ini.errorString()));
        return 2;
    }
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, ini.path());
    QApplication app(argc, argv);
    // los informes que se guardan solos al acabar cada carrera, aqui y no en los Documentos del usuario
    QTemporaryDir reports;
    appSettings().setValue("history/autosaveDir", reports.path());

    {
        // ritmo: el espectro llega cada segundo, a medio barrido; el seguimiento y la recomendacion van por barrido
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setCounts(w, 4, 0);
        drive::setPinned(w, {QStringLiteral("R1"), QStringLiteral("R3"), QStringLiteral("R6"), QStringLiteral("R8")});
        drive::start(w);
        drive::chooseRaceStart(w, false);
        check(drive::raceButton(w)->text() == QStringLiteral("Start race") &&
                  !drive::find<QSpinBox>(&w, "armCount")->isVisibleTo(&w),
              "empezar ya: el boton dice Start race, sin numero de pilotos");
        drive::chooseRaceStart(w, true);
        check(drive::raceButton(w)->text() == QStringLiteral("Start when the pilots are up") &&
                  drive::find<QSpinBox>(&w, "armCount")->isVisibleTo(&w),
              "al salir los pilotos: el mismo boton lo dice, con el numero de pilotos");
        {
            FakeBackend b2;
            ChannelAnalyzer w2(&b2);
            check(drive::raceButton(w2)->text() == QStringLiteral("Start when the pilots are up"),
                  "la forma de empezar se recuerda");
        }
        drive::setRace(w, true);
        check(drive::raceButton(w)->text() == QStringLiteral("Stop race"), "en carrera, el boton dice Stop race");
        check(drive::raceButton(w)->height() < drive::find<QPushButton>(&w, "start")->height(),
              "los botones de la carrera, mas finos que el de empezar el analisis");
        const QVector<Pilot> four{pilot(kR1), pilot(kR3), pilot(kR6), pilot(kR8)};
        const int r0 = w.recomputesForTest();
        for (int k = 0; k < 9; k++) emit b.surveyUpdated(survey(k / 3, four));  // 3 barridos, 3 veces cada uno
        check(drive::raceOn(w) && drive::raceSweeps(w) == 3,
              "9 actualizaciones de 3 barridos: el seguimiento cuenta 3 barridos");
        check(w.recomputesForTest() - r0 == 3, "la recomendacion se recalcula una vez por barrido");
        QVector<Pilot> more = four;
        more.push_back(pilot(5769));  // alguien sale en R4 a medio barrido: se recomienda de nuevo
        emit b.surveyUpdated(survey(2, more));
        check(w.recomputesForTest() - r0 == 4 && drive::raceSweeps(w) == 3,
              "un piloto nuevo a medio barrido: se recomienda de nuevo, sin contar otro barrido");
    }
    {
        // "al salir los pilotos" con un numero: con menos fijados baja al maximo, y al volver a fijar vuelve a ser
        // el que se eligio (no "todos")
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        const QStringList four{QStringLiteral("R1"), QStringLiteral("R3"), QStringLiteral("R6"), QStringLiteral("R8")};
        drive::setPinned(w, four);
        drive::chooseRaceStart(w, true);
        auto *n = drive::find<QSpinBox>(&w, "armCount");
        n->setValue(3);
        drive::setPinned(w, {QStringLiteral("R1"), QStringLiteral("R3")});
        check(n->value() == 2, "esperar a 3 con 2 fijados: espera a los 2");
        drive::setPinned(w, four);
        check(n->value() == 3 && n->maximum() == 4, "esperar a 3: al volver a 4 fijados, sigue siendo 3");
        n->setValue(n->maximum());
        drive::setPinned(w, {QStringLiteral("R1"), QStringLiteral("R3")});
        drive::setPinned(w, four);
        check(n->value() == 4, "esperar a todos: con mas fijados, siguen siendo todos");
        appSettings().remove("analyzer/raceAutoPilots");
    }
    {
        // redes WiFi con nombre: los que ve la tarjeta del equipo en los canales que detecta el analizador
        FakeBackend b;
        ChannelAnalyzer w(&b);
        bool card = true;  // la tarjeta deja leer la lista
        WifiScanner scan([&card] {
            return card ? std::optional(std::vector<wifinames::Bss>{{"Casa_5G", 5745, -60}, {"Bar", 5825, -55},
                                                                     {"Lejos", 5785, -80}})
                        : std::nullopt;
        });
        w.setWifiScanner(&scan);
        open(b);
        drive::setCounts(w, 2, 0);
        drive::start(w);
        emit b.surveyUpdated(withWifi(1, {5745, 5825}));
        const QString a = drive::answer(w);
        check(a.contains(QStringLiteral("channel(s) 149 (Casa_5G), 165 (Bar):")),
              "WiFi en 149 y 165: con el nombre que ve la tarjeta (el del 157 no se detecta: no sale)");
        drive::stop(w);
        card = false;
        drive::start(w);
        emit b.surveyUpdated(withWifi(1, {5745, 5825}));
        check(drive::answer(w).contains(QStringLiteral("channel(s) 149, 165:")),
              "sin acceso a la tarjeta: solo los canales");
    }
    {
        // el nombre de una red ajena es texto, no HTML: el aviso (texto enriquecido) lo muestra tal cual
        FakeBackend b;
        ChannelAnalyzer w(&b);
        WifiScanner scan([] { return std::optional(std::vector<wifinames::Bss>{{"<b>Bar</b> & co", 5825, -55}}); });
        w.setWifiScanner(&scan);
        open(b);
        drive::setCounts(w, 2, 0);
        drive::start(w);
        emit b.surveyUpdated(withWifi(1, {5825}));
        QTextDocument shown;
        shown.setHtml(drive::find<QLabel>(&w, "summary")->text());
        check(shown.toPlainText().contains(QStringLiteral("165 (<b>Bar</b> & co):")),
              "SSID con HTML: se ve el nombre tal cual, sin interpretarlo");
        drive::stop(w);
    }
    {
        // los nombres no bailan: un AP que la tarjeta pierde en un escaneo sigue con el suyo (la red detectada tambien
        // se recuerda), y con el mismo orden aunque cambie la senal. Al log, solo los canales y una vez
        FakeBackend b;
        ChannelAnalyzer w(&b);
        std::vector<wifinames::Bss> card = {{"Casa_5G", 5745, -60}, {"Bar", 5745, -62}, {"Club", 5745, -64}};
        WifiScanner scan([&card] { return std::optional(card); });
        w.setWifiScanner(&scan);
        open(b);
        drive::setPinned(w, {QStringLiteral("F1")});
        drive::setCounts(w, 2, 0);
        const auto measure = [&] {  // empezar pregunta a la tarjeta en seguida
            drive::start(w);
            for (int i = 1; i <= 3; i++) emit b.surveyUpdated(withWifi(i, {5745}));
        };
        loggedAdvice.clear();
        kp::set_log_sink([](kp::LogLevel, const char *line) {
            const QString l = QString::fromUtf8(line);
            if (l.contains(QStringLiteral("recomendacion"))) loggedAdvice << l;
        });
        measure();
        const QString names = QStringLiteral("149 (Casa_5G, Bar +1)");
        check(drive::answer(w).contains(names), "tres redes en el 149: las dos mas fuertes y +1");
        const auto *advice = drive::find<QTreeWidget>(&w, "advice");
        QString notes;
        for (int i = 0; i < advice->topLevelItemCount(); i++) notes += advice->topLevelItem(i)->text(6) + QLatin1Char('\n');
        check(notes.contains(QStringLiteral("WiFi network ") + names), "la nota de F1, encima de esa red: tambien su nombre");
        card = {{"Club", 5745, -57}, {"Bar", 5745, -61}};  // Casa_5G no sale en este escaneo y Club pasa a ser la mas fuerte
        drive::stop(w);
        drive::start(w);
        for (int i = 4; i <= 6; i++) emit b.surveyUpdated(withWifi(i, {5745}));
        check(drive::answer(w).contains(names), "un escaneo sin una de ellas y con otra senal: los mismos nombres");
        drive::stop(w);
        kp::set_log_sink(nullptr);
        check(!loggedAdvice.isEmpty() && loggedAdvice.filter(QStringLiteral("149")).size() == loggedAdvice.size() &&
                  loggedAdvice.filter(QRegularExpression(QStringLiteral("Casa_5G|Bar|Club"))).isEmpty(),
              "al log, los canales WiFi sin los nombres de redes ajenas");
    }
    {
        // la respuesta (que canales usar), en grande encima de la grafica; los avisos, debajo y aparte
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {});
        drive::setCounts(w, 2, 0);
        auto *headline = drive::find<QLabel>(&w, "headline");
        auto *summary = drive::find<QLabel>(&w, "summary");
        check(headline->text() == QStringLiteral("Not measured yet") &&
                  summary->text().startsWith(QStringLiteral("Choose the bands")),
              "sin medir: lo dice en grande, y debajo que hacer");
        drive::start(w);
        emit b.surveyUpdated(survey(1, {}));
        check(headline->text().startsWith(QStringLiteral("Recommended: ")) &&
                  !summary->text().contains(QStringLiteral("Recommended")) &&
                  summary->text().contains(QStringLiteral("still learning")),
              "midiendo: los canales en grande, y debajo los avisos");
        w.resize(1000, 800);
        w.grab();  // coloca la ventana
        const auto top = [&w](const QWidget *c) { return c->mapTo(&w, QPoint(0, 0)).y(); };
        check(top(drive::find<QPushButton>(&w, "start")) < top(headline) && top(headline) < top(drive::view(w)),
              "orden: Empezar, la recomendacion y la grafica");
        drive::setCounts(w, 8, 8);
        check(summary->text().contains(QStringLiteral("Not enough room")), "si no caben, lo avisa debajo");
    }
    {
        // bajo la grafica, primero las pestanas (fijar, la carrera, el historial: lo que se usa) y al final la leyenda,
        // que se consulta. Con la ventana baja la pagina se desplaza, pero las tablas no se quedan en dos filas
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        w.resize(1000, 600);
        auto *tabs = drive::find<QTabWidget>(&w, "tabs");
        const auto top = [&w](const QWidget *c) { return c->mapTo(&w, QPoint(0, 0)).y(); };
        w.grab();
        check(top(drive::view(w)) < top(tabs), "orden: la grafica y, debajo, las pestanas");
        // filas que caben a la vista en una tabla (las de una sola linea de texto)
        const auto rows = [](const QTreeWidget *t) {
            return (t->viewport()->height()) / (t->fontMetrics().height() + 4);
        };
        const struct {
            int tab;
            const char *table;
            int want;
        } tables[] = {{0, "advice", 8}, {1, "raceTable", 8}, {1, "historyPilots", 6}, {1, "historyEvents", 6}};
        for (const auto &t : tables) {
            tabs->setCurrentIndex(t.tab);
            if (QByteArray(t.table).startsWith("history")) drive::showHistory(w);
            w.grab();
            const auto *tree = drive::find<QTreeWidget>(&w, t.table);
            check(rows(tree) >= t.want, qPrintable(QStringLiteral("con la ventana baja, %1 deja ver %2 filas o mas (%3)")
                                                       .arg(QLatin1String(t.table))
                                                       .arg(t.want)
                                                       .arg(rows(tree))));
        }
    }
    {
        // "En el aire": un piloto en un canal fijado lleva la chincheta, como en la grafica y la tabla de la carrera,
        // y no un texto: en el panel estrecho de los ajustes no cabia y salia una barra horizontal
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {QStringLiteral("R6")});
        drive::setCounts(w, 4, 0);
        drive::start(w);
        emit b.surveyUpdated(survey(1, {pilot(kR1), pilot(kR6)}));
        w.resize(1000, 800);
        w.grab();
        auto *air = drive::find<QListWidget>(&w, "onTheAir");
        QListWidgetItem *r6 = nullptr, *r1 = nullptr;
        for (int i = 0; i < air->count(); i++)
            (air->item(i)->text().contains(QStringLiteral("5843")) ? r6 : r1) = air->item(i);
        check(r6 && r1 && !sameIcon(r6, r1) &&
                  !r6->text().contains(QStringLiteral("pinned")),
              "en el aire: el del canal fijado, con la chincheta y sin \"(pinned)\"");
        check(r6 && r6->toolTip().contains(QStringLiteral("pinned")), "en el aire: la chincheta se explica al pasar");
        check(!air->horizontalScrollBar()->isVisible(), "en el aire: sin barra horizontal");
        drive::stop(w);
    }
    {
        // un VTX a 4 MHz de su canal (B3, 5771): en el aire, con el termometro y por que (puede estar caliente)
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {QStringLiteral("E4")});  // 5645: ningun otro canal a menos de 13 MHz
        drive::start(w);
        emit b.surveyUpdated(survey(1, {pilot(kR1), pilot(5775), pilot(5649)}));
        auto *air = drive::find<QListWidget>(&w, "onTheAir");
        const auto item = [air](const char *mhz) -> QListWidgetItem * {
            for (int i = 0; i < air->count(); i++)
                if (air->item(i)->text().contains(QLatin1String(mhz))) return air->item(i);
            return nullptr;
        };
        const auto *hot = item("5775"), *ok = item("5658"), *pinned = item("5649");
        check(hot && ok && !sameIcon(hot, ok) && hot->toolTip().contains(QStringLiteral("overheating")) &&
                  hot->toolTip().contains(QStringLiteral("B3")),
              "en el aire: desviado de su canal, termometro y el porque");
        check(ok && !ok->toolTip().contains(QStringLiteral("overheating")), "en el aire: en su canal, sin termometro");
        check(pinned && pinned->toolTip().contains(QStringLiteral("pinned")) &&
                  pinned->toolTip().contains(QStringLiteral("overheating")),
              "en el aire: fijado y desviado, las dos cosas al pasar");
        drive::stop(w);
    }
    {
        // parar y volver a empezar antes de que llegue la respuesta del backend: sigue en marcha
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::start(w);
        emit b.surveyUpdated(survey(0, {}));
        drive::stop(w);  // stop(): requestStop; su surveyStopped llega en cola
        drive::start(w);
        QCoreApplication::processEvents();
        check(b.stops == 1 && b.starts == 2 && w.isRunning(),
              "Parar y Empezar seguidos: la respuesta del primer Parar no para el segundo");
        emit b.surveyUpdated(survey(0, {}));  // ya barre para esta ventana
        emit b.surveyStopped();  // otra orden (escanear, ver un canal) lo para: eso si
        check(!w.isRunning(), "una parada que no ha pedido la ventana si la para");
        b.queued = false;  // respuesta inmediata (backend en el mismo hilo)
        drive::start(w);
        drive::stop(w);
        drive::start(w);
        check(w.isRunning(), "con respuesta inmediata tambien");
    }
    {
        // el analizador de 2,4 GHz para (su surveyStopped va en cola) y este empieza antes de que llegue: esa
        // respuesta no es para esta ventana, que aun no ha recibido ningun barrido suyo
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::start(w);
        emit b.surveyStopped();  // la respuesta al Parar de la otra ventana
        check(w.isRunning(), "la parada de la otra ventana, antes del primer barrido: sigue en marcha");
    }
    {
        // auto-inicio, aviso de que una senal sola impide el fin automatico, y fin automatico
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setCounts(w, 2, 0);
        drive::setPinned(w, {QStringLiteral("R1"), QStringLiteral("R3")});
        w.setTimeForTest(0);
        drive::start(w);
        emit b.surveyUpdated(survey(0, {}));
        // en carrera o esperando a los pilotos (la version web lo pasa a la pagina: el aviso de version nueva espera)
        QList<bool> racing;
        QObject::connect(&w, &ChannelAnalyzer::racingChanged, [&racing](bool on) { racing << on; });
        drive::arm(w, 0);  // los dos
        check(drive::armed(w) && !drive::raceOn(w), "armado: espera a los pilotos");
        double t = 1;
        int sw = 1;
        const auto feed = [&](const QVector<Pilot> &ps, double seconds) {
            for (const double end = t + seconds; t < end; t += 1) {
                w.setTimeForTest(t);
                emit b.surveyUpdated(survey(sw, ps));
                if (static_cast<int>(t) % 3 == 0) sw++;
            }
        };
        feed({pilot(kR1)}, 5);
        check(drive::armed(w) && !drive::raceOn(w), "uno de dos en el aire: sigue esperando");
        feed({pilot(kR1), pilot(kR3)}, 30);
        check(drive::raceOn(w) && !drive::armed(w), "los dos en el aire: la carrera empieza sola");
        feed({pilot(kR3)}, 90);  // R1 aterriza; en R3 sigue algo (un VTX ajeno, encendido en la mesa...)
        const QStringList h = drive::history(w);
        check(drive::raceOn(w) && h.contains(QStringLiteral("Still on the air: the race will not stop by itself")),
              "uno aterrizado y una senal que sigue: no para sola y lo avisa");
        check(h.count(QStringLiteral("Still on the air: the race will not stop by itself")) == 1,
              "el aviso sale una vez");
        feed({}, 70);
        check(!drive::raceOn(w) && drive::history(w).contains(QStringLiteral("Race stopped")),
              "nadie en el aire durante mas de un minuto: para sola");
        check(racing == QList<bool>{true, false}, "en carrera: desde que espera hasta que para sola, un aviso de cada");
        drive::setRace(w, true);
        drive::setRace(w, false);
        check(racing == QList<bool>{true, false, true, false}, "en carrera: a mano, igual");
    }
    {
        // antes de la carrera, la tabla dice en vivo quien esta en el aire y quien falta, y si hay una senal sin fijar que
        // podria ser la suya
        heats::Roster roster;
        const QString h1 = heats::addHeat(roster, QStringLiteral("Heat 1"));
        heats::assign(roster, h1, heats::addPilot(roster, QStringLiteral("Ana")), QStringLiteral("R1"), false);
        heats::assign(roster, h1, heats::addPilot(roster, QStringLiteral("Bea")), QStringLiteral("R3"), false);
        heats::save(appSettings(), roster);
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::chooseHeat(w, QStringLiteral("Heat 1"));
        const auto *table = drive::find<QTreeWidget>(&w, "raceTable");
        // una fila como se ve: canal y piloto, SNR y recomendacion
        const auto row = [&](int i) {
            const auto *it = table->topLevelItem(i);
            return QStringList{it->text(0), it->text(2), it->text(7)}.join(QLatin1Char('|'));
        };
        drive::start(w);
        const auto headers = [&] { return table->headerItem()->text(2) + QLatin1Char('|') + table->headerItem()->text(7); };
        check(headers() == QStringLiteral("SNR|Status"), "quien falta: sin carrera, cabeceras de lo que hay", headers());
        check(row(0) == QStringLiteral("R1 · Ana|-|"), "quien falta: antes del primer barrido no se dice", row(0));
        emit b.surveyUpdated(survey(1, {pilot(kR1, 31)}));
        check(row(0) == QStringLiteral("R1 · Ana|31 dB|On the air") && row(1) == QStringLiteral("R3 · Bea|-|Not seen yet"),
              "quien falta: Ana en el aire, Bea no", row(0) + QStringLiteral(" / ") + row(1));
        check(table->isColumnHidden(3) && table->isColumnHidden(6) && !table->isColumnHidden(7),
              "quien falta: sin carrera, las columnas de la carrera no se ven");
        emit b.surveyUpdated(survey(2, {pilot(kR1), pilot(5917)}));
        check(row(1) == QStringLiteral("R3 · Bea|-|Not seen yet. On R8?"),
              "quien falta: una senal sin fijar que puede ser la suya", row(1));
        drive::arm(w, 0);
        emit b.surveyUpdated(survey(3, {pilot(kR1), pilot(kR3), pilot(5917)}));
        check(drive::raceOn(w) && !table->isColumnHidden(3) && !row(1).contains(QStringLiteral("On the air")),
              "quien falta: ya estan todos, empieza y la tabla es la de la carrera", row(1));
        check(headers() == QStringLiteral("SNR (median / low)|Recommendation"),
              "quien falta: en carrera, las cabeceras de la carrera", headers());
        drive::setRace(w, false);
        check(!table->isColumnHidden(3), "quien falta: parada, sigue a la vista como ha ido");
        emit b.surveyUpdated(survey(4, {pilot(kR1)}));
        drive::arm(w, 0);
        check(drive::armed(w) && table->isColumnHidden(3) && row(1) == QStringLiteral("R3 · Bea|-|Not seen yet"),
              "quien falta: al esperar para la siguiente, otra vez quien falta", row(1));
        drive::setRace(w, false);
        drive::setPinned(w, {});
        appSettings().remove(QLatin1String(heats::kSettingsKey));
    }

    {
        // barra de barrido: lo que se ha vuelto a medir desde la actualizacion anterior (seq cambia) es donde va
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::start(w);
        const auto part = [](int sweeps, double lo, double hi, quint32 seqIn, quint32 seqOut) {
            SurveyData d = survey(sweeps, {});
            for (auto &x : d.bins) x.seq = x.mhz >= lo && x.mhz < hi ? seqIn : seqOut;
            return d;
        };
        emit b.surveyUpdated(part(0, 5600, 5700, 1, 0));  // primer tercio medido, el resto aun no
        const QVector<int> h1 = drive::view(w)->sweepHeadForTest();
        check(!h1.isEmpty() && *std::min_element(h1.begin(), h1.end()) >= 5600 &&
                  *std::max_element(h1.begin(), h1.end()) < 5700 && drive::view(w)->sweepCellsForTest() == 100,
              "barrido: lo recien medido (5600-5700) y nada mas");
        SurveyData d2 = part(0, 5700, 5800, 2, 1);
        for (auto &x : d2.bins)
            if (x.mhz >= 5800) x.seq = 0;
        emit b.surveyUpdated(d2);
        const QVector<int> h2 = drive::view(w)->sweepHeadForTest();
        check(!h2.isEmpty() && *std::min_element(h2.begin(), h2.end()) >= 5700 &&
                  *std::max_element(h2.begin(), h2.end()) < 5800,
              "barrido: avanza a 5700-5800 (lo de antes no cuenta como nuevo)");
        drive::stop(w);
        drive::start(w);
        check(drive::view(w)->sweepCellsForTest() == 0, "barrido: al volver a empezar se olvida lo de antes");
    }
    {
        // historial por piloto: un intruso encima de R3 durante la carrera; R1 limpio. R3 sale el primero, con graves
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setCounts(w, 2, 0);
        drive::setPinned(w, {QStringLiteral("R1"), QStringLiteral("R3")});
        drive::start(w);
        drive::setRace(w, true);
        for (int k = 0; k < 20; k++) {
            QVector<Pilot> ps{pilot(kR1), pilot(kR3)};
            if (k >= 2) ps.push_back(pilot(5748, 18));  // ajeno, encima de R3
            emit b.surveyUpdated(survey(k, ps));
        }
        drive::setRace(w, false);
        const QStringList s = drive::pilotSummary(w);
        for (const QString &l : s) std::printf("    %s\n", qUtf8Printable(l));
        check(s.size() >= 2 && s[0].startsWith(QStringLiteral("R3:")) && !s[0].startsWith(QStringLiteral("R3: 0 ")),
              "por piloto: R3 (intruso) el primero y con graves");
        check(s.size() >= 2 && s[1].startsWith(QStringLiteral("R1: 0 serious, 0 warnings")),
              "por piloto: R1 sin problemas");
        check(!s.isEmpty() && s.back().startsWith(QStringLiteral("race:")), "lo de toda la carrera, al final");
        const QString verdict = drive::find<QLabel>(&w, "historyVerdict")->text();
        check(verdict.startsWith(QStringLiteral("Most trouble: <b>Pilot 2 (R3)</b>: ")) &&
                  verdict.endsWith(QStringLiteral("No trouble: Pilot 1 (R1).")),
              "por piloto: el que mas problemas ha tenido (R3) y los que ninguno (R1)");
        check(s.filter(QStringLiteral("(race 1)")).size() == s.size(), "primera carrera: todo en la carrera 1");
        {
            // los eventos del elegido (R3, el primero): el problema de su canal en graves (abierto), a donde cambiarlo
            // para la carrera siguiente en cambios de canal, la informacion cerrada, sin eventos atenuado
            const QStringList e = drive::pilotEvents(w);
            for (const QString &l : e) std::printf("    %s\n", qUtf8Printable(l.left(120)));
            check(e.size() == 8 && e[0].startsWith(QStringLiteral("Race 1 · Pilot 2 (R3): SNR ")) &&
                      e[1] == QStringLiteral("Serious (1) [+]") &&
                      e[2].startsWith(QStringLiteral("  Channel problem ")) &&
                      e[2].contains(QStringLiteral("| +0:00 | Someone else is transmitting on top of it.")) &&
                      e[3] == QStringLiteral("Warnings (0) [-]") && e[4] == QStringLiteral("Channel changes (1) [+]") &&
                      e[5].startsWith(QStringLiteral("  For the next race: → E8 ")) &&
                      e[6] == QStringLiteral("Information (1) [-]") &&
                      e[7].startsWith(QStringLiteral("  Summary (worst video) | +0:00 | SNR ")),
                  "eventos de R3: el problema en graves (abierto), el cambio para la siguiente, el resumen (cerrado)");
        }
        drive::setEventGroupOpen(w, 0, false);  // a mano: graves cerrado, informacion abierta
        drive::setEventGroupOpen(w, 3, true);
        drive::setRace(w, true);  // otra carrera, numerada aparte; en esta R3 no sale nunca (VTX apagado)
        for (int k = 20; k < 24; k++) emit b.surveyUpdated(survey(k, {pilot(kR1)}));
        drive::showHistory(w);  // la tabla en vivo (como se ve al abrir la pestaña)
        const QStringList s2 = drive::pilotSummary(w);
        for (const QString &l : s2) std::printf("    %s\n", qUtf8Printable(l));
        const QStringList r2 = s2.filter(QStringLiteral("(race 2)"));
        check(r2.size() == 3 && r2[0].startsWith(QStringLiteral("R3:")) && r2[1].startsWith(QStringLiteral("R1:")) &&
                  r2[2].startsWith(QStringLiteral("race:")),
              "segunda carrera: sus dos pilotos y lo general, aparte de la primera");
        check(s2.filter(QStringLiteral("(race 1)")).size() == s.size(), "la primera carrera sigue igual");
        {
            // rehecho en cada barrido de la segunda carrera: el mismo piloto conserva lo abierto y cerrado a mano
            const QStringList e = drive::pilotEvents(w);
            check(e.size() == 8 && e[1] == QStringLiteral("Serious (1) [-]") &&
                      e[6] == QStringLiteral("Information (1) [+]"),
                  "eventos de R3 rehechos: los grupos se quedan como los dejo el usuario");
            auto *pilots = drive::find<QTreeWidget>(&w, "historyPilots");
            pilots->setCurrentItem(pilots->topLevelItem(1));  // otro piloto: R3 en la segunda carrera
            check(drive::pilotEvents(w) ==
                      QStringList{QStringLiteral("Race 2 · Pilot 2 (R3): Its pilot was never seen."),
                                  QStringLiteral("Serious (0) [-]"), QStringLiteral("Warnings (0) [-]"),
                                  QStringLiteral("Channel changes (0) [-]"), QStringLiteral("Information (0) [-]")},
                  "otro piloto (R3, carrera 2, nunca visto): grupos vacios y cerrados");
            pilots->setCurrentItem(pilots->topLevelItem(0));  // y de vuelta a R3: como al principio
            const QStringList back = drive::pilotEvents(w);
            check(back.size() == 8 && back[1] == QStringLiteral("Serious (1) [+]") &&
                      back[6] == QStringLiteral("Information (1) [-]"),
                  "de vuelta a R3: sus grupos como al principio (graves abiertos)");
        }
    }

    {
        // mis pilotos (marcados en "En el aire"): cada uno, o ya esta en un canal recomendado (lo dice su fila) o
        // tiene que cambiar (lo dice el resumen), nunca las dos cosas ni ninguna. Se lee la ventana como el usuario
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {});  // los fijados de los casos de antes se guardan en el .ini
        drive::setCounts(w, 3, 0);
        drive::start(w);
        const QVector<Pilot> air{pilot(kR1), pilot(5769), pilot(kR8)};
        for (int k = 0; k < 4; k++) emit b.surveyUpdated(survey(k, air));
        // la ventana les pone el nombre de su canal (src/channel_names.h): con el se marca aqui como mio (Pilot::airId)
        const QStringList mine{QStringLiteral("R1"), QStringLiteral("R4"), QStringLiteral("R8")};
        drive::setMine(w, mine);
        QTreeWidget *table = nullptr;
        for (auto *t : w.findChildren<QTreeWidget *>())
            if (t->headerItem()->text(6) == QStringLiteral("Notes")) table = t;
        QString summary = drive::answer(w);
        check(table && table->topLevelItemCount() == 3 && summary.startsWith(QStringLiteral("Recommended:")),
              "mios: la tabla con 3 recomendados y el resumen");
        // cada recomendado, en una pastilla del color de su sistema (analogico: kAnalogColour translucido)
        const QString chip = QStringLiteral("background-color:rgba(%1,%2,%3,")
                                 .arg(kAnalogColour.red()).arg(kAnalogColour.green()).arg(kAnalogColour.blue());
        check(summary.count(chip) == 3, "resumen: los 3 recomendados, en pastillas del color analogico");
        int placed = 0, moving = 0, both = 0;
        for (const QString &ch : mine) {
            bool inRow = false;
            for (int i = 0; table && i < table->topLevelItemCount(); i++)
                inRow = inRow || table->topLevelItem(i)->text(6).contains(QStringLiteral("your pilot %1").arg(ch));
            const bool inSummary = summary.contains(QStringLiteral("<b>%1").arg(ch));
            placed += inRow && !inSummary;
            moving += inSummary && !inRow;
            both += inRow == inSummary;
        }
        std::printf("    mios: %d ya en un recomendado, %d tienen que cambiar\n", placed, moving);
        check(both == 0 && placed + moving == 3, "mios: cada uno, o en su fila o en 'tienen que cambiar'");
        // solo quedan R1, R4 y R8 por analizar: la recomendacion son sus canales y ninguno tiene que cambiar
        QStringList others;
        for (const char *band : {"A", "B", "E", "F", "R"})
            for (int n = 1; n <= 8; n++) others << QStringLiteral("%1%2").arg(QLatin1String(band)).arg(n);
        for (const QString &ch : mine) others.removeAll(ch);
        drive::setExcluded(w, others);
        for (int k = 4; k < 8; k++) emit b.surveyUpdated(survey(k, air));
        summary = drive::answer(w);
        int here = 0;
        for (int i = 0; table && i < table->topLevelItemCount(); i++)
            here += table->topLevelItem(i)->text(6).contains(QStringLiteral("is already here"));
        check(here == 3 && !summary.contains(QStringLiteral("must change")),
              "mios: los tres ya en los recomendados (R1, R4, R8): ninguno tiene que cambiar");
    }
    {
        // un piloto mio que deja de listarse sigue emitiendo: sin video la radio lo borra a los 3 barridos (el C5, en
        // cuanto no lo reconoce). Medido con el adaptador (2026-12-20, B7 fijado y la antena del receptor tapada): su
        // canal marcaba 38 dB de interferencia y se recomendaba moverlo. Hasta kOnAirS se sigue quitando su senal
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {QStringLiteral("R1")});
        drive::setCounts(w, 1, 0);
        w.setTimeForTest(0);
        drive::start(w);
        // la interferencia de R1 en la tabla, como la lee el usuario (-1: sin fila)
        const auto r1Noise = [&w]() {
            for (auto *t : w.findChildren<QTreeWidget *>())
                if (t->headerItem()->text(4) == QStringLiteral("Interference"))
                    for (int i = 0; i < t->topLevelItemCount(); i++)
                        if (t->topLevelItem(i)->text(2) == QStringLiteral("R1"))
                            return t->topLevelItem(i)->text(4).section(QLatin1Char(' '), 0, 0).toDouble();
            return -1.0;
        };
        for (int k = 0; k < 3; k++) {
            w.setTimeForTest(3 * k);
            emit b.surveyUpdated(survey(k, {pilot(kR1)}));
        }
        const double seen = r1Noise();
        SurveyData lost = survey(3, {pilot(kR1)});  // su senal sigue en el espectro, pero ya no se lista
        lost.pilots.clear();
        w.setTimeForTest(20);
        emit b.surveyUpdated(lost);
        const double unlisted = r1Noise();
        lost.sweeps = 4;
        w.setTimeForTest(70);
        emit b.surveyUpdated(lost);
        const double later = r1Noise();
        std::printf("    R1 fijado: %.1f dB visto, %.1f dB sin listar, %.1f dB pasado un minuto\n", seen, unlisted, later);
        check(seen >= 0 && seen < 2, "fijado en el aire: su senal no es interferencia");
        check(unlisted >= 0 && unlisted < 2, "fijado que la radio ya no lista: su senal sigue sin ser interferencia");
        check(later > 10, "pasado un minuto sin verlo: lo que haya en su canal ya cuenta");
    }
    {
        // un piloto mio que sigue listado pero con una lectura floja justo despues de una fuerte: en la media del
        // espectro siguen sus bandas laterales de cuando estaba fuerte. Medido con el adaptador (2026-12-20, B7
        // fijado): 52 dB y luego 13; su canal marco 6,1 dB y salieron redes WiFi falsas a los lados (165 y 173), que
        // la carrera contaba como "Interferencia o Wi-Fi en su canal". Se quita con la SNR mas alta de este rato
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {QStringLiteral("R1")});
        drive::setCounts(w, 1, 0);
        w.setTimeForTest(0);
        drive::start(w);
        const auto r1Noise = [&w]() {
            for (auto *t : w.findChildren<QTreeWidget *>())
                if (t->headerItem()->text(4) == QStringLiteral("Interference"))
                    for (int i = 0; i < t->topLevelItemCount(); i++)
                        if (t->topLevelItem(i)->text(2) == QStringLiteral("R1"))
                            return t->topLevelItem(i)->text(4).section(QLatin1Char(' '), 0, 0).toDouble();
            return -1.0;
        };
        // un VTX fuerte: su portadora (45 dB) y sus bandas laterales (22 dB) hasta 35 MHz del centro
        const auto strong = [](int k, double snr) {
            SurveyData d = survey(k, {});
            for (auto &x : d.bins) {
                const double off = std::abs(x.mhz - kR1);
                if (off < 8) x = SpectrumPoint{x.mhz, 45.f, 45.f, 1.f};
                else if (off < 35) x = SpectrumPoint{x.mhz, 22.f, 22.f, 1.f};
            }
            d.pilots = {pilot(kR1, snr)};
            return d;
        };
        for (int k = 0; k < 3; k++) {
            w.setTimeForTest(3 * k);
            emit b.surveyUpdated(strong(k, 45));
        }
        const double seen = r1Noise();
        w.setTimeForTest(10);
        emit b.surveyUpdated(strong(3, 13));
        const double weak = r1Noise();
        std::printf("    R1 fijado: %.1f dB visto fuerte, %.1f dB con una lectura floja\n", seen, weak);
        check(seen >= 0 && seen < 2, "fijado fuerte: sus bandas laterales no son interferencia de su canal");
        check(weak >= 0 && weak < 2, "fijado con una lectura floja tras una fuerte: tampoco");
    }
    {
        // "En el aire": los mios y los fijados siguen en la lista aunque no se vean, con su estado (al pasar, y en
        // gris), y con + se anade uno mio sin haberlo visto. Desmarcado, el que no se ve sale de la lista
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {QStringLiteral("R8")});
        drive::setCounts(w, 3, 0);
        auto *add = drive::find<QToolButton>(&w, "addPilot");
        check(!add->isEnabled(), "anadir piloto: apagado sin analizar (al empezar se olvidan los mios)");
        w.setTimeForTest(0);
        drive::start(w);
        auto *air = drive::find<QListWidget>(&w, "onTheAir");
        const auto row = [air](const QString &ch) -> QListWidgetItem * {
            QListWidgetItem *found = nullptr;
            for (int i = 0; i < air->count(); i++)
                if (air->item(i)->text().startsWith(ch + QLatin1Char(' '))) {
                    if (found) return nullptr;  // dos filas del mismo: mal
                    found = air->item(i);
                }
            return found;
        };
        const auto grey = [air](const QListWidgetItem *it) {
            return it->foreground().color() == air->palette().color(QPalette::Disabled, QPalette::Text);
        };
        emit b.surveyUpdated(survey(0, {pilot(kR1)}));
        const QListWidgetItem *r8 = row(QStringLiteral("R8"));
        check(r8 && r8->checkState() == Qt::Checked && !(r8->flags() & Qt::ItemIsUserCheckable) &&
                  r8->toolTip().contains(QStringLiteral("pinned")) && r8->toolTip().contains(QStringLiteral("Not seen")) &&
                  grey(r8),
              "en el aire: el fijado sin verse, en la lista, en gris y \"no se ve\"");
        const QListWidgetItem *r1 = row(QStringLiteral("R1"));
        check(r1 && r1->toolTip().contains(QStringLiteral("On the air")) && !grey(r1), "en el aire: el visto, \"en el aire\"");
        // con su casilla a la vista, sin marcar: si no hay estado de casilla, Qt no la dibuja y no se puede marcar
        check(r1 && (r1->flags() & Qt::ItemIsUserCheckable) && r1->data(Qt::CheckStateRole).isValid() &&
                  r1->checkState() == Qt::Unchecked,
              "en el aire: el visto, con su casilla sin marcar");
        drive::setMine(w, {QStringLiteral("R1")});
        w.setTimeForTest(20);
        emit b.surveyUpdated(survey(1, {}));
        r1 = row(QStringLiteral("R1"));
        check(r1 && r1->checkState() == Qt::Checked && r1->toolTip().contains(QStringLiteral("Not seen for 20 s")) &&
                  grey(r1),
              "en el aire: el mio que deja de verse sigue, marcado, \"no se ve desde hace 20 s\"");
        check(drive::addPilot(w, QStringLiteral("R3")), "anadir piloto: R3 en el menu");
        const QListWidgetItem *r3 = row(QStringLiteral("R3"));
        check(r3 && r3->checkState() == Qt::Checked && r3->toolTip().contains(QStringLiteral("Added by hand")) &&
                  grey(r3),
              "anadir piloto: R3 en la lista, mio, \"anadido a mano\"");
        QString notes;
        for (auto *t : w.findChildren<QTreeWidget *>())
            if (t->headerItem()->text(6) == QStringLiteral("Notes"))
                for (int i = 0; i < t->topLevelItemCount(); i++) notes += t->topLevelItem(i)->text(6);
        const QString summary = drive::answer(w);
        check(notes.contains(QStringLiteral("your pilot R3")) || summary.contains(QStringLiteral("<b>R3")),
              "anadir piloto: cuenta en la recomendacion (en su fila o en 'tienen que cambiar')");
        w.setTimeForTest(25);
        emit b.surveyUpdated(survey(2, {pilot(kR3)}));
        r3 = row(QStringLiteral("R3"));
        check(r3 && r3->checkState() == Qt::Checked && r3->toolTip().contains(QStringLiteral("On the air")) && !grey(r3),
              "anadir piloto: al verse, la misma fila, mio y \"en el aire\"");
        drive::setMine(w, {QStringLiteral("R3")});  // R1 desmarcado
        QCoreApplication::processEvents();
        check(!row(QStringLiteral("R1")) && row(QStringLiteral("R3")) && row(QStringLiteral("R8")),
              "en el aire: el que no se ve, desmarcado, sale de la lista");
    }
    {
        // una senal sin canal (DJI) se reconoce por sus MHz, y su centro medido baila: los de DJI acaban en .5 y el
        // redondeo salta de 5768 a 5769. Marcada como mia, lo sigue siendo
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {});
        drive::start(w);
        Pilot dji = digital(5768.4, "dji");
        emit b.surveyUpdated(survey(1, {dji}));
        auto *air = drive::find<QListWidget>(&w, "onTheAir");
        check(air->count() == 1 && air->item(0)->text().startsWith(QStringLiteral("5768 MHz")),
              "DJI en el aire: sus MHz, sin canal ni repetirlos");
        air->item(0)->setCheckState(Qt::Checked);
        bool kept = true;
        for (int k = 2; k < 8; k++) {
            dji.freqMHz = k % 2 ? 5768.4 : 5768.6;
            emit b.surveyUpdated(survey(k, {dji}));
            kept = kept && air->count() == 1 && air->item(0)->checkState() == Qt::Checked;
        }
        check(kept, "DJI marcado como mio: lo sigue siendo aunque su centro baile entre 5768.4 y 5768.6");
    }
    {
        // un DJI junto a un canal HDZero fijado no es su piloto; una digital sin identificar puede serlo (un HDZero
        // medido a mas de 2 MHz de su canal sale asi)
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {QStringLiteral("hdz:R5")});  // 5806
        drive::start(w);
        emit b.surveyUpdated(survey(1, {digital(5804.5, "dji", 9)}));
        check(mineShown(w).isEmpty(), "DJI junto a un HDZero fijado: no es su piloto");
        emit b.surveyUpdated(survey(2, {digital(5809, "digital", 27)}));
        check(mineShown(w).size() == 1, "digital sin identificar junto a un HDZero fijado: puede ser el suyo");
        emit b.surveyUpdated(survey(3, {digital(5806, "hdzero", 27)}));
        check(mineShown(w).size() == 1, "HDZero en su canal fijado: es el suyo");
        drive::setPinned(w, {});
    }
    {
        // "mio" va con la senal durante todo el analisis
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {});
        auto *air = drive::find<QListWidget>(&w, "onTheAir");
        const auto restart = [&](const QVector<Pilot> &ps) {
            drive::stop(w);
            QCoreApplication::processEvents();
            drive::start(w);
            emit b.surveyUpdated(survey(1, ps));
        };
        restart({digital(5770.9, "hdzero", 27)});
        air->item(0)->setCheckState(Qt::Checked);
        bool kept = true;
        for (int k = 2; k < 6; k++) {  // a 2 MHz de R4, el limite para decir que es HDZero
            emit b.surveyUpdated(survey(k, {k % 2 ? digital(5770.9, "hdzero", 27) : digital(5771.1, "digital", 27)}));
            kept = kept && mineShown(w).size() == 1;
        }
        check(kept, "mio: sigue siendolo aunque un barrido la clasifique de otra forma");

        restart({digital(5768.4, "dji")});
        air->item(0)->setCheckState(Qt::Checked);
        emit b.surveyUpdated(survey(2, {}));
        emit b.surveyUpdated(survey(3, {digital(5768.6, "dji")}));
        check(mineShown(w).size() == 1, "mio: un DJI que se apaga y vuelve lo sigue siendo");

        restart({digital(5768, "dji", 9)});
        air->item(0)->setCheckState(Qt::Checked);
        for (int k = 2; k < 8; k++) emit b.surveyUpdated(survey(k, {digital(5768 + k, "dji", 9)}));  // hasta 5775
        emit b.surveyUpdated(survey(8, {digital(5775, "dji", 9), digital(5768, "dji", 9)}));
        check(air->count() == 2 && mineShown(w) == QStringList{QStringLiteral("5775")},
              "mio: otra senal donde se vio primero la mia es otra, sin marcar");

        restart({pilot(5769), digital(5769, "hdzero", 27)});
        check(air->count() == 2, "analogico y HDZero en el mismo canal: salen los dos");

        restart({pilot(5880)});  // R7 o F8 (los canales elegidos quedan para el resto de las pruebas)
        air->item(0)->setCheckState(Qt::Checked);
        const QString before = air->item(0)->text();
        chnames::choose(QStringLiteral("F8"));
        emit b.surveyUpdated(survey(2, {pilot(5880)}));
        check(air->item(0)->text() != before && mineShown(w).size() == 1,
              "mio: un analogico lo sigue siendo al elegir cual es su canal");

        // en la frecuencia donde el nombre pasa a ser el de otro canal
        const auto name = [](double mhz) { return chnames::resolve(mhz).name; };
        double edge = 0;  // donde cambia el nombre, al subir de frecuencia
        for (double f = 5740; f < 5900 && edge == 0; f += 0.5)
            if (name(f) != name(f + 0.5)) edge = f;
        restart({pilot(edge)});
        air->item(0)->setCheckState(Qt::Checked);
        emit b.surveyUpdated(survey(2, {pilot(edge + 0.5)}));
        check(edge > 0 && mineShown(w).size() == 1, "mio: un analogico entre dos canales lo sigue siendo");

        restart({pilot(5766)});
        air->item(0)->setCheckState(Qt::Checked);
        emit b.surveyUpdated(survey(2, {pilot(5771)}));
        check(name(5766) == name(5771) && mineShown(w).size() == 1,
              "mio: un analogico que se mide a 5 MHz, en el mismo canal, lo sigue siendo");
    }
    {
        // cursor: con el raton sobre la grafica, una linea en esa frecuencia; al salir, nada
        FakeBackend b;
        ChannelAnalyzer w(&b);
        SpectrumView *v = drive::view(w);
        v->resize(760, 300);
        const drive::Hover h = drive::hover(v, 380);
        check(h.marksColumn(380), "cursor: con el raton encima se marca su frecuencia");
        check(h.after == h.before, "cursor: al salir el raton no queda nada");
        const drive::Hover margin = drive::hover(v, 3);
        check(margin.over == margin.before, "cursor: fuera del eje de frecuencias no se marca nada");
        // lo que dice: MHz y canales cerca (como los pilotos, src/channel_names.h); los dB del MHz medido ahi
        const QVector<SpectrumPoint> cells{{5804.5, 3.f, 6.f, 0.f}, {5805.5, 12.4f, 20.f, 0.f}};
        const QStringList t = SpectrumView::cursorText(5805.7, cells);
        std::printf("    cursor en 5805.7: %s\n", qPrintable(t.join(QStringLiteral(" | "))));
        check(t.size() == 2 && t[0].startsWith(QStringLiteral("5806 MHz · R5/")) &&
                  t[1] == QStringLiteral("avg 12 dB · peak 20 dB"),
              "cursor: MHz, canales cerca y dB medios y de pico");
        check(SpectrumView::cursorText(5990, cells) == QStringList{QStringLiteral("5990 MHz")},
              "cursor: sin canal cerca ni medida, solo los MHz");
        const QStringList held = SpectrumView::cursorText(5805.7, cells, 31.6f);
        check(held.size() == 2 && held[1] == QStringLiteral("avg 12 dB · peak 20 dB · max 32 dB"),
              "cursor: con retencion de picos, tambien el maximo visto");
        const QStringList more = SpectrumView::cursorText(5805.7, cells, {}, 3.2f);
        const QStringList less = SpectrumView::cursorText(5805.7, cells, {}, 25.f);
        check(more.size() == 3 && more[2] == QStringLiteral("reference 3 dB (+9)") && less.size() == 3 &&
                  less[2] == QStringLiteral("reference 25 dB (-13)"),
              "cursor: con una referencia, la de ahi y cuanto ha cambiado");
        check(SpectrumView::cursorText(5990, cells, {}, 3.f).size() == 1,
              "cursor: sin medida ahi, sin comparar");
    }
    {
        // la zona de la media, rellena hasta el eje en toda la banda, tambien junto a un hueco sin medir. Sin cerrar
        // cada tramo abajo, el relleno acababa en diagonal, del final del tramo a su principio
        SpectrumView v;
        v.resize(760, 300);
        const auto shot = [&v](float db) {
            SurveyData d;
            for (double f = 5700.078; f < 5800; f += 0.15625) {
                if (f > 5740 && f < 5750) continue;  // sin medir
                SpectrumPoint p{f, db, 35, 0, 1};
                p.lastMeanDb = 35;
                d.bins << p;
            }
            v.setData(d, {}, 5700, 5800);
            return v.grab().toImage();
        };
        const QImage none = shot(0), full = shot(20);
        const int left = SpectrumView::plotLeft(QFontMetrics(v.font()));
        const auto x = [&](double mhz) {
            return left + int((mhz - 5700) / 100 * (v.width() - SpectrumView::kPlotRightMargin - left));
        };
        // filas sin rellenar entre la primera y la ultima que cambian con la media
        const auto holes = [&](double mhz) {
            std::vector<bool> changed;
            for (int y = 0; y < full.height(); ++y) changed.push_back(full.pixel(x(mhz), y) != none.pixel(x(mhz), y));
            const auto first = std::find(changed.begin(), changed.end(), true);
            const auto last = std::find(changed.rbegin(), changed.rend(), true).base();
            return first == changed.end() ? -1 : int(std::count(first, last, false));  // -1: nada pintado
        };
        std::printf("    filas sin rellenar: %d (5705), %d (5738), %d (5755), %d (5795); en el hueco %d\n", holes(5705),
                    holes(5738), holes(5755), holes(5795), holes(5745));
        check(holes(5705) == 0 && holes(5738) == 0 && holes(5755) == 0 && holes(5795) == 0,
              "media: rellena hasta el eje en toda la banda");
        check(holes(5745) == -1, "media: el hueco sin medir, sin rellenar");
    }
    {
        // linea de "ahora": la ultima pasada sola, sobre la media. Con la misma media, sube y baja con lo que hay
        SpectrumView v;
        v.resize(760, 300);
        const auto shot = [&v](float nowDb) {
            SurveyData d;
            for (double f = 5700.078; f < 5800; f += 0.15625) {
                SpectrumPoint p{f, 15, 15, 0, 1};
                p.lastMeanDb = std::abs(f - 5750) < 8 ? nowDb : 15.f;
                d.bins << p;
            }
            v.setData(d, {}, 5700, 5800);
            return v.grab().toImage();
        };
        const QImage same = shot(15);  // la linea, encima de la media
        const int left = SpectrumView::plotLeft(QFontMetrics(v.font()));
        const int x = left + (v.width() - SpectrumView::kPlotRightMargin - left) / 2;  // 5750 MHz
        const auto lineY = [&](float nowDb) {  // la fila mas lejos de la media que cambia en 5750 MHz; -1: ninguna
            const QImage img = shot(nowDb);
            int first = -1, last = -1;
            for (int y = 0; y < img.height(); ++y)
                if (img.pixel(x, y) != same.pixel(x, y)) last = y, first = first < 0 ? y : first;
            return nowDb > 15 ? first : last;
        };
        const int off = lineY(0), up = lineY(25), top = lineY(35);
        std::printf("    linea de ahora: 0 dB en y %d, 25 dB en y %d, 35 dB en y %d\n", off, up, top);
        check(top > 0 && top < up && up < off, "ahora: la linea sigue a la ultima pasada, con la media quieta");
    }
    {
        // retencion de picos (boton Max hold): lo mas alto visto en cada MHz se queda aunque ya no este
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        SpectrumView *v = drive::view(w);
        v->resize(760, 300);
        auto *hold = drive::find<QToolButton>(&w, "peakHold");
        check(hold->isCheckable() && !hold->isChecked(), "max hold: un boton, apagado al principio");
        // encendido se nota de un vistazo: el fondo, del color de resalte (como la seccion elegida en la barra
        // lateral); solo hundido apenas se distinguia
        const auto highlighted = [&w, hold] {
            w.grab();  // coloca la ventana
            const QImage img = hold->grab().toImage();
            const QRgb hl = w.palette().color(QPalette::Highlight).rgb();
            int n = 0;
            for (int y = 0; y < img.height(); ++y)
                for (int x = 0; x < img.width(); ++x) n += img.pixel(x, y) == hl;
            return n > img.width() * img.height() / 3;
        };
        check(!highlighted(), "max hold: apagado, sin el color de resalte");
        hold->click();
        check(highlighted(), "max hold: encendido, con el fondo del color de resalte");
        hold->click();
        // arriba de la grafica (por encima de 20 dB): un piloto de 25 dB se ve; el espectro llano, no
        const auto upper = [v] {
            v->grab();
            const QImage img = v->grab().toImage();
            return img.copy(0, 0, img.width(), img.height() / 2);
        };
        drive::start(w);
        hold->click();
        emit b.surveyUpdated(survey(0, {pilot(5800)}));
        emit b.surveyUpdated(survey(0, {}));
        const QImage held = upper();
        hold->click();
        const QImage off = upper();
        check(held != off, "max hold: el piloto que ya se fue sigue dibujado");
        hold->click();
        emit b.surveyUpdated(survey(0, {}));
        check(upper() == off, "max hold: al volver a encenderlo empieza de cero");
        emit b.surveyUpdated(survey(0, {pilot(5800)}));
        drive::stop(w);
        drive::start(w);
        emit b.surveyUpdated(survey(0, {}));
        check(hold->isChecked() && upper() == off, "max hold: un analisis nuevo empieza de cero");
    }
    {
        // comparar (boton Compare): la media de cuando se enciende queda dibujada, con lo que cambia desde entonces
        using Change = SpectrumView::Change;
        check(SpectrumView::changeOf(20, 1) == Change::New && SpectrumView::changeOf(1, 20) == Change::Gone &&
                  SpectrumView::changeOf(3, 1) == Change::None && SpectrumView::changeOf(1, 3) == Change::None,
              "comparar: aparece, se va o, con menos de 3 dB, sigue igual");
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        SpectrumView *v = drive::view(w);
        v->resize(760, 300);
        auto *compare = drive::find<QToolButton>(&w, "compare");
        check(compare->isCheckable() && !compare->isChecked() && !compare->isEnabled(),
              "comparar: sin nada medido, apagado (no hay con que)");
        const auto upper = [v] {  // por encima de 20 dB: el piloto de 25 dB se ve; el espectro llano, no
            v->grab();
            const QImage img = v->grab().toImage();
            return img.copy(0, 0, img.width(), img.height() / 2);
        };
        drive::start(w);
        emit b.surveyUpdated(survey(0, {}));
        const QImage flat = upper();
        emit b.surveyUpdated(survey(0, {pilot(5800)}));
        const QImage flying = upper();
        check(compare->isEnabled(), "comparar: con algo medido, se puede");
        compare->click();
        emit b.surveyUpdated(survey(0, {}));
        const QImage gone = upper();
        check(gone != flat && gone != flying, "comparar: el piloto que se fue queda marcado como tal");
        drive::find<QToolButton>(&w, "clearGraphs")->click();
        check(compare->isEnabled() && compare->isChecked(), "comparar: al limpiar, la referencia se conserva");
        emit b.surveyUpdated(survey(0, {}));
        check(upper() == gone, "comparar: tras limpiar, contra la misma referencia");
        drive::stop(w);
        drive::start(w);
        emit b.surveyUpdated(survey(0, {}));
        check(upper() == gone, "comparar: en otro analisis, contra la misma referencia");
        compare->click();
        check(upper() == flat, "comparar: al apagarlo no queda nada");
        compare->click();
        check(upper() == flat, "comparar: al volver a encenderlo, contra lo de ahora");
        emit b.surveyUpdated(survey(0, {pilot(5800)}));
        check(upper() != flying, "comparar: el piloto que llega queda marcado");
        drive::stop(w);
    }
    {
        // aviso de carrera en curso: en la cabecera, se vea la pestana que se vea; un clic lleva a la de la carrera
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        w.resize(1000, 900);
        auto *tabs = drive::find<QTabWidget>(&w, "tabs");
        auto *notice = drive::find<QLabel>(&w, "raceNotice");  // un estado, no un boton
        drive::start(w);
        check(!notice->isVisibleTo(&w), "aviso de carrera: sin carrera, no se ve");
        drive::setPinned(w, {QStringLiteral("R1"), QStringLiteral("R3")});
        drive::setRace(w, true);
        // la carrera y su historial, en la misma pestana: en vivo o el historial
        auto *live = drive::find<QToolButton>(&w, "raceLive");
        const auto *table = drive::find<QTreeWidget>(&w, "raceTable");
        check(tabs->count() == 2 && live->isChecked() && table->isVisibleTo(&w) && drive::historyWhere(w) == -1,
              "carrera: en su pestana, en vivo");
        drive::showHistory(w);
        check(!live->isChecked() && !table->isVisibleTo(&w) && drive::historyWhere(w) == 0,
              "carrera: el historial, en la misma pestana");
        tabs->setCurrentIndex(0);
        check(!live->isVisibleTo(&w), "carrera: en vivo o historial, solo en su pestana");
        check(drive::raceOn(w) && notice->isVisibleTo(&w) && notice->text().contains(QStringLiteral("Race in progress")),
              "aviso de carrera: en carrera, se ve desde otra pestana");
        check(notice->toolTip().contains(QStringLiteral("R1, R3")), "aviso de carrera: el tooltip dice que canales sigue");
        drive::click(notice, notice->width() / 2);
        check(tabs->currentIndex() == 1 && table->isVisibleTo(&w), "aviso de carrera: un clic lleva a la carrera, en vivo");
        drive::setRace(w, false);
        check(!notice->isVisibleTo(&w), "aviso de carrera: parada, ya no se ve");
        drive::setPinned(w, {});
        drive::stop(w);
    }
    {
        // esperando el primer barrido (al empezar y tras Clear): un aviso en medio de la grafica. Sin el, la grafica
        // vacia parecia la app colgada (con el C5, el primer barrido tras Clear tardaba)
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        SpectrumView *v = drive::view(w);
        v->resize(760, 300);
        // la pastilla del aviso: un relleno plano (el texto con alfa 20 sobre el fondo), del mismo color en muchos
        // pixeles. Se busca en toda la grafica: su sitio depende de la fuente (en Linux, mas grande) y el texto, del
        // suavizado (ningun pixel del color exacto: la CI fallaba). Nada mas se pinta de ese color
        const auto noticePixels = [v] {
            QImage dot(1, 1, QImage::Format_ARGB32_Premultiplied);
            dot.fill(v->palette().color(QPalette::Base));
            {
                QPainter p(&dot);
                QColor fill = v->palette().color(QPalette::Text);
                fill.setAlpha(20);
                p.fillRect(dot.rect(), fill);
            }
            const QImage img = v->grab().toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
            int n = 0;
            for (int y = 0; y < img.height(); y++)
                for (int x = 0; x < img.width(); x++) n += img.pixel(x, y) == dot.pixel(0, 0);
            return n > 100 ? n : 0;  // una pastilla: cientos de pixeles
        };
        check(noticePixels() == 0, "esperando: parado, nada en medio de la grafica");
        drive::start(w);
        check(noticePixels() > 0, "esperando: en marcha y sin datos, un aviso en medio de la grafica");
        emit b.surveyUpdated(survey(1, {}));
        check(noticePixels() == 0, "esperando: con el primer barrido, el aviso se va");
        drive::find<QToolButton>(&w, "clearGraphs")->click();
        check(noticePixels() > 0, "esperando: tras Clear, otra vez el aviso");
        drive::stop(w);
    }
    {
        // un VTX desviado de su canal: en la grafica, la zona entre su canal y donde esta, y el termometro junto a
        // su etiqueta, en el color de aviso (ambar); en su canal, nada de eso
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        SpectrumView *v = drive::view(w);
        v->resize(760, 300);
        const auto warnPixels = [v] {
            v->grab();
            const QImage img = v->grab().toImage();
            int n = 0;
            for (int y = 0; y < img.height() / 2; y++)  // la grafica: sin las filas de canales de abajo
                for (int x = 0; x < img.width(); x++) {
                    const QColor c = img.pixelColor(x, y), a = warnColour();
                    n += std::abs(c.hue() - a.hue()) < 12 && c.saturation() > 40;  // la zona, translucida, mas palida
                }
            return n;
        };
        // rayada: sobre el fondo naranja de las rafagas una zona lisa no se distinguia (visto con el adaptador). Se
        // cuentan los pixeles de ambar nuevo (el que aparece al desviarse: en Linux la grafica ya tiene ese tono en su
        // canal) que siguen una diagonal: el de arriba a la derecha tambien lo es, y el de la derecha y el de arriba
        // no. Una zona lisa o un borde vertical no tienen ninguno
        const auto amberAt = [](const QImage &img, int x, int y) {
            const QColor c = img.pixelColor(x, y), a = warnColour();
            return std::abs(c.hue() - a.hue()) < 12 && c.saturation() > 120;
        };
        const auto stripes = [&](const QImage &before, const QImage &after) {
            const auto fresh = [&](int x, int y) { return amberAt(after, x, y) && !amberAt(before, x, y); };
            int n = 0;
            for (int y = 1; y < after.height() / 2; y++)
                for (int x = 0; x + 1 < std::min(before.width(), after.width()); x++)
                    n += fresh(x, y) && fresh(x + 1, y - 1) && !fresh(x + 1, y) && !fresh(x, y - 1);
            return n;
        };
        drive::start(w);
        emit b.surveyUpdated(survey(0, {pilot(5771)}));  // en B3
        const int onChannel = warnPixels();
        const QImage onImg = v->grab().toImage();
        emit b.surveyUpdated(survey(0, {pilot(5775)}));  // a +4 MHz de B3
        const int drifted = warnPixels();
        const int striped = stripes(onImg, v->grab().toImage());
        std::printf("  pixeles en diagonal (rayas) al desviarse: %d\n", striped);
        check(striped >= 40, "grafica: la zona de desvio, rayada (se ve sobre las rafagas)");
        // en Linux (CI) la grafica ya tiene pixeles de ese tono sin desvio (medido: 226 en su canal y 600 desviado;
        // en Windows, 0 y 405): se compara con el mismo piloto en su canal, no con cero
        std::printf("  pixeles ambar: %d en su canal, %d desviado\n", onChannel, drifted);
        check(drifted > onChannel + 150, "grafica: desviado, zona de desvio y termometro en ambar; en su canal, no");
        drive::stop(w);
    }
    {
        // sin filas de canales (antes de medir, sin recomendacion) no se les guarda sitio: en el movil quedaba un
        // hueco vacio bajo los MHz del eje. Lo ultimo pintado, cerca del borde de abajo
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        SpectrumView *v = drive::view(w);
        v->resize(760, 300);
        const QImage img = v->grab().toImage();
        const QRgb base = v->palette().color(QPalette::Base).rgb();
        int last = 0;
        for (int y = 0; y < img.height(); y++)
            for (int x = 0; x < img.width(); x++)
                if (img.pixel(x, y) != base) last = y;
        check(img.height() - 1 - last < 2 * v->fontMetrics().height(),
              "sin filas de canales, la grafica llega hasta abajo (sin hueco bajo el eje)");
    }
    {
        // el panel de los ajustes, tan ancho como sus textos: con la letra de la web, mas ancha, a 220 px fijos salian
        // cortados ("Pilotos que vuelan a la ve"). Aqui, con una letra grande, puesta con la ventana ya a la vista
        FakeBackend b;
        ChannelAnalyzer w(&b);
        w.resize(1280, 900);
        const auto settle = [&w] {
            for (int i = 0; i < 5; i++) QCoreApplication::processEvents();
            w.grab();
        };
        const auto *side = drive::find<QWidget>(&w, "settings");
        const auto cut = [side] {  // los textos que no caben
            QStringList l;
            for (const QLabel *c : side->findChildren<QLabel *>())
                if (c->isVisibleTo(side) && !c->wordWrap() && c->width() < c->sizeHint().width()) l << c->text();
            for (const QCheckBox *c : side->findChildren<QCheckBox *>())
                if (c->isVisibleTo(side) && c->width() < c->sizeHint().width()) l << c->text();
            for (const QComboBox *c : side->findChildren<QComboBox *>())
                if (c->isVisibleTo(side) && c->width() < c->sizeHint().width()) l << c->currentText();
            return l;
        };
        settle();
        check(side->width() == 220 && cut().isEmpty(), "ajustes: con letra normal, su ancho de siempre",
              QStringLiteral("%1 px: %2").arg(side->width()).arg(cut().join(QStringLiteral(" / "))));
        QFont big = w.font();
        big.setPointSizeF(big.pointSizeF() * 2);
        w.setFont(big);
        settle();
        check(side->width() > 220 && cut().isEmpty(), "ajustes: con letra grande, mas ancho y sin textos cortados",
              QStringLiteral("%1 px: %2").arg(side->width()).arg(cut().join(QStringLiteral(" / "))));
        w.setFont(QFont());
        settle();
        check(side->width() == 220, "ajustes: y vuelve a su ancho", QString::number(side->width()));
    }
    {
        // limpiar las graficas (boton Clear): un barrido limpio sin parar el analisis. La radio vuelve a empezar su
        // media y se olvida lo pintado: espectro, retencion de picos y cascada
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        SpectrumView *v = drive::view(w);
        v->resize(760, 300);
        auto *clear = drive::find<QToolButton>(&w, "clearGraphs");
        auto *hold = drive::find<QToolButton>(&w, "peakHold");
        auto *exp = drive::find<QToolButton>(&w, "exportSpectrum");
        check(!clear->isEnabled() && clear->toolTip().contains(QStringLiteral("Start the analysis")),
              "limpiar: parado, apagado, y el tooltip dice por que");
        {
            // limpia las dos graficas: va con el analisis, a la izquierda de su boton y a su altura
            w.resize(1000, 900);
            w.grab();  // coloca la ventana
            auto *startBtn = drive::find<QPushButton>(&w, "start");
            const QRect c(clear->mapTo(&w, QPoint()), clear->size()), s(startBtn->mapTo(&w, QPoint()), startBtn->size());
            check(c.right() < s.left() && s.left() - c.right() < 30 && c.center().y() == s.center().y(),
                  "limpiar: junto al boton de empezar el analisis, a su izquierda");
            // en un movil el titulo se parte en dos lineas y la fila crece: Clear seguia la fila y salia alto y
            // estrecho (visto en Android); va a la altura de Start
            // (la fuente de offscreen es estrecha y aqui cabria en una linea: una letra grande hace la fila igual de alta)
            w.setShape(ScreenShape::Portrait);
            w.setStyleSheet(QStringLiteral("QLabel { font-size: 40px; }"));
            w.resize(375, 900);
            w.grab();
            const QRect cm(clear->mapTo(&w, QPoint()), clear->size()), sm(startBtn->mapTo(&w, QPoint()), startBtn->size());
            check(cm.height() == sm.height() && cm.center().y() == sm.center().y(),
                  "limpiar: en el movil, a la altura del boton de empezar, no a la de la fila");
            w.setStyleSheet(QString());
            // "Edit..." a secas, al lado de Clear, no decia que
            const auto *edit = drive::find<QToolButton>(&w, "editHeats");
            const auto *heatBox = drive::find<QComboBox>(&w, "heat");
            const auto gap = [&] { return edit->mapTo(&w, QPoint()).x() - heatBox->mapTo(&w, QPoint(heatBox->width(), 0)).x(); };
            const auto pencil = [&] {  // solo el lapiz, pegado al selector, y que hace, en su ayuda
                return edit->toolButtonStyle() == Qt::ToolButtonIconOnly && !edit->icon().isNull() && gap() >= 0 &&
                       gap() <= 3 && edit->toolTip().startsWith(QStringLiteral("Edit the pilots and heats"));
            };
            check(pencil(), "editar mangas: en el movil, un lapiz pegado al selector", QString::number(gap()));
            // los titulos de las graficas: en el movil salian cortados ("Espectro: nivel sobre el ruido, y lo"). Ahi,
            // el nombre corto entero, y la frase en su tooltip
            auto *specTitle = drive::find<QLabel>(&w, "spectrumTitle");
            auto *wfTitle = drive::find<QToolButton>(&w, "waterfallBoxToggle");
            check(specTitle->fontMetrics().horizontalAdvance(specTitle->text()) <= specTitle->width() &&
                      wfTitle->sizeHint().width() <= wfTitle->width() &&
                      specTitle->toolTip().contains(QStringLiteral("noise floor")) &&
                      wfTitle->toolTip().contains(QStringLiteral("newest on top")),
                  "titulos de las graficas: en el movil caben enteros, y la frase en su tooltip");
            w.setShape(ScreenShape::Desktop);
            check(specTitle->text().contains(QStringLiteral("noise floor")) &&
                      wfTitle->text().contains(QStringLiteral("newest on top")),
                  "titulos de las graficas: en escritorio, la frase entera");
            w.resize(1000, 900);
            w.grab();
            check(pencil(), "editar mangas: en escritorio, igual", QString::number(gap()));
        }
        const auto upper = [v] {
            v->grab();
            const QImage img = v->grab().toImage();
            return img.copy(0, 0, img.width(), img.height() / 2);
        };
        drive::start(w);
        check(clear->isEnabled(), "limpiar: en marcha, se puede");
        hold->click();
        emit b.surveyUpdated(survey(0, {}));
        const QImage empty = upper();
        emit b.surveyUpdated(survey(1, {pilot(5800)}));
        emit b.surveyUpdated(survey(2, {}));  // ya se fue: solo lo retiene Max hold
        check(upper() != empty, "limpiar: antes, el piloto retenido se ve");
        const int starts = b.starts;
        clear->click();
        check(w.isRunning() && b.starts == starts + 1, "limpiar: la radio vuelve a empezar, sin parar el analisis");
        check(!exp->isEnabled(), "limpiar: lo medido se olvida (nada que exportar hasta el siguiente)");
        WaterfallView *wf = drive::waterfall(w);
        check(wf && wf->cursorText(5800, 0).size() == 1, "limpiar: la cascada, vacia");
        emit b.surveyUpdated(survey(0, {}));
        check(hold->isChecked() && upper() == empty, "limpiar: la retencion de picos empieza de cero");
        // en carrera, no: la radio olvidaria los pilotos que sigue el seguimiento
        drive::setPinned(w, {QStringLiteral("R1")});
        drive::setRace(w, true);
        check(drive::raceOn(w) && !clear->isEnabled() && clear->toolTip().contains(QStringLiteral("Not during a race")),
              "limpiar: en carrera, apagado, y el tooltip dice por que");
        drive::setRace(w, false);
        check(clear->isEnabled(), "limpiar: parada la carrera, otra vez se puede");
        drive::setPinned(w, {});
        drive::stop(w);
        check(!clear->isEnabled(), "limpiar: al parar, apagado otra vez");
    }
    {
        // exportar el espectro (boton Export...): CSV con lo medido (por frecuencia, como llega) o PNG de la grafica
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        SpectrumView *v = drive::view(w);
        v->resize(760, 300);
        auto *exp = drive::find<QToolButton>(&w, "exportSpectrum");
        // sin nada medido, apagado y que se note: en pantalla estrecha solo queda el icono, y el gris que Qt le saca
        // al icono apenas cambiaba. Apagado, de menos de la mitad de opaco; y el tooltip dice por que
        const auto opacity = [&](QIcon::Mode m) {
            const QImage im = exp->icon().pixmap(QSize(16, 16), m).toImage();
            int top = 0;
            for (int y = 0; y < im.height(); y++)
                for (int x = 0; x < im.width(); x++) top = std::max(top, qAlpha(im.pixel(x, y)));
            return top;
        };
        check(!exp->isEnabled() && opacity(QIcon::Disabled) * 2 < opacity(QIcon::Normal),
              "exportar: sin nada medido, apagado y con el icono apagado");
        check(exp->toolTip().contains(QStringLiteral("Nothing measured yet")),
              "exportar: sin nada medido, el tooltip dice por que esta apagado");
        drive::start(w);
        const SurveyData d = survey(1, {pilot(5800)});
        emit b.surveyUpdated(d);
        check(exp->isEnabled() && !exp->toolTip().contains(QStringLiteral("Nothing measured yet")),
              "exportar: con algo medido, se puede");
        QTemporaryDir dir;
        const QString csv = dir.filePath(QStringLiteral("espectro.csv"));
        drive::exportAs(w, "exportCsv", csv);
        QFile f(csv);
        const QStringList lines =
            f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts)
                                        : QStringList{};
        check(lines.size() == d.bins.size() + 1 && lines.value(0) == QStringLiteral("mhz,mean_db,peak_db,duty"),
              "exportar CSV: una cabecera y una fila por frecuencia medida");
        const auto at5800 = std::find_if(lines.begin(), lines.end(), [](const QString &l) {
            return l.startsWith(QStringLiteral("5800.0"));
        });
        check(at5800 != lines.end() && at5800->section(QLatin1Char(','), 1) == QStringLiteral("25.0,25.0,1.00"),
              "exportar CSV: los dB y la fraccion de rafagas de cada frecuencia");
        const QString png = dir.filePath(QStringLiteral("espectro.png"));
        drive::exportAs(w, "exportPng", png);
        check(QImage(png).size() == v->grab().size(), "exportar PNG: la grafica, como se ve");
        drive::stop(w);
        drive::start(w);  // un analisis nuevo borra lo medido
        check(!exp->isEnabled(), "exportar: al empezar otro analisis, otra vez sin nada medido, apagado");
        drive::stop(w);
    }
    {
        // compartir la medida (Export... > Share measurement...): un aviso y, segun su boton, nada, el fichero donde
        // se elija o el formulario de GitHub medio relleno. Sin nombres de pilotos ni de redes
        QTemporaryDir dir;
        appSettings().setValue("analyzer/shareDir", dir.filePath(QStringLiteral("nueva")));
        heats::Roster roster;  // una manga: el canal fijado lleva el nombre de su piloto
        const QString h1 = heats::addHeat(roster, QStringLiteral("Heat 1"));
        heats::assign(roster, h1, heats::addPilot(roster, QStringLiteral("Ana")), QStringLiteral("R3"), false);
        heats::save(appSettings(), roster);
        UrlCatcher urls;
        QDesktopServices::setUrlHandler(QStringLiteral("file"), &urls, "open");
        QDesktopServices::setUrlHandler(QStringLiteral("https"), &urls, "open");
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::chooseHeat(w, QStringLiteral("Heat 1"));
        drive::start(w);
        SurveyData d = survey(4, {pilot(kR3), digital(kR8, "hdzero")});
        d.floorDb = 21.5;
        d.clippedMHz = {5740};
        emit b.surveyUpdated(d);
        const QDateTime measured = QDateTime::currentDateTime();
        QTest::qWait(1100);  // se guarda mas tarde que se mide: el informe lleva la hora con segundos
        const QDir out(dir.filePath(QStringLiteral("nueva")));
        drive::shareMeasurement(w, "cancelMeasurement");
        check(!out.exists() && urls.opened.isEmpty(), "compartir: cancelar no guarda ni abre nada");
        drive::saveMeasurementAs(w, QString());
        check(out.entryList(QDir::Files).isEmpty(), "compartir: cancelar el dialogo de guardar no guarda nada");
        const QDir chosen(dir.filePath(QStringLiteral("elegida")));
        QDir().mkpath(chosen.path());
        drive::saveMeasurementAs(w, chosen.filePath(QStringLiteral("mi vtx.json")));
        check(chosen.entryList(QDir::Files) == QStringList{QStringLiteral("mi vtx.json")} &&
                  out.entryList(QDir::Files).isEmpty() && urls.opened.isEmpty(),
              "compartir: guardar, donde y con el nombre que se elija, sin abrir nada",
              chosen.entryList(QDir::Files).join(QLatin1Char(' ')));
        QFile f(chosen.filePath(QStringLiteral("mi vtx.json")));
        const QByteArray text = f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        const QJsonObject o = QJsonDocument::fromJson(text).object();
        check(!text.isEmpty() && !text.contains("Ana") && !text.contains("Heat 1"),
              "compartir: sin el nombre del piloto ni el de la manga");
        check(o[QStringLiteral("format")].toString() == QStringLiteral("fpv-pitscope-measurement") &&
                  o[QStringLiteral("format_version")].toInt() == 3 &&
                  o[QStringLiteral("receiver")].toString() == QStringLiteral("RTL8812BU") &&
                  o[QStringLiteral("sweeps")].toInt() == 4 && o[QStringLiteral("floor_db")].toDouble() == 21.5 &&
                  o[QStringLiteral("clipped_mhz")].toArray() == QJsonArray{5740},
              "compartir: con que se midio y como estaba el receptor");
        const QString when = o[QStringLiteral("when")].toString();
        const QDateTime whenAt = QDateTime::fromString(when, Qt::ISODate);
        check(whenAt.isValid() && whenAt <= measured, "compartir: la hora es la de medir, no la de guardar", when);
        check(!o.contains(QStringLiteral("radio")) && !o.contains(QStringLiteral("demo")),
              "compartir: una medida real no dice que es de demostracion");
#ifdef Q_OS_WIN
        const QString platform = QStringLiteral("windows");
#else
        const QString platform = QStringLiteral("linux");
#endif
        check(o[QStringLiteral("platform")].toString() == platform,
              "compartir: con que version de la app (Windows, Linux o web)",
              o[QStringLiteral("platform")].toString());
        const QJsonArray pilots = o[QStringLiteral("pilots")].toArray();
        const QJsonObject r3 = pilots.at(0).toObject(), r8 = pilots.at(1).toObject();
        check(pilots.size() == 2 && r3[QStringLiteral("mhz")].toDouble() == kR3 && r3[QStringLiteral("mine")].toBool() &&
                  r3[QStringLiteral("system")].toString() == QStringLiteral("analog") &&
                  !r8[QStringLiteral("mine")].toBool() &&
                  r8[QStringLiteral("system")].toString() == QStringLiteral("hdzero"),
              "compartir: los pilotos detectados y cuales son mios (un canal fijado)");
        check(o[QStringLiteral("pinned")].toArray().at(0).toObject()[QStringLiteral("channel")].toString() ==
                  QStringLiteral("R3"),
              "compartir: los canales fijados, lo que de verdad hay encendido");
        const QJsonArray bins = o[QStringLiteral("spectrum")].toArray();
        const auto atR3 = std::find_if(bins.begin(), bins.end(), [](const QJsonValue &v) {
            return std::abs(v.toArray().at(0).toDouble() - kR3) < 0.1;
        });
        check(bins.size() == d.bins.size() && atR3 != bins.end() && atR3->toArray().at(1).toDouble() == 25 &&
                  atR3->toArray().at(3).toDouble() == 1,
              "compartir: el espectro entero, sin quitar los mios");
        drive::stop(w);
        // parado, lo medido sigue ahi. Publicar: la carpeta (para arrastrar el fichero) y el formulario, con lo que se
        // sabe seguro: el receptor y los fijados. Lo detectado (R8), no: hay que saber si la app acerto
        urls.opened.clear();
        drive::shareMeasurement(w, "publishMeasurement");
        check(urls.opened.size() == 2 && urls.opened.value(0).isLocalFile() &&
                  urls.opened.value(1).toString().startsWith(QLatin1String(kRepoUrl) + QStringLiteral("/issues/new?")),
              "compartir: publicar abre la carpeta y el formulario de GitHub");
        QTest::qWait(1100);
        drive::shareMeasurement(w, "publishMeasurement");
        const QStringList files = chosen.entryList({QStringLiteral("medicion-*.json")}, QDir::Files);
        check(QDir(urls.opened.value(0).toLocalFile()) == chosen &&
                  files == QStringList{whenAt.toLocalTime().toString(
                               QStringLiteral("'medicion-'yyyyMMdd-HHmmss'.json'"))},
              "compartir: publicar guarda en la ultima carpeta elegida, y dos veces la misma medida no la repite",
              files.join(QLatin1Char(' ')));
        appSettings().setValue("analyzer/shareDir", out.path());
        drive::shareMeasurement(w, "publishMeasurement");
        check(out.entryList(QDir::Files) == files, "compartir: publicar crea la carpeta si no existe");
        const QUrlQuery q(urls.opened.value(1));
        const QString vtx = q.queryItemValue(QStringLiteral("vtx"), QUrl::FullyDecoded);
        check(q.queryItemValue(QStringLiteral("template")) == QStringLiteral("measurement.yml") &&
                  q.queryItemValue(QStringLiteral("adapter")) == QStringLiteral("RTL8812BU") &&
                  vtx == QStringLiteral("(brand and model), analog, R3, (power) mW"),
              "compartir: el formulario, con el receptor y los fijados, sin lo detectado ni nombres", vtx);
        drive::setPinned(w, {});
        appSettings().remove(QLatin1String(heats::kSettingsKey));
        QDesktopServices::unsetUrlHandler(QStringLiteral("https"));

        // el aviso: en un ordenador, una ventana; en un movil, a pantalla completa como las demas, con la letra de la web
        // (16 px) y sus botones enteros y a la vista. En vertical, uno por linea: al lado el texto salia cortado (visto
        // en Android con la v0.22.0)
        const auto openNotice = [&w] {
            drive::find<QAction>(&w, "shareMeasurement")->trigger();
            QApplication::processEvents();
            return drive::find<QDialog>(&w, "shareNotice");
        };
        const auto closeNotice = [](QDialog *notice) {
            drive::find<QPushButton>(notice, "cancelMeasurement")->click();
            QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        };
        const QSize before = w.size();
        w.resize(1100, 760);
        QDialog *notice = openNotice();
        check(!notice->isFullScreen(), "compartir: en un ordenador, el aviso es una ventana");
        closeNotice(notice);
        const QFont font = QApplication::font();
        QFont big = font;
        big.setPixelSize(16);
        QApplication::setFont(big);
        for (const QSize phone : {QSize(412, 760), QSize(760, 360)}) {
            w.resize(phone);
            notice = openNotice();
            const bool full = notice->isFullScreen();
            notice->resize(phone);  // la pantalla de offscreen es otra
            QApplication::processEvents();
            const auto *scroll = drive::find<QScrollArea>(notice, "noticeScroll");
            const bool uncut = scroll->widget()->width() <= scroll->viewport()->width();  // nada a la derecha, fuera
            QList<int> rows;
            bool whole = notice->size() == phone;  // si no cabe, no encoge tanto
            for (const char *name : {"saveMeasurement", "publishMeasurement", "cancelMeasurement"}) {
                const auto *b = drive::find<QPushButton>(notice, name);
                const QRect r(b->mapTo(notice, QPoint()), b->size());
                whole = whole && r.width() >= b->sizeHint().width() && notice->rect().contains(r);
                rows << r.y();
            }
            const bool portrait = phone.width() < phone.height();
            const bool stacked = rows[0] != rows[1] && rows[1] != rows[2] && rows[0] != rows[2];
            const QString seen = QStringLiteral("completa %1, %2 x %3, filas %4 %5 %6").arg(full)
                                     .arg(notice->width()).arg(notice->height()).arg(rows[0]).arg(rows[1]).arg(rows[2]);
            check(full && whole && uncut && stacked == portrait,
                  portrait ? "compartir: en un movil en vertical, a pantalla completa y un boton por linea"
                           : "compartir: en un movil en horizontal, a pantalla completa y los botones en una fila",
                  seen);
            closeNotice(notice);
        }
        QApplication::setFont(font);
        w.resize(before);

        // en modo demostracion el receptor tambien sale como RTL8812BU: el informe tiene que decir que no es real
        struct DemoBackend : FakeBackend {
            QString name() const override { return QStringLiteral("demo"); }
        } sim;
        ChannelAnalyzer wd(&sim);
        open(sim);
        drive::start(wd);
        emit sim.surveyUpdated(survey(1, {}));
        drive::saveMeasurementAs(wd, dir.filePath(QStringLiteral("demo.json")));
        drive::stop(wd);
        QFile fd(dir.filePath(QStringLiteral("demo.json")));
        const QByteArray demo = fd.open(QIODevice::ReadOnly) ? fd.readAll() : QByteArray();
        check(QJsonDocument::fromJson(demo).object()[QStringLiteral("demo")].toBool(),
              "compartir: una medida de demostracion lo dice");
        QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
    }
    {
        // saturacion: el suelo de toda la banda sube (una emisora cerca a mucha potencia, fuera de banda) o un paso
        // recorta (un VTX pegado al adaptador). Se avisa en la tarjeta; el suelo, respecto al mas bajo del analisis
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setCounts(w, 2, 0);
        drive::start(w);
        const auto feed = [&](int sweeps, double floorDb, QVector<double> clipped = {}) {
            SurveyData d = survey(sweeps, {});
            d.floorDb = floorDb;
            d.clippedMHz = clipped;
            emit b.surveyUpdated(d);
            return drive::answer(w);
        };
        const QString rise = QStringLiteral("noise floor has risen");
        check(!feed(0, 31).contains(rise) && !feed(1, 20).contains(rise) && !feed(2, 25).contains(rise),
              "suelo: sin aviso por subir 5 dB (el primer barrido, a medias, no cuenta)");
        const QString up = feed(3, 27);
        std::printf("    %s\n", qPrintable(up));
        check(up.contains(QStringLiteral("The noise floor has risen 7 dB since the start")),
              "suelo: 7 dB sobre el mas bajo del analisis, aviso");
        check(!feed(4, 21).contains(rise), "suelo: al bajar, sin aviso");
        check(!feed(5, 0).contains(rise), "suelo: sin el dato (el ESP32-C5 no lo da), sin aviso");
        feed(6, 27);
        drive::stop(w);
        drive::start(w);
        check(!feed(1, 27).contains(rise), "suelo: un analisis nuevo empieza de cero");
        const QString clip = feed(2, 27, {5740, 5760});
        std::printf("    %s\n", qPrintable(clip));
        check(clip.contains(QStringLiteral("Very strong signal near 5740, 5760 MHz")),
              "recorte: aviso con los MHz de los pasos que recortan");
        check(!feed(3, 27).contains(QStringLiteral("Very strong signal")),
              "recorte: cuando deja de recortar, sin aviso");
    }
    {
        // las etiquetas de MHz bajo la grafica: cada 50 si caben; en una pantalla estrecha (movil), cada 100 o 200
        // para que no se pisen. 40 px por etiqueta ("5950" y su hueco)
        check(SpectrumView::axisStep(2.0, 40) == 50, "eje de MHz: a lo ancho (2 px/MHz), cada 50");
        check(SpectrumView::axisStep(0.8, 40) == 50, "eje de MHz: 0,8 px/MHz (40 px cada 50), aun cada 50");
        check(SpectrumView::axisStep(0.6, 40) == 100, "eje de MHz: movil (0,6 px/MHz), cada 100");
        check(SpectrumView::axisStep(0.3, 40) == 200, "eje de MHz: muy estrecho, cada 200");
        check(SpectrumView::axisStep(0.05, 40) == 200, "eje de MHz: aun mas, cada 200 (no hay paso mayor)");
    }
    {
        // medidor de ancho (src/analyzer_style.h): dos puntos, en MHz enteros, y lo que hay entre ellos
        using Span = std::optional<std::pair<double, double>>;
        SpanMeter m;  // en la grafica, 1 px ~ 0,4 MHz
        check(m.span(5800) == Span{}, "medidor: sin clic no mide nada");
        m.press(5795.3, 100);
        m.release(5795.3, 100);
        check(m.span(5812.6) == Span({5795, 5813}), "medidor: tras el primer clic, de ese punto al raton");
        check(m.span(std::nullopt) == Span({5795, 5795}), "medidor: con el raton fuera, solo el primer punto");
        m.press(5813.4, 145);
        m.release(5813.4, 145);
        check(m.span(5900) == Span({5795, 5813}), "medidor: con el segundo clic el raton ya no cuenta");
        m.press(5850, 200);
        m.release(5850, 200);
        check(m.span(5900) == Span{}, "medidor: un clic mas lo quita");
        m.press(5813, 145);
        m.release(5812, 143);
        check(m.span(5830) == Span({5813, 5830}), "medidor: un clic que se mueve un poco sigue siendo un clic");
        m.press(5830, 190);
        m.release(5830, 190);
        m.press(5813, 145);
        m.release(5795.2, 100);
        check(m.span(std::nullopt) == Span({5795, 5813}),
              "medidor: con una medida, arrastrar hace otra (aunque sea hacia la izquierda)");
        check(spanText(5795, 5813) == QStringList({QStringLiteral("18 MHz"), QStringLiteral("5795–5813 MHz")}),
              "medidor: el ancho y de donde a donde");

        // en la grafica, con el raton
        FakeBackend b;
        ChannelAnalyzer w(&b);
        SpectrumView *v = drive::view(w);
        v->resize(760, 300);
        const drive::Span s = drive::measure(v, 200, 500);
        check(drive::columnDiffers(s.before, s.placing, 350), "medidor en la grafica: tras un clic, hasta el raton");
        check(drive::differsNear(s.before, s.done, 200, 2) && drive::differsNear(s.before, s.done, 500, 2) &&
                  drive::columnDiffers(s.before, s.done, 350),
              "medidor en la grafica: con dos clics queda marcado (al MHz mas cerca) al sacar el raton");
        check(s.cleared == s.before, "medidor en la grafica: otro clic lo quita");
        check(s.dragged == s.done, "medidor en la grafica: arrastrando, lo mismo que con dos clics");
        check(s.outside == s.before, "medidor en la grafica: fuera del eje de frecuencias no mide");
    }
    {
        // la SNR de un piloto medido a principio del barrido cuenta: el seguimiento va al acabar el barrido, cuando
        // su medida ya tiene unos segundos. Medido con el adaptador (2026-12-03): barridos de ~7,7 s, R1 en el
        // segundo paso, "SNR 0 / 0 dB" toda la carrera aunque la radio lo listaba a 53, 47, 21 y 39 dB
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setCounts(w, 1, 0);
        drive::setPinned(w, {QStringLiteral("R1")});
        w.setTimeForTest(0);
        drive::start(w);
        drive::setRace(w, true);
        int sw = 0;
        const auto sweep = [&](double snr) {
            w.setTimeForTest(8.0 * (sw + 1));
            Pilot r1 = pilot(kR1, snr);
            r1.ageS = 6;  // medido 6 s antes de acabar el barrido
            SurveyData d = survey(sw++, {r1});
            d.shots = {shot(kR1, snr)};
            emit b.surveyUpdated(d);
        };
        sweep(30);
        sweep(30);
        sweep(8);
        const QStringList p = drive::pictures(w);
        std::printf("    %s\n", qPrintable(p.join(QStringLiteral("\n    "))));
        check(p.size() == 1 && p[0].startsWith(QStringLiteral("R1 | Weak video: picture | SNR 8 dB")),
              "SNR medida a principio del barrido: su empeoramiento sale, con imagen");
    }
    {
        // un VTX ajeno encima de su canal: la imagen dice cual es (en la prueba con el adaptador, 2026-12-16, salia
        // "otro emitiendo en su canal" con SNR 49 dB y no se podia saber si era el propio VTX visto dos veces)
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setCounts(w, 1, 0);
        drive::setPinned(w, {QStringLiteral("R1")});
        drive::start(w);
        drive::setRace(w, true);
        for (int sw = 0; sw < 2; sw++) {
            SurveyData d = survey(sw, {pilot(kR1, 40), pilot(kR1 + 3, 30)});
            d.shots = {shot(kR1, 40)};
            emit b.surveyUpdated(d);
        }
        const QStringList p = drive::pictures(w);
        std::printf("    %s\n", qPrintable(p.join(QStringLiteral("\n    "))));
        check(p.size() == 1 && p[0].contains(QStringLiteral("someone else on its channel (analog, 5661 MHz)")),
              "imagenes: con otro encima, cual es (tipo y MHz)");
    }
    {
        // prueba visual: con la carrera en marcha se piden imagenes; una por empeoramiento, la del peor momento
        QTemporaryDir out;  // su informe, que se guarda solo al pararla
        appSettings().setValue("history/autosaveDir", out.path());
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setCounts(w, 2, 0);
        drive::setPinned(w, {QStringLiteral("R1"), QStringLiteral("R3")});
        drive::start(w);
        check(b.shots.isEmpty(), "imagenes: sin carrera no se piden");
        drive::setRace(w, true);
        // las de los fijados, cada uno en su canal (R1 5658, R3 5732)
        const auto covers = [&](double mhz) {
            return std::any_of(b.shots.begin(), b.shots.end(),
                               [&](const auto &x) { return mhz >= x.first && mhz <= x.second; });
        };
        check(b.shots.size() == 2 && covers(kR1) && covers(kR3) && !covers(kR6),
              "imagenes: con la carrera en marcha se piden al backend, solo de los fijados");
        int sw = 0;
        // un barrido con R1 bien y R3 con esta SNR; withShot: llega una imagen de cada uno
        const auto sweep = [&](double snr3, bool withShot = true) {
            SurveyData d = survey(sw++, {pilot(kR1), pilot(kR3, snr3)});
            if (withShot) d.shots = {shot(kR1, 25), shot(kR3, snr3)};
            emit b.surveyUpdated(d);
        };
        sweep(45);
        sweep(45);
        check(drive::pictures(w).isEmpty(), "imagenes: con buen video no se guarda ninguna");
        sweep(9);
        QStringList p = drive::pictures(w);
        std::printf("    %s\n", qPrintable(p.join(QStringLiteral("\n    "))));
        check(p.size() == 1 && p[0].startsWith(QStringLiteral("R3 | Weak video: picture | SNR 9 dB")),
              "imagenes: R3 empeora -> su imagen en el Historial");
        sweep(10);
        p = drive::pictures(w);
        check(p.size() == 1 && p[0].contains(QStringLiteral("SNR 9 dB")), "imagenes: una menos mala no la cambia");
        sweep(6, false);
        sweep(6);
        p = drive::pictures(w);
        check(p.size() == 1 && p[0].contains(QStringLiteral("SNR 6 dB")),
              "imagenes: una peor la sustituye, en el mismo evento");
        sweep(45);
        sweep(8);
        p = drive::pictures(w);
        check(p.size() == 2 && p[1].contains(QStringLiteral("SNR 8 dB")),
              "imagenes: se recupera y vuelve a empeorar -> otra imagen");
        drive::setRace(w, false);
        check(b.shots.isEmpty(), "imagenes: parada la carrera ya no se piden");
        // el informe (el que se guarda solo al pararla): cada empeoramiento con su imagen, de que hora a que hora
        const QStringList html = drive::filesIn(out.path(), QStringLiteral("html"));
        QFile f(QDir(out.path()).filePath(html.value(0)));
        const bool read = html.size() == 1 && f.open(QIODevice::ReadOnly);
        const QString rep = read ? QString::fromUtf8(f.readAll()) : QString();
        appSettings().setValue("history/autosaveDir", reports.path());
        check(rep.count(QStringLiteral("data:image/jpeg;base64,")) == 2, "informe: las dos imagenes, dentro");
        {
            // medido con 41 imagenes reales (720 x 484, calidad 85): 126 KB de media; a 640 px y calidad 60, 59 KB
            const int at = rep.indexOf(QStringLiteral("data:image/jpeg;base64,")) + 23;
            const QImage img = QImage::fromData(
                QByteArray::fromBase64(rep.mid(at, rep.indexOf(QLatin1Char('"'), at) - at).toLatin1()), "JPG");
            std::printf("    imagen: %d x %d\n", img.width(), img.height());
            check(img.width() == 640 && img.height() == 427, "informe: la imagen, a 640 px de ancho y su proporcion");
        }
        const QRegularExpression span(QStringLiteral("[0-9]{2}:[0-9]{2}:[0-9]{2} – [0-9]{2}:[0-9]{2}:[0-9]{2}"));
        check(rep.count(span) == 2, "informe: la carrera y el empeoramiento que se recupero, de hora a hora");
        check(rep.contains(QRegularExpression(QStringLiteral("[0-9]{2}:[0-9]{2}:[0-9]{2} – until the end"))),
              "informe: el que no se recupero antes de parar, hasta el final");
        check(rep.count(QStringLiteral("<svg class=\"chart\"")) == 3 &&
                  rep.count(QRegularExpression(QStringLiteral("class=\"weak\"[^>]* y=\"20.0\""))) == 2,
              "informe: la grafica de SNR de todos y la de cada piloto, con sus empeoramientos");
    }
    {
        // el Historial en una ventana aparte (mas sitio para las imagenes), y de vuelta a su pestana
        FakeBackend b;
        ChannelAnalyzer w(&b);
        w.show();
        drive::showHistory(w);
        check(drive::historyWhere(w) == 0, "historial: en su pestana");
        drive::toggleHistoryWindow(w);
        check(drive::historyWhere(w) == 1, "historial: su boton lo abre en una ventana aparte");
        check(drive::find<QLabel>(&w, "historyElsewhere")->isVisibleTo(&w),
              "historial: en la pestana, el aviso de que esta en otra ventana");
        drive::toggleHistoryWindow(w);
        check(drive::historyWhere(w) == 0, "historial: el mismo boton lo devuelve a la pestana");
        drive::toggleHistoryWindow(w);
        drive::find<QWidget>(&w, "history")->window()->close();
        check(drive::historyWhere(w) == 0, "historial: cerrar su ventana lo devuelve a la pestana");
        drive::toggleHistoryWindow(w);
        drive::find<QPushButton>(&w, "historyBack")->click();
        check(drive::historyWhere(w) == 0, "historial: el boton del aviso tambien");
    }
    {
        // Limpiar historial en pleno empeoramiento: su siguiente imagen se guarda (la de antes se ha ido)
        FakeBackend b;
        ChannelAnalyzer w(&b);
        w.show();
        open(b);
        drive::setPinned(w, {QStringLiteral("R1"), QStringLiteral("R3")});
        drive::start(w);
        drive::setRace(w, true);
        int sw = 0;
        const auto sweep = [&](double snr3) {
            SurveyData d = survey(sw++, {pilot(kR1), pilot(kR3, snr3)});
            d.shots = {shot(kR3, snr3)};
            emit b.surveyUpdated(d);
        };
        sweep(6);
        drive::showHistory(w, true);
        check(drive::pictures(w).size() == 1, "limpiar en carrera: antes, la imagen de R3");
        drive::clearHistory(w, true);
        sweep(9);  // sigue degradado, menos que antes
        const QStringList p = drive::pictures(w);
        check(p.size() == 1 && p[0].contains(QStringLiteral("SNR 9 dB")),
              "limpiar en carrera: sigue degradado -> su imagen otra vez, aunque sea menos mala");
    }
    {
        // una imagen peor del mismo empeoramiento: su aviso pasa al final de la cronologia (con su hora nueva)
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {QStringLiteral("R1"), QStringLiteral("R3")});
        drive::start(w);
        drive::setRace(w, true);
        int sw = 0;
        const auto sweep = [&](double snr3) {
            SurveyData d = survey(sw++, {pilot(kR1), pilot(kR3, snr3)});
            d.shots = {shot(kR3, snr3)};
            emit b.surveyUpdated(d);
        };
        for (int k = 0; k < 9; k++) sweep(45);
        sweep(9);   // barrido 9: la imagen
        sweep(9);   // barrido 10 (race::kMinSweeps): los primeros avisos del seguimiento
        sweep(6);   // barrido 11: una peor
        drive::showHistory(w, true);
        const QStringList h = drive::history(w);
        const int pic = int(h.indexOf(QStringLiteral("Weak video: picture")));
        const int ok = int(h.indexOf(QStringLiteral("OK")));
        std::printf("    %s\n", qPrintable(h.join(QStringLiteral(" | "))));
        check(pic >= 0 && ok >= 0 && pic > ok, "imagen peor: su aviso, detras de los que llegaron entre medias");
    }
    {
        // una imagen que llega a medio barrido y no se ha usado no pasa a la carrera nueva (otros fijados)
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {QStringLiteral("R1"), QStringLiteral("R3")});
        drive::start(w);
        drive::setRace(w, true);
        emit b.surveyUpdated(survey(0, {pilot(kR1), pilot(kR3)}));
        SurveyData mid = survey(0, {pilot(kR1), pilot(kR3, 6)});  // el mismo barrido: aun no cuenta
        mid.shots = {shot(kR3, 6)};
        emit b.surveyUpdated(mid);
        emit drive::view(w)->pinToggled(QStringLiteral("R6"), false);  // otros fijados: otra carrera
        emit b.surveyUpdated(survey(1, {pilot(kR1), pilot(kR3, 8), pilot(kR6)}));  // R3 degradado, sin imagen
        drive::showHistory(w, true);
        check(drive::raceOn(w) && drive::pictures(w).isEmpty(),
              "carrera nueva: no se usa una imagen de la anterior que no se llego a usar");
    }
    {
        // imagenes pedidas: cambian con los fijados en plena carrera; HDZero no tiene
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setCounts(w, 1, 1);
        drive::setPinned(w, {QStringLiteral("R1"), QStringLiteral("hdz:R6")});
        drive::start(w);
        drive::setRace(w, true);
        const auto covers = [&](double mhz) {
            return std::any_of(b.shots.begin(), b.shots.end(),
                               [&](const auto &x) { return mhz >= x.first && mhz <= x.second; });
        };
        check(b.shots.size() == 1 && covers(kR1), "imagenes: solo de los analogicos fijados (HDZero no tiene)");
        // como el usuario en la grafica (clic derecho): fijar R3 y quitar R1, sin parar la carrera
        emit drive::view(w)->pinToggled(QStringLiteral("R3"), false);
        emit drive::view(w)->pinToggled(QStringLiteral("R1"), false);
        check(drive::raceOn(w) && b.shots.size() == 1 && covers(kR3) && !covers(kR1),
              "imagenes: cambian los fijados en plena carrera, cambian las pedidas");
    }
    {
        // Copiar como texto: la carrera elegida arriba (como el informe); Limpiar historial: pregunta antes
        FakeBackend b;
        ChannelAnalyzer w(&b);
        w.show();
        open(b);
        drive::setPinned(w, {QStringLiteral("R1"), QStringLiteral("R3")});
        drive::start(w);
        check(!drive::raceChoiceEnabled(w) && drive::raceChoices(w) == QStringList{QStringLiteral("All races")},
              "historial: sin carreras, nada que elegir");
        int sw = 0;
        for (int race = 0; race < 2; race++) {  // dos carreras de 3 barridos
            drive::setRace(w, true);
            for (int k = 0; k < 3; k++) emit b.surveyUpdated(survey(sw++, {pilot(kR1), pilot(kR3)}));
            if (race == 1) {
                // la ultima primero; la terminada, de cuando a cuando; la que sigue, en marcha
                const QStringList c = drive::raceChoices(w);
                for (const QString &l : c) std::printf("    %s\n", qUtf8Printable(l));
                const QRegularExpression now(QStringLiteral("^Race 2 · \\d\\d:\\d\\d, in progress · 2 pilot\\(s\\)$"));
                const QRegularExpression done(QStringLiteral("^Race 1 · \\d\\d:\\d\\d–\\d\\d:\\d\\d · 2 pilot\\(s\\)$"));
                check(drive::raceChoiceEnabled(w) && c.size() == 3 && c[0] == QStringLiteral("All races") &&
                          now.match(c[1]).hasMatch() && done.match(c[2]).hasMatch(),
                      "historial: cada carrera con su numero, de cuando a cuando (o en marcha) y sus pilotos");
            }
            drive::setRace(w, false);
        }
        drive::showHistory(w, true);
        const int all = drive::history(w).size();
        drive::chooseRace(w, 1);
        const int one = drive::history(w).size();
        const QStringList copied = drive::copyHistory(w).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        std::printf("    todas: %d eventos; carrera 1: %d; copiados: %d\n", all, one, int(copied.size()));
        check(one > 0 && one < all && copied.size() == one, "copiar: solo la carrera elegida arriba");
        drive::chooseRace(w, 0);
        check(drive::copyHistory(w).split(QLatin1Char('\n'), Qt::SkipEmptyParts).size() == all,
              "copiar: con todas elegidas, todas");
        check(drive::clearHistory(w, false) && drive::history(w).size() == all,
              "limpiar: pregunta antes; con No no se pierde nada");
        check(drive::clearHistory(w, true) && drive::history(w).isEmpty(), "limpiar: con Si se limpia");
    }
    {
        // autoguardado: al acabar cada carrera, su informe (por defecto) y, si se marca, sus datos (CSV e imagenes)
        QTemporaryDir out;
        appSettings().setValue("history/autosaveDir", out.path());
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {QStringLiteral("R1"), QStringLiteral("R3")});
        drive::start(w);
        int sw = 0;
        const auto race = [&] {
            drive::setRace(w, true);
            for (int k = 0; k < 3; k++) {
                SurveyData d = survey(sw++, {pilot(kR1), pilot(kR3, k == 1 ? 6 : 45)});
                d.shots = {shot(kR3, k == 1 ? 6 : 45)};
                emit b.surveyUpdated(d);
            }
            drive::setRace(w, false);
        };
        check(drive::autosaveOption(w, "autosaveReport")->isChecked() &&
                  !drive::autosaveOption(w, "autosaveCsv")->isChecked(),
              "autoguardado: por defecto, el informe si y los datos no");
        race();
        QStringList html = drive::filesIn(out.path(), QStringLiteral("html"));
        check(html.size() == 1 && drive::filesIn(out.path(), QStringLiteral("csv")).isEmpty(),
              "autoguardado: al parar la carrera, su informe (sin datos)");
        QFile f(QDir(out.path()).filePath(html.value(0)));
        check(f.open(QIODevice::ReadOnly) && f.readAll().contains("data:image/jpeg;base64,"),
              "autoguardado: el informe, con la imagen del video flojo");
        drive::autosaveOption(w, "autosaveCsv")->trigger();
        race();
        html = drive::filesIn(out.path(), QStringLiteral("html"));
        const QStringList csv = drive::filesIn(out.path(), QStringLiteral("csv"));
        std::printf("    %s\n", qPrintable((html + csv).join(QStringLiteral(", "))));
        check(html.size() == 2 && csv.size() == 1, "autoguardado: marcados los datos, la carrera 2 con informe y CSV");
        {
            // su video flojo (R3 empeora en el segundo barrido y se recupera en el tercero): desde cuando y cuanto
            QFile c(QDir(out.path()).filePath(csv.value(0)));
            // como texto: en Windows el CSV lleva \r\n (se escribe con QIODevice::Text) y cada fila acabaria en \r
            const QStringList rows = c.open(QIODevice::ReadOnly | QIODevice::Text)
                                         ? QString::fromUtf8(c.readAll()).split(QLatin1Char('\n'))
                                         : QStringList();
            const QString shotRow = rows.filter(QStringLiteral("Weak video: picture")).value(0);
            std::printf("    %s\n", qUtf8Printable(shotRow));
            check(shotRow.contains(QRegularExpression(QStringLiteral(",[0-9]{2}:[0-9]{2}:[0-9]{2},[0-9]+$"))),
                  "autoguardado: en el CSV, el video flojo con desde cuando y cuantos segundos");
            const QStringList text = drive::copyHistory(w).split(QLatin1Char('\n'));
            const QString shotLine = text.filter(QStringLiteral("Weak video: picture")).value(0);
            const QString other = text.filter(QStringLiteral("Race started")).value(0);
            std::printf("    %s\n", qUtf8Printable(shotLine));
            check(shotLine.contains(QRegularExpression(
                      QStringLiteral(" \\[[0-9]{2}:[0-9]{2}:[0-9]{2} – [0-9]{2}:[0-9]{2}:[0-9]{2}, [0-9]+ s\\]$"))) &&
                      !other.isEmpty() && !other.endsWith(QLatin1Char(']')),
                  "autoguardado: en el texto, el video flojo de cuando a cuando (los demas eventos, sin eso)");
        }
        {
            // con informe y datos a la vez, el informe enlaza las imagenes de la carpeta de los datos (no las repite)
            QString second;
            for (const QString &n : html)
                if (n.endsWith(QStringLiteral("-2.html"))) second = n;
            QFile h(QDir(out.path()).filePath(second));
            const QString rep = h.open(QIODevice::ReadOnly) ? QString::fromUtf8(h.readAll()) : QString();
            const QRegularExpressionMatch m =
                QRegularExpression(QStringLiteral("<img class=\"zoom\" src=\"([^\"]+)\"")).match(rep);
            std::printf("    %s -> %s\n", qUtf8Printable(second), qUtf8Printable(m.captured(1)));
            check(!rep.contains(QStringLiteral("data:image/jpeg")) && m.hasMatch() &&
                      QFile::exists(QDir(out.path()).filePath(m.captured(1))),
                  "autoguardado: con los datos, el informe enlaza su imagen de la carpeta, que existe");
            QFile h1(QDir(out.path()).filePath(html.value(0) == second ? html.value(1) : html.value(0)));
            check(h1.open(QIODevice::ReadOnly) && h1.readAll().contains("data:image/jpeg;base64,"),
                  "autoguardado: solo el informe (la carrera 1), con la imagen dentro");
        }
        check(!QDir(out.path()).entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty(),
              "autoguardado: las imagenes del CSV, en su carpeta");
        check(appSettings().value("history/autosaveCsv").toBool(), "autoguardado: lo marcado se recuerda");
        drive::autosaveOption(w, "autosaveReport")->trigger();
        drive::autosaveOption(w, "autosaveCsv")->trigger();
        race();
        check(drive::filesIn(out.path(), QStringLiteral("html")).size() == 2, "autoguardado: sin nada marcado, nada");
        drive::autosaveOption(w, "autosaveReport")->trigger();
        drive::setRace(w, true);  // medido: carreras de 0 a 22 s sin nadie en el aire, guardadas como "sin problemas"
        drive::setRace(w, false);
        drive::setRace(w, true);
        for (int k = 0; k < 5; k++) emit b.surveyUpdated(survey(sw++, {}));
        drive::setRace(w, false);
        check(drive::filesIn(out.path(), QStringLiteral("html")).size() == 2,
              "autoguardado: una carrera sin barridos o sin nadie visto no se guarda");
        appSettings().remove("history");
        appSettings().setValue("history/autosaveDir", reports.path());
    }
    {
        // los informes ya guardados se abren desde la app: el boton de al lado de "Report..." los lista, y "Report..."
        // avisa si la carrera ya tiene el suyo (guardado solo al acabar) y ofrece abrirlo
        QTemporaryDir out, mine;
        appSettings().setValue("history/autosaveDir", out.path());
        UrlCatcher urls;
        QDesktopServices::setUrlHandler(QStringLiteral("file"), &urls, "open");
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {QStringLiteral("R1"), QStringLiteral("R3")});
        drive::start(w);
        int sw = 0;
        const auto race = [&] {
            drive::setRace(w, true);
            for (int k = 0; k < 3; k++) emit b.surveyUpdated(survey(sw++, {pilot(kR1), pilot(kR3)}));
            drive::setRace(w, false);
        };
        check(drive::savedReports(w).isEmpty(), "informes guardados: sin ninguno, la lista vacia");
        race();
        const QString autoFn = QDir(out.path()).filePath(drive::filesIn(out.path(), QStringLiteral("html")).value(0));
        const QList<QAction *> listed = drive::savedReports(w);
        check(listed.size() == 1 && listed[0]->text().contains(QFileInfo(autoFn).fileName()),
              "informes guardados: el autoguardado, en la lista", listed.value(0) ? listed[0]->text() : QString());
        if (!listed.isEmpty()) listed[0]->trigger();
        check(urls.opened == QList<QUrl>{QUrl::fromLocalFile(autoFn)}, "informes guardados: elegirlo lo abre");
        urls.opened.clear();
        check(drive::generateReport(w, QMessageBox::Open) && urls.opened == QList<QUrl>{QUrl::fromLocalFile(autoFn)},
              "Report...: la carrera ya tiene informe; pregunta y lo abre");
        urls.opened.clear();
        check(drive::generateReport(w, QMessageBox::Cancel) && urls.opened.isEmpty(),
              "Report...: cancelar no abre nada");
        const QString mineFn = QDir(mine.path()).filePath(QStringLiteral("mi-informe.html"));
        check(drive::generateReport(w, QMessageBox::Save, mineFn) && QFile::exists(mineFn) &&
                  urls.opened == QList<QUrl>{QUrl::fromLocalFile(mineFn)},
              "Report...: o genera otro, y lo abre");
        urls.opened.clear();
        const QList<QAction *> two = drive::savedReports(w);
        check(two.size() == 2 && two[0]->text().contains(QStringLiteral("mi-informe.html")),
              "informes guardados: el guardado a mano tambien, el primero (el mas reciente)");
        drive::autosaveOption(w, "autosaveReport")->trigger();  // la siguiente, sin autoguardado
        race();
        check(!drive::generateReport(w, QMessageBox::Open) && urls.opened.isEmpty(),
              "Report...: con las dos carreras elegidas no hay informe guardado: no pregunta");
        drive::chooseRace(w, 1);
        check(drive::generateReport(w, QMessageBox::Open) && urls.opened == QList<QUrl>{QUrl::fromLocalFile(autoFn)},
              "Report...: elegida la carrera 1, si");
        urls.opened.clear();
        drive::openOtherReport(w, mineFn);
        check(urls.opened == QList<QUrl>{QUrl::fromLocalFile(mineFn)}, "informes guardados: abrir otro cualquiera");
        // el mismo informe, en PDF: a mano (y se abre) o solo al acabar cada carrera, si se marca
        urls.opened.clear();
        const QString pdfFn = QDir(mine.path()).filePath(QStringLiteral("mi-informe.pdf"));
        const auto isPdf = [](const QString &fn) {
            QFile f(fn);
            return f.open(QIODevice::ReadOnly) && f.readAll().startsWith("%PDF-");
        };
        // un solo boton: el formato se elige en el (en Android, un boton PDF aparte salia pequeno y suelto, 2026-12-24)
        check(!w.findChild<QAbstractButton *>(QStringLiteral("historyPdf")), "Report...: sin boton PDF aparte");
        drive::savePdf(w, QString());
        check(urls.opened.isEmpty(), "PDF: cancelar no guarda ni abre nada");
        drive::savePdf(w, pdfFn);
        check(isPdf(pdfFn) && urls.opened == QList<QUrl>{QUrl::fromLocalFile(pdfFn)}, "PDF: lo guarda y lo abre");
        check(drive::savedReports(w).value(0)->text().contains(QStringLiteral("mi-informe.pdf")),
              "informes guardados: el PDF tambien");
        check(!drive::autosaveOption(w, "autosavePdf")->isChecked() &&
                  drive::filesIn(out.path(), QStringLiteral("pdf")).isEmpty(),
              "autoguardado: por defecto, sin PDF");
        drive::autosaveOption(w, "autosavePdf")->trigger();  // solo el PDF: el informe web se quito arriba
        race();
        const QStringList pdfs = drive::filesIn(out.path(), QStringLiteral("pdf"));
        check(pdfs.size() == 1 && isPdf(QDir(out.path()).filePath(pdfs.value(0))) &&
                  drive::filesIn(out.path(), QStringLiteral("html")).size() == 1,
              "autoguardado: marcado, su PDF (y nada mas)", pdfs.join(QStringLiteral(", ")));
        QDesktopServices::unsetUrlHandler(QStringLiteral("file"));
        appSettings().remove("history");
        appSettings().setValue("history/autosaveDir", reports.path());
    }
    {
        // en el texto, un video flojo va por cuando empezo (no por su peor momento: su imagen se cambia por una peor
        // y su evento pasa al final). R3 empeora en el barrido 1 y sigue mal; los avisos del seguimiento llegan desde
        // el 10; en el 13, una imagen peor
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {QStringLiteral("R1"), QStringLiteral("R3")});
        drive::start(w);
        drive::setRace(w, true);
        for (int k = 0; k < 15; k++) {
            const double snr3 = k == 0 || k == 14 ? 45 : k == 13 ? 5 : 9;
            SurveyData d = survey(k, {pilot(kR1, 45), pilot(kR3, snr3)});
            if (k == 1 || k == 13) d.shots = {shot(kR3, snr3)};
            emit b.surveyUpdated(d);
        }
        drive::setRace(w, false);
        const QStringList lines = drive::copyHistory(w).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const QString &l : lines) std::printf("    %s\n", qUtf8Printable(l.left(150)));
        check(lines.size() > 3 && lines[0].contains(QStringLiteral("Race started")) &&
                  lines[1].contains(QStringLiteral("R3: Weak video: picture")),
              "texto: el video flojo, por cuando empezo (antes de lo que paso durante el)");
        check(lines.size() > 1 && lines[1].contains(QRegularExpression(
                                      QStringLiteral(" - worst moment [0-9]{2}:[0-9]{2}:[0-9]{2}: SNR 5 dB "))),
              "texto: el video flojo, con su peor momento");
    }
    {
        // los cambios de canal son para la carrera siguiente, no en plena carrera: mover a un piloto en el aire no
        // tiene sentido, y recalcularlo en cada barrido alternaba "-> R6 +3 dB" y "sin canal mejor" (medido: el 5-12,
        // R8 cuatro veces en 3 min). En carrera se dice que el canal tiene un problema; al parar, a donde cambiarlo
        QTemporaryDir out;  // su informe, al parar
        appSettings().setValue("history/autosaveDir", out.path());
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {QStringLiteral("R1"), QStringLiteral("R3")});
        drive::start(w);
        drive::setRace(w, true);
        for (int k = 0; k < 12; k++)
            emit b.surveyUpdated(survey(k, {pilot(kR1), pilot(kR3), pilot(5748, 18)}));  // ajeno, encima de R3
        const auto *table = drive::find<QTreeWidget>(&w, "raceTable");
        const auto *apply = drive::find<QPushButton>(&w, "apply");
        const auto rowOf = [&](const char *ch) -> const QTreeWidgetItem * {
            for (int i = 0; i < table->topLevelItemCount(); i++)
                if (table->topLevelItem(i)->text(0) == QLatin1String(ch)) return table->topLevelItem(i);
            return nullptr;
        };
        const QTreeWidgetItem *r3 = rowOf("R3");
        std::printf("    en carrera: %s | %s\n", r3 ? qUtf8Printable(r3->text(7)) : "-",
                    r3 ? qUtf8Printable(r3->toolTip(7)) : "-");
        check(r3 && r3->text(7) == QStringLiteral("Channel problem") &&
                  r3->toolTip(7).startsWith(QStringLiteral("Someone else is transmitting on top of it.")),
              "en carrera: el canal tiene un problema (y por que), sin a donde moverlo");
        check(apply->isHidden() && drive::history(w).filter(QStringLiteral("→")).isEmpty(),
              "en carrera: ni Aplicar ni recomendaciones de mover en el Historial");
        drive::setRace(w, false);
        r3 = rowOf("R3");
        const QString next = r3 ? r3->text(7) : QString();
        const QString to = next.section(QLatin1Char(' '), 1, 1);  // "→ R8  (5917 MHz, +16 dB)" -> "R8"
        const QString advice = drive::find<QLabel>(&w, "raceAdvice")->text();
        std::printf("    al parar: %s | %s\n", qUtf8Printable(next), qUtf8Printable(advice));
        check(next.startsWith(QStringLiteral("→ ")) && !to.isEmpty() && !apply->isHidden() &&
                  advice.startsWith(QStringLiteral("For the next race: ")),
              "al parar: a donde cambiarlo para la carrera siguiente, con Aplicar");
        {
            // los menus del clic derecho, sin exec(): en la web (Qt wasm de un hilo) paraban la app
            auto *rows = drive::find<QTreeWidget>(&w, "raceTable");
            QMenu *menu = r3 ? drive::contextMenu(rows->viewport(), rows->visualItemRect(r3).center()) : nullptr;
            check(menu && !menu->actions().isEmpty() && menu->actions().first()->text().contains(to),
                  "tabla de carrera, clic derecho: aplicar ese cambio, sin bloquear");
            if (menu) menu->close();
            auto *view = w.findChild<SpectrumView *>();
            view->grab();  // coloca la grafica
            menu = drive::contextMenu(view, view->rect().center());
            check(menu && menu->actions().last()->isEnabled(), "espectro, clic derecho: soltar todos, sin bloquear");
            if (menu) menu->close();
        }
        const QString ev = drive::history(w).filter(QStringLiteral("For the next race")).value(0);
        check(ev.contains(QStringLiteral("→ ") + to) &&
                  drive::pilotSummary(w).filter(QStringLiteral("R3:")).value(0).contains(QStringLiteral("1 changes")),
              "al parar: en el Historial, como cambio de canal para la siguiente");
        QFile f(QDir(out.path()).filePath(drive::filesIn(out.path(), QStringLiteral("html")).value(0)));
        const QString rep = f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
        check(rep.contains(QStringLiteral("For the next race: move to %1.").arg(to)),
              "al parar: el informe autoguardado dice a donde cambiarlo para la siguiente");
        drive::apply(w);
        const QString pins =
            drive::answer(w).remove(QRegularExpression(QStringLiteral("<[^>]*>"))).remove(QStringLiteral("&nbsp;"));
        std::printf("    tras aplicar: %s\n", qUtf8Printable(pins.left(120)));
        check(pins.contains(QStringLiteral("Pinned: R1, %1.").arg(to)) && apply->isHidden(),
              "Aplicar, con la carrera parada: fija el canal nuevo para la siguiente");
        appSettings().setValue("history/autosaveDir", reports.path());
    }
    {
        // los decimales, como los del idioma (medido: en espanol el informe decia "interferencia 1,1 dB" arriba y
        // "1.1 dB" en cada evento)
        QLocale::setDefault(QLocale(QLocale::Spanish, QLocale::Spain));
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {QStringLiteral("R1")});
        drive::start(w);
        drive::setRace(w, true);
        for (int k = 0; k < 3; k++) emit b.surveyUpdated(survey(k, {pilot(kR1, 45)}));
        drive::setRace(w, false);
        const QString summary =
            drive::copyHistory(w).split(QLatin1Char('\n')).filter(QStringLiteral("Summary")).value(0);
        std::printf("    %s\n", qUtf8Printable(summary));
        check(summary.contains(QRegularExpression(QStringLiteral("interference [0-9]+,[0-9] dB"))),
              "decimales: en el Historial, los del idioma (coma en espanol)");
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    }
    {
        // en el texto, un corte va por cuando se dejo de ver al piloto (su evento se apunta al volver a verle). R3
        // se ve en el barrido 0, se pierde del 1 al 12 (los avisos del seguimiento llegan desde el 10) y vuelve
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {QStringLiteral("R1"), QStringLiteral("R3")});
        drive::start(w);
        drive::setRace(w, true);
        for (int k = 0; k < 15; k++) {
            QVector<Pilot> ps{pilot(kR1, 45)};
            if (k == 0 || k > 12) ps.push_back(pilot(kR3, 45));
            emit b.surveyUpdated(survey(k, ps));
        }
        drive::setRace(w, false);
        const QStringList lines = drive::copyHistory(w).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        for (const QString &l : lines) std::printf("    %s\n", qUtf8Printable(l.left(150)));
        check(lines.size() > 3 && lines[0].contains(QStringLiteral("Race started")) &&
                  lines[1].contains(QStringLiteral("R3: Not seen for")),
              "texto: el corte, por cuando se dejo de ver (antes de lo que paso durante el)");
        check(lines.size() > 1 && lines[1].contains(QRegularExpression(
                                      QStringLiteral(" - until [0-9]{2}:[0-9]{2}:[0-9]{2}, when it was seen again "))),
              "texto: el corte, hasta cuando");
    }
    {
        // cortes en el Historial: R3 se pierde 3 barridos a media carrera y vuelve; antes de salir no cuenta
        QTemporaryDir out;  // sus datos (CSV), que se guardan solos al parar
        appSettings().setValue("history/autosaveDir", out.path());
        appSettings().setValue("history/autosaveCsv", true);
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {QStringLiteral("R1"), QStringLiteral("R3")});
        drive::start(w);
        drive::setRace(w, true);
        for (int k = 0; k < 10; k++) {
            QVector<Pilot> ps{pilot(kR1, 40)};
            if (k >= 2 && (k < 5 || k > 7)) ps.push_back(pilot(kR3, 40));
            emit b.surveyUpdated(survey(k, ps));
        }
        drive::setRace(w, false);
        drive::showHistory(w);
        const QStringList lost = drive::history(w).filter(QStringLiteral("Not seen for"));
        std::printf("    %s\n", qUtf8Printable(lost.join(QStringLiteral(" / "))));
        check(lost.size() == 1, "cortes: uno en la cronologia del Historial (antes de salir no cuenta)");
        const QStringList s = drive::pilotSummary(w);
        check(!s.isEmpty() && s[0].startsWith(QStringLiteral("R3: 0 serious, 2 warnings")),
              "cortes: cuentan como aviso (R3: el corte y su video flojo)");
        // en sus estadisticas, de cuantos y en porcentaje: se ve del barrido 2 al 9 (8) y falta en 3
        const QString sum3 =
            drive::copyHistory(w).split(QLatin1Char('\n')).filter(QStringLiteral("R3: Summary")).value(0);
        std::printf("    %s\n", qUtf8Printable(sum3));
        check(sum3.contains(QStringLiteral(", 3 of 8 sweeps without it (38 %), ")),
              "cortes: en el Historial, barridos sin verlo de cuantos y en porcentaje");
        const QStringList e = drive::pilotEvents(w);
        check(e.indexOf(QStringLiteral("Warnings (2) [+]")) >= 0 &&
                  !e.filter(QStringLiteral("  Not seen for")).isEmpty(),
              "cortes: en los avisos de su piloto");
        // en el CSV, desde cuando y cuanto, en columnas (para sumarlos u ordenarlos en una hoja de calculo)
        QFile f(QDir(out.path()).filePath(drive::filesIn(out.path(), QStringLiteral("csv")).value(0)));
        // como texto: en Windows el CSV lleva \r\n (se escribe con QIODevice::Text) y cada fila acabaria en \r
        const QStringList csv = f.open(QIODevice::ReadOnly | QIODevice::Text)
                                    ? QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'))
                                    : QStringList();
        const QStringList row = csv.filter(QStringLiteral("Not seen for"));
        std::printf("    %s\n    %s\n", qUtf8Printable(csv.value(0)), qUtf8Printable(row.value(0)));
        check(csv.value(0).endsWith(QStringLiteral(",From,Duration (s)")) && row.size() == 1 &&
                  row[0].contains(QRegularExpression(QStringLiteral(",[0-9]{2}:[0-9]{2}:[0-9]{2},[0-9]+$"))),
              "cortes: en el CSV, desde cuando y cuantos segundos, en sus columnas");
        {
            // en el texto (copiar o exportar a .txt), de cuando a cuando y cuanto, igual que en el CSV
            const QString line = drive::copyHistory(w).split(QLatin1Char('\n')).filter(QStringLiteral("Not seen for"))
                                     .value(0);
            std::printf("    %s\n", qUtf8Printable(line));
            check(line.contains(QRegularExpression(
                      QStringLiteral(" \\[[0-9]{2}:[0-9]{2}:[0-9]{2} – [0-9]{2}:[0-9]{2}:[0-9]{2}, [0-9]+ s\\]$"))),
                  "cortes: en el texto, de cuando a cuando y cuantos segundos");
        }
        check(!csv.filter(QStringLiteral("Race started")).value(0).isEmpty() &&
                  csv.filter(QStringLiteral("Race started")).value(0).endsWith(QStringLiteral(",,")),
              "cortes: las demas filas, con esas columnas vacias");
        appSettings().remove("history");
        appSettings().setValue("history/autosaveDir", reports.path());
    }
    {
        // medido (5-12, 13:52:30): parada al empezar, 0 barridos; el Historial decia que nadie habia tenido problemas
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {QStringLiteral("R1"), QStringLiteral("R3")});
        drive::start(w);
        drive::setRace(w, true);
        drive::setRace(w, false);
        drive::showHistory(w);
        const QString v = drive::find<QLabel>(&w, "historyVerdict")->text();
        std::printf("    %s\n", qUtf8Printable(v));
        check(v == QStringLiteral("No data yet: no sweep in this race."), "sin barridos: el Historial dice sin datos");
        const QStringList e = drive::pilotEvents(w);
        check(!e.isEmpty() && e[0].endsWith(QStringLiteral(": No data yet: no sweep.")),
              "sin barridos: la ficha del piloto dice sin datos, no que no se le vio");
        const QTreeWidgetItem *row = drive::find<QTreeWidget>(&w, "historyPilots")->topLevelItem(0);
        check(row && row->text(1) == QStringLiteral("no data") &&
                  row->toolTip(1) == QStringLiteral("No data yet: no sweep."),
              "sin barridos: en la tabla, su video sin datos");
    }
    {
        // una leyenda por grafica, cerradas al principio (no tapan nada): cada boton, en la linea de encima de su
        // grafica, abre la suya encima de ella, casi opaca (se entreve la grafica), y la cierra; un clic tambien
        FakeBackend b;
        ChannelAnalyzer w(&b);
        w.resize(1000, 700);
        w.show();
        w.grab();
        const auto top = [&w](const QWidget *c) { return c->mapTo(&w, QPoint(0, 0)).y(); };
        const auto rect = [&w](const QWidget *c) { return QRect(c->mapTo(&w, QPoint(0, 0)), c->size()); };
        const auto texts = [](const QWidget *box) {
            QStringList t;
            for (const QLabel *l : box->findChildren<QLabel *>()) t << l->text();
            return t;
        };
        const auto has = [](const QStringList &t, const char *start) {
            return std::any_of(t.begin(), t.end(), [&](const QString &x) { return x.startsWith(start); });
        };
        const QWidget *spectrum = drive::view(w), *waterfall = drive::find<QWidget>(&w, "waterfallBox");
        auto *specBtn = drive::find<QToolButton>(&w, "legendButton");
        auto *fallBtn = drive::find<QToolButton>(&w, "waterfallLegendButton");
        auto *specLegend = drive::find<QWidget>(&w, "legend");
        auto *fallLegend = drive::find<QWidget>(&w, "waterfallLegend");
        check(!specLegend->isVisible() && !fallLegend->isVisible(), "leyendas: cerradas al principio");
        check(specBtn->isVisible() && top(specBtn) < top(spectrum) && fallBtn->isVisible() &&
                  top(spectrum) < top(fallBtn) && top(fallBtn) < top(waterfall),
              "leyendas: cada boton, encima de su grafica");
        // con aspecto de boton (borde siempre, no solo al pasar el raton) y su icono al lado del texto
        for (const QToolButton *lb : {specBtn, fallBtn})
            check(!lb->autoRaise() && !lb->icon().isNull() && lb->toolButtonStyle() == Qt::ToolButtonTextBesideIcon,
                  std::string("leyendas: ") + lb->objectName().toStdString() + ", con borde e icono");
        specBtn->click();
        check(specLegend->isVisible() && specBtn->isChecked() &&
                  rect(specLegend).topLeft() == rect(spectrum).topLeft() && specLegend->width() == spectrum->width(),
              "leyenda del espectro: encima de la grafica de espectro, de su ancho");
        const QStringList spec = texts(specLegend);
        check(has(spec, "Clean") && has(spec, "Average level") && !has(spec, "Waterfall"),
              "leyenda del espectro: el espectro y las marcas de canal, no la cascada");
        check(has(spec, "VTX off its channel"), "leyenda del espectro: la zona de desvio con el termometro");
        const int alpha = specLegend->palette().color(specLegend->backgroundRole()).alpha();
        check(specLegend->autoFillBackground() && alpha > 200 && alpha < 255,
              "leyendas: casi opacas, se entreve la grafica");
        check(w.findChildren<QLabel *>(QStringLiteral("swatchClean")).size() == 1, "leyendas: las marcas, una vez");
        fallBtn->click();
        check(fallLegend->isVisible() && fallBtn->isChecked() &&
                  rect(fallLegend).topLeft() == rect(waterfall).topLeft() && fallLegend->width() == waterfall->width(),
              "leyenda de la cascada: encima de la cascada, de su ancho");
        const QStringList fall = texts(fallLegend);
        check(has(fall, "Strongest moment of each sweep") && has(fall, "A continuous band is a VTX") &&
                  has(fall, "Dashed: the edges of a pinned channel") && !has(fall, "Clean"),
              "leyenda de la cascada: su color, un VTX, un WiFi y los canales fijados");
        specBtn->click();
        check(!specLegend->isVisible() && !specBtn->isChecked() && fallLegend->isVisible(),
              "leyendas: el boton otra vez cierra la suya, no la otra");
        const QPointF at(5, 5);
        QMouseEvent press(QEvent::MouseButtonPress, at, fallLegend->mapToGlobal(at), Qt::LeftButton, Qt::LeftButton,
                          Qt::NoModifier);
        QApplication::sendEvent(fallLegend, &press);
        check(!fallLegend->isVisible() && !fallBtn->isChecked(), "leyendas: un clic en ella la cierra");
    }
    {
        // cascada: una fila por pasada, la mas reciente arriba; al volver a empezar, vacia
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        w.resize(1000, 800);
        w.show();
        drive::start(w);
        const auto pass = [&](int sweeps, quint32 seq, float vtxDb) {  // una pasada entera, un VTX en 5769
            SurveyData d = survey(sweeps, {});
            for (SpectrumPoint &p : d.bins) {
                p.seq = seq;
                p.lastPeakDb = std::abs(p.mhz - 5769) < 6 ? vtxDb : 0.2f;
            }
            emit b.surveyUpdated(d);
        };
        w.setTimeForTest(100);
        pass(0, 1, 0.2f);
        w.setTimeForTest(103);
        pass(1, 2, 25);
        WaterfallView *wf = drive::waterfall(w);
        check(wf && wf->isVisibleTo(&w), "cascada: se ve bajo la grafica");
        if (wf) {
            const QStringList now = wf->cursorText(5769, 0), before = wf->cursorText(5769, 2);  // hace 3 s
            std::printf("    %s / %s\n", qUtf8Printable(now.join(QStringLiteral(" | "))),
                        qUtf8Printable(before.join(QStringLiteral(" | "))));
            check(now.size() == 2 && now[1].startsWith(QStringLiteral("peak 25 dB")) && before.size() == 2 &&
                      before[1].startsWith(QStringLiteral("peak 0 dB")),
                  "cascada: arriba la ultima pasada (el VTX), debajo la anterior (nada)");
            drive::stop(w);
            QApplication::processEvents();
            drive::start(w);
            check(wf->cursorText(5769, 0).size() == 1, "cascada: al volver a empezar, vacia");
        }
    }
    for (const int sweepMs : {3000, 1500}) {
        // cascada: cada pasada se ve, aunque sean muchas para su altura. Un VTX que se enciende y apaga en pasadas
        // alternas: tantas franjas como pasadas encendido (al encoger la imagen, filas de menos de un pixel se perdian)
        WaterfallView wf;
        wf.resize(600, 80);  // lo que mide en la ventana (1000x900)
        wf.setAxis(5700, 5800, {});
        for (int s = 0; s < 30; s++) {
            QVector<SpectrumPoint> bins;
            for (double f = 5700.078; f < 5800; f += 0.15625) {
                SpectrumPoint p{f, 0, 0, 0, quint32(s + 1)};
                p.lastPeakDb = s % 2 == 0 && std::abs(f - 5750) < 6 ? 25.f : 0.f;
                bins << p;
            }
            SurveyData d;
            d.bins = bins;
            d.sweeps = s;
            wf.add(d, s * sweepMs);
        }
        const QImage img = wf.grab().toImage();
        const int left = SpectrumView::plotLeft(QFontMetrics(wf.font()));
        const int x = left + (wf.width() - SpectrumView::kPlotRightMargin - left) / 2;  // 5750 MHz
        const QColor base = wf.palette().color(QPalette::Base);
        int stripes = 0;
        bool hot = false;
        for (int y = 3; y < img.height() - 3; y++) {
            const QColor c = img.pixelColor(x, y);
            const bool h = std::abs(c.red() - base.red()) + std::abs(c.green() - base.green()) > 120;
            stripes += h && !hot;
            hot = h;
        }
        std::printf("    %d franjas del VTX (15 pasadas de %d ms encendido)\n", stripes, sweepMs);
        check(stripes == 15, "cascada: cada pasada se ve, aunque sean mas que pixeles de alto");
    }
    // etiquetas de lo que hay en el aire: la que pisaria a otra baja una linea (medido: "R6/F6/A2/B7" en 5843 y "F7"
    // en 5858 se pintaban una sobre otra)
    {
        // desde x, su ancho; en el orden en que se piden, no en el de x
        const std::vector<int> l = labelLines({{100, 90}, {120, 20}, {300, 40}, {140, 30}, {195, 10}});
        check(l == std::vector<int>({0, 1, 0, 2, 0}),
              "en el aire: la etiqueta que pisaria a otra va en la primera linea libre");
        check(labelLines({}).empty(), "en el aire: sin etiquetas, sin lineas");
    }
    // El Historial guardado (la version web: en localStorage, para no perderlo al recargar la pagina). Sin
    // destructor al recargar: lo que vale es lo que ya se guardo, poco despues de cada cambio
    {
        const QString key = QStringLiteral("test/historySession");
        const auto settle = [] {  // lo que tarda en guardarse: un poco mas que el plazo de RaceHistory
            QElapsedTimer t;
            t.start();
            while (t.elapsed() < 1500) QApplication::processEvents(QEventLoop::AllEvents, 50);
        };
        std::vector<race::ChannelHealth> pilots(2);
        pilots[0].ch = advisor::Candidate{"R1", 5658, false, 0};
        pilots[1].ch = advisor::Candidate{"R3", 5732, false, 0};
        for (auto &p : pilots) p.now_seen = true, p.sweeps = p.seen = 1;
        QStringList before, choices;
        {
            RaceHistory h;
            h.keepIn(key);
            check(drive::history(h).isEmpty(), "historial guardado: sin nada guardado, vacio");
            h.beginRace(pilots, {QStringLiteral("R1"), QStringLiteral("R3")});
            h.addEvent(RaceHistory::Ev::Start, 0, QString(), QStringLiteral("Race started"));
            h.addSweep(1, pilots);
            h.addEvent(RaceHistory::Ev::Warn, 1, QStringLiteral("R3"), QStringLiteral("Weak video"), QString(), 1);
            settle();
            before = drive::history(h);
            choices = drive::raceChoices(h);
        }
        RaceHistory h2;
        // Limpiar lo hace quien tiene el Historial (sabe si hay carrera en marcha): aqui, como ChannelAnalyzer sin ella
        QObject::connect(&h2, &RaceHistory::clearRequested, &h2, [&h2] { h2.clear(false); });
        h2.keepIn(key);
        check(drive::history(h2) == before && before.size() == 2, "historial guardado: al recargar, los mismos eventos",
              drive::history(h2).join(QStringLiteral(", ")));
        const QStringList again = drive::raceChoices(h2);
        check(choices.value(1).contains(QStringLiteral("in progress")) && again.size() == 2 &&
                  again[1].startsWith(QStringLiteral("Race 1 · ")) && !again[1].contains(QStringLiteral("in progress")),
              "historial guardado: la carrera que iba en marcha, acabada", again.join(QStringLiteral(" / ")));
        h2.beginRace(pilots, {QStringLiteral("R1"), QStringLiteral("R3")});
        check(drive::raceChoices(h2).value(1).startsWith(QStringLiteral("Race 2 · ")),
              "historial guardado: la siguiente carrera sigue la numeracion");
        check(drive::clearHistory(h2, true), "historial guardado: Limpiar pregunta");
        settle();
        RaceHistory h3;
        h3.keepIn(key);
        check(drive::history(h3).isEmpty(), "historial guardado: tras Limpiar, nada");
        {
            // en carrera los cambios no paran (un barrido cada uno o dos segundos, y sus eventos): se guarda igual
            RaceHistory busy;
            busy.keepIn(key);
            busy.beginRace(pilots, {QStringLiteral("R1"), QStringLiteral("R3")});
            QElapsedTimer t;
            t.start();
            for (int i = 1; t.elapsed() < 2500; i++) {
                busy.addSweep(i, pilots);
                const qint64 next = t.elapsed() + 200;
                while (t.elapsed() < next) QApplication::processEvents(QEventLoop::AllEvents, 20);
            }
            RaceHistory reload;
            reload.keepIn(key);
            check(drive::raceChoices(reload).size() == 2, "historial guardado: con cambios seguidos, se guarda igual",
                  drive::raceChoices(reload).join(QStringLiteral(" / ")));
        }
        {
            // ventana estrecha: el resumen, a lo ancho, bajo los botones. En su fila se partia en 7 lineas y le quitaba
            // el alto a la tabla (visto el 2026-12-22 con 650 px)
            RaceHistory narrow;
            narrow.beginRace(pilots, {QStringLiteral("R1 · Ana"), QStringLiteral("R3 · Bea")});
            narrow.addSweep(1, pilots);
            narrow.addEvent(RaceHistory::Ev::Problem, 1, QStringLiteral("R3"), QStringLiteral("Weak video"), QString(), 1);
            narrow.resize(650, 400);
            narrow.show();
            QApplication::processEvents();
            const auto *said = drive::find<QLabel>(&narrow, "historyVerdict");
            const auto *report = drive::find<QPushButton>(&narrow, "historyReport");
            check(!said->text().isEmpty() && said->width() > 600 && said->y() >= report->geometry().bottom(),
                  "historial: en una ventana estrecha, el resumen a lo ancho y bajo los botones",
                  QStringLiteral("%1 px, y %2: %3").arg(said->width()).arg(said->y()).arg(said->text()));
        }
        appSettings().setValue(key, QStringLiteral("no es un historial"));
        RaceHistory h4;
        h4.keepIn(key);
        check(drive::history(h4).isEmpty(), "historial guardado: danado, se empieza vacio");
        appSettings().remove(key);
    }
    {
        // mangas guardadas (src/heats.h): elegir una fija sus canales; el nombre de cada piloto va con su canal en la
        // carrera y le sigue al aplicar un cambio de canal. Fijar a mano deja la manga
        heats::Roster roster;
        const QString ana = heats::addPilot(roster, QStringLiteral("Ana")),
                      bea = heats::addPilot(roster, QStringLiteral("Bea"));
        const QString h1 = heats::addHeat(roster, QStringLiteral("Heat 1")),
                      h2 = heats::addHeat(roster, QStringLiteral("Heat 2"));
        heats::assign(roster, h1, ana, QStringLiteral("R1"), false);
        heats::assign(roster, h1, bea, QStringLiteral("R3"), false);
        heats::assign(roster, h2, bea, QStringLiteral("R8"), false);
        heats::save(appSettings(), roster);
        appSettings().remove(QLatin1String(pilotlog::kSettingsKey));
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {});
        auto *heat = drive::find<QComboBox>(&w, "heat");
        check(heat->count() == 3 && heat->itemText(0) == QStringLiteral("Analysis mode") &&
                  heat->itemText(1) == QStringLiteral("Heat 1") && heat->itemText(2) == QStringLiteral("Heat 2"),
              "mangas: sin manga y las guardadas, en su orden");
        drive::chooseHeat(w, QStringLiteral("Heat 1"));
        drive::start(w);
        drive::setRace(w, true);
        for (int k = 0; k < 12; k++)
            emit b.surveyUpdated(survey(k, {pilot(kR1), pilot(kR3), pilot(5748, 18)}));  // ajeno, encima de R3
        check(drive::raceRows(w) == QStringList({QStringLiteral("R1 · Ana"), QStringLiteral("R3 · Bea")}),
              "mangas: Heat 1 fija sus canales, cada uno con el nombre de su piloto", drive::raceRows(w).join(" / "));
        check(drive::find<QLabel>(&w, "raceNotice")->toolTip().contains(QStringLiteral("R1 · Ana, R3 · Bea")),
              "mangas: el aviso de carrera en marcha, con los fijados y sus pilotos");
        drive::setRace(w, false);
        {
            // al acabar, una linea por piloto en su historial (src/pilot_log.h)
            const pilotlog::Log log = pilotlog::load(appSettings());
            const QVector<pilotlog::Entry> b1 = log.of(bea), a1 = log.of(ana);
            check(log.entries.size() == 2 && b1.size() == 1 && a1.size() == 1 &&
                      b1[0].heat == QStringLiteral("Heat 1") && b1[0].channels == QStringList({"R3"}) &&
                      b1[0].serious > 0 && a1[0].serious == 0 && a1[0].seen > 0,
                  "mangas: al parar, cada piloto con su linea en su historial");
        }
        const QString advice = drive::find<QLabel>(&w, "raceAdvice")->text();
        check(advice.contains(QStringLiteral("R3 · Bea")), "mangas: el cambio para la siguiente dice de quien es",
              advice);
        const QString verdict = drive::find<QLabel>(&w, "historyVerdict")->text();
        check(verdict.contains(QStringLiteral("<b>Bea (R3)</b>")) && verdict.contains(QStringLiteral("Ana (R1)")) &&
                  !verdict.contains(QStringLiteral("Pilot ")),
              "mangas: el Historial los llama por su nombre", verdict);
        drive::find<QPushButton>(&w, "apply")->click();
        const QStringList moved = drive::raceRows(w);
        check(moved.size() == 2 && moved[0] == QStringLiteral("R1 · Ana") && moved[1] != QStringLiteral("R3 · Bea") &&
                  moved[1].endsWith(QStringLiteral(" · Bea")) && heat->currentText() == QStringLiteral("Heat 1"),
              "mangas: aplicado el cambio, Bea en su canal nuevo y la manga sigue elegida", moved.join(" / "));
        {
            // el cambio queda en la manga guardada: al elegirla otra vez (o editarla) Bea sigue en su canal nuevo
            const heats::Roster now = heats::load(appSettings());
            const heats::Heat *saved = heats::heat(now, h1);
            const QString beaNow = moved.value(1).section(QStringLiteral(" · "), 0, 0);
            check(saved && saved->lineup.size() == 2 && saved->lineup[1].pilotId == bea &&
                      saved->lineup[1].channel == beaNow,
                  "mangas: el cambio aplicado queda en la manga guardada", saved ? heats::pinsOf(*saved).join(" / ") : "");
        }
        {
            FakeBackend b2;
            ChannelAnalyzer w2(&b2);
            open(b2);
            drive::start(w2);
            drive::setRace(w2, true);
            emit b2.surveyUpdated(survey(0, {}));
            check(drive::find<QComboBox>(&w2, "heat")->currentText() == QStringLiteral("Heat 1") &&
                      drive::raceRows(w2) == moved,
                  "mangas: al abrir otra vez, la misma manga y los mismos pilotos", drive::raceRows(w2).join(" / "));
            drive::setRace(w2, false);
        }
        drive::setPinned(w, {QStringLiteral("R5")});
        check(heat->currentIndex() == 0, "mangas: fijar a mano deja la manga");
        drive::chooseHeat(w, QStringLiteral("Heat 2"));
        drive::setRace(w, true);
        emit b.surveyUpdated(survey(20, {}));
        check(drive::raceRows(w) == QStringList({QStringLiteral("R8 · Bea")}), "mangas: Heat 2, solo Bea en R8",
              drive::raceRows(w).join(" / "));
        drive::chooseHeat(w, QStringLiteral("Analysis mode"));
        emit b.surveyUpdated(survey(21, {}));
        check(drive::raceRows(w) == QStringList({QStringLiteral("R8")}),
              "mangas: sin manga, los mismos canales sin nombres", drive::raceRows(w).join(" / "));
        drive::setRace(w, false);
        check(pilotlog::load(appSettings()).entries.size() == 2,
              "mangas: carreras sin nadie en el aire o sin nombres no se apuntan");
        drive::setPinned(w, {});
        appSettings().remove(QLatin1String(heats::kSettingsKey));
        appSettings().remove(QLatin1String(pilotlog::kSettingsKey));
    }
    {
        // con una manga, la pestana Canales separa los suyos (con su piloto y sin casilla: los pone ella) de los
        // recomendados, y se cuentan sus pilotos: no pide canales para los que se pusieron a mano sin manga
        heats::Roster r;
        const QString id = heats::addHeat(r, QStringLiteral("Heat <1>"));
        heats::assign(r, id, heats::addPilot(r, QStringLiteral("Ana")), QStringLiteral("R1"), false);
        heats::assign(r, id, heats::addPilot(r, QStringLiteral("Bea")), QStringLiteral("R6"), false);
        heats::save(appSettings(), r);
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {});
        drive::setCounts(w, 1, 1);
        drive::start(w);
        emit b.surveyUpdated(survey(5, {}));
        const QStringList free = drive::adviceRows(w);
        check(free.size() == 2 && free[0].startsWith(QStringLiteral("[ ] ")) && free[1].startsWith(QStringLiteral("[ ] ")),
              "canales: sin manga, los recomendados, con su casilla", free.join(QStringLiteral(" / ")));
        const auto *analog = drive::find<QSpinBox>(&w, "analogCount"), *hdz = drive::find<QSpinBox>(&w, "hdzeroCount");
        drive::chooseHeat(w, QStringLiteral("Heat <1>"));
        const QStringList mine{QStringLiteral("# In the heat (2)"), QStringLiteral("R1 · Ana"), QStringLiteral("R6 · Bea")};
        check(drive::adviceRows(w) == mine && analog->value() == 2 && hdz->value() == 0,
              "canales: con manga, los suyos con su piloto y ninguno mas", drive::adviceRows(w).join(QStringLiteral(" / ")));
        const QString said = drive::answer(w);
        check(said.startsWith(QStringLiteral("Heat &lt;1&gt;: ")) && said.contains(QStringLiteral("Ana")) &&
                  said.contains(QStringLiteral("Bea")),
              "canales: con manga, la respuesta dice quien va en cada canal", said);
        check(drive::raceRows(w) == QStringList({QStringLiteral("R1 · Ana"), QStringLiteral("R6 · Bea")}),
              "carrera: antes de empezar, los pilotos de la manga, a la espera", drive::raceRows(w).join(" / "));
        const auto *air = drive::find<QListWidget>(&w, "onTheAir");
        check(air->count() == 2 && air->item(0)->text() == QStringLiteral("R1 · Ana"),
              "en el aire: con manga, el nombre de cada piloto", air->item(0)->text());
        emit b.surveyUpdated(survey(6, {pilot(kR1)}));
        check(mineShown(w) == QStringList({QStringLiteral("R1 · Ana")}), "en el aire: y al verse, tambien",
              mineShown(w).join(" / "));
        drive::setCounts(w, 3, 0);
        const QStringList more = drive::adviceRows(w);
        check(more.size() == 5 && more.mid(0, 3) == mine && more[3] == QStringLiteral("# Recommended for more pilots") &&
                  more[4].startsWith(QStringLiteral("[ ] ")),
              "canales: con mas pilotos que la manga, los recomendados para ellos, aparte", more.join(" / "));
        check(drive::answer(w).contains(more[4].mid(4)), "canales: y la respuesta los dice", drive::answer(w));
        drive::setCounts(w, 6, 0);  // varios, por debajo y por encima en frecuencia: los de la manga siguen juntos
        const QStringList many = drive::adviceRows(w);
        check(many.size() >= 6 && many.mid(0, 3) == mine && many.filter(QStringLiteral("# ")).size() == 2,
              "canales: los de la manga, juntos y los primeros", many.join(QStringLiteral(" / ")));
        drive::chooseHeat(w, QStringLiteral("Analysis mode"));
        check(analog->value() == 1 && hdz->value() == 1, "canales: sin manga, otra vez los pilotos puestos a mano");
        drive::setPinned(w, {});
        drive::stop(w);
        appSettings().remove(QLatin1String(heats::kSettingsKey));
    }
    {
        // un canal de la manga con problemas: a cual estaria mejor, en la respuesta y en su fila. Se mantiene mientras
        // valga (si no, cambiaba de un barrido a otro) y no sale en carrera ni despues: ahi lo dice ella, con lo medido
        heats::Roster r;
        const QString id = heats::addHeat(r, QStringLiteral("Heat 1"));
        heats::assign(r, id, heats::addPilot(r, QStringLiteral("Ana")), QStringLiteral("R1"), false);
        heats::assign(r, id, heats::addPilot(r, QStringLiteral("Bea")), QStringLiteral("R6"), false);
        heats::save(appSettings(), r);
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::chooseHeat(w, QStringLiteral("Heat 1"));
        drive::start(w);
        const auto better = [&w] {
            return QRegularExpression(QStringLiteral("(R\\d · \\w+) → (\\w+)")).match(drive::answer(w));
        };
        emit b.surveyUpdated(survey(5, {}));
        check(!better().hasMatch(), "mejor canal: con los de la manga limpios, nada que decir", drive::answer(w));
        const Pilot intruder = digital(kR6, "dji", 20);
        emit b.surveyUpdated(survey(6, {intruder}));
        const QString to = better().captured(2);
        check(better().captured(1) == QStringLiteral("R6 · Bea") && !to.isEmpty() && to != QStringLiteral("R6"),
              "mejor canal: el de otro emitiendo encima, a uno libre", drive::answer(w));
        const auto *t = drive::find<QTreeWidget>(&w, "advice");
        check(t->topLevelItem(2)->text(6).contains(QStringLiteral("better on ") + to) &&
                  !t->topLevelItem(1)->text(6).contains(QStringLiteral("better on")),
              "mejor canal: en su fila, y solo en la suya", t->topLevelItem(2)->text(6));
        drive::setCounts(w, 3, 0);
        const QString also = better().captured(2);
        check(!also.isEmpty() && !drive::adviceRows(w).contains(QStringLiteral("[ ] ") + also),
              "mejor canal: no es uno de los recomendados para mas pilotos",
              also + QStringLiteral(": ") + drive::adviceRows(w).join(QStringLiteral(" / ")));
        drive::setCounts(w, 2, 0);
        emit b.surveyUpdated(survey(6, {intruder}));
        const QString now = better().captured(2);
        SurveyData d = survey(7, {intruder});  // el propuesto, algo menos limpio que los demas, pero bueno
        const double at = [&] {
            for (const auto &c : advisor::analog_channels("ABEFR"))
                if (QString::fromStdString(c.name) == now) return c.mhz;
            return 0.0;
        }();
        for (SpectrumPoint &p : d.bins)
            if (std::abs(p.mhz - at) < 8) p.meanDb += 1.f;
        emit b.surveyUpdated(d);
        check(at > 0 && better().captured(2) == now, "mejor canal: se mantiene mientras siga siendo bueno",
              drive::answer(w));
        drive::setRace(w, true);
        for (int k = 8; k < 16; k++) emit b.surveyUpdated(survey(k, {pilot(kR1), intruder}));
        check(!better().hasMatch(), "mejor canal: en carrera no se propone mover a nadie", drive::answer(w));
        drive::setRace(w, false);
        emit b.surveyUpdated(survey(16, {intruder}));
        check(!better().hasMatch(), "mejor canal: tras la carrera, solo el que diga ella", drive::answer(w));
        drive::arm(w, 0);
        check(drive::armed(w) && better().captured(1) == QStringLiteral("R6 · Bea"),
              "mejor canal: esperando para otra carrera, se vuelve a proponer", drive::answer(w));
        drive::raceButton(w)->click();
        check(!drive::armed(w) && !better().hasMatch(), "mejor canal: sin esperar, otra vez lo de la carrera anterior",
              drive::answer(w));
        drive::chooseHeat(w, QStringLiteral("Analysis mode"));
        emit b.surveyUpdated(survey(17, {intruder}));
        check(!better().hasMatch(), "mejor canal: sin manga, no", drive::answer(w));
        drive::setPinned(w, {});
        drive::stop(w);
        appSettings().remove(QLatin1String(heats::kSettingsKey));
    }
    {
        // R1 y R5 fijados y otro emitiendo en R3: 2*R3 - R1 cae en R5, y su fila dice de quien viene
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setCounts(w, 2, 0);
        drive::setPinned(w, {QStringLiteral("R1"), QStringLiteral("R5")});
        drive::start(w);
        const auto note = [&](const QString &ch) {
            const auto *t = drive::find<QTreeWidget>(&w, "advice");
            for (int i = 0; i < t->topLevelItemCount(); i++)
                if (t->topLevelItem(i)->text(2) == ch) return t->topLevelItem(i)->text(6);
            return QStringLiteral("no hay fila");
        };
        emit b.surveyUpdated(survey(1, {}));
        check(!note(QStringLiteral("R5")).contains(QStringLiteral("intermodulation")) &&
                  !note(QStringLiteral("R5")).contains(QStringLiteral("not measured")),
              "intermodulacion: R1 y R5 solos, ninguna", note(QStringLiteral("R5")));
        emit b.surveyUpdated(survey(2, {pilot(5732)}));
        check(note(QStringLiteral("R5")).contains(QStringLiteral("intermodulation from R3 and R1 lands here")),
              "intermodulacion: con un ajeno en R3, en la fila de R5", note(QStringLiteral("R5")));
        drive::setPinned(w, {});
        drive::stop(w);
    }
    {
        // R6 y B7 estan a 4 MHz: con B7 elegido otro dia, la nota del canal fijado como R6 dice R6
        chnames::choose(QStringLiteral("B7"));
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {QStringLiteral("R6")});
        drive::start(w);
        emit b.surveyUpdated(survey(5, {pilot(5843.3)}));
        const auto *t = drive::find<QTreeWidget>(&w, "advice");
        QString note;
        for (int i = 0; i < t->topLevelItemCount(); i++)
            if (t->topLevelItem(i)->text(6).contains(QStringLiteral("taken as yours"))) note = t->topLevelItem(i)->text(6);
        check(note.startsWith(QStringLiteral("R6 is on the air here")), "canal fijado: en el aire, con su nombre", note);
        drive::setPinned(w, {});
        drive::stop(w);
        appSettings().remove(QStringLiteral("channelChoices"));
    }
    {
        // la ventana de pilotos y mangas, desde la pagina de la carrera: lo aceptado se guarda y se ve en el selector;
        // cambiar el nombre de un piloto en carrera se ve en su fila; cancelar no cambia nada
        appSettings().remove(QLatin1String(heats::kSettingsKey));
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {});
        const auto click = [](QDialog &d, const char *name) { drive::find<QPushButton>(&d, name)->click(); };
        const auto renamePilot = [](QDialog &d, const QString &name) {
            drive::find<QListWidget>(&d, "pilots")->item(0)->setText(name);
        };
        drive::editHeats(w, [&](QDialog &d) {
            click(d, "addPilot");
            renamePilot(d, QStringLiteral("Eva"));
            click(d, "addHeat");
            click(d, "addToHeat");
        });
        auto *heat = drive::find<QComboBox>(&w, "heat");
        const heats::Roster saved = heats::load(appSettings());
        check(heat->count() == 2 && heat->itemText(1) == QStringLiteral("Heat 1") && saved.pilots.size() == 1 &&
                  saved.pilots[0].name == QStringLiteral("Eva"),
              "ventana de mangas: aceptada, se guarda y sale en el selector");
        drive::chooseHeat(w, QStringLiteral("Heat 1"));
        drive::start(w);
        drive::setRace(w, true);
        emit b.surveyUpdated(survey(0, {pilot(kR1)}));
        check(drive::raceRows(w) == QStringList({QStringLiteral("R1 · Eva")}), "ventana de mangas: Eva en R1",
              drive::raceRows(w).join(" / "));
        drive::editHeats(w, [&](QDialog &d) { renamePilot(d, QStringLiteral("Eva M")); });
        check(drive::raceRows(w) == QStringList({QStringLiteral("R1 · Eva M")}) && drive::raceOn(w),
              "ventana de mangas: otro nombre en carrera, en su fila y sin parar", drive::raceRows(w).join(" / "));
        drive::editHeats(w, [&](QDialog &d) { renamePilot(d, QStringLiteral("X")); }, false);
        check(drive::raceRows(w) == QStringList({QStringLiteral("R1 · Eva M")}) &&
                  heats::load(appSettings()).pilots.value(0).name == QStringLiteral("Eva M"),
              "ventana de mangas: cancelada, nada cambia");
        {
            // en la web (Qt wasm, un solo hilo) no se puede bloquear con exec(): la app se para. Se abre y el clic
            // vuelve con ella abierta; si bloquea, a los 2 s se cierra sola y se apunta
            auto blocked = std::make_shared<bool>(false);
            QTimer::singleShot(2000, &w, [blocked] {
                if (auto *m = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                    *blocked = true;
                    m->reject();
                }
            });
            drive::find<QAbstractButton>(&w, "editHeats")->click();
            auto *open = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            check(!*blocked && open && open->isVisible(),
                  "ventana de mangas: se abre sin bloquear (en la web, sin exec)");
            if (open) open->reject();
        }
        drive::setRace(w, false);
        drive::setPinned(w, {});
        appSettings().remove(QLatin1String(heats::kSettingsKey));
        appSettings().remove(QLatin1String(pilotlog::kSettingsKey));
    }
    {
        // RotorHazard (src/rotorhazard.h), uno falso (test/fake_rotorhazard.h): con su direccion sale en el selector
        // de mangas; elegido, su manga fija los canales con sus pilotos (los nuevos, dados de alta) y la carrera
        // empieza y para con la suya. Se apunta en el historial de cada piloto con el nombre de su manga
        const auto waitFor = [](const std::function<bool()> &ok) {
            for (int i = 0; i < 60 && !ok(); i++) QTest::qWait(50);
            return ok();
        };
        appSettings().remove(QLatin1String(heats::kSettingsKey));
        appSettings().remove(QLatin1String(pilotlog::kSettingsKey));
        FakeRotorHazard rh;
        rh.body = rhState(QStringLiteral("Final"), QStringLiteral("ready"), QStringLiteral("Ana=5658,=5732,Bea=5843"));
        FakeBackend b;
        ChannelAnalyzer w(&b);
        open(b);
        drive::setPinned(w, {});
        auto *heat = drive::find<QComboBox>(&w, "heat");
        auto *link = drive::find<QLabel>(&w, "heatState"), *dot = drive::find<QLabel>(&w, "heatDot");
        // al lado de la manga: la palabra y el color de su circulo, como en la ventana de mangas
        const auto linkIs = [&](const char *word, const QColor &colour) {
            return link->isVisibleTo(&w) && dot->isVisibleTo(&w) && link->text() == QLatin1String(word) &&
                   dot->grab().toImage().pixelColor(dot->width() / 2, dot->height() / 2) == colour;
        };
        {
            // la manga manda en toda la ventana: en la cabecera, se vea la pestana que se vea
            const auto *tabs = drive::find<QTabWidget>(&w, "tabs");
            const auto *start = drive::find<QWidget>(&w, "start");
            w.resize(1000, 900);
            w.grab();
            const auto middle = [&w](const QWidget *c) { return c->mapTo(&w, c->rect().center()).y(); };
            check(!tabs->isAncestorOf(heat) && heat->isVisibleTo(&w) && std::abs(middle(heat) - middle(start)) < 4,
                  "mangas: el selector, en la linea del titulo, fuera de las pestanas");
            check(!link->isVisibleTo(&w) && !dot->isVisibleTo(&w), "RotorHazard: sin elegirlo, sin su estado");
            QStringList heights;
            for (const char *name : {"heat", "editHeats", "clearGraphs", "start"})
                heights << QString::number(drive::find<QWidget>(&w, name)->height());
            check(heights.count(heights[0]) == heights.size(), "cabecera: sus controles, igual de altos",
                  heights.join(QStringLiteral(", ")));
        }
        const auto header = [&w] {  // donde esta cada control
            QList<QRect> l;
            for (const char *name : {"heat", "editHeats", "clearGraphs", "start"}) {
                const auto *c = drive::find<QWidget>(&w, name);
                l << QRect(c->mapTo(&w, QPoint()), c->size());
            }
            return l;
        };
        const QList<QRect> before = header();
        check(heat->findText(QStringLiteral("RotorHazard"), Qt::MatchStartsWith) < 0,
              "RotorHazard: sin su direccion, no sale en el selector");
        drive::editHeats(w, [&](QDialog &d) { drive::find<QLineEdit>(&d, "rotorHazard")->setText(rh.address()); });
        check(heat->findText(QStringLiteral("RotorHazard"), Qt::MatchStartsWith) > 0,
              "RotorHazard: con su direccion, sale en el selector");
        drive::chooseHeat(w, heat->itemText(heat->findText(QStringLiteral("RotorHazard"), Qt::MatchStartsWith)));
        check(waitFor([&] { return heat->currentText() == QStringLiteral("RotorHazard · Final"); }),
              "RotorHazard: elegido, sigue su manga", heat->currentText());
        check(linkIs("Connected", goodColour()), "RotorHazard: conectado, al lado de la manga", link->text());
        w.grab();
        check(header() == before && link->geometry().right() < heat->geometry().left(),
              "RotorHazard: su estado, al salir, no mueve los controles de la cabecera");
        const heats::Roster added = heats::load(appSettings());
        check(added.pilots.size() == 2 && added.pilots[0].name == QStringLiteral("Ana") &&
                  added.pilots[1].name == QStringLiteral("Bea"),
              "RotorHazard: sus pilotos, dados de alta");
        drive::start(w);
        rh.body = rhState(QStringLiteral("Final"), QStringLiteral("racing"), QStringLiteral("Ana=5658,=5732,Bea=5843"));
        check(waitFor([&] { return drive::raceOn(w); }), "RotorHazard: su carrera empieza, la de aqui tambien");
        for (int k = 0; k < 4; k++) emit b.surveyUpdated(survey(k, {pilot(kR1), pilot(5843)}));
        check(drive::raceRows(w) == QStringList({QStringLiteral("R1 · Ana"), QStringLiteral("R6 · Bea")}),
              "RotorHazard: sus canales fijados, cada uno con su piloto", drive::raceRows(w).join(" / "));
        // sus vueltas: al informe de cada uno, tambien las que se corrigen o llegan con la carrera ya parada
        QTemporaryDir out;
        const auto timer = [&](const char *status, const QList<QByteArray> &laps) {
            rh.body = rhState(QStringLiteral("Final"), QLatin1String(status), QStringLiteral("Ana=5658,=5732,Bea=5843"),
                              40000, laps);
            const int asked = rh.requests;
            waitFor([&] { return rh.requests >= asked + 2; });  // la segunda: la primera ya se ha atendido
        };
        const auto report = [&] {
            const QString fn = out.filePath(QStringLiteral("vueltas.html"));
            QFile::remove(fn);
            drive::generateReport(w, QMessageBox::Save, fn);
            QFile f(fn);
            return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
        };
        const QByteArray first = R"({"number": 1, "at_ms": 21000, "time_ms": 21000})";
        const QByteArray second = R"({"number": 2, "at_ms": 39500, "time_ms": 18500})";
        timer("racing", {"[" + first + "]", "[]", "[]"});
        check(report().contains(QStringLiteral("21.00 s")), "RotorHazard: una vuelta, en el informe");
        timer("done", {"[" + first + "," + second + "]", "[]", R"([{"number": 1, "at_ms": 25250, "time_ms": 25250}])"});
        check(waitFor([&] { return !drive::raceOn(w); }), "RotorHazard: su carrera acaba, la de aqui tambien");
        const QString both = report();
        const qsizetype ana = both.indexOf(QStringLiteral("18.50 s")), bea = both.indexOf(QStringLiteral("25.25 s"));
        const auto titleOf = [&](qsizetype at) {  // en el apartado de quien
            const qsizetype i = both.lastIndexOf(QStringLiteral("<details open><summary>"), at);
            const qsizetype j = both.lastIndexOf(QStringLiteral("<details><summary>"), at);
            return both.mid(std::max(i, j), 60);
        };
        check(ana > 0 && bea > 0 && titleOf(ana).contains(QStringLiteral("Ana")) &&
                  titleOf(bea).contains(QStringLiteral("Bea")),
              "RotorHazard: la ultima vuelta llega con el final; cada uno, las suyas");
        timer("done", {"[" + second + "]", "[]", "[]"});
        const QString fixed = report();
        check(!fixed.contains(QStringLiteral("21.00 s")) && fixed.contains(QStringLiteral("18.50 s")) &&
                  !fixed.contains(QStringLiteral("25.25 s")),
              "RotorHazard: una vuelta borrada despues, fuera");
        rh.body = rhState(QStringLiteral("Final"), QStringLiteral("ready"), QStringLiteral("Ana=5658,=5732,Bea=5843"));
        const int saved = rh.requests;
        waitFor([&] { return rh.requests >= saved + 2; });
        check(report().contains(QStringLiteral("18.50 s")), "RotorHazard: guardada alli, aqui se quedan sus vueltas");
        const pilotlog::Log log = pilotlog::load(appSettings());
        check(log.entries.size() == 2 && log.entries[0].heat == QStringLiteral("Final"),
              "RotorHazard: cada piloto a su historial, con su manga");
        rh.body = rhState(QStringLiteral("Heat 2"), QStringLiteral("ready"), QStringLiteral("Carlos=5732"));
        check(waitFor([&] { return heat->currentText() == QStringLiteral("RotorHazard · Heat 2"); }),
              "RotorHazard: otra manga, sus canales", heat->currentText());
        drive::setRace(w, true);
        emit b.surveyUpdated(survey(10, {}));
        check(drive::raceRows(w) == QStringList({QStringLiteral("R3 · Carlos")}), "RotorHazard: Carlos en R3",
              drive::raceRows(w).join(" / "));
        drive::setRace(w, false);
        rh.body = rhState(QString(), QStringLiteral("ready"), QStringLiteral("=5658,=5843"));
        check(waitFor([&] { return heat->currentText() == QStringLiteral("RotorHazard · practice"); }),
              "RotorHazard: en practica", heat->currentText());
        drive::setRace(w, true);
        emit b.surveyUpdated(survey(11, {}));
        check(drive::raceRows(w) == QStringList({QStringLiteral("R1"), QStringLiteral("R6")}),
              "RotorHazard: en practica, las frecuencias de sus nodos", drive::raceRows(w).join(" / "));
        drive::setRace(w, false);
        rh.body = R"({"format": 2})";
        check(waitFor([&] { return linkIs("Different version", badColour()); }),
              "RotorHazard: otra version del formato, se dice", link->text());
        rh.body = "<html>Not found</html>";
        check(waitFor([&] { return linkIs("No plugin", badColour()); }),
              "RotorHazard: sin el plugin, se dice", link->text());
        rh.close();
        check(waitFor([&] { return linkIs("No answer", badColour()); }),
              "RotorHazard: apagado, se dice", link->text());
        check(heat->currentText() == QStringLiteral("RotorHazard"), "RotorHazard: y el selector, sin la manga de antes",
              heat->currentText());
        FakeRotorHazard rh2;  // otra vez en marcha (en otro puerto: el de antes puede tardar en quedar libre)
        rh2.body = rhState(QStringLiteral("Final"), QStringLiteral("ready"), QStringLiteral("Ana=5658"));
        appSettings().setValue(QStringLiteral("rotorhazard/address"), rh2.address());
        {
            FakeBackend b2;
            ChannelAnalyzer w2(&b2);
            auto *heat2 = drive::find<QComboBox>(&w2, "heat");
            check(waitFor([&] { return heat2->currentText() == QStringLiteral("RotorHazard · Final"); }),
                  "RotorHazard: al abrir otra vez, lo sigue", heat2->currentText());
        }
        drive::chooseHeat(w, QStringLiteral("Analysis mode"));
        check(!link->isVisibleTo(&w) && !dot->isVisibleTo(&w), "RotorHazard: con otra manga, ya sin su estado");
        QTest::qWait(200);
        drive::editHeats(w, [&](QDialog &d) { drive::find<QLineEdit>(&d, "rotorHazard")->setText(rh2.address()); });
        const int asked = rh2.requests;
        QTest::qWait(1200);
        check(rh2.requests == asked, "RotorHazard: con otra manga, deja de preguntarle");
        drive::setPinned(w, {});
        appSettings().remove(QLatin1String(heats::kSettingsKey));
        appSettings().remove(QLatin1String(pilotlog::kSettingsKey));
        appSettings().remove(QStringLiteral("rotorhazard/address"));
    }
    std::printf("\n%s\n", failures ? "HAY FALLOS" : "todo bien");
    return failures ? 1 : 0;
}

#include "analyzer_logic_test.moc"
