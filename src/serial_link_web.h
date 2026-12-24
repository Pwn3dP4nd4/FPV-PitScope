#pragma once
#include <functional>

#include "serial_link.h"

// SerialLink en el navegador (Qt for WebAssembly): Web Serial en Chrome y Edge de escritorio, WebUSB en Android
// (alli el selector de Web Serial no ve el USB del C5). El USB nativo del C5 es CDC. Todo es asincrono y nada espera
// (en el navegador no se puede bloquear): el JavaScript (serial_link_web.js) avisa al acabar de abrir, con cada trozo
// que llega y si se pierde la placa.
//   - abrir: la placa ya autorizada antes (sin preguntar) o, si lo ha pedido el usuario (setMayAsk, con su clic), el
//     selector del navegador filtrado por kEspressifVid. Sin gesto ni placa autorizada (al abrir la pagina),
//     NotFound sin preguntar: lo hara el clic.
//   - lo escrito sale en orden; cerrar espera a que salga.
class WebSerialLink : public SerialLink {
    Q_OBJECT
public:
    explicit WebSerialLink(QObject *parent = nullptr);
    ~WebSerialLink() override;
    void open() override;
    void setMayAsk(bool on) override { mayAsk_ = on; }
    void close() override;
    bool isOpen() const override { return state_ == State::Open; }
    QString portName() const override { return name_; }
    QString errorString() const override { return error_; }
    void write(const QByteArray &data) override;
    QByteArray readAll() override;
    void resetBoard() override;
    // el navegador solo da los puertos que el usuario ha elegido en su dialogo
    bool knownBoard() const override { return true; }
    void rememberBoard() override {}

    // Lo que llega del JavaScript (por su id): solo para serial_link_web.cpp
    enum class Event { Opened, Data, Lost };
    void onEvent(Event e, int result, int usbId, const QByteArray &bytes);
    QByteArray &scratch() { return scratch_; }  // donde el JavaScript deja los bytes de un aviso

private:
    enum class State { Closed, Opening, Open };
    int id_;
    bool mayAsk_ = false;
    State state_ = State::Closed;
    QString name_, error_;
    QByteArray rx_, scratch_;
};

// Cada vez que se enchufa una placa ya autorizada antes (el navegador lo avisa: el evento connect de Web Serial o de
// WebUSB), plugged. Una vez, al arrancar
void webSerialOnPlug(std::function<void()> plugged);
