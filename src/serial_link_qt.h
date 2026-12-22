#pragma once
#include "serial_link.h"

class QSerialPort;

// SerialLink con Qt SerialPort (escritorio): la placa es el ultimo puerto con el VID de Espressif que no haya abierto
// otro QtSerialLink (freeBoard): con varias placas, un enlace (y un C5Backend) por placa
class QtSerialLink : public SerialLink {
    Q_OBJECT
public:
    using SerialLink::SerialLink;
    void open() override;
    void close() override;
    bool isOpen() const override;
    QString portName() const override;
    QString errorString() const override;
    void write(const QByteArray &data) override;
    QByteArray readAll() override;
    void resetBoard() override;
    bool knownBoard() const override;
    void rememberBoard() override;

private:
    void release();  // deja libre el puerto apartado
    // se crea al abrir, en el hilo de quien lo usa (C5Backend vive en el suyo), no en el constructor
    QSerialPort *port_ = nullptr;
    QString claimed_;  // el puerto que tiene apartado (ningun otro enlace lo abre) hasta close()
    QString serial_;   // el numero de serie de su placa (la MAC del ESP32); vacio si el sistema no lo da
};
