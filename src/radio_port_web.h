#pragma once
#include "radio_port.h"

// RadioPort en el navegador: el Worker de web/radio, por radio_port_web.js (kpRadio, enlazado con --pre-js). Solo uno
class WebRadioPort : public RadioPort {
    Q_OBJECT
public:
    explicit WebRadioPort(QObject *parent = nullptr);
    ~WebRadioPort() override;
    void open(bool mayAsk) override;
    void close() override;
    void send(const QByteArray &command) override;

    // Donde el JavaScript deja lo que manda antes de avisar: solo para radio_port_web.cpp
    QByteArray text;
    QImage image;
};
