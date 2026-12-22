#include "radio_backend.h"
#include "radio_status.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <exception>
#include <string>

#include "log.h"
#include "radio.h"
#include "scan_plan.h"
#include "video_widget.h"  // perf_now_ns()
#include "usb3_switch.h"

namespace {
// Ayuda que se anade al error de apertura. Fuera de #ifdef para que lupdate vea los tres textos.
const char *const kHintWinUsb3 = QT_TRANSLATE_NOOP(
    "RadioBackend",
    "Windows: the adapter has just switched to USB 3 and Windows gave it its Realtek driver again. Install the "
    "WinUSB driver once with File > Install adapter driver: it stays across replugs and USB 2/3 switches. "
    "Then unplug and replug the adapter and press Connect adapter.");
const char *const kHintWin = QT_TRANSLATE_NOOP(
    "RadioBackend",
    "Windows: the adapter needs the WinUSB driver. Install it once with File > Install adapter driver "
    "(administrator permission), then unplug and replug the adapter. Plug it into a USB 3 (blue) port.");
const char *const kHintLinux = QT_TRANSLATE_NOOP(
    "RadioBackend",
    "Linux: the rtw88_8822bu driver must not hold the adapter and your user needs permission: sudo cp "
    "packaging/linux/60-kepyur.rules /etc/udev/rules.d/ && sudo udevadm control --reload && sudo udevadm "
    "trigger, then replug it. Use a USB 3 port.");

// al recuperar el receptor, lo que se espera a un adaptador que no esta en el bus
constexpr int kReturnMs = 5000, kReturnStepMs = 250;

QString hint(bool switchedToUsb3) {
#ifdef _WIN32
    const char *h = switchedToUsb3 ? kHintWinUsb3 : kHintWin;
#else
    Q_UNUSED(switchedToUsb3);
    const char *h = kHintLinux;
#endif
    return QStringLiteral("\n\n") + QCoreApplication::translate("RadioBackend", h);
}
}  // namespace

RadioBackend::RadioBackend(QObject *parent) : Backend(parent) {}

RadioBackend::~RadioBackend() = default;  // closeDevice() se llama desde el hilo del backend al salir

// La fuente del OSD de HDZero: la de Betaflight de las gafas HDZero, que trae fpvDROID
static void loadOsdFont(fpv::Radio &radio) {
    const QImage font = QImage(QStringLiteral(":/osd/BTFL_000.bmp")).convertToFormat(QImage::Format_ARGB32);
    const bool ok = !font.isNull() && font.bytesPerLine() == font.width() * 4 &&
                    radio.set_osd_font(reinterpret_cast<const uint32_t *>(font.constBits()), font.width(), font.height());
    if (!ok) KP_LOGW("radio: sin la fuente del OSD: HDZero se vera sin el");
}

void RadioBackend::ensureObjects() {
    if (!poll_) {  // creados en el hilo del backend
        poll_ = new QTimer(this);
        poll_->setInterval(250);
        connect(poll_, &QTimer::timeout, this, &RadioBackend::poll);
        reconnect_ = new QTimer(this);
        reconnect_->setInterval(2000);
        connect(reconnect_, &QTimer::timeout, this, &RadioBackend::tryReconnect);
    }
    if (!radio_) {
        radio_ = std::make_unique<fpv::Radio>([this](const kp::Frame &f) { onFrame(f); });
        radio_->set_scan_plan(scanPlan_);  // seleccion recibida antes de crear la radio
        // senales digitales (src/kp_ext/digital_scan.h) siempre al escanear: HDZero se lista siempre y las demas en
        // el modo experimental (MainWindow::listed). Un escaneo nunca se queda viendo una digital (no tiene imagen).
        radio_->set_digital_scan(true);
        // Video analogico: todas las mejoras de fpvDROID que en su app van activas de serie (PictureOpts, video.h):
        // filtro peine (detalle sin arcoiris), lineas intermedias suaves, lineas rotas por interferencias con la
        // imagen anterior, negro y blanco segun la camara, y menos grano en las zonas lisas
        radio_->set_picture({.comb = true, .smooth_lines = true, .hold_torn = true, .auto_levels = true,
                             .noise_filter = true});
        loadOsdFont(*radio_);
        radio_->set_survey_shots(surveyShots_);
    }
}

