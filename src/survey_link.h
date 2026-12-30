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
// y las placas ESP32-C5 enchufadas (src/receivers.h). Al empezar elige la radio (receivers::startOn, con lo que esta
// en marcha y la preferencia del usuario; si es un C5, la placa con receivers::pickBoard) y le manda las ordenes a
// esa; de las demas no le llega nada, salvo la respuesta a un stopSurvey que se le mando antes de cambiar de radio
// (SurveySession la descuenta).
// Solo decide y reenvia: la ventana muestra y lleva el ciclo del analisis (SurveySession).
class SurveyLink : public QObject {
    Q_OBJECT
public:
    using Receiver = receivers::Receiver;
    // rtl: nullptr si no hay RTL8812BU (la version web: solo el C5)
    SurveyLink(receivers::Task task, Backend *rtl, QObject *parent = nullptr);
    void addEsp32c5(Backend *c5);  // una por placa; en el escritorio, siempre (sin placa, cerrado)
    bool hasRtl() const { return rtl_ != nullptr; }
    bool hasC5() const { return !c5s_.empty(); }
    // hay radios entre las que elegir (ReceiverPicker): el RTL y un C5 enchufado
    bool canChoose() const { return rtl_ && openC5() > 0; }

    void setPrefer(receivers::Prefer p);
    // Lo demas que esta en marcha, de mas a menos prioridad: lo que pide (el otro analizador con su radio en keep, el
    // video) y las radios que usan (el video, aunque no este viendo: con varias placas, el analisis toma otra)
    struct Others {
        std::vector<receivers::Request> requests;
        std::vector<const Backend *> radios;
    };
    void setRunning(std::function<Others()> f) { running_ = std::move(f); }
    // El RTL esta abierto: llega solo con statusChanged (las pruebas lo dicen a mano); los C5, igual
    void setRtlOpen(bool open);
    bool radioOpen() const { return cur_ && open_.value(cur_); }  // la de la ultima medida
    // hay una radio que puede hacer esta tarea con la preferencia del usuario (aunque pare a otro)
    bool canStart() const;
    // no puede empezar solo por la preferencia: la radio elegida no esta conectada, y con Auto mediria otra
    bool onlyPreferMissing() const;

    // Empezar: elige la radio y desde ahora le habla a ella; None si no hay (no cambia nada)
    Receiver choose();
    // la ultima elegida (al principio, el RTL)
    Receiver receiver() const { return cur_ && cur_ != rtl_ ? Receiver::Esp32c5 : Receiver::Rtl8812bu; }
    const Backend *radio() const { return cur_; }
    void survey(double loMHz, double hiMHz);
    void stop();
    void setMemory(double seconds);
    void setShots(const QVector<QPair<double, double>> &bands);

signals:
    void surveyUpdated(const SurveyData &d);
    void surveyStopped();
    void openChanged();  // isOpen() o canStart() pueden haber cambiado

private:
    void listen(Backend *b);
    void setOpen(const Backend *b, bool open);
    int openC5() const;
    Backend *pickC5(const std::vector<const Backend *> &busy) const;
    receivers::Connected connected() const { return {rtl_ && open_.value(rtl_), openC5()}; }
    // la preferencia del usuario, solo si hay entre que elegir (guardada con el RTL, no deja sin radio a la web)
    receivers::Request request() const {
        return {task_, canChoose() ? prefer_ : receivers::Prefer::Auto, Receiver::None};
    }

    receivers::Task task_;
    receivers::Prefer prefer_ = receivers::Prefer::Auto;
    Backend *rtl_;
    std::vector<Backend *> c5s_;
    QHash<const Backend *, bool> open_;
    Backend *cur_;                       // con la que mide (o midio la ultima vez)
    QHash<const Backend *, int> stops_;  // stopSurvey mandados y aun sin respuesta, por radio
    std::function<Others()> running_;
};
