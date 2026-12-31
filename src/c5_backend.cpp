#include "c5_backend.h"

#include <QFile>
#include <QTimer>

#include <algorithm>
#include <chrono>
#include <cmath>

#include "c5_firmware.h"
#include "log.h"
#include "receivers.h"

namespace {
constexpr int kGainDb = 60;    // ganancia fija: con la automatica cada paso iria a otra escala
constexpr int kAskMs = 1500;   // plazo de cada respuesta de la apertura
constexpr int kDrainMs = 300;  // tras el STOP de la apertura, lo que llegue aun es de antes
// ESPsoup 0.7.1 a veces no contesta tras enchufar la placa, hasta reiniciarla por el USB (medido: desenchufar y
// enchufar, muda; el boton RESET tampoco; reiniciada por RTS, arranca y contesta). Tras reiniciarla, lo que tarda en
// arrancar (medido: app_main a los ~0,2 s), con margen
constexpr int kBootMs = 1500;
// ESPsoup 0.7.1 pierde la orden que llega justo despues del STOP que para el video (medido: STOP y VFM seguidos, el
// VFM no arranca; con 0,1 s entre ellos, si): las siguientes esperan esto. Tras parar un barrido a medias, igual
// (medido el 2026-12-15 con pitscope-c5 0.7.1: STOP y SWEEP en el mismo envio, el SWEEP no contesta; con 150 ms entre
// ellos, si), pero solo hasta su "END SWEEP", que llega a los ~2 ms: esto, por si no llega
constexpr int kAfterStopMs = 150;
// un barrido de 5,8 GHz tarda ~95 ms (medido: 17 pasos): si en este tiempo no acaba, algo se perdio
constexpr int kSweepTimeoutMs = 3000;
// como el RTL8812BU a 2,4 GHz (RadioBackend::poll): la ventana no necesita mas a menudo
constexpr int kEmitMs = 250;
// viendo un canal, el C5 manda una trama cada ~16 ms (4 bloques de 8192 bytes a 20 MS/s, docs/espsoup-c5.md): sin
// ninguna en este tiempo, no hay senal
constexpr int kVideoQuietMs = 1000;
// estos campos seguidos en H.264 sin sacar una imagen (~1 s, mas de una imagen entera): no hay forma, en JPEG
constexpr int kMaxH264Failed = 40;
// el desplazamiento del VTX vale si es de hace menos de esto (como el off_mhz del RTL8812BU, src/radio/radio.cpp)
constexpr int kOffMaxAgeMs = 2500;
// y se apunta en el registro al engancharse y luego cada tanto, con sus niveles: para comprobar el signo con un VTX
constexpr int kOffLogMs = 5000;
// Escanear: la banda de los canales analogicos (L 5362 .. R8 5917, y algo mas) y cuantos barridos del C5 se miran
// (con 5, los VTX salen como en el analizador: test/data/c5_sweep_r1.raw)
constexpr double kScanLoMHz = 5330, kScanHiMHz = 5970;
constexpr int kScanSweeps = 5;

qint64 nowNs() {  // como perf_now_ns (src/video_widget.h), que va con la ventana
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}
}  // namespace

C5Backend::C5Backend(SerialLink *link, QObject *parent) : Backend(parent), link_(link) {
    link_->setParent(this);  // va con el backend a su hilo
}

void C5Backend::openDevice() {
    if (!watchdog_) {
        // en el hilo del backend (primer slot llamado), no en el constructor
        watchdog_ = new QTimer(this);
        watchdog_->setSingleShot(true);
        connect(watchdog_, &QTimer::timeout, this, [this] {
            if (job_ == Job::Video) {  // no llegan lineas: sin senal
                watch_.st = 0;
                return emitStatus();
            }
            KP_LOGW("c5: el barrido no acabo en %d ms, otro", kSweepTimeoutMs);
            sweeping_ = false;
            nextSweep();
        });
        holdTimer_ = new QTimer(this);
        holdTimer_->setSingleShot(true);
        connect(holdTimer_, &QTimer::timeout, this, &C5Backend::releaseHeld);
        openTimer_ = new QTimer(this);
        openTimer_->setSingleShot(true);
        connect(openTimer_, &QTimer::timeout, this, &C5Backend::openingTimeout);
        connect(link_, &SerialLink::openFinished, this, &C5Backend::onLinkOpened);
        connect(link_, &SerialLink::readyRead, this, &C5Backend::onReadyRead);
        connect(link_, &SerialLink::lost, this, &C5Backend::onLost);
    }
    if (ready()) {
        emit opened(true, {});
        return;
    }
    if (conn_.step != Step::Closed) return;  // ya se esta abriendo: su opened llegara
    conn_ = Connection{};
    conn_.step = Step::Finding;
    link_->open();
}

