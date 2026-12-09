#include "c5_backend.h"

#include <QFile>
#include <QTimer>

#include <algorithm>
#include <cmath>

#include "app_name.h"
#include "log.h"
#include "receivers.h"

namespace {
constexpr int kGainDb = 60;    // ganancia fija: con la automatica cada paso iria a otra escala
constexpr int kAskMs = 1500;   // plazo de cada respuesta de la apertura
constexpr int kDrainMs = 300;  // tras el STOP de la apertura, lo que llegue aun es de antes
// un barrido de 5,8 GHz tarda ~95 ms (medido: 17 pasos): si en este tiempo no acaba, algo se perdio
constexpr int kSweepTimeoutMs = 3000;
// como el RTL8812BU a 2,4 GHz (RadioBackend::poll): la ventana no necesita mas a menudo
constexpr int kEmitMs = 250;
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
            KP_LOGW("c5: el barrido no acabo en %d ms, otro", kSweepTimeoutMs);
            sweeping_ = false;
            nextSweep();
        });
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
    if (conn_.step == Step::Finding || conn_.step == Step::Draining) return;  // lo de antes del STOP: se tira
    conn_.buf += data.toStdString();
    const std::string l = c5::findReply(conn_.buf, replyKey(conn_.step));  // linea completa
    if (!l.empty()) answered(QString::fromStdString(l));
}

void C5Backend::openingTimeout() {
    if (conn_.step == Step::Draining) ask(Step::Info);
    else answered({});
}

void C5Backend::answered(const QString &reply) {
    openTimer_->stop();
    switch (conn_.step) {
    case Step::Info:
        conn_.info = reply;
        return ask(Step::Caps);
    case Step::Caps:
        conn_.caps = reply;
        return ask(Step::FwOpt);
    case Step::FwOpt:
        firmware_ = reply.mid(6);
        KP_LOGI("c5: %s, %s, %s", qPrintable(link_->portName()), qPrintable(conn_.info), qPrintable(firmware_));
        if (conn_.info.isEmpty() || !conn_.caps.split(' ').contains(QStringLiteral("SWEEP")))
            return openFailed(tr("The board on %1 does not have a compatible firmware (ESPsoup, with SWEEP). How to "
                                 "install it: %2")
                                  .arg(link_->portName(), firmwareHelpUrl()));
        return ask(Step::Gain);
    case Step::Gain:
        if (reply.isEmpty()) KP_LOGW("c5: GAIN sin OK");
        return finishOpen();
    default:
        return;
    }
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
    discard_ = 0;
    emit message(tr("ESP32-C5 connected (%1, %2): analyzers only, no video").arg(link_->portName(), firmware_));
    emitStatus();
}

QString C5Backend::firmwareHelpUrl() {
    // el ancla del titulo de la seccion en GitHub; en espanol, la del README.es.md (traduccion)
    return QString::fromLatin1(kRepoUrl) + tr("/blob/main/README.md#esp32-c5-board-espsoup-firmware");
}

QByteArray C5Backend::command(Step step) {
    switch (step) {
    case Step::Info: return "INFO";
    case Step::Caps: return "CAPS";
    case Step::FwOpt: return "FWOPT?";
    case Step::Gain: return QByteArray("GAIN MANUAL ") + QByteArray::number(kGainDb);
    default: return {};
    }
}

std::string C5Backend::replyKey(Step step) {
    switch (step) {
    case Step::Info: return "C5SDR";
    case Step::Caps: return "CAPS";
    case Step::FwOpt: return "FWOPT";
    case Step::Gain: return "OK";
    default: return {};
    }
}

void C5Backend::closeDevice() {
    endSurvey();
    if (openTimer_) openTimer_->stop();
    conn_ = Connection{};
    link_->close();
    emit statusChanged(RadioStatus{});
}

void C5Backend::emitStatus() {
    RadioStatus s;
    s.open = ready();
    s.chip = QStringLiteral("esp32c5");
    s.mode = QStringLiteral("idle");
    emit statusChanged(s);
}

