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
    enum class Open { Ok, NotFound, Failed };  // Failed: errorString() dice por que
    using QObject::QObject;

    virtual Open open() = 0;  // busca la placa y abre su puerto
    virtual void close() = 0;  // lo escrito sale antes (como mucho ~200 ms)
    virtual bool isOpen() const = 0;
    virtual QString portName() const = 0;  // el de la placa encontrada, aunque no se abriera
    virtual QString errorString() const = 0;
    virtual void write(const QByteArray &data) = 0;
    virtual QByteArray readAll() = 0;
    // Hasta ms esperando a que llegue algo (lo que llega se lee con readAll). De transicion: C5Backend aun espera las
    // respuestas al abrir; cuando no lo haga, se quita (en el navegador no se puede esperar)
    virtual bool waitForReadyRead(int ms) = 0;

signals:
    void readyRead();
    void lost();  // desenchufada: errorString() dice que paso
};