void C5Backend::onLinkOpened(SerialLink::Open result) {
    if (conn_.step != Step::Finding) {  // se cerro mientras se buscaba
        if (result == SerialLink::Open::Ok) link_->close();
        return;
    }
    const bool say = missing_ == Missing::Say || (missing_ == Missing::SayIfAsked && userAsked_);
    if (result == SerialLink::Open::NotFound && !say) return openFailed(QString());
    if (result == SerialLink::Open::NotFound)
        return openFailed(tr("No ESP32-C5 found. Connect it by its native USB port (not the UART bridge)."));
    if (result == SerialLink::Open::Unsupported)
        return openFailed(tr("This browser cannot talk to the ESP32-C5 (it has no Web Serial): open the page in "
                             "Chrome or Edge on a computer."));
    if (result == SerialLink::Open::Failed)
        return openFailed(tr("Could not open %1: %2").arg(link_->portName(), link_->errorString()));
    // lo que quedara de una sesion anterior (un SWEEP sin parar): cualquier linea lo para
    link_->write("STOP\n");
    conn_.step = Step::Draining;
    openTimer_->start(kDrainMs);
}

void C5Backend::ask(Step step) {
    conn_.step = step;
    conn_.buf.clear();
    link_->write(command(step) + '\n');
    openTimer_->start(kAskMs);
}

void C5Backend::openingData(const QByteArray &data) {
    // lo de antes del STOP, o lo que imprime al arrancar: se tira
    if (conn_.step == Step::Finding || conn_.step == Step::Draining || conn_.step == Step::Booting) return;
    conn_.buf += data.toStdString();
    const std::string l = c5::findReply(conn_.buf, replyKey(conn_.step));  // linea completa
    if (!l.empty()) answered(QString::fromStdString(l));
}

void C5Backend::openingTimeout() {
    if (conn_.step == Step::Draining || conn_.step == Step::Booting) ask(Step::Info);
    else answered({});
}

void C5Backend::answered(const QString &reply) {
    openTimer_->stop();
    switch (conn_.step) {
    case Step::Info:
        if (reply.isEmpty() && !conn_.reset) return resetBoard();
        conn_.info = reply;
        return ask(Step::Caps);
    case Step::Caps:
        conn_.caps = reply;
        jpeg_ = p4Color_ = h264_ = false;
        // VFM256: el C5 habla por SDIO, asi que delante hay un puente. A otro C5 no se le pregunta: no contestaria
        return ask(reply.split(' ').contains(QStringLiteral("VFM256")) ? Step::Bridge : Step::FwOpt);
    case Step::Bridge:
        jpeg_ = reply.split(' ').contains(QStringLiteral("P4JPEG"));
        p4Color_ = reply.split(' ').contains(QStringLiteral("P4RAW")) &&
                   conn_.caps.split(' ').contains(QStringLiteral("VFMRAW"));
        h264_ = p4Color_ && reply.split(' ').contains(QStringLiteral("P4H264")) && H264Decoder::create(544, 240);
        KP_LOGI("c5: puente ESP32-P4: %s", reply.isEmpty() ? "no contesta" : qPrintable(reply));
        return ask(Step::FwOpt);
    case Step::FwOpt:
        firmware_ = reply.mid(6);
        KP_LOGI("c5: %s, %s, %s", qPrintable(link_->portName()), qPrintable(conn_.info), qPrintable(firmware_));
        if (conn_.info.isEmpty() || !conn_.caps.split(' ').contains(QStringLiteral("SWEEP")))
            return openFailed(tr("The board on %1 does not have a compatible firmware (pitscope-c5, or ESPsoup with SWEEP). How to "
                                 "install it: %2")
                                  .arg(link_->portName(), c5FirmwareUrl()));
        link_->rememberBoard();
        video_ = conn_.caps.split(' ').contains(QStringLiteral("DEMODFM"));
        color_ = conn_.caps.split(' ').contains(QStringLiteral("VFMCOLOR"));
        compressed_ = conn_.caps.split(' ').contains(QStringLiteral("VFMZ"));
        fast_ = compressed_ && conn_.caps.split(' ').contains(QStringLiteral("VFMBS"));
        return ask(Step::Gain);
    case Step::Gain:
        if (reply.isEmpty()) KP_LOGW("c5: GAIN sin OK");
        return finishOpen();
    default:
        return;
    }
}

