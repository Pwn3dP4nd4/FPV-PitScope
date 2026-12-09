#pragma once
#include "serial_link.h"

// SerialLink en el navegador (Qt for WebAssembly): Web Serial (Chrome y Edge de escritorio). El USB nativo del C5 es
// CDC: el navegador lo abre sin driver. Todo es asincrono y nada espera (en el navegador no se puede bloquear): el
// JavaScript (serial_link_web.cpp) avisa al acabar de abrir, con cada trozo que llega y si se pierde la placa.
//   - abrir: la placa ya autorizada antes (navigator.serial.getPorts, sin preguntar) o, con un gesto del usuario (el
//     clic de Conectar), el selector del navegador filtrado por kEspressifVid. Sin gesto ni placa autorizada (al
//     abrir la pagina), NotFound sin preguntar: lo hara el clic.
//   - lo escrito sale en orden (un solo writer); cerrar espera a que salga.
class WebSerialLink : public SerialLink {
    Q_OBJECT
public:
    explicit WebSerialLink(QObject *parent = nullptr);
    ~WebSerialLink() override;
    void open() override;
    void close() override;
    bool isOpen() const override { return state_ == State::Open; }
    QString portName() const override { return name_; }
    QString errorString() const override { return error_; }
    void write(const QByteArray &data) override;
    QByteArray readAll() override;

    // Lo que llega del JavaScript (por su id): solo para serial_link_web.cpp
    enum class Event { Opened, Data, Lost };
    void onEvent(Event e, int result, int usbId, const QByteArray &bytes);
    QByteArray &scratch() { return scratch_; }  // donde el JavaScript deja los bytes de un aviso

private:
    enum class State { Closed, Opening, Open };
    int id_;
    State state_ = State::Closed;
    QString name_, error_;
    QByteArray rx_, scratch_;
};
