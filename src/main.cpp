#include "app_name.h"
#include "instance_lock.h"
#ifndef Q_OS_WASM
#include "instance_link.h"  // en la web no hay otra copia que avisar (cada pestana es la suya)
#include "update_progress.h"
#include "self_update.h"  // la web avisa de las versiones nuevas y se actualiza por su cuenta (web/index.html)
#endif
#include "main_window.h"
#include "stub_backend.h"
#ifdef KP_WITH_C5
#include "c5_backend.h"
#ifdef Q_OS_WASM
#include "radio_port_web.h"
#include "serial_link_web.h"
#include "web_radio_backend.h"
#else
#include "serial_link_qt.h"
#endif
#endif
#include "wifi_scanner.h"
#ifdef KP_WITH_RADIO
#include "radio_backend.h"
#endif

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QEventLoop>
#include <QIcon>
#include <QFileInfo>
#include <QMessageBox>
#include <QProcess>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>
#ifdef Q_OS_WASM
#include <emscripten.h>

#include <functional>
#endif

#include <cstdio>
#include <memory>
#ifdef _WIN32
#include <windows.h>
#include <timeapi.h>
#endif
#include <mutex>

#include "i18n.h"
#include "theme.h"
#include "log.h"
#include "log_file.h"

namespace {
std::mutex g_log_m;
FILE *g_log = nullptr;
void file_sink(kp::LogLevel l, const char *line) {
    static const char tag[] = {'D', 'I', 'W', 'E'};
    const QByteArray ts = QTime::currentTime().toString("HH:mm:ss.zzz").toLatin1();
    std::lock_guard<std::mutex> lk(g_log_m);
    if (!g_log) return;
    std::fprintf(g_log, "%s %c %s\n", ts.constData(), tag[static_cast<int>(l)], line);
    std::fflush(g_log);
}

void setupApplication() {
    QApplication::setApplicationName(QString::fromLatin1(kAppName));
    QApplication::setApplicationVersion(QStringLiteral(KP_VERSION));
    QApplication::setDesktopFileName(QString::fromLatin1(kAppName));  // Wayland: icono del .desktop
    QIcon icon;
    for (int n : {16, 24, 32, 48, 64, 128, 256}) icon.addFile(QStringLiteral(":/icons/app-%1.png").arg(n), QSize(n, n));
    QApplication::setWindowIcon(icon);
    qRegisterMetaType<Pilot>();
    qRegisterMetaType<QVector<Pilot>>();
    qRegisterMetaType<RadioStatus>();
    qRegisterMetaType<SurveyData>();
    qRegisterMetaType<QVector<double>>();
}

// la linea de comandos
struct Options {
    bool demo = false, autoConnect = false, noConnect = false, verbose = false, fullscreen = false;
    bool afterUpdate = false;  // la abre la version anterior tras actualizarse (src/self_update.h)
    QString rate;     // "40" o "20"; vacio = el guardado
    double watchMHz = 0;
};

Options parseOptions(const QApplication &app) {
    QCommandLineParser cli;
    cli.setApplicationDescription(QCoreApplication::translate(
        "main", "%1: analog 5.8 GHz FPV receiver with an RTL8812BU adapter. "
                "Without options it connects the adapter on startup (configurable in Options).").arg(kAppName));
    cli.addHelpOption();
    cli.addVersionOption();
    QCommandLineOption demo(QStringLiteral("demo"), QCoreApplication::translate("main", "No hardware: simulated video and pilots"));
    QCommandLineOption autoOpt(QStringLiteral("auto"),
                               QCoreApplication::translate("main", "Connect and scan on startup (even if disabled in Options)"));
    QCommandLineOption noAuto(QStringLiteral("no-connect"), QCoreApplication::translate("main", "Don't connect the adapter on startup"));
    QCommandLineOption verbose(QStringLiteral("verbose"), QCoreApplication::translate("main", "Debug log"));
    QCommandLineOption watchOpt(QStringLiteral("watch"), QCoreApplication::translate("main", "Connect and watch this frequency on startup"),
                                QStringLiteral("MHz"));
    QCommandLineOption rateOpt(QStringLiteral("rate"), QCoreApplication::translate("main", "Sample rate when watching: 40 or 20 (MS/s)"),
                               QStringLiteral("MSps"));
    QCommandLineOption fullOpt(QStringLiteral("fullscreen"), QCoreApplication::translate("main", "Start in full screen"));
    QCommandLineOption langOpt(QStringLiteral("lang"), QCoreApplication::translate("main", "Interface language: en, es or system (saved)"),
                               QStringLiteral("lang"));
    QCommandLineOption afterOpt(QStringLiteral("after-update"), QStringLiteral("(internal)"));
    afterOpt.setFlags(QCommandLineOption::HiddenFromHelp);
    cli.addOptions({demo, autoOpt, noAuto, verbose, watchOpt, rateOpt, fullOpt, langOpt, afterOpt});
    cli.process(app);
    if (cli.isSet(langOpt)) {
        const QString l = cli.value(langOpt).toLower();
        i18n::apply(l == QLatin1String("en") || l == QLatin1String("es") ? l : QString());
    }
    Options o;
    o.demo = cli.isSet(demo);
    o.autoConnect = cli.isSet(autoOpt);
    o.noConnect = cli.isSet(noAuto);
    o.verbose = cli.isSet(verbose);
    o.fullscreen = cli.isSet(fullOpt);
    o.afterUpdate = cli.isSet(afterOpt);
    if (cli.isSet(rateOpt)) o.rate = cli.value(rateOpt);
    o.watchMHz = cli.value(watchOpt).toDouble();
    return o;
}

#ifdef Q_OS_WASM
// A la pagina (web/index.html): si hay una carrera en marcha o esperando a los pilotos. Su aviso de version nueva
// espera a que acabe (actualizar recarga la pagina y la cortaria)
EM_JS(void, kp_page_racing_js, (bool on), {
    window.dispatchEvent(new CustomEvent('pitscope-racing', {detail: !!on}));
});

// Pantalla completa del video: la de la app solo llena la pagina, y en un movil seguian la barra de direcciones y la
// del sistema. La del navegador (pide un toque, y lo es: el del boton o la tecla F); en Android, ademas, en
// horizontal, como un reproductor. Si el navegador la deja (atras en Android, Esc), la app tambien
EM_JS(void, kp_page_fullscreen_js, (bool on), {
    const d = document;
    if (!d.fullscreenEnabled) return;
    if (on && !d.fullscreenElement) {
        d.documentElement.requestFullscreen({navigationUI: 'hide'})
            .then(() => screen.orientation && screen.orientation.lock('landscape'))
            .catch(() => {});  // sin permiso, o un ordenador (no gira): solo la de la app
    } else if (!on && d.fullscreenElement) {
        d.exitFullscreen().catch(() => {});
    }
});

EM_JS(void, kp_page_watch_fullscreen_js, (), {
    document.addEventListener('fullscreenchange', () => {
        if (document.fullscreenElement) return;
        if (screen.orientation && screen.orientation.unlock) screen.orientation.unlock();
        _kp_page_fullscreen_left();
    });
});

std::function<void()> &fullscreenLeft() {
    static std::function<void()> f;
    return f;
}

extern "C" EMSCRIPTEN_KEEPALIVE void kp_page_fullscreen_left() {
    if (fullscreenLeft()) fullscreenLeft()();
}
#endif

// Log de kepyur/wifi-sdr: stderr + fichero (como kepyur.log en Android). En el navegador, stderr es la consola y un
// fichero se perderia al cerrar la pagina: solo la consola
void openLog(bool verbose) {
#ifdef Q_OS_WASM
    kp::set_log_debug(verbose);
    KP_LOGI("%s %s start (web)", kAppName, KP_VERSION);
    return;
#endif
    const QString logDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    QDir().mkpath(logDir);
    const QString logPath = logDir + QLatin1Char('/') + kAppName + QStringLiteral(".log");
    rotateLog(logPath);
    g_log = std::fopen(QFile::encodeName(logPath).constData(), "a");
    kp::set_log_sink(file_sink);
    kp::set_log_debug(verbose);
    KP_LOGI("%s %s start, log %s", kAppName, KP_VERSION, qPrintable(logPath));
}

void closeLog() {
    std::lock_guard<std::mutex> lk(g_log_m);
    if (g_log) std::fclose(g_log);
    g_log = nullptr;
}

#ifdef _WIN32
void tuneWindows() {
    // 65001 = UTF-8 (manifiesto): las rutas con tildes/enes funcionan tambien en el fopen() de kepyur/wifi-sdr
    KP_LOGI("windows code page %u%s", GetACP(), GetACP() == CP_UTF8 ? "" : " (no UTF-8: rutas no ASCII pueden fallar)");
    // devourer escribe ~45.000 registros al arrancar el chip con un sleep_for(1 us) tras cada uno. En
    // Windows cada sleep dura lo que diga el temporizador del proceso: con EcoQoS (ahorro de energia de
    // Windows 11) o la resolucion por defecto (15,6 ms) la apertura pasa de ~8 s a minutos. Se pide no
    // aplicar el ahorro a este proceso y temporizador de 1 ms mientras la app este abierta.
    PROCESS_POWER_THROTTLING_STATE pt{};
    pt.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    pt.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED | PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;
    pt.StateMask = 0;  // ninguno de los dos ahorros
    const bool ptOk = SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &pt, sizeof pt);
    const MMRESULT tr = timeBeginPeriod(1);
    KP_LOGI("windows: power throttling off %s, timer 1 ms %s", ptOk ? "ok" : "fallo",
            tr == TIMERR_NOERROR ? "ok" : "fallo");
}
#endif