void C5Backend::resetBoard() {
    if (!link_->knownBoard() && !userAsked_) {
        KP_LOGW("c5: %s no contesta y no se conoce: no se reinicia", qPrintable(link_->portName()));
        return openFailed(tr("The board on %1 does not answer. If it is your ESP32-C5, press Connect to restart it.")
                              .arg(link_->portName()));
    }
    KP_LOGW("c5: %s no contesta: se reinicia por el USB", qPrintable(link_->portName()));
    conn_.reset = true;
    conn_.step = Step::Booting;
    link_->resetBoard();
    openTimer_->start(kBootMs);
}

void C5Backend::openFailed(const QString &error) {
    openTimer_->stop();
    conn_ = Connection{};
    link_->close();
    KP_LOGW("c5: no se abre: %s", qPrintable(error));
    emit opened(false, error);
}

void C5Backend::finishOpen() {
    conn_ = Connection{};
    conn_.step = Step::Ready;
    emit opened(true, {});
    if (!raw_ && qEnvironmentVariableIsSet("KP_C5_RAW")) {
        raw_ = new QFile(qEnvironmentVariable("KP_C5_RAW"), this);
        if (raw_->open(QIODevice::WriteOnly | QIODevice::Append)) KP_LOGI("c5: guardando lo que manda en %s",
                                                                          qPrintable(raw_->fileName()));
        else KP_LOGW("c5: no se puede guardar en %s", qPrintable(raw_->fileName()));
    }
    reader_ = c5::SweepReader{};
    videoReader_ = c5::VideoReader{};
    discard_ = 0;
    emit message(tr("ESP32-C5 connected (%1, %2)").arg(link_->portName(), firmware_));
    emitStatus();
}

QByteArray C5Backend::command(Step step) {
    switch (step) {
    case Step::Info: return "INFO";
    case Step::Caps: return "CAPS";
    case Step::Bridge: return "P4?";
    case Step::FwOpt: return "FWOPT?";
    case Step::Gain: return QByteArray("GAIN MANUAL ") + QByteArray::number(kGainDb);
    default: return {};
    }
}

std::string C5Backend::replyKey(Step step) {
    switch (step) {
    case Step::Info: return "C5SDR";
    case Step::Caps: return "CAPS";
    case Step::Bridge: return "P4";
    case Step::FwOpt: return "FWOPT";
    case Step::Gain: return "OK";
    default: return {};
    }
}

void C5Backend::closeDevice() {
    endJob();
    if (openTimer_) openTimer_->stop();
    conn_ = Connection{};
    link_->close();
    emit statusChanged(RadioStatus{});
}

void C5Backend::emitStatus() {
    lastStatus_.start();
    RadioStatus s;
    s.atMs = nowNs() / 1000000;  // como RadioBackend: el aviso de sintonia cuenta con ella sus 5 s
    s.open = ready();
    s.chip = QStringLiteral("esp32c5");
    s.fullDetail = p4Color_;
    s.mode = job_ == Job::Video ? RadioMode::Watch : job_ == Job::Scan ? RadioMode::Scan : RadioMode::Idle;
    if (job_ == Job::Scan) {
        s.scanSteps = kScanSweeps;
        s.scanStep = std::min(kScanSweeps, scanned_);
    }
    if (job_ == Job::Video) {
        s.watchMHz = watch_.mhz;
        s.locked = watch_.st & c5::kVideoLocked;
        s.lock = s.locked ? 1 : 0;
        if (s.locked) s.videoStd = watch_.st & c5::kVideoNtsc ? QStringLiteral("NTSC") : QStringLiteral("PAL");
        if (s.locked && watch_.offMHz && watch_.offAt.elapsed() < kOffMaxAgeMs) s.offMHz = watch_.offMHz;
        const qint64 ms = watch_.since.isValid() ? watch_.since.elapsed() : 0;
        if (ms > 0) s.fps = watch_.pictures * 1000.0 / ms;
    }
    emit statusChanged(s);
}

