#include "action_button.h"
#include "analyzer_style.h"
#include "channel_analyzer.h"
#include "elrs_analyzer.h"
#include "main_window.h"
#include "driver_install.h"
#include "app_name.h"
#include "c5_firmware.h"
#include "app_settings.h"
#include "icons.h"
#include "pilot_card.h"
#include "pilot_delegate.h"
#include "receiver_picker.h"
#include "status_text.h"
#include "theme.h"
#include "update_banner.h"

#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QStorageInfo>
#include <QThreadPool>
#include <QToolButton>
#include <QTimer>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QAbstractSpinBox>
#include <QScreen>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QScroller>
#include <QSettings>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QUrl>
#include <QVBoxLayout>

#include <utility>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#endif

#include "channel_names.h"
#include "i18n.h"
#include "log.h"
#include "scan_channels_dialog.h"
#include "spectrum.h"  // kp::fpv_channels(): la tabla de canales de kepyur
#include "video_recorder.h"
#include "video_mosaic.h"
#include "video_widget.h"

namespace {
#ifdef _WIN32
// WinUSB no sostiene de forma estable las ~24.400 transferencias/s de 40 MS/s (la version web de kepyur
// tambien ve a 20). Misma imagen: el filtro RX deja +-10 MHz en ambos casos. El escaneo sigue a 40 MS/s.
constexpr int kDefaultRateIndex = 1;  // 20 MS/s
#else
constexpr int kDefaultRateIndex = 0;  // 40 MS/s
#endif
constexpr int kVideoSideWidth = 260;  // los controles de Video, a la izquierda de la imagen
// un movil en vertical: la imagen va debajo de sus controles, a todo el ancho: como poco este alto (240 x 180, 4:3)
constexpr int kPortraitVideoHeight = 180;

// las barras de desplazamiento en un movil (MainWindow::setShape): finas, sin flechas ni fondo
const char kThinScrollBars[] = R"(
QScrollBar:vertical { width: 5px; background: transparent; margin: 0; }
QScrollBar:horizontal { height: 5px; background: transparent; margin: 0; }
QScrollBar::handle { background: palette(mid); border-radius: 2px; }
QScrollBar::handle:vertical { min-height: 24px; }
QScrollBar::handle:horizontal { min-width: 24px; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; border: none; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
)";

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

namespace {
// La rueda desplaza la pagina. Un desplegable o un numero sin el foco no la usa (Qt la usa siempre): al pasar por
// encima cambiaba un ajuste sin querer. Con event->ignore() sigue hasta el area de desplazamiento.
class WheelToPage : public QObject {
public:
    using QObject::QObject;
    void guard(QWidget *w) {
        w->setFocusPolicy(Qt::StrongFocus);  // por defecto tambien la rueda da el foco
        w->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *o, QEvent *e) override {
        if (e->type() != QEvent::Wheel || static_cast<QWidget *>(o)->hasFocus()) return false;
        e->ignore();
        return true;
    }
};
}  // namespace

MainWindow::MainWindow(Backend *backend, const QList<Backend *> &c5s, QWidget *parent)
    : QMainWindow(parent), backend_(backend), c5s_(c5s) {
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
    showSection(Section::Channels);

    videoOn_ = receivers::videoOn(rtlState(), c5State(), videoPick_->prefer());
    videoC5_ = c5s_.value(0);
    updateRadioControls();
    if (backend_) connectBackend(backend_);
    for (Backend *b : c5s_) connectBackend(b);
    connectRequests();
    if (!backend_) hideRtlOnly();
    hidePlatformOnly();
    connectControls();
    // seleccion guardada (sin clave = todos); llega al backend antes de cualquier escaneo (cola del hilo)
    scanChannels_ = appSettings().value("scanChannels").toStringList();
    if (ScanChannelsDialog::frequencies(scanChannels_).isEmpty()) scanChannels_.clear();
    emit requestScanChannels(ScanChannelsDialog::frequencies(scanChannels_));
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

// sin adaptador no funciona nada: se avisa arriba, de lado a lado, y se puede conectar desde cualquier seccion
QWidget *MainWindow::buildAlert() {
    alert_ = new QWidget;
    alert_->setObjectName(QStringLiteral("noAdapter"));
    alert_->setAttribute(Qt::WA_StyledBackground);  // un QWidget no pinta el fondo de su hoja de estilo sin esto
    alert_->setStyleSheet(QStringLiteral("#noAdapter { background: %1; }"
                                         "QLabel { color: white; font-weight: bold; }"
                                         "QPushButton { color: white; background: transparent; padding: 3px 12px;"
                                         " border: 1px solid white; border-radius: 5px; }"
                                         "QPushButton:hover, QPushButton:focus { color: %1; background: white; }")
                              .arg(kAlertColour.name()));
    auto *row = new QHBoxLayout(alert_);
    row->setContentsMargins(12, 6, 12, 6);
    alertText_ = new QLabel;
    alertText_->setWordWrap(true);  // en un movil, en dos lineas al lado del boton
    alertBtn_ = new QPushButton;
    alertBtn_->setObjectName(QStringLiteral("alertConnect"));
    connect(alertBtn_, &QPushButton::clicked, this, [this] { connectAdapter(true); });
    row->addWidget(alertText_, 1);
    row->addWidget(alertBtn_);
    return alert_;
}

// conectando (~5 s) aun no se sabe si falta; en pantalla completa, solo el video (que ya dice que se ha perdido)
void MainWindow::updateAlert() { alert_->setVisible(!open_ && !opening_ && !videoFullScreen_); }

void MainWindow::setWifiScanner(WifiScanner *s) {
    analyzer_->setWifiScanner(s);
    elrs_->setWifiScanner(s);
}

// las paginas, en el orden de Section. Los analizadores, con barras de desplazamiento: si no, la ventana no podria
// ser mas pequena que el mayor de los dos, tampoco viendo el video
void MainWindow::buildPages() {
    pages_ = new QStackedWidget;
    analyzer_ = new ChannelAnalyzer(backend_);
    elrs_ = new ElrsAnalyzer(backend_);
    connect(analyzer_, &ChannelAnalyzer::runningChanged, this, [this](bool on) { analyzerRunning(analyzer_, on); });
    connect(analyzer_, &ChannelAnalyzer::racingChanged, this, &MainWindow::racingChanged);
    connect(analyzer_, &ChannelAnalyzer::racingChanged, update_, &UpdateBanner::setRacing);
    connect(update_, &UpdateBanner::updateRequested, this, &MainWindow::updateRequested);
    connect(elrs_, &ElrsAnalyzer::runningChanged, this, [this](bool on) { analyzerRunning(elrs_, on); });
    analyzer_->setRunningElsewhere([this] { return runningBesides(analyzer_); });
    elrs_->setRunningElsewhere([this] { return runningBesides(elrs_); });
    for (Backend *c5 : c5s_) {
        analyzer_->addEsp32c5(c5);
        elrs_->addEsp32c5(c5);
    }
    auto *wheel = new WheelToPage(this);
    for (QWidget *w : {static_cast<QWidget *>(analyzer_), static_cast<QWidget *>(elrs_)}) {
        for (auto *c : w->findChildren<QComboBox *>()) wheel->guard(c);
        for (auto *c : w->findChildren<QAbstractSpinBox *>()) wheel->guard(c);
        auto *scroll = new QScrollArea;
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setWidget(w);
        // con el dedo (movil): arrastrar desplaza la pagina; sin esto solo se podia con la barra, finisima. Solo con
        // toques: el raton sigue igual (medir anchos arrastrando sobre la grafica)
        QScroller::grabGesture(scroll->viewport(), QScroller::TouchGesture);
        pages_->addWidget(scroll);
        thinBars_ << scroll->verticalScrollBar() << scroll->horizontalScrollBar();
    }
    pages_->addWidget(buildVideoPage());
}

// Video: el panel de pilotos y la imagen; encima de ella, el aviso mientras un analizador mide
QWidget *MainWindow::buildVideoPage() {
    auto *page = new QWidget;
    auto *h = videoBody_ = new QBoxLayout(QBoxLayout::LeftToRight, page);
    h->setContentsMargins(6, 6, 6, 6);
    h->addWidget(buildSide());
    setupVideo();
    auto *v = new QVBoxLayout;
    busy_ = new QWidget;
    busy_->setObjectName(QStringLiteral("busy"));
    auto *row = new QHBoxLayout(busy_);
    row->setContentsMargins(6, 2, 0, 2);
    busyText_ = new QLabel;
    busyText_->setWordWrap(true);
    busyStopBtn_ = new ActionButton(ActionButton::Action::Stop);
    busyStopBtn_->setObjectName(QStringLiteral("stopAnalysis"));
    connect(busyStopBtn_, &QPushButton::clicked, this, [this] {
        // el que mide con la radio del video (el que lo quita); el que mida con otra sigue
        if (analyzer_->measuringWith() == videoBackend()) analyzer_->stop();
        if (elrs_->measuringWith() == videoBackend()) elrs_->stop();
    });
    row->addWidget(busyText_, 1);
    row->addWidget(busyStopBtn_);
    busy_->hide();
    v->addWidget(busy_);
    v->addWidget(buildTuningHint());
    v->addWidget(mosaic_, 1);
    h->addLayout(v, 1);
    return page;
}

// El VTX parece estar lejos de lo sintonizado (src/tuning_hint.h). Solo avisa: sintonizar es cosa del usuario
QWidget *MainWindow::buildTuningHint() {
    tuningHint_ = new QWidget;
    tuningHint_->setObjectName(QStringLiteral("tuningHint"));
    auto *row = new QHBoxLayout(tuningHint_);
    row->setContentsMargins(6, 2, 0, 2);
    tuningHeat_ = new QLabel;  // el termometro: puede ser el VTX caliente (updateIcons lo pinta)
    tuningHeat_->setObjectName(QStringLiteral("tuningHeat"));
    tuningText_ = new QLabel;
    tuningText_->setObjectName(QStringLiteral("tuningText"));
    tuningText_->setWordWrap(true);
    tuneBtn_ = new QPushButton;
    tuneBtn_->setObjectName(QStringLiteral("tuneToVtx"));
    connect(tuneBtn_, &QPushButton::clicked, this, [this] {
        if (!vtxMHz_) return;
        const double mhz = *vtxMHz_;
        forgetTuning();  // hasta que sintonice aun llegan lecturas del canal de antes
        emit requestWatch(mhz);
    });
    ignoreTuningBtn_ = new QPushButton;
    ignoreTuningBtn_->setObjectName(QStringLiteral("ignoreTuning"));
    connect(ignoreTuningBtn_, &QPushButton::clicked, this, [this] {
        tuning_.ignore();
        vtxMHz_.reset();
        updateTuningHint();
    });
    row->addWidget(tuningHeat_);
    row->addWidget(tuningText_, 1);
    row->addWidget(tuneBtn_);
    row->addWidget(ignoreTuningBtn_);
    tuningHint_->hide();
    return tuningHint_;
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
}

// lo que quedo pendiente al arrancar (startup), una sola vez: con el adaptador conectado y Video a la vista
void MainWindow::startPendingVideo() {
    if (!open_ || pages_->currentIndex() != static_cast<int>(Section::Video)) return;
    const double mhz = std::exchange(pendingWatch_, 0.0);
    const bool scan = std::exchange(pendingScan_, false);
    if (mhz > 0) emit requestWatch(mhz);
    else if (scan) emit requestScan();
}

// panel de la izquierda: conectar, escanear, pilotos, canal manual, ajustes de desarrollador y la grabacion
QWidget *MainWindow::buildSide() {
    side_ = new QWidget;
    side_->setFixedWidth(kVideoSideWidth);
    auto *left = new QVBoxLayout(side_);
    left->setContentsMargins(0, 0, 0, 0);

    connectBtn_ = new QPushButton;
    connectBtn_->setObjectName(QStringLiteral("connect"));
    scanBtn_ = new QPushButton;
    stopBtn_ = new QPushButton;
    recBtn_ = new QPushButton;
    snapBtn_ = new QPushButton;
    dvrBtn_ = new QPushButton;
    scanBtn_->setObjectName(QStringLiteral("scan"));
    scanBtn_->setProperty("primary", true);  // la accion principal: resaltada en los temas propios (src/theme.cpp)
    left->addWidget(connectBtn_);
    videoPick_ = new ReceiverPicker(receivers::Task::Video, "video/receiver");
    videoPick_->setObjectName(QStringLiteral("videoReceiver"));
    videoPick_->hide();  // con el RTL y un C5 abiertos (chooseVideoRadio)
    connect(videoPick_, &ReceiverPicker::changed, this, [this] { chooseVideoRadio(); });
    left->addWidget(videoPick_);
    auto *scanRow = new QHBoxLayout;
    scanRow->setSpacing(4);
    scanRow->addWidget(scanBtn_, 1);
    scanCfgBtn_ = new QToolButton;
    scanCfgBtn_->setText(QString(QChar(0x2699)));  // engranaje
    scanCfgBtn_->setMinimumWidth(scanBtn_->sizeHint().height());
    scanRow->addWidget(scanCfgBtn_);
    left->addLayout(scanRow);

    pilotsLabel_ = new QLabel;
    left->addWidget(pilotsLabel_);
    list_ = new QListWidget;
    list_->setObjectName(QStringLiteral("pilots"));
    list_->setItemDelegate(new PilotDelegate(list_));
    list_->setMouseTracking(true);  // borde de la tarjeta bajo el raton
    // cada tarjeta, del ancho de la lista: tomaban el de antes de salir la barra vertical, quedaban cortadas a la
    // derecha (la SNR) y salia una barra horizontal que no servia
    list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list_->setResizeMode(QListView::Adjust);
    // con el dedo (movil), arrastrar desplaza la lista, como la pagina del analizador
    list_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    QScroller::grabGesture(list_->viewport(), QScroller::TouchGesture);
    thinBars_ << list_->verticalScrollBar();
    left->addWidget(list_, 1);

    left->addWidget(buildChannelPicker());

    left->addWidget(buildDevBox());

    left->addWidget(stopBtn_);
    auto *mediaRow = new QHBoxLayout;  // captura (PNG) y grabacion de video (MP4)
    mediaRow->setSpacing(4);
    mediaRow->addWidget(snapBtn_, 1);
    mediaRow->addWidget(dvrBtn_, 1);
    left->addLayout(mediaRow);
    left->addWidget(recBtn_);

    info_ = new QLabel;
    info_->setWordWrap(true);
    info_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    info_->setStyleSheet(QStringLiteral("QLabel{font-family:monospace;font-size:11px;}"));
    left->addWidget(info_);
    return side_;
}

// canal manual: "Canal manual..." (retranslate) y los canales de kepyur con sus MHz
QComboBox *MainWindow::buildChannelPicker() {
    channels_ = new QComboBox;
    channels_->addItem(QString(), 0.0);  // "Canal manual..." (retranslate)
    for (const auto &c : kp::fpv_channels())
        channels_->addItem(QStringLiteral("%1  %2 MHz").arg(c.name).arg(c.mhz, 0, 'f', 0), c.mhz);
    return channels_;
}

// Un boton redondo encima de la imagen (casi siempre oscura): claro sobre un circulo translucido, se ve en cualquier
// tema
QToolButton *MainWindow::overVideoButton(const char *name) {
    auto *b = new QToolButton;
    b->setObjectName(QLatin1String(name));
    b->setAutoRaise(true);
    b->setStyleSheet(QStringLiteral(
        "QToolButton { color: white; background: rgba(0,0,0,140); border: 1px solid rgba(255,255,255,90);"
        " border-radius: 18px; min-width: 34px; max-width: 34px; min-height: 34px; max-height: 34px; padding: 0; }"
        "QToolButton:hover { background: rgba(0,0,0,190); } QToolButton::menu-indicator { image: none; }"));
    return b;
}

// El engranaje sobre la imagen (como el de YouTube), viendo con un C5: nitida (96 px por linea, la mitad de las
// lineas; con pitscope-c5, 128 px y dos tercios) o fluida (casi todas: 40-48 px; con pitscope-c5, 96), y en color o en
// blanco y negro (src/c5_video.h). Cada eleccion, un grupo
void MainWindow::buildVideoSettings() {
    videoSettings_ = overVideoButton("videoSettings");
    videoSettings_->setText(QString(QChar(0x2699)));  // engranaje
    videoSettings_->setPopupMode(QToolButton::InstantPopup);
    QFont f = videoSettings_->font();
    f.setPixelSize(22);
    videoSettings_->setFont(f);
    auto *menu = new QMenu(videoSettings_);
    // dos opciones que se excluyen, marcada la primera si el .ini dice true; al elegir, se guarda y va a la radio
    const auto choice = [this, menu](const char *key, QAction *&on, QAction *&off, const char *onName,
                                     const char *offName) {
        auto *group = new QActionGroup(menu);
        on = menu->addAction(QString());
        off = menu->addAction(QString());
        on->setObjectName(QLatin1String(onName));
        off->setObjectName(QLatin1String(offName));
        for (QAction *a : {on, off}) {
            a->setCheckable(true);
            group->addAction(a);
        }
        (appSettings().value(key, true).toBool() ? on : off)->setChecked(true);
        connect(group, &QActionGroup::triggered, this, [this, key, a = on] {
            appSettings().setValue(key, a->isChecked());
            sendVideoSettings();
        });
    };
    choice("video/c5Sharp", c5Sharp_, c5Smooth_, "c5Sharp", "c5Smooth");
    menu->addSeparator();
    choice("video/c5Color", c5Color_, c5Mono_, "c5Color", "c5Mono");
    videoSettings_->setMenu(menu);
    // pantalla completa: en un movil no hay tecla F, y el doble toque sobre la imagen no se adivina
    fullScreenBtn_ = overVideoButton("fullScreen");
    fullScreenBtn_->setIconSize(QSize(22, 22));
    fullScreenBtn_->setIcon(icons::make(icons::Kind::FullScreen, Qt::white));
    connect(fullScreenBtn_, &QToolButton::clicked, this, &MainWindow::toggleFullScreen);
    video_->setCornerWidgets({videoSettings_, fullScreenBtn_});
}

void MainWindow::sendVideoSettings() {
    const bool sharp = c5Sharp_->isChecked(), color = c5Color_->isChecked();
    toVideo([sharp, color](Backend *b) {
        b->setSharpVideo(sharp);
        b->setColorVideo(color);
    });
}

// modo desarrollador: velocidad de muestreo y ganancia
QWidget *MainWindow::buildDevBox() {
    devBox_ = new QWidget;
    auto *form = new QFormLayout(devBox_);
    form->setContentsMargins(0, 0, 0, 0);
    rate_ = new QComboBox;
    rate_->setObjectName(QStringLiteral("rate"));
    rate_->addItem(QString(), 1);
    rate_->addItem(QStringLiteral("20 MS/s"), 2);
    rate_->setCurrentIndex(qBound(0, appSettings().value("rateIndex", kDefaultRateIndex).toInt(), 1));
    gain_ = new QComboBox;
    gain_->setObjectName(QStringLiteral("gain"));
    gain_->addItem(QString(), -1.0);  // "AGC"
    for (int db : {10, 20, 30, 40, 50}) gain_->addItem(QStringLiteral("%1 dB").arg(db), double(db));
    gain_->setCurrentIndex(qBound(0, appSettings().value("gainIndex", 0).toInt(), gain_->count() - 1));
    rateLabel_ = new QLabel;
    gainLabel_ = new QLabel;
    form->addRow(rateLabel_, rate_);
    form->addRow(gainLabel_, gain_);
    return devBox_;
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

// lo que llega de cada radio: de la del video, a la pagina Video; de la otra, sus avisos a la barra de estado
void MainWindow::connectBackend(Backend *b) {
    connect(this, &MainWindow::openAsked, b, &Backend::setUserAsked);
    connect(this, &MainWindow::requestOpen, b, &Backend::openDevice);  // abrir y cerrar: todas
    connect(this, &MainWindow::requestClose, b, &Backend::closeDevice);
    connect(b, &Backend::frameReady, this, [this, b](const QImage &img, qint64 producedNs) {
        // senal digital: el decodificador analogico no tiene nada que mostrar (si saliera algo, seria ruido). HDZero
        // si: sus imagenes llegan antes de que el estado (cada 250 ms) diga que engancha
        if (b == videoBackend()) {
            if (!digitalWatch_ || lastStatus_.hdzero) video_->setFrame(img, producedNs);
        } else if (VideoWidget *tile = tiles_.value(b)) {
            tile->setFrame(img, producedNs);
        }
        b->frameConsumed();
    });
    connect(b, &Backend::opened, this, [this, b](bool ok, const QString &err) { radioOpened(b, ok, err); });
    connect(b, &Backend::lost, this, [this, b](const QString &msg) { radioLost(b, msg); });
    connect(b, &Backend::pilotsChanged, this, [this, b](const QVector<Pilot> &p) {
        if (b == videoBackend()) onPilots(p);
    });
    connect(b, &Backend::statusChanged, this, [this, b](const RadioStatus &s) {
        radio(b).status = s;
        if (b == videoBackend()) onStatus(s);
        else if (VideoWidget *tile = tiles_.value(b)) tile->setOsd(statustext::osd(s, nullptr));
    });
    connect(b, &Backend::message, this, [this](const QString &s) { statusBar()->showMessage(s, 8000); });
}

void MainWindow::toVideo(const std::function<void(Backend *)> &order) {
    Backend *b = videoBackend();
    if (b) QMetaObject::invokeMethod(b, [b, order] { order(b); });  // en el hilo de la radio
}

// las ordenes del video, a la radio del video (puede cambiar: chooseVideoRadio)
void MainWindow::connectRequests() {
    connect(this, &MainWindow::requestScan, this, [this] { toVideo([](Backend *b) { b->startScan(); }); });
    connect(this, &MainWindow::requestScanChannels, this, [this](const QVector<double> &mhz) {
        toVideo([mhz](Backend *b) { b->setScanChannels(mhz); });
    });
    connect(this, &MainWindow::requestWatch, this, [this](double mhz) {
        // a que radio va: en la prueba de la PR 119 (20/12) el C5 no recibio el 5847 del canal manual
        const Backend *b = videoBackend();
        KP_LOGI("video: ver %.1f MHz con %s", mhz, b ? qPrintable(b->name()) : "ninguna radio");
        toVideo([mhz](Backend *b) { b->watch(mhz); });
    });
    connect(this, &MainWindow::requestWatchHdzero, this, [this](double mhz) {
        toVideo([mhz](Backend *b) { b->watchHdzero(mhz); });
    });
    connect(this, &MainWindow::requestStop, this, [this] { toVideo([](Backend *b) { b->stop(); }); });
    connect(this, &MainWindow::requestWatchRate, this, [this](int sel) {
        toVideo([sel](Backend *b) { b->setWatchRate(sel); });
    });
    connect(this, &MainWindow::requestGain, this, [this](double db) { toVideo([db](Backend *b) { b->setGain(db); }); });
    connect(this, &MainWindow::requestRecord, this, [this](double seconds, const QString &prefix) {
        toVideo([seconds, prefix](Backend *b) { b->record(seconds, prefix); });
    });
}

receivers::RadioState MainWindow::rtlState() const {
    return backend_ ? radios_.value(backend_).state : receivers::RadioState::None;
}

receivers::RadioState MainWindow::c5State() const {
    using receivers::RadioState;
    if (c5s_.isEmpty()) return RadioState::None;
    RadioState best = RadioState::Closed;
    for (const Backend *b : c5s_) best = std::max(best, radios_.value(b).state);  // en el orden del enum
    return best;
}

// la placa del video: la de ahora mientras siga arriba y sin analizador; si no, otra (receivers::pickBoard). Sin
// ninguna arriba, la de ahora (lo que se conecta)
Backend *MainWindow::videoBoard(const Backend *keep) const {
    using receivers::RadioState;
    std::vector<receivers::Board> boards;
    for (const Backend *b : c5s_) {
        const RadioState s = radios_.value(b).state;
        const bool busy = b == analyzer_->measuringWith() || b == elrs_->measuringWith();
        boards.push_back({s == RadioState::Open || s == RadioState::Opening, busy});
    }
    const int i = receivers::pickBoard(boards, static_cast<int>(c5s_.indexOf(keep ? keep : videoC5_)));
    return i < 0 ? videoC5_ : c5s_[i];
}

void MainWindow::resetRadios(bool opening) {
    for (Backend *b : c5s_ + QList<Backend *>{backend_}) {
        if (!b) continue;
        radios_[b] = Radio{};
        if (opening) radios_[b].state = receivers::RadioState::Opening;
    }
}

void MainWindow::radioOpened(Backend *b, bool ok, const QString &err) {
    Radio &r = radio(b);
    r.state = ok ? receivers::RadioState::Open : receivers::RadioState::Closed;
    r.error = err;
    if (!chooseVideoRadio() && b == videoBackend()) onOpened(ok, err);
    else if (!ok && !err.isEmpty()) statusBar()->showMessage(err, 8000);  // la otra (sin placa C5: sin aviso)
    updateMosaic();
}

void MainWindow::radioLost(Backend *b, const QString &msg) {
    Radio &r = radio(b);
    r.state = receivers::RadioState::Closed;
    r.error = msg;
    r.status = RadioStatus{};
    if (b == videoBackend()) onLost(msg);
    else statusBar()->showMessage(msg, 8000);
    chooseVideoRadio();  // si queda otra abierta, el video sigue con ella
    updateMosaic();
}

// La radio del video que toca (receivers::videoOn). Si es otra: la de antes deja de ver y la pagina pasa a la nueva,
// con su estado (conectando, lista, error)
bool MainWindow::chooseVideoRadio(Backend *wantBoard) {
    using receivers::RadioState;
    // en el mosaico se elige tocando la imagen
    videoPick_->setVisible(rtlState() == RadioState::Open && c5State() == RadioState::Open && !mosaicOn());
    const receivers::Receiver want = receivers::videoOn(rtlState(), c5State(), videoPick_->prefer());
    Backend *board = want == receivers::Receiver::Esp32c5 ? videoBoard(wantBoard) : videoC5_;
    if (want == videoOn_ && board == videoC5_) return false;
    if (dvr_->isRecording()) toggleVideoRecording();  // la grabacion es de la imagen de esa radio
    // la de antes deja de ver; en el mosaico sigue en su imagen (el escaneo si se para: sus pilotos son del panel)
    const Radio &old = radio(videoBackend());
    if (old.state == RadioState::Open &&
        (old.status.mode == RadioMode::Scan || (old.status.mode == RadioMode::Watch && !mosaicOn())))
        toVideo([](Backend *b) { b->stop(); });
    videoOn_ = want;
    videoC5_ = board;
    video_->clear();
    updateRadioControls();
    const Radio &now = radio(videoBackend());
    if (now.state == RadioState::Opening) {
        opening_ = true;
        open_ = false;
        screen_ = Screen::Connecting;
        updateConnectButton();
        updatePlaceholder();
    } else {
        onOpened(now.state == RadioState::Open, now.error);
    }
    onStatus(now.status);
    analyzerRunning(nullptr, false);  // el aviso de encima del video: si un analizador mide con esta
    retranslate();
    updateMosaic();
    return true;
}

// lo que solo sirve viendo con el RTL8812BU: la velocidad de muestreo (el C5 va siempre a 20 MS/s), los canales del
// escaneo (el C5 barre toda la banda) y grabar I/Q; y con el C5, su imagen
void MainWindow::updateRadioControls() {
    const bool rtl = rtlVideo();
    videoSettings_->setVisible(!rtl);
    rateLabel_->setVisible(rtl);
    rate_->setVisible(rtl);
    scanCfgBtn_->setVisible(rtl);
    recBtn_->setVisible(rtl && devMode_);
}

bool MainWindow::mosaicOn() const { return mosaicAct_ && mosaicAct_->isChecked(); }

QList<Backend *> MainWindow::allRadios() const {
    QList<Backend *> all;
    if (backend_) all << backend_;
    return all + c5s_;
}

bool MainWindow::showsTile(const Backend *b) const {
    return radios_.value(b).state == receivers::RadioState::Open && b != analyzer_->measuringWith() &&
           b != elrs_->measuringWith();
}

// los nombres de las radios no se traducen; con varias placas, su numero
QString MainWindow::radioName(const Backend *b) const {
    if (b == backend_) return QStringLiteral("RTL8812BU");
    if (c5s_.size() < 2) return QStringLiteral("ESP32-C5");
    return QStringLiteral("ESP32-C5 %1").arg(c5s_.indexOf(b) + 1);
}

// la imagen de una radio que no se controla: como video_ (forma, recorte, OSD), y tocarla pasa a controlarla
VideoWidget *MainWindow::newTile(Backend *b) {
    auto *tile = new VideoWidget;
    tile->setObjectName(QStringLiteral("videoTile"));
    tile->setAspect(video_->aspect());
    tile->setCropOverscan(cropAct_->isChecked());
    tile->setOsdVisible(video_->osdVisible());
    tile->setPlaceholder(tr("%1\n\nClick to control it").arg(radioName(b)));
    tile->setOsd(statustext::osd(radio(b).status, nullptr));
    connect(tile, &VideoWidget::clicked, this, [this, b] { controlRadio(b); });
    connect(tile, &VideoWidget::doubleClicked, this, &MainWindow::toggleFullScreen);
    return tile;
}

QList<VideoWidget *> MainWindow::views() const { return QList<VideoWidget *>{video_} + tiles_.values(); }

// Las imagenes que tocan ahora: sin mosaico, solo la del video; con el, tambien cada radio abierta y libre
void MainWindow::updateMosaic() {
    if (!mosaic_) return;
    QList<QWidget *> shown;
    QHash<Backend *, VideoWidget *> kept;
    const Backend *video = videoBackend();
    for (Backend *b : allRadios()) {
        if (b == video) {
            shown << video_;
        } else if (mosaicOn() && showsTile(b)) {
            VideoWidget *tile = tiles_.take(b);
            kept[b] = tile ? tile : newTile(b);
            shown << kept[b];
        }
    }
    if (!shown.contains(video_)) shown.prepend(video_);
    // la que se toco aun esta en su clicked(): se borra despues
    for (VideoWidget *gone : std::as_const(tiles_)) gone->deleteLater();
    tiles_ = kept;
    video_->setSelected(shown.size() > 1);
    mosaic_->setViews(shown);
}

// tocar una imagen del mosaico: su radio pasa a ser la del video (se guarda como la elegida; la de antes sigue viendo)
void MainWindow::controlRadio(Backend *b) {
    const QSignalBlocker quiet(videoPick_);  // el cambio, con su placa (chooseVideoRadio)
    videoPick_->setPrefer(b == backend_ ? receivers::Prefer::Rtl8812bu : receivers::Prefer::Esp32c5);
    chooseVideoRadio(b);
}

// Sin mosaico sigue la radio que se controlaba; las demas dejan de ver (su imagen ya no esta)
void MainWindow::setMosaic(bool on) {
    appSettings().setValue("video/mosaic", on);
    const QList<Backend *> wereShown = tiles_.keys();
    chooseVideoRadio();
    updateMosaic();
    for (Backend *b : wereShown) {
        if (on || b == videoBackend() || !streaming(radio(b).status.mode)) continue;
        QMetaObject::invokeMethod(b, [b] { b->stop(); });
    }
}

// los botones y la lista de pilotos
void MainWindow::connectControls() {
    connect(connectBtn_, &QPushButton::clicked, this, [this] {
        if (opening_) return;
        if (open_) {
            emit requestClose();
            resetRadios(false);
            updateMosaic();
            open_ = false;
            video_->clear();
            list_->clear();
            onOpened(false, {});
            return;
        }
        connectAdapter(true);
    });
    connect(scanBtn_, &QPushButton::clicked, this, [this] {
        list_->clear();
        emit requestScan();
    });
    connect(scanCfgBtn_, &QToolButton::clicked, this, &MainWindow::chooseScanChannels);
    connect(stopBtn_, &QPushButton::clicked, this, [this] {
        emit requestStop();
        video_->clear();
    });
    connect(list_, &QListWidget::itemClicked, this, [this](QListWidgetItem *it) {
        watchPilot(it->data(Qt::UserRole).toDouble());
    });
    // Clic derecho en un piloto entre varios canales estandar: decir cual es (src/channel_names.h)
    list_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(list_, &QListWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        if (QListWidgetItem *it = list_->itemAt(pos)) choosePilotChannel(it->data(Qt::UserRole).toDouble(),
                                                                            list_->viewport()->mapToGlobal(pos));
    });
    connect(channels_, &QComboBox::activated, this, [this] { watchChannelFromCombo(); });
    connect(rate_, &QComboBox::activated, this, [this] {
        appSettings().setValue("rateIndex", rate_->currentIndex());
        emit requestWatchRate(rate_->currentData().toInt());
        rewatch();  // la tasa se aplica en el siguiente watch()
    });
    connect(gain_, &QComboBox::activated, this, [this] {
        appSettings().setValue("gainIndex", gain_->currentIndex());
        emit requestGain(gain_->currentData().toDouble());
        rewatch();
    });
    connect(recBtn_, &QPushButton::clicked, this, &MainWindow::startRecording);
    connect(snapBtn_, &QPushButton::clicked, this, &MainWindow::takeSnapshot);
    connect(dvrBtn_, &QPushButton::clicked, this, &MainWindow::toggleVideoRecording);
    recCheck_ = new QTimer(this);
    recCheck_->setInterval(500);
    connect(recCheck_, &QTimer::timeout, this, &MainWindow::checkRecording);
    connect(video_, &VideoWidget::doubleClicked, this, &MainWindow::toggleFullScreen);
}

// La grabacion de video se termina en closeEvent(): main.cpp destruye el backend antes que la ventana.
MainWindow::~MainWindow() { snapPool_.waitForDone(); }  // por si se destruye sin closeEvent()

void MainWindow::buildMenus() {
#if defined(Q_OS_LINUX)
    // Barra de menu siempre dentro de la ventana: con el menu global de KDE (Garuda, KDE neon...) Qt la exporta
    // al panel superior y en la ventana no aparece (Archivo, Ver...). Con Qt 6.12 +
    // plasma-integration Qt::AA_DontUseNativeMenuBar no basta; esto si. KP_GLOBAL_MENU=1 deja el menu global.
    if (qEnvironmentVariableIntValue("KP_GLOBAL_MENU") != 1) menuBar()->setNativeMenuBar(false);
#endif
    buildFileMenu();
    buildViewMenu();
    buildOptionsMenu();
    buildLanguageMenu();
    helpMenu_ = menuBar()->addMenu(QString());
    manualAct_ = helpMenu_->addAction(QString(), this, [] { QDesktopServices::openUrl(QUrl(QString::fromLatin1(kRepoUrl))); });
    c5FirmwareAct_ = helpMenu_->addAction(QString(), this, [] { QDesktopServices::openUrl(QUrl(c5FirmwareUrl())); });
    c5FirmwareAct_->setObjectName(QStringLiteral("c5Firmware"));
    c5FirmwareAct_->setVisible(!c5s_.isEmpty());  // sin el C5 (solo el RTL) no hace falta
    aboutAct_ = helpMenu_->addAction(QString(), this, &MainWindow::showAbout);
}

// Archivo: captura y video, sus carpetas, la de las grabaciones de IQ, el registro, acceso directo y driver
// (Windows) y salir
void MainWindow::buildFileMenu() {
    fileMenu_ = menuBar()->addMenu(QString());
    // Los atajos S / R van en setupShortcuts() (funcionan tambien en pantalla completa); aqui solo se muestran
    snapAct_ = fileMenu_->addAction(QString(), this, &MainWindow::takeSnapshot);
    dvrAct_ = fileMenu_->addAction(QString(), this, &MainWindow::toggleVideoRecording);
    snapDirMenu_ = fileMenu_->addMenu(QString());
    snapDirOpenAct_ = snapDirMenu_->addAction(QString(), this, [this] {
        QDir().mkpath(snapshotsDir());
        QDesktopServices::openUrl(QUrl::fromLocalFile(snapshotsDir()));
    });
    snapDirChangeAct_ = snapDirMenu_->addAction(QString(), this, [this] { chooseMediaDir("snapshotDir", false); });
    videoDirMenu_ = fileMenu_->addMenu(QString());
    videoDirOpenAct_ = videoDirMenu_->addAction(QString(), this, [this] {
        QDir().mkpath(videosDir());
        QDesktopServices::openUrl(QUrl::fromLocalFile(videosDir()));
    });
    videoDirChangeAct_ = videoDirMenu_->addAction(QString(), this, [this] { chooseMediaDir("videoDir", true); });
    fileMenu_->addSeparator();
    recDirAct_ = fileMenu_->addAction(QString(), this, [this] {
        QDir().mkpath(recordingsDir());
        QDesktopServices::openUrl(QUrl::fromLocalFile(recordingsDir()));
    });
    logDirAct_ = fileMenu_->addAction(QString(), this, [] {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)));
    });