// El RTL8812BU (o la demo); en el navegador, por WebUSB
Backend *createBackend(const Options &opt) {
#ifdef Q_OS_WASM
    Q_UNUSED(opt);
    return new WebRadioBackend(new WebRadioPort);
#endif
#ifdef KP_WITH_RADIO
    if (!opt.demo) return new RadioBackend;
#else
    Q_UNUSED(opt);
#endif
    return new StubBackend;
}

// Las placas ESP32-C5 que se pueden usar a la vez en el escritorio: un C5Backend (y un hilo) por placa, aunque no
// esten enchufadas (sin placa, se queda cerrado sin decir nada)
constexpr int kMaxEsp32c5 = 4;

// Los ESP32-C5, junto al RTL8812BU: se buscan al conectar (cada C5Backend abre una placa distinta, src/serial_link.h)
// y, si hay alguna enchufada, cada analizador elige radio (src/receivers.h); si no, no se dice nada (setMissing). En
// la demo, ninguno. En el navegador, uno, por Web Serial o WebUSB
QList<Backend *> createEsp32c5(const Options &opt) {
#ifdef Q_OS_WASM
    Q_UNUSED(opt);
    auto *c5 = new C5Backend(new WebSerialLink);
    c5->setMissing(C5Backend::Missing::SayIfAsked);
    return {c5};
#elif defined(KP_WITH_C5)
    QList<Backend *> boards;
    for (int i = 0; i < kMaxEsp32c5 && !opt.demo; ++i) {
        auto *c5 = new C5Backend(new QtSerialLink);
        c5->setMissing(C5Backend::Missing::Silent);
        boards << c5;
    }
    return boards;
#else
    Q_UNUSED(opt);
    return {};
#endif
}