bool C5Backend::canWatch() {
    if (video_) return true;
    emit message(tr("This ESP32-C5 firmware has no video (DEMODFM): update it from %1").arg(c5FirmwareUrl()));
    return false;
}

void C5Backend::startScan() {
    if (!ready() || !canWatch()) return emitStatus();
    // de cada paso se usan +-kStepMhz/2, como en startSurvey
    startSweeps(Job::Scan, kScanLoMHz, kScanHiMHz, kScanSweeps);
    scanned_ = 0;
    survey_.setMemory(fpv::SurveyGrid::kMemoryS);  // de sobra: todos sus barridos cuentan igual
    KP_LOGI("c5: escaneando %.0f-%.0f MHz", kScanLoMHz, kScanHiMHz);
    emitStatus();
    nextSweep();
}

void C5Backend::finishScan() {
    const auto vtx = survey_.vtx();  // el mas fuerte, primero
    QVector<Pilot> pilots;
    for (const auto &v : vtx) {
        Pilot p;
        p.freqMHz = v.mhz;
        p.snrDb = v.snrDb;
        p.name = QString::fromStdString(v.name);
        pilots.push_back(p);
    }
    KP_LOGI("c5: escaneo: %d VTX", int(pilots.size()));
    endJob();
    emit pilotsChanged(pilots);
    if (pilots.isEmpty()) {
        emit message(tr("No analog video found"));
        return emitStatus();
    }
    watch(pilots.front().freqMHz);
}

void C5Backend::watch(double freqMHz) {
    if (!ready() || !canWatch()) return emitStatus();
    endJob();
    job_ = Job::Video;
    watch_ = Watch{};
    watch_.mhz = freqMHz;
    picture_ = c5::Picture{};
    fields_ = c5::FieldPair{};
    h264Fields_ = H264Fields{};
    send(QByteArray::fromStdString(c5::tuneCommand(freqMHz)) + '\n');
    if (p4Color_ && !fullVideo()) send(QByteArray(c5::kBridgeColorOff) + '\n');
    if (fullVideo()) {
        send(QByteArray(fullCommand()) + '\n');
        send(QByteArray(c5::kRawVideo) + '\n');
    } else if (jpegVideo()) {
        send(QByteArray(c5::kUncompressedVideo) + '\n');
        send(QByteArray(c5::kBridgeJpeg) + '\n');
        send(QByteArray::fromStdString(c5::jpegVideoCommand(colorVideo())) + '\n');
    } else {
        if (compressed_) send(QByteArray(c5::kCompressedVideo) + '\n');
        send(QByteArray::fromStdString(c5::videoCommand(colorVideo(), detail_ != VideoDetail::Smooth, fast_)) + '\n');
    }
    KP_LOGI("c5: viendo %.1f MHz", freqMHz);
    emitStatus();
}

void C5Backend::setVideoDetail(VideoDetail d) {
    if (detail_ == d) return;
    detail_ = d;
    if (job_ == Job::Video) watch(watch_.mhz);
}

void C5Backend::setColorVideo(bool on) {
    const bool was = colorVideo();
    colorWanted_ = on;
    // en la detallada el color llega siempre: lo quita addColorField
    if (colorVideo() != was && job_ == Job::Video && !fullVideo()) watch(watch_.mhz);
}

void C5Backend::stop() {
    endJob();
    emitStatus();
}

void C5Backend::startSurvey(double loMHz, double hiMHz) {
    if (!ready()) {
        emit surveyStopped();
        return;
    }
    const auto task = hiMHz < 3000 ? receivers::Task::Analyzer24 : receivers::Task::Analyzer58;
    if (!receivers::canDo(receivers::Receiver::Esp32c5, task)) {  // de momento, el de 2,4 GHz (src/receivers.h)
        emit message(tr("The ESP32-C5 does not do the 2.4 GHz analyzer yet: it needs the adapter"));
        emit surveyStopped();
        return;
    }
    const bool wasVideo = job_ == Job::Video || job_ == Job::Scan;
    startSweeps(Job::Survey, loMHz, hiMHz, 0);
    if (wasVideo) emitStatus();  // el video se ha parado
    lastEmit_.invalidate();
    nextSweep();
}