QString RadioBackend::openRadio() {
    // Igual que la app Android: el 8812BU arranca en USB 2 tras enchufarlo; pedir el cambio a USB 3
    // (registros en RAM, nada permanente) y esperar a que se re-enumere. 40 MS/s no cabe en USB 2.
    emit message(tr("Looking for the adapter..."));
    const auto sw = kpd::request_usb3_first_adapter();
    if (sw.requested) {
        emit message(tr("Switching the adapter to USB 3..."));
        kpd::wait_adapter(10000);
    }
    emit message(tr("Starting the chip (~5 s)..."));
    try {
        radio_->open(-1);
    } catch (const std::exception &e) {
        const QString err = QString::fromLocal8Bit(e.what()[0] ? e.what() : "open failed");
        KP_LOGE("open failed: %s", e.what());
        const bool notSupported = err.contains(QLatin1String("NOT_SUPPORTED")) || err.contains(QLatin1String("ACCESS"));
        return err + hint(sw.requested && notSupported);
    }
    poll_->start();
    return {};
}

void RadioBackend::openDevice() {
    ensureObjects();
    reconnect_->stop();  // una conexion manual sustituye a la reconexion automatica
    if (radio_->is_open()) {
        emit opened(true, {});
        return;
    }
    const QString err = openRadio();
    emit opened(err.isEmpty(), err);
    if (err.isEmpty()) poll();
}

void RadioBackend::adapterLost(RadioMode mode, double watchMHz, const QString &why) {
    KP_LOGW("adaptador perdido (%s %.0f MHz): esperando a que vuelva", radio::modeKey(mode), watchMHz);
    poll_->stop();
    radio_->close();
    lastPilotsKey_.clear();
    resumeMode_ = mode;
    resumeMHz_ = watchMHz;
    emit statusChanged(RadioStatus{});
    // El analizador se da por parado al cerrarse el adaptador (ChannelAnalyzer::setAdapterOpen): pararlo tambien
    // aqui. Si no, al reconectar seguiria barriendo sin ventana que lo muestre ni lista de pilotos (poll()).
    if (!surveyPlan_.empty()) {
        stopSurvey();
        resumeMode_ = RadioMode::Idle;  // al volver, en reposo como tras parar el analizador
    }
    emit lost(why.isEmpty() ? tr("The adapter was disconnected. Plug it back in: it will reconnect by itself.") : why);
    reconnect_->setInterval(why.isEmpty() ? 2000 : 5000);
    reconnect_->start();
}

void RadioBackend::tryReconnect() {
    if (!kpd::adapter_present()) return;  // aun no esta en el bus: nada que hacer hasta el proximo intento
    reconnect_->stop();
    KP_LOGI("adaptador de nuevo en el bus: reconectando");
    const QString err = openRadio();
    if (!err.isEmpty()) {
        // p.ej. Windows sin WinUSB en ese puerto: se sigue intentando, con el motivo a la vista
        emit lost(tr("Could not reopen the adapter; retrying.") + QStringLiteral("\n\n") + err);
        reconnect_->setInterval(5000);
        reconnect_->start();
        return;
    }
    reconnect_->setInterval(2000);
    emit opened(true, {});
    if (resumeMode_ == RadioMode::Watch && resumeMHz_ > 0) radioWatch(resumeMHz_);
    else if (resumeMode_ == RadioMode::Scan) radio_->scan();
    emit message(tr("Adapter reconnected"));
    poll();
}

void RadioBackend::recover(RadioMode mode, double watchMHz) {
    KP_LOGW("receptor en error (%s): reabriendo el adaptador", radio::modeKey(mode));
    emit message(tr("Receiver stuck: reopening the adapter..."));
    poll_->stop();
    radio_->close();
    // puede faltar del bus un momento (ver radio::rxFailure); si no vuelve, esta desenchufado
    for (int ms = 0; ms < kReturnMs && !kpd::adapter_present(); ms += kReturnStepMs) QThread::msleep(kReturnStepMs);
    if (!kpd::adapter_present()) {
        adapterLost(mode, watchMHz);
        return;
    }
    try {
        radio_->open(-1);
    } catch (const std::exception &e) {
        KP_LOGE("reopen failed: %s", e.what());
        // Sin dialogo y sin rendirse: como un desenchufado, se sigue intentando solo (tryReconnect) con el motivo
        // a la vista. Antes se quedaba cerrado hasta pulsar "Conectar adaptador".
        adapterLost(mode, watchMHz,
                    tr("Could not reopen the adapter; retrying.") + QStringLiteral("\n\n") +
                        QString::fromLocal8Bit(e.what()) + hint(false));
        return;
    }
    if (!surveyPlan_.empty()) radioSurvey();
    else if (mode == RadioMode::Watch && watchMHz > 0) radioWatch(watchMHz);
    else if (mode == RadioMode::Scan) radio_->scan();
    poll_->start();
    emit message(tr("Adapter recovered"));
}

void RadioBackend::closeDevice() {
    if (reconnect_) reconnect_->stop();
    if (poll_) poll_->stop();
    if (radio_) radio_->close();
    lastPilotsKey_.clear();
    RadioStatus s;
    emit statusChanged(s);
}