// Cada radio, en su propio hilo: los slots bloqueantes de una (abrir el RTL tarda ~5 s) no frenan a la otra. En el
// navegador no hay hilos (Qt wasm de un hilo): van en el de la ventana (nullptr), y no bloquean
QThread *startThread(Backend *b, const char *name) {
    if (!b) return nullptr;
#ifdef Q_OS_WASM
    Q_UNUSED(name);
    return nullptr;
#endif
    auto *t = new QThread;
    t->setObjectName(QString::fromLatin1(name));
    b->moveToThread(t);
    t->start();
    return t;
}

// Cerrar la radio en su propio hilo (para los timers), destruirla alli mismo y parar el hilo
void stopThread(Backend *b, QThread *t) {
    if (!t) {  // en el hilo de la ventana (o ninguna)
        if (b) b->closeDevice();
        delete b;
        return;
    }
    QMetaObject::invokeMethod(b, [b] {
        b->closeDevice();
        delete b;
    }, Qt::BlockingQueuedConnection);
    t->quit();
    t->wait();
    delete t;
}

#ifndef Q_OS_WASM
// Tras pulsar Actualizar, con la ventana ya cerrada: pone la version nueva y la abre (si no se pudo, la de antes otra
// vez), con una ventana que dice como va. No la quita hasta que la nueva, ya arrancada, avisa de que ensena la suya:
// en Windows el antivirus puede tardar unos segundos en dejar abrir un .exe recien puesto
void installAndReopen(updates::Updater &updater, InstanceLink &link, const QString &exe, const QString &version) {
    constexpr int kOpenMs = 20000;  // si no avisa (no arranca, o no se puede hablar con ella), se cierra igual
    UpdateProgress progress(version);
    progress.showNow();
    updater.installReady([&progress](int done, int total) { progress.setInstalled(done, total); });
    progress.setOpening();
    QEventLoop wait;
    QObject::connect(&link, &InstanceLink::showRequested, &wait, &QEventLoop::quit);
    QTimer::singleShot(kOpenMs, &wait, &QEventLoop::quit);
    if (QProcess::startDetached(exe, {QStringLiteral("--after-update")})) wait.exec();
}
#endif
}  // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    setupApplication();
    // Idioma guardado (o el del sistema) antes de crear ningun texto
    i18n::apply(i18n::setting());
    // Tema guardado antes de crear ninguna ventana (el del sistema: no se toca nada)
    theme::apply(theme::setting());
    const Options opt = parseOptions(app);
    openLog(opt.verbose);
