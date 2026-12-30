#include "web_radio_backend.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <chrono>

#include "log.h"

namespace {
constexpr qint64 kRecoverEveryMs = 15000;  // como RadioBackend::handleFailure

qint64 nowNs() {  // como perf_now_ns (src/video_widget.h), que va con la ventana
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// Los textos que ya dice el backend de escritorio, con su traduccion
QString said(const char *text) { return QCoreApplication::translate("RadioBackend", text); }

QByteArray number(double v) { return QByteArray::number(v, 'f', 3); }
}  // namespace

WebRadioBackend::WebRadioBackend(RadioPort *port, QObject *parent, int retryMs) : Backend(parent), port_(port) {
    port_->setParent(this);
    retry_.setSingleShot(true);
    retry_.setInterval(retryMs);
    connect(&retry_, &QTimer::timeout, this, &WebRadioBackend::reopen);
    connect(port_, &RadioPort::openFinished, this, &WebRadioBackend::onOpened);
    connect(port_, &RadioPort::event, this, &WebRadioBackend::onEvent);
    connect(port_, &RadioPort::picture, this, &WebRadioBackend::onPicture);
    connect(port_, &RadioPort::stage, this, [this](RadioPort::Stage s) {
        emit message(said(s == RadioPort::Stage::Usb3 ? "Switching the adapter to USB 3..."
                                                      : "Starting the chip (~5 s)..."));
    });
    connect(port_, &RadioPort::plugged, this, [this] {
        if (link_ == Link::Lost) reopen();
        emit plugged();  // el que aun no se ha abierto lo abre la ventana (MainWindow::boardPlugged)
    });
}

void WebRadioBackend::reopen() {
    retry_.stop();
    link_ = Link::Reopening;
    port_->open(false);
}

void WebRadioBackend::openDevice() {
    if (link_ == Link::Open) {
        emit opened(true, {});
        return;
    }
    if (link_ == Link::Opening || link_ == Link::Reopening) return;  // su opened llegara
    retry_.stop();  // una conexion manual sustituye a los intentos
    link_ = Link::Opening;
    emit message(said("Looking for the adapter..."));
    port_->open(mayAsk_);
}

void WebRadioBackend::onOpened(RadioPort::Open result, const QString &why) {
    if (link_ != Link::Opening && link_ != Link::Reopening) {  // se cerro mientras se abria
        if (result == RadioPort::Open::Ok) port_->close();
        return;
    }
    const bool back = link_ == Link::Reopening;
    if (result == RadioPort::Open::Ok) {
        link_ = Link::Open;
        for (const QByteArray &setting : {channels_, rate_, gain_, memory_, shots_}) order(setting);
        emit opened(true, {});
        if (!back) return;
        order(work_);
        emit message(said("Adapter reconnected"));
        return;
    }
    if (back && result == RadioPort::Open::Failed) {
        adapterLost(said("Could not reopen the adapter; retrying.") + QStringLiteral("\n\n") + why);
        retry_.start();
        return;
    }
    // Ya no esta, o el navegador lo toma por otro (web/radio/link.js) y hay que elegirlo: reintentar no sirve
    if (back)
        return adapterLost(tr("The adapter is no longer available. Plug it back in, or connect again and choose it."));
    link_ = Link::Closed;
    if (result == RadioPort::Open::Failed) {
        KP_LOGE("radio: no se abre: %s", qUtf8Printable(why));
        emit opened(false, why);
    } else if (!mayAsk_) {
        emit opened(false, {});  // al abrir la pagina: nadie ha pedido el adaptador
    } else if (result == RadioPort::Open::Unsupported) {
        emit opened(false, tr("This browser cannot use the WiFi adapter (it has no WebUSB): open the page in Chrome or "
                              "Edge."));
    } else {
        emit opened(false, tr("No adapter was chosen. Plug in the RTL8812BU adapter, connect again and choose it in "
                              "the browser's list. On Windows it needs the WinUSB driver, which the FPV-PitScope "
                              "app for Windows installs (File > Install adapter driver)."));
    }
}

void WebRadioBackend::closeDevice() {
    retry_.stop();
    link_ = Link::Closed;
    surveying_ = false;
    work_.clear();
    shownPilots_.reset();
    port_->close();
    emit statusChanged(RadioStatus{});
}

void WebRadioBackend::order(const QByteArray &command) {
    if (link_ == Link::Open && !command.isEmpty()) port_->send(command);
}

void WebRadioBackend::work(const QByteArray &command) {
    if (surveying_) stopSurvey();
    if (link_ != Link::Open) return;
    work_ = command;
    order(command);
}

void WebRadioBackend::keep(QByteArray &setting, const QByteArray &command) {
    setting = command;
    order(setting);
}

void WebRadioBackend::startScan() {
    work("scan");
    shownPilots_.reset();  // la ventana vacia la lista al escanear
}

void WebRadioBackend::watch(double freqMHz) { work("watch " + number(freqMHz) + " 0"); }

void WebRadioBackend::watchHdzero(double freqMHz) { work("watch " + number(freqMHz) + " 1"); }

void WebRadioBackend::stop() {
    work_.clear();
    order("idle");
}

void WebRadioBackend::setScanChannels(const QVector<double> &mhz, const QVector<double> &hdzeroMHz) {
    QByteArray c = "channels";
    for (double f : mhz) c += ' ' + number(f);
    if (!hdzeroMHz.isEmpty()) c += " hdz";
    for (double f : hdzeroMHz) c += ' ' + number(f);
    keep(channels_, c);
}

void WebRadioBackend::setWatchRate(int rateSel) { keep(rate_, "watchrate " + QByteArray::number(rateSel)); }

void WebRadioBackend::setGain(double db) { keep(gain_, "gain " + number(db)); }

void WebRadioBackend::setSurveyMemory(double seconds) {
    keep(memory_, "memory " + QByteArray::number(seconds));
}

void WebRadioBackend::setSurveyShots(const QVector<QPair<double, double>> &bands) {
    QByteArray c = "shots";
    for (const auto &[lo, hi] : bands) c += ' ' + number(lo) + ' ' + number(hi);
    keep(shots_, c);
}

void WebRadioBackend::startSurvey(double loMHz, double hiMHz) {
    if (link_ != Link::Open) return;
    KP_LOGI("analizador: %.0f-%.0f MHz", loMHz, hiMHz);
    surveying_ = true;
    newShots_.clear();
    work_ = "survey " + number(loMHz) + ' ' + number(hiMHz);
    order(work_);
}

void WebRadioBackend::stopSurvey() {
    if (surveying_) {
        KP_LOGI("analizador: parado");
        surveying_ = false;
        shownPilots_.reset();
        stop();
    }
    emit surveyStopped();  // una respuesta por cada stopSurvey, tambien si ya estaba parado
}

void WebRadioBackend::onEvent(const QByteArray &json) {
    if (link_ != Link::Open) return;  // lo que venia de camino al cerrarlo
    const QJsonObject e = QJsonDocument::fromJson(json).object();
    const QString ev = e.value("ev").toString();
    if (ev == QLatin1String("status")) onStatus(e.value("st").toObject());
    else if (ev == QLatin1String("survey")) onSurvey(e);
    else if (ev == QLatin1String("reply") && !e.value("ok").toBool())
        KP_LOGW("radio: %s: %s", qUtf8Printable(e.value("cmd").toString()), qUtf8Printable(e.value("text").toString()));
}

void WebRadioBackend::onStatus(const QJsonObject &st) {
    RadioStatus s = radio::parseStatus(st);
    s.atMs = nowNs() / 1000000;
    emit statusChanged(s);
    if (handleFailure(s)) return;
    pilots_ = radio::parsePilots(st);
    if (surveying_) return;  // van con el espectro (onSurvey)
    const QByteArray key = radio::pilotsKey(pilots_);
    if (shownPilots_ == key) return;
    shownPilots_ = key;
    emit pilotsChanged(pilots_);
}

bool WebRadioBackend::handleFailure(const RadioStatus &s) {
    const radio::RxFailure failure = radio::rxFailure(s);
    if (failure == radio::RxFailure::Unplugged) {
        adapterLost(said("The adapter was disconnected. Plug it back in: it will reconnect by itself."));
        return true;
    }
    if (failure != radio::RxFailure::Stuck) return false;
    if (lastRecoverMs_ && s.atMs - lastRecoverMs_ <= kRecoverEveryMs) return false;
    lastRecoverMs_ = s.atMs;
    KP_LOGW("receptor en error (%s): reabriendo el adaptador", radio::modeKey(s.mode));
    emit message(said("Receiver stuck: reopening the adapter..."));
    port_->close();
    reopen();  // y sigue con lo que hacia (work_), tambien el analisis
    return true;
}

void WebRadioBackend::adapterLost(const QString &why) {
    KP_LOGW("adaptador perdido: %s", qUtf8Printable(why));
    port_->close();
    link_ = Link::Lost;
    shownPilots_.reset();
    emit statusChanged(RadioStatus{});
    if (surveying_) stopSurvey();  // la ventana ya lo da por parado; al volver, en reposo
    emit lost(why);
}

void WebRadioBackend::onSurvey(const QJsonObject &e) {
    if (!surveying_) return;
    SurveyData d;
    const QJsonArray bins = e.value("bins").toArray();
    d.bins.reserve(bins.size());
    for (const auto &v : bins) {
        const QJsonArray b = v.toArray();  // en el orden de SpectrumPoint
        const auto f = [&b](int i) { return static_cast<float>(b.at(i).toDouble()); };
        const auto seq = static_cast<quint32>(b.at(4).toInt());
        d.bins.push_back(SpectrumPoint{b.at(0).toDouble(), f(1), f(2), f(3), seq, f(5), f(6)});
    }
    d.pilots = pilots_;
    d.sweeps = e.value("sweeps").toInt();
    d.floorDb = e.value("floor").toDouble();
    for (const auto &v : e.value("clipped").toArray()) d.clippedMHz << v.toDouble();
    d.shots.swap(newShots_);
    emit surveyUpdated(d);
}

void WebRadioBackend::onPicture(RadioPort::Picture kind, const QImage &image, double mhz, double snrDb) {
    if (link_ != Link::Open) return;
    if (kind == RadioPort::Picture::Shot) {
        if (surveying_) newShots_.push_back(PilotShot{mhz, static_cast<float>(snrDb), image});
        return;
    }
    const qint64 t = nowNs();
    if (tapActive()) tapFrame(image, t);
    if (reserveFrame()) emit frameReady(image, t);
}
