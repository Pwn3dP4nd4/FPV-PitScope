// Ventana principal (src/main_window.cpp) y su barra lateral (src/nav_bar.h), sin adaptador ni pantalla: cambiar de
// seccion, que el analisis siga al cambiar, parar desde Video y los atajos.
//   main_window_test        sale con 1 si algun caso falla (sin pantalla: offscreen)
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFont>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMimeData>
#include <QRegularExpression>
#include <QMessageBox>
#include <QProgressBar>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QStatusBar>
#include <QStandardItemModel>
#include <QScroller>
#include <QTabBar>
#include <QTabWidget>
#include <QTest>
#include <QTextBrowser>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "analyzer_driver.h"
#include "channel_picker.h"  // ChannelPicker::kMime: lo que lleva un canal al arrastrarlo
#include "app_settings.h"
#include "elrs_analyzer.h"
#include "main_window.h"
#include "pilot_delegate.h"
#include "scan_channels_dialog.h"
#include "stub_backend.h"
#include "update_progress.h"
#include "video_widget.h"

namespace {
int failures = 0;

void check(bool ok, const std::string &what) {
    std::printf("%-66s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

// backend sin radio que apunta lo que le piden; como el de verdad, contesta a cada stopSurvey() en cola
class FakeBackend : public Backend {
public:
    QString name() const override { return QStringLiteral("demo"); }
    void openDevice() override { opens++; }
    void closeDevice() override { closes++; }
    void startScan() override { scans++; }
    void setScanChannels(const QVector<double> &mhz, const QVector<double> &hdzeroMHz) override {
        toScan = mhz;
        toScanHdz = hdzeroMHz;
    }
    void watch(double mhz) override { watched << mhz; }
    void watchHdzero(double mhz) override { watchedHdz << mhz; }
    void stop() override { videoStops++; }
    void setVideoDetail(VideoDetail d) override { detail = d; }
    void setColorVideo(bool on) override { color = on ? 1 : 0; }
    void startSurvey(double, double) override {
        memoryAtStart = memory;
        surveys++;
    }
    void stopSurvey() override {
        stops++;
        QMetaObject::invokeMethod(this, [this] { emit surveyStopped(); }, Qt::QueuedConnection);
    }
    void setSurveyMemory(double seconds) override { memory = seconds; }
    void connectAdapter() {
        RadioStatus s;
        s.open = true;
        s.mode = RadioMode::Idle;
        s.fullDetail = fullDetail;
        emit opened(true, QString());
        emit statusChanged(s);
    }
    QVector<double> watched, watchedHdz, toScan, toScanHdz;
    int scans = 0;
    int videoStops = 0;
    std::optional<VideoDetail> detail;  // lo ultimo de setVideoDetail
    bool fullDetail = false;            // una placa con el ESP32-P4
    int color = -1;  // lo ultimo de setColorVideo (-1: nada)
    bool asked = false;  // setUserAsked
    void setUserAsked(bool on) override { asked = on; }
    int opens = 0, closes = 0, stops = 0, surveys = 0;
    double memory = 0, memoryAtStart = 0;
    qint64 atMs = 0;
    // viendo un canal durante s segundos, con el VTX off MHz por encima (sin valor: sin imagen enganchada)
    void watching(double mhz, double s, std::optional<double> off) {
        for (int k = 0; k <= int(s * 4); k++) {
            RadioStatus st;
            st.open = true;
            st.mode = RadioMode::Watch;
            st.watchMHz = mhz;
            st.locked = off.has_value();
            st.offMHz = off;
            st.atMs = atMs += 250;
            emit statusChanged(st);
        }
    }
};


// Si f abre un dialogo modal con exec() (bloquea hasta cerrarlo): un temporizador lo encuentra abierto dentro de f y
// lo cierra. Con open(), f vuelve antes y el temporizador cierra el dialogo despues: ya fuera de blocks, asi que lo que
// apunta no puede estar en su pila (ASan: stack-use-after-return)
bool blocks(const std::function<void()> &f) {
    struct State {
        bool blocked = false, inside = true;
    };
    const auto s = std::make_shared<State>();
    QTimer::singleShot(0, [s] {
        if (QWidget *m = QApplication::activeModalWidget()) {
            s->blocked = s->inside;
            m->close();
        }
    });
    f();
    s->inside = false;
    return s->blocked;
}

void go(MainWindow &w, const char *section) { drive::find<QToolButton>(&w, section)->click(); }
bool enabled(const MainWindow &w, Qt::Key k) {
    for (const QAction *a : w.actions())
        if (a->shortcuts().contains(QKeySequence(k))) return a->isEnabled();
    std::fprintf(stderr, "main_window_test: no hay atajo\n");
    std::abort();
}
// Ver > Colores para daltonicos: los colores de estado (limpio / algo / ocupado) cambian al momento en las leyendas de
// los dos analizadores, las marcas que no estan limpias cambian tambien de forma, y la opcion se recuerda
void colourBlindOption() {
    FakeBackend b;
    // la muestra de la leyenda de una marca: su color en el centro y cuantos pixeles pinta
    const auto swatch = [](const QWidget *page, const char *name) {
        return drive::find<QLabel>(page, name)->pixmap().toImage();
    };
    const auto painted = [](const QImage &img) {
        int n = 0;
        for (int y = 0; y < img.height(); y++)
            for (int x = 0; x < img.width(); x++) n += img.pixelColor(x, y).alpha() > 0;
        return n;
    };
    const auto centre = [](const QImage &img) { return img.pixelColor(img.width() / 2, img.height() / 2).rgb(); };
    {
        MainWindow w(&b);
        const auto *ch = w.findChild<ChannelAnalyzer *>();
        const auto *elrs = w.findChild<ElrsAnalyzer *>();
        auto *act = w.findChild<QAction *>(QStringLiteral("colourBlind"));
        check(act && act->isCheckable() && !act->isChecked(), "daltonicos: opcion en Ver, apagada al principio");
        check(centre(swatch(ch, "swatchClean")) == QColor(0x3aa85a).rgb() &&
                  centre(swatch(elrs, "swatchClean")) == QColor(0x3aa85a).rgb(),
              "daltonicos: sin ella, limpio en verde");
        check(painted(swatch(ch, "swatchBusy")) == painted(swatch(ch, "swatchClean")),
              "daltonicos: sin ella, todas las marcas con la misma forma");
        act->trigger();
        check(centre(swatch(ch, "swatchClean")) == QColor(0x1c9cc4).rgb() &&
                  centre(swatch(elrs, "swatchClean")) == QColor(0x1c9cc4).rgb(),
              "daltonicos: con ella, limpio en azul, al momento en los dos analizadores");
        const int clean = painted(swatch(ch, "swatchClean")), some = painted(swatch(ch, "swatchSome")),
                  busy = painted(swatch(ch, "swatchBusy"));
        check(clean != some && some != busy && clean != busy &&
                  painted(swatch(elrs, "swatchBusy")) != painted(swatch(elrs, "swatchClean")),
              "daltonicos: llena, a medias y hueca con aspa: la forma tambien dice como esta el canal");
    }
    {
        MainWindow w(&b);
        auto *act = w.findChild<QAction *>(QStringLiteral("colourBlind"));
        const auto *ch = w.findChild<ChannelAnalyzer *>();
        check(act->isChecked() && centre(swatch(ch, "swatchClean")) == QColor(0x1c9cc4).rgb(),
              "daltonicos: se recuerda al volver a abrir");
        act->trigger();
        check(centre(swatch(ch, "swatchClean")) == QColor(0x3aa85a).rgb(),
              "daltonicos: al quitarla, otra vez el verde");
    }
}

// Atajos de teclado: Ctrl+1/2/3 cambian de seccion, F5 empieza y para el analisis de la seccion a la vista y, en
// Video, Av Pag / Re Pag pasan al piloto siguiente / anterior de la lista (y lo ven)
void keyboard() {
    FakeBackend b;
    MainWindow w(&b);
    w.show();
    w.activateWindow();
    check(QTest::qWaitForWindowActive(&w), "atajos: la ventana, activa");
    b.connectAdapter();
    const auto key = [&w](Qt::Key k, Qt::KeyboardModifiers m = Qt::NoModifier) {
        QWidget *f = QApplication::focusWidget();
        QTest::keyClick(f ? f : &w, k, m);
        QCoreApplication::processEvents();
    };
    auto *channels = w.findChild<ChannelAnalyzer *>();
    auto *elrs = w.findChild<ElrsAnalyzer *>();
    auto *video = w.findChild<VideoWidget *>();
    key(Qt::Key_2, Qt::ControlModifier);
    check(elrs->isVisible() && !channels->isVisible(), "Ctrl+2: ELRS");
    key(Qt::Key_3, Qt::ControlModifier);
    check(video->isVisible() && !elrs->isVisible(), "Ctrl+3: Video");
    key(Qt::Key_1, Qt::ControlModifier);
    check(channels->isVisible() && !video->isVisible(), "Ctrl+1: Canales 5,8");

    key(Qt::Key_F5);
    check(channels->isRunning() && !elrs->isRunning() && b.surveys == 1, "F5 en Canales 5,8: empieza su analisis");
    key(Qt::Key_F5);
    check(!channels->isRunning(), "F5 otra vez: lo para");
    key(Qt::Key_2, Qt::ControlModifier);
    key(Qt::Key_F5);
    check(elrs->isRunning() && !channels->isRunning(), "F5 en ELRS: empieza el de ELRS, no el de 5,8");
    key(Qt::Key_F5);
    check(!elrs->isRunning(), "F5 en ELRS otra vez: lo para");

    key(Qt::Key_3, Qt::ControlModifier);
    const int surveys = b.surveys;
    key(Qt::Key_F5);
    check(b.surveys == surveys && !channels->isRunning() && !elrs->isRunning(), "F5 en Video: nada");
    Pilot p1, p2, p3;
    p1.freqMHz = 5658;
    p2.freqMHz = 5732;
    p3.freqMHz = 5806;
    p1.snrDb = p2.snrDb = p3.snrDb = 20;
    emit b.pilotsChanged({p1, p2, p3});
    auto *list = drive::find<QListWidget>(&w, "pilots");
    const auto at = [list](int row) { return list->item(row)->data(Qt::UserRole).toDouble(); };
    emit list->itemClicked(list->item(0));
    list->setCurrentRow(0);
    key(Qt::Key_PageDown);
    check(list->currentRow() == 1 && b.watched.last() == at(1), "Av Pag en Video: ve el piloto siguiente");
    key(Qt::Key_PageDown);
    key(Qt::Key_PageDown);
    check(list->currentRow() == 0 && b.watched.last() == at(0), "Av Pag tras el ultimo: vuelve al primero");
    key(Qt::Key_PageUp);
    check(list->currentRow() == 2 && b.watched.last() == at(2), "Re Pag: el anterior (del primero, al ultimo)");
    key(Qt::Key_1, Qt::ControlModifier);
    const int watched = int(b.watched.size());
    key(Qt::Key_PageDown);
    check(int(b.watched.size()) == watched, "Av Pag fuera de Video: no cambia de piloto");
}

// Otra copia de la app pide que se muestre esta (src/instance_link.h): la ventana vuelve aunque estuviera minimizada,
// sin salir de pantalla completa, y dice por que ha aparecido
void broughtToFront() {
    FakeBackend b;
    MainWindow w(&b);
    w.show();
    w.showMinimized();
    QCoreApplication::processEvents();
    w.bringToFront();
    QCoreApplication::processEvents();
    check(w.isVisible() && !w.isMinimized(), "abierta otra vez: la ventana vuelve, aunque estuviera minimizada");
    check(w.statusBar()->currentMessage().contains(QStringLiteral("opened again")), "abierta otra vez: dice por que");
    w.toggleFullScreen();
    w.showMinimized();
    QCoreApplication::processEvents();
    w.bringToFront();
    QCoreApplication::processEvents();
    check(!w.isMinimized() && w.isFullScreen(), "abierta otra vez: en pantalla completa, sigue en pantalla completa");
}

// El RTL8812BU y un ESP32-C5 a la vez (el C5 se busca siempre junto al RTL): cada analizador con su radio
// (receivers::startOn), elegible
void rtlAndC5() {
    const auto picker = [](QWidget *w) { return drive::find<QComboBox>(w, "receiver"); };
    // cada analizador, en su seccion: se ve su desplegable de receptor
    const auto pickersShown = [&](MainWindow &w) {
        go(w, "nav:channels");
        const bool shown58 = picker(w.findChild<ChannelAnalyzer *>())->isVisible();
        go(w, "nav:elrs");
        return shown58 && picker(w.findChild<ElrsAnalyzer *>())->isVisible();
    };
    {
        FakeBackend rtl;
        MainWindow w(&rtl);
        w.show();
        go(w, "nav:channels");
        check(!picker(w.findChild<ChannelAnalyzer *>())->isVisible(), "sin C5: no se elige receptor");
    }
    FakeBackend rtl, c5;
    MainWindow w(&rtl, {&c5});
    w.show();
    w.startup(false, 0, false);
    rtl.connectAdapter();
    check(!pickersShown(w), "RTL+C5 sin placa enchufada: no se elige receptor");
    w.statusBar()->showMessage(QStringLiteral("antes"));
    emit c5.opened(false, QString());
    check(w.statusBar()->currentMessage() == QLatin1String("antes"), "sin placa C5 (sin aviso): la barra no cambia");
    c5.connectAdapter();
    auto *channels = w.findChild<ChannelAnalyzer *>();
    auto *elrs = w.findChild<ElrsAnalyzer *>();
    auto *busy = drive::find<QWidget>(&w, "busy");
    check(rtl.opens == 1 && c5.opens == 1, "RTL+C5: al arrancar se conectan los dos");
    check(pickersShown(w), "RTL+C5: cada analizador elige receptor");
    const auto *model = qobject_cast<const QStandardItemModel *>(picker(elrs)->model());
    check(!model->item(picker(elrs)->findText(QStringLiteral("ESP32-C5")))->isEnabled(),
          "RTL+C5: el de 2,4 GHz no puede elegir el C5 (aun)");

    // viendo video con el RTL: el de 5,8 mide con el C5 y el video sigue
    go(w, "nav:video");
    RadioStatus watching;
    watching.open = true;
    watching.mode = RadioMode::Watch;
    watching.watchMHz = 5769;
    emit rtl.statusChanged(watching);
    drive::start(*channels);
    check(channels->isRunning() && c5.surveys == 1 && rtl.surveys == 0, "viendo video: el de 5,8 mide con el C5");
    check(!busy->isVisible() && drive::find<QListWidget>(&w, "pilots")->isEnabled(),
          "con el analisis en el C5, el video sigue (sin aviso, con los pilotos)");
    // el de 2,4 con el RTL a la vez: el de 5,8 sigue en el C5
    drive::start(*elrs);
    check(elrs->isRunning() && channels->isRunning() && rtl.surveys == 1 && c5.surveys == 1,
          "los dos analizadores a la vez: el de 2,4 con el RTL, el de 5,8 sigue en el C5");
    check(busy->isVisible(), "con el RTL midiendo, sin video");
    // la respuesta al Parar del de 2,4 (del RTL) no para al de 5,8
    drive::stop(*elrs);
    QCoreApplication::processEvents();
    check(channels->isRunning() && !busy->isVisible(), "parar el de 2,4 no para al de 5,8 (otra radio)");
    drive::stop(*channels);
    QCoreApplication::processEvents();
    check(c5.stops == 1 && rtl.stops == 1, "cada Parar, a su radio");

    // forzar el RTL: se guarda, y el de 5,8 mide con el aunque pare el video
    picker(channels)->setCurrentIndex(picker(channels)->findText(QStringLiteral("RTL8812BU")));
    check(appSettings().value("analyzer/receiver").toInt() == int(receivers::Prefer::Rtl8812bu),
          "el receptor elegido se guarda");
    drive::start(*channels);
    check(rtl.surveys == 2 && c5.surveys == 1, "forzado al RTL: mide con el RTL");
    drive::stop(*channels);
    QCoreApplication::processEvents();
    // forzado al C5 y se desenchufa: ya no hay entre que elegir, mide con el RTL
    picker(channels)->setCurrentIndex(picker(channels)->findText(QStringLiteral("ESP32-C5")));
    emit c5.statusChanged(RadioStatus{});
    check(!picker(channels)->isVisibleTo(channels) && drive::find<QPushButton>(channels, "start")->isEnabled(),
          "forzado al C5 y desenchufado: sin desplegable, y se puede empezar con el RTL");
    c5.connectAdapter();
    check(picker(channels)->isVisibleTo(channels), "se vuelve a enchufar: se elige otra vez");
    picker(channels)->setCurrentIndex(0);
    // se desenchufa el C5 midiendo: el analisis se acaba (no pasa al RTL a mitad) y se puede volver a empezar
    c5.connectAdapter();
    drive::start(*channels);
    check(c5.surveys == 2, "otra vez con el C5 (el RTL ve video)");
    emit c5.statusChanged(RadioStatus{});
    check(!channels->isRunning() && rtl.surveys == 2 && drive::find<QPushButton>(channels, "start")->isEnabled(),
          "C5 desenchufado midiendo: se para, sin pasar al RTL, y se puede empezar con el");
}

// Elegido el RTL8812BU sin tenerlo conectado, con un C5 que si puede medir: la barra roja (la de "sin adaptador") lo
// dice en la seccion de 5,8 y su boton pone Automatico. Antes, Empezar salia apagado sin decir por que
void chosenReceiverMissing() {
    appSettings().setValue("analyzer/receiver", int(receivers::Prefer::Rtl8812bu));
    FakeBackend rtl, c5;
    MainWindow w(&rtl, {&c5});
    w.show();
    go(w, "nav:channels");
    auto *channels = w.findChild<ChannelAnalyzer *>();
    const auto *start = drive::find<QPushButton>(channels, "start");
    const auto *bar = drive::find<QWidget>(&w, "noAdapter");
    const auto *connectBtn = drive::find<QPushButton>(&w, "alertConnect");
    auto *useAuto = drive::find<QPushButton>(&w, "alertAuto");
    const auto offers = [&] { return bar->isVisible() && useAuto->isVisible() && !connectBtn->isVisible(); };
    check(bar->isVisible() && connectBtn->isVisible() && !useAuto->isVisible(), "sin ninguna radio: conectar");
    w.startup(false, 0, false);
    c5.connectAdapter();
    check(!bar->isVisible(), "el RTL elegido aun se esta abriendo (tarda mas que el C5): sin barra");
    emit rtl.opened(false, QString());
    check(offers() && !start->isEnabled(), "elegido el RTL y solo hay un C5: la barra ofrece Automatico");
    go(w, "nav:video");
    check(!bar->isVisible(), "en Video no: el video sale con el C5");
    go(w, "nav:channels");
    check(offers(), "de vuelta en 5,8: otra vez");
    rtl.connectAdapter();
    check(!bar->isVisible() && start->isEnabled(), "se conecta el RTL elegido: sin barra");
    drive::start(*channels);
    emit rtl.statusChanged(RadioStatus{});
    check(!channels->isRunning() && offers(), "se desconecta midiendo: se para y la barra lo ofrece");
    useAuto->click();
    check(!bar->isVisible() && start->isEnabled() &&
              appSettings().value("analyzer/receiver").toInt() == int(receivers::Prefer::Auto),
          "el boton pone Automatico: se guarda y se puede empezar");
    drive::start(*channels);
    check(channels->isRunning() && c5.surveys == 1, "y mide con el C5");
    drive::stop(*channels);
    QCoreApplication::processEvents();
    appSettings().remove("analyzer/receiver");
}

// El menu del enchufe de la barra: lo que ofrece y, con press, pulsa esa linea
QStringList radiosMenu(MainWindow &w, const char *press = nullptr) {
    drive::find<QToolButton>(&w, "nav:radios")->click();
    auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
    QStringList lines;
    if (!menu) return lines;
    QAction *wanted = nullptr;
    for (QAction *a : menu->actions()) {
        lines << (a->isEnabled() ? a->text() : QStringLiteral("(%1)").arg(a->text()));
        if (press && a->text() == QLatin1String(press)) wanted = a;
    }
    menu->close();
    if (wanted) wanted->trigger();
    QCoreApplication::processEvents();
    return lines;
}

QStringList lines(std::initializer_list<const char *> l) {
    QStringList out;
    for (const char *t : l) out << QString::fromLatin1(t);
    return out;
}

// Con el enchufe al lado, los nombres de las secciones siguen enteros en el movil mas estrecho (360 px) con la letra de
// la web, mas ancha que la de Windows (en la CI de Linux "5.8 GHz" no cabia, por 3 px)
void plugFitsPhone() {
    const QFont font = QApplication::font();
    QFont web = font;
    web.setPointSize(12);
    web.setFamilies({QStringLiteral("DejaVu Sans"), QStringLiteral("Arial")});
    QApplication::setFont(web);
    {
        FakeBackend rtl, c5;
        MainWindow w(&rtl, {&c5}, MainWindow::Connect::PerRadio);
        w.show();
        w.setWindowState(Qt::WindowNoState);
        w.resize(360, 700);
        c5.connectAdapter();
        for (int i = 0; i < 3; i++) QCoreApplication::processEvents();
        const auto *plug = drive::find<QToolButton>(&w, "nav:radios");
        check(w.width() == 360 && plug->isVisible() && plug->width() >= 32 && plug->width() < 50,
              qPrintable(QStringLiteral("360 px: el enchufe, facil de tocar (%1 px)").arg(plug->width())));
        for (const char *section : {"nav:channels", "nav:elrs", "nav:video"}) {
            const auto *b = drive::find<QToolButton>(&w, section);
            check(b->sizeHint().width() <= b->width(),
                  qPrintable(QStringLiteral("360 px, con el enchufe: el nombre de %1, entero (%2 de %3 px)")
                                 .arg(QString::fromLatin1(section))
                                 .arg(b->sizeHint().width())
                                 .arg(b->width())));
        }
    }
    QApplication::setFont(font);
}

// Con el adaptador y el C5, cada uno se conecta y se desconecta por separado, y el otro sigue con lo suyo
void radiosApart() {
    FakeBackend rtl, c5;
    MainWindow w(&rtl, {&c5}, MainWindow::Connect::PerRadio);
    w.show();
    go(w, "nav:channels");
    auto *channels = w.findChild<ChannelAnalyzer *>();
    auto *plug = drive::find<QToolButton>(&w, "nav:radios");
    // en la web, con el adaptador ya puesto no habia como anadir el C5: el aviso rojo solo esta sin ninguno
    drive::find<QPushButton>(&w, "alertConnect")->click();
    rtl.connectAdapter();
    check(radiosMenu(w, "Connect ESP32-C5") == lines({"Disconnect RTL8812BU", "Connect ESP32-C5"}) && c5.opens == 1 &&
              c5.asked && rtl.closes == 0,
          "enchufe: con el adaptador, se puede conectar el C5 sin soltarlo");
    check(plug->isVisible() && radiosMenu(w) == lines({"Disconnect RTL8812BU", "(Connecting ESP32-C5...)"}),
          "enchufe: mientras se conecta, lo dice");
    c5.connectAdapter();
    check(radiosMenu(w) == lines({"Disconnect RTL8812BU", "Disconnect ESP32-C5"}), "enchufe: los dos conectados");
    // se suelta el C5: el adaptador sigue midiendo
    drive::start(*channels);
    check(channels->isRunning() && rtl.surveys == 1, "con los dos, el de 5,8 mide con el adaptador");
    radiosMenu(w, "Disconnect ESP32-C5");
    emit c5.statusChanged(RadioStatus{});
    check(c5.closes == 1 && rtl.closes == 0 && channels->isRunning() && plug->isVisible(),
          "enchufe: soltar el C5 no para al adaptador, que mide");
    // se suelta el adaptador (el del video) y queda el C5: el video pasa a el, sin errores
    drive::stop(*channels);
    QCoreApplication::processEvents();
    radiosMenu(w, "Connect ESP32-C5");
    c5.connectAdapter();
    go(w, "nav:video");
    radiosMenu(w, "Disconnect RTL8812BU");
    emit rtl.statusChanged(RadioStatus{});
    check(rtl.closes == 1 && c5.closes == 1 && plug->isVisible() &&
              !drive::find<QWidget>(&w, "noAdapter")->isVisible() &&
              w.findChild<VideoWidget *>()->placeholder().contains(QLatin1String("ESP32-C5")) &&
              w.findChildren<QMessageBox *>().isEmpty(),
          "enchufe: al soltar el adaptador, el video sigue con el C5 (sin aviso ni error)");
    radiosMenu(w, "Disconnect ESP32-C5");
    emit c5.statusChanged(RadioStatus{});
    check(!plug->isVisible() && drive::find<QWidget>(&w, "noAdapter")->isVisible() &&
              w.findChildren<QMessageBox *>().isEmpty(),
          "enchufe: soltado el ultimo, vuelve el aviso de conectar (sin errores)");
}

// En el escritorio hay sitio para varias placas C5 (main.cpp): solo las conectadas y una linea para conectar otra
void radiosApartBoards() {
    FakeBackend rtl, a, b, c;
    MainWindow w(&rtl, {&a, &b, &c});
    w.show();
    drive::find<QPushButton>(&w, "alertConnect")->click();
    rtl.connectAdapter();
    for (FakeBackend *x : {&a, &b, &c}) emit x->opened(false, QString());
    check(radiosMenu(w, "Connect ESP32-C5") == lines({"Disconnect RTL8812BU", "Connect ESP32-C5"}),
          "enchufe, varias C5: sin ninguna, una sola linea para conectar");
    emit a.opened(false, QString());  // asi responde sin placa en el escritorio
    const auto boxes = w.findChildren<QMessageBox *>();
    check(boxes.size() == 1 && boxes[0]->text().contains(QLatin1String("No ESP32-C5 found")),
          "enchufe: pedir el C5 sin placa enchufada lo dice");
    for (QMessageBox *m : boxes) m->close();
    b.connectAdapter();
    check(radiosMenu(w, "Disconnect ESP32-C5 2") ==
              lines({"Disconnect RTL8812BU", "Disconnect ESP32-C5 2", "Connect ESP32-C5"}) &&
              b.closes == 1 && a.closes + c.closes + rtl.closes == 0,
          "enchufe, varias C5: cada placa conectada, por su numero");
}

// ELRS solo con el C5 conectado: no puede medir, y sin el aviso rojo (hay una radio abierta) no quedaba claro. Lo dice
// donde va el resultado, en lugar de "pulsa Empezar", y que hacer; al conectar el adaptador, se va
void elrsNeedsAdapter() {
    FakeBackend rtl, c5;
    MainWindow w(&rtl, {&c5});
    w.show();
    go(w, "nav:elrs");
    auto *elrs = w.findChild<ElrsAnalyzer *>();
    const auto *verdict = drive::find<QLabel>(elrs, "verdict"), *summary = drive::find<QLabel>(elrs, "summary");
    const auto *start = drive::find<QPushButton>(elrs, "start");
    const auto says = [&] { return verdict->text().contains(QLatin1String("ESP32-C5")); };
    auto *connectIt = drive::find<QPushButton>(elrs, "connectAdapter");
    check(!says() && !connectIt->isVisible(), "ELRS sin ninguna radio: no habla del C5 (conecta el aviso de arriba)");
    c5.connectAdapter();
    check(says() && summary->text().contains(QLatin1String("RTL8812BU")) &&
              !summary->text().contains(QLatin1String("Start analysis")) && !start->isEnabled(),
          "ELRS solo con el C5: dice que no puede medir con el y que hace falta el adaptador");
    // el adaptador se conecta ahi mismo, sin desconectar el C5 (en la web, el aviso rojo solo esta sin ninguna)
    connectIt->click();
    check(rtl.opens == 1 && rtl.asked && c5.opens == 0 && c5.closes == 0,
          "ELRS: Conectar adaptador abre el adaptador y no toca el C5");
    connectIt->click();
    check(rtl.opens == 1, "ELRS: mientras se conecta, otra pulsacion no lo abre dos veces");
    emit rtl.opened(false, QStringLiteral("no RTL8812BU"));
    const auto boxes = w.findChildren<QMessageBox *>();
    check(boxes.size() == 1 && boxes[0]->text().contains(QLatin1String("no RTL8812BU")),
          "ELRS: si el adaptador no abre, dice por que");
    for (QMessageBox *m : boxes) m->close();
    check(drive::find<QToolButton>(&w, "nav:radios")->isVisible() && says() && connectIt->isEnabled(),
          "ELRS: si el adaptador no abre, el C5 sigue conectado y se puede reintentar");
    connectIt->click();
    rtl.connectAdapter();
    check(rtl.opens == 2 && !says() && !connectIt->isVisible() && start->isEnabled(),
          "ELRS con el adaptador tambien: el aviso se va y se puede empezar");
    emit rtl.statusChanged(RadioStatus{});
    check(says(), "ELRS: si se pierde el adaptador y queda el C5, lo dice otra vez");
    emit c5.statusChanged(RadioStatus{});
    check(!says(), "ELRS: al quitar el C5, el aviso se va");
}

// En el navegador cada radio pide su permiso, uno por clic: un boton para cada una
void connectOneByOne() {
    FakeBackend rtl, c5;
    MainWindow w(&rtl, {&c5}, MainWindow::Connect::PerRadio);
    w.show();
    auto *alert = drive::find<QWidget>(&w, "noAdapter");
    auto *rtlBtn = drive::find<QPushButton>(&w, "alertConnect");
    auto *c5Btn = drive::find<QPushButton>(&w, "alertConnectC5");
    check(rtlBtn->isVisible() && c5Btn->isVisible() && rtlBtn->text() != c5Btn->text(),
          "una por una: un boton para el adaptador y otro para el C5");
    check(drive::find<QLabel>(w.findChild<ChannelAnalyzer *>(), "state")->text().contains(QLatin1String("ESP32-C5")),
          "una por una: el analizador nombra las dos");
    w.startup(false, 0, false);
    check(rtl.opens == 1 && c5.opens == 1 && !rtl.asked && !c5.asked, "al abrir: se buscan las dos, sin preguntar");
    emit rtl.opened(false, QString());
    emit c5.opened(false, QString());
    check(alert->isVisible(), "sin ninguna: el aviso vuelve");
    c5Btn->click();
    check(c5.opens == 2 && c5.asked && rtl.opens == 1, "el boton del C5: solo el C5, que puede preguntar");
    emit c5.opened(false, QStringLiteral("No board chosen"));
    QCoreApplication::processEvents();
    const auto *box = w.findChild<QMessageBox *>();
    check(alert->isVisible() && box && box->isVisible() && box->text().contains(QLatin1String("No board chosen")),
          "si no se abre: se dice por que, y se puede volver a pulsar");
    for (QMessageBox *m : w.findChildren<QMessageBox *>()) m->close();
    rtlBtn->click();
    check(rtl.opens == 2 && rtl.asked && c5.opens == 2, "el boton del adaptador: solo el adaptador");
    rtl.connectAdapter();
    auto *channels = w.findChild<ChannelAnalyzer *>();
    check(!alert->isVisible(), "conectado: sin aviso");
    go(w, "nav:channels");
    drive::start(*channels);
    check(channels->isRunning() && rtl.surveys == 1 && c5.surveys == 0, "el de 5,8 GHz mide con el adaptador");
    drive::stop(*channels);
    QCoreApplication::processEvents();
}

// Video con el adaptador en la web (Qt wasm de un hilo): nada puede esperar con exec(), o la pagina se para. El
// engranaje de los canales a escanear (visto por el usuario en Chrome) y el menu de que canal es un piloto
void videoWithoutBlocking() {
    FakeBackend b;
    MainWindow w(&b);
    w.show();
    b.connectAdapter();
    go(w, "nav:video");
    auto *gear = drive::find<QToolButton>(&w, "scanChannels");
    check(!blocks([&] { gear->click(); }), "canales a escanear: la ventana no bloquea (sin exec)");
    QCoreApplication::processEvents();  // el temporizador de blocks() la cierra
    const auto choose = [&](bool accept) {  // solo R4
        gear->click();
        auto *d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!d) return;
        for (QCheckBox *c : d->findChildren<QCheckBox *>())
            if (const QVariant ch = c->property("channel"); ch.isValid()) c->setChecked(ch == QStringLiteral("R4"));
        accept ? d->accept() : d->reject();
    };
    const auto *scan = drive::find<QPushButton>(&w, "scan");
    choose(false);
    check(b.toScan.isEmpty() && scan->text() == QStringLiteral("Scan 5.8 GHz"), "canales a escanear: cancelar, nada");
    choose(true);
    check(b.toScan == QVector<double>{5769} && scan->text() == QStringLiteral("Scan 1 channel"),
          "canales a escanear: aceptar, solo el elegido");
    appSettings().remove("scanChannels");

    Pilot p;
    p.freqMHz = 5805.6;  // R5 (5806) o A4 (5805)
    p.snrDb = 25;
    emit b.pilotsChanged({p});
    auto *list = drive::find<QListWidget>(&w, "pilots");
    QMenu *menu = drive::contextMenu(list->viewport(), list->visualItemRect(list->item(0)).center());
    check(menu, "que canal es: el menu no bloquea (sin exec)");
    if (!menu) return;
    emit b.pilotsChanged({p});  // con el menu abierto, la lista se rehace
    for (QAction *a : menu->actions())
        if (a->text().startsWith(QStringLiteral("A4"))) {
            drive::pick(menu, a);
            break;
        }
    check(list->item(0)->text().startsWith(QStringLiteral("A4 ")), "que canal es: la lista, con el elegido");
}

// HDZero en los canales a escanear: una casilla para buscarlo tambien, y los canales donde puede estar, de su color
// (en ellos se busca analogico y HDZero). Los elegidos de esos llegan al backend en su lista (un paso centrado en cada
// canal, scan_plan_for) y la casilla se recuerda
void scanChannelsHdzero() {
    appSettings().remove("scanHdzero");
    FakeBackend b;
    MainWindow w(&b);
    w.show();
    b.connectAdapter();
    go(w, "nav:video");
    auto *gear = drive::find<QToolButton>(&w, "scanChannels");
    const auto open = [&] {
        gear->click();
        return qobject_cast<QDialog *>(QApplication::activeModalWidget());
    };
    const auto box = [](QDialog *d, const QString &channel) {
        for (QCheckBox *c : d->findChildren<QCheckBox *>())
            if (c->property("channel") == channel) return c;
        return static_cast<QCheckBox *>(nullptr);
    };
    QDialog *d = open();
    check(d, "HDZero a escanear: la ventana");
    if (!d) return;
    auto *hdz = drive::find<QCheckBox>(d, "scanHdzero");
    check(hdz->isChecked(), "HDZero a escanear: buscarlo, de entrada si");
    const auto both = [&](const QString &ch) { return box(d, ch)->toolTip().contains(QLatin1String("HDZero")); };
    check(both("R1") && both("F4") && both("E1") && !both("E2") && !both("A1"),
          "HDZero a escanear: sus canales (R1, F4, E1) marcados, los demas (E2, A1) no");
    // sin pasar el raton: una leyenda a la vista dice que significa el color
    auto *hint = drive::find<QLabel>(d, "scanHdzeroHint");
    check(hint->isVisible() && hint->text().contains(QLatin1String("analog and HDZero")),
          "HDZero a escanear: la leyenda dice que en los morados se busca analogico y HDZero");
    for (QCheckBox *c : d->findChildren<QCheckBox *>())
        if (const QVariant ch = c->property("channel"); ch.isValid())
            c->setChecked(ch == QStringLiteral("R4") || ch == QStringLiteral("R1") || ch == QStringLiteral("A1"));
    d->accept();
    QCoreApplication::processEvents();
    const auto *scan = drive::find<QPushButton>(&w, "scan");
    check(b.toScan == QVector<double>({5865, 5658, 5769}) && b.toScanHdz == QVector<double>({5658, 5769}),
          "HDZero a escanear: A1, R1 y R4; HDZero en R1 y R4 (A1 no es suyo)");
    check(scan->text() == QStringLiteral("Scan 3 channels"), qPrintable(QStringLiteral("HDZero a escanear: %1")
                                                                            .arg(scan->text())));
    d = open();
    hdz = d ? drive::find<QCheckBox>(d, "scanHdzero") : nullptr;
    if (!hdz) return;
    hdz->click();
    check(!both("R1"), "HDZero a escanear: sin buscarlo, R1 ya no se marca");
    hint = drive::find<QLabel>(d, "scanHdzeroHint");
    const QString shown = QString(hint->text()).remove(QRegularExpression(QStringLiteral("<[^>]*>")));  // sin el color
    check(hint->isVisible() && shown.contains(QLatin1String("turn purple")),
          "HDZero a escanear: sin buscarlo, la leyenda dice que al marcarla sus canales se pondran morados");
    d->accept();
    QCoreApplication::processEvents();
    check(b.toScan.size() == 3 && b.toScanHdz.isEmpty(), "HDZero a escanear: sin buscarlo, ninguno en su lista");
    MainWindow again(&b);
    check(b.toScanHdz.isEmpty(), "HDZero a escanear: no buscarlo se recuerda al abrir otra ventana");
    appSettings().remove("scanChannels");
    appSettings().remove("scanHdzero");
}

// En un movil, los canales a escanear a pantalla completa y sin salirse: la fila de 8 canales media ~930 px y Aceptar
// quedaba fuera (visto en Chrome, a 375 px)
void scanChannelsOnPhone() {
    const QFont before = QApplication::font();
    QFont phone = before;  // la letra de Qt for WebAssembly, como en smallScreen
    phone.setPointSize(12);
    phone.setFamilies({QStringLiteral("Arial"), QStringLiteral("DejaVu Sans")});
    QApplication::setFont(phone);
    for (const QSize page : {QSize(375, 700), QSize(780, 360)}) {
        QWidget parent;
        parent.resize(page);
        ScanChannelsDialog d({}, true, &parent);
        const bool full = d.windowState() & Qt::WindowFullScreen;
        d.setWindowState(Qt::WindowNoState);  // la pantalla de offscreen es otra
        d.resize(page);
        d.show();
        QCoreApplication::processEvents();
        bool fits = d.size() == page;
        for (const QCheckBox *c : d.findChildren<QCheckBox *>())
            fits = fits && c->mapTo(&d, QPoint(c->width(), 0)).x() <= page.width();
        for (const QPushButton *b : d.findChildren<QPushButton *>())
            fits = fits && d.rect().contains(QRect(b->mapTo(&d, QPoint(0, 0)), b->size()));
        check(full && fits, qPrintable(QStringLiteral("canales a escanear, movil de %1x%2: a pantalla completa y cabe")
                                           .arg(page.width()).arg(page.height())));
    }
    QApplication::setFont(before);
}

// Varias placas C5: cada cosa con una distinta. Viendo video con una, el analizador de 5,8 GHz mide con otra y el
// video sigue; si se desenchufa la del analisis, se para y el video sigue en la suya
void severalC5() {
    FakeBackend a, b;
    MainWindow w(nullptr, {&a, &b});
    w.show();
    w.startup(false, 0, false);
    a.connectAdapter();
    b.connectAdapter();
    check(a.opens == 1 && b.opens == 1, "varias C5: al conectar se abren todas");
    go(w, "nav:video");
    drive::find<QPushButton>(&w, "scan")->click();
    check(a.scans + b.scans == 1, "varias C5: Escanear, con una");
    FakeBackend &video = a.scans ? a : b, &other = a.scans ? b : a;
    RadioStatus watching;
    watching.open = true;
    watching.mode = RadioMode::Watch;
    watching.watchMHz = 5658;
    emit video.statusChanged(watching);
    auto *channels = w.findChild<ChannelAnalyzer *>();
    drive::start(*channels);
    check(channels->isRunning() && other.surveys == 1 && video.surveys == 0 && video.videoStops == 0,
          "varias C5: viendo video con una, el de 5,8 mide con la otra");
    check(!drive::find<QWidget>(&w, "busy")->isVisible(), "varias C5: con el analisis en la otra, el video sigue");
    QImage img(720, 576, QImage::Format_RGBX8888);
    img.fill(Qt::white);
    emit other.frameReady(img, 0);
    QCoreApplication::processEvents();
    check(!w.findChild<VideoWidget *>()->hasLiveFrame(), "varias C5: lo que mande la del analisis no se pinta");
    emit video.frameReady(img, 0);
    QCoreApplication::processEvents();
    check(w.findChild<VideoWidget *>()->hasLiveFrame(), "varias C5: la imagen, de la del video");
    emit other.statusChanged(RadioStatus{});
    check(!channels->isRunning() && video.videoStops == 0, "varias C5: se desenchufa la del analisis: se para");
    drive::start(*channels);
    check(channels->isRunning() && video.surveys == 1 && drive::find<QWidget>(&w, "busy")->isVisible(),
          "varias C5: queda una sola: el analisis se la queda (sin video)");
}

// Viendo con un C5: el engranaje sobre la imagen (como el de YouTube) elige nitida (por defecto) o fluida, guardada;
// con el RTL no sale
void c5Picture() {
    {
        FakeBackend rtl;
        MainWindow w(&rtl);
        w.show();
        go(w, "nav:video");
        rtl.connectAdapter();
        check(!drive::find<QToolButton>(&w, "videoSettings")->isVisible(), "solo el RTL: sin engranaje en la imagen");
    }
    appSettings().remove("video/c5Sharp");
    appSettings().remove("video/c5Picture");
    appSettings().remove("video/c5Color");
    FakeBackend c5;
    MainWindow w(nullptr, {&c5});
    w.show();
    go(w, "nav:video");
    auto *gear = drive::find<QToolButton>(&w, "videoSettings");
    drive::find<QPushButton>(&w, "alertConnect")->click();
    c5.connectAdapter();
    auto *sharp = drive::find<QAction>(&w, "c5Sharp");
    auto *smooth = drive::find<QAction>(&w, "c5Smooth");
    check(gear->isVisible() && gear->parentWidget() == w.findChild<VideoWidget *>(),
          "viendo con el C5: el engranaje, sobre la imagen");
    check(sharp->isChecked() && !smooth->isChecked() && gear->menu()->actions().contains(sharp),
          "en su menu, nitida (por defecto)");
    check(c5.detail == VideoDetail::Sharp, "al abrir, la imagen elegida va a la placa (nitida)");
    smooth->trigger();
    check(smooth->isChecked() && !sharp->isChecked(), "fluida: marcada (una sola)");
    check(c5.detail == VideoDetail::Smooth && appSettings().value("video/c5Picture").toString() == "smooth",
          "fluida: a la placa, y se guarda");
    check(!drive::find<QAction>(&w, "c5Full")->isVisible(), "sin el ESP32-P4 no se ofrece la detallada");
    check(!w.findChild<QComboBox *>(QStringLiteral("c5Picture")), "ya no hay desplegable en el lateral");
    // y en color (por defecto) o en blanco y negro, aparte de nitida o fluida
    auto *color = drive::find<QAction>(&w, "c5Color");
    auto *mono = drive::find<QAction>(&w, "c5Mono");
    check(color->isChecked() && !mono->isChecked() && gear->menu()->actions().contains(mono),
          "en su menu, en color (por defecto)");
    check(c5.color == 1, "al abrir, el color elegido va a la placa (en color)");
    mono->trigger();
    check(mono->isChecked() && !color->isChecked() && smooth->isChecked(),
          "blanco y negro: marcado (uno solo), y sigue fluida");
    check(c5.color == 0 && !appSettings().value("video/c5Color").toBool() && c5.detail == VideoDetail::Smooth,
          "blanco y negro: a la placa, y se guarda");
    appSettings().remove("video/c5Sharp");
    appSettings().remove("video/c5Picture");
    appSettings().remove("video/c5Color");
}

// La placa con el ESP32-P4 tiene una mas: detallada. Y quien habia elegido fluida antes de que la hubiera, la conserva
void c5FullDetail() {
    appSettings().setValue("video/c5Sharp", false);
    {
        FakeBackend c5;
        MainWindow w(nullptr, {&c5});
        w.show();
        go(w, "nav:video");
        c5.connectAdapter();
        check(c5.detail == VideoDetail::Smooth && drive::find<QAction>(&w, "c5Smooth")->isChecked(),
              "la fluida elegida en una version anterior, se conserva");
    }
    FakeBackend c5;
    c5.fullDetail = true;
    {
        MainWindow w(nullptr, {&c5});
        w.show();
        go(w, "nav:video");
        c5.connectAdapter();
        auto *full = drive::find<QAction>(&w, "c5Full");
        check(full->isVisible() && !full->isChecked(), "con el ESP32-P4: se ofrece la detallada");
        full->trigger();
        check(full->isChecked() && !drive::find<QAction>(&w, "c5Smooth")->isChecked() && c5.detail == VideoDetail::Full,
              "detallada: marcada (una sola) y a la placa");
    }
    FakeBackend plain;
    MainWindow w(nullptr, {&plain});
    w.show();
    go(w, "nav:video");
    plain.connectAdapter();
    check(plain.detail == VideoDetail::Full && drive::find<QAction>(&w, "c5Full")->isVisible(),
          "elegida, al volver a abrir se conserva, y se ve cual es aunque esta placa no pueda");
    appSettings().remove("video/c5Sharp");
    appSettings().remove("video/c5Picture");
}

// Solo un ESP32-C5, sin RTL8812BU (la version web): el analizador de 5,8 GHz y el video, y lo que se conecta es el C5
// Pantalla de movil (la version web, solo el C5): a 375 px de ancho y con su letra, todo cabe a lo ancho. Lo que
// importa en la pista (Empezar y la recomendacion) arriba; los ajustes, un panel plegable; las secciones, en una barra
// abajo (como en las apps de movil), que deja todo el ancho. A lo ancho, como siempre
// Abrir una URL, sin navegador: la apunta (QDesktopServices::setUrlHandler)
class UrlCatcher : public QObject {
    Q_OBJECT
public:
    QList<QUrl> opened;
public slots:
    void open(const QUrl &u) { opened << u; }
};

// Ayuda > instalar el firmware del C5 (ESPsoup): con el C5, a la vista y abre el instalador de ESPsoup; solo con el
// RTL, no sale
void firmwareHelp() {
    UrlCatcher urls;
    QDesktopServices::setUrlHandler(QStringLiteral("https"), &urls, "open");
    {
        FakeBackend c5;
        MainWindow w(nullptr, {&c5});
        auto *act = w.findChild<QAction *>(QStringLiteral("c5Firmware"));
        check(act && act->isVisible() && !act->text().isEmpty(), "Ayuda: con el C5, como instalar su firmware");
        if (act) act->trigger();
        check(urls.opened.size() == 1 &&
                  urls.opened.value(0) == QUrl(QStringLiteral("https://pwn3dp4nd4.com/FPV-PitScope/c5-firmware/")),
              "Ayuda: abre el instalador de pitscope-c5 (en la version web)");
    }
    {
        FakeBackend rtl;
        MainWindow w(&rtl);
        auto *act = w.findChild<QAction *>(QStringLiteral("c5Firmware"));
        check(!act || !act->isVisible(), "Ayuda: solo con el RTL, sin el firmware del C5");
    }
    QDesktopServices::unsetUrlHandler(QStringLiteral("https"));
}

// Cuenta los clics (boton izquierdo) que le llegan a un control
class ClickCounter : public QObject {
public:
    int presses = 0, releases = 0;
    bool eventFilter(QObject *, QEvent *e) override {
        const auto *m = dynamic_cast<QMouseEvent *>(e);
        if (m && m->button() == Qt::LeftButton) {
            presses += e->type() == QEvent::MouseButtonPress;
            releases += e->type() == QEvent::MouseButtonRelease;
        }
        return false;
    }
};

// Movil (pantalla tactil): arrastrar el dedo hacia arriba baja la pagina del analizador, empiece donde empiece (en el
// fondo o sobre la grafica, que es casi toda la pantalla); y tocar sin arrastrar sigue siendo un clic
void touchScroll() {
    // de la prueba (createTouchDevice no lo borra: LSan lo daba como fuga); antes que la ventana, asi se borra despues
    const std::unique_ptr<QPointingDevice> fingerOwner(QTest::createTouchDevice());
    QPointingDevice *finger = fingerOwner.get();
    FakeBackend c5;
    MainWindow w(nullptr, {&c5});
    w.show();
    w.setWindowState(Qt::WindowNoState);
    w.resize(375, 640);
    QCoreApplication::processEvents();
    QScrollArea *scroll = nullptr;
    for (QScrollArea *a : w.findChildren<QScrollArea *>())
        if (a->widget() && a->widget()->isVisible()) scroll = a;
    QScrollBar *bar = scroll->verticalScrollBar();
    // tras soltar, la pagina sigue deslizandose un rato (inercia): se espera a que pare
    const auto settle = [&] {
        check(QTest::qWaitFor(
                  [&] { return QScroller::scroller(scroll->viewport())->state() == QScroller::Inactive; }, 5000),
              "tactil: la inercia se para (si no, lo que sigue mediria a medio deslizar)");
    };
    const auto drag = [&](QWidget *on, const QString &what) {
        bar->setValue(0);
        const QPoint from = on->mapTo(&w, on->rect().center());
        QTest::touchEvent(&w, finger).press(0, from, &w);
        for (int i = 1; i <= 12; i++) {
            QTest::qWait(16);
            QTest::touchEvent(&w, finger).move(0, from - QPoint(0, 20 * i), &w);
        }
        QTest::touchEvent(&w, finger).release(0, from - QPoint(0, 240), &w);
        settle();
        check(bar->value() > 100, qPrintable(QStringLiteral("tactil: arrastrar hacia arriba %1 baja la pagina (%2)")
                                                 .arg(what)
                                                 .arg(bar->value())));
    };
    check(bar->maximum() > 300, "tactil: la pagina del analizador no cabe (hay que bajar)");
    drag(drive::find<QWidget>(&w, "headline"), QStringLiteral("en el fondo"));
    drag(drive::view(*w.findChild<ChannelAnalyzer *>()), QStringLiteral("sobre la grafica"));
    bar->setValue(0);
    settle();
    auto *fold = drive::find<QToolButton>(&w, "settingsToggle");
    const QPoint tap = fold->mapTo(&w, QPoint(20, fold->height() / 2));
    const bool before = drive::find<QWidget>(&w, "onTheAir")->isVisible();
    QTest::touchEvent(&w, finger).press(0, tap, &w);
    QTest::touchEvent(&w, finger).release(0, tap, &w);
    QTest::qWait(400);
    check(drive::find<QWidget>(&w, "onTheAir")->isVisible() != before,
          "tactil: un toque sin arrastrar abre los ajustes");
    // sobre la grafica, un toque le llega como un clic (pulsar y soltar con el boton izquierdo): fijar un canal
    QWidget *view = drive::view(*w.findChild<ChannelAnalyzer *>());
    scroll->ensureWidgetVisible(view, 0, 0);  // los ajustes abiertos la han bajado fuera de la pantalla
    settle();
    ClickCounter clicks;
    view->installEventFilter(&clicks);
    const QPoint onView = view->mapTo(&w, view->rect().center());
    QTest::touchEvent(&w, finger).press(0, onView, &w);
    QTest::touchEvent(&w, finger).release(0, onView, &w);
    QTest::qWait(400);
    check(clicks.presses == 1 && clicks.releases == 1, "tactil: un toque en la grafica es un clic en ella");
}

// 2402..2482 MHz con redes WiFi ocupadas en 1, 6 y 11: el analizador de ELRS da su veredicto y lo que poner en el Lua
SurveyData elrsBand(int sweep) {
    SurveyData d;
    d.sweeps = sweep;
    for (double f = 2402.078; f < 2482; f += 0.15625) {
        const bool wifi = std::min({std::abs(f - 2412), std::abs(f - 2437), std::abs(f - 2462)}) < 8.3;
        d.bins.push_back({f, wifi ? 8.f : 0.5f, wifi ? 28.f : 5.f, wifi ? 0.5f : 0.02f, quint32(sweep + 1)});
    }
    return d;
}

// ELRS en un movil: se quedaba como en un ordenador (Empezar, fuera por la derecha; en horizontal, los ajustes llenaban
// la pantalla). Como Canales 5,8: todo a lo ancho de la pagina y los ajustes plegados
void elrsSmallScreen() {
    const QFont before = QApplication::font();
    QFont phone = before;  // la de la web: DejaVu, mas ancha que Arial (con ella la tabla del Lua no cabia)
    phone.setPointSize(12);
    phone.setFamilies({QStringLiteral("DejaVu Sans"), QStringLiteral("Arial")});
    QApplication::setFont(phone);
    appSettings().remove("elrs/settings");
    {
        FakeBackend rtl, c5;
        MainWindow w(&rtl, {&c5}, MainWindow::Connect::PerRadio);
        w.show();
        w.setWindowState(Qt::WindowNoState);
        const auto settle = [] { for (int i = 0; i < 3; i++) QCoreApplication::processEvents(); };
        w.resize(375, 800);
        go(w, "nav:elrs");
        rtl.connectAdapter();
        auto &an = *w.findChild<ElrsAnalyzer *>();
        drive::start(an);
        for (int i = 1; i < 4; i++) emit rtl.surveyUpdated(elrsBand(i));
        settle();
        QScrollArea *page = nullptr;
        for (QScrollArea *a : w.findChildren<QScrollArea *>())
            if (a->widget() == &an) page = a;
        const auto *start = drive::find<QWidget>(&an, "start"), *use = drive::find<QWidget>(&an, "use");
        const auto *lua = drive::find<QWidget>(&an, "luaCard"), *air = drive::find<QWidget>(&an, "detected");
        const auto *autoStop = drive::find<QWidget>(&an, "autoStop");
        const auto *verdict = drive::find<QWidget>(&an, "verdict");
        const auto *legend = drive::find<QWidget>(&an, "legend");
        auto *fold = drive::find<QToolButton>(&an, "elrsSettingsToggle");
        const auto at = [&an](const QWidget *x) { return QRect(x->mapTo(&an, QPoint()), x->size()); };
        const auto fits = [&] {
            return !page->horizontalScrollBar()->isVisible() && an.width() <= page->viewport()->width();
        };
        check(fits(), qPrintable(QStringLiteral("ELRS en un movil: cabe a lo ancho (%1 de %2 px)")
                                     .arg(an.width())
                                     .arg(page->viewport()->width())));
        check(start->isVisible() && page->viewport()->rect().contains(at(start)) && at(start).bottom() < at(verdict).top(),
              "ELRS en un movil: Empezar, entero y arriba");
        check(fold->isVisible() && !use->isVisible() && !autoStop->isVisible() && at(fold).top() < at(verdict).top(),
              "ELRS en un movil: los ajustes, plegados encima del veredicto");
        check(lua->isVisible() && at(air).top() > at(lua).bottom(),
              "ELRS en un movil: lo que hay en el aire, debajo de lo que poner en el Lua");
        {  // la lista, entera: desplazarla con el dedo dentro de una pagina que tambien se desplaza es incomodo
            const auto *list = drive::find<QTreeWidget>(&an, "detected");
            const int n = list->topLevelItemCount();
            const QRect last = n ? list->visualItemRect(list->topLevelItem(n - 1)) : QRect();
            check(n > 0 && last.bottom() <= list->viewport()->height() && last.right() <= list->viewport()->width() &&
                      !list->verticalScrollBar()->isVisible(),
                  qPrintable(QStringLiteral("ELRS en un movil: en el aire, todas las filas a la vista (%1 de %2 px)")
                                 .arg(last.bottom())
                                 .arg(list->viewport()->height())));
        }
        check(legend->isVisible() && at(legend).right() < page->viewport()->width(), "ELRS en un movil: la leyenda cabe");
        fold->click();
        settle();
        check(use->isVisible() && autoStop->isVisible() && fits(), "ELRS en un movil: al abrir los ajustes, caben");
        fold->click();
        w.resize(760, 360);
        settle();
        check(fits() && fold->isVisible() && !use->isVisible() &&
                  at(verdict).bottom() < page->viewport()->height(),
              "ELRS en horizontal: el veredicto se ve sin bajar, con los ajustes plegados");
        check(std::abs(at(lua).top() - at(air).top()) < 60 && at(lua).right() < at(air).left(),
              "ELRS en horizontal: el Lua y lo que hay en el aire, uno al lado del otro");
        w.resize(1100, 800);
        settle();
        check(!fold->isVisible() && use->isVisible() && autoStop->isVisible() &&
                  std::abs(at(autoStop).center().y() - at(start).center().y()) < 4 && at(lua).right() < at(air).left(),
              "ELRS a lo ancho: los ajustes, a la vista, y parar solo, junto a Empezar, como siempre");
        drive::stop(an);
        settle();
    }
    QApplication::setFont(before);
}

void smallScreen() {
    const QFont before = QApplication::font();
    QFont phone = before;  // Qt for WebAssembly: 12 pt (16 px), mayor que la de offscreen
    phone.setPointSize(12);
    // y ancha, como la del navegador y la de la CI: con la de offscreen en Windows (Agency FB, estrecha) todo cabia
    // aqui y no en la CI (la barra de secciones en horizontal, 124 px aqui y 182 alli)
    phone.setFamilies({QStringLiteral("Arial"), QStringLiteral("DejaVu Sans")});
    QApplication::setFont(phone);
    FakeBackend rtl, c5;  // como la web: las dos radios, cada una con su boton
    MainWindow w(&rtl, {&c5}, MainWindow::Connect::PerRadio);
    // recien creada: en la web recibe ahi su tamano (el de la pagina, que en un movil ya no cambia hasta girarlo). Con
    // el minimo de Video (~806 px) nacia de ese ancho y se quedaba como en un ordenador. El ancho con el que nace solo
    // se ve en el navegador: offscreen no lo sube al minimo
    check(w.minimumSizeHint().width() <= 375,
          qPrintable(QStringLiteral("recien creada, la ventana puede ser tan estrecha como un movil (%1 px)")
                         .arg(w.minimumSizeHint().width())));
    w.show();
    w.setWindowState(Qt::WindowNoState);  // offscreen (800 px) la abre maximizada: no obedeceria a resize
    w.resize(375, 800);  // como el navegador de un movil: la ventana, del ancho de la pagina
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    const auto *air = drive::find<QListWidget>(&w, "onTheAir");
    const auto *headline = drive::find<QLabel>(&w, "headline");
    QScrollArea *scroll = nullptr;  // la del analizador
    for (QScrollArea *a : w.findChildren<QScrollArea *>())
        if (a->widget() && a->widget()->isAncestorOf(air)) scroll = a;
    const auto at = [&w](const QWidget *x) { return x->mapTo(&w, QPoint(0, 0)); };
    check(w.width() <= 375,
          qPrintable(QStringLiteral("pantalla pequena: la ventana baja a 375 px (%1)").arg(w.width())));
    // sin imagen, que hacer; las teclas (F, O, Esc, S, R), solo en un ordenador: en un movil no hay teclado
    const QString hint = w.findChild<VideoWidget *>()->placeholder();
    check(hint.contains(QLatin1String("Scan")) && !hint.contains(QLatin1String("Esc")),
          "pantalla pequena: la imagen dice que hacer, sin las teclas");
    check(scroll && !scroll->horizontalScrollBar()->isVisible() &&
              scroll->widget()->width() <= scroll->viewport()->width(),
          "pantalla pequena: el analizador cabe a lo ancho (sin barra horizontal)");
    {
        // con una carrera en marcha, la etiqueta "Race in progress" junto al titulo tambien cabe
        drive::find<QPushButton>(&w, "alertConnectC5")->click();
        c5.connectAdapter();
        auto &an = *w.findChild<ChannelAnalyzer *>();
        drive::start(an);
        drive::setPinned(an, {QStringLiteral("R1"), QStringLiteral("R3")});
        drive::setRace(an, true);
        QCoreApplication::processEvents();
        QCoreApplication::processEvents();
        const auto *notice = drive::find<QLabel>(&w, "raceNotice");
        const QRect r(notice->mapTo(scroll->viewport(), QPoint()), notice->size());
        check(notice->isVisible() && scroll->viewport()->rect().contains(r) && !scroll->horizontalScrollBar()->isVisible(),
              "pantalla pequena: en carrera, la etiqueta se ve y todo cabe a lo ancho");
        drive::setRace(an, false);
        drive::setPinned(an, {});
        drive::stop(an);
        QCoreApplication::processEvents();
    }
    {  // en la pestana de la carrera, sus botones (en vivo, historial) al lado de las pestanas, sin taparlas
        auto *tabs = drive::find<QTabWidget>(&w, "tabs");
        tabs->setCurrentIndex(1);
        QCoreApplication::processEvents();
        QCoreApplication::processEvents();
        const auto *live = drive::find<QToolButton>(&w, "raceLive"), *past = drive::find<QToolButton>(&w, "raceHistory");
        const QTabBar *bar = tabs->tabBar();
        const int end = at(bar).x() + bar->tabRect(1).right();
        check(live->isVisible() && end < at(live).x() && at(past).x() + past->width() <= at(tabs).x() + tabs->width() &&
                  !scroll->horizontalScrollBar()->isVisible(),
              qPrintable(QStringLiteral("pantalla pequena: en vivo e historial, al lado de las pestanas (%1 y %2 px)")
                             .arg(end)
                             .arg(at(live).x())));
        tabs->setCurrentIndex(0);
    }
    const auto *heat = drive::find<QComboBox>(&w, "heat");
    check(heat->isVisible() && at(heat).y() < at(headline).y(), "pantalla pequena: la manga, encima de la respuesta");
    // los ajustes (bandas, pilotos, en el aire): un panel plegado sobre la grafica, que se abre con su cabecera
    auto *fold = drive::find<QToolButton>(&w, "settingsToggle");
    check(fold->isVisible() && at(fold).y() < at(headline).y() && !air->isVisible(),
          "pantalla pequena: los ajustes, plegados encima de la grafica");
    fold->click();
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    check(air->isVisible() && at(air).y() < at(headline).y() && at(air).x() <= at(headline).x() + 4 &&
              !scroll->horizontalScrollBar()->isVisible(),
          "pantalla pequena: al abrirlos, a todo el ancho y sin barra horizontal");
    fold->click();  // plegados otra vez: a lo ancho se ven igual
    const auto *nav = drive::find<QWidget>(&w, "nav");
    const auto inCentral = [&] { return nav->mapTo(w.centralWidget(), QPoint(0, 0)); };  // sin el menu
    const auto atBottom = [&] {
        return nav->isVisible() && inCentral().x() == 0 && nav->width() == w.centralWidget()->width() &&
               inCentral().y() + nav->height() == w.centralWidget()->height() &&
               !drive::find<QToolButton>(&w, "navToggle")->isVisible();
    };
    check(atBottom(), "pantalla pequena: las secciones, en una barra abajo, a todo el ancho");
    {  // sus botones, del mismo ancho y repartiendose la barra: cada uno media lo de su texto, con huecos al lado
        const QRect a(drive::find<QToolButton>(&w, "nav:channels")->geometry());
        const QRect m(drive::find<QToolButton>(&w, "nav:elrs")->geometry());
        const QRect b(drive::find<QToolButton>(&w, "nav:video")->geometry());
        // y de borde a borde, con el mismo margen a cada lado: quedaban huecos vacios de la columna del ordenador
        // (debajo del boton de plegar) y el de la derecha no llegaba al borde. El ultimo, con la radio, el enchufe
        const auto *plug = drive::find<QToolButton>(&w, "nav:radios");
        const int left = a.left(), right = nav->width() - 1 - (plug->isVisible() ? plug->geometry() : b).right();
        check(left == right && left <= 8,
              qPrintable(QStringLiteral("pantalla pequena: los botones de la barra, de borde a borde (%1 y %2 px)")
                             .arg(left)
                             .arg(right)));
        check(std::abs(a.width() - b.width()) <= 1 && std::abs(a.width() - m.width()) <= 1 &&
                  a.width() + m.width() + b.width() > nav->width() * 4 / 5,
              qPrintable(QStringLiteral("pantalla pequena: los botones de la barra, iguales y a todo el ancho (%1 y %2"
                                        " de %3 px)")
                             .arg(a.width())
                             .arg(b.width())
                             .arg(nav->width())));
    }
    for (const char *section : {"nav:channels", "nav:elrs", "nav:video"}) {  // con tres, "Can...GHz"
        const auto *b = drive::find<QToolButton>(&w, section);
        check(b->sizeHint().width() <= b->width(),
              qPrintable(QStringLiteral("pantalla pequena: el nombre de %1, entero (%2 de %3 px)")
                             .arg(QString::fromLatin1(section))
                             .arg(b->sizeHint().width())
                             .arg(b->width())));
    }
    // debajo, la barra de estado vacia dejaba una franja, con el agarre de cambiar el tamano (en un movil no sirve):
    // solo con un mensaje
    w.statusBar()->clearMessage();  // el de la carrera de antes ("Analyzer stopped")
    QCoreApplication::processEvents();
    check(!w.statusBar()->isVisible() && !w.statusBar()->isSizeGripEnabled(),
          "pantalla pequena: sin mensaje, sin barra de estado debajo de las secciones");
    {  // si no se conecta o se pierde, el motivo ya lo dicen el aviso de arriba y la zona del video: debajo de las
        // secciones salia una tercera vez, y sin irse nunca
        emit c5.opened(false, QStringLiteral("No ESP32-C5 found."));
        QCoreApplication::processEvents();
        const bool open = w.statusBar()->isVisible();
        emit c5.lost(QStringLiteral("ESP32-C5 disconnected"));
        QCoreApplication::processEvents();
        check(!open && !w.statusBar()->isVisible(),
              "pantalla pequena: sin conectar, el motivo no se repite debajo de las secciones");
        for (QMessageBox *box : w.findChildren<QMessageBox *>()) box->close();
    }
    w.resize(760, 360);  // el movil en horizontal: ancho de sobra, pero poca altura
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    // abajo, la barra de secciones le quitaba ~65 px de los ~330 que hay: a la izquierda, con su icono y su nombre
    // debajo (en un movil no hay ayuda al pasar el dedo)
    const auto *navChannels = drive::find<QToolButton>(&w, "nav:channels");
    check(nav->isVisible() && inCentral().x() == 0 && nav->height() > nav->width() && nav->width() < 130 &&
              navChannels->toolButtonStyle() == Qt::ToolButtonTextUnderIcon &&
              !drive::find<QToolButton>(&w, "navToggle")->isVisible(),
          qPrintable(QStringLiteral("movil en horizontal: las secciones, a la izquierda, con icono y nombre (%1 px)")
                         .arg(nav->width())));
    // la recomendacion y los ajustes (plegados), en una columna a la izquierda; el espectro, a la derecha y a la
    // vista sin bajar (debajo de todo quedaban ~70 px de el)
    const auto *spectrum = w.findChild<SpectrumView *>();
    const int specTop = spectrum->mapTo(scroll->viewport(), QPoint()).y();
    const int shown = std::min(scroll->viewport()->height(), specTop + spectrum->height()) - specTop;
    check(fold->isVisible() && !air->isVisible() && at(fold).y() > at(headline).y() &&
              at(fold).x() + fold->width() < at(spectrum).x() &&
              at(headline).x() + headline->width() < at(spectrum).x(),
          "movil en horizontal: la recomendacion y los ajustes plegados, a la izquierda del espectro");
    check(specTop >= 0 && shown >= spectrum->height() * 3 / 4,
          qPrintable(QStringLiteral("movil en horizontal: el espectro se ve sin bajar (%1 de %2 px)")
                         .arg(shown)
                         .arg(spectrum->height())));
    check(!scroll->horizontalScrollBar()->isVisible(), "movil en horizontal: el analizador cabe a lo ancho");
    check(heat->isVisible() && at(heat).x() + heat->width() < at(spectrum).x() && at(heat).y() > at(headline).y(),
          "movil en horizontal: la manga, a la izquierda del espectro");
    {  // sin titulo, la etiqueta de carrera va en la linea de los botones: se ve y todo cabe
        auto &an = *w.findChild<ChannelAnalyzer *>();
        drive::start(an);
        drive::setPinned(an, {QStringLiteral("R1"), QStringLiteral("R3")});
        drive::setRace(an, true);
        QCoreApplication::processEvents();
        QCoreApplication::processEvents();
        const auto *notice = drive::find<QLabel>(&w, "raceNotice");
        const auto *start = drive::find<QWidget>(&an, "start");
        const QRect r(notice->mapTo(scroll->viewport(), QPoint()), notice->size());
        check(notice->isVisible() && scroll->viewport()->rect().contains(r) &&
                  std::abs(r.center().y() - start->mapTo(scroll->viewport(), QPoint()).y() - start->height() / 2) < 4 &&
                  !scroll->horizontalScrollBar()->isVisible(),
              "movil en horizontal: en carrera, la etiqueta se ve, en la linea de los botones");
        drive::setRace(an, false);
        drive::setPinned(an, {});
        drive::stop(an);
        QCoreApplication::processEvents();
    }
    w.resize(1100, 800);
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    check(air->isVisible() && at(air).x() < at(headline).x() && !fold->isVisible() && inCentral().x() == 0 &&
              nav->height() > nav->width() && drive::find<QToolButton>(&w, "navToggle")->isVisible(),
          "a lo ancho: los ajustes a la izquierda, sin plegar, y la barra lateral, como siempre");
    check(w.statusBar()->isVisible() && w.statusBar()->isSizeGripEnabled(), "a lo ancho: la barra de estado, siempre");
    check(scroll->verticalScrollBar()->sizeHint().width() > 8, "a lo ancho: la barra de desplazamiento de siempre");
    w.resize(375, 800);  // Video en el movil: la imagen arriba, sus controles debajo, y todo cabe a lo ancho
    QCoreApplication::processEvents();
    drive::find<QToolButton>(&w, "nav:video")->click();
    std::vector<Pilot> many(6);  // mas de los que caben: la lista se desplaza
    for (size_t i = 0; i < many.size(); ++i) {
        many[i].freqMHz = 5658 + 37 * double(i);
        many[i].snrDb = 20;
    }
    emit c5.pilotsChanged(QVector<Pilot>(many.begin(), many.end()));
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    const auto *video = w.findChild<VideoWidget *>();
    auto *pilotList = drive::find<QListWidget>(&w, "pilots");
    check(video->isVisible() && w.width() <= 375 && at(video).y() < at(pilotList).y(),
          qPrintable(QStringLiteral("pantalla pequena, Video: la imagen arriba, en 375 px (%1)").arg(w.width())));
    // las tarjetas, al ancho de la lista: salian mas anchas (el de antes de la barra vertical), cortadas a la derecha
    // y con una barra horizontal que no servia
    const QRect card = pilotList->visualItemRect(pilotList->item(0));
    check(pilotList->verticalScrollBar()->isVisible() && !pilotList->horizontalScrollBar()->isVisible() &&
              card.width() <= pilotList->viewport()->width(),
          "pantalla pequena, Video: las tarjetas caben a lo ancho, sin barra horizontal");
    // el canal manual, mas bajo que en un ordenador (sin los MHz en cada canal): si no, de la lista se veia un piloto
    check(pilotList->viewport()->height() >= 2 * card.height(),
          qPrintable(QStringLiteral("pantalla pequena, Video: se ven dos pilotos con el canal manual (%1 de %2 px)")
                         .arg(pilotList->viewport()->height())
                         .arg(2 * card.height())));
    // en un movil se desplaza con el dedo: la barra, fina, solo dice por donde se va
    check(pilotList->verticalScrollBar()->width() <= 6 && scroll->verticalScrollBar()->sizeHint().width() <= 6,
          qPrintable(QStringLiteral("pantalla pequena: la barra de desplazamiento, fina (%1 px)")
                         .arg(pilotList->verticalScrollBar()->width())));
    // los mensajes de la barra de estado: en una linea se cortaban (visto en Android: "Conectalo por" y nada mas)
    const QString msg = QStringLiteral("No ESP32-C5 found. Connect it by its native USB port (not the UART bridge).");
    w.statusBar()->showMessage(msg);
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    const auto *status = drive::find<QLabel>(&w, "statusText");
    check(status->isVisible() && status->text() == msg && status->width() <= w.width() &&
              status->height() >= status->heightForWidth(status->width()) &&
              status->height() > 3 * status->fontMetrics().height() / 2,
          "pantalla pequena: el mensaje de la barra de estado, entero (en varias lineas)");
    w.statusBar()->clearMessage();
    QCoreApplication::processEvents();
    check(status->text().isEmpty() && !w.statusBar()->isVisible(),
          "pantalla pequena: al quitar el mensaje, la barra de estado se va");
    // Video con el movil en horizontal (Pixel 10 en Chrome: ~915 x 370): debajo de sus controles quedaba una tira de
    // ~140 px; al lado, la imagen tiene casi todo el alto
    w.resize(915, 370);
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    const auto *pilots = drive::find<QWidget>(&w, "pilots");
    check(at(video).x() > at(pilots).x() + pilots->width() && video->height() > w.height() / 2,
          qPrintable(QStringLiteral("movil en horizontal, Video: la imagen al lado de sus controles (%1 px de alto)")
                         .arg(video->height())));
    // pantalla completa con un boton sobre la imagen: en un movil no hay F ni doble clic que se adivine
    auto *full = drive::find<QToolButton>(&w, "fullScreen");
    check(full->isVisible() && full->parentWidget() == video, "un boton de pantalla completa, sobre la imagen");
    full->click();
    QCoreApplication::processEvents();
    check(w.isFullScreen() && !nav->isVisible() && full->isVisible(),
          "el boton pone la pantalla completa, y sigue a la vista para salir");
    full->click();
    QCoreApplication::processEvents();
    check(!w.isFullScreen() && nav->isVisible(), "y otra vez, sale");
    QApplication::setFont(before);
}

// Salir de pantalla completa vuelve a como estaba la ventana. En el navegador va maximizada (llena la pagina, sin
// marco): showNormal() la dejaba como una ventana de escritorio, con su barra y los botones de reducir y ampliar
// (visto en Android al girar el movil en pantalla completa)
void fullScreenKeepsState() {
    FakeBackend c5;
    MainWindow w(nullptr, {&c5});
    w.show();
    check(w.findChild<VideoWidget *>()->placeholder().contains(QLatin1String("Esc")),
          "en un ordenador, la imagen dice tambien las teclas");
    w.setWindowState(Qt::WindowMaximized);
    QCoreApplication::processEvents();
    drive::find<QToolButton>(&w, "nav:video")->click();
    auto *full = drive::find<QToolButton>(&w, "fullScreen");
    full->click();
    QCoreApplication::processEvents();
    check(w.isFullScreen(), "maximizada: el boton pone la pantalla completa");
    full->click();
    QCoreApplication::processEvents();
    check(!w.isFullScreen() && w.isMaximized(), "al salir de pantalla completa, maximizada como antes");
    w.setWindowState(Qt::WindowNoState);
    QCoreApplication::processEvents();
    full->click();
    full->click();
    QCoreApplication::processEvents();
    check(!w.isFullScreen() && !w.isMaximized(), "sin maximizar: al salir, sin maximizar");
    // en el navegador Qt abre la ventana a pantalla completa (llena la pagina, sin marco): al salir del modo de solo
    // video, asi sigue. Quedaba como una ventana normal, con su marco (visto en Android con el gesto de atras)
    w.showFullScreen();
    QCoreApplication::processEvents();
    const auto *nav = drive::find<QWidget>(&w, "nav");
    full->click();
    QCoreApplication::processEvents();
    check(!nav->isVisible(), "navegador: el boton pone el modo de solo video");
    full->click();
    QCoreApplication::processEvents();
    check(w.isFullScreen() && nav->isVisible(), "navegador: al salir, la ventana sigue llenando la pagina");
}

void c5Only() {
    FakeBackend c5;
    MainWindow w(nullptr, {&c5});
    w.show();
    QCoreApplication::processEvents();
    const auto shown = [&w](const char *name) { return drive::find<QToolButton>(&w, name)->isVisible(); };
    check(shown("nav:channels") && !shown("nav:elrs") && shown("nav:video"), "solo C5: 5,8 GHz y Video (sin ELRS)");
    auto *channels = w.findChild<ChannelAnalyzer *>();
    check(channels->isVisible(), "solo C5: se abre en el analizador");
    auto *alert = drive::find<QWidget>(&w, "noAdapter");
    const QLabel *alertText = alert->findChild<QLabel *>();
    check(alert->isVisible() && alertText && alertText->text().contains(QLatin1String("ESP32-C5")),
          "solo C5: el aviso pide el C5");
    check(drive::find<QLabel>(channels, "state")->text().contains(QLatin1String("ESP32-C5")),
          "solo C5: el analizador tambien");
    drive::find<QPushButton>(&w, "alertConnect")->click();
    check(c5.opens == 1, "solo C5: Conectar abre el C5 (una vez)");
    // si no se abre, se dice sin bloquear: en el navegador (Qt wasm de un hilo) un exec() aborta la pagina
    check(!blocks([&] { emit c5.opened(false, QStringLiteral("No ESP32-C5 found.")); }),
          "solo C5: el aviso de que no se abrio no bloquea (sin exec)");
    const auto *box = w.findChild<QMessageBox *>();
    check(box && box->isVisible() && box->text().contains(QLatin1String("No ESP32-C5")), "solo C5: y se ve, con el motivo");
    {  // si el motivo lleva un enlace (como instalar el firmware), se puede abrir
        emit c5.opened(false, QStringLiteral("No firmware. How to install it: https://example.com/readme#c5"));
        const QMessageBox *last = w.findChildren<QMessageBox *>().constLast();
        const auto *text = last->findChild<QLabel *>(QStringLiteral("qt_msgbox_label"));
        // como lo pinta la etiqueta: con AutoText, un texto sin etiquetas sale plano y la URL no es un enlace
        const auto fmt = text ? text->textFormat() : Qt::PlainText;
        const bool link = fmt == Qt::MarkdownText || ((fmt == Qt::RichText || (fmt == Qt::AutoText &&
                                                       Qt::mightBeRichText(text->text()))) &&
                                                      text->text().contains(QLatin1String("href=")));
        check(link && (text->textInteractionFlags() & Qt::LinksAccessibleByMouse) && text->openExternalLinks(),
              "solo C5: el enlace del aviso se puede abrir");
        for (QMessageBox *m : w.findChildren<QMessageBox *>()) m->close();
    }
    QCoreApplication::processEvents();  // el temporizador de blocks() lo cierra
    drive::find<QPushButton>(&w, "alertConnect")->click();
    c5.connectAdapter();
    check(!alert->isVisible(), "solo C5: conectado, sin aviso");
    check(!drive::find<QComboBox>(channels, "receiver")->isVisible(), "solo C5: un solo receptor, no se elige");
    drive::start(*channels);
    check(channels->isRunning() && c5.surveys == 1, "solo C5: el analizador mide con el C5");
    drive::stop(*channels);
    QCoreApplication::processEvents();
    emit c5.lost(QStringLiteral("ESP32-C5 disconnected"));
    emit c5.statusChanged(RadioStatus{});
    check(alert->isVisible(), "solo C5: desenchufado, el aviso vuelve");
    // en el navegador la ventana va siempre a pantalla completa (Qt wasm): no es el modo de solo video
    w.showFullScreen();
    QCoreApplication::processEvents();
    emit c5.lost(QStringLiteral("ESP32-C5 disconnected"));  // el aviso se recalcula con la ventana ya asi
    check(alert->isVisible() && drive::find<QWidget>(&w, "nav")->isVisible(),
          "solo C5, ventana a pantalla completa (navegador): aviso y barra lateral");
    w.showNormal();
    // del adaptador no queda nada en los menus; las del video, si
    bool rtlMenus = false, videoMenus = false;
    for (const QAction *a : w.findChildren<QAction *>()) {
        const QString t = a->text();
        if (t.contains(QLatin1String("driver")) && a->isVisible()) rtlMenus = true;
        if (t.contains(QLatin1String("Picture shape")) && a->isVisible()) videoMenus = true;
    }
    check(!rtlMenus && videoMenus, "solo C5: sin el driver del adaptador, con las opciones del video");
    check(!w.windowTitle().isEmpty(), "solo C5: titulo de la ventana");
    QAction *about = nullptr;
    for (QAction *a : w.findChildren<QAction *>())
        if (a->text().contains(QLatin1String("About"))) about = a;
    check(about && !blocks([about] { about->trigger(); }), "Acerca de: no bloquea (sin exec)");
    QCoreApplication::processEvents();
    // lo que lee el usuario: una app propia que da credito a quien debe (como el README), no "basada en kepyur"; y
    // con solo la placa (como en la web) tiene que nombrarla, no solo el adaptador
    const auto aboutDialog = [&w] { return w.findChild<QDialog *>(QStringLiteral("about")); };
    const auto *aboutLabel = aboutDialog() ? aboutDialog()->findChild<QLabel *>(QStringLiteral("aboutText")) : nullptr;
    const QString aboutText = aboutLabel ? aboutLabel->text() : QString();
    check(!aboutText.contains(QLatin1String("based on")) && aboutText.contains(QLatin1String("ESP32-C5")) &&
              aboutText.contains(QLatin1String("kepyur")) && aboutText.contains(QLatin1String("ESPsoup")),
          "Acerca de: app propia, con la placa ESP32-C5 y los creditos (kepyur, ESPsoup)");
    check(aboutDialog() && !aboutDialog()->isFullScreen(), "Acerca de: en un ordenador, una ventana");
    const auto closeAbout = [&aboutDialog] {  // con su boton; devuelve si se ha cerrado
        if (!aboutDialog()) return false;
        drive::find<QPushButton>(aboutDialog(), "aboutClose")->click();
        QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        return aboutDialog() == nullptr;
    };
    check(closeAbout(), "Acerca de: el boton lo cierra");
    // en un movil, a pantalla completa como las demas ventanas (sin marco: hace falta el boton), con la letra de la
    // web, sin nada mas ancho que la pantalla y con el boton siempre a la vista
    const QSize before = w.size();
    const QFont font = QApplication::font();
    QFont big = font;
    big.setPixelSize(16);
    QApplication::setFont(big);
    for (const QSize phone : {QSize(412, 800), QSize(760, 360)}) {
        w.resize(phone);
        QCoreApplication::processEvents();
        about->trigger();
        QCoreApplication::processEvents();
        QDialog *d = aboutDialog();
        const QString seen = d ? QStringLiteral("%1 x %2").arg(d->minimumSizeHint().width())
                                     .arg(d->minimumSizeHint().height()) : QString();
        check(d && d->isFullScreen() && d->minimumSizeHint().width() <= phone.width() &&
                  d->minimumSizeHint().height() <= phone.height(),
              (phone.width() < phone.height() ? "Acerca de: en un movil en vertical, a pantalla completa y cabe: "
                                              : "Acerca de: en un movil en horizontal, a pantalla completa y cabe: ") +
                  seen.toStdString());
        check(closeAbout(), "Acerca de: en un movil, el boton lo cierra");
    }
    QApplication::setFont(font);
    w.resize(before);
    w.startup(true, 0, true);  // como --auto: a Video, como con el RTL
    QCoreApplication::processEvents();
    check(w.findChild<VideoWidget *>()->isVisible(), "solo C5: arrancar con --auto lleva a Video");
}

// Video con solo el C5: escanear, la lista de pilotos, ver uno y sus imagenes; el analizador se queda la placa (con
// el aviso encima del video, y Parar desde ahi) y la pantalla completa
void c5Video() {
    FakeBackend c5;
    MainWindow w(nullptr, {&c5});
    w.show();
    drive::find<QToolButton>(&w, "nav:video")->click();
    QCoreApplication::processEvents();
    auto *video = w.findChild<VideoWidget *>();
    auto *plug = drive::find<QToolButton>(&w, "nav:radios");
    check(drive::find<QPushButton>(&w, "alertConnect")->text().contains(QLatin1String("ESP32-C5")) &&
              video->placeholder().contains(QLatin1String("ESP32-C5")),
          "C5, Video: sin conectar, pide conectar el ESP32-C5 (no el adaptador)");
    // la radio es de todas las secciones: conectar, en el aviso de arriba, y desconectar, en el enchufe de la barra
    check(drive::find<QWidget>(&w, "noAdapter")->isVisible() && !plug->isVisible(),
          "C5: sin conectar, el aviso de arriba conecta y no hay nada que desconectar");
    c5.connectAdapter();
    check(plug->isVisible() && plug->text() == QLatin1String("Receivers") &&
              !drive::find<QWidget>(&w, "noAdapter")->isVisible(),
          "C5: conectado, se puede desconectar (sin aviso)");
    bool inVideo = false;
    for (const auto *b : w.findChildren<QPushButton *>())
        if (b->isVisible() && b->text().contains(QLatin1String("onnect"))) inVideo = true;
    check(!inVideo, "Video: sin boton de conectar ni desconectar");
    check(radiosMenu(w) == QStringList{QStringLiteral("Disconnect ESP32-C5")}, "C5: el menu del enchufe, solo con el");
    check(c5.closes == 0, "abrir el menu del enchufe no desconecta");
    const QSize before = w.size();
    for (const QSize size : {QSize(375, 700), QSize(760, 360), before}) {
        w.resize(size);
        QCoreApplication::processEvents();
        plug->click();
        QWidget *menu = QApplication::activePopupWidget();
        check(menu && !menu->geometry().intersects(QRect(plug->mapToGlobal(QPoint(0, 0)), plug->size())),
              qPrintable(QStringLiteral("el menu no tapa el enchufe (un doble toque pulsaria una linea), a %1 x %2")
                             .arg(size.width())
                             .arg(size.height())));
        if (menu) menu->close();
    }
    radiosMenu(w, "Disconnect ESP32-C5");
    check(c5.closes == 1 && !plug->isVisible() && drive::find<QWidget>(&w, "noAdapter")->isVisible(),
          "Desconectar: cierra el C5 y vuelve el aviso de conectar");
    c5.connectAdapter();
    check(video->placeholder().contains(QLatin1String("ESP32-C5")), "C5, Video: conectado, el ESP32-C5 esta listo");
    check(video->isVisible(), "C5, Video: se ve la seccion");
    check(!drive::find<QComboBox>(&w, "rate")->isVisible(), "C5, Video: sin la velocidad de muestreo (es del RTL)");
    const int scans = c5.scans;
    drive::find<QPushButton>(&w, "scan")->click();
    check(c5.scans == scans + 1, "C5, Video: Escanear se lo pide al C5");
    Pilot p;
    p.freqMHz = 5658;
    p.snrDb = 30;
    p.name = QStringLiteral("R1");
    emit c5.pilotsChanged({p});
    QCoreApplication::processEvents();
    auto *list = drive::find<QListWidget>(&w, "pilots");
    check(list->count() == 1, "C5, Video: el piloto que encontro");
    if (list->count() == 1) emit list->itemClicked(list->item(0));
    check(c5.watched == QVector<double>{5658}, "C5, Video: tocarlo lo ve con el C5");
    RadioStatus st;
    st.open = true;
    st.mode = RadioMode::Watch;
    st.watchMHz = 5658;
    st.locked = true;
    emit c5.statusChanged(st);
    QImage img(720, 576, QImage::Format_RGBX8888);
    img.fill(Qt::white);
    emit c5.frameReady(img, 0);
    QCoreApplication::processEvents();
    check(video->hasLiveFrame(), "C5, Video: su imagen se ve");
    check(enabled(w, Qt::Key_F), "C5, Video: con pantalla completa (F)");
    // el analizador con el C5 viendo video: se queda la placa; encima del video, el aviso con Parar
    auto *channels = w.findChild<ChannelAnalyzer *>();
    drive::start(*channels);
    check(channels->isRunning() && c5.surveys == 1, "C5 viendo video: el analizador mide con el C5");
    auto *stop = drive::find<QPushButton>(&w, "stopAnalysis");
    check(stop->isVisible() && !video->hasLiveFrame(), "C5 viendo video: el aviso del analisis en lugar del video");
    stop->click();
    QCoreApplication::processEvents();
    check(c5.stops == 1 && !channels->isRunning(), "C5: Parar desde Video para el analizador del C5");
}

// Con el RTL y un C5: el video, con la radio elegida (Auto: el RTL; si no abre, el C5). Se elige en Video
void videoReceiver() {
    FakeBackend rtl, c5;
    MainWindow w(&rtl, {&c5});
    w.show();
    go(w, "nav:video");
    auto *box = drive::find<QWidget>(&w, "videoReceiver");
    auto *combo = drive::find<QComboBox>(box, "receiver");
    auto *video = w.findChild<VideoWidget *>();
    // el RTL no esta enchufado: el video, con el C5, sin dialogo de error
    drive::find<QPushButton>(&w, "alertConnect")->click();
    emit rtl.opened(false, QStringLiteral("no RTL8812BU"));
    c5.connectAdapter();
    QCoreApplication::processEvents();
    check(w.findChildren<QMessageBox *>().isEmpty(), "sin RTL y con C5: sin dialogo de error del adaptador");
    check(video->placeholder().contains(QLatin1String("ESP32-C5")), "sin RTL enchufado: el video, con el C5");
    check(!box->isVisible(), "solo el C5 abierto: no se elige la radio del video");
    drive::find<QPushButton>(&w, "scan")->click();
    check(c5.scans == 1 && rtl.scans == 0, "sin RTL: Escanear, con el C5");
    // se abre el RTL: en Auto, el video pasa a el
    rtl.connectAdapter();
    check(box->isVisible(), "con los dos abiertos: se elige la radio del video");
    check(video->placeholder().contains(QLatin1String("Adapter")), "Auto con los dos: el video, con el RTL");
    // elegir el C5: tocar un piloto lo ve con el
    combo->setCurrentIndex(combo->findText(QStringLiteral("ESP32-C5")));
    check(appSettings().value("video/receiver").toInt() == int(receivers::Prefer::Esp32c5),
          "la radio del video se guarda");
    Pilot p;
    p.freqMHz = 5658;
    p.snrDb = 30;
    emit c5.pilotsChanged({p});
    auto *list = drive::find<QListWidget>(&w, "pilots");
    if (list->count() == 1) emit list->itemClicked(list->item(0));
    check(c5.watched == QVector<double>{5658} && rtl.watched.isEmpty(), "forzado al C5: un piloto se ve con el C5");
    RadioStatus st;
    st.open = true;
    st.mode = RadioMode::Watch;
    st.watchMHz = 5658;
    emit c5.statusChanged(st);
    QImage img(720, 576, QImage::Format_RGBX8888);
    img.fill(Qt::white);
    emit rtl.frameReady(img, 0);
    QCoreApplication::processEvents();
    check(!video->hasLiveFrame(), "viendo con el C5: lo que mande el RTL no se pinta");
    emit c5.frameReady(img, 0);
    QCoreApplication::processEvents();
    check(video->hasLiveFrame(), "viendo con el C5: su imagen se ve");
    // el analizador de 5,8 mide con el RTL y el video del C5 sigue
    auto *channels = w.findChild<ChannelAnalyzer *>();
    drive::start(*channels);
    check(rtl.surveys == 1 && c5.surveys == 0 && !drive::find<QWidget>(&w, "busy")->isVisible(),
          "video con el C5: el analisis, con el RTL, y el video sigue");
    drive::stop(*channels);
    QCoreApplication::processEvents();
    // volver a Auto: el C5 deja de ver y el video pasa al RTL
    combo->setCurrentIndex(0);
    check(c5.videoStops == 1 && video->placeholder().contains(QLatin1String("Adapter")),
          "de vuelta a Auto: el C5 para y el video, con el RTL");
}

// Varias radios abiertas y Ver > Mosaico: la imagen de cada una a la vez (con dos, lado a lado). El panel de la
// izquierda manda en la que se toca (resaltada); las demas siguen con lo suyo
void mosaic() {
    appSettings().remove("video/mosaic");
    appSettings().remove("video/receiver");
    FakeBackend rtl, c5;
    MainWindow w(&rtl, {&c5});
    w.resize(1280, 760);
    w.show();
    go(w, "nav:video");
    rtl.connectAdapter();
    c5.connectAdapter();
    const auto views = [&w] {
        QCoreApplication::processEvents();
        w.grab();  // coloca las imagenes
        QList<VideoWidget *> shown;
        for (VideoWidget *v : w.findChildren<VideoWidget *>())
            if (v->isVisible()) shown << v;
        // en orden de lectura
        std::sort(shown.begin(), shown.end(), [](VideoWidget *a, VideoWidget *b) {
            const QPoint pa = a->mapToGlobal(QPoint()), pb = b->mapToGlobal(QPoint());
            return pa.y() != pb.y() ? pa.y() < pb.y() : pa.x() < pb.x();
        });
        return shown;
    };
    auto *main = drive::find<VideoWidget>(&w, "video");
    check(views().size() == 1, "mosaico: por defecto, una sola imagen");
    auto *act = drive::find<QAction>(&w, "mosaic");
    act->trigger();
    check(appSettings().value("video/mosaic").toBool(), "mosaico: se guarda");
    auto shown = views();
    // lado a lado o una encima de otra segun la forma de la zona (mosaic_layout_test); aqui, la pantalla offscreen
    // no deja pasar de ~800 px de ancho. Con un lado impar, una sale 1 px mayor (no se pierden pixeles; en la CI la
    // zona mide 741 de alto: 368 y 369)
    const auto alike = [](QSize a, QSize b) {
        return qAbs(a.width() - b.width()) <= 1 && qAbs(a.height() - b.height()) <= 1;
    };
    check(shown.size() == 2 && alike(shown[0]->size(), shown[1]->size()) &&
              !QRect(shown[0]->mapToGlobal(QPoint()), shown[0]->size())
                   .intersects(QRect(shown[1]->mapToGlobal(QPoint()), shown[1]->size())),
          "mosaico con el RTL y un C5: dos imagenes iguales, sin pisarse");
    check(shown.size() == 2 && shown[0] == main, "mosaico: la radio que se controla (Auto: el RTL), en su sitio");
    check(!drive::find<QWidget>(&w, "videoReceiver")->isVisible(),
          "mosaico: la radio no se elige en el lateral (se toca su imagen)");
    Pilot r1, f4;
    r1.freqMHz = 5658;
    r1.snrDb = 30;
    f4.freqMHz = 5800;
    f4.snrDb = 25;
    emit rtl.pilotsChanged({r1, f4});
    auto *list = drive::find<QListWidget>(&w, "pilots");
    if (list->count() == 2) emit list->itemClicked(list->item(0));
    check(rtl.watched == QVector<double>{5658} && c5.watched.isEmpty(), "mosaico: un piloto, con la que se controla");
    RadioStatus st;
    st.open = true;
    st.mode = RadioMode::Watch;
    st.watchMHz = 5658;
    emit rtl.statusChanged(st);
    QImage img(720, 576, QImage::Format_RGBX8888);
    img.fill(Qt::white);
    if (shown.size() < 2) return;
    VideoWidget *tile = shown[1];
    emit c5.frameReady(img, 0);
    QCoreApplication::processEvents();
    check(tile->hasLiveFrame() && !main->hasLiveFrame(), "mosaico: la imagen del C5, en la suya");
    emit rtl.frameReady(img, 0);
    QCoreApplication::processEvents();
    check(main->hasLiveFrame(), "mosaico: la del RTL, en la suya");
    QTest::mouseClick(tile, Qt::LeftButton);
    shown = views();
    check(rtl.videoStops == 0, "mosaico: tocar la otra imagen no para lo que se veia");
    check(shown.size() == 2 && shown[1] == main, "mosaico: la tocada pasa a controlarse, sin moverse de sitio");
    if (list->count() == 2) emit list->itemClicked(list->item(1));
    check(c5.watched == QVector<double>{5800} && rtl.watched == QVector<double>{5658},
          "mosaico: el piloto siguiente, con la tocada (el C5)");
    if (shown.size() < 2) return;
    emit rtl.frameReady(img, 0);
    QCoreApplication::processEvents();
    check(shown[0]->hasLiveFrame() && shown[0] != main, "mosaico: el RTL sigue viendose, en su sitio");
    // un analisis toma la radio que no se controla: su imagen se va y vuelve al parar
    auto *channels = w.findChild<ChannelAnalyzer *>();
    drive::start(*channels);
    check(rtl.surveys == 1 && c5.surveys == 0 && c5.videoStops == 0 && views().size() == 1,
          "mosaico: el analisis, con la que no se controla; su imagen se quita");
    drive::stop(*channels);
    QCoreApplication::processEvents();
    check(views().size() == 2, "mosaico: al parar el analisis, vuelve su imagen");
    act->trigger();
    check(views().size() == 1 && rtl.videoStops == 1 && c5.videoStops == 0,
          "sin mosaico: una imagen; la radio que no se controla deja de ver");
    appSettings().remove("video/mosaic");
    appSettings().remove("video/receiver");
}

// Aviso de sintonia desplazada (src/tuning_hint.h): sale encima del video, sintoniza o se ignora
void tuningHint() {
    FakeBackend b;
    MainWindow w(&b);
    w.show();
    b.connectAdapter();
    go(w, "nav:video");
    auto *hint = drive::find<QWidget>(&w, "tuningHint");
    const auto text = [&] { return drive::find<QLabel>(hint, "tuningText")->text(); };
    b.watching(5800, 20, 0.5);
    check(!hint->isVisible(), "bien sintonizado: sin aviso de sintonia");
    b.watching(5800, 4, 5.5);
    check(!hint->isVisible(), "VTX desplazado menos de 5 s: sin aviso");
    b.watching(5800, 2, 5.5);
    w.grab();  // coloca la ventana
    const auto *video = w.findChild<VideoWidget *>();
    const auto top = [&w](const QWidget *c) { return c->mapTo(&w, QPoint(0, 0)).y(); };
    check(hint->isVisible() && text().contains(QStringLiteral("5806")) && text().contains(QStringLiteral("5800")),
          "VTX desplazado 5 s: el aviso dice donde esta y lo sintonizado");
    check(b.watched.isEmpty(), "el aviso no sintoniza por su cuenta");
    const auto *heat = hint->findChild<QLabel *>(QStringLiteral("tuningHeat"));
    check(heat && heat->isVisible() && !heat->pixmap().isNull() && text().contains(QStringLiteral("overheating")),
          "el aviso dice, con un termometro, que puede ser el VTX caliente");
    check(top(hint) + hint->height() <= top(video), "encima del video, sin taparlo");
    w.toggleFullScreen();
    check(!hint->isVisible(), "en pantalla completa, solo el video");
    w.toggleFullScreen();
    check(hint->isVisible(), "al salir de pantalla completa, vuelve el aviso");

    drive::find<QPushButton>(hint, "tuneToVtx")->click();
    check(!b.watched.isEmpty() && std::abs(b.watched.last() - 5805.5) < 0.01, "Sintonizar: donde esta el VTX");
    b.watching(5805.5, 10, 0.1);
    check(!hint->isVisible(), "y ya sintonizado, el aviso se va");

    b.watching(5740, 6, -4);
    check(hint->isVisible() && text().contains(QStringLiteral("5736")), "VTX por debajo: tambien avisa");
    b.watched.clear();
    drive::find<QPushButton>(hint, "ignoreTuning")->click();
    check(!hint->isVisible() && b.watched.isEmpty(), "Ignorar: quita el aviso sin sintonizar");
    b.watching(5740, 10, -4);
    check(!hint->isVisible(), "y no vuelve en ese canal");

    b.watching(5800, 6, 5.5);
    const bool shown = hint->isVisible();
    b.watching(5800, 0, std::nullopt);
    check(shown && !hint->isVisible(), "sin imagen: se va el aviso");
    b.watching(5800, 6, 5.5);
    RadioStatus idle;
    idle.open = true;
    idle.mode = RadioMode::Idle;
    emit b.statusChanged(idle);
    check(!hint->isVisible(), "al parar: se va el aviso");
    b.watching(5800, 6, 5.5);
    emit b.lost(QStringLiteral("desconectado"));
    check(!hint->isVisible(), "adaptador desconectado: se va el aviso");
}
}  // namespace

// Version web: al enchufar una placa ya autorizada (el navegador lo avisa), se conecta sola, como al abrir la pagina
// (con "Conectar al abrir"); no si ya esta conectada o conectandose
void boardPlugged() {
    appSettings().setValue("autoConnect", true);
    {
        FakeBackend b;
        MainWindow w(&b);
        w.boardPlugged();
        check(b.opens == 1, "placa enchufada: conecta");
        w.boardPlugged();
        check(b.opens == 1, "placa enchufada: conectando, no se repite");
        b.connectAdapter();
        w.boardPlugged();
        check(b.opens == 1, "placa enchufada: ya conectada, nada");
        emit b.lost(QStringLiteral("ESP32-C5 disconnected"));
        w.boardPlugged();
        check(b.opens == 2, "placa enchufada: tras perderla, conecta otra vez");
    }
    appSettings().setValue("autoConnect", false);
    {
        FakeBackend b;
        MainWindow w(&b);
        w.boardPlugged();
        check(b.opens == 0, "placa enchufada: sin Conectar al abrir, nada");
    }
    appSettings().remove("autoConnect");
}

// Version web: si hay una carrera (en marcha o esperando a los pilotos) se pasa a la pagina, para que el aviso de
// version nueva espere; aqui, la ventana lo dice al empezar y al acabar
void racing() {
    FakeBackend b;
    MainWindow w(&b);
    w.startup(false, 0, false);
    b.connectAdapter();
    QList<bool> said;
    QObject::connect(&w, &MainWindow::racingChanged, [&said](bool on) { said << on; });
    auto *channels = w.findChild<ChannelAnalyzer *>();
    drive::setPinned(*channels, {QStringLiteral("R1")});
    drive::start(*channels);
    drive::setRace(*channels, true);
    drive::setRace(*channels, false);
    check(said == QList<bool>{true, false}, "carrera: la ventana avisa al empezar y al acabar");
}

// el dialogo de novedades abierto (no modal: es una ventana aparte), o nada
QWidget *notesDialog() {
    for (QWidget *t : QApplication::topLevelWidgets())
        if (t->objectName() == QLatin1String("updateNotesDialog") && t->isVisible()) return t;
    return nullptr;
}

// Version nueva (src/update_check.h la busca en GitHub): un aviso de lado a lado, como en la web, con Novedades (el
// texto de la release), Descargar (la pagina de la release) y Mas tarde (hasta que haya otra). En carrera y en
// pantalla completa no se ve
void updateBanner() {
    UrlCatcher urls;
    QDesktopServices::setUrlHandler(QStringLiteral("https"), &urls, "open");
    FakeBackend b;
    MainWindow w(&b);
    w.startup(false, 0, false);
    b.connectAdapter();
    w.show();
    auto *banner = drive::find<QWidget>(&w, "updateBanner");
    auto *text = drive::find<QLabel>(&w, "updateText");
    auto *now = drive::find<QPushButton>(&w, "updateNow");
    check(!banner->isVisible(), "version nueva: sin ella, sin aviso");
    w.offerUpdate(QStringLiteral("0.20.0"), QStringLiteral("## Changes\n- Max hold button"), false);
    QCoreApplication::processEvents();
    check(banner->isVisible() && banner->width() == w.width() && text->text().contains(QStringLiteral("0.20.0")),
          "version nueva: aviso de lado a lado con la version");
    drive::find<QPushButton>(&w, "updateNotes")->click();
    QWidget *notes = notesDialog();
    auto *browser = notes ? notes->findChild<QTextBrowser *>() : nullptr;
    check(browser && browser->toPlainText().contains(QStringLiteral("Max hold button")) &&
              !browser->toPlainText().contains(QStringLiteral("##")),
          "version nueva: Novedades las ensena (el Markdown, ya formateado)");
    if (notes) notes->close();
    drive::find<QPushButton>(&w, "updateLater")->click();
    check(!banner->isVisible(), "version nueva: Mas tarde lo quita");
    w.offerUpdate(QStringLiteral("0.20.1"), QString(), false);
    check(banner->isVisible() && text->text().contains(QStringLiteral("0.20.1")), "version nueva: otra, otra vez");
    check(!drive::find<QPushButton>(&w, "updateNotes")->isVisible(), "version nueva: sin novedades, sin su boton");

    auto *channels = w.findChild<ChannelAnalyzer *>();
    drive::setPinned(*channels, {QStringLiteral("R1")});
    drive::start(*channels);
    drive::setRace(*channels, true);
    check(!banner->isVisible(), "version nueva: en carrera no se ve");
    drive::setRace(*channels, false);
    check(banner->isVisible(), "version nueva: al acabar la carrera, otra vez");
    drive::stop(*channels);
    w.toggleFullScreen();
    check(!banner->isVisible(), "version nueva: en pantalla completa no se ve");
    w.toggleFullScreen();
    check(banner->isVisible(), "version nueva: al salir de pantalla completa, otra vez");

    // sin poder instalarse sola (compilacion de desarrollo, instalada en el sistema): Descargar
    int asked = 0;
    QObject::connect(&w, &MainWindow::updateRequested, [&asked] { asked++; });
    now->click();
    const QUrl release(QStringLiteral("https://github.com/Pwn3dP4nd4/FPV-PitScope/releases/latest"));
    check(urls.opened == QList<QUrl>{release} && asked == 0, "version nueva: Descargar abre la pagina de la release");
    check(!banner->isVisible(), "version nueva: tras Descargar, sin aviso");
    // ya descargada y lista (src/self_update.h): Actualizar la pone y vuelve a abrir la app
    w.offerUpdate(QStringLiteral("0.20.2"), QString(), true);
    check(banner->isVisible() && now->text() != QLatin1String("Download"), "version lista: el boton es Actualizar");
    now->click();
    check(asked == 1 && urls.opened.size() == 1, "version lista: Actualizar la pide (sin abrir el navegador)");
    QDesktopServices::unsetUrlHandler(QStringLiteral("https"));
}

// Al actualizarse, con la ventana ya cerrada: que version, en que paso va y la barra (main.cpp la ensena en la version
// vieja y, hasta que abre su ventana, en la nueva)
void updateProgress() {
    UpdateProgress p(QStringLiteral("0.22.0"));
    p.show();
    auto *step = drive::find<QLabel>(&p, "updateStep");
    auto *bar = drive::find<QProgressBar>(&p, "updateBar");
    check(p.isVisible() && drive::find<QLabel>(&p, "updateTitle")->text().contains(QStringLiteral("0.22.0")),
          "actualizando: dice a que version");
    check(bar->value() == bar->minimum(), "actualizando: la barra empieza vacia");
    const QString installing = step->text();
    p.setInstalled(20, 80);
    check(bar->value() * 4 == bar->maximum() && step->text() == installing, "actualizando: la barra avanza");
    p.setOpening();
    check(bar->value() == bar->maximum() && !step->text().isEmpty() && step->text() != installing,
          "actualizando: instalada, dice que se esta abriendo");
}

// Opciones > Buscar versiones nuevas: marcada por defecto, se guarda y lo avisa (main.cpp para o sigue)
void checkUpdatesOption() {
    FakeBackend b;
    MainWindow w(&b);
    auto *act = w.findChild<QAction *>(QStringLiteral("checkUpdates"));
    check(act && act->isCheckable() && act->isChecked() && w.checkUpdates() && !act->text().isEmpty(),
          "buscar versiones: en Opciones, marcada por defecto");
    QList<bool> said;
    QObject::connect(&w, &MainWindow::checkUpdatesChanged, [&said](bool on) { said << on; });
    if (act) act->trigger();
    check(said == QList<bool>{false} && !w.checkUpdates() && !appSettings().value("checkUpdates", true).toBool(),
          "buscar versiones: desmarcada, lo avisa y se guarda");
    MainWindow again(&b);
    check(!again.checkUpdates(), "buscar versiones: al volver a abrir, sigue desmarcada");
    if (act) act->trigger();
}

// El canal manual de Video: las bandas y sus canales a la vista, y si es analogico o HDZero. Un clic en un canal lo
// ve; con HDZero, con su decodificador, y solo en los canales que usa HDZero
void manualChannel() {
    FakeBackend b;
    MainWindow w(&b);
    w.show();
    const auto button = [&w](const char *name) { return drive::find<QAbstractButton>(&w, name); };
    check(!button("manual:R1")->isEnabled(), "canal manual: sin adaptador, apagado");
    b.connectAdapter();
    go(w, "nav:video");
    w.grab();  // coloca la ventana
    bool all = true;
    for (const char *band : {"R", "F", "E", "A", "B", "L"})
        for (int i = 1; i <= 8; i++) {
            const QString name = QStringLiteral("manual:%1%2").arg(QLatin1String(band)).arg(i);
            const QAbstractButton *c = button(qPrintable(name));
            all = all && c->isVisible() && c->isEnabled();
        }
    check(all && !button("manualBand:R")->isVisible(), "canal manual: las 6 bandas y sus 8 canales, a la vista");
    check(button("manual:R1")->toolTip().contains(QLatin1String("5658")), "canal manual: su MHz, en el canal");
    check(button("manualAnalog")->isChecked() && !button("manualHdzero")->isChecked(), "canal manual: analogico");
    button("manual:F4")->click();
    check(b.watched == QVector<double>{5800.0} && b.watchedHdz.isEmpty(), "canal manual: clic en F4, se ve en 5800");
    // la radio dice que lo ve: el canal queda marcado
    RadioStatus s;
    s.open = true;
    s.mode = RadioMode::Watch;
    s.watchMHz = 5800;
    emit b.statusChanged(s);
    check(button("manual:F4")->isChecked() && !button("manual:R1")->isChecked(), "canal manual: F4, marcado");
    // HDZero: lo que se ve pasa a HDZero en el mismo canal; los canales que HDZero no usa, apagados
    button("manualHdzero")->click();
    check(b.watchedHdz == QVector<double>{5800.0}, "canal manual: HDZero, el mismo canal (F4) con su decodificador");
    check(!button("manual:A1")->isEnabled() && !button("manual:F3")->isEnabled() &&
              button("manual:R3")->isEnabled() && button("manual:L1")->isEnabled() && button("manual:E1")->isEnabled(),
          "canal manual: con HDZero, solo sus canales (R, L, E1, F1, F2, F4)");
    button("manual:R1")->click();
    check(b.watchedHdz == (QVector<double>{5800.0, 5658.0}) && b.watched.size() == 1,
          "canal manual: HDZero en R1, en 5658");
    // sin piloto en la lista (no se ha escaneado): busca la imagen de HDZero, y lo dice
    s.watchMHz = 5658;
    s.msps = 40;
    s.hdzero = true;
    emit b.statusChanged(s);
    const QString wait = w.findChild<VideoWidget *>()->placeholder();
    check(wait.contains(QLatin1String("HDZero")) && wait.contains(QLatin1String("R1")),
          qPrintable(QStringLiteral("canal manual: HDZero sin escanear, busca su imagen (%1)").arg(wait)));
    check(button("manual:R1")->isChecked() && button("manualHdzero")->isChecked(), "canal manual: R1 HDZero, marcado");
    // y otra vez analogico, en el mismo canal
    button("manualAnalog")->click();
    check(b.watched == (QVector<double>{5800.0, 5658.0}), "canal manual: analogico otra vez, en R1");
    s.hdzero = false;
    emit b.statusChanged(s);
    check(button("manualAnalog")->isChecked() && button("manual:A1")->isEnabled(), "canal manual: analogico, todos");
    // viendo un piloto entre varios canales (5769: R4, A6 o B3): marcados los tres, como "R4/A6/B3" en la lista
    s.watchMHz = 5769;
    emit b.statusChanged(s);
    check(button("manual:R4")->isChecked() && button("manual:A6")->isChecked() && button("manual:B3")->isChecked() &&
              !button("manual:R1")->isChecked(),
          "canal manual: entre R4, A6 y B3, los tres marcados");
}

// En un movil (la web, en vertical), el canal manual mas bajo: las bandas como pestanas, en la del canal que se ve, y
// debajo los 8 canales de la elegida
void manualChannelOnPhone() {
    FakeBackend rtl;
    MainWindow w(&rtl, {}, MainWindow::Connect::PerRadio);
    w.show();
    w.setWindowState(Qt::WindowNoState);
    w.resize(375, 800);
    drive::find<QPushButton>(&w, "alertConnect")->click();
    rtl.connectAdapter();
    go(w, "nav:video");
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    const auto button = [&w](const char *name) { return drive::find<QAbstractButton>(&w, name); };
    RadioStatus s;
    s.open = true;
    s.mode = RadioMode::Watch;
    s.watchMHz = 5769;  // R4, A6 o B3
    emit rtl.statusChanged(s);
    check(button("manualBand:R")->isVisible() && button("manualBand:R")->isChecked() &&
              button("manual:R4")->isVisible() && button("manual:R4")->isChecked() && !button("manual:F1")->isVisible(),
          "canal manual en un movil: las bandas como pestanas, en R (R4/A6/B3)");
    button("manualBand:F")->click();
    check(button("manual:F1")->isVisible() && !button("manual:R1")->isVisible(),
          "canal manual en un movil: la pestana F");
    button("manual:F2")->click();
    check(rtl.watched.value(rtl.watched.size() - 1) == 5760.0, "canal manual en un movil: F2, se ve en 5760");
}

// Fijar canales en la lista de pilotos: clic derecho en un canal (o arrastrarlo a la lista), y salen arriba, con su
// tipo, antes de los del escaneo. Un clic lo ve; se recuerdan; clic derecho en su tarjeta, se quitan
void pinnedChannels() {
    appSettings().remove("video/pinnedChannels");
    Pilot fm;
    fm.freqMHz = 5769.4;
    fm.snrDb = 25;
    const auto title = [](QListWidget *l, int i) { return l->item(i)->data(PilotDelegate::TitleRole).toString(); };
    const auto detail = [](QListWidget *l, int i) { return l->item(i)->data(PilotDelegate::DetailRole).toString(); };
    {
        FakeBackend b;
        MainWindow w(&b);
        w.show();
        b.connectAdapter();
        go(w, "nav:video");
        w.grab();
        const auto button = [&w](const char *name) { return drive::find<QAbstractButton>(&w, name); };
        auto *list = drive::find<QListWidget>(&w, "pilots");
        check(list->count() == 0, "fijar: al principio, nada en la lista");
        button("manualHdzero")->click();
        QMenu *m = drive::contextMenu(button("manual:R1"), QPoint(5, 5));
        QAction *pin = m ? m->findChild<QAction *>(QStringLiteral("pinChannel")) : nullptr;
        check(pin && pin->text().contains(QLatin1String("R1")), "fijar: clic derecho en R1, Fijar en la lista");
        if (pin) drive::pick(m, pin);
        check(list->count() == 1 && title(list, 0) == QLatin1String("R1") &&
                  detail(list, 0).contains(QLatin1String("HDZero")) && detail(list, 0).contains(QLatin1String("5658")),
              "fijar: R1 HDZero, en la lista");
        emit b.pilotsChanged({fm});
        check(list->count() == 2 && title(list, 0) == QLatin1String("R1"),
              "fijar: los fijados, antes que los del escaneo");
        emit list->itemClicked(list->item(0));
        check(b.watchedHdz.value(b.watchedHdz.size() - 1) == 5658, "fijar: clic en R1 fijado, lo ve con HDZero");
        // arrastrar F4 (analogico) a la lista
        auto *mime = new QMimeData;
        mime->setData(QLatin1String(ChannelPicker::kMime), QByteArrayLiteral("F4"));
        const QPointF at = list->viewport()->rect().center();
        // con QPointF: el Qt 6.12 de Arch ya lo tiene (y avisa de que el de QPoint queda obsoleto); el de la CI
        // (Ubuntu, mas viejo) solo tiene el de QPoint
#if QT_VERSION >= QT_VERSION_CHECK(6, 12, 0)
        QDragEnterEvent enter(at, Qt::CopyAction, mime, Qt::LeftButton, Qt::NoModifier);
#else
        QDragEnterEvent enter(at.toPoint(), Qt::CopyAction, mime, Qt::LeftButton, Qt::NoModifier);
#endif
        QApplication::sendEvent(list->viewport(), &enter);
        QDropEvent drop(at, Qt::CopyAction, mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(list->viewport(), &drop);
        delete mime;
        check(enter.isAccepted() && list->count() == 3 && title(list, 1) == QLatin1String("F4") &&
                  !detail(list, 1).contains(QLatin1String("HDZero")),
              "fijar: F4 arrastrado a la lista, analogico, detras de R1");
    }
    {
        // se recuerdan; clic derecho en su tarjeta: quitarlo
        FakeBackend b;
        MainWindow w(&b);
        w.show();
        b.connectAdapter();
        go(w, "nav:video");
        w.grab();
        auto *list = drive::find<QListWidget>(&w, "pilots");
        check(list->count() == 2 && title(list, 0) == QLatin1String("R1") && title(list, 1) == QLatin1String("F4"),
              "fijar: al volver a abrir, siguen");
        QMenu *m = drive::contextMenu(list->viewport(), list->visualItemRect(list->item(0)).center());
        QAction *unpin = m ? m->findChild<QAction *>(QStringLiteral("unpinChannel")) : nullptr;
        check(unpin != nullptr, "fijar: clic derecho en su tarjeta, Quitar de la lista");
        if (unpin) drive::pick(m, unpin);
        check(list->count() == 1 && title(list, 0) == QLatin1String("F4"), "fijar: R1 quitado");
    }
    appSettings().remove("video/pinnedChannels");
}

// La tarjeta de lo que se ve, resaltada (y solo esa), venga de un clic en la lista o del canal manual; al parar, ninguna
void watchedCard() {
    appSettings().setValue("video/pinnedChannels", QStringList{QStringLiteral("F4")});
    FakeBackend b;
    MainWindow w(&b);
    w.show();
    b.connectAdapter();
    go(w, "nav:video");
    Pilot fm;
    fm.freqMHz = 5769.4;
    fm.snrDb = 25;
    emit b.pilotsChanged({fm});
    auto *list = drive::find<QListWidget>(&w, "pilots");
    const auto watched = [list] {
        QStringList out;
        for (int i = 0; i < list->count(); i++)
            if (list->item(i)->data(PilotDelegate::WatchingRole).toBool())
                out << list->item(i)->data(PilotDelegate::TitleRole).toString();
        return out.join(QLatin1Char(','));
    };
    check(watched().isEmpty(), "resaltado: sin ver nada, ninguna tarjeta");
    RadioStatus s;
    s.open = true;
    s.mode = RadioMode::Watch;
    s.watchMHz = 5769.4;
    emit b.statusChanged(s);
    check(watched() == QLatin1String("R4/B3"),
          qPrintable(QStringLiteral("resaltado: el piloto que se ve (%1)").arg(watched())));
    s.watchMHz = 5800;  // F4, fijado, desde el canal manual
    emit b.statusChanged(s);
    check(watched() == QLatin1String("F4"), qPrintable(QStringLiteral("resaltado: F4 fijado, solo el (%1)")
                                                           .arg(watched())));
    emit b.pilotsChanged({fm});  // un escaneo nuevo rehace la lista
    check(watched() == QLatin1String("F4"), "resaltado: sigue al rehacerse la lista");
    s.mode = RadioMode::Idle;
    s.watchMHz = 0;
    emit b.statusChanged(s);
    check(watched().isEmpty(), "resaltado: al parar, ninguna");
    appSettings().remove("video/pinnedChannels");
}

int main(int argc, char **argv) {
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    QApplication app(argc, argv);
    const QString ini = QDir::tempPath() + QStringLiteral("/main_window_test");
    QDir(ini).removeRecursively();
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, ini);
    qRegisterMetaType<SurveyData>();
    qRegisterMetaType<RadioStatus>();
    {
        FakeBackend b;
        MainWindow w(&b);
        w.show();
        check(w.findChild<ChannelAnalyzer *>()->isVisible() && !w.findChild<VideoWidget *>()->isVisible(),
              "al abrir: Canales 5,8");
        // sin adaptador: un aviso de lado a lado, arriba, en todas las secciones
        auto *alert = drive::find<QWidget>(&w, "noAdapter");
        const auto top = [&w](const QWidget *c) { return c->mapTo(&w, QPoint(0, 0)).y(); };
        QCoreApplication::processEvents();
        check(alert->isVisible() && alert->width() == w.width() &&
                  top(alert) + alert->height() <= top(drive::find<QWidget>(&w, "nav")),
              "sin adaptador: aviso de lado a lado, encima de la barra y la pagina");
        go(w, "nav:elrs");
        check(alert->isVisible(), "sin adaptador: tambien en los analizadores");
        // antes de medir, sin la tarjeta del Lua al lado (solo se veia dentro del area de desplazamiento)
        w.resize(1280, 760);
        w.grab();  // coloca la ventana
        const auto *list = drive::find<QTreeWidget>(&w, "detected");
        check(list->height() >= 100 && list->parentWidget()->rect().contains(list->geometry()),
              "ELRS sin medir: la lista de En el aire cabe en su tarjeta");
        {
            // apagado, el icono no es del color de encima del azul (blanco: en el tema claro no se veia)
            const auto *off = drive::find<QPushButton>(w.findChild<ElrsAnalyzer *>(), "start");
            const QImage icon = off->icon().pixmap(off->iconSize()).toImage();
            const QColor ink = icon.pixelColor(icon.width() / 2, icon.height() / 2);
            check(!off->isEnabled() && ink.alpha() > 0 &&
                      std::abs(ink.lightness() - QApplication::palette().color(QPalette::Window).lightness()) > 60,
                  "sin adaptador: el icono de Empezar, apagado, se distingue del fondo");
        }
        w.toggleFullScreen();
        check(!alert->isVisible(), "sin adaptador: en pantalla completa, solo el video");
        w.toggleFullScreen();
        check(alert->isVisible(), "sin adaptador: al salir de pantalla completa, vuelve");
        drive::find<QPushButton>(&w, "alertConnect")->click();
        check(b.opens == 1 && !alert->isVisible(), "su boton conecta, y conectando no hay aviso");
        b.connectAdapter();
        check(!alert->isVisible(), "conectado: sin aviso");
        check(top(drive::find<QToolButton>(&w, "nav:channels")) < top(drive::find<QToolButton>(&w, "nav:elrs")) &&
                  top(drive::find<QToolButton>(&w, "nav:elrs")) < top(drive::find<QToolButton>(&w, "nav:video")),
              "la barra: Canales 5,8, ELRS y, al final, Video");
        auto *video = w.findChild<VideoWidget *>();
        auto *channels = w.findChild<ChannelAnalyzer *>();
        auto *elrs = w.findChild<ElrsAnalyzer *>();
        auto *pilots = drive::find<QListWidget>(&w, "pilots");
        auto *busy = drive::find<QWidget>(&w, "busy");
        check(video->isVisible() && pilots->isVisible() && !channels->isVisible() && !elrs->isVisible(),
              "tras la pantalla completa: Video, con los pilotos");
        go(w, "nav:elrs");
        check(elrs->isVisible() && elrs->window() == &w && !video->isVisible() && !pilots->isVisible(),
              "ELRS: en la misma ventana, sin el panel de los pilotos");
        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(elrs, &esc);
        check(elrs->isVisible(), "ELRS: Escape no la esconde");
        check(!enabled(w, Qt::Key_S) && !enabled(w, Qt::Key_R) && !enabled(w, Qt::Key_F),
              "fuera de Video, los atajos de una letra no actuan");
        go(w, "nav:channels");
        check(channels->isVisible() && channels->window() == &w && !elrs->isVisible(), "Canales 5,8: en la misma ventana");
        go(w, "nav:video");
        check(video->isVisible() && enabled(w, Qt::Key_S) && enabled(w, Qt::Key_F), "Video: los atajos, otra vez");

        // los botones de empezar y parar, como los de la barra; el icono dice lo mismo que el texto
        const auto *navBtn = drive::find<QToolButton>(&w, "nav:elrs");
        const auto image = [](const QAbstractButton *btn) { return btn->icon().pixmap(btn->iconSize()).toImage(); };
        const auto likeNav = [&](const QAbstractButton *btn) {
            return btn->height() == navBtn->height() && btn->iconSize() == navBtn->iconSize() && !btn->icon().isNull();
        };
        go(w, "nav:channels");
        w.grab();  // coloca la ventana
        bool same = likeNav(drive::find<QPushButton>(channels, "start"));
        go(w, "nav:elrs");
        w.grab();
        const auto *startBtn = drive::find<QPushButton>(elrs, "start");
        same &= likeNav(startBtn);
        const QImage startIcon = image(startBtn);
        drive::start(*elrs);
        const QImage stopIcon = image(startBtn);
        go(w, "nav:video");
        w.grab();
        same &= likeNav(drive::find<QPushButton>(&w, "stopAnalysis"));
        drive::stop(*elrs);
        QCoreApplication::processEvents();
        check(same, "Empezar, Parar y Parar el analisis: alto e icono como los de la barra");
        check(stopIcon != startIcon && image(startBtn) == startIcon, "el icono cambia al empezar y vuelve al parar");
        // y no cambia de tamano al empezar ni al parar (movia lo de al lado), en ninguno de los dos
        const auto steady = [&](auto &page, const char *section) {
            go(w, section);
            auto *btn = drive::find<QPushButton>(&page, "start");
            // con la ventana a la vista, Qt recoloca en el siguiente ciclo de eventos (grab() no lo hace)
            QCoreApplication::processEvents();
            const QSize stopped = btn->size();
            drive::start(page);
            QCoreApplication::processEvents();
            const QSize running = btn->size();
            drive::stop(page);
            QCoreApplication::processEvents();
            return running == stopped && btn->size() == stopped;
        };
        const bool steadyElrs = steady(*elrs, "nav:elrs"), steadyChannels = steady(*channels, "nav:channels");
        check(steadyElrs && steadyChannels, "Empezar y Parar ocupan lo mismo");
        b.stops = 0;

        // el analisis sigue al cambiar de seccion, y desde Video se puede parar
        go(w, "nav:elrs");
        drive::start(*elrs);
        go(w, "nav:video");
        check(elrs->isRunning() && busy->isVisible(), "cambiar de seccion no para el analisis; Video lo explica");
        check(drive::find<QToolButton>(&w, "nav:elrs")->toolTip().contains(QStringLiteral("measuring")) &&
                  !drive::find<QToolButton>(&w, "nav:channels")->toolTip().contains(QStringLiteral("measuring")),
              "la barra marca cual esta midiendo");
        drive::find<QPushButton>(&w, "stopAnalysis")->click();
        QCoreApplication::processEvents();
        check(!elrs->isRunning() && b.stops == 1 && !busy->isVisible() && pilots->isEnabled(),
              "Parar analisis en Video: para, y vuelve el panel");
        check(!drive::find<QToolButton>(&w, "nav:elrs")->toolTip().contains(QStringLiteral("measuring")),
              "parado: la barra ya no lo marca");

        // el barrido es uno: el que empieza se lo queda, con su propia media
        drive::start(*elrs);
        b.memory = 5;  // la que ha pedido el de ELRS
        drive::start(*channels);
        check(channels->isRunning() && !elrs->isRunning(), "empezar el de 5,8 para el de ELRS");
        check(b.memoryAtStart == 60, "el de 5,8 empieza con su media (60 s), no con la de ELRS");
        check(drive::find<QToolButton>(&w, "nav:channels")->toolTip().contains(QStringLiteral("measuring")) &&
                  !drive::find<QToolButton>(&w, "nav:elrs")->toolTip().contains(QStringLiteral("measuring")),
              "y la barra marca el de 5,8");
        emit b.lost(QStringLiteral("lost"));
        emit b.statusChanged(RadioStatus{});
        check(!channels->isRunning() && !busy->isVisible(), "adaptador perdido: ya no mide nadie");
        check(alert->isVisible(), "adaptador perdido: vuelve el aviso");
        b.connectAdapter();
        check(!alert->isVisible(), "reconectado solo: el aviso se va");

        // pantalla completa: solo el video
        auto *nav = drive::find<QWidget>(&w, "nav");
        go(w, "nav:elrs");
        w.toggleFullScreen();
        check(video->isVisible() && !nav->isVisible() && !pilots->isVisible(),
              "pantalla completa desde ELRS: el video, sin barra ni panel");
        w.toggleFullScreen();
        check(nav->isVisible() && pilots->isVisible(), "al salir vuelven la barra y el panel");

        // los analizadores tienen mas controles que el video: no pueden obligar a una ventana grande
        check(w.minimumSizeHint().width() < 900 && w.minimumSizeHint().height() < 600,
              "la ventana sigue cabiendo en una pantalla pequena");

        // la rueda desplaza la pagina: al pasar por encima de un desplegable o un numero no los cambia
        go(w, "nav:elrs");
        auto *use = drive::find<QComboBox>(elrs, "use");
        auto *others = drive::find<QSpinBox>(elrs, "pilots");
        const int use0 = use->currentIndex(), others0 = others->value();
        for (QWidget *over : {static_cast<QWidget *>(use), static_cast<QWidget *>(others)})
            for (const int dy : {120, -120, -120}) {
                const QPointF at(over->rect().center());
                QWheelEvent wheel(at, over->mapToGlobal(at), QPoint(), QPoint(0, dy), Qt::NoButton, Qt::NoModifier,
                                  Qt::NoScrollPhase, false);
                QApplication::sendEvent(over, &wheel);
            }
        check(use->currentIndex() == use0 && others->value() == others0, "la rueda no cambia los ajustes al pasar");

        // plegada: solo los iconos, con su nombre en la ayuda
        const int wide = nav->width();
        auto *elrsBtn = drive::find<QToolButton>(&w, "nav:elrs");
        drive::find<QToolButton>(&w, "navToggle")->click();
        QCoreApplication::processEvents();
        check(nav->width() < wide / 2 && elrsBtn->toolButtonStyle() == Qt::ToolButtonIconOnly &&
                  elrsBtn->toolTip().contains(QStringLiteral("ELRS")),
              "barra plegada: mas estrecha, solo iconos con ayuda");
    }
    {
        FakeBackend b;
        MainWindow w(&b);
        check(drive::find<QToolButton>(&w, "nav:elrs")->toolButtonStyle() == Qt::ToolButtonIconOnly,
              "barra plegada: se recuerda al volver a abrir");
        drive::find<QToolButton>(&w, "navToggle")->click();
        check(drive::find<QToolButton>(&w, "nav:elrs")->toolButtonStyle() == Qt::ToolButtonTextBesideIcon,
              "y su boton la despliega");
    }
    {
        // sin tamano guardado que recuperar, no mas grande que la pantalla (offscreen: 800x800)
        appSettings().remove("geometry");
        FakeBackend b;
        MainWindow w(&b);
        const QSize screen = w.screen()->availableSize(), least = w.minimumSizeHint();
        check(w.width() <= std::max(screen.width(), least.width()) &&
                  w.height() <= std::max(screen.height(), least.height()),
              "pantalla pequena: la ventana no se abre mas grande que ella");
    }
    {
        // y en una ventana estrecha se ve todo, sin desplazarse a la derecha. Con una letra ancha: la de offscreen en
        // Windows puede ser muy estrecha (medido: Agency FB, 168 px donde Segoe UI ocupa 236 y Verdana 267)
        const QFont normal = QApplication::font();
        QApplication::setFont(QFont(QStringLiteral("Verdana"), 9));
        FakeBackend b;
        MainWindow w(&b);
        w.setWindowState(Qt::WindowNoState);  // en la pantalla de offscreen se abre maximizada
        w.resize(w.minimumSizeHint().width(), 600);
        w.show();
        for (const char *section : {"nav:channels", "nav:elrs"}) {
            go(w, section);
            QCoreApplication::processEvents();
            for (const auto *area : w.findChildren<QScrollArea *>()) {
                if (!area->isVisible()) continue;
                check(area->horizontalScrollBar()->maximum() == 0,
                      std::string(section) + ": cabe a lo ancho en la ventana mas estrecha");
            }
        }
        QApplication::setFont(normal);
    }
    // al arrancar se conecta, pero lo de Video (ultimo canal o escaneo) espera a que se entre: no trabaja sin verse
    appSettings().setValue("lastMHz", 5769.0);
    {
        FakeBackend b;
        MainWindow w(&b);
        w.show();
        w.startup(false, 0, false);
        b.connectAdapter();
        check(b.opens == 1 && b.watched.isEmpty() && b.scans == 0 && w.findChild<ChannelAnalyzer *>()->isVisible(),
              "arranque: conecta y se queda en Canales, sin ver ni escanear");
        go(w, "nav:elrs");
        check(b.watched.isEmpty(), "arranque: ir a ELRS tampoco pone el video");
        go(w, "nav:video");
        check(b.watched == QVector<double>{5769.0}, "la primera vez en Video: el ultimo canal");
        go(w, "nav:channels");
        go(w, "nav:video");
        check(b.watched.size() == 1 && b.scans == 0, "al volver a Video, no se repite");
    }
    {
        FakeBackend b;
        MainWindow w(&b);
        w.startup(false, 0, false);
        go(w, "nav:video");
        check(b.watched.isEmpty(), "en Video, conectando: aun no");
        b.connectAdapter();
        check(b.watched == QVector<double>{5769.0}, "en Video, al conectar: el ultimo canal");
    }
    {
        FakeBackend b;
        MainWindow w(&b);
        w.startup(false, 0, false);
        b.connectAdapter();
        auto *channels = w.findChild<ChannelAnalyzer *>();
        drive::start(*channels);
        go(w, "nav:video");
        check(channels->isRunning() && b.watched.isEmpty(), "midiendo, entrar en Video no para el analisis");
        drive::stop(*channels);
        QCoreApplication::processEvents();
        go(w, "nav:channels");
        go(w, "nav:video");
        check(b.watched.isEmpty() && b.scans == 0, "tras un analisis, Video espera a que se elija");
    }
    {
        // el de demo, como el de verdad, dice que esta abierto al conectar, sin esperar a escanear
        StubBackend b;
        MainWindow w(&b);
        w.startup(false, 0, false);
        QCoreApplication::processEvents();
        check(drive::find<QPushButton>(w.findChild<ChannelAnalyzer *>(), "start")->isEnabled() &&
                  drive::find<QPushButton>(w.findChild<ElrsAnalyzer *>(), "start")->isEnabled(),
              "demo conectada, en reposo: se puede empezar un analisis");
    }
    {
        FakeBackend b;
        MainWindow w(&b);
        w.show();
        w.startup(false, 5800, false);  // --watch 5800
        b.connectAdapter();
        check(w.findChild<VideoWidget *>()->isVisible() && b.watched == QVector<double>{5800.0},
              "--watch: se abre en Video, con ese canal");
    }
    {
        FakeBackend b;
        MainWindow w(&b);
        w.show();
        w.startup(true, 0, true);  // --auto
        b.connectAdapter();
        check(w.findChild<VideoWidget *>()->isVisible() && b.scans == 1 && b.watched.isEmpty(),
              "--auto: se abre en Video y escanea");
    }
    {
        // HDZero, sin el modo experimental (probado con un dron el 2026-12-03, src/radio/hdz_watch.h): un clic en su
        // piloto lo ve en la frecuencia de su canal; un analogico, como siempre; y su imagen (960x720) se ve aunque la
        // radio aun no diga que engancha. Las demas digitales (DJI...) siguen en el modo experimental.
        FakeBackend b;
        MainWindow w(&b);
        w.show();
        b.connectAdapter();
        go(w, "nav:video");
        Pilot hdz, fm, dji;
        hdz.freqMHz = 5657.2;  // medida: el canal (R1) es 5658
        hdz.digital = QStringLiteral("hdzero");
        hdz.bwMHz = 27;
        hdz.snrDb = 20;
        fm.freqMHz = 5769.4;
        fm.stdName = QStringLiteral("NTSC");
        fm.snrDb = 25;
        dji.freqMHz = 5840;
        dji.digital = QStringLiteral("dji");
        dji.bwMHz = 20;
        dji.snrDb = 18;
        emit b.pilotsChanged({hdz, fm, dji});
        auto *list = drive::find<QListWidget>(&w, "pilots");
        const auto item = [&](double mhz) -> QListWidgetItem * {
            for (int i = 0; i < list->count(); i++)
                if (std::abs(list->item(i)->data(Qt::UserRole).toDouble() - mhz) < 0.1) return list->item(i);
            return nullptr;
        };
        QListWidgetItem *first = item(5657.2), *second = item(5769.4);
        check(first && second, "HDZero: sin el modo experimental, en la lista con el analogico");
        check(!item(5840), "DJI: sin el modo experimental, no sale");
        w.findChild<QAction *>(QStringLiteral("experimentalMode"))->setChecked(true);
        check(item(5840) != nullptr, "DJI: con el modo experimental, sale");
        w.findChild<QAction *>(QStringLiteral("experimentalMode"))->setChecked(false);
        first = item(5657.2), second = item(5769.4);
        if (first && second) {
            emit list->itemClicked(first);
            check(b.watchedHdz == QVector<double>{5658.0} && b.watched.isEmpty(), "HDZero: clic, se ve en 5658 (R1)");
            emit list->itemClicked(second);
            check(b.watched == QVector<double>{5769.4} && b.watchedHdz.size() == 1, "analogico: clic, como siempre");
        }
        RadioStatus s;
        s.open = true;
        s.mode = RadioMode::Watch;
        s.watchMHz = 5658;
        s.msps = 40;
        s.hdzero = true;
        emit b.statusChanged(s);
        QImage pic(960, 720, QImage::Format_RGBX8888);
        pic.fill(Qt::darkCyan);
        emit b.frameReady(pic, 0);
        auto *video = w.findChild<VideoWidget *>();
        check(video->hasLiveFrame(), "HDZero: su imagen se ve aunque aun no diga que engancha");
        check(video->snapshot().size() == QSize(960, 720), "HDZero: sin recortar bordes (no tiene sobrebarrido)");
        QImage small(720, 536, QImage::Format_RGBX8888);  // sus modos 540p
        small.fill(Qt::darkCyan);
        emit b.frameReady(small, 0);
        check(video->snapshot().height() >= 536, "HDZero 540p: tampoco se recorta");
        // sin imagen, y el VTX dice despues que esta en un modo que no se decodifica
        video->clear();
        s.videoStd = QStringLiteral("HDZero 720p50");
        s.unsupported = true;
        emit b.statusChanged(s);
        check(video->placeholder().contains(QLatin1String("HDZero 720p50")), "HDZero: un modo que no se ve, y lo dice");
        s.unsupported = false;
        emit b.statusChanged(s);
        check(!video->placeholder().contains(QLatin1String("720p50")), "HDZero: el VTX cambia de modo, ya no lo dice");
        // cambiar la ganancia vuelve a pedir lo que se ve: HDZero, no analogico
        b.watched.clear();
        b.watchedHdz.clear();
        auto *gain = drive::find<QComboBox>(&w, "gain");
        gain->setCurrentIndex(1);
        emit gain->activated(1);
        check(b.watchedHdz == QVector<double>{5658.0} && b.watched.isEmpty(), "HDZero: otra ganancia, sigue en HDZero");
    }
    {
        // Viendo un piloto, su tarjeta dice la SNR que mide la radio ahora, no la del escaneo; las demas, la suya
        FakeBackend b;
        MainWindow w(&b);
        w.show();
        b.connectAdapter();
        go(w, "nav:video");
        Pilot fm, other;
        fm.freqMHz = 5769.4;
        fm.snrDb = 25;
        other.freqMHz = 5880;
        other.snrDb = 18;
        emit b.pilotsChanged({fm, other});
        auto *list = drive::find<QListWidget>(&w, "pilots");
        const auto snr = [&](int row) { return list->item(row)->data(PilotDelegate::SnrRole).toDouble(); };
        RadioStatus s;
        s.open = true;
        s.mode = RadioMode::Watch;
        s.watchMHz = 5769.4;
        s.snrDb = 41;
        emit b.statusChanged(s);
        check(list->count() == 2 && snr(0) == 41 && snr(1) == 18, "viendo un piloto: su tarjeta, con la SNR de ahora");
        check(list->item(0)->text().endsWith(QStringLiteral("41.0 dB")), "viendo un piloto: y su texto");
        s.snrDb = 12;
        emit b.statusChanged(s);
        check(snr(0) == 12, "viendo un piloto: la SNR sigue a la radio");
    }
    rtlAndC5();
    chosenReceiverMissing();
    connectOneByOne();
    videoWithoutBlocking();
    scanChannelsOnPhone();
    scanChannelsHdzero();
    fullScreenKeepsState();
    c5Only();
    c5Video();
    videoReceiver();
    mosaic();
    severalC5();
    c5Picture();
    c5FullDetail();
    firmwareHelp();
    colourBlindOption();
    keyboard();
    broughtToFront();
    smallScreen();
    elrsSmallScreen();
    elrsNeedsAdapter();
    plugFitsPhone();
    radiosApart();
    radiosApartBoards();
    touchScroll();
    tuningHint();
    boardPlugged();
    racing();
    updateBanner();
    updateProgress();
    checkUpdatesOption();
    manualChannel();
    manualChannelOnPhone();
    pinnedChannels();
    watchedCard();
    std::printf("\n%s\n", failures ? "FALLAN algunos casos" : "OK");
    return failures ? 1 : 0;
}

#include "main_window_test.moc"