#ifdef _WIN32
    tuneWindows();
#endif

    // Una sola copia: otra no puede abrir el adaptador ni el ESP32-C5 (los tiene la primera) y solo dejaba avisos en
    // el log. Le pide a la primera que traiga su ventana al frente y se cierra antes de tocar nada; si la primera no
    // contesta (colgada), lo dice aqui
    // recien actualizada, la version anterior aun esta abierta con su ventana de progreso: se ensena otra igual, se le
    // dice que ya puede quitar la suya y se espera a que suelte el cerrojo
#ifndef Q_OS_WASM
    std::unique_ptr<UpdateProgress> progress;
    if (opt.afterUpdate) {
        progress = std::make_unique<UpdateProgress>(QStringLiteral(KP_VERSION));
        progress->setOpening();
        progress->showNow();
        InstanceLink::askToShow(appLinkName(), {});
    }
#endif
    InstanceLock instance(appLockPath(), opt.afterUpdate ? 15000 : 0);
    if (!instance.acquired()) {
        KP_LOGW("ya hay otra copia abierta (pid %lld): esta se cierra", static_cast<long long>(instance.ownerPid()));
#ifdef _WIN32
        // Windows solo deja ponerse delante a quien tiene el foco (esta copia, recien abierta): se lo cede
        AllowSetForegroundWindow(static_cast<DWORD>(instance.ownerPid()));
#endif
#ifndef Q_OS_WASM
        if (InstanceLink::askToShow(appLinkName(), qEnvironmentVariable("XDG_ACTIVATION_TOKEN"))) {
            closeLog();
            return 0;
        }
        KP_LOGW("la otra copia no contesta");
        progress.reset();
#endif
        QMessageBox::information(nullptr, QString::fromLatin1(kAppName),
                                 QCoreApplication::translate("main", "%1 is already open. Use the window that is "
                                                                     "already open: it has the adapter and the "
                                                                     "ESP32-C5.")
                                     .arg(QString::fromLatin1(kAppName)));
        closeLog();
        return 0;
    }
#ifndef Q_OS_WASM
    InstanceLink link;
    if (!link.listen(appLinkName())) KP_LOGW("una sola copia: no se puede escuchar a las demas");
#endif

    Backend *backend = createBackend(opt);
    QThread *thread = startThread(backend, "backend");
    const QList<Backend *> c5s = createEsp32c5(opt);
    QList<QThread *> c5Threads;
    for (Backend *c5 : c5s) c5Threads << startThread(c5, "esp32c5");

    WifiScanner wifi(WifiScanner::system());  // los nombres de las redes WiFi detectadas, si hay tarjeta
#ifdef Q_OS_WASM
    MainWindow w(backend, c5s, MainWindow::Connect::PerRadio);
#else
    MainWindow w(backend, c5s);
#endif
    w.setWifiScanner(&wifi);
