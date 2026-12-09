#pragma once
#include "serial_link.h"

// SerialLink en el navegador (Qt for WebAssembly): Web Serial. De momento sin implementar: no encuentra la placa
class WebSerialLink : public SerialLink {
    Q_OBJECT
public:
    using SerialLink::SerialLink;
    void open() override { emit openFinished(Open::NotFound); }
    void close() override {}
    bool isOpen() const override { return false; }
    QString portName() const override { return {}; }
    QString errorString() const override { return {}; }
    void write(const QByteArray &) override {}
    QByteArray readAll() override { return {}; }
};
