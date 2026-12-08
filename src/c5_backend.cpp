#include "c5_backend.h"

#include <QFile>
#include <QSerialPortInfo>
#include <QTimer>

#include <algorithm>
#include <cmath>

#include "log.h"
#include "receivers.h"

namespace {
constexpr quint16 kEspressifVid = 0x303a;  // USB Serial/JTAG nativo de los ESP32
constexpr int kGainDb = 60;                // ganancia fija: con la automatica cada paso iria a otra escala
constexpr int kAskMs = 1500;
// un barrido de 5,8 GHz tarda ~95 ms (medido: 17 pasos): si en este tiempo no acaba, algo se perdio
constexpr int kSweepTimeoutMs = 3000;
// como el RTL8812BU a 2,4 GHz (RadioBackend::poll): la ventana no necesita mas a menudo
constexpr int kEmitMs = 250;
}  // namespace

C5Backend::C5Backend(QObject *parent) : Backend(parent) {}

QString C5Backend::ask(const QByteArray &cmd, const QByteArray &want) {
    port_->write(cmd + '\n');
    std::string buf;
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < kAskMs) {
        if (!port_->waitForReadyRead(int(kAskMs - t.elapsed()))) break;
        buf += port_->readAll().toStdString();
        const std::string l = c5::findReply(buf, want.toStdString());  // solo una linea completa
        if (!l.empty()) return QString::fromStdString(l);
    }
    return {};
}

QString C5Backend::openPort() {
    QSerialPortInfo found;
    for (const auto &p : QSerialPortInfo::availablePorts())
        if (p.hasVendorIdentifier() && p.vendorIdentifier() == kEspressifVid) found = p;
    if (found.isNull())
        return tr("No ESP32-C5 found. Connect it by its native USB port (not the UART bridge).");
    port_->setPort(found);
    if (!port_->open(QIODevice::ReadWrite))
        return tr("Could not open %1: %2").arg(found.portName(), port_->errorString());
    // lo que quedara de una sesion anterior (un SWEEP sin parar): cualquier linea lo para
    port_->write("STOP\n");
    port_->waitForReadyRead(300);
    port_->readAll();
    const QString info = ask("INFO", "C5SDR"), caps = ask("CAPS", "CAPS");
    firmware_ = ask("FWOPT?", "FWOPT").mid(6);
    KP_LOGI("c5: %s, %s, %s", qPrintable(found.portName()), qPrintable(info), qPrintable(firmware_));
    if (info.isEmpty() || !caps.split(' ').contains(QStringLiteral("SWEEP"))) {
        port_->close();
        return tr("The board on %1 does not have a compatible firmware (ESPsoup, with SWEEP).").arg(found.portName());
    }
    if (ask(QByteArray("GAIN MANUAL ") + QByteArray::number(kGainDb), "OK").isEmpty()) KP_LOGW("c5: GAIN sin OK");
    return {};
}

void C5Backend::openDevice() {
    if (!port_) {
        // en el hilo del backend (primer slot llamado), no en el constructor
        port_ = new QSerialPort(this);
        watchdog_ = new QTimer(this);
        watchdog_->setSingleShot(true);
        connect(watchdog_, &QTimer::timeout, this, [this] {
            KP_LOGW("c5: el barrido no acabo en %d ms, otro", kSweepTimeoutMs);
            sweeping_ = false;
            nextSweep();
        });
        connect(port_, &QSerialPort::errorOccurred, this, &C5Backend::onError);
    }
    if (port_->isOpen()) {
        emit opened(true, {});
        return;
    }
    disconnect(port_, &QSerialPort::readyRead, this, &C5Backend::onReadyRead);  // ask() lee a mano
    const QString err = openPort();
    emit opened(err.isEmpty(), err);
    if (!err.isEmpty()) {
        KP_LOGW("c5: no se abre: %s", qPrintable(err));
        return;
    }
    connect(port_, &QSerialPort::readyRead, this, &C5Backend::onReadyRead);
    if (!raw_ && qEnvironmentVariableIsSet("KP_C5_RAW")) {
        raw_ = new QFile(qEnvironmentVariable("KP_C5_RAW"), this);
        if (raw_->open(QIODevice::WriteOnly | QIODevice::Append)) KP_LOGI("c5: guardando lo que manda en %s",
                                                                          qPrintable(raw_->fileName()));
        else KP_LOGW("c5: no se puede guardar en %s", qPrintable(raw_->fileName()));
    }
    reader_ = c5::SweepReader{};
    discard_ = 0;
    emit message(tr("ESP32-C5 connected (%1, %2): analyzers only, no video").arg(port_->portName(), firmware_));
    emitStatus();
}

void C5Backend::closeDevice() {
    endSurvey();
    if (port_ && port_->isOpen()) {
        port_->waitForBytesWritten(200);
        port_->close();
    }
    emit statusChanged(RadioStatus{});
}

void C5Backend::emitStatus() {
    RadioStatus s;
    s.open = port_ && port_->isOpen();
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
    if (!port_ || !port_->isOpen()) {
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
    if (!surveying_ || sweeping_ || !port_->isOpen()) return;
    port_->write(QByteArray::fromStdString(c5::sweepCommand(f0_, f1_)) + '\n');
    sweeping_ = true;
    watchdog_->start(kSweepTimeoutMs);
}

void C5Backend::endSurvey() {
    surveying_ = false;
    if (sweeping_ && port_ && port_->isOpen()) {
        port_->write("STOP\n");  // cualquier linea para el SWEEP; su END SWEEP llega igual (o ya venia)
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
    const QByteArray data = port_->readAll();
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

void C5Backend::onError(QSerialPort::SerialPortError e) {
    if (e != QSerialPort::ResourceError) return;  // desenchufado
    KP_LOGW("c5: puerto perdido: %s", qPrintable(port_->errorString()));
    const bool was = surveying_;
    surveying_ = sweeping_ = false;
    discard_ = 0;
    watchdog_->stop();
    port_->close();
    emit statusChanged(RadioStatus{});
    if (was) emit surveyStopped();
    emit lost(tr("ESP32-C5 disconnected"));
}
