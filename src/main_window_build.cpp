// MainWindow: sus controles, los menus, los textos y las formas de pantalla
#include "main_window.h"
#include "action_button.h"
#include "analyzer_style.h"
#include "app_name.h"
#include "app_settings.h"
#include "c5_firmware.h"
#include "channel_analyzer.h"
#include "channel_picker.h"
#include "elrs_analyzer.h"
#include "i18n.h"
#include "icons.h"
#include "notice_dialog.h"
#include "pilot_delegate.h"
#include "receiver_picker.h"
#include "screen_shape.h"
#include "theme.h"
#include "update_banner.h"
#include "video_mosaic.h"
#include "video_recorder.h"
#include "video_widget.h"

#include <QAbstractSpinBox>
#include <QActionGroup>
#include <QApplication>
#include <QBoxLayout>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QMimeData>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QScroller>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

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

// La rueda desplaza la pagina. Un desplegable o un numero sin el foco no la usa (Qt la usa siempre): al pasar por
// encima cambiaba un ajuste sin querer. Con event->ignore() sigue hasta el area de desplazamiento.
// Un canal arrastrado desde el canal manual (ChannelPicker::kMime) a la lista de pilotos: fijarlo
class DropToPin : public QObject {
public:
    DropToPin(QWidget *target, std::function<void(const pinned::Channel &)> pin)
        : QObject(target), pin_(std::move(pin)) {
        target->setAcceptDrops(true);
        target->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject *, QEvent *e) override {
        if (e->type() != QEvent::DragEnter && e->type() != QEvent::DragMove && e->type() != QEvent::Drop) return false;
        auto *d = static_cast<QDropEvent *>(e);
        const auto c = pinned::parse(QString::fromUtf8(d->mimeData()->data(QLatin1String(ChannelPicker::kMime))));
        if (!c) return false;
        d->acceptProposedAction();
        if (e->type() == QEvent::Drop) pin_(*c);
        return true;
    }

private:
    std::function<void(const pinned::Channel &)> pin_;
};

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
    connect(alertBtn_, &QPushButton::clicked, this, [this] {
        if (askPerRadio_) connectOnly(backend_);
        else connectAdapter(true);
    });
    alertC5Btn_ = new QPushButton;
    alertC5Btn_->setObjectName(QStringLiteral("alertConnectC5"));
    connect(alertC5Btn_, &QPushButton::clicked, this, [this] { connectOnly(c5s_.value(0)); });
    row->addWidget(alertText_, 1);
    row->addWidget(alertBtn_);
    row->addWidget(alertC5Btn_);
    alertAutoBtn_ = new QPushButton;
    alertAutoBtn_->setObjectName(QStringLiteral("alertAuto"));
    connect(alertAutoBtn_, &QPushButton::clicked, this, [this] { analyzer_->useAutoReceiver(); });
    row->addWidget(alertAutoBtn_);
    return alert_;
}