#ifdef _WIN32
    shortcutAct_ = fileMenu_->addAction(QString(), this, [this] {
        const QString lnk = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation) +
                            QStringLiteral("/%1.lnk").arg(kAppName);
        QFile::remove(lnk);
        if (QFile::link(QApplication::applicationFilePath(), lnk))
            statusBar()->showMessage(tr("Desktop shortcut created"), 6000);
        else
            QMessageBox::warning(this, kAppName, tr("Could not create the shortcut."));
    });
    driverAct_ = fileMenu_->addAction(QString(), this, &MainWindow::installDriver);
#endif
    fileMenu_->addSeparator();
    quitAct_ = fileMenu_->addAction(QString(), QKeySequence::Quit, this, &QWidget::close);
}

// Ver: forma de la imagen y recorte de bordes (se guardan)
void MainWindow::buildViewMenu() {
    viewMenu_ = menuBar()->addMenu(QString());
    aspectSection_ = viewMenu_->addSection(QString());
    auto *aspGrp = new QActionGroup(this);
    for (int i = 0; i < 3; ++i) {
        aspectActs_[i] = viewMenu_->addAction(QString());
        aspectActs_[i]->setCheckable(true);
        aspectActs_[i]->setData(i);
        aspGrp->addAction(aspectActs_[i]);
    }
    const int asp = qBound(0, appSettings().value("aspect", 0).toInt(), 2);
    aspectActs_[asp]->setChecked(true);
    video_->setAspect(static_cast<VideoWidget::Aspect>(asp));
    mosaic_->setAspect(asp == int(VideoWidget::Aspect::R16x9) ? 16.0 / 9.0 : 4.0 / 3.0);
    connect(aspGrp, &QActionGroup::triggered, this, [this](QAction *a) {
        appSettings().setValue("aspect", a->data().toInt());
        const auto aspect = static_cast<VideoWidget::Aspect>(a->data().toInt());
        for (VideoWidget *v : views()) v->setAspect(aspect);
        mosaic_->setAspect(aspect == VideoWidget::Aspect::R16x9 ? 16.0 / 9.0 : 4.0 / 3.0);
    });
    viewMenu_->addSeparator();
    cropAct_ = viewMenu_->addAction(QString());
    cropAct_->setCheckable(true);
    cropAct_->setChecked(appSettings().value("cropOverscan", true).toBool());
    video_->setCropOverscan(cropAct_->isChecked());
    connect(cropAct_, &QAction::toggled, this, [this](bool on) {
        appSettings().setValue("cropOverscan", on);
        for (VideoWidget *v : views()) v->setCropOverscan(on);
    });
    // con una sola radio posible (solo el RTL, la demo) no hay mosaico
    mosaicAct_ = viewMenu_->addAction(QString());
    mosaicAct_->setObjectName(QStringLiteral("mosaic"));
    mosaicAct_->setCheckable(true);
    mosaicAct_->setChecked(appSettings().value("video/mosaic", false).toBool());
    mosaicAct_->setVisible(c5s_.size() + (backend_ ? 1 : 0) > 1);
    connect(mosaicAct_, &QAction::toggled, this, &MainWindow::setMosaic);
    viewMenu_->addSeparator();
    buildThemeMenu();
    colourBlindAct_ = viewMenu_->addAction(QString());
    colourBlindAct_->setObjectName(QStringLiteral("colourBlind"));
    colourBlindAct_->setCheckable(true);
    colourBlindAct_->setChecked(colourBlind());
    connect(colourBlindAct_, &QAction::toggled, this, &MainWindow::setColourBlindColours);
    viewMenu_->addSeparator();
    fullScreenAct_ = viewMenu_->addAction(QString(), this, &MainWindow::toggleFullScreen);
    fullScreenAct_->setShortcutVisibleInContextMenu(true);
}

