// La ventana principal: secciones, lista de pilotos y lo que se ve. El resto de la clase: main_window_build.cpp
// (controles, menus y textos), _radios (receptores) y _media (capturas y grabaciones)
#include "main_window.h"
#include "analyzer_style.h"
#include "app_name.h"
#include "app_settings.h"
#include "channel_analyzer.h"
#include "channel_names.h"
#include "channel_picker.h"
#include "driver_install.h"
#include "elrs_analyzer.h"
#include "icons.h"
#include "pilot_card.h"
#include "pilot_delegate.h"
#include "receiver_picker.h"
#include "scan_channels_dialog.h"
#include "status_text.h"
#include "update_banner.h"
#include "video_mosaic.h"
#include "video_recorder.h"
#include "video_widget.h"

#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

#include <utility>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

namespace {
// La barra de estado, con el mensaje en una etiqueta que parte las lineas: QStatusBar lo pinta en una sola y en un
// movil se cortaba ("No se encuentra ningun ESP32-C5. Conectalo por"). Los showMessage de siempre llegan por
// messageChanged; QStatusBar ya no pinta el suyo (paintEvent)
class WrappingStatusBar : public QStatusBar {
public:
    WrappingStatusBar() {
        auto *text = new QLabel;
        text->setObjectName(QStringLiteral("statusText"));  // las pruebas
        text->setWordWrap(true);
        addPermanentWidget(text, 1);  // permanente: los normales se ocultan mientras hay mensaje
        connect(this, &QStatusBar::messageChanged, text, &QLabel::setText);
    }

protected:
    void paintEvent(QPaintEvent *) override {}
};
}  // namespace

MainWindow::MainWindow(Backend *backend, const QList<Backend *> &c5s, Connect buttons)
    : backend_(backend), c5s_(c5s), askPerRadio_(buttons == Connect::PerRadio) {
    setColourBlind(appSettings().value("colourBlind", false).toBool());  // antes de dibujar las leyendas
    setWindowTitle(backend && backend->name() == QLatin1String("demo")
                       ? QStringLiteral("%1 %2 [demo]").arg(kAppName, KP_VERSION)
                       : QStringLiteral("%1 %2").arg(kAppName, KP_VERSION));

    auto *central = new QWidget;
    auto *v = column_ = new QVBoxLayout(central);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    v->addWidget(buildAlert());
    v->addWidget(update_ = new UpdateBanner);
    auto *h = navRow_ = new QHBoxLayout;
    v->addLayout(h, 1);
    nav_ = new NavBar;
    h->addWidget(nav_);
    buildPages();
    h->addWidget(pages_, 1);
    setCentralWidget(central);
    setStatusBar(new WrappingStatusBar);
    connect(statusBar(), &QStatusBar::messageChanged, this, &MainWindow::updateStatusBar);
    buildMenus();
    setupShortcuts();
    connect(nav_, &NavBar::chosen, this, &MainWindow::showSection);
    connect(nav_, &NavBar::radiosAsked, this, &MainWindow::showRadiosMenu);
    showSection(Section::Channels);

    videoOn_ = receivers::videoOn(rtlState(), c5State(), videoPick_->prefer());
    videoC5_ = c5s_.value(0);
    updateRadioControls();
    if (backend_) connectBackend(backend_);
    for (Backend *b : c5s_) connectBackend(b);
    connectRequests();
    if (!backend_) hideRtlOnly();
    if (askPerRadio_) ignorePageSizes();
    hidePlatformOnly();
    connectControls();
    // seleccion guardada (sin clave = todos); llega al backend antes de cualquier escaneo (cola del hilo)
    scanChannels_ = appSettings().value("scanChannels").toStringList();
    if (ScanChannelsDialog::frequencies(scanChannels_).isEmpty()) scanChannels_.clear();
    scanHdzero_ = appSettings().value("scanHdzero", true).toBool();
    sendScanChannels();
    expMode_ = expModeAct_->isChecked();

    applyDeveloperMode(devModeAct_->isChecked());
    updateIcons();
    retranslate();
    onOpened(false, {});
    // sin tamano guardado, o si es de una pantalla de ancho muy distinto (Qt no lo recupera): el normal, si cabe
    if (!restoreGeometry(appSettings().value("geometry").toByteArray())) {
        const QSize normal(1280, 760), room = screen()->availableSize();
        resize(normal.boundedTo(room));
        if (size() != normal) setWindowState(windowState() | Qt::WindowMaximized);  // con su marco tampoco cabria
    }
}