// Para lo que hubiera (otra banda del analizador no entra en este) y prepara los barridos: de cada paso se usan
// +-kStepMhz/2, centros desde lo + 10 hasta hi - 10. perSurvey 0: los de un barrido del analizador
void C5Backend::startSweeps(Job job, double loMHz, double hiMHz, int perSurvey) {
    const int half = int(c5::kStepMhz / 2);
    endJob(job != Job::Survey);  // otra banda del analizador: el analisis sigue
    f0_ = int(std::lround(loMHz)) + half;
    f1_ = std::max(f0_, int(std::lround(hiMHz)) - half);
    if (perSurvey == 0) perSurvey = c5::sweepsPerSurvey(f0_, f1_);
    // como RadioBackend: 5,8 GHz en la rejilla de siempre (5300..6000 MHz, bins 0); otra banda (2,4 GHz), en la suya
    const int bins = hiMHz < 3000 ? int(std::ceil((hiMHz - loMHz) * 1e6 / fpv::SurveyGrid::kBin)) : 0;
    survey_.setMemory(memory_);
    survey_.reset(loMHz * 1e6, bins, perSurvey);
    if (job == Job::Survey)
        KP_LOGI("c5: analizador %.0f-%.0f MHz, pasos %d..%d, %d barridos del C5 por barrido", loMHz, hiMHz, f0_, f1_,
                perSurvey);
    surveyClock_.start();
    job_ = job;
}

void C5Backend::nextSweep() {
    if ((job_ != Job::Survey && job_ != Job::Scan) || sweeping_ || !ready()) return;
    send(QByteArray::fromStdString(c5::sweepCommand(f0_, f1_)) + '\n');
    sweeping_ = true;
    watchdog_->start(kSweepTimeoutMs);
}

void C5Backend::endJob(bool tellSurvey) {
    const Job was = std::exchange(job_, Job::Idle);
    // cualquier linea para el SWEEP o el VFM; el END SWEEP llega igual (o ya venia)
    if (ready() && (sweeping_ || was == Job::Video)) link_->write("STOP\n");
    held_.clear();  // lo que esperaba era para lo que se acaba de parar
    const bool stoppedSweep = sweeping_ && ready();  // su END SWEEP aun ha de llegar
    if (ready() && (was == Job::Video || stoppedSweep) && holdTimer_) holdTimer_->start(kAfterStopMs);
    if (stoppedSweep) discard_++;
    if (watchdog_) watchdog_->stop();
    sweeping_ = false;
    if (was == Job::Survey && tellSurvey) emit surveyStopped();
}

void C5Backend::releaseHeld() {
    if (ready()) link_->write(held_);
    held_.clear();
}

void C5Backend::send(const QByteArray &line) {
    if (holdTimer_ && holdTimer_->isActive()) held_ += line;
    else link_->write(line);
}

void C5Backend::stopSurvey() {
    if (job_ == Job::Survey) return endJob();  // con su surveyStopped
    emit surveyStopped();  // siempre responde, como RadioBackend::stopSurvey
}

void C5Backend::setSurveyMemory(double seconds) {
    memory_ = seconds;
    if (job_ == Job::Survey) survey_.setMemory(seconds);
}

void C5Backend::onReadyRead() {
    const QByteArray data = link_->readAll();
    if (!ready()) return openingData(data);
    if (raw_ && raw_->isOpen()) raw_->write(data);
    // cada lector se salta lo que no es suyo: lo que quede de lo anterior (un barrido parado, el video) no estorba
    sweepsArrived(data);
    videoArrived(data);
    nextSweep();
}

void C5Backend::sweepsArrived(const QByteArray &data) {
    const auto sweeps = reader_.feed(data.constData(), size_t(data.size()));
    bool merged = false;
    for (const auto &sw : sweeps) {
        if (discard_ > 0) {  // el final de uno que se paro: la placa ya atiende, lo que esperaba puede ir
            if (--discard_ == 0 && holdTimer_->isActive()) {
                holdTimer_->stop();
                releaseHeld();
            }
            continue;
        }
        sweeping_ = false;
        watchdog_->stop();
        if (job_ != Job::Survey && job_ != Job::Scan) continue;
        if (sw.badSteps) KP_LOGW("c5: %d paso(s) con el CRC mal", sw.badSteps);
        survey_.add(sw, surveyClock_.nsecsElapsed() / 1e9);
        merged = true;
        if (job_ == Job::Scan) ++scanned_;
    }
    if (!merged) return;
    if (job_ == Job::Scan) return scanned_ >= kScanSweeps ? finishScan() : emitStatus();
    if (!lastEmit_.isValid() || lastEmit_.elapsed() >= kEmitMs) emitSurvey();
}