// las paginas, en el orden de Section. Los analizadores, con barras de desplazamiento: si no, la ventana no podria
// ser mas pequena que el mayor de los dos, tampoco viendo el video
void MainWindow::buildPages() {
    pages_ = new QStackedWidget;
    analyzer_ = new ChannelAnalyzer(backend_);
    elrs_ = new ElrsAnalyzer(backend_);
    connect(analyzer_, &ChannelAnalyzer::runningChanged, this, [this](bool on) { analyzerRunning(analyzer_, on); });
    connect(analyzer_, &ChannelAnalyzer::receiverMissingChanged, this, &MainWindow::updateAlert);
    connect(analyzer_, &ChannelAnalyzer::racingChanged, this, &MainWindow::racingChanged);
    connect(analyzer_, &ChannelAnalyzer::racingChanged, update_, &UpdateBanner::setRacing);
    connect(update_, &UpdateBanner::updateRequested, this, &MainWindow::updateRequested);
    connect(elrs_, &ElrsAnalyzer::runningChanged, this, [this](bool on) { analyzerRunning(elrs_, on); });
    connect(elrs_, &ElrsAnalyzer::connectAdapterAsked, this, [this] { connectOnly(backend_); });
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

// panel de la izquierda: conectar, escanear, pilotos, canal manual, ajustes de desarrollador y la grabacion
QWidget *MainWindow::buildSide() {
    side_ = new QWidget;
    side_->setFixedWidth(kVideoSideWidth);
    auto *left = new QVBoxLayout(side_);
    left->setContentsMargins(0, 0, 0, 0);

    scanBtn_ = new QPushButton;
    stopBtn_ = new QPushButton;
    recBtn_ = new QPushButton;
    snapBtn_ = new QPushButton;
    dvrBtn_ = new QPushButton;
    scanBtn_->setObjectName(QStringLiteral("scan"));
    scanBtn_->setProperty("primary", true);  // la accion principal: resaltada en los temas propios (src/theme.cpp)
    videoPick_ = new ReceiverPicker(receivers::Task::Video, "video/receiver");
    videoPick_->setObjectName(QStringLiteral("videoReceiver"));
    videoPick_->hide();  // con el RTL y un C5 abiertos (chooseVideoRadio)
    connect(videoPick_, &ReceiverPicker::changed, this, [this] { chooseVideoRadio(); });
    left->addWidget(videoPick_);
    auto *scanRow = new QHBoxLayout;
    scanRow->setSpacing(4);
    scanRow->addWidget(scanBtn_, 1);
    scanCfgBtn_ = new QToolButton;
    scanCfgBtn_->setObjectName(QStringLiteral("scanChannels"));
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
    new DropToPin(list_->viewport(), [this](const pinned::Channel &c) {
        if (!pinned::contains(pinned_, c)) togglePin(c);
    });

    left->addWidget(buildChannelPicker());
    pinned_ = pinned::load();
    picker_->setPinned(pinned_);
    clearPilots();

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

// canal manual: las bandas y sus canales, analogico o HDZero (src/channel_picker.h)
ChannelPicker *MainWindow::buildChannelPicker() {
    picker_ = new ChannelPicker;
    picker_->setObjectName(QStringLiteral("manualChannel"));
    return picker_;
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
    // en color o no: dos opciones que se excluyen, marcada la primera si el .ini dice true; al elegir, se guarda y va a
    // la radio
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
    buildPictureChoice(menu);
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

// la imagen de un C5, una de tres; al elegir, se guarda y va a la radio. La detallada, solo si la placa puede (onStatus)
void MainWindow::buildPictureChoice(QMenu *menu) {
    constexpr char kKey[] = "video/c5Picture";
    // antes solo habia nitida o fluida, en su clave
    const bool wasSharp = appSettings().value("video/c5Sharp", true).toBool();
    const QString old = wasSharp ? QStringLiteral("sharp") : QStringLiteral("smooth");
    const QString chosen = appSettings().value(kKey, old).toString();
    auto *group = new QActionGroup(menu);
    const auto option = [&](const char *name, const QString &value) {
        QAction *a = menu->addAction(QString());
        a->setObjectName(QLatin1String(name));
        a->setCheckable(true);
        a->setData(value);
        a->setChecked(chosen == value);
        group->addAction(a);
        return a;
    };
    c5Full_ = option("c5Full", QStringLiteral("full"));
    c5Sharp_ = option("c5Sharp", QStringLiteral("sharp"));
    c5Smooth_ = option("c5Smooth", QStringLiteral("smooth"));
    if (!group->checkedAction()) c5Sharp_->setChecked(true);
    connect(group, &QActionGroup::triggered, this, [this, kKey](const QAction *a) {
        appSettings().setValue(kKey, a->data());
        sendVideoSettings();
    });
}

VideoDetail MainWindow::pictureChosen() const {
    if (c5Full_->isChecked()) return VideoDetail::Full;
    return c5Smooth_->isChecked() ? VideoDetail::Smooth : VideoDetail::Sharp;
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

// los botones y la lista de pilotos
void MainWindow::connectControls() {
    connect(scanBtn_, &QPushButton::clicked, this, [this] {
        clearPilots();  // los fijados se quedan
        emit requestScan();
    });
    connect(scanCfgBtn_, &QToolButton::clicked, this, &MainWindow::chooseScanChannels);
    connect(stopBtn_, &QPushButton::clicked, this, [this] {
        emit requestStop();
        video_->clear();
    });
    connect(list_, &QListWidget::itemClicked, this, [this](QListWidgetItem *it) {
        if (const auto c = pinned::parse(it->data(PinKeyRole).toString())) watchChannel(c->name, c->mhz(), c->hdzero);
        else watchPilot(it->data(Qt::UserRole).toDouble());
    });
    // Clic derecho en un piloto entre varios canales estandar: decir cual es (src/channel_names.h)
    list_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(list_, &QListWidget::customContextMenuRequested, this, [this](const QPoint &pos) {
        QListWidgetItem *it = list_->itemAt(pos);
        if (!it) return;
        const QPoint at = list_->viewport()->mapToGlobal(pos);
        if (const auto c = pinned::parse(it->data(PinKeyRole).toString())) showPinnedMenu(*c, at);
        else choosePilotChannel(it->data(Qt::UserRole).toDouble(), at);
    });
    connect(picker_, &ChannelPicker::chosen, this, &MainWindow::watchChannel);
    connect(picker_, &ChannelPicker::pinToggled, this, &MainWindow::togglePin);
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
    aboutAct_->setObjectName(QStringLiteral("aboutAction"));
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

// Solo el C5: el analizador de 2,4 GHz aun no (receivers::canDo); del video, lo que es del RTL8812BU: el driver, la
// velocidad de muestreo (el C5 va siempre a 20 MS/s) y los canales del escaneo (el C5 barre toda la banda)
void MainWindow::hideRtlOnly() {
    nav_->hideSection(Section::Elrs);
    ignorePageSizes();
    for (QAction *a : {driverAct_, recDirAct_})
        if (a) a->setVisible(false);
}

void MainWindow::ignorePageSizes() {
    // Video no cuenta para el tamano minimo de la ventana (QStackedWidget toma el de la mayor: ~800 px), o en un movil
    // no bajaria del ancho de un ordenador y no se colocaria como un movil (setShape, que la hace caber)
    for (Section s : {Section::Elrs, Section::Video})
        pages_->widget(static_cast<int>(s))->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
}

// Lo que no tiene sentido en el navegador: no hay carpetas que abrir (el log va a la consola) y la app se cierra
// cerrando la pestana. Un menu sin nada que mostrar, tampoco
void MainWindow::hidePlatformOnly() {
#ifdef Q_OS_WASM
    // la web se actualiza sola, y no graba I/Q
    for (QAction *a : {logDirAct_, quitAct_, checkUpdatesAct_, recDirAct_}) a->setVisible(false);
    // elegir una carpeta espera dentro del dialogo, y eso para la app (un hilo)
    for (QMenu *m : {snapDirMenu_, videoDirMenu_}) m->menuAction()->setVisible(false);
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
    elrs_->setShape(s);
    nav_->setShape(s);
    picker_->setCompact(s != ScreenShape::Desktop);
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

void MainWindow::retranslate() {
    updateScanButton();
    stopBtn_->setText(tr("Stop"));
    updateRecordButton();
    updateMediaButtons();
    updateConnection();
    pilotsLabel_->setText(tr("Pilots found (click to watch):"));
    picker_->retranslate();
    rate_->setItemText(0, tr("40 MS/s (USB 3)"));
    rate_->setToolTip(tr("Sample rate while watching a channel. 20 MS/s gives the same picture; "
                         "40 MS/s needs USB 3 and a fast host."));
    gain_->setItemText(0, tr("AGC"));
    gain_->setToolTip(tr("Receiver gain: automatic (AGC) or fixed."));
    rateLabel_->setText(tr("Sample rate"));
    videoSettings_->setToolTip(tr("Picture: Sharp has more detail (the OSD can be read), but not every line is "
                                  "refreshed in each picture; Smooth refreshes almost every line, with less detail. "
                                  "Black and white leaves out the board's colour.") +
                               QLatin1Char('\n') +
                               tr("Detailed, with an ESP32-P4 board only: 526 pixels per line, full colour and every "
                                  "line. With NTSC video, about 30 pictures per second on Windows and 18 elsewhere."));
    c5Full_->setText(tr("Detailed"));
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
    alertAutoBtn_->setText(tr("Use Auto"));
    updateAlert();
    alertBtn_->setText(connectText());
    alertC5Btn_->setText(QStringLiteral("ESP32-C5"));  // corto: los dos caben en un movil (375 px)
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
    if (!scanBtn_ || !dvr_) return;  // StyleChange antes de construir el panel y el video
    const QColor c = palette().color(QPalette::ButtonText);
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

void MainWindow::showAbout() {
    auto *d = new QDialog(this);  // open() y no exec(), como el aviso de onOpened
    d->setObjectName(QStringLiteral("about"));
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setWindowTitle(tr("About %1").arg(kAppName));
    const QPixmap logo(QStringLiteral(":/icons/app-128.png"));
    const bool desktop = screenShape(pageOf(this)) == ScreenShape::Desktop;
    auto *text = new QLabel;
    text->setObjectName(QStringLiteral("aboutText"));
    text->setOpenExternalLinks(true);
    text->setTextFormat(Qt::RichText);
    text->setText(tr("<h3>%1 %2</h3>"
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
    auto *close = new QPushButton(tr("Close"));
    close->setObjectName(QStringLiteral("aboutClose"));
    close->setDefault(true);
    connect(close, &QPushButton::clicked, d, &QDialog::accept);
    layOutNotice(d, this, desktop ? logo : logo.scaledToWidth(64, Qt::SmoothTransformation), text, QSize(600, 380))
        ->addWidget(close);
    d->open();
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

void MainWindow::retranslateFullScreen() {
    fullScreenBtn_->setToolTip(videoFullScreen_ ? tr("Exit full screen (Esc)") : tr("Full screen (F)"));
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
