// MainWindow: los receptores (RTL8812BU y ESP32-C5): conectarlos, cual da el video y el mosaico
#include "main_window.h"
#include "channel_picker.h"
#include "app_name.h"
#include "app_settings.h"
#include "channel_analyzer.h"
#include "elrs_analyzer.h"
#include "log.h"
#include "receiver_picker.h"
#include "status_text.h"
#include "video_mosaic.h"
#include "video_recorder.h"
#include "video_widget.h"

#include <QComboBox>
#include <QCoreApplication>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QToolButton>
#include <QWidget>

#include <algorithm>
#include <utility>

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
    connect(this, &MainWindow::requestScanChannels, this, [this](const QVector<double> &mhz, const QVector<double> &hdz) {
        toVideo([mhz, hdz](Backend *b) { b->setScanChannels(mhz, hdz); });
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
    const bool asked = std::exchange(asked_, b == asked_ ? nullptr : asked_) == b;
    // en el escritorio, un C5 que no esta no da motivo (se buscan siempre): si lo ha pedido el usuario, si
    QString why = err;
    if (!ok && err.isEmpty() && asked && b != backend_)
        why = QCoreApplication::translate(
            "C5Backend", "No ESP32-C5 found. Connect it by its native USB port (not the UART bridge).");
    if (!chooseVideoRadio() && b == videoBackend()) onOpened(ok, why);
    else if (!why.isEmpty() && asked) showOpenError(why);  // el usuario la ha pedido; el video sigue con otra
    else if (!ok && !err.isEmpty()) statusBar()->showMessage(err, 8000);  // la otra (sin placa C5: sin aviso)
    updateMosaic();
    updateConnection();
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
    updateConnection();
}

// La radio del video que toca (receivers::videoOn). Si es otra: la de antes deja de ver y la pagina pasa a la nueva,
// con su estado (conectando, lista, error)
bool MainWindow::chooseVideoRadio(Backend *wantBoard) {
    using receivers::RadioState;
    // en el mosaico se elige tocando la imagen
    videoPick_->setVisible(rtlState() == RadioState::Open && c5State() == RadioState::Open && !mosaicOn());
    // con un boton por radio, sin ninguna arriba sigue la ultima: es la que el usuario pidio, y su error el que se ve
    const auto up = [](RadioState s) { return s == RadioState::Open || s == RadioState::Opening; };
    const receivers::Receiver want = askPerRadio_ && !up(rtlState()) && !up(c5State())
                                         ? videoOn_
                                         : receivers::videoOn(rtlState(), c5State(), videoPick_->prefer());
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
        updateConnection();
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

void MainWindow::showConnecting() {
    opening_ = true;
    updateConnection();
    screen_ = Screen::Connecting;
    updatePlaceholder();
    chooseVideoRadio();  // la elegida, aunque abra despues que la otra
}

void MainWindow::connectOnly(Backend *b) {
    if (radio(b).state != receivers::RadioState::Closed) return;  // ya se esta abriendo
    userConnect_ = true;
    asked_ = b;
    radio(b) = Radio{};
    radio(b).state = receivers::RadioState::Opening;
    if (open_) chooseVideoRadio();  // con otra ya abierta (ELRS con el C5): esa sigue
    else showConnecting();
    QMetaObject::invokeMethod(b, [b] {  // en el navegador, en el acto: el permiso pide que sea dentro del clic
        b->setUserAsked(true);
        b->openDevice();
    });
}

void MainWindow::connectAdapter(bool userInitiated) {
    userConnect_ = userInitiated;
    resetRadios(true);
    showConnecting();
    emit openAsked(userInitiated);
    emit requestOpen();  // todas las radios (connectBackend)
}

bool MainWindow::anyRadio(receivers::RadioState s) const {
    return std::any_of(radios_.begin(), radios_.end(), [s](const Radio &r) { return r.state == s; });
}

// Una linea por receptor. En el escritorio hay sitio para varias placas C5 (main.cpp), casi siempre vacio: las
// conectadas y una linea para conectar otra. Con popup, sin exec(): en el navegador (un hilo) la app se para
void MainWindow::showRadiosMenu(const QPoint &at) {
    using receivers::RadioState;
    auto *menu = new QMenu(this);
    menu->setAttribute(Qt::WA_DeleteOnClose);
    Backend *freeC5 = nullptr;
    for (Backend *b : allRadios()) {
        const RadioState s = radio(b).state;
        if (s == RadioState::Open) {
            menu->addAction(tr("Disconnect %1").arg(radioName(b)), this, [this, b] { disconnectRadio(b); });
        } else if (s == RadioState::Opening) {
            menu->addAction(tr("Connecting %1...").arg(radioName(b)))->setEnabled(false);
        } else if (b == backend_) {
            menu->addAction(tr("Connect %1").arg(radioName(b)), this, [this, b] { connectOnly(b); });
        } else if (!freeC5) {
            freeC5 = b;
        }
    }
    if (freeC5)
        menu->addAction(tr("Connect %1").arg(QStringLiteral("ESP32-C5")), this,
                        [this, freeC5] { connectOnly(freeC5); });
    // encima del enchufe (esta abajo en todas las formas), sin taparlo: con un doble toque se pulsaba una linea
    menu->popup(at - QPoint(0, menu->sizeHint().height()));
}

// Solo esa: las demas siguen con lo suyo. Si era la ultima, todas (tambien las que intentan volver solas)
void MainWindow::disconnectRadio(Backend *b) {
    using receivers::RadioState;
    const bool video = b == videoBackend();
    radio(b) = Radio{};
    if (video) {
        video_->clear();
        clearPilots();
    }
    if (anyRadio(RadioState::Open) || anyRadio(RadioState::Opening)) {
        QMetaObject::invokeMethod(b, [b] { b->closeDevice(); });
        chooseVideoRadio();  // si era la del video, sigue con otra
    } else {
        emit requestClose();
        resetRadios(false);
        onOpened(false, {});
    }
    updateMosaic();
    updateConnection();
}

// sin exec(): en el navegador (Qt wasm de un hilo) no se puede bloquear
void MainWindow::showOpenError(const QString &err) {
    auto *box = new QMessageBox(QMessageBox::Warning, kAppName, err, QMessageBox::Ok, this);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setTextFormat(Qt::MarkdownText);  // las URL del motivo (como instalar el firmware del C5), como enlaces
    box->open();
}

void MainWindow::onOpened(bool ok, const QString &err) {
    opening_ = false;
    open_ = ok;
    updateConnection();
    for (QWidget *w : {static_cast<QWidget *>(scanBtn_), static_cast<QWidget *>(stopBtn_),
                       static_cast<QWidget *>(picker_), static_cast<QWidget *>(list_)})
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
    if (userConnect_) showOpenError(err);
}

void MainWindow::onLost(const QString &msg) {
    // El backend sigue intentando reconectar solo; "Conectar adaptador" queda disponible para hacerlo a mano.
    opening_ = false;
    open_ = false;
    updateConnection();
    for (QWidget *w : {static_cast<QWidget *>(scanBtn_), static_cast<QWidget *>(stopBtn_),
                       static_cast<QWidget *>(picker_), static_cast<QWidget *>(list_)})
        w->setEnabled(false);
    updateRecordButton();
    updateMediaButtons();
    forgetTuning();
    video_->clear();
    clearPilots();
    openError_ = msg;
    screen_ = Screen::Lost;
    updatePlaceholder();
    showConnectionMessage(rtlVideo() ? tr("Adapter disconnected") : msg);
}