void C5Backend::videoArrived(const QByteArray &data) {
    const int bad = videoReader_.badFrames();
    auto frames = videoReader_.feed(data.constData(), size_t(data.size()));
    if (videoReader_.badFrames() > bad)
        KP_LOGW("c5: %d trama(s) de video con el CRC mal", videoReader_.badFrames() - bad);
    if (job_ == Job::Video && bridgeFailed()) return watch(watch_.mhz);
    if (job_ != Job::Video || frames.empty()) return;  // nada, o lo que llega tras un STOP
    const unsigned st = watch_.st;
    for (auto &f : frames) {
        if (f.field.colour) addColorField(f.field);
        else if (!f.field.data.empty()) unpackField(f);
        watch_.st = f.st;
        if (f.st & c5::kVideoLocked) {
            watch_.offMHz = c5::carrierOffsetMhz(f.tipKhz, f.blankKhz, watch_.mhz);
            watch_.offAt.start();
            if (!watch_.offLogged.isValid() || watch_.offLogged.elapsed() >= kOffLogMs) {
                KP_LOGI("c5: viendo %.1f MHz, el VTX a %+.1f MHz (tip %d kHz, blank %d kHz)", watch_.mhz,
                        *watch_.offMHz, f.tipKhz, f.blankKhz);
                watch_.offLogged.start();
            }
        }
        for (const auto &g : picture_.add(f)) showPicture(g);
    }
    if (h264Failed()) return watch(watch_.mhz);
    watchdog_->start(kVideoQuietMs);
    if (watch_.st != st || lastStatus_.elapsed() >= kEmitMs) emitStatus();
}

bool C5Backend::bridgeFailed() {
    const std::string e = videoReader_.error();
    if (fullVideo() && h264_ && e.rfind("p4_", 0) == 0) {
        KP_LOGW("c5: el puente no puede con H.264 (%s): en JPEG hasta volver a conectar", e.c_str());
        h264_ = false;
        videoReader_ = c5::VideoReader{};  // sin este error: el siguiente ya es del JPEG
        return true;
    }
    if (fullVideo() && (e.rfind("vfmraw_", 0) == 0 || e.rfind("p4_", 0) == 0)) {
        KP_LOGW("c5: la imagen detallada no arranca (%s): nitida hasta volver a conectar", e.c_str());
        p4Color_ = false;
        return true;
    }
    if (jpegVideo() && e.rfind("vfm_", 0) == 0) {
        KP_LOGW("c5: el video de 256 px no arranca (%s): sin JPEG hasta volver a conectar", e.c_str());
        jpeg_ = false;
        return true;
    }
    return false;
}

void C5Backend::addColorField(const c5::CodedField &f) {
    if (f.h264 && !h264Fields_.gate.pass(f)) return;  // se perdio uno: hasta la siguiente imagen entera
    QImage img = f.h264 ? unpackH264(f) : QImage::fromData(f.data.data(), int(f.data.size()), "JPG");
    if (!colorWanted_) img = std::move(img).convertToFormat(QImage::Format_Grayscale8);
    img = std::move(img).convertToFormat(QImage::Format_RGB888);
    if (img.width() != f.width || img.height() != f.height) {
        KP_LOGW("c5: un campo en color que no se abre (%d bytes)", int(f.data.size()));
        return;
    }
    std::vector<uint8_t> rgb;
    rgb.reserve(size_t(img.width()) * img.height() * 3);
    for (int y = 0; y < img.height(); ++y) rgb.insert(rgb.end(), img.scanLine(y), img.scanLine(y) + img.width() * 3);
    if (const auto g = fields_.add(f, std::move(rgb))) showPicture(*g);
}

QImage C5Backend::unpackH264(const c5::CodedField &f) {
    H264Fields &h = h264Fields_;
    if (h.width != f.width || h.height != f.height) {  // el primero, o cambio la norma
        for (auto &d : h.decoder) d = H264Decoder::create(f.width, f.height);
        h.width = f.width;
        h.height = f.height;
    }
    const auto &d = h.decoder[f.second];
    const auto rgb = c5::nv12ToRgb(d ? d->decode(f.data) : std::vector<uint8_t>{}, f.width, f.height);
    h.failed = rgb.empty() ? h.failed + 1 : 0;
    return rgb.empty() ? QImage{} : QImage(rgb.data(), f.width, f.height, f.width * 3, QImage::Format_RGB888).copy();
}