// conectando (~5 s) aun no se sabe si falta; en pantalla completa, solo el video (que ya dice que se ha perdido)
void MainWindow::updateAlert() {
    const bool noRadio = !open_ && !opening_;
    // hay radio, pero no la que el analizador de 5,8 tiene elegida (y no se esta abriendo): solo en su seccion
    const bool chosenMissing = !noRadio && rtlState() != receivers::RadioState::Opening &&
                               pages_->currentIndex() == static_cast<int>(Section::Channels) &&
                               analyzer_->receiverMissing();
    alertText_->setText(chosenMissing  ? tr("The analyzer is set to the RTL8812BU, which is not connected")
                        : askPerRadio_ ? tr("Connect your receiver:")
                        : backend_     ? tr("No adapter connected")
                                       : tr("No ESP32-C5 connected"));
    alertBtn_->setVisible(!chosenMissing);
    alertC5Btn_->setVisible(!chosenMissing && askPerRadio_);
    alertAutoBtn_->setVisible(chosenMissing);
    alert_->setVisible((noRadio || chosenMissing) && !videoFullScreen_);
}

void MainWindow::setWifiScanner(WifiScanner *s) {
    analyzer_->setWifiScanner(s);
    elrs_->setWifiScanner(s);
}

// Dos causas: el VTX esta en un canal vecino (F4 y R5 estan a 6 MHz) o se desvia al calentarse
void MainWindow::updateTuningHint() {
    if (vtxMHz_)
        tuningText_->setText(tr("The VTX seems to be at about %1 MHz, but %2 MHz is tuned: the picture may be worse.")
                                 .arg(*vtxMHz_, 0, 'f', 0)
                                 .arg(watching_, 0, 'f', 0) +
                             QLatin1Char(' ') +
                             tr("It may be set to a nearby channel, or drifting because it is overheating."));
    tuningHint_->setVisible(vtxMHz_ && !isFullScreen());
}

void MainWindow::forgetTuning() {
    tuning_ = {};
    vtxMHz_.reset();
    updateTuningHint();
}

void MainWindow::showSection(Section s) {
    if (!backend_ && s == Section::Elrs) return;  // sin RTL8812BU, ELRS no (hideRtlOnly)
    pages_->setCurrentIndex(static_cast<int>(s));
    nav_->setCurrent(s);
    for (QAction *a : videoShortcuts_) a->setEnabled(s == Section::Video);
    pages_->currentWidget()->setFocus();  // si no, va al primer boton de la barra y parece el elegido
    startPendingVideo();
    updateAlert();
}

// lo que quedo pendiente al arrancar (startup), una sola vez: con el adaptador conectado y Video a la vista
void MainWindow::startPendingVideo() {
    if (!open_ || pages_->currentIndex() != static_cast<int>(Section::Video)) return;
    const double mhz = std::exchange(pendingWatch_, 0.0);
    const bool scan = std::exchange(pendingScan_, false);
    if (mhz > 0) emit requestWatch(mhz);
    else if (scan) emit requestScan();
}

void MainWindow::sendVideoSettings() {
    const VideoDetail detail = pictureChosen();
    const bool color = c5Color_->isChecked();
    toVideo([detail, color](Backend *b) {
        b->setVideoDetail(detail);
        b->setColorVideo(color);
    });
}

// el video y su grabacion (DVR)
void MainWindow::setupVideo() {
    video_ = new VideoWidget;
    video_->setObjectName(QStringLiteral("video"));
    video_->setLogo(QPixmap(QStringLiteral(":/icons/app-128.png")));
    mosaic_ = new VideoMosaic;
    mosaic_->setMinimumSize(VideoWidget::kMinSize);
    mosaic_->setViews({video_});
    buildVideoSettings();
    dvr_ = new VideoRecorder(this);
    dvrTick_ = new QTimer(this);
    dvrTick_->setInterval(250);
    connect(dvrTick_, &QTimer::timeout, this, &MainWindow::updateMediaButtons);
    dvrSpace_ = new QTimer(this);
    dvrSpace_->setInterval(5000);
    connect(dvrSpace_, &QTimer::timeout, this, &MainWindow::checkVideoSpace);
    connect(dvr_, &VideoRecorder::finished, this, [this](const VideoRecorder::Result &r) {
        onVideoRecorded(r.path, r.ok, r.noPicture, r.error, r.frames, r.dropped, r.seconds);
    });
}

// La grabacion de video se termina en closeEvent(): main.cpp destruye el backend antes que la ventana.
MainWindow::~MainWindow() { snapPool_.waitForDone(); }  // por si se destruye sin closeEvent()

