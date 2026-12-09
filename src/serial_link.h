#pragma once
#include <QByteArray>
#include <QObject>
#include <QString>

// El puerto serie de un ESP32-C5 (ESPsoup) para C5Backend (src/c5_backend.h): escribir, leer lo que llega y saber
// si se ha desenchufado. Lo que cambia por plataforma va detras: QSerialPort en el escritorio
// (src/serial_link_qt.h); las pruebas, un C5 falso (test/c5_backend_test.cpp).

// USB Serial/JTAG nativo de los ESP32: el puerto se busca por el
constexpr quint16 kEspressifVid = 0x303a;

class SerialLink : public QObject {
    Q_OBJECT
public:
    // Failed: errorString() dice por que. Unsupported: esta plataforma no tiene puerto serie (un navegador sin Web Serial)
    enum class Open { Ok, NotFound, Failed, Unsupported };
    Q_ENUM(Open)
    using QObject::QObject;

    // Busca la placa y abre su puerto; al acabar, openFinished (puede ser antes de volver: en el navegador, despues)
    virtual void open() = 0;
    virtual void close() = 0;  // lo escrito sale antes (como mucho ~200 ms)
    virtual bool isOpen() const = 0;
    virtual QString portName() const = 0;  // el de la placa encontrada, aunque no se abriera
    virtual QString errorString() const = 0;
    virtual void write(const QByteArray &data) = 0;
    virtual QByteArray readAll() = 0;  // nada espera a que llegue: se avisa con readyRead

signals:
    void openFinished(SerialLink::Open result);
    void readyRead();
    void lost();  // desenchufada: errorString() dice que paso
};