bool C5Backend::h264Failed() {
    if (!h264_ || h264Fields_.failed < kMaxH264Failed) return false;
    KP_LOGW("c5: Windows no descomprime los campos en H.264: en JPEG hasta volver a conectar");
    h264_ = false;
    return true;
}

void C5Backend::unpackField(c5::VideoFrame &f) {
    const QImage img = QImage::fromData(f.field.data.data(), int(f.field.data.size()), "JPG")
                           .convertToFormat(QImage::Format_Grayscale8);
    if (img.width() != f.field.width || img.height() != f.field.height) {
        KP_LOGW("c5: un campo en JPEG que no se abre (%d bytes)", int(f.field.data.size()));
        return;
    }
    std::vector<uint8_t> levels;
    levels.reserve(size_t(img.width()) * img.height());
    for (int y = 0; y < img.height(); ++y) levels.insert(levels.end(), img.scanLine(y), img.scanLine(y) + img.width());
    f.lines = c5::fieldLines(f.field, levels);
}

// En el formato de las del RTL8812BU (Backend::frameReady): 720 de ancho, RGBX8888; en color si llega
void C5Backend::showPicture(const c5::Image &g) {
    if (!watch_.since.isValid()) watch_.since.start();
    else ++watch_.pictures;  // las que llegan desde la primera: imagenes por segundo
    const bool tap = tapActive();
    if (!tap && !reserveFrame()) return;
    const QImage small = g.rgb.empty()
                             ? QImage(g.px.data(), g.width, g.height, g.width, QImage::Format_Grayscale8)
                             : QImage(g.rgb.data(), g.width, g.height, g.width * 3, QImage::Format_RGB888);
    const QImage img = small.scaled(720, g.height, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                           .convertToFormat(QImage::Format_RGBX8888);
    const qint64 ns = nowNs();
    if (tap) {
        tapFrame(img, ns);
        if (!reserveFrame()) return;
    }
    emit frameReady(img, ns);
}

void C5Backend::emitSurvey() {
    lastEmit_.start();
    SurveyData d;
    d.sweeps = survey_.sweeps();
    const auto bins = survey_.spectrum();
    for (const auto &b : bins)
        d.bins.push_back(
            SpectrumPoint{b.mhz, b.mean_db, b.peak_db, b.duty, b.seq, b.last_peak_db, b.last_mean_db});
    // lo que hay en el aire: los VTX analogicos por la forma de su espectro (sin comprobar su video, c5::Survey::vtx)
    QString air, said;
    for (const auto &v : survey_.vtx()) {
        Pilot p;
        p.freqMHz = v.mhz;
        p.snrDb = v.snrDb;
        p.name = QString::fromStdString(v.name);
        d.pilots.push_back(p);
        air += QStringLiteral("%1 %2; ").arg(p.name).arg(v.mhz, 0, 'f', 0);  // su ancho baila (5,3-6,6 MHz)
        said += QStringLiteral("%1 %2 MHz (%3 dB, %4 MHz); ")
                    .arg(p.name).arg(v.mhz, 0, 'f', 1).arg(v.snrDb, 0, 'f', 0).arg(v.bwMhz, 0, 'f', 1);
    }
    if (air != air_) {  // en el log, como "elrs: en el aire": cuando cambia, no en cada envio
        air_ = air;
        KP_LOGI("c5: VTX en el aire: %s", said.isEmpty() ? "ninguno" : qPrintable(said.chopped(2)));
    }
    emit surveyUpdated(d);
}

void C5Backend::onLost() {
    if (!ready()) {  // abriendo
        if (conn_.step != Step::Closed) openFailed(tr("ESP32-C5 disconnected"));
        return;
    }
    KP_LOGW("c5: puerto perdido: %s", qPrintable(link_->errorString()));
    const bool was = job_ == Job::Survey;
    job_ = Job::Idle;
    sweeping_ = false;
    conn_ = Connection{};
    discard_ = 0;
    watchdog_->stop();
    link_->close();
    emit statusChanged(RadioStatus{});
    if (was) emit surveyStopped();
    emit lost(tr("ESP32-C5 disconnected"));
}
