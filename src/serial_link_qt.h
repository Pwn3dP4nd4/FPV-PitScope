#pragma once
#include "serial_link.h"

class QSerialPort;

// SerialLink con Qt SerialPort (escritorio): la placa es el ultimo puerto con el VID de Espressif
class QtSerialLink : public SerialLink {
    Q_OBJECT
public:
    using SerialLink::SerialLink;
    Open open() override;
    void close() override;
    bool isOpen() const override;
    QString portName() const override;
    QString errorString() const override;
    void write(const QByteArray &data) override;
    QByteArray readAll() override;
    bool waitForReadyRead(int ms) override;

private:
    // se crea al abrir, en el hilo de quien lo usa (C5Backend vive en el suyo), no en el constructor
    QSerialPort *port_ = nullptr;
};