void C5Backend::startScan() {
    emit message(tr("The ESP32-C5 has no video: use the analyzers"));
    emitStatus();
}

void C5Backend::watch(double) { startScan(); }

void C5Backend::stop() {
    endSurvey();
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
    // de cada paso se usan +-kStepMhz/2: centros desde lo + 10 hasta hi - 10
    const int half = int(c5::kStepMhz / 2);
    f0_ = int(std::lround(loMHz)) + half;
    f1_ = std::max(f0_, int(std::lround(hiMHz)) - half);
    const int perSurvey = c5::sweepsPerSurvey(f0_, f1_);
    // como RadioBackend: 5,8 GHz en la rejilla de siempre (5300..6000 MHz, bins 0); otra banda (2,4 GHz), en la suya
    const int bins = hiMHz < 3000 ? int(std::ceil((hiMHz - loMHz) * 1e6 / fpv::SurveyGrid::kBin)) : 0;
    survey_.setMemory(memory_);
    survey_.reset(loMHz * 1e6, bins, perSurvey);
    KP_LOGI("c5: analizador %.0f-%.0f MHz, pasos %d..%d, %d barridos del C5 por barrido", loMHz, hiMHz, f0_, f1_,
            perSurvey);
    endSurvey();  // un barrido de antes (otra banda) no entra en este
    surveying_ = true;
    lastEmit_.invalidate();
    nextSweep();
}

void C5Backend::nextSweep() {
    if (!surveying_ || sweeping_ || !ready()) return;
    link_->write(QByteArray::fromStdString(c5::sweepCommand(f0_, f1_)) + '\n');
    sweeping_ = true;
    watchdog_->start(kSweepTimeoutMs);
}

void C5Backend::endSurvey() {
    surveying_ = false;
    if (sweeping_ && ready()) {
        link_->write("STOP\n");  // cualquier linea para el SWEEP; su END SWEEP llega igual (o ya venia)
        discard_++;
    }
    if (watchdog_) watchdog_->stop();
    sweeping_ = false;
}

void C5Backend::stopSurvey() {
    endSurvey();
    emit surveyStopped();  // siempre responde, como RadioBackend::stopSurvey
}

void C5Backend::setSurveyMemory(int sweeps) {
    memory_ = sweeps;
    survey_.setMemory(sweeps);
}

void C5Backend::onReadyRead() {
    const QByteArray data = link_->readAll();
    if (!ready()) return openingData(data);
    if (raw_ && raw_->isOpen()) raw_->write(data);
    const auto sweeps = reader_.feed(data.constData(), size_t(data.size()));
    bool merged = false;
    for (const auto &sw : sweeps) {
        if (discard_ > 0) {  // el final de uno que se paro
            discard_--;
            continue;
        }
        sweeping_ = false;
        watchdog_->stop();
        if (!surveying_) continue;
        if (sw.badSteps) KP_LOGW("c5: %d paso(s) con el CRC mal", sw.badSteps);
        survey_.add(sw);
        merged = true;
    }
    if (merged && (!lastEmit_.isValid() || lastEmit_.elapsed() >= kEmitMs)) emitSurvey();
    nextSweep();
}

void C5Backend::emitSurvey() {
    lastEmit_.start();
    SurveyData d;
    d.sweeps = survey_.sweeps();
    const auto bins = survey_.spectrum();
    for (const auto &b : bins)
        d.bins.push_back(SpectrumPoint{b.mhz, b.mean_db, b.peak_db, b.duty, b.seq, b.last_peak_db});
    // lo que hay en el aire: los VTX analogicos por la forma de su espectro (sin comprobar su video, c5::findVtx)
    QString air, said;
    for (const auto &v : c5::findVtx(bins)) {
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
    const bool was = surveying_;
    surveying_ = sweeping_ = false;
    conn_ = Connection{};
    discard_ = 0;
    watchdog_->stop();
    link_->close();
    emit statusChanged(RadioStatus{});
    if (was) emit surveyStopped();
    emit lost(tr("ESP32-C5 disconnected"));
}