void RadioBackend::startScan() {
    watchHdz_ = false;  // al acabar, la radio ve el piloto analogico que encuentre
    if (!surveyPlan_.empty()) stopSurvey();
    forcePilots_ = true;  // la GUI vacia la lista al escanear: reenviarla aunque salgan los mismos pilotos
    if (radio_ && radio_->is_open()) radio_->scan();
}

void RadioBackend::setScanChannels(const QVector<double> &mhz) {
    scanPlan_ = scan_plan_for(std::vector<double>(mhz.begin(), mhz.end()));
    KP_LOGI("escaneo: %d canal(es) -> %d paso(s)%s", int(mhz.size()), int(scanPlan_.size()),
            scanPlan_.empty() ? " (plan completo)" : "");
    // fpv::Radio lo guarda para los siguientes scan(), tambien tras reabrir (recover/reconexion)
    if (radio_) radio_->set_scan_plan(scanPlan_);
}

void RadioBackend::radioWatch(double mhz) {
    radio_->watch(mhz * 1e6, watchHdz_ ? fpv::VideoKind::Hdzero : fpv::VideoKind::Analog);
}

void RadioBackend::watchHdzero(double freqMHz) {
    if (!surveyPlan_.empty()) stopSurvey();
    watchHdz_ = true;
    if (radio_ && radio_->is_open()) radioWatch(freqMHz);
}

void RadioBackend::watch(double freqMHz) {
    if (!surveyPlan_.empty()) stopSurvey();
    watchHdz_ = false;
    if (radio_ && radio_->is_open()) radioWatch(freqMHz);
}

void RadioBackend::stop() {
    if (radio_ && radio_->is_open()) radio_->idle();
}

void RadioBackend::setWatchRate(int rateSel) {
    if (radio_) radio_->set_watch_rate(rateSel);
}

void RadioBackend::setGain(double db) {
    if (radio_) radio_->set_gain(db);
}

void RadioBackend::record(double seconds, const QString &prefix) {
    if (radio_) radio_->record(seconds, prefix.toStdString());
}

void RadioBackend::startSurvey(double loMHz, double hiMHz) {
    // 2,4 GHz (analizador ELRS): solo el espectro, en pasos que la radio puede sintonizar ahi (src/scan_plan.h)
    surveyOnly_ = hiMHz < 3000;
    surveyLoHz_ = surveyOnly_ ? loMHz * 1e6 : 0;
    surveyHiHz_ = surveyOnly_ ? hiMHz * 1e6 : 0;
    surveyPlan_ = surveyOnly_ ? survey_plan_24(loMHz, hiMHz) : survey_plan_for(loMHz, hiMHz);
    KP_LOGI("analizador: %.0f-%.0f MHz, %d paso(s)%s", loMHz, hiMHz, int(surveyPlan_.size()),
            surveyOnly_ ? ", solo espectro" : "");
    if (!radio_ || !radio_->is_open()) return;
    radio_->set_scan_plan(surveyPlan_);
    radio_->set_survey_memory(surveyMemory_);
    radioSurvey();
}

void RadioBackend::radioSurvey() {
    if (surveyOnly_) radio_->survey(surveyLoHz_, surveyHiHz_, true);
    else radio_->survey();
}

void RadioBackend::setSurveyMemory(int sweeps) {
    surveyMemory_ = sweeps;
    if (radio_) radio_->set_survey_memory(sweeps);
}

void RadioBackend::setSurveyShots(const QVector<QPair<double, double>> &bands) {
    surveyShots_.assign(bands.begin(), bands.end());
    if (radio_) radio_->set_survey_shots(surveyShots_);
}

void RadioBackend::stopSurvey() {
    // la ventana espera una respuesta por cada stopSurvey suyo (ChannelAnalyzer::onStopped): tambien si ya estaba
    // parado. Las paradas internas (escanear, ver, adaptador perdido) solo lo llaman con el analizador en marcha
    if (surveyPlan_.empty()) {
        emit surveyStopped();
        return;
    }
    surveyPlan_.clear();
    KP_LOGI("analizador: parado");
    if (radio_) {
        radio_->set_scan_plan(scanPlan_);  // la seleccion de canales del escaneo normal
        if (radio_->is_open()) radio_->idle();
    }
    forcePilots_ = true;
    emit surveyStopped();
}

