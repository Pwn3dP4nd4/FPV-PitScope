#pragma once
#include <QHash>
#include <QObject>
#include <QPair>
#include <QVector>

#include <functional>
#include <vector>

#include "backend.h"
#include "receivers.h"

// El barrido de un analizador (src/channel_analyzer.h, src/elrs_analyzer.h) con la radio que le toca: el RTL8812BU
// y, con --c5, un ESP32-C5 (src/receivers.h). Al empezar elige la radio (receivers::startOn, con lo demas que esta en
// marcha y la preferencia del usuario) y le manda las ordenes a esa; de las demas no le llega nada, salvo la respuesta
// a un stopSurvey que se le mando antes de cambiar de radio (SurveySession la descuenta).
// Solo decide y reenvia: la ventana muestra y lleva el ciclo del analisis (SurveySession).
class SurveyLink : public QObject {
    Q_OBJECT
public:
    using Receiver = receivers::Receiver;
    SurveyLink(receivers::Task task, Backend *rtl, QObject *parent = nullptr);
    void addEsp32c5(Backend *c5);  // --c5 (uno)
    bool hasEsp32c5() const { return c5_ != nullptr; }

    void setPrefer(receivers::Prefer p);
    // lo demas que esta en marcha (el otro analizador con su radio, el video), de mas a menos prioridad; sin esto, nada
    void setRunning(std::function<std::vector<receivers::Request>()> f) { running_ = std::move(f); }
    // La radio esta abierta: llega sola con statusChanged de cada backend (las pruebas lo dicen del RTL a mano)
    void setOpen(Receiver r, bool open);
    bool isOpen(Receiver r) const { return r == Receiver::Rtl8812bu ? rtlOpen_ : r == Receiver::Esp32c5 && c5Open_; }
    // hay una radio que puede hacer esta tarea con la preferencia del usuario (aunque pare a otro)
    bool canStart() const;

    // Empezar: elige la radio y desde ahora le habla a ella; None si no hay (no cambia nada)
    Receiver choose();
    Receiver receiver() const { return cur_; }  // la ultima elegida (al principio, el RTL)
    void survey(double loMHz, double hiMHz);
    void stop();
    void setMemory(int sweeps);
    void setShots(const QVector<QPair<double, double>> &bands);

signals:
    void surveyUpdated(const SurveyData &d);
    void surveyStopped();
    void openChanged();  // isOpen() o canStart() pueden haber cambiado

private:
    void listen(Backend *b, Receiver r);
    Backend *backend(Receiver r) const { return r == Receiver::Esp32c5 ? c5_ : rtl_; }
    receivers::Connected connected() const { return {rtlOpen_, c5Open_ ? 1 : 0}; }
    receivers::Request request() const { return {task_, prefer_, Receiver::None}; }

    receivers::Task task_;
    receivers::Prefer prefer_ = receivers::Prefer::Auto;
    Backend *rtl_, *c5_ = nullptr;
    bool rtlOpen_ = false, c5Open_ = false;
    Receiver cur_ = Receiver::Rtl8812bu;
    QHash<const Backend *, int> stops_;  // stopSurvey mandados y aun sin respuesta, por radio
    std::function<std::vector<receivers::Request>()> running_;
};
