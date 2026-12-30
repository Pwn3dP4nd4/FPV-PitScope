#include "survey_link.h"

#include <algorithm>

SurveyLink::SurveyLink(receivers::Task task, Backend *rtl, QObject *parent)
    : QObject(parent), task_(task), rtl_(rtl), cur_(rtl) {
    if (rtl) listen(rtl);
}

void SurveyLink::addEsp32c5(Backend *c5) {
    c5s_.push_back(c5);
    listen(c5);
}

void SurveyLink::listen(Backend *b) {
    connect(b, &Backend::statusChanged, this, [this, b](const RadioStatus &s) { setOpen(b, s.open); });
    connect(b, &Backend::surveyUpdated, this, [this, b](const SurveyData &d) {
        if (b == cur_) emit surveyUpdated(d);
    });
    // la respuesta a un stopSurvey de esta ventana llega de la radio a la que se mando, aunque ya sea otra; lo demas,
    // solo de la radio con la que se mide (las otras pueden estar viendo video o con el otro analizador)
    connect(b, &Backend::surveyStopped, this, [this, b] {
        int &pending = stops_[b];
        if (pending > 0) pending--;
        else if (b != cur_) return;
        emit surveyStopped();
    });
}

void SurveyLink::setPrefer(receivers::Prefer p) {
    prefer_ = p;
    emit openChanged();
}

void SurveyLink::setRtlOpen(bool open) {
    if (rtl_) setOpen(rtl_, open);
}

void SurveyLink::setOpen(const Backend *b, bool open) {
    if (open_.value(b) == open) return;
    open_[b] = open;
    emit openChanged();
}

int SurveyLink::openC5() const {
    return static_cast<int>(std::count_if(c5s_.begin(), c5s_.end(), [this](Backend *b) { return open_.value(b); }));
}

// la placa C5 para medir: la de la ultima vez si sigue libre, si no otra (receivers::pickBoard)
Backend *SurveyLink::pickC5(const std::vector<const Backend *> &busy) const {
    std::vector<receivers::Board> boards;
    int keep = -1;
    for (size_t i = 0; i < c5s_.size(); ++i) {
        const Backend *b = c5s_[i];
        boards.push_back({open_.value(b), std::find(busy.begin(), busy.end(), b) != busy.end()});
        if (b == cur_) keep = static_cast<int>(i);
    }
    const int i = receivers::pickBoard(boards, keep);
    return i < 0 ? nullptr : c5s_[i];
}

bool SurveyLink::canStart() const { return receivers::startOn(connected(), request(), {}) != Receiver::None; }

bool SurveyLink::onlyPreferMissing() const {
    const receivers::Request any{task_, receivers::Prefer::Auto, Receiver::None};
    return !canStart() && receivers::startOn(connected(), any, {}) != Receiver::None;
}

SurveyLink::Receiver SurveyLink::choose() {
    const Others others = running_ ? running_() : Others{};
    const Receiver r = receivers::startOn(connected(), request(), others.requests);
    if (r == Receiver::Rtl8812bu) cur_ = rtl_;
    else if (r == Receiver::Esp32c5) cur_ = pickC5(others.radios);
    return r;
}

void SurveyLink::survey(double loMHz, double hiMHz) {
    Backend *b = cur_;
    if (!b) return;  // aun sin radio (sin RTL, antes de elegir el C5)
    QMetaObject::invokeMethod(b, [b, loMHz, hiMHz] { b->startSurvey(loMHz, hiMHz); });
}

void SurveyLink::stop() {
    Backend *b = cur_;
    if (!b) return;  // aun sin radio (sin RTL, antes de elegir el C5)
    stops_[b]++;
    QMetaObject::invokeMethod(b, [b] { b->stopSurvey(); });
}

void SurveyLink::setMemory(double seconds) {
    Backend *b = cur_;
    if (!b) return;  // aun sin radio (sin RTL, antes de elegir el C5)
    QMetaObject::invokeMethod(b, [b, seconds] { b->setSurveyMemory(seconds); });
}

void SurveyLink::setShots(const QVector<QPair<double, double>> &bands) {
    Backend *b = cur_;
    if (!b) return;  // aun sin radio (sin RTL, antes de elegir el C5)
    QMetaObject::invokeMethod(b, [b, bands] { b->setSurveyShots(bands); });
}