void MainWindow::bringToFront() {
    setWindowState((windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
    show();
    raise();
    activateWindow();
    QApplication::alert(this);  // si el escritorio no la deja ponerse delante: que pida atencion en la barra
    statusBar()->showMessage(tr("%1 was opened again: this is its window.").arg(QLatin1String(kAppName)), 8000);
}

// Ver > Colores para daltonicos (src/analyzer_style.h): se guarda y se ve al momento en todas las secciones
void MainWindow::setColourBlindColours(bool on) {
    appSettings().setValue("colourBlind", on);
    setColourBlind(on);
    // lo que ya rehace sus iconos y muestras al cambiar de tema lo hace tambien ahora; las tablas, aparte
    QList<QWidget *> all = findChildren<QWidget *>();
    all << this;
    for (QWidget *w : all) {
        QEvent e(QEvent::PaletteChange);
        QCoreApplication::sendEvent(w, &e);
        w->update();  // tarjetas, lista de pilotos, cascada: toman los colores al pintar
    }
    analyzer_->refreshColours();
    elrs_->refreshColours();
}

// Ver > Tema: el del sistema, claro u oscuro (src/theme.h); cambia al momento y se guarda
void MainWindow::buildThemeMenu() {
    themeMenu_ = viewMenu_->addMenu(QString());
    auto *grp = new QActionGroup(this);
    const theme::Theme all[] = {theme::Theme::System, theme::Theme::Light, theme::Theme::Dark};
    const QLatin1String names[] = {QLatin1String("themeSystem"), QLatin1String("themeLight"),
                                   QLatin1String("themeDark")};
    for (int i = 0; i < 3; ++i) {
        themeActs_[i] = themeMenu_->addAction(QString());
        themeActs_[i]->setObjectName(names[i]);
        themeActs_[i]->setCheckable(true);
        themeActs_[i]->setData(static_cast<int>(all[i]));
        themeActs_[i]->setChecked(all[i] == theme::setting());
        grp->addAction(themeActs_[i]);
    }
    connect(grp, &QActionGroup::triggered, this,
            [](QAction *a) { theme::apply(static_cast<theme::Theme>(a->data().toInt())); });
}

// Opciones: conectar al abrir, modo desarrollador, modo experimental...
void MainWindow::buildOptionsMenu() {
    optMenu_ = menuBar()->addMenu(QString());
    autoConnectAct_ = optMenu_->addAction(QString());
    autoConnectAct_->setCheckable(true);
    autoConnectAct_->setChecked(appSettings().value("autoConnect", true).toBool());
    connect(autoConnectAct_, &QAction::toggled, this, [](bool on) { appSettings().setValue("autoConnect", on); });
    onConnectSection_ = optMenu_->addSection(QString());
    auto *grp = new QActionGroup(this);
    resumeLastAct_ = optMenu_->addAction(QString());
    scanAct_ = optMenu_->addAction(QString());
    for (QAction *a : {resumeLastAct_, scanAct_}) {
        a->setCheckable(true);
        grp->addAction(a);
    }
    (appSettings().value("resumeLast", true).toBool() ? resumeLastAct_ : scanAct_)->setChecked(true);
    connect(resumeLastAct_, &QAction::toggled, this, [](bool on) { appSettings().setValue("resumeLast", on); });
    optMenu_->addSeparator();
    devModeAct_ = optMenu_->addAction(QString());
    devModeAct_->setCheckable(true);
    devModeAct_->setChecked(appSettings().value("developerMode", false).toBool());
    connect(devModeAct_, &QAction::toggled, this, [this](bool on) {
        appSettings().setValue("developerMode", on);
        applyDeveloperMode(on);
    });
    // Modo experimental: lo que aun no esta probado con equipos reales. Las senales digitales se detectan siempre al
    // escanear (src/kp_ext/digital_scan.h); HDZero se lista siempre (listed) y las demas solo con este modo.
    expModeAct_ = optMenu_->addAction(QString());
    expModeAct_->setObjectName(QStringLiteral("experimentalMode"));
    expModeAct_->setCheckable(true);
    expModeAct_->setChecked(appSettings().value("experimentalMode", false).toBool());
    connect(expModeAct_, &QAction::toggled, this, [this](bool on) {
        appSettings().setValue("experimentalMode", on);
        expMode_ = on;
        onPilots(pilots_);       // mostrar u ocultar las digitales ya encontradas
        onStatus(lastStatus_);   // y dejar de tratar como digital el canal que se esta viendo
        if (on) statusBar()->showMessage(tr("Experimental mode: other digital signals (DJI...) are listed too"), 8000);
    });
    optMenu_->addSeparator();
    checkUpdatesAct_ = optMenu_->addAction(QString());
    checkUpdatesAct_->setObjectName(QStringLiteral("checkUpdates"));
    checkUpdatesAct_->setCheckable(true);
    checkUpdatesAct_->setChecked(appSettings().value("checkUpdates", true).toBool());
    connect(checkUpdatesAct_, &QAction::toggled, this, [this](bool on) {
        appSettings().setValue("checkUpdates", on);
        emit checkUpdatesChanged(on);
    });
}

// Idioma: los nombres de cada idioma van siempre en ese idioma
void MainWindow::buildLanguageMenu() {
    langMenu_ = menuBar()->addMenu(QString());
    langGroup_ = new QActionGroup(this);
    langSystemAct_ = langMenu_->addAction(QString());
    langSystemAct_->setData(QString());
    langMenu_->addSeparator();
    QAction *en = langMenu_->addAction(QStringLiteral("English"));
    en->setData(QStringLiteral("en"));
    QAction *es = langMenu_->addAction(QStringLiteral("Español"));
    es->setData(QStringLiteral("es"));
    const QString cur = i18n::setting();
    for (QAction *a : {langSystemAct_, en, es}) {
        a->setCheckable(true);
        langGroup_->addAction(a);
        if (a->data().toString() == cur) a->setChecked(true);
    }
    connect(langGroup_, &QActionGroup::triggered, this, [](QAction *a) { i18n::apply(a->data().toString()); });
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

// Solo el C5: el analizador de 2,4 GHz aun no (receivers::canDo); del video, lo que es del RTL8812BU: el driver, la
// velocidad de muestreo (el C5 va siempre a 20 MS/s) y los canales del escaneo (el C5 barre toda la banda)
void MainWindow::hideRtlOnly() {
    nav_->hideSection(Section::Elrs);
    // Video no cuenta para el tamano minimo de la ventana (QStackedWidget toma el de la mayor: ~800 px), o en un movil
    // no bajaria del ancho de un ordenador y no se colocaria como un movil (setShape, que la hace caber)
    for (Section s : {Section::Elrs, Section::Video})
        pages_->widget(static_cast<int>(s))->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    for (QAction *a : {driverAct_, recDirAct_})
        if (a) a->setVisible(false);
}

// Lo que no tiene sentido en el navegador: no hay carpetas que abrir (el log va a la consola) y la app se cierra
// cerrando la pestana. Un menu sin nada que mostrar, tampoco
void MainWindow::hidePlatformOnly() {
#ifdef Q_OS_WASM
    for (QAction *a : {logDirAct_, quitAct_, checkUpdatesAct_}) a->setVisible(false);  // la web se actualiza sola
#endif
    const auto shown = fileMenu_->actions();
    const bool any =
        std::any_of(shown.begin(), shown.end(), [](QAction *a) { return a->isVisible() && !a->isSeparator(); });
    fileMenu_->menuAction()->setVisible(any);
}

void MainWindow::resizeEvent(QResizeEvent *e) {
    QMainWindow::resizeEvent(e);
    setShape(screenShape(size()));
    fitPortraitVideo();
}

// Movil: el analizador, con los ajustes plegables (ChannelAnalyzer::setShape). Las secciones: en vertical, en una
// barra abajo (a la izquierda quitaban el ancho que le falta al analizador); en horizontal, a la izquierda (abajo
// quitaban ~65 px de los ~330 de alto)
void MainWindow::setShape(ScreenShape s) {
    if (s == shape_) return;
    shape_ = s;
    analyzer_->setShape(s);
    nav_->setShape(s);
    navRow_->removeWidget(nav_);
    column_->removeWidget(nav_);
    if (s == ScreenShape::Portrait) column_->addWidget(nav_);
    else navRow_->insertWidget(0, nav_);
    // en un movil se desplaza con el dedo: las barras, finas, solo dicen por donde se va (las de siempre quitaban
    // ~14 px de ancho y tenian flechas que no se usan). En cada barra: en la ventana, la hoja cambiaba el tamano de
    // los demas controles (la ventana no bajaba de ~410 px de ancho)
    for (QScrollBar *bar : thinBars_)
        bar->setStyleSheet(s == ScreenShape::Desktop ? QString() : QString::fromLatin1(kThinScrollBars));
    updatePlaceholder();  // las teclas, solo en un ordenador
    statusBar()->setSizeGripEnabled(s == ScreenShape::Desktop);  // en un movil no se cambia el tamano de la pagina
    updateStatusBar();
    // Video en vertical: la imagen arriba, a todo el ancho, y sus controles debajo (abajo de todo, la imagen era lo
    // ultimo que se veia). En horizontal: al lado; debajo de los controles le quedaba una tira de ~140 px de alto
    // (Pixel 10 en Chrome, ~915 x 370)
    const bool stacked = s == ScreenShape::Portrait;
    videoBody_->setDirection(stacked ? QBoxLayout::BottomToTop : QBoxLayout::LeftToRight);
    side_->setMinimumWidth(stacked ? 0 : kVideoSideWidth);
    side_->setMaximumWidth(stacked ? QWIDGETSIZE_MAX : kVideoSideWidth);
    // en horizontal, sin el minimo de escritorio: no cabria en ~330 px de alto
    const QSize desktopMin = s == ScreenShape::Landscape ? QSize() : VideoWidget::kMinSize;
    mosaic_->setMinimumSize(stacked ? QSize(0, kPortraitVideoHeight) : desktopMin);
    fitPortraitVideo();
}

// En vertical, la imagen no mas alta que su forma (4:3) a todo el ancho: el resto, para la lista de pilotos
// La barra de estado: en un movil, solo con un mensaje (vacia, dejaba una franja debajo de las secciones). En
// pantalla completa, ninguna
void MainWindow::updateStatusBar() {
    const bool message = !statusBar()->currentMessage().isEmpty();
    statusBar()->setVisible(!videoFullScreen_ && (shape_ == ScreenShape::Desktop || message));
}

void MainWindow::fitPortraitVideo() {
    const bool stacked = shape_ == ScreenShape::Portrait;
    mosaic_->setMaximumHeight(stacked ? std::max(kPortraitVideoHeight, mosaic_->width() * 3 / 4) : QWIDGETSIZE_MAX);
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
    ScanChannelsDialog dlg(scanChannels_, this);
    if (dlg.exec() != QDialog::Accepted) return;
    scanChannels_ = dlg.selected();
    if (scanChannels_.isEmpty()) appSettings().remove("scanChannels");
    else appSettings().setValue("scanChannels", scanChannels_);
    emit requestScanChannels(ScanChannelsDialog::frequencies(scanChannels_));
    updateScanButton();
}

void MainWindow::updateScanButton() {
    const int n = int(ScanChannelsDialog::frequencies(scanChannels_).size());
    scanBtn_->setText(n == 0 ? tr("Scan 5.8 GHz") : n == 1 ? tr("Scan 1 channel") : tr("Scan %1 channels").arg(n));
    scanBtn_->setToolTip(n == 0 ? tr("Sweep the whole 5.3-5.9 GHz range") : scanChannels_.join(QStringLiteral(", ")));
    scanCfgBtn_->setToolTip(tr("Choose which channels to scan"));
}

void MainWindow::retranslate() {
    updateScanButton();
    stopBtn_->setText(tr("Stop"));
    updateRecordButton();
    updateMediaButtons();
    updateConnectButton();
    pilotsLabel_->setText(tr("Pilots found (click to watch):"));
    channels_->setItemText(0, tr("Manual channel..."));
    rate_->setItemText(0, tr("40 MS/s (USB 3)"));
    rate_->setToolTip(tr("Sample rate while watching a channel. 20 MS/s gives the same picture; "
                         "40 MS/s needs USB 3 and a fast host."));
    gain_->setItemText(0, tr("AGC"));
    gain_->setToolTip(tr("Receiver gain: automatic (AGC) or fixed."));
    rateLabel_->setText(tr("Sample rate"));
    videoSettings_->setToolTip(tr("Picture: Sharp has more detail (the OSD can be read), but not every line is "
                                  "refreshed in each picture; Smooth refreshes almost every line, with less detail. "
                                  "Black and white leaves out the board's colour."));
    c5Sharp_->setText(tr("Sharp"));
    c5Smooth_->setText(tr("Smooth"));
    c5Color_->setText(tr("Colour"));
    c5Mono_->setText(tr("Black and white"));
    gainLabel_->setText(tr("Gain"));

    fileMenu_->setTitle(tr("&File"));
    snapAct_->setText(tr("Take a &snapshot") + QStringLiteral("\tS"));
    snapDirMenu_->setTitle(tr("Snapshots folder"));
    videoDirMenu_->setTitle(tr("Videos folder"));
    for (QAction *a : {snapDirOpenAct_, videoDirOpenAct_}) a->setText(tr("Open"));
    for (QAction *a : {snapDirChangeAct_, videoDirChangeAct_}) a->setText(tr("Change..."));
    recDirAct_->setText(tr("Open &recordings folder"));
    logDirAct_->setText(tr("Open &log folder"));
    if (shortcutAct_) shortcutAct_->setText(tr("Create &desktop shortcut"));
    if (driverAct_) driverAct_->setText(tr("Install adapter &driver (WinUSB)..."));
    quitAct_->setText(tr("&Quit"));
    viewMenu_->setTitle(tr("&View"));
    aspectSection_->setText(tr("Picture shape"));
    aspectActs_[0]->setText(tr("4:3 (standard analog)"));
    aspectActs_[1]->setText(tr("16:9 (camera in widescreen mode)"));
    aspectActs_[2]->setText(tr("Stretch to the window"));
    cropAct_->setText(tr("Crop the borders (overscan)"));
    cropAct_->setToolTip(tr("Hide the dirty edges of the analog picture, as a TV does (3 % per side)"));
    mosaicAct_->setText(tr("&Mosaic: every receiver at once") + QStringLiteral("\tM"));
    mosaicAct_->setToolTip(tr("With several receivers (the adapter and ESP32-C5 boards), the picture of each one "
                              "side by side. The panel on the left controls the highlighted one: click another "
                              "picture to control it."));
    for (auto it = tiles_.cbegin(); it != tiles_.cend(); ++it)
        it.value()->setPlaceholder(tr("%1\n\nClick to control it").arg(radioName(it.key())));
    themeMenu_->setTitle(tr("&Theme"));
    themeActs_[0]->setText(tr("System"));
    themeActs_[1]->setText(tr("Light"));
    themeActs_[2]->setText(tr("Dark"));
    colourBlindAct_->setText(tr("Colour-blind friendly colours"));
    colourBlindAct_->setToolTip(tr("Clean, some interference and busy in blue, yellow and red, and channel marks "
                                   "that also differ in shape: full, half and crossed out"));
    fullScreenAct_->setText(tr("Full screen	F"));
    retranslateFullScreen();
    optMenu_->setTitle(tr("&Options"));
    autoConnectAct_->setText(tr("&Connect the adapter on startup"));
    devModeAct_->setText(tr("&Developer mode"));
    devModeAct_->setToolTip(tr("Shows sample rate, gain, IQ recording and the receiver's technical data"));
    checkUpdatesAct_->setText(tr("Check for new &versions"));
    checkUpdatesAct_->setToolTip(tr("Ask GitHub every hour whether there is a new version, and offer to install it"));
    expModeAct_->setText(tr("E&xperimental mode"));
    expModeAct_->setToolTip(tr("Features still being tested: the scan also lists the other digital signals "
                               "(DJI...), so you can see which channels are taken and record their signal "
                               "in developer mode. HDZero is always listed."));
    onConnectSection_->setText(tr("When Video is first opened"));
    resumeLastAct_->setText(tr("Go back to the &last channel"));
    scanAct_->setText(tr("&Scan the bands"));
    langMenu_->setTitle(tr("&Language"));
    langSystemAct_->setText(tr("&System default"));
    tuneBtn_->setText(tr("Tune"));
    tuneBtn_->setToolTip(tr("Tune to where the VTX seems to be"));
    ignoreTuningBtn_->setText(tr("Ignore"));
    ignoreTuningBtn_->setToolTip(tr("Hide this notice until another frequency is tuned"));
    updateTuningHint();
    busyText_->setText(
        rtlVideo() ? tr("An analyzer is using the adapter to measure: there is no video until it stops.")
                 : tr("An analyzer is using the ESP32-C5 to measure: there is no video until it stops."));
    busyStopBtn_->setText(tr("Stop the analysis"));
    alertText_->setText(backend_ ? tr("No adapter connected") : tr("No ESP32-C5 connected"));
    alertBtn_->setText(connectText());
    helpMenu_->setTitle(tr("&Help"));
    manualAct_->setText(tr("&Manual and source code (GitHub)"));
    c5FirmwareAct_->setText(tr("Install the ESP32-C5 &firmware (pitscope-c5)"));
    aboutAct_->setText(tr("&About %1").arg(kAppName));

    updatePlaceholder();
    onStatus(lastStatus_);
}

void MainWindow::changeEvent(QEvent *e) {
    if (e->type() == QEvent::LanguageChange) retranslate();
    if (e->type() == QEvent::PaletteChange || e->type() == QEvent::StyleChange) updateIcons();  // cambio de tema
    QMainWindow::changeEvent(e);
}

// iconos de los botones, del color de su texto (src/icons.h): se rehacen al cambiar el tema
void MainWindow::updateIcons() {
    if (!connectBtn_ || !dvr_) return;  // StyleChange antes de construir el panel y el video
    const QColor c = palette().color(QPalette::ButtonText);
    connectBtn_->setIcon(icons::make(icons::Kind::Plug, c));
    // Scan, resaltado en los temas propios (fondo del color de seleccion): su icono, del color del texto encima
    const bool accent = theme::setting() != theme::Theme::System;
    scanBtn_->setIcon(icons::make(icons::Kind::Scan, accent ? palette().color(QPalette::HighlightedText) : c));
    stopBtn_->setIcon(icons::make(icons::Kind::Stop, c));
    snapBtn_->setIcon(icons::make(icons::Kind::Camera, c));
    recBtn_->setIcon(icons::make(icons::Kind::Wave, c));
    dvrBtn_->setIcon(dvrIcon());
    if (tuningHeat_) {
        const int side = tuningHeat_->fontMetrics().height() * 3 / 2;
        tuningHeat_->setPixmap(icons::make(icons::Kind::Heat, warnColour()).pixmap(side, side));
    }
}

// grabar video: punto rojo; grabando (boton rojo), cuadrado blanco de parar
QIcon MainWindow::dvrIcon() const {
    return dvr_->isRecording() ? icons::make(icons::Kind::Stop, Qt::white)
                               : icons::make(icons::Kind::Record, badColour());
}

// lo que se conecta: el adaptador (RTL8812BU) o, sin el, el C5
QString MainWindow::connectText() const { return backend_ ? tr("Connect adapter") : tr("Connect ESP32-C5"); }

void MainWindow::updateConnectButton() {
    nav_->setAdapterOpen(open_);
    updateAlert();
    connectBtn_->setText(opening_ ? tr("Connecting...") : open_ ? tr("Disconnect") : connectText());
    // sin conectar, conectar esta en el aviso de arriba (en todas las secciones): aqui salia otra vez, con el mismo
    // texto, justo debajo. Este, para desconectar (y "Conectando...", mientras el aviso se oculta)
    connectBtn_->setVisible(open_ || opening_);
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

void MainWindow::showAbout() {
    auto *box = new QMessageBox(this);  // sin exec(), como el aviso de onOpened
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setWindowTitle(tr("About %1").arg(kAppName));
    box->setIconPixmap(QPixmap(QStringLiteral(":/icons/app-128.png")));
    box->setTextFormat(Qt::RichText);
    box->setText(tr("<h3>%1 %2</h3>"
                    "<p>FPV channel analyzer and race assistant with a 5.8 GHz video receiver, with an RTL8812BU "
                    "USB WiFi adapter or an ESP32-C5 board.</p>"
                    "<p>It owes a lot to other free projects: "
                    "<a href='https://github.com/gilankpam/kepyur'>kepyur</a> (gilankpam), for the starting point of "
                    "the radio and of the video decoders; "
                    "<a href='https://github.com/Auburn/fpvDROID'>fpvDROID</a> (Auburn), for the analog and HDZero "
                    "video decoders; "
                    "<a href='https://github.com/gilankpam/wifi-sdr'>wifi-sdr</a>, "
                    "<a href='https://github.com/snokvist/devourer'>devourer</a> and libusb, for the adapter; "
                    "<a href='https://github.com/pit711/espsoup-firmware'>ESPsoup</a> (pit711), for the board's "
                    "firmware; and Qt and FFmpeg.</p>"
                    "<p>GPL-2.0 license &middot; <a href='%3'>%3</a></p>")
                     .arg(kAppName, KP_VERSION, QString::fromLatin1(kRepoUrl)));
    box->open();
}

QString MainWindow::recordingsDir() const {
    return QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/') + kAppName;
}

QString MainWindow::snapshotsDir() const {
    const QString def = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) + QLatin1Char('/') + kAppName;
    return appSettings().value("snapshotDir", def).toString();
}

QString MainWindow::videosDir() const {
    const QString def = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation) + QLatin1Char('/') + kAppName;
    return appSettings().value("videoDir", def).toString();
}

void MainWindow::chooseMediaDir(const char *key, bool videos) {
    const QString cur = videos ? videosDir() : snapshotsDir();
    QDir().mkpath(cur);
    const QString d = QFileDialog::getExistingDirectory(
        this, videos ? tr("Folder for the videos") : tr("Folder for the snapshots"), cur);
    if (d.isEmpty()) return;
    appSettings().setValue(key, d);
    statusBar()->showMessage((videos ? tr("Videos will be saved in %1") : tr("Snapshots will be saved in %1"))
                                 .arg(QDir::toNativeSeparators(d)), 8000);
    updateMediaButtons();  // carpeta en los tooltips
}

QString MainWindow::mediaFileName(const QString &dir, const QString &ext) const {
    QString base = dir + QStringLiteral("/fpv-") + QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    if (const QString ch = channelTag(watching_); !ch.isEmpty()) base += QLatin1Char('-') + ch;
    QString f = base + ext;
    for (int i = 2; QFileInfo::exists(f); ++i) f = QStringLiteral("%1-%2%3").arg(base).arg(i).arg(ext);
    return f;
}

void MainWindow::takeSnapshot() {
    const QImage img = video_->hasLiveFrame() ? video_->snapshot() : QImage();
    if (img.isNull()) {
        statusBar()->showMessage(tr("No picture to capture"), 4000);
        return;
    }
    const QString dir = snapshotsDir();
    if (!QDir().mkpath(dir)) {
        QMessageBox::warning(this, kAppName, tr("Could not create the folder %1.").arg(QDir::toNativeSeparators(dir)));
        return;
    }
    const QString path = mediaFileName(dir, QStringLiteral(".png"));
    if (QFile reserve(path); !reserve.open(QIODevice::WriteOnly)) {  // reservar el nombre (dos capturas en el mismo segundo)
        statusBar()->showMessage(tr("Could not save the snapshot to %1").arg(QDir::toNativeSeparators(path)), 10000);
        return;
    }
    // Comprimir el PNG lleva unas decenas de ms: fuera del hilo de la GUI para no saltarse fotogramas al pintar
    snapPool_.start([this, img, path] {
        const bool ok = img.save(path, "PNG");
        QMetaObject::invokeMethod(this, [this, ok, path] {
            if (ok) {
                statusBar()->showMessage(tr("Snapshot saved: %1").arg(QDir::toNativeSeparators(path)), 8000);
            } else {
                QFile::remove(path);
                statusBar()->showMessage(tr("Could not save the snapshot to %1").arg(QDir::toNativeSeparators(path)), 10000);
            }
        }, Qt::QueuedConnection);
    });
}

void MainWindow::toggleVideoRecording() {
    if (dvr_->isRecording()) {
        videoBackend()->setFrameTap({});
        dvr_->stop();  // termina el archivo en su hilo; luego onVideoRecorded()
        statusBar()->showMessage(tr("Finishing the video..."));
        return;
    }
    if (!dvrBtn_->isEnabled()) return;  // sin canal o sin codificador
    const QString dir = videosDir();
    if (!QDir().mkpath(dir)) {
        QMessageBox::warning(this, kAppName, tr("Could not create the folder %1.").arg(QDir::toNativeSeparators(dir)));
        return;
    }
    const qint64 avail = QStorageInfo(dir).bytesAvailable();
    if (avail >= 0 && avail < 500LL * 1000 * 1000) {
        QMessageBox::warning(this, kAppName, tr("Only %1 MB free in %2: the video takes about 60 MB per minute.")
                                                 .arg(avail / 1000000).arg(QDir::toNativeSeparators(dir)));
        return;
    }
    const auto asp = video_->aspect();
    const double aspect = asp == VideoWidget::Aspect::R16x9 ? 16.0 / 9 : asp == VideoWidget::Aspect::R4x3 ? 4.0 / 3 : 0;
    const QString path = mediaFileName(dir, QStringLiteral(".mp4"));
    if (!dvr_->start(path, aspect, lastStatus_.rate)) return;
    VideoRecorder *rec = dvr_;
    videoBackend()->setFrameTap([rec](const QImage &img, qint64 ns) { rec->push(img, ns); });
    statusBar()->showMessage(tr("Recording video to %1").arg(QDir::toNativeSeparators(path)), 8000);
    dvrTick_->start();
    dvrSpace_->start();
    updateMediaButtons();
}

void MainWindow::checkVideoSpace() {
    if (!dvr_->isRecording()) return;
    const qint64 avail = QStorageInfo(QFileInfo(dvr_->path()).absolutePath()).bytesAvailable();
    if (avail < 0 || avail >= 100LL * 1000 * 1000) return;
    toggleVideoRecording();  // parar: el MP4 queda bien cerrado
    QMessageBox::warning(this, kAppName, tr("The disk is almost full (%1 MB free): the video recording was stopped.\n\n%2")
                                             .arg(avail / 1000000).arg(QDir::toNativeSeparators(dvr_->path())));
}

void MainWindow::onVideoRecorded(const QString &path, bool ok, bool noPicture, const QString &error, int frames,
                                 int dropped, double seconds) {
    // Puede terminar por si solo (error al codificar o escribir): dejar de enviarle fotogramas
    videoBackend()->setFrameTap({});
    dvrTick_->stop();
    dvrSpace_->stop();
    updateMediaButtons();
    const QString file = QDir::toNativeSeparators(path);
    if (ok) {
        QString m = tr("Video saved: %1 (%2 s, %3 MB)")
                        .arg(file)
                        .arg(seconds, 0, 'f', 1)
                        .arg(QFileInfo(path).size() / 1e6, 0, 'f', 1);
        if (dropped > 0) m += QStringLiteral("  ") + tr("%n frame(s) lost: the encoder could not keep up", nullptr, dropped);
        statusBar()->showMessage(m, 15000);
    } else if (noPicture) {
        statusBar()->showMessage(tr("No video recorded: no picture was received"), 10000);
    } else if (frames > 0) {
        QMessageBox::warning(this, kAppName, tr("The video recording stopped because of an error:\n%1\n\n"
                                                "What was recorded until then was saved in %2")
                                                 .arg(error, file));
    } else {
        QMessageBox::warning(this, kAppName, tr("The video recording failed:\n%1\n\n%2").arg(error, file));
    }
}

void MainWindow::updateMediaButtons() {
    const bool watchingNow = open_ && lastStatus_.open && lastStatus_.mode == RadioMode::Watch;
    snapBtn_->setText(tr("Snapshot"));
    snapBtn_->setEnabled(watchingNow);
    snapBtn_->setToolTip(tr("Save the current picture as PNG (S). Folder: %1").arg(QDir::toNativeSeparators(snapshotsDir())));
    const bool rec = dvr_->isRecording();
    if (rec) {
        const qint64 s = dvr_->elapsedMs() / 1000;
        const QString t = QStringLiteral("%1:%2").arg(s / 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'));
        dvrBtn_->setText(t);
        static const QString red =
            QStringLiteral("QPushButton{color:white;background:%1;font-weight:bold;}").arg(kAlertColour.name());
        if (dvrBtn_->styleSheet() != red) {  // cada 250 ms: no repolir si no cambia
            dvrBtn_->setStyleSheet(red);
            dvrBtn_->setIcon(dvrIcon());
        }
        dvrBtn_->setToolTip(tr("Recording to %1. Press again (R) to stop.").arg(QDir::toNativeSeparators(dvr_->path())));
        video_->setRecIndicator(QStringLiteral("REC ") + t);
        dvrAct_->setText(tr("Stop recording the &video") + QStringLiteral("\tR"));
    } else {
        dvrBtn_->setText(tr("Record video"));
        if (!dvrBtn_->styleSheet().isEmpty()) {
            dvrBtn_->setStyleSheet(QString());
            dvrBtn_->setIcon(dvrIcon());
        }
        dvrBtn_->setToolTip(VideoRecorder::available()
                                ? tr("Record the picture to an MP4 file (R); press again to stop. Folder: %1")
                                      .arg(QDir::toNativeSeparators(videosDir()))
                                : tr("This build cannot record video: it was compiled without FFmpeg (libavcodec)."));
        video_->setRecIndicator(QString());
        dvrAct_->setText(tr("Start recording the &video") + QStringLiteral("\tR"));
    }
    // Para empezar hace falta estar viendo un canal; mientras graba siempre se puede parar
    dvrBtn_->setEnabled(rec || (watchingNow && VideoRecorder::available()));
    snapAct_->setEnabled(snapBtn_->isEnabled());
    dvrAct_->setEnabled(dvrBtn_->isEnabled());
}

void MainWindow::applyDeveloperMode(bool on) {
    devMode_ = on;
    devBox_->setVisible(on);
    updateRadioControls();
    recDirAct_->setVisible(on);  // carpeta de las grabaciones IQ
    if (!on) {  // valores por defecto: lo que no se ve no puede quedar cambiado
        const bool changed = rate_->currentIndex() != kDefaultRateIndex || gain_->currentIndex() != 0;
        rate_->setCurrentIndex(kDefaultRateIndex);
        gain_->setCurrentIndex(0);  // AGC
        appSettings().setValue("rateIndex", kDefaultRateIndex);
        appSettings().setValue("gainIndex", 0);
        if (changed && open_) {
            emit requestWatchRate(rate_->currentData().toInt());
            emit requestGain(gain_->currentData().toDouble());
            rewatch();
        }
    }
    onStatus(lastStatus_);  // datos tecnicos
}

void MainWindow::startup(bool autoConnect, double watchMHz, bool forceScan) {
    if (!autoConnect && watchMHz <= 0 && !forceScan && !autoConnectAct_->isChecked()) return;
    pendingWatch_ = watchMHz;
    pendingScan_ = forceScan;
    if (pendingWatch_ <= 0 && !pendingScan_) {
        const double last = appSettings().value("lastMHz", 0.0).toDouble();
        if (resumeLastAct_->isChecked() && last > 0) pendingWatch_ = last;
        else pendingScan_ = true;
    }
    if (watchMHz > 0 || forceScan) showSection(Section::Video);  // se ha pedido ver o escanear: a la vista
    connectAdapter(false);
}

void MainWindow::boardPlugged() {
    if (open_ || opening_) return;
    startup(false, 0, false);
}

void MainWindow::connectAdapter(bool userInitiated) {
    userConnect_ = userInitiated;
    opening_ = true;
    connectBtn_->setEnabled(false);
    updateConnectButton();
    screen_ = Screen::Connecting;
    updatePlaceholder();
    resetRadios(true);
    chooseVideoRadio();  // la elegida, aunque abra despues que la otra
    emit openAsked(userInitiated);
    emit requestOpen();  // todas las radios (connectBackend)
}

void MainWindow::setRate(int rateSel) { rate_->setCurrentIndex(rateSel == 1 ? 0 : 1); }

void MainWindow::watchChannelFromCombo() {
    const double mhz = channels_->currentData().toDouble();
    if (mhz <= 0) return;
    // Elegir un canal a mano dice cual es el tuyo: entre los que se confunden con el (R7 = F8...) sale ese
    const int i = channels_->currentIndex() - 1;  // la 0 es "Canal manual..."
    if (i >= 0 && i < int(kp::fpv_channels().size())) {
        chnames::choose(QString::fromLatin1(kp::fpv_channels()[size_t(i)].name));
        onPilots(QVector<Pilot>(pilots_));
    }
    emit requestWatch(mhz);
}

QString MainWindow::channelTag(double mhz) const {
    // para nombres de fichero: el canal, o todos los posibles si no se sabe cual ("R5-A4-F4")
    const chnames::Resolved r = chnames::resolve(mhz);
    return r.ambiguous() ? r.alternatives.join(QLatin1Char('-')) : r.name;
}

void MainWindow::onOpened(bool ok, const QString &err) {
    opening_ = false;
    open_ = ok;
    connectBtn_->setEnabled(true);
    updateConnectButton();
    for (QWidget *w : {static_cast<QWidget *>(scanBtn_), static_cast<QWidget *>(stopBtn_),
                       static_cast<QWidget *>(channels_), static_cast<QWidget *>(list_)})
        w->setEnabled(ok);
    updateRecordButton();
    updateMediaButtons();
    if (ok) {
        if (rtlVideo()) statusBar()->showMessage(tr("Adapter ready"), 5000);  // el C5 ya lo dice (y con que firmware)
        screen_ = Screen::Ready;
        updatePlaceholder();
        emit requestWatchRate(rate_->currentData().toInt());
        emit requestGain(gain_->currentData().toDouble());
        sendVideoSettings();
        startPendingVideo();
        return;
    }
    pendingWatch_ = 0;
    pendingScan_ = false;
    if (err.isEmpty()) {
        screen_ = Screen::Idle;
        updatePlaceholder();
        return;
    }
    showConnectionMessage(rtlVideo() ? tr("Could not open the adapter") : err);
    // Al abrir el programa (conexion automatica) no se interrumpe con un dialogo: lo dicen el aviso de arriba y, con
    // el motivo, la zona del video.
    openError_ = err;
    screen_ = Screen::Error;
    updatePlaceholder();
    if (userConnect_) {  // sin exec(): en el navegador (Qt wasm de un hilo) no se puede bloquear
        auto *box = new QMessageBox(QMessageBox::Warning, kAppName, err, QMessageBox::Ok, this);
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->setTextFormat(Qt::MarkdownText);  // las URL del motivo (como instalar el firmware del C5), como enlaces
        box->open();
    }
}

void MainWindow::updateRecordButton() {
    // kepyur solo graba la senal que se esta viendo: sin canal sintonizado no haria nada
    const bool watchingNow = open_ && lastStatus_.open && lastStatus_.mode == RadioMode::Watch && lastStatus_.msps > 0;
    recBtn_->setEnabled(watchingNow && recPrefix_.isEmpty());
    if (!recPrefix_.isEmpty()) {
        recBtn_->setText(tr("Recording..."));
    } else {
        recBtn_->setText(tr("Record IQ 5 s"));
        const double msps = lastStatus_.msps > 0 ? lastStatus_.msps : 20;
        QString tip = tr("Saves 5 s of the raw signal of the channel being watched (about %1 MB at %2 MS/s), "
                         "for analysis or replay with kepyur's kp_replay. A .sigmf-meta file next to it opens it "
                         "in inspectrum, GNU Radio or Universal Radio Hacker.")
                          .arg(qRound(msps * 1e6 * 4 * kRecSeconds / 1e6))
                          .arg(msps, 0, 'f', 0);
        if (digitalWatch_ && lastStatus_.msps > 0 && lastStatus_.msps < 40)
            tip += QStringLiteral("\n\n") + tr("At %1 MS/s only about %2 MHz of this %3 MHz wide signal fit: choose "
                                               "40 MS/s to record all of it.")
                                                .arg(lastStatus_.msps, 0, 'f', 0)
                                                .arg(lastStatus_.msps * 0.9, 0, 'f', 0)
                                                .arg(digitalPilot_.bwMHz, 0, 'f', 0);
        recBtn_->setToolTip(tip);
    }
}

void MainWindow::startRecording() {
    if (lastStatus_.msps <= 0 || !recPrefix_.isEmpty()) return;
    const QString dir = recordingsDir();
    QDir().mkpath(dir);
    // complejos int16: 4 bytes por muestra (kepyur Radio::record_bank)
    const qint64 bytes = qint64(lastStatus_.msps * 1e6) * 4 * kRecSeconds;
    const qint64 avail = QStorageInfo(dir).bytesAvailable();
    if (avail >= 0 && avail < bytes + bytes / 5) {
        QMessageBox::warning(this, kAppName,
                             tr("Not enough free space in %1: the recording needs about %2 MB and there are %3 MB free.")
                                 .arg(QDir::toNativeSeparators(dir)).arg(bytes / 1000000).arg(avail / 1000000));
        return;
    }
    recStartedAt_ = QDateTime::currentDateTimeUtc();
    // nombre con el canal: rec-AAAAMMDD-HHMMSS-R4[-hdzero]
    recPilot_ = digitalWatch_ ? digitalPilot_ : Pilot{};
    if (!digitalWatch_) {
        recPilot_.freqMHz = lastStatus_.watchMHz;
        recPilot_.name = channelTag(lastStatus_.watchMHz);
    }
    QString tag = recPilot_.name.isEmpty() ? QStringLiteral("%1").arg(recPilot_.freqMHz, 0, 'f', 0) : recPilot_.name;
    if (recPilot_.isDigital()) tag += QLatin1Char('-') + recPilot_.digital;
    recPrefix_ = dir + "/rec-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss") + QLatin1Char('-') + tag;
    recStarted_.start();
    emit requestRecord(kRecSeconds, recPrefix_);
    QString msg = tr("Recording %1 s (about %2 MB) to %3.cs16...")
                      .arg(kRecSeconds).arg(bytes / 1000000).arg(QDir::toNativeSeparators(recPrefix_));
    if (digitalWatch_ && lastStatus_.msps < 40)  // p.ej. Windows, que ve a 20 MS/s por defecto
        msg += QStringLiteral("  ") + tr("WARNING: at %1 MS/s only part of this %2 MHz wide signal is recorded.")
                                          .arg(lastStatus_.msps, 0, 'f', 0)
                                          .arg(digitalPilot_.bwMHz, 0, 'f', 0);
    statusBar()->showMessage(msg);
    recCheck_->start();
    updateRecordButton();
}

void MainWindow::checkRecording() {
    // kepyur escribe el .json al cerrar la grabacion: es la senal de que ha terminado bien
    const QFileInfo cs(recPrefix_ + ".cs16"), js(recPrefix_ + ".json");
    const bool done = js.exists();
    const bool timedOut = recStarted_.elapsed() > (kRecSeconds + 20) * 1000;
    if (!done && !timedOut) return;
    recCheck_->stop();
    if (done) {
        QFile jf(js.absoluteFilePath());
        QJsonObject rec;
        if (jf.open(QIODevice::ReadOnly)) rec = QJsonDocument::fromJson(jf.readAll()).object();
        writeSigmfMeta(rec);
        // huecos del flujo (cmake/kepyur_patches.cmake, conjunto "iqrec"): muestras perdidas dentro del fichero
        const int gaps = rec.value("gaps").toInt();
        QString msg = tr("Recorded: %1 (%2 MB)").arg(QDir::toNativeSeparators(cs.absoluteFilePath())).arg(cs.size() / 1000000);
        if (gaps > 0) msg += QStringLiteral("  ") + tr("WARNING: %n gap(s) in the stream, listed in the .json", "", gaps);
        statusBar()->showMessage(msg, 20000);
    } else {
        const QString why = cs.exists() ? tr("incomplete, the channel was left while recording")
                                        : tr("the file could not be created, see the log (File > Open log folder)");
        statusBar()->showMessage(tr("Recording failed: %1").arg(why), 15000);
    }
    recPrefix_.clear();
    updateRecordButton();
}

void MainWindow::writeSigmfMeta(const QJsonObject &rec) {
    // SigMF (https://sigmf.org): el .cs16 tal cual (core:dataset, "non-conforming dataset"), int16 I/Q little
    // endian con el valor de 12 bits del chip desplazado 4 bits. Cada hueco del flujo abre un capture nuevo, que es
    // como SigMF marca una discontinuidad.
    const double fs = rec.value("sample_rate").toDouble();
    if (fs <= 0) return;
    const double centre = rec.value("centre_hz").toDouble();
    const double samples = rec.value("samples").toDouble();
    QJsonObject global{
        {"core:datatype", "ci16_le"},
        {"core:sample_rate", fs},
        {"core:version", "1.0.0"},
        {"core:dataset", QFileInfo(recPrefix_ + ".cs16").fileName()},
        {"core:recorder", QStringLiteral("%1 %2").arg(kAppName, KP_VERSION)},
        {"core:hw", "RTL8812BU (RTL8822B baseband logic-analyser tap via wifi-sdr), 12-bit samples << 4"},
        {"core:description", QStringLiteral("Watched %1 MHz (%2)").arg(recPilot_.freqMHz, 0, 'f', 1)
                                 .arg(recPilot_.isDigital() ? recPilot_.digital : QStringLiteral("analog"))},
    };
    QJsonArray captures;
    captures.append(QJsonObject{{"core:sample_start", 0},
                                {"core:frequency", centre},
                                {"core:datetime", recStartedAt_.toString(Qt::ISODateWithMs)}});
    for (const auto &g : rec.value("gap_at").toArray())
        captures.append(QJsonObject{{"core:sample_start", g.toDouble()}, {"core:frequency", centre}});
    QJsonArray annotations;
    if (recPilot_.isDigital()) {
        annotations.append(QJsonObject{
            {"core:sample_start", 0},
            {"core:sample_count", samples},
            {"core:freq_lower_edge", (recPilot_.freqMHz - recPilot_.bwMHz / 2) * 1e6},
            {"core:freq_upper_edge", (recPilot_.freqMHz + recPilot_.bwMHz / 2) * 1e6},
            {"core:label", recPilot_.digital},
            {"core:comment", QStringLiteral("found by the scan: %1 MHz wide, %2 dB over the noise floor")
                                 .arg(recPilot_.bwMHz, 0, 'f', 1).arg(recPilot_.snrDb, 0, 'f', 1)},
        });
    }
    const QJsonObject meta{{"global", global}, {"captures", captures}, {"annotations", annotations}};
    QFile f(recPrefix_ + ".sigmf-meta");
    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) f.write(QJsonDocument(meta).toJson(QJsonDocument::Indented));
}

void MainWindow::onLost(const QString &msg) {
    // El backend sigue intentando reconectar solo; "Conectar adaptador" queda disponible para hacerlo a mano.
    opening_ = false;
    open_ = false;
    connectBtn_->setEnabled(true);
    updateConnectButton();
    for (QWidget *w : {static_cast<QWidget *>(scanBtn_), static_cast<QWidget *>(stopBtn_),
                       static_cast<QWidget *>(channels_), static_cast<QWidget *>(list_)})
        w->setEnabled(false);
    updateRecordButton();
    updateMediaButtons();
    forgetTuning();
    video_->clear();
    list_->clear();
    openError_ = msg;
    screen_ = Screen::Lost;
    updatePlaceholder();
    showConnectionMessage(rtlVideo() ? tr("Adapter disconnected") : msg);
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
    list_->clear();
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
}

// La SNR de la tarjeta (y del texto de la fila): la del escaneo o, viendo ese piloto, la que mide la radio
void MainWindow::setPilotSnr(QListWidgetItem *it, double snrDb) {
    it->setText(QStringLiteral("%1   %2 dB").arg(it->data(NameRole).toString()).arg(snrDb, 0, 'f', 1));
    it->setData(PilotDelegate::SnrRole, snrDb);
}

// Viendo un piloto de la lista, su tarjeta sigue la SNR de la radio; si no, se quedaria con la del escaneo.
// La misma tolerancia que digitalPilotAt: HDZero se ve en la frecuencia de su canal, no en la medida (5658 / 5657,2).
void MainWindow::showLiveSnr(const RadioStatus &s) {
    if (watching_ <= 0 || s.snrDb < 0) return;
    QListWidgetItem *best = nullptr;
    double bestOff = 4;
    for (int i = 0; i < list_->count(); i++) {
        const double off = qAbs(list_->item(i)->data(Qt::UserRole).toDouble() - watching_);
        if (off < bestOff) best = list_->item(i), bestOff = off;
    }
    if (best) setPilotSnr(best, s.snrDb);
}

void MainWindow::choosePilotChannel(double mhz, const QPoint &at) {
    const Pilot *p = nullptr;
    for (const Pilot &x : pilots_)
        if (qAbs(x.freqMHz - mhz) < 0.05) p = &x;
    if (!p || p->altNames.size() < 2) return;  // un solo canal posible: nada que elegir
    QMenu menu(this);
    menu.addSection(tr("Which channel is it? (%1 MHz)").arg(mhz, 0, 'f', 1));
    for (const QString &n : p->altNames) {
        QAction *a = menu.addAction(QStringLiteral("%1   %2 MHz").arg(n).arg(chnames::channelMHz(n), 0, 'f', 0));
        a->setCheckable(true);
        a->setChecked(p->nameChosen && n == p->name);
        a->setData(n);
    }
    QAction *a = menu.exec(at);
    if (!a) return;
    const QString was = p->altNames.join(QLatin1Char('/')), now = a->data().toString();
    chnames::choose(now);
    onPilots(QVector<Pilot>(pilots_));  // con el nombre elegido (lista, OSD, ficheros); p ya no vale
    onStatus(lastStatus_);
    statusBar()->showMessage(tr("%1 will be shown as %2 from now on").arg(was, now), 6000);
}

void MainWindow::onStatus(const RadioStatus &s) {
    const bool wasUnsupported = lastStatus_.unsupported;
    lastStatus_ = s;
    watching_ = s.mode == RadioMode::Watch ? s.watchMHz : 0;
    // Viendo una senal digital de la lista: sin imagen (no se decodifica), con un aviso en su lugar. Si el
    // decodificador analogico engancha, ahora hay video analogico en ese canal (la lista es de un escaneo anterior).
    const Pilot *dp = watching_ > 0 && !s.locked ? digitalPilotAt(watching_) : nullptr;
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
    showLiveSnr(s);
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

void MainWindow::retranslateFullScreen() {
    fullScreenBtn_->setToolTip(videoFullScreen_ ? tr("Exit full screen (Esc)") : tr("Full screen (F)"));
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

void MainWindow::setupShortcuts() {
    // Acciones de la ventana (no keyPressEvent): Qt resuelve los atajos antes de entregar la tecla al widget con
    // foco, asi funcionan aunque el foco este en la lista de pilotos o en un desplegable (que buscan por letra).
    // Anadidas a la propia ventana y no a un menu: la barra de menus se oculta en pantalla completa.
    // Solo en Video (showSection): en los analizadores una letra es para sus listas y desplegables.
    auto add = [this](std::initializer_list<QKeySequence> keys, auto fn) {
        auto *a = new QAction(this);
        a->setShortcuts(QList<QKeySequence>(keys));
        a->setShortcutContext(Qt::WindowShortcut);
        connect(a, &QAction::triggered, this, fn);
        addAction(a);
        videoShortcuts_ << a;
    };
    add({QKeySequence(Qt::Key_F), QKeySequence(Qt::Key_F11)}, [this] { toggleFullScreen(); });
    add({QKeySequence(Qt::Key_Escape)}, [this] { if (videoFullScreen_) toggleFullScreen(); });
    add({QKeySequence(Qt::Key_O)}, [this] {
        const bool on = !video_->osdVisible();
        for (VideoWidget *v : views()) v->setOsdVisible(on);
    });
    add({QKeySequence(Qt::Key_M)}, [this] {
        if (mosaicAct_->isVisible()) mosaicAct_->toggle();
    });
    add({QKeySequence(Qt::Key_S)}, [this] { takeSnapshot(); });
    add({QKeySequence(Qt::Key_R)}, [this] { toggleVideoRecording(); });
    // el piloto siguiente / anterior de la lista: lo ve, como con un clic (en la lista con foco, mueven solo la
    // seleccion)
    add({QKeySequence(Qt::Key_PageDown)}, [this] { stepPilot(+1); });
    add({QKeySequence(Qt::Key_PageUp)}, [this] { stepPilot(-1); });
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