void MainWindow::bringToFront() {
    setWindowState((windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
    show();
    raise();
    activateWindow();
    QApplication::alert(this);  // si el escritorio no la deja ponerse delante: que pida atencion en la barra
    statusBar()->showMessage(tr("%1 was opened again: this is its window.").arg(QLatin1String(kAppName)), 8000);
}

// lo que esta en marcha aparte de ese analizador, de mas a menos prioridad: el otro, que no cambia de radio, y el video
SurveyLink::Others MainWindow::runningBesides(const QObject *who) const {
    SurveyLink::Others r;
    const auto add = [&r](receivers::Task t, receivers::Receiver on, const Backend *radio) {
        r.requests.push_back({t, receivers::Prefer::Auto, on});
        r.radios.push_back(radio);
    };
    if (who == elrs_ && analyzer_->isRunning())
        add(receivers::Task::Analyzer58, analyzer_->measuringOn(), analyzer_->measuringWith());
    if (who == analyzer_ && elrs_->isRunning())
        add(receivers::Task::Analyzer24, elrs_->measuringOn(), elrs_->measuringWith());
    if (open_ && streaming(lastStatus_.mode))
        add(receivers::Task::Video, videoOn_, videoBackend());
    else if (videoBackend())
        r.radios.push_back(videoBackend());  // sin ver: no la pide, pero con otra placa libre, el analisis va a esa
    for (auto it = tiles_.cbegin(); it != tiles_.cend(); ++it) r.radios.push_back(it.key());  // y las del mosaico
    return r;
}

void MainWindow::analyzerRunning(QObject *who, bool on) {
    // cada radio, una cosa: el que empieza se queda la suya; el otro, si la usaba, para sin pedir nada (el
    // startSurvey nuevo ya cambia la banda). Con radios distintas (src/receivers.h) siguen los dos
    if (on && who == analyzer_ && elrs_->measuringWith() == analyzer_->measuringWith())
        elrs_->abandon(tr("Stopped: the 5.8 GHz analyzer (video) is using the adapter."));
    if (on && who == elrs_ && analyzer_->measuringWith() == elrs_->measuringWith())
        analyzer_->abandon(tr("Stopped: the 2.4 GHz analyzer (ELRS) is using the adapter."));
    // sin video solo si un analizador mide con su radio
    const Backend *video = videoBackend();
    const bool any = video && (analyzer_->measuringWith() == video || elrs_->measuringWith() == video);
    nav_->setMeasuring(analyzer_->isRunning() ? std::optional(Section::Channels)
                       : elrs_->isRunning()   ? std::optional(Section::Elrs)
                                              : std::nullopt);
    updateMosaic();  // la radio que mide no tiene imagen en el mosaico
    if (any == analyzing_) return;
    analyzing_ = any;
    busy_->setVisible(any);
    updatePlaceholder();
    if (any) {
        pendingWatch_ = 0;  // la radio es del analisis: entrar luego en Video no se la quita
        pendingScan_ = false;
        video_->clear();
        statusBar()->showMessage(tr("Analyzer running: no video until it stops"));
    } else {
        statusBar()->showMessage(tr("Analyzer stopped"), 5000);
    }
    side_->setEnabled(!any);
}

void MainWindow::chooseScanChannels() {
    auto *d = new ScanChannelsDialog(scanChannels_, scanHdzero_, this);  // sin exec(): en la web (un hilo) pararia la app
    d->setAttribute(Qt::WA_DeleteOnClose);
    connect(d, &QDialog::accepted, this, [this, d] { scanChannelsChosen(d->selected(), d->hdzero()); });
    d->open();
}

void MainWindow::scanChannelsChosen(const QStringList &names, bool hdzero) {
    scanChannels_ = names;
    scanHdzero_ = hdzero;
    if (scanChannels_.isEmpty()) appSettings().remove("scanChannels");
    else appSettings().setValue("scanChannels", scanChannels_);
    appSettings().setValue("scanHdzero", scanHdzero_);
    sendScanChannels();
    updateScanButton();
}

void MainWindow::sendScanChannels() {
    emit requestScanChannels(ScanChannelsDialog::frequencies(scanChannels_),
                             ScanChannelsDialog::hdzeroFrequencies(scanChannels_, scanHdzero_));
}

void MainWindow::updateScanButton() {
    const int n = int(ScanChannelsDialog::frequencies(scanChannels_).size());
    scanBtn_->setText(n == 0 ? tr("Scan 5.8 GHz") : n == 1 ? tr("Scan 1 channel") : tr("Scan %1 channels").arg(n));
    scanBtn_->setToolTip(n == 0 ? tr("Sweep the whole 5.3-5.9 GHz range") : scanChannels_.join(QStringLiteral(", ")));
    scanCfgBtn_->setToolTip(tr("Choose which channels to scan"));
}

// el boton de conectar: el adaptador (RTL8812BU) o, sin el, el C5
QString MainWindow::connectText() const {
    if (askPerRadio_) return tr("Adapter");  // al lado del del C5 (buildAlert)
    return backend_ ? tr("Connect adapter") : tr("Connect ESP32-C5");
}

void MainWindow::updateConnection() {
    nav_->setAdapterOpen(anyRadio(receivers::RadioState::Open));  // no solo la del video
    updateAlert();
}

void MainWindow::updatePlaceholder() {
    if (analyzing_) {  // lo explica el aviso de encima (busy_)
        video_->setPlaceholder(QString());
        return;
    }
    switch (screen_) {
    case Screen::Idle: {
        // las teclas, solo en un ordenador: en un movil no hay teclado (la pantalla completa, con su boton)
        const QString keys = tr("F / double-click: full screen   O: OSD   Esc: leave full screen\n"
                                "S: snapshot   R: record video");
        const QString what = tr("Press \"%1\" and then \"Scan\".").arg(connectText());
        video_->setPlaceholder(shape_ == ScreenShape::Desktop ? what + QStringLiteral("\n\n") + keys : what);
        break;
    }
    case Screen::Connecting:
        video_->setPlaceholder(rtlVideo() ? tr("Connecting to the adapter...") : tr("Connecting to the ESP32-C5..."));
        break;
    case Screen::Ready:
        if (digitalWatch_) {
            const Pilot &p = digitalPilot_;
            const QString where = p.name.isEmpty() ? QStringLiteral("%1 MHz").arg(p.freqMHz, 0, 'f', 0)
                                                   : QStringLiteral("%1 (%2 MHz)").arg(p.name).arg(p.freqMHz, 0, 'f', 0);
            if (lastStatus_.unsupported) {
                video_->setPlaceholder(tr("%1 on %2: this program cannot show this video mode.\n\nChoose 720p60, 540p "
                                          "or 1080p30 in the VTX.").arg(lastStatus_.videoStd, where));
                break;
            }
            if (lastStatus_.hdzero) {  // su decodificador, aun sin imagen
                video_->setPlaceholder(
                    tr("HDZero on %1: looking for the picture...\n\nIt needs 40 MS/s on a USB 3 port. If "
                       "no picture comes, move the drone further away or lower its power: too strong a signal also "
                       "loses it.").arg(where));
                break;
            }
            video_->setPlaceholder(
                tr("%1 on %2, %3 MHz wide.\n\nIt is digital video: this program shows analog video only and cannot "
                   "decode it.\nIn developer mode (Options menu), \"Record IQ\" saves the raw signal for analysis.")
                    .arg(statustext::digitalKind(p), where)
                    .arg(p.bwMHz, 0, 'f', 0));
            break;
        }
        video_->setPlaceholder(rtlVideo() ? tr("Adapter ready. Scan or pick a channel.")
                                        : tr("ESP32-C5 ready. Scan or pick a channel."));
        break;
    case Screen::Error:
        video_->setPlaceholder((rtlVideo() ? tr("Could not open the adapter:\n%1\n\nPlug it in and press \"%2\".")
                                         : tr("Could not open the ESP32-C5:\n%1\n\nPlug it in and press \"%2\"."))
                                   .arg(openError_, connectText()));
        break;
    case Screen::Lost:
        video_->setPlaceholder(openError_);
        break;
    }
}

#ifdef _WIN32
namespace {
// el SHA-256 de un fichero es este (hex en minusculas, como file(SHA256) de CMake)
bool sameSha256(const QString &path, const char *hex) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return false;
    QCryptographicHash h(QCryptographicHash::Sha256);
    return h.addData(&f) && h.result().toHex() == QByteArray(hex);
}
}  // namespace

void MainWindow::installDriver() {
    // scripts/windows-driver.ps1: en la version portable va en driver\, en una compilacion en el repositorio
    const QString dir = QApplication::applicationDirPath();
    QString script;
    for (const QString &c : {dir + QStringLiteral("/driver/windows-driver.ps1"),
                             dir + QStringLiteral("/../../scripts/windows-driver.ps1")})
        if (QFileInfo::exists(c)) {
            script = QFileInfo(c).absoluteFilePath();
            break;
        }
    if (script.isEmpty()) {
        QMessageBox::warning(this, kAppName, tr("The driver installer (driver\\windows-driver.ps1) was not found."));
        return;
    }
    // Solo si el script y el INF son los de esta version (CMakeLists.txt). Esto es para avisar cuanto antes: estan en
    // una carpeta que el usuario puede escribir (la de la app) y se pueden cambiar despues. Lo que protege es
    // driverinstall::command: ya como administrador, los comprueba y ejecuta una copia que no se puede cambiar.
    const QString scriptDir = QFileInfo(script).absolutePath();
    QString inf;
    for (const QString &c : {scriptDir + QStringLiteral("/fpv-pitscope_winusb.inf"),
                             scriptDir + QStringLiteral("/../packaging/windows/driver/fpv-pitscope_winusb.inf")})
        if (QFileInfo::exists(c)) {
            inf = c;
            break;
        }
    if (!sameSha256(script, KP_DRIVER_PS1_SHA256) || inf.isEmpty() || !sameSha256(inf, KP_DRIVER_INF_SHA256)) {
        QMessageBox::warning(this, kAppName,
                             tr("The driver installer next to the program (driver\\windows-driver.ps1 and its .inf) is "
                                "not the one of this version, or it has been modified: it will not be run as "
                                "administrator. Download the program again."));
        return;
    }
    const auto answer = QMessageBox::question(
        this, kAppName,
        tr("This installs the WinUSB driver for the adapter, once. Windows will ask for administrator permission.\n\n"
           "It creates a local certificate to sign the driver (its private key is deleted right after signing) "
           "and adds it to the trusted stores of this PC; it replaces Zadig and survives unplugging the adapter. "
           "It can be removed with the same script and -Uninstall.\n\n"
           "Close this program after installing and unplug and replug the adapter. Continue?"));
    if (answer != QMessageBox::Yes) return;
    const QString params =
        QStringLiteral("-NoProfile -ExecutionPolicy Bypass -NoExit -Command \"%1\"")
            .arg(driverinstall::command(
                {QDir::toNativeSeparators(script), QString::fromLatin1(KP_DRIVER_PS1_SHA256)},
                {QDir::toNativeSeparators(QFileInfo(inf).absoluteFilePath()), QString::fromLatin1(KP_DRIVER_INF_SHA256)}));
    // el de Windows, por su ruta: por el nombre se podria encontrar otro
    wchar_t sys[MAX_PATH] = {};
    const UINT n = GetSystemDirectoryW(sys, MAX_PATH);
    const QString powershell = QString::fromWCharArray(sys, n < MAX_PATH ? int(n) : 0) +
                               QStringLiteral("\\WindowsPowerShell\\v1.0\\powershell.exe");
    const auto r = reinterpret_cast<intptr_t>(ShellExecuteW(
        reinterpret_cast<HWND>(winId()), L"runas", reinterpret_cast<const wchar_t *>(powershell.utf16()),
        reinterpret_cast<const wchar_t *>(params.utf16()), nullptr, SW_SHOWNORMAL));
    if (r <= 32) statusBar()->showMessage(tr("Driver installation cancelled"), 6000);
}
#endif

void MainWindow::setRate(int rateSel) { rate_->setCurrentIndex(rateSel == 1 ? 0 : 1); }

void MainWindow::watchChannel(const QString &name, double mhz, bool hdzero) {
    // Elegir un canal a mano dice cual es el tuyo: entre los que se confunden con el (R7 = F8...) sale ese
    chnames::choose(name);
    onPilots(QVector<Pilot>(pilots_));
    if (hdzero) emit requestWatchHdzero(mhz);
    else emit requestWatch(mhz);
}

void MainWindow::clearPilots() {
    list_->clear();
    for (const pinned::Channel &c : std::as_const(pinned_)) {
        const QString type = c.hdzero ? QStringLiteral("HDZero") : tr("Analog");
        auto *it = new QListWidgetItem;
        it->setData(Qt::UserRole, c.mhz());
        it->setData(PinKeyRole, c.key());
        it->setData(NameRole, QStringLiteral("%1  %2 MHz  %3").arg(c.name).arg(c.mhz(), 0, 'f', 0).arg(type));
        it->setText(it->data(NameRole).toString());
        it->setData(PilotDelegate::PinnedRole, true);
        it->setData(PilotDelegate::DigitalRole, c.hdzero);
        it->setData(PilotDelegate::TitleRole, c.name);
        it->setData(PilotDelegate::DetailRole, QStringLiteral("%1 MHz \u00b7 %2").arg(c.mhz(), 0, 'f', 0).arg(type));
        it->setToolTip(tr("Pinned channel: click to watch it. Right-click to unpin it."));
        list_->addItem(it);
    }
}

void MainWindow::togglePin(const pinned::Channel &c) {
    const bool was = pinned::contains(pinned_, c);
    pinned_ = pinned::toggled(pinned_, c);
    pinned::save(pinned_);
    picker_->setPinned(pinned_);
    onPilots(QVector<Pilot>(pilots_));
    const QString what = c.hdzero ? c.name + QStringLiteral(" HDZero") : c.name;
    statusBar()->showMessage(was ? tr("%1 unpinned from the list").arg(what) : tr("%1 pinned to the list").arg(what),
                             5000);
}

void MainWindow::showPinnedMenu(const pinned::Channel &c, const QPoint &at) {
    auto *menu = new QMenu(this);  // popup() y no exec(), como choosePilotChannel
    menu->setAttribute(Qt::WA_DeleteOnClose);
    QAction *a = menu->addAction(tr("Unpin %1 from the list").arg(c.hdzero ? c.name + QStringLiteral(" HDZero")
                                                                           : c.name));
    a->setObjectName(QStringLiteral("unpinChannel"));
    connect(a, &QAction::triggered, this, [this, c] { togglePin(c); });
    menu->popup(at);
}

QString MainWindow::channelTag(double mhz) const {
    // para nombres de fichero: el canal, o todos los posibles si no se sabe cual ("R5-A4-F4")
    const chnames::Resolved r = chnames::resolve(mhz);
    return r.ambiguous() ? r.alternatives.join(QLatin1Char('-')) : r.name;
}

// Por que no hay conexion. En un movil, no: ya lo dicen el aviso de arriba y la zona del video, y debajo de las
// secciones salia una tercera vez, sin irse nunca. En un ordenador la barra de estado esta siempre
void MainWindow::showConnectionMessage(const QString &why) {
    if (shape_ == ScreenShape::Desktop) statusBar()->showMessage(why);
}

void MainWindow::watchPilot(double mhz) {
    // HDZero (normal o estrecho): su decodificador, en la frecuencia de su canal
    for (const Pilot &p : pilots_)
        if (listed(p) && qAbs(p.freqMHz - mhz) < 0.05) {
            const double hdz = chnames::hdzeroWatchMHz(p);
            if (hdz > 0) {
                emit requestWatchHdzero(hdz);
                return;
            }
        }
    emit requestWatch(mhz);
}

void MainWindow::rewatch() {
    if (watching_ <= 0) return;
    if (lastStatus_.hdzero) emit requestWatchHdzero(watching_);
    else emit requestWatch(watching_);
}

bool MainWindow::listed(const Pilot &p) const {
    return !p.isDigital() || expMode_ || chnames::hdzeroWatchMHz(p) > 0;
}

const Pilot *MainWindow::digitalPilotAt(double mhz) const {
    for (const Pilot &p : pilots_)
        if (p.isDigital() && listed(p) && qAbs(p.freqMHz - mhz) < 4) return &p;
    return nullptr;
}

void MainWindow::onPilots(const QVector<Pilot> &pilots) {
    pilots_ = pilots;
    for (Pilot &p : pilots_) chnames::apply(p);  // canales que se confunden: todos, o el que eligio el usuario
    const double sel = list_->currentItem() ? list_->currentItem()->data(Qt::UserRole).toDouble() : 0;
    clearPilots();
    for (const Pilot &p : pilots_) {
        if (!listed(p)) continue;
        const chnames::Resolved ch = chnames::resolved(p);
        const QString n = ch.label();
        QString text = n.isEmpty() ? QStringLiteral("%1 MHz").arg(p.freqMHz, 0, 'f', 0)
                                   : QStringLiteral("%1  %2 MHz").arg(n).arg(p.freqMHz, 0, 'f', 0);
        if (!p.stdName.isEmpty()) text += QStringLiteral("  ") + p.stdName;
        if (p.isDigital()) {
            text = p.name.isEmpty() ? QStringLiteral("%1 MHz").arg(p.freqMHz, 0, 'f', 0)
                                    : QStringLiteral("%1  %2 MHz").arg(p.name).arg(p.freqMHz, 0, 'f', 0);
            text += QStringLiteral("  ") + statustext::digitalKind(p);
        }
        auto *it = new QListWidgetItem;
        it->setData(Qt::UserRole, p.freqMHz);
        it->setData(NameRole, text);
        const pilotcard::Lines card = pilotcard::lines(p, n);
        it->setData(PilotDelegate::TitleRole, card.title);
        it->setData(PilotDelegate::DetailRole, card.detail);
        setPilotSnr(it, p.snrDb);
        it->setData(PilotDelegate::DigitalRole, p.isDigital());
        if (ch.ambiguous())
            it->setToolTip(tr("%1 MHz is between several standard channels (%2): from the frequency alone it is not "
                              "possible to tell which one. Right-click to say which one is yours.")
                               .arg(p.freqMHz, 0, 'f', 1)
                               .arg(p.altNames.join(QStringLiteral(", "))));
        else if (p.nameChosen)
            it->setToolTip(tr("Channel %1, as you chose (it could also be %2). Right-click to change it.")
                               .arg(p.name, p.altNames.mid(1).join(QStringLiteral(", "))));
        if (p.isDigital()) {
            QFont f = it->font();
            f.setItalic(true);
            it->setFont(f);
            if (chnames::hdzeroWatchMHz(p) > 0)
                it->setToolTip(tr("HDZero on %1: click to watch it. It needs 40 MS/s on a USB 3 port.")
                                   .arg(chnames::resolved(p).label()));
            else
                it->setToolTip(tr("Digital signal, %1 MHz wide: its video cannot be shown (this program decodes "
                                  "analog video and HDZero only). In developer mode you can record its raw signal "
                                  "(Record IQ).")
                                   .arg(p.bwMHz, 0, 'f', 1));
        }
        list_->addItem(it);
        if (qAbs(p.freqMHz - sel) < 1) list_->setCurrentItem(it);
    }
    showWatching(lastStatus_);  // la lista nueva: otra vez resaltado lo que se ve
}

// La SNR de la tarjeta (y del texto de la fila): la del escaneo o, viendo ese piloto, la que mide la radio
void MainWindow::setPilotSnr(QListWidgetItem *it, double snrDb) {
    it->setText(QStringLiteral("%1   %2 dB").arg(it->data(NameRole).toString()).arg(snrDb, 0, 'f', 1));
    it->setData(PilotDelegate::SnrRole, snrDb);
}

// La tarjeta de lo que se ve, resaltada: la de frecuencia mas cercana (la misma tolerancia que digitalPilotAt: HDZero
// se ve en la frecuencia de su canal, no en la medida, 5658 / 5657,2); un fijado gana si es justo su canal. Sigue la
// SNR de la radio; si no, se quedaria con la del escaneo. Un canal fijado no tiene SNR de escaneo: solo la de ahora
// mientras se ve, y al dejar de verlo, ninguna.
void MainWindow::showWatching(const RadioStatus &s) {
    QListWidgetItem *best = nullptr;
    double bestOff = 4;
    for (int i = 0; watching_ > 0 && i < list_->count(); i++) {
        const double off = qAbs(list_->item(i)->data(Qt::UserRole).toDouble() - watching_);
        if (off < bestOff) best = list_->item(i), bestOff = off;
    }
    for (int i = 0; i < list_->count(); i++) {
        QListWidgetItem *it = list_->item(i);
        if (it->data(PilotDelegate::WatchingRole).toBool() != (it == best))
            it->setData(PilotDelegate::WatchingRole, it == best);
        if (it != best && it->data(PilotDelegate::PinnedRole).toBool() && it->data(PilotDelegate::SnrRole).isValid()) {
            it->setData(PilotDelegate::SnrRole, QVariant());
            it->setText(it->data(NameRole).toString());
        }
    }
    if (best && s.snrDb >= 0) setPilotSnr(best, s.snrDb);
}

void MainWindow::choosePilotChannel(double mhz, const QPoint &at) {
    const Pilot *p = nullptr;
    for (const Pilot &x : pilots_)
        if (qAbs(x.freqMHz - mhz) < 0.05) p = &x;
    if (!p || p->altNames.size() < 2) return;  // un solo canal posible: nada que elegir
    auto *menu = new QMenu(this);  // popup() y no exec(), como chooseScanChannels
    menu->setAttribute(Qt::WA_DeleteOnClose);
    menu->addSection(tr("Which channel is it? (%1 MHz)").arg(mhz, 0, 'f', 1));
    for (const QString &n : p->altNames) {
        QAction *a = menu->addAction(QStringLiteral("%1   %2 MHz").arg(n).arg(chnames::channelMHz(n), 0, 'f', 0));
        a->setCheckable(true);
        a->setChecked(p->nameChosen && n == p->name);
        connect(a, &QAction::triggered, this,
                [this, was = p->altNames.join(QLatin1Char('/')), n] { pilotChannelChosen(was, n); });
    }
    menu->popup(at);
}

void MainWindow::pilotChannelChosen(const QString &was, const QString &now) {
    chnames::choose(now);
    onPilots(QVector<Pilot>(pilots_));  // con el nombre elegido (lista, OSD, ficheros)
    onStatus(lastStatus_);
    statusBar()->showMessage(tr("%1 will be shown as %2 from now on").arg(was, now), 6000);
}

void MainWindow::onStatus(const RadioStatus &s) {
    const bool wasUnsupported = lastStatus_.unsupported;
    lastStatus_ = s;
    c5Full_->setVisible(s.fullDetail || c5Full_->isChecked());  // elegida, se ve aunque la placa no pueda
    watching_ = s.mode == RadioMode::Watch ? s.watchMHz : 0;
    // Viendo una senal digital de la lista: sin imagen (no se decodifica), con un aviso en su lugar. Si el
    // decodificador analogico engancha, ahora hay video analogico en ese canal (la lista es de un escaneo anterior).
    const Pilot *dp = watching_ > 0 && !s.locked ? digitalPilotAt(watching_) : nullptr;
    // HDZero elegido a mano, sin escanear: como si fuera de la lista (busca su imagen, y lo dice)
    Pilot manualHdz;
    if (!dp && watching_ > 0 && !s.locked && s.hdzero) {
        manualHdz = chnames::hdzeroPilot(watching_);
        dp = &manualHdz;
    }
    if (bool(dp) != digitalWatch_ || (dp && qAbs(dp->freqMHz - digitalPilot_.freqMHz) > 0.5)) {
        digitalWatch_ = dp != nullptr;
        if (dp) {
            digitalPilot_ = *dp;
            video_->clear();
        }
        updatePlaceholder();
    } else if (dp && s.unsupported != wasUnsupported) {
        updatePlaceholder();  // el VTX acaba de decir su modo
    }
    updateRecordButton();
    updateMediaButtons();
    // una senal digital no se retoma al abrir el programa (no habria imagen; HDZero tampoco: se retomaria como analogico)
    if (watching_ > 0 && !digitalWatch_ && !s.hdzero && qAbs(watching_ - lastSaved_) > 0.5 &&
        s.chip != QLatin1String("demo")) {
        lastSaved_ = watching_;
        appSettings().setValue("lastMHz", watching_);
    }
    showWatching(s);
    picker_->setWatching(watching_, s.hdzero);
    video_->setOsd(statustext::osd(s, digitalWatch_ ? &digitalPilot_ : nullptr));
    info_->setText(statustext::info(s, devMode_));
    vtxMHz_ = tuning_.update({s.atMs, watching_, s.offMHz});
    updateTuningHint();
}

void MainWindow::toggleFullScreen() {
    const bool fs = videoFullScreen_ = !videoFullScreen_;
    if (fs) showSection(Section::Video);
    nav_->setVisible(!fs);
    side_->setVisible(!fs);
    updateStatusBar();
    menuBar()->setVisible(!fs);
    // al salir, como estaba, entera: maximizada o no y, en el navegador, a pantalla completa (Qt la abre asi: llena
    // la pagina sin marco). Normal, quedaba como una ventana de escritorio, con su barra y los botones de reducir y
    // ampliar
    if (fs) {
        beforeFullScreen_ = windowState();
        showFullScreen();
    } else {
        setWindowState(beforeFullScreen_);
    }
    fullScreenBtn_->setIcon(icons::make(fs ? icons::Kind::ExitFullScreen : icons::Kind::FullScreen, Qt::white));
    retranslateFullScreen();
    updateAlert();
    update_->setFullScreen(fs);
    updateTuningHint();
    emit videoFullScreenChanged(fs);
}

void MainWindow::offerUpdate(const QString &version, const QString &notes, bool installable) {
    update_->offer(version, notes, installable);
}

bool MainWindow::checkUpdates() const { return checkUpdatesAct_->isChecked(); }

void MainWindow::closeEvent(QCloseEvent *e) {
    if (videoFullScreen_) toggleFullScreen();
    if (dvr_->isRecording()) {  // terminar el MP4 (sin su indice no se podria abrir); el backend aun existe aqui
        videoBackend()->setFrameTap({});
        dvr_->waitFinished();
    }
    snapPool_.waitForDone();  // capturas PNG a medio guardar: terminarlas antes de destruir la ventana
    appSettings().setValue("geometry", saveGeometry());
    appSettings().sync();
    e->accept();
}

// del que esta elegido al de al lado, dando la vuelta; sin ninguno elegido, el primero (o el ultimo, hacia atras)
void MainWindow::stepPilot(int step) {
    const int n = list_->count();
    if (n == 0) return;
    const int row = list_->currentRow();
    const int next = row < 0 ? (step > 0 ? 0 : n - 1) : (row + step + n) % n;
    list_->setCurrentRow(next);
    watchPilot(list_->item(next)->data(Qt::UserRole).toDouble());
}