void RadioBackend::emitSurvey(const QVector<Pilot> &pilots) {
    SurveyData d;
    std::vector<fpv::SurveyBin> bins = radio_->survey_spectrum(&d.sweeps);
    d.bins.reserve(int(bins.size()));
    for (const auto &b : bins)
        d.bins.push_back(SpectrumPoint{b.mhz, b.mean_db, b.peak_db, b.duty, b.seq, b.last_peak_db});
    d.pilots = pilots;
    const fpv::Radio::SurveyHealth health = radio_->survey_health();
    d.floorDb = health.floor_db;
    for (double mhz : health.clipping_mhz) d.clippedMHz << mhz;
    for (const auto &s : radio_->survey_shots(lastShotMs_)) {
        lastShotMs_ = std::max(lastShotMs_, s.t_ms);
        const QImage img(s.rgbx.data(), s.width, s.height, s.width * 4, QImage::Format_RGBX8888);
        d.shots.push_back(PilotShot{s.mhz, s.snr_db, img.copy()});  // s.rgbx se va al salir
    }
    emit surveyUpdated(d);
}

void RadioBackend::onFrame(const kp::Frame &f) {
    const qint64 t = perf_now_ns();
    const bool tap = tapActive();      // grabando video: este fotograma hace falta aunque la GUI vaya retrasada
    const bool show = reserveFrame();  // la GUI va retrasada: no pintarlo (el siguiente llegara en 16-20 ms)
    if (!tap && !show) return;
    // kp::Frame es R,G,B,0xff por pixel y solo es valido durante la llamada: copiar.
    const QImage img = QImage(f.data, f.width, f.height, f.width * 4, QImage::Format_RGBX8888).copy();
    if (tap) tapFrame(img, t);
    if (show) emit frameReady(img, t);
}

void RadioBackend::poll() {
    if (!radio_) return;
    const QByteArray js = QByteArray::fromStdString(radio_->status_json());
    if (++polls_ % 20 == 0) KP_LOGD("status %s", js.constData());  // cada 5 s con --verbose
    const QJsonObject o = QJsonDocument::fromJson(js).object();
    RadioStatus s = radio::parseStatus(o);
    s.atMs = perf_now_ns() / 1000000;
    emit statusChanged(s);
    logFault(o.value("last_fault").toString(), s.restarts);
    if (handleFailure(s)) return;
    const QVector<Pilot> ps = radio::parsePilots(o);
    // Analizador: su propia vista (cada segundo); la lista de pilotos de la ventana principal no se toca
    if (!surveyPlan_.empty() && o.value("survey").toBool()) {
        // a 2,4 GHz un barrido son 3 pasos (~0.5 s): en cada consulta, para que la barra de barrido se vea avanzar
        if (surveyOnly_ || polls_ % 4 == 0) emitSurvey(ps);
        return;
    }
    // Solo se avisa a la GUI si cambia lo que se muestra. "age_s" sube cada segundo: si entrara en la
    // comparacion, la lista se reconstruiria sin parar (parpadeo, scroll perdido, clics perdidos).
    const QByteArray key = radio::pilotsKey(ps);
    if (key != lastPilotsKey_ || forcePilots_) {
        lastPilotsKey_ = key;
        forcePilots_ = false;
        emit pilotsChanged(ps);
    }
}

void RadioBackend::logFault(const QString &fault, quint64 restarts) {
    // Cada reinicio del flujo deja su motivo en last_fault (p.ej. "... [rx dma reset]" cuando wifi-sdr desatasca
    // el RX DMA, cmake/kepyur_patches.cmake): al log una vez, si no el primer fallo de una racha se pierde.
    if (!fault.isEmpty() && fault != lastFault_)
        KP_LOGW("radio: fallo del flujo (reinicios %llu): %s", static_cast<unsigned long long>(restarts),
                qPrintable(fault));
    lastFault_ = fault;
}

bool RadioBackend::handleFailure(const RadioStatus &s) {
    // Desenchufado (o caido del bus): wifi-sdr lo marca como "lost" y ya no vuelve solo
    const radio::RxFailure failure = radio::rxFailure(s);
    if (failure == radio::RxFailure::Unplugged) {
        adapterLost(s.mode, s.mode == RadioMode::Watch ? s.watchMHz : lastWatchMHz_);
        return true;
    }
    if (s.mode == RadioMode::Watch && s.watchMHz > 0) {
        lastWatchMHz_ = s.watchMHz;
        watchHdz_ = s.hdzero;  // lo que ve de verdad: tras un escaneo sin nada, la radio vuelve al HDZero de antes
    }
    // Atascado. Antes de llegar aqui, en cada fallo por tiempo se reinicia el RX DMA (parche rxdma) y wifi-sdr reabre
    // el adaptador tras el 2.o y el 4.o fallo seguido. Si no puede reabrirlo, o se rinde al 5.o, esto queda de ultimo
    // recurso: cerrarlo y reabrirlo desde aqui (~10 s). Como mucho una vez cada 15 s.
    if (failure != radio::RxFailure::Stuck) return false;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - lastRecoverMs_ <= 15000) return false;
    lastRecoverMs_ = now;
    recover(s.mode, s.watchMHz);
    return true;
}
