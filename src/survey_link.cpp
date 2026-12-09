#include "survey_link.h"

SurveyLink::SurveyLink(receivers::Task task, Backend *rtl, QObject *parent) : QObject(parent), task_(task), rtl_(rtl) {
    if (rtl) listen(rtl, Receiver::Rtl8812bu);
}

void SurveyLink::addEsp32c5(Backend *c5) {
    c5_ = c5;
    listen(c5, Receiver::Esp32c5);
}

void SurveyLink::listen(Backend *b, Receiver r) {
    connect(b, &Backend::statusChanged, this, [this, r](const RadioStatus &s) { setOpen(r, s.open); });
    connect(b, &Backend::surveyUpdated, this, [this, b](const SurveyData &d) {
        if (b == backend(cur_)) emit surveyUpdated(d);
    });
    // la respuesta a un stopSurvey de esta ventana llega de la radio a la que se mando, aunque ya sea otra; lo demas,
    // solo de la radio con la que se mide (la otra puede estar viendo video o con el otro analizador)
    connect(b, &Backend::surveyStopped, this, [this, b] {
        int &pending = stops_[b];
        if (pending > 0) pending--;
        else if (b != backend(cur_)) return;
        emit surveyStopped();
    });
}

void SurveyLink::setPrefer(receivers::Prefer p) {
    prefer_ = p;
    emit openChanged();
}

void SurveyLink::setOpen(Receiver r, bool open) {
    bool &was = r == Receiver::Esp32c5 ? c5Open_ : rtlOpen_;
    if (was == open) return;
    was = open;
    emit openChanged();
}

bool SurveyLink::canStart() const { return receivers::startOn(connected(), request(), {}) != Receiver::None; }

SurveyLink::Receiver SurveyLink::choose() {
    const auto running = running_ ? running_() : std::vector<receivers::Request>{};
    const Receiver r = receivers::startOn(connected(), request(), running);
    if (r != Receiver::None) cur_ = r;
    return r;
}

void SurveyLink::survey(double loMHz, double hiMHz) {
    Backend *b = backend(cur_);
    if (!b) return;  // aun sin radio (sin RTL, antes de elegir el C5)
    QMetaObject::invokeMethod(b, [b, loMHz, hiMHz] { b->startSurvey(loMHz, hiMHz); });
}

void SurveyLink::stop() {
    Backend *b = backend(cur_);
    if (!b) return;  // aun sin radio (sin RTL, antes de elegir el C5)
    stops_[b]++;
    QMetaObject::invokeMethod(b, [b] { b->stopSurvey(); });
}

void SurveyLink::setMemory(int sweeps) {
    Backend *b = backend(cur_);
    if (!b) return;  // aun sin radio (sin RTL, antes de elegir el C5)
    QMetaObject::invokeMethod(b, [b, sweeps] { b->setSurveyMemory(sweeps); });
}

void SurveyLink::setShots(const QVector<QPair<double, double>> &bands) {
    Backend *b = backend(cur_);
    if (!b) return;  // aun sin radio (sin RTL, antes de elegir el C5)
    QMetaObject::invokeMethod(b, [b, bands] { b->setSurveyShots(bands); });
}