#ifndef Q_OS_WASM
    QObject::connect(&link, &InstanceLink::showRequested, &w, [&w](const QString &token) {
        // Wayland: activateWindow usa el permiso que el escritorio le dio a la otra copia (y lo gasta)
        if (!token.isEmpty()) qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
        w.bringToFront();
    });
    // Versiones nuevas: en una carpeta de release se descarga y se ofrece Actualizar; si no, Descargar
    const QString exe = QCoreApplication::applicationFilePath();  // antes de instalar: luego el viejo es el .old
    const QString appDir = QCoreApplication::applicationDirPath();
    updates::removeLeftovers(appDir);
    const bool canInstall = updates::canInstallIn(appDir);
    updates::Checker updateChecker(QStringLiteral(KP_VERSION));
    updates::Updater updater(appDir, QFileInfo(exe).fileName());
    updates::Release offered;  // la ultima de la que se sabe (sus novedades)
    QObject::connect(&updateChecker, &updates::Checker::available, &w, [&](const updates::Release &r) {
        offered = r;
        if (canInstall && !r.asset.isEmpty()) updater.fetch(r);
        else w.offerUpdate(r.version, r.notes, false);
    });
    QObject::connect(&updater, &updates::Updater::ready, &w,
                     [&](const QString &v) { w.offerUpdate(v, offered.notes, true); });
    QObject::connect(&updater, &updates::Updater::failed, &w,
                     [&](const QString &v) { w.offerUpdate(v, offered.notes, false); });
    bool restart = false;
    QObject::connect(&w, &MainWindow::updateRequested, &w, [&] {
        restart = true;
        w.close();  // como al cerrarla: termina el video que se graba y guarda los ajustes
    });
    QObject::connect(&w, &MainWindow::checkUpdatesChanged, &updateChecker, [&](bool on) {
        if (on) updateChecker.start();
        else updateChecker.stop();
    });
    if (w.checkUpdates()) updateChecker.start();
#endif
#ifdef Q_OS_WASM
    // la radio que se vuelve a enchufar (o se enchufa despues de abrir la pagina), como al abrir; en cola: el aviso
    // llega del JavaScript, fuera del bucle de eventos
    const auto plugged = [&w] { QMetaObject::invokeMethod(&w, [&w] { w.boardPlugged(); }, Qt::QueuedConnection); };
    webSerialOnPlug(plugged);
    QObject::connect(backend, &Backend::plugged, &w, plugged);
    QObject::connect(&w, &MainWindow::racingChanged, [](bool on) { kp_page_racing_js(on); });
    QObject::connect(&w, &MainWindow::videoFullScreenChanged, [](bool on) { kp_page_fullscreen_js(on); });
    fullscreenLeft() = [&w] {
        QMetaObject::invokeMethod(&w, [&w] { if (w.videoFullScreen()) w.toggleFullScreen(); }, Qt::QueuedConnection);
    };
    kp_page_watch_fullscreen_js();
#endif
    if (!opt.rate.isEmpty()) w.setRate(opt.rate == QLatin1String("40") ? 1 : 2);
    w.show();
#ifndef Q_OS_WASM
    progress.reset();
#endif
    if (opt.fullscreen) w.toggleFullScreen();
    // Doble clic en el .exe: conecta solo (ajuste "Conectar el adaptador al abrir", activo por defecto) y
    // se abre en Canales; el ultimo canal visto o el escaneo, al entrar en Video. La linea de comandos solo hace
    // falta para forzar otra cosa.
    if (!opt.noConnect) {
        const bool forceScan = opt.autoConnect || opt.demo;
        const double watchMHz = opt.watchMHz;
        QTimer::singleShot(0, &w, [&w, watchMHz, forceScan] { w.startup(forceScan, watchMHz, forceScan); });
    }

    const int rc = app.exec();

#ifndef Q_OS_WASM
    if (restart) {
        // antes de parar las radios: mientras espera, la ventana principal (cerrada) aun las usa
        QObject::disconnect(&link, nullptr, &w, nullptr);  // el aviso de la nueva no es para volver a ensenarla
        installAndReopen(updater, link, exe, offered.version);
    }
#endif
    for (int i = 0; i < c5s.size(); ++i) stopThread(c5s[i], c5Threads[i]);
    stopThread(backend, thread);
    closeLog();
    return rc;
}
